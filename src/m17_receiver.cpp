#include "m17_receiver.hpp"

#include <cmath>
#include <stdexcept>

#ifdef DMR_WITH_M17
#include <m17.h>
#endif

namespace dmr {
M17Receiver::M17Receiver()
{
#ifndef DMR_WITH_M17
    throw std::runtime_error(
        "M17 reception requires a CMake build with -DDMR_BUILD_M17=ON");
#endif
}

std::optional<M17Receiver::Sync>
M17Receiver::match_sync(uint64_t sample) const
{
    constexpr std::array<float, sync_symbols> pattern{3, 3, 3, 3, -3, -3, 3, -3};
    constexpr float pattern_mean = .75f;
    constexpr float pattern_energy = 67.5f;
    const uint64_t start = sample - sync_span;
    float mean = 0;
    float energy = 0;
    float dot = 0;
    for (int i = 0; i < sync_symbols; ++i) {
        const float value =
            history[(start + i * samples_per_symbol) % ring_size];
        mean += value;
        energy += value * value;
        dot += value * (pattern[i] - pattern_mean);
    }
    mean /= sync_symbols;
    energy -= sync_symbols * mean * mean;
    if (energy <= 0) {
        return {};
    }
    const float scale = dot / pattern_energy;
    const float correlation = std::abs(dot) / std::sqrt(energy * pattern_energy);
    if (!(correlation >= .92f && std::abs(scale) >= 350 &&
          std::abs(scale) <= 1400)) {
        return {};
    }
    // LSF synchronization follows the alternating outer-symbol preamble.
    const float offset = mean - scale * pattern_mean;
    int preamble_matches = 0;
    for (int i = 1; i <= preamble_symbols; ++i) {
        const float value =
            history[(start - i * samples_per_symbol) % ring_size];
        const float symbol = (value - offset) / scale;
        const float expected_sign = i % 2 ? -1.f : 1.f;
        preamble_matches += symbol * expected_sign > 1;
    }
    if (preamble_matches < 18) {
        return {};
    }
    return Sync{sample, correlation, offset, scale};
}

void M17Receiver::process(const float* hz, const float* power, std::size_t count,
                         std::vector<M17LinkSetup>& events)
{
    constexpr float gate_power = 3.16227766e-8f; // -75 dBFS
    events.clear();
    for (std::size_t i = 0; i < count; ++i) {
        const uint64_t sample = samples++;
        history[sample % ring_size] = hz[i];
        if (frame) {
            if ((sample - frame->last_sample) % samples_per_symbol == 0) {
                payload[payload_count++] = (hz[i] - frame->offset) / frame->scale;
                if (payload_count == payload.size()) {
                    events.push_back(decode());
                    frame.reset();
                }
            }
            continue;
        }
        if (sample >= ring_size - 1 && power[i] >= gate_power) {
            if (const auto next = match_sync(sample)) {
                if (!candidate) {
                    search_end = sample + phase_search_samples;
                    candidate = next;
                } else if (next->correlation > candidate->correlation) {
                    candidate = next;
                }
            }
        }
        // Choose the sampling phase before the first payload symbol arrives.
        if (candidate && sample >= search_end) {
            frame = candidate;
            candidate.reset();
            payload_count = 0;
        }
    }
}

M17LinkSetup M17Receiver::decode() const
{
    M17LinkSetup result{};
    result.sync_sample = frame->last_sample - sync_span;
    result.correlation = frame->correlation;
    result.offset_hz = frame->offset;
    result.inverted = frame->scale < 0;
#ifdef DMR_WITH_M17
    static_assert(payload_symbols == SYM_PER_PLD);
    lsf_t lsf{};
    viterbi_ctx_t decoder{};
    decode_LSF_ctx(&decoder, &lsf, payload.data());
    const uint16_t crc = (uint16_t(lsf.crc[0]) << 8) | lsf.crc[1];
    result.crc_ok = LSF_CRC(&lsf) == crc;
    if (result.crc_ok) {
        char source[10]{};
        char destination[10]{};
        decode_callsign_bytes(source, lsf.src);
        decode_callsign_bytes(destination, lsf.dst);
        result.source = source;
        result.destination = destination;
        result.type = uint16_t(lsf.type[0]) << 8 | lsf.type[1];
        constexpr char hex[] = "0123456789abcdef";
        const auto append_hex = [&](const auto& bytes) {
            for (uint8_t byte : bytes) {
                result.lsf_hex += hex[byte >> 4];
                result.lsf_hex += hex[byte & 15];
            }
        };
        append_hex(lsf.dst);
        append_hex(lsf.src);
        append_hex(lsf.type);
        append_hex(lsf.meta);
        append_hex(lsf.crc);
    }
#endif
    return result;
}
}
