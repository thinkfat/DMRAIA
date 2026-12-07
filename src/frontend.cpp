#include "frontend.hpp"

#include "taps.hpp"

#include <cmath>
#include <cstddef>
#include <numeric>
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
}

ChannelFrontend::ChannelFrontend(ReceiveFilter filter)
{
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
    }
}

void ChannelFrontend::process(const float* iq,
                              std::size_t pairs,
                              ChannelBlock& out)
{
    out.fm64.clear();
    out.fm48.clear();
    out.hz.clear();
    out.power.clear();
    for (std::size_t n = 0; n < pairs; ++n) {
        float i = iq[2 * n];
        float q = iq[2 * n + 1];
        float re = i * prev_i + q * prev_q;
        float im = q * prev_i - i * prev_q;
        float freq =
            (im == 0 && re == 0) ? 0 : std::atan2(im, re) * 10185.9163578813f;
        prev_i = i;
        prev_q = q;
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
            out.fm48.push_back(h);
            // Keep both histories current so switching paths needs no warmup.
            history[filter_write] = history[filter_write + 101] = h;
            filter_write = (filter_write + 1) % 101;
            const float delayed_power = std::exchange(delay[delay_write], p);
            delay_write = (delay_write + 1) % 50;
            if (filter_taps) {
                h = std::inner_product(history.begin() + filter_write,
                                       history.begin() + filter_write + 101,
                                       filter_taps,
                                       0.f);
                p = delayed_power;
            }
            out.hz.push_back(h);
            out.power.push_back(p);
        }
        fm[write] = fm[write + 44] = freq;
        mag[write] = mag[write + 44] = i * i + q * q;
        write = (write + 1) % 44;
    }
}
}
