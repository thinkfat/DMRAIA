#pragma once
#include <complex>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace dmr {
// Positive offset means tuner frequency minus assigned channel frequency, in Hz.
class RawFrontend {
public:
    static constexpr int output_rate = 64000;
    static constexpr int wide_cutoff_hz = 21000;
    static constexpr int wide_transition_hz = 4000;
    static constexpr int narrow_transition_hz = 2500;
    static constexpr int min_rate = 225001;
    static constexpr int max_rate = 3200000;
    static constexpr bool valid_rate(int rate)
    {
        return (rate >= min_rate && rate <= 300000) ||
               (rate >= 900001 && rate <= max_rate);
    }
    static constexpr bool valid_offset(int rate, int offset)
    {
        return 2 * std::int64_t(offset) + 48000 < rate &&
               48000 - 2 * std::int64_t(offset) < rate;
    }
    RawFrontend(int rate, int offset_hz, int bandwidth_hz = 12000);
    // Interleaved I,Q in all buffers. Empty blocks preserve all stream state.
    void process(const float* input,
                 std::size_t pairs,
                 std::vector<float>& channel,
                 std::vector<float>* wide = nullptr);
    void set_bandwidth(int hz);
    int delay_input_samples() const
    {
        return channel_taps.size() / 2;
    }

private:
    std::vector<float> channel_taps;
    std::vector<float> wide_taps;
    std::vector<std::vector<float>> channel_phases;
    std::vector<std::vector<float>> wide_phases;
    std::vector<float> ring_i;
    std::vector<float> ring_q;
    std::vector<std::complex<float>> oscillator;
    std::size_t cursor = 0;
    std::size_t phase = 0;
    const int input_rate;
    int countdown = 0;
    int output_lag = 0;
    void filter(const std::vector<float>& taps,
                std::vector<float>& output) const;
    void filter_fractional(const std::vector<std::vector<float>>& phases,
                           std::vector<float>& output) const;
};
}
