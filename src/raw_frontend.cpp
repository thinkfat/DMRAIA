#include "raw_frontend.hpp"

#include <cmath>
#include <cstddef>
#include <numeric>
#include <stdexcept>

namespace dmr {
namespace {
constexpr int fractional_phases = 32;

std::vector<float>
lowpass(int rate, double cutoff, int transition, double shift = 0)
{
    // Hamming-window firdes.low_pass, attenuation 53 dB, odd number of taps.
    int count = int(53. * rate / (22. * transition)) | 1;
    int mid = count / 2;
    std::vector<float> taps(count);
    const double pi = std::acos(-1.);
    for (int i = 0; i < count; ++i) {
        const double n = i - mid + shift;
        double sinc = n ? std::sin(2 * pi * cutoff * n / rate) / (pi * n)
                        : 2. * cutoff / rate;
        taps[i] =
            sinc * (.54 - .46 * std::cos(2 * pi * (i + shift) / (count - 1)));
    }
    double sum = std::accumulate(taps.begin(), taps.end(), 0.);
    for (auto& x : taps) {
        x /= sum;
    }
    return taps;
}
std::vector<std::vector<float>> fractional_filters(
    int rate, double cutoff, int transition, const std::vector<float>& centered)
{
    if (rate % RawFrontend::output_rate == 0) {
        return {};
    }
    std::vector<std::vector<float>> filters;
    filters.reserve(fractional_phases + 1);
    filters.push_back(centered);
    for (int phase = 1; phase <= fractional_phases; ++phase) {
        filters.push_back(lowpass(
            rate, cutoff, transition, double(phase) / fractional_phases));
    }
    return filters;
}
}
RawFrontend::RawFrontend(int rate, int offset, int bw)
    : input_rate(rate)
{
    if (!valid_rate(rate)) {
        throw std::invalid_argument(
            "Raw rate must be 225001–300000 or 900001–3200000 S/s");
    }
    if (!valid_offset(rate, offset)) {
        throw std::invalid_argument(
            "Channel and wide analysis band must fit inside raw Nyquist interval");
    }
    set_bandwidth(bw);
    wide_taps = lowpass(rate, wide_cutoff_hz, wide_transition_hz);
    wide_phases = fractional_filters(rate, wide_cutoff_hz, wide_transition_hz, wide_taps);
    ring_i.resize(2 * channel_taps.size());
    ring_q.resize(2 * channel_taps.size());
    int divisor = std::gcd(offset, rate);
    int period = rate / divisor;
    oscillator.resize(period);
    const double turn = 2 * std::acos(-1.);
    for (int k = 0; k < period; ++k) {
        auto cycles = (static_cast<long long>(k) * (offset / divisor)) % period;
        oscillator[k] = std::polar(1., turn * cycles / period);
    }
}
void RawFrontend::set_bandwidth(int hz)
{
    if (hz < 6000 || hz > 16000) {
        throw std::invalid_argument("Channel bandwidth must be 6000..16000 Hz");
    }
    channel_taps = lowpass(input_rate, hz / 2., narrow_transition_hz);
    channel_phases =
        fractional_filters(input_rate, hz / 2., narrow_transition_hz, channel_taps);
}
// GCC generates a baseline implementation and selects AVX2 only on capable CPUs.
#if defined(__GNUC__) && !defined(__clang__) && defined(__x86_64__) &&         \
    defined(__ELF__)
__attribute__((target_clones("avx2", "default")))
#endif
void RawFrontend::filter(const std::vector<float>& taps,
                         std::vector<float>& output) const
{
    // Align both symmetric FIRs on the same input sample.
    const std::size_t start = cursor + (channel_taps.size() - taps.size()) / 2;
    const float* i = ring_i.data() + start;
    const float* q = ring_q.data() + start;
    const std::size_t mid = taps.size() / 2;
    const std::size_t last = 2 * mid;
    // Independent lanes let the compiler vectorize both FIR dot products
    // without fast-math or a target-specific instruction set.
    constexpr std::size_t lanes = 8;
    float part_i[lanes]{};
    float part_q[lanes]{};
    std::size_t k = 0;
    for (; k + lanes <= mid; k += lanes) {
        for (std::size_t lane = 0; lane < lanes; ++lane) {
            std::size_t n = k + lane;
            part_i[lane] += (i[n] + i[last - n]) * taps[n];
            part_q[lane] += (q[n] + q[last - n]) * taps[n];
        }
    }
    float sum_i = i[mid] * taps[mid];
    float sum_q = q[mid] * taps[mid];
    for (std::size_t lane = 0; lane < lanes; ++lane) {
        sum_i += part_i[lane];
        sum_q += part_q[lane];
    }
    for (; k < mid; ++k) {
        sum_i += (i[k] + i[last - k]) * taps[k];
        sum_q += (q[k] + q[last - k]) * taps[k];
    }
    output.push_back(sum_i);
    output.push_back(sum_q);
}
#if defined(__GNUC__) && !defined(__clang__) && defined(__x86_64__) &&         \
    defined(__ELF__)
__attribute__((target_clones("avx2", "default")))
#endif
void RawFrontend::filter_fractional(
    const std::vector<std::vector<float>>& phases,
    std::vector<float>& output) const
{
    // Interpolate the phase bank at the exact position of the 64 kS/s clock.
    const int position = output_lag * fractional_phases;
    const int phase = position / output_rate;
    const float fraction = float(position % output_rate) / output_rate;
    const auto& lower = phases[phase];
    const auto& upper = phases[phase + 1];
    const std::size_t start = cursor + (channel_taps.size() - lower.size()) / 2;
    const float* i = ring_i.data() + start;
    const float* q = ring_q.data() + start;
    constexpr std::size_t lanes = 8;
    float part_i[lanes]{};
    float part_q[lanes]{};
    std::size_t k = 0;
    for (; k + lanes <= lower.size(); k += lanes) {
        for (std::size_t lane = 0; lane < lanes; ++lane) {
            const std::size_t tap = k + lane;
            const float coefficient =
                lower[tap] + fraction * (upper[tap] - lower[tap]);
            part_i[lane] += i[tap] * coefficient;
            part_q[lane] += q[tap] * coefficient;
        }
    }
    float sum_i = 0;
    float sum_q = 0;
    for (std::size_t lane = 0; lane < lanes; ++lane) {
        sum_i += part_i[lane];
        sum_q += part_q[lane];
    }
    for (; k < lower.size(); ++k) {
        const float coefficient = lower[k] + fraction * (upper[k] - lower[k]);
        sum_i += i[k] * coefficient;
        sum_q += q[k] * coefficient;
    }
    output.push_back(sum_i);
    output.push_back(sum_q);
}
void RawFrontend::process(const float* input,
                          std::size_t pairs,
                          std::vector<float>& channel,
                          std::vector<float>* wide)
{
    channel.clear();
    const std::size_t outputs =
        pairs > std::size_t(countdown)
            ? 1 + ((pairs - 1 - countdown) * output_rate + output_lag) /
                      input_rate
            : 0;
    channel.reserve(2 * outputs);
    if (wide) {
        wide->clear();
        wide->reserve(2 * outputs);
    }
    const std::size_t size = channel_taps.size();
    for (std::size_t j = 0; j < pairs; ++j) {
        auto mixed = std::complex<float>(input[2 * j], input[2 * j + 1]) *
                     oscillator[phase];
        if (++phase == oscillator.size()) {
            phase = 0;
        }
        ring_i[cursor] = ring_i[cursor + size] = mixed.real();
        ring_q[cursor] = ring_q[cursor + size] = mixed.imag();
        if (++cursor == size) {
            cursor = 0;
        }
        if (countdown == 0) {
            if (output_lag) {
                filter_fractional(channel_phases, channel);
                if (wide) {
                    filter_fractional(wide_phases, *wide);
                }
            } else {
                filter(channel_taps, channel);
                if (wide) {
                    filter(wide_taps, *wide);
                }
            }
            // Schedule the earliest input sample at or after the next output time.
            const int next = input_rate - output_lag;
            countdown = (next + output_rate - 1) / output_rate;
            output_lag = countdown * output_rate - next;
        }
        --countdown;
    }
}
}
