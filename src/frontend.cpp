#include "frontend.hpp"

#include "taps.hpp"

#include <cmath>
#include <cstddef>
#include <numeric>
#include <stdexcept>
#include <utility>

namespace dmr {
namespace {
const std::array<float, 101> rc_taps = [] {
    // Sample the RC pulse at ten samples per symbol, from -5 T to +5 T.
    constexpr double pi = 3.14159265358979323846;
    std::array<double, 101> pulse{};
    pulse[50] = 1.;
    for (int sample = 1; sample <= 50; ++sample) {
        // All noncentral symbol instants are zeros, including the limit at ±T.
        if (sample % 10 == 0) {
            continue;
        }
        const double t = sample / 10.;
        const double value =
            std::sin(pi * t) * std::cos(pi * .5 * t) / (pi * t * (1. - t * t));
        pulse[50 + sample] = pulse[50 - sample] = value;
    }
    const double sum = std::accumulate(pulse.begin(), pulse.end(), 0.);
    std::array<float, 101> taps{};
    for (std::size_t i = 0; i < taps.size(); ++i) {
        taps[i] = static_cast<float>(pulse[i] / sum);
    }
    return taps;
}();

const std::array<float, 101> rrc_05_taps = [] {
    constexpr double pi = 3.14159265358979323846;
    std::array<float, 101> taps{};
    taps[50] = .5 + 2 / pi;
    for (int i = 1; i <= 50; ++i) {
        const double t = i / 10.;
        const double value =
            i == 5 ? (1 + 2 / pi) / (2 * std::sqrt(2.))
                   : (std::sin(pi * t / 2) + 2 * t * std::cos(1.5 * pi * t)) /
                         (pi * t * (1 - 4 * t * t));
        taps[50 - i] = taps[50 + i] = value;
    }
    // At ten samples per symbol, use the matched-filter gain for unit
    // symbol amplitudes after the transmit and receive filters.
    const double scale = std::sqrt(
        10 * std::inner_product(taps.begin(), taps.end(), taps.begin(), 0.));
    for (auto& tap : taps) {
        tap /= scale;
    }
    return taps;
}();
}

ChannelFrontend::ChannelFrontend(ReceiveFilter filter, int rate)
    : input_rate(rate),
      hz_scale(rate == 64000 ? 10185.9163578813f : 7639.43726841098f)
{
    if (rate != 64000 && rate != 48000) {
        throw std::invalid_argument("Channel IQ rate must be 48000 or 64000");
    }
    set_receive_filter(filter);
}

void ChannelFrontend::set_receive_filter(ReceiveFilter filter)
{
    switch (filter) {
    case ReceiveFilter::rrc:
        filter_taps = rrc_taps;
        break;
    case ReceiveFilter::rc_05:
        filter_taps = rc_taps.data();
        break;
    case ReceiveFilter::bypass:
        filter_taps = nullptr;
        break;
    case ReceiveFilter::rrc_05:
        filter_taps = rrc_05_taps.data();
        break;
    }
}

void ChannelFrontend::filter_sample(float hz, float power, ChannelBlock& out)
{
    out.fm48.push_back(hz);
    // Keep both histories current so switching paths needs no warmup.
    history[filter_write] = history[filter_write + 101] = hz;
    filter_write = (filter_write + 1) % 101;
    const float delayed_power = std::exchange(delay[delay_write], power);
    delay_write = (delay_write + 1) % 50;
    if (filter_taps) {
        hz = std::inner_product(history.begin() + filter_write,
                                history.begin() + filter_write + 101,
                                filter_taps,
                                0.f);
        power = delayed_power;
    }
    out.hz.push_back(hz);
    out.power.push_back(power);
}

void ChannelFrontend::process(const float* iq,
                              std::size_t pairs,
                              ChannelBlock& out,
                              std::vector<float>* prefilter_power)
{
    out.fm64.clear();
    out.fm48.clear();
    out.hz.clear();
    out.power.clear();
    if (prefilter_power) {
        prefilter_power->clear();
    }
    for (std::size_t n = 0; n < pairs; ++n) {
        float i = iq[2 * n];
        float q = iq[2 * n + 1];
        float re = i * prev_i + q * prev_q;
        float im = q * prev_i - i * prev_q;
        float freq =
            (im == 0 && re == 0) ? 0 : std::atan2(im, re) * hz_scale;
        prev_i = i;
        prev_q = q;
        if (input_rate == 48000) {
            const float p = i * i + q * q;
            if (prefilter_power) {
                prefilter_power->push_back(p);
            }
            filter_sample(freq, p, out);
            continue;
        }
        out.fm64.push_back(freq);
        // The resampler waits one sample beyond the 44-sample dot product.
        // Evaluate before writing that lookahead sample. Mirrored rings keep FIRs contiguous.
        if (--until_output == 0) {
            float h = 0;
            float p = 0;
            for (unsigned k = 0; k < 44; ++k) {
                float tap = resampler_taps[phase + 3 * (43 - k)];
                h += fm[write + k] * tap;
                p += mag[write + k] * tap;
            }
            phase += 4;
            until_output = phase / 3;
            phase %= 3;
            if (prefilter_power) {
                prefilter_power->push_back(p);
            }
            filter_sample(h, p, out);
        }
        fm[write] = fm[write + 44] = freq;
        mag[write] = mag[write + 44] = i * i + q * q;
        write = (write + 1) % 44;
    }
}
}
