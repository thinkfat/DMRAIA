#include "m17_receiver.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <utility>

#ifdef DMR_WITH_M17
#include <m17.h>
#endif

namespace dmr {
#ifdef DMR_WITH_M17
namespace {
std::string to_hex(const uint8_t* bytes, std::size_t count)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string hex;
    hex.reserve(2 * count);
    for (std::size_t i = 0; i < count; ++i) {
        hex += digits[bytes[i] >> 4];
        hex += digits[bytes[i] & 15];
    }
    return hex;
}
}
#endif

M17Receiver::M17Receiver()
{
#ifndef DMR_WITH_M17
    throw std::runtime_error(
        "M17 reception requires a CMake build with -DDMR_BUILD_M17=ON");
#endif
}

bool M17Receiver::available()
{
#ifdef DMR_WITH_M17
    return true;
#else
    return false;
#endif
}

std::optional<M17Receiver::Sync>
M17Receiver::match_sync(uint64_t sample, M17FrameType type) const
{
    constexpr uint16_t words[] = {0x55f7, 0xff5d, 0x75ff, 0xdf55, 0x555d};
    constexpr float levels[] = {1, 3, -1, -3};
    const uint16_t word = words[static_cast<unsigned>(type)];
    const uint64_t start = sample - sync_span;
    float sum = 0;
    float energy = 0;
    float dot = 0;
    float ideal_sum = 0;
    float ideal_energy = 0;
    std::array<float, sync_symbols> received;
    for (int i = 0; i < sync_symbols; ++i) {
        const float ideal = levels[(word >> (14 - i * 2)) & 3];
        const float value =
            history[(start + i * samples_per_symbol) % ring_size];
        received[i] = value;
        sum += value;
        energy += value * value;
        dot += value * ideal;
        ideal_sum += ideal;
        ideal_energy += ideal * ideal;
    }
    const float mean = sum / sync_symbols;
    energy -= sum * mean;
    dot -= ideal_sum * mean;
    ideal_energy -= ideal_sum * ideal_sum / sync_symbols;
    if (energy <= 0) {
        return {};
    }
    const float scale = dot / ideal_energy;
    const float correlation = std::abs(dot) / std::sqrt(energy * ideal_energy);
    const bool joining = !reading.locked && type == M17FrameType::stream;
    const bool tracking = reading.locked && type != M17FrameType::end;
    const float limit = joining ? .98f : tracking ? .72f : .92f;
    if (!(correlation >= limit && std::abs(scale) >= 350 &&
          std::abs(scale) <= 1400)) {
        return {};
    }
    const float offset = mean - scale * ideal_sum / sync_symbols;
    if (reading.locked) {
        if ((scale < 0) != inverted) {
            return {};
        }
    } else if (!joining) {
        // LSF and BERT preambles have opposite phases.
        int preamble_matches = 0;
        for (int i = 1; i <= preamble_symbols; ++i) {
            const float value =
                history[(start - i * samples_per_symbol) % ring_size];
            const float sign = (i % 2 == (type == M17FrameType::bert)) ? 1 : -1;
            preamble_matches += (value - offset) / scale * sign > 1;
        }
        if (preamble_matches < 18) {
            return {};
        }
    }
    unsigned errors = 0;
    for (int i = 0; i < sync_symbols; ++i) {
        const float symbol = reading.locked
            ? (received[i] - tracked_offset) / tracked_scale
            : (received[i] - offset) / scale;
        const unsigned dibit = (symbol < 0 ? 2 : 0) | (std::abs(symbol) > 2);
        const unsigned error = dibit ^ ((word >> (14 - i * 2)) & 3);
        errors += (error & 1) + (error >> 1);
    }
    return Sync{sample, correlation, offset, scale, type, errors};
}

void M17Receiver::accept_sync(const Sync& sync, uint64_t sample)
{
    const bool acquiring = !reading.locked;
    if (acquiring) {
        reading.link.reset();
        reading.packet.reset();
        reading.stream_data.clear();
        tentative_stream = sync.type == M17FrameType::stream;
        lich_cycle.reset();
        lich_mask = 0;
        assembling_packet = false;
        new_voice_stream = true;
        bert = sync.type == M17FrameType::bert;
        inverted = sync.scale < 0;
        reset_prbs();
    }
    // Count only gaps bounded by received syncs. A stopped carrier or EOF
    // provides no evidence about how many frames were sent after the last one.
    reading.lost_frames += missed;
    gap = missed;
    if (gap) {
        assembling_packet = false;
    }
    missed = 0;
    reading.frame = sync.type;
    reading.locked = sync.type != M17FrameType::end;
    if (!reading.locked) {
        return;
    }
    reading.correlation = sync.correlation;
    observing_payload = false;
    if (!tentative_stream) {
        reading.sync_errors += sync.errors;
        reading.sync_bits += 2 * sync_symbols;
    }
    if (acquiring || !sync.errors) {
        tracked_offset = sync.offset;
        tracked_scale = sync.scale;
    }
    expected_sync = sync.last_sample + frame_samples;
    frame = sync;
    frame->offset = tracked_offset;
    frame->scale = tracked_scale;
    payload_count = 0;
    eye_count = sample - sync.last_sample >= 5 ? (sample - sync.last_sample - 4) : 0;
    for (std::size_t n = 0; n < eye_count; ++n) {
        eye[n] = history[(sync.last_sample + 5 + n) % ring_size];
    }
}

void M17Receiver::process(const float* hz, const float* power, std::size_t count,
                         std::vector<M17LinkSetup>& events,
                         M17Samples* measurements, int threshold_dbfs,
                         std::vector<M17VoiceFrame>* voice,
                         std::vector<SymbolObservation>* observations)
{
    const float gate_power = std::pow(10.f, threshold_dbfs / 10.f);
    prepare_observations(observations, count);
    events.clear();
    if (voice) {
        voice->clear();
    }
    if (measurements) {
        measurements->symbols.clear();
        measurements->symbol_breaks.clear();
        measurements->eyes.clear();
    }
    const auto break_measurement = [&] {
        if (measurements && measuring_symbols) {
            measurements->symbol_breaks.push_back(measurements->symbols.size());
            measuring_symbols = false;
        }
    };
    for (std::size_t i = 0; i < count; ++i) {
        const uint64_t sample = samples++;
        history[sample % ring_size] = hz[i];
        if (frame) {
            const auto phase = sample - frame->last_sample;
            if (measurements && phase >= 5) {
                eye[eye_count++] = hz[i];
                if (eye_count == eye.size()) {
                    measurements->eyes.push_back(eye);
                    eye_count = 0;
                }
            }
            if (phase % samples_per_symbol == 0) {
                if (observations) {
                    if (power[i] >= gate_power) {
                        if (!observing_payload) {
                            ++observation_segment;
                        }
                        observing_payload = true;
                        SymbolObservation symbol;
                        symbol.sample_index = sample;
                        symbol.ordinal = payload_count;
                        symbol.segment = observation_segment;
                        symbol.deviation_hz = hz[i];
                        symbol.protocol = Protocol::m17;
                        if (!tentative_stream) {
                            classify_symbol(symbol, frame->offset,
                                            std::abs(frame->scale));
                        }
                        observations->push_back(symbol);
                    } else {
                        observing_payload = false;
                    }
                }
                if (measurements) {
                    if (power[i] >= gate_power) {
                        measurements->symbols.push_back(hz[i]);
                        measuring_symbols = true;
                    } else {
                        break_measurement();
                    }
                }
                payload[payload_count++] = (hz[i] - frame->offset) / frame->scale;
                if (payload_count == payload.size()) {
                    if (frame->type == M17FrameType::link_setup) {
                        auto result = decode_link();
                        reading.link = result;
                        assembling_packet =
                            result.crc_ok && !(result.type & 0x19);
                        packet_bytes.clear();
                        events.push_back(std::move(result));
                    } else if (frame->type == M17FrameType::stream) {
                        decode_stream(events, voice);
                    } else if (frame->type == M17FrameType::packet) {
                        decode_packet();
                    } else if (frame->type == M17FrameType::bert) {
                        decode_bert();
                    }
                    frame.reset();
                    if (!reading.locked) {
                        break_measurement();
                    }
                }
            }
            continue;
        }
        const auto inspect = [&](M17FrameType type) {
            if (const auto next = match_sync(sample, type)) {
                if (!candidate) {
                    search_end = reading.locked ? expected_sync + tracking_window
                                                : sample + phase_search_samples;
                    candidate = next;
                } else if (!reading.locked && candidate->type != next->type) {
                    if (candidate->type == M17FrameType::stream) {
                        candidate = next;
                        search_end = sample + phase_search_samples;
                    }
                } else if (next->correlation > candidate->correlation) {
                    candidate = next;
                }
            }
        };
        if (sample >= ring_size - 1 && power[i] >= gate_power) {
            if (!reading.locked) {
                inspect(M17FrameType::link_setup);
                inspect(M17FrameType::bert);
                inspect(M17FrameType::stream);
            } else if (sample + tracking_window >= expected_sync &&
                       sample <= expected_sync + tracking_window) {
                inspect(M17FrameType::end);
                if (bert) {
                    inspect(M17FrameType::bert);
                } else {
                    inspect(M17FrameType::stream);
                    inspect(M17FrameType::packet);
                }
            }
        }
        if (candidate && sample >= search_end) {
            accept_sync(*candidate, sample);
            candidate.reset();
            if (!reading.locked) {
                break_measurement();
            }
        } else if (reading.locked &&
                   sample >= expected_sync + tracking_window) {
            break_measurement();
            expected_sync += frame_samples;
            if (bert) {
                if (prbs_good == 18) {
                    for (int bit = 0; bit < 197; ++bit) {
                        prbs = ((prbs << 1) | ((prbs >> 8 ^ prbs >> 4) & 1)) & 511;
                    }
                } else {
                    reset_prbs();
                }
            }
            if (++missed == 3) {
                reading.locked = false;
                missed = 0;
            }
        }
    }
}

void M17Receiver::reset_prbs()
{
    prbs = 0;
    prbs_good = 0;
    prbs_window = {};
    prbs_window_errors = 0;
    prbs_position = 0;
}

void M17Receiver::decode_bert()
{
#ifdef DMR_WITH_M17
    // The final punctured bit is omitted on air and treated as an erasure.
    std::array<uint16_t, 369> soft;
    slice_derandomize_deinterleave(soft.data(), payload.data());
    soft.back() = 0x7fff;
    viterbi_ctx_t decoder{};
    std::array<uint8_t, 26> data;
    viterbi_decode_punctured_ctx(&decoder, data.data(), soft.data(),
                               puncture_pattern_2, soft.size(),
                               sizeof(puncture_pattern_2));
    // libm17 packs the payload after the first eight trellis bits.
    for (int i = 8; i < 8 + 197; ++i) {
        const unsigned bit = (data[i / 8] >> (7 - i % 8)) & 1;
        const unsigned expected = (prbs >> 8 ^ prbs >> 4) & 1;
        const bool error = expected != bit;
        if (prbs_good < 18) {
            prbs = ((prbs << 1) | bit) & 511;
            prbs_good = error || !prbs ? 0 : prbs_good + 1;
            continue;
        }
        prbs = ((prbs << 1) | expected) & 511;
        ++reading.bert_bits;
        reading.bert_errors += error;
        prbs_window_errors += int(error) - int(prbs_window[prbs_position]);
        prbs_window[prbs_position] = error;
        prbs_position = (prbs_position + 1) % prbs_window.size();
        if (prbs_window_errors >= 25) {
            reset_prbs();
        }
    }
#endif
}

M17LinkSetup M17Receiver::decode_link() const
{
    std::array<uint8_t, 30> bytes{};
#ifdef DMR_WITH_M17
    static_assert(payload_symbols == SYM_PER_PLD);
    lsf_t lsf{};
    static_assert(sizeof(lsf) == bytes.size());
    viterbi_ctx_t decoder{};
    decode_LSF_ctx(&decoder, &lsf, payload.data());
    std::memcpy(bytes.data(), &lsf, bytes.size());
#endif
    return check_link(bytes);
}

M17LinkSetup M17Receiver::check_link(const std::array<uint8_t, 30>& bytes) const
{
    M17LinkSetup result{};
    result.sync_sample = frame->last_sample - sync_span;
    result.correlation = frame->correlation;
    result.offset_hz = frame->offset;
    result.inverted = frame->scale < 0;
#ifdef DMR_WITH_M17
    result.crc_ok = CRC_M17(bytes.data(), bytes.size()) == 0;
    if (result.crc_ok) {
        char source[10]{};
        char destination[10]{};
        decode_callsign_bytes(source, bytes.data() + 6);
        decode_callsign_bytes(destination, bytes.data());
        result.source = source;
        result.destination = destination;
        result.type = uint16_t(bytes[12]) << 8 | bytes[13];
        result.lsf_hex = to_hex(bytes.data(), bytes.size());
    }
#endif
    return result;
}

void M17Receiver::decode_stream(std::vector<M17LinkSetup>& events,
                                std::vector<M17VoiceFrame>* voice)
{
#ifdef DMR_WITH_M17
    std::array<uint8_t, 16> data;
    std::array<uint8_t, 5> chunk;
    uint8_t index;
    uint16_t number;
    viterbi_ctx_t decoder{};
    const auto metric = decode_str_frame_ctx(
        &decoder, data.data(), chunk.data(), &number, &index, payload.data());

    // Stream payloads have no CRC. Reject paths with excessive soft cost.
    const bool decodable = metric <= 28 * 0xffffu;
    if (tentative_stream) {
        tentative_stream = false;
        if (!decodable || index >= 6) {
            reading.locked = false;
            return;
        }
        reading.sync_errors += frame->errors;
        reading.sync_bits += 2 * sync_symbols;
    }
    if (decodable) {
        ++reading.stream_frames;
        if (index < 6) {
            // FN and LICH count need not start at the same value. Subtract
            // the index to group chunks in a single six-frame cycle.
            const uint16_t cycle = (number - index) & 0x7fff;
            if (cycle != lich_cycle) {
                lich_mask = 0;
                lich_cycle = cycle;
            }
            std::copy(chunk.begin(), chunk.end(),
                      lich_bytes.begin() + index * chunk.size());
            lich_mask |= 1u << index;
            if (lich_mask == 0x3f) {
                auto link = check_link(lich_bytes);
                if (link.crc_ok && (link.type & 1) &&
                    (!reading.link || link.lsf_hex != reading.link->lsf_hex)) {
                    link.from_lich = true;
                    reading.link = link;
                    events.push_back(std::move(link));
                }
            }
        }
    }

    if (!reading.link || !reading.link->crc_ok ||
        (reading.link->type & 0x19) != 1) {
        return;
    }
    const auto type = reading.link->type;
    const auto content = (type >> 1) & 3;
    if ((type & (1u << 11)) && (number & 0x7fff) >= 0x7ffb) {
        return;
    }
    const bool mixed = content == 3;
    if (decodable && (content == 1 || mixed)) {
        const auto start = mixed ? 8 : 0;
        reading.stream_data = to_hex(data.data() + start, data.size() - start);
    }
    if (content < 2 || !voice || (!decodable && new_voice_stream)) {
        return;
    }
    if (!new_voice_stream) {
        for (unsigned i = 0; i < gap; ++i) {
            voice->push_back({{}, mixed, false, true});
        }
    }
    voice->push_back({data, mixed, new_voice_stream, !decodable});
    new_voice_stream = false;
#endif
}

void M17Receiver::decode_packet()
{
#ifdef DMR_WITH_M17
    if (!assembling_packet) {
        return;
    }
    std::array<uint8_t, 25> chunk;
    uint8_t eof;
    uint8_t counter;
    viterbi_ctx_t decoder{};
    decode_pkt_frame_ctx(
        &decoder, chunk.data(), &eof, &counter, payload.data());
    if ((!eof && counter != packet_bytes.size() / chunk.size()) ||
        (eof && (counter == 0 || counter > chunk.size()))) {
        assembling_packet = false;
        return;
    }
    packet_bytes.insert(packet_bytes.end(), chunk.begin(),
                        eof ? chunk.begin() + counter : chunk.end());
    if (!eof) {
        return;
    }
    assembling_packet = false;
    const bool crc_ok = packet_bytes.size() >= 3 &&
                        CRC_M17(packet_bytes.data(), packet_bytes.size()) == 0;
    if (crc_ok) {
        ++reading.packets;
    } else {
        ++reading.bad_packets;
    }
    M17Packet packet{crc_ok, {}};
    if (crc_ok && packet_bytes.front() == 0x05 && packet_bytes.size() >= 4 &&
        packet_bytes[packet_bytes.size() - 3] == 0) {
        const auto first = packet_bytes.begin() + 1;
        const auto end = packet_bytes.end() - 3;
        packet.text.assign(first, std::find(first, end, 0));
    }
    reading.packet = std::move(packet);
#endif
}
}
