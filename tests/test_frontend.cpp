#include "frontend.hpp"

#include <cmath>
#include <cstddef>
#include <stdexcept>

int main()
{
    std::vector<float> iq(8000);
    for (unsigned n = 0; n < 4000; ++n) {
        double angle = n * 2 * 3.141592653589793 * 2000 / 64000;
        const double amplitude = n < 2000 ? .5 + n / 4000. : 1.;
        iq[2 * n] = amplitude * std::cos(angle);
        iq[2 * n + 1] = amplitude * std::sin(angle);
    }
    dmr::ChannelFrontend matched;
    dmr::ChannelFrontend raw(false);
    dmr::ChannelFrontend split;
    dmr::ChannelBlock a;
    dmr::ChannelBlock b;
    dmr::ChannelBlock c;
    matched.process(iq.data(), 4000, a);
    raw.process(iq.data(), 4000, b);
    if (a.hz.size() != 2967 || std::abs(b.hz.back() - 2000) > 2 ||
        std::abs(a.hz.back() - 2000) > 2 ||
        std::abs(b.power.back() - 1) > .001) {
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
    dmr::ChannelFrontend switching(false);
    pos = 0;
    for (unsigned n = 0; n < 4000; n += 125) {
        const bool filtered = (n / 125) % 2;
        const auto& expected = filtered ? a : b;
        switching.set_matched_filter(filtered);
        switching.process(&iq[2 * n], 125, c);
        for (std::size_t k = 0; k < c.hz.size(); ++k, ++pos) {
            if (c.hz[k] != expected.hz[pos] ||
                c.power[k] != expected.power[pos]) {
                throw std::runtime_error("Live RRC switch");
            }
        }
    }
    if (pos != a.hz.size()) {
        throw std::runtime_error("RRC switch dropped output");
    }
}
