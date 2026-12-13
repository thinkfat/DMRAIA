#include "fm_residual.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
void require(bool accepted, int line)
{
    if (!accepted) {
        std::fprintf(stderr, "FM residual check failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(condition) require((condition), __LINE__)

double independent_wave(double n)
{
    return 650 * std::sin(.19 * n + .4) + 850 * std::cos(.42 * n) +
           330 * std::sin(.29 * n - .11);
}
}

int main()
{
    const auto dmr = dmr::fm_reference_profile(dmr::Protocol::dmr);
    const auto m17 = dmr::fm_reference_profile(dmr::Protocol::m17);
    CHECK(dmr.rolloff == .2 && dmr.half_span_symbols == 5 && dmr.inner_hz() == 648);
    CHECK(m17.rolloff == .5 && m17.half_span_symbols == 4 && m17.inner_hz() == 800);
    constexpr double delay = 1.375;
    constexpr double offset = -453;
    constexpr double gain = .84;
    std::vector<float> x(4096), y(x.size());
    std::vector<uint8_t> valid(x.size(), 1);
    for (std::size_t i = 0; i < x.size(); ++i) {
        x[i] = independent_wave(i);
        y[i] = offset + gain * independent_wave(i - delay);
        if (i > 1200 && i < 1400) {
            y[i] = 9000;
            valid[i] = 0;
        }
    }
    const auto fit = dmr::fit_fm_reference(y, x, valid, 8);
    CHECK(fit && fit->rms_hz < 1);
    CHECK(std::abs(fit->delay_samples - delay) < .005);
    CHECK(std::abs(fit->gain - gain) < .001 && std::abs(fit->offset_hz - offset) < 1);
    for (auto& sample : y) {
        sample = std::min(sample, 250.f);
    }
    const auto clipped = dmr::fit_fm_reference(y, x, valid, 8);
    CHECK(clipped && clipped->rms_hz > 100 && clipped->gain < gain);
    std::fill(valid.begin(), valid.end(), 0);
    CHECK(!dmr::fit_fm_reference(y, x, valid, 8));
}
