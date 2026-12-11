#include "frontend.hpp"

#include <cmath>
#include <cstddef>
#include <stdexcept>

void test_rc_response(double frequency, double expected_gain)
{
    constexpr double pi = 3.14159265358979323846;
    std::vector<float> iq(8000);
    double phase = 0;
    for (unsigned n = 0; n < 4000; ++n) {
        phase +=
            (2 * pi * 1000 / 64000) * std::cos(2 * pi * frequency * n / 64000);
        iq[2 * n] = std::cos(phase);
        iq[2 * n + 1] = std::sin(phase);
    }
    dmr::ChannelFrontend raw(dmr::ReceiveFilter::bypass);
    dmr::ChannelFrontend rc(dmr::ReceiveFilter::rc_05);
    dmr::ChannelBlock a;
    dmr::ChannelBlock b;
    raw.process(iq.data(), iq.size() / 2, a);
    rc.process(iq.data(), iq.size() / 2, b);
    double error = 0;
    double power = 0;
    for (std::size_t n = 1000; n < 2600; ++n) {
        const double input = a.hz[n - 50];
        const double residual = b.hz[n] - expected_gain * input;
        error += residual * residual;
        power += input * input;
    }
    if (std::sqrt(error / power) > .015) {
        throw std::runtime_error("RC frequency response or group delay");
    }
}

void test_native_m17_frontend()
{
    using dmr::ReceiveFilter;
    constexpr std::size_t sample_count = 128;
    std::vector<float> iq(2 * sample_count);
    for (std::size_t n = 0; n < sample_count; ++n) {
        const double angle = n * 2 * std::acos(-1.) * 2000 / 48000;
        const double amplitude = .5 + n / 256.;
        iq[2 * n] = amplitude * std::cos(angle);
        iq[2 * n + 1] = amplitude * std::sin(angle);
    }
    dmr::ChannelFrontend raw(ReceiveFilter::bypass, 48000);
    dmr::ChannelFrontend rrc(ReceiveFilter::rrc_05, 48000);
    dmr::ChannelBlock a;
    dmr::ChannelBlock b;
    raw.process(iq.data(), sample_count, a);
    rrc.process(iq.data(), sample_count, b);
    if (!a.fm64.empty() || !b.fm64.empty() || a.hz.size() != sample_count ||
        b.hz.size() != sample_count || std::abs(a.hz.back() - 2000) > 2) {
        throw std::runtime_error("Native 48 kS/s FM demodulation");
    }
    for (std::size_t n = 0; n < sample_count; ++n) {
        if (b.power[n] != (n < 50 ? 0.f : a.power[n - 50])) {
            throw std::runtime_error("M17 RRC power alignment");
        }
    }
}

int main()
{
    using dmr::ReceiveFilter;
    std::vector<float> iq(8000);
    for (unsigned n = 0; n < 4000; ++n) {
        double angle = n * 2 * 3.141592653589793 * 2000 / 64000;
        const double amplitude = n < 2000 ? .5 + n / 4000. : 1.;
        iq[2 * n] = amplitude * std::cos(angle);
        iq[2 * n + 1] = amplitude * std::sin(angle);
    }
    dmr::ChannelFrontend matched;
    dmr::ChannelFrontend raw(ReceiveFilter::bypass);
    dmr::ChannelFrontend rc(ReceiveFilter::rc_05);
    dmr::ChannelFrontend split;
    dmr::ChannelBlock a;
    dmr::ChannelBlock b;
    dmr::ChannelBlock c;
    dmr::ChannelBlock d;
    matched.process(iq.data(), 4000, a);
    raw.process(iq.data(), 4000, b);
    rc.process(iq.data(), 4000, d);
    if (a.hz.size() != 2967 || std::abs(b.hz.back() - 2000) > 2 ||
        std::abs(a.hz.back() - 2000) > 2 || std::abs(d.hz.back() - 2000) > 2 ||
        d.power != a.power || std::abs(b.power.back() - 1) > .001) {
        throw std::runtime_error("Tone or stream length");
    }
    std::size_t pos = 0;
    for (unsigned n = 0; n < 4000; ++n) {
        split.process(&iq[2 * n], 1, c);
        for (std::size_t k = 0; k < c.hz.size(); ++k, ++pos) {
            if (a.hz[pos] != c.hz[k] || a.power[pos] != c.power[k] ||
                a.power[pos] != (pos < 50 ? 0.f : b.power[pos - 50]) ||
                b.hz[pos] != a.fm48[pos]) {
                throw std::runtime_error("Fragmentation, delay or bypass");
            }
        }
    }
    if (pos != a.hz.size()) {
        throw std::runtime_error("Dropped output");
    }
    dmr::ChannelFrontend switching(ReceiveFilter::bypass);
    constexpr ReceiveFilter filters[] = {
        ReceiveFilter::bypass, ReceiveFilter::rrc, ReceiveFilter::rc_05};
    const dmr::ChannelBlock* references[] = {&b, &a, &d};
    pos = 0;
    for (unsigned n = 0; n < 4000; n += 125) {
        const auto choice = (n / 125) % 3;
        const auto& expected = *references[choice];
        switching.set_receive_filter(filters[choice]);
        switching.process(&iq[2 * n], 125, c);
        for (std::size_t k = 0; k < c.hz.size(); ++k, ++pos) {
            if (c.hz[k] != expected.hz[pos] ||
                c.power[k] != expected.power[pos]) {
                throw std::runtime_error("Live receive filter switch");
            }
        }
    }
    if (pos != a.hz.size()) {
        throw std::runtime_error("Receive filter switch dropped output");
    }
    test_rc_response(1000, 1.);
    test_rc_response(2400, .5);
    test_rc_response(4200, 0.);
    test_native_m17_frontend();
}
