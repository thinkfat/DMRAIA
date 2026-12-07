// Continuous 48 kS/s discriminator input. Positions below are RF sample indices.
#include "decoder.h"

#include "audio_decoder.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <new>
#include <vector>

namespace {
constexpr dmr_audio_decoder_format voice_format{
    "dmr.voice.channel-frame.v1", 9, 8000, 160};
constexpr int symbol = 10;
constexpr int slot_pair = 2880;
constexpr int superframe = 6 * slot_pair;
constexpr int sync_span = 23 * symbol; // 24 sync decisions, first to last
constexpr int burst_tail =
    77 * symbol; // first sync decision to final burst decision
using Index = int64_t;
constexpr uint64_t words[] = {0x755FD7DF75F7,
                              0x7F7D5DD57DFD,
                              0x5D577F7757FF,
                              0x7DFFD5F55D5F,
                              0xDFF57D75DF5D,
                              0xD5D7F77FD757,
                              0xF7FDD5DDFD55,
                              0xD7557F5FF7F5};
struct Fit {
    Index start = -1;
    double correlation = 0;
    double offset = 0;
    double step = 0;
    int pattern = -1;
};
struct Voice {
    std::array<int16_t, 480> audio{};
    int audio_pos = 480;
    int remaining = 0;
    Index next_a = -1;
    Index next_burst = -1;
    Fit anchor;
};
struct VoiceBer {
    std::array<dmr_audio_decoder_frame_stats, 120> history{};
    std::size_t pos = 0;
    uint32_t bit_errors = 0;
    uint32_t bits = 0;

    void observe(const dmr_audio_decoder_frame_stats& stats)
    {
        if (!stats.observed_bits ||
            stats.observed_bits > voice_format.frame_bytes * 8 ||
            stats.estimated_bit_errors > stats.observed_bits) {
            return;
        }
        auto& old = history[pos];
        bit_errors =
            bit_errors - old.estimated_bit_errors + stats.estimated_bit_errors;
        bits = bits - old.observed_bits + stats.observed_bits;
        old = stats;
        pos = (pos + 1) % history.size();
    }
};
class Decoder {
    std::array<float, 4096> samples{};
    std::array<Voice, 3> voices{}; // unknown, TS1, TS2
    dmr::AudioDecoder audio_decoder{voices.size()};
    VoiceBer voice_ber;
    Index now = -1;
    Index stream_start = 0;
    Index grid_start = -1;
    int grid_slot = 0;
    int auto_lane = -1;
    std::array<uint32_t, 10> history{};
    std::array<uint32_t, 8> signs{};
    Fit candidate;
    Fit pending;
    int pending_slot = 0;
    int dibit(Index sample, const Fit& f) const
    {
        double v = (at(sample) - f.offset) / f.step;
        return v >= 0 ? (v >= 2 ? 1 : 0) : (v <= -2 ? 3 : 2);
    }
    // Read the seven interleaved TACT bits of the preceding 12-dibit CACH.
    // Only use parity-clean words as absolute anchors. Short gaps or damaged
    // CACHs can use the slot parity projected from a recent confirmed anchor.
    int cach(Index start, const Fit& f) const
    {
        if (start - stream_start < 660 || now - (start - 660) >= 4096) {
            return 0;
        }
        constexpr int positions[] = {0, 4, 8, 12, 14, 18, 22};
        int bits[7];
        for (int i = 0; i < 7; ++i) {
            Index t = start - 660 + (positions[i] / 2) * symbol;
            int d = dibit(t, f);
            constexpr int levels[] = {1, 3, -1, -3};
            if (std::abs((at(t) - f.offset) / f.step - levels[d]) > .9) {
                return 0;
            }
            bits[i] = (d >> (1 - positions[i] % 2)) & 1;
        }
        int a = bits[0];
        int tc = bits[1];
        int l1 = bits[2];
        int l0 = bits[3];
        if (bits[4] != (a ^ tc ^ l1) || bits[5] != (tc ^ l1 ^ l0) ||
            bits[6] != (a ^ tc ^ l0)) {
            return 0;
        }
        return 1 + tc;
    }
    int slot_for(const Fit& f)
    {
        int mode = f.pattern % 4;
        if (mode >= 2) {
            return mode - 1;
        }
        if (mode == 1) {
            return 0; // ordinary MS sync has no absolute TC
        }
        int current = cach(f.start, f);
        int previous = cach(f.start - 1440, f);
        int predicted = 0;
        if (grid_start >= 0 && f.start - grid_start < 48000) {
            Index delta = f.start - grid_start;
            Index slots = (delta + 720) / 1440;
            if (std::abs(delta - 1440 * slots) <= 25) {
                predicted = slots % 2 ? 3 - grid_slot : grid_slot;
            }
        }
        if (current && (previous == 3 - current || current == predicted ||
                        (!previous && !predicted))) {
            grid_start = f.start;
            grid_slot = current;
            return current;
        }
        return !current ? predicted : 0;
    }
    float at(Index i) const
    {
        return samples[i % samples.size()];
    }
    void search()
    {
        // Screen polarity separately at each of the ten sampling phases.
        // Fit centre and deviation before accepting the correlation peak.
        Index start = now - sync_span;
        if (start - stream_start < 54 * symbol) {
            return;
        }
        for (int pattern = 0; pattern < 8; ++pattern) {
            if (__builtin_popcount((history[now % 10] ^ signs[pattern]) &
                                   0xffffff) > 2) {
                continue;
            }
            double pos = 0;
            double neg = 0;
            double square = 0;
            int positives = 0;
            for (int j = 0; j < 24; ++j) {
                double v = at(start + j * symbol);
                if ((signs[pattern] >> (23 - j)) & 1) {
                    pos += v;
                    ++positives;
                } else {
                    neg += v;
                }
                square += v * v;
            }
            double mean = (pos + neg) / 24;
            double hi = pos / positives;
            double lo = neg / (24 - positives);
            double step = (hi - lo) / 6;
            if (step < 300 || step > 1100) {
                continue;
            }
            double variance = square / 24 - mean * mean;
            double explained =
                (hi - lo) * (hi - lo) * positives * (24 - positives) / 576.;
            double score = explained / std::max(1., variance);
            if (score > .94 * .94 && score > candidate.correlation) {
                candidate = {start, score, (hi + lo) / 2, step, pattern};
            }
        }
    }
    void decode_burst(Voice& v, int lane)
    {
        auto& anchor = v.anchor;
        Index next_burst = v.next_burst;
        int dibits[108];
        double residual = 0;
        for (int j = 0; j < 108; ++j) {
            int index = j < 54 ? j : j + 24;
            double level =
                (at(next_burst + (index - 54) * symbol) - anchor.offset) /
                anchor.step;
            if (!std::isfinite(level)) {
                return;
            }
            int d = level >= 0 ? (level >= 2 ? 1 : 0) : (level <= -2 ? 3 : 2);
            constexpr int levels[] = {1, 3, -1, -3};
            residual += std::pow(level - levels[d], 2);
            dibits[j] = d;
        }
        // A lost RF burst occupies its normal 60 ms of audio time.
        if (residual > 108 * .8 * .8) {
            return;
        }
        if (lane && v.remaining >= 2 && v.remaining <= 5) {
            // Bursts B-E each carry 16 embedded-LC dibits between the EMB halves.
            dmr_slot_event e{};
            e.pattern = 8 + (5 - v.remaining);
            e.slot = lane;
            e.sample = next_burst;
            for (int j = 0; j < 16; ++j) {
                e.dibits[j] = dibit(next_burst + (4 + j) * symbol, anchor);
            }
            events.push_back(e);
        }
        if (audio_decoder) {
            for (int f = 0; f < 3; ++f) {
                uint8_t frame[9]{};
                for (int j = 0; j < 36; ++j) {
                    frame[j / 4] |=
                        uint8_t(dibits[f * 36 + j] << (6 - 2 * (j % 4)));
                }
                auto* pcm = v.audio.data() + voice_format.samples_per_frame * f;
                dmr_audio_decoder_frame_stats stats;
                if (audio_decoder.decode(lane, frame, pcm, stats)) {
                    std::fill_n(pcm, voice_format.samples_per_frame, 0);
                } else {
                    voice_ber.observe(stats);
                }
            }
            v.audio_pos = 0;
        }
        if (selection == DMR_VOICE_BOTH
                ? lane != 0
                : lane == (selection ? selection : auto_lane)) {
            ++bursts;
        }
    }
    void accept(const Fit& f)
    {
        int lane = slot_for(f);
        pending = f;
        pending_slot = lane;
        Voice& v = voices[lane];
        if (f.pattern >= 4) {
            // On the unidentified lane, a data sync in the opposite phase
            // must not terminate an ongoing voice call.
            if (v.next_a >= 0) {
                Index d = std::abs(f.start - v.anchor.start) % slot_pair;
                if (std::min(d, slot_pair - d) < 60) {
                    v.next_a = -1;
                    v.remaining = 0;
                }
            }
            return;
        }
        if (v.next_a >= 0 && std::abs(f.start - v.next_a) > 60) {
            return;
        }
        if (v.next_a < 0 && audio_decoder) {
            audio_decoder.reset(lane);
        }
        v.anchor = f;
        v.next_a = f.start + superframe;
        v.next_burst = f.start;
        v.remaining = 6;
        if (auto_lane < 0) {
            auto_lane = lane;
        }
    }
    void report()
    {
        dmr_slot_event e{};
        e.sample = pending.start;
        e.pattern = pending.pattern;
        e.slot = pending_slot;
        if (e.pattern >= 4) {
            for (int j = 0; j < 132; ++j) {
                e.dibits[j] = dibit(pending.start + (j - 54) * symbol, pending);
            }
        }
        events.push_back(e);
        pending = Fit{};
    }

public:
    int selection = 0;
    std::vector<dmr_slot_event> events;
    uint64_t bursts = 0;
    bool has_audio() const
    {
        return static_cast<bool>(audio_decoder);
    }
    bool ber(double& ratio) const
    {
        if (!voice_ber.bits) {
            return false;
        }
        ratio = double(voice_ber.bit_errors) / voice_ber.bits;
        return true;
    }
    explicit Decoder(bool enable_audio)
    {
        if (enable_audio) {
            audio_decoder.load(voice_format);
        }
        for (int p = 0; p < 8; ++p) {
            for (int j = 0; j < 24; ++j) {
                signs[p] =
                    (signs[p] << 1) | (1 - ((words[p] >> (47 - 2 * j)) & 1));
            }
        }
    }
    void resync()
    {
        stream_start = now + 1;
        grid_start = -1;
        grid_slot = 0;
        auto_lane = -1;
        history.fill(0);
        candidate = {};
        pending = {};
        pending_slot = 0;
        voices = {};
        voice_ber = {};
        events.clear();
        if (audio_decoder) {
            for (std::size_t lane = 0; lane < voices.size(); ++lane) {
                audio_decoder.reset(lane);
            }
        }
    }
    int process(const float* input, int count, int16_t* out)
    {
        events.clear();
        int produced = 0;
        auto sample = [this](int lane) -> int16_t {
            return lane >= 0 && voices[lane].audio_pos < 480
                       ? voices[lane].audio[voices[lane].audio_pos]
                       : 0;
        };
        for (int i = 0; i < count; ++i) {
            ++now;
            samples[now % samples.size()] = input[i];
            auto& mask = history[now % 10];
            mask = (mask << 1) | (input[i] > 0);
            search();
            if (candidate.start >= 0 &&
                now >= candidate.start + sync_span + symbol) {
                accept(candidate);
                candidate = Fit{};
            }
            if (pending.start >= 0 && now == pending.start + burst_tail) {
                report();
            }
            for (int lane = 0; lane < 3; ++lane) {
                Voice& v = voices[lane];
                if (v.next_a >= 0 && now - sync_span > v.next_a + 60) {
                    v.next_a = -1;
                }
                if (v.remaining && now == v.next_burst + burst_tail) {
                    decode_burst(v, lane);
                    v.next_burst += slot_pair;
                    --v.remaining;
                }
            }
            if (auto_lane >= 0 && voices[auto_lane].next_a < 0 &&
                voices[auto_lane].audio_pos >= 480) {
                auto_lane = -1;
            }
            if (auto_lane < 0) {
                for (int lane = 0; lane < 3; ++lane) {
                    if (voices[lane].next_a >= 0) {
                        auto_lane = lane;
                        break;
                    }
                }
            }
            if (now % 6 == 5) {
                if (out) {
                    if (selection == DMR_VOICE_BOTH) {
                        *out++ = sample(1);
                        *out++ = sample(2);
                    } else {
                        *out++ = sample(selection ? selection : auto_lane);
                    }
                    ++produced;
                }
                for (auto& voice : voices) {
                    if (voice.audio_pos < 480) {
                        ++voice.audio_pos;
                    }
                }
            }
        }
        return produced;
    }
};
}
extern "C" {
void* dmr_voice_create(int enable_audio)
{
    return new (std::nothrow) Decoder(enable_audio != 0);
}
int dmr_voice_has_audio(void* p)
{
    return static_cast<Decoder*>(p)->has_audio();
}
void dmr_voice_destroy(void* p)
{
    delete static_cast<Decoder*>(p);
}
void dmr_voice_resync(void* p)
{
    static_cast<Decoder*>(p)->resync();
}
int dmr_voice_process(void* p, const float* hz, int count, int16_t* out)
{
    return static_cast<Decoder*>(p)->process(hz, count, out);
}
uint64_t dmr_voice_bursts(void* p)
{
    return static_cast<Decoder*>(p)->bursts;
}
int dmr_voice_ber(void* p, double* ratio)
{
    return static_cast<Decoder*>(p)->ber(*ratio);
}
}

extern "C" void dmr_voice_select(void* p, int slot)
{
    if (slot >= 0 && slot <= DMR_VOICE_BOTH) {
        static_cast<Decoder*>(p)->selection = slot;
    }
}
extern "C" const dmr_slot_event* dmr_voice_events(void* p, int* count)
{
    const auto& e = static_cast<Decoder*>(p)->events;
    *count = static_cast<int>(e.size());
    return e.data();
}
