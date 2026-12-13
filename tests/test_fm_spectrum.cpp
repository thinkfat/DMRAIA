#include "fm_spectrum.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numeric>

namespace {
constexpr int rate = dmr::FmMeasurement::rate;
constexpr double tau = 6.2831853071795864769;
constexpr double fundamental_rms = 1000 / 1.4142135623730950488;

void require(bool accepted, int line)
{
    if (!accepted) {
        std::fprintf(stderr, "FM spectrum check failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(condition) require((condition), __LINE__)

bool near(std::optional<double> actual, double expected, double tolerance)
{
    if (!actual || std::abs(*actual - expected) > tolerance) {
        std::fprintf(stderr, "got %g, expected %g ± %g\n", actual.value_or(NAN),
                     expected, tolerance);
        return false;
    }
    return true;
}

void feed(dmr::FmSpectrumAnalyzer& analyzer, int n, double hz, bool distorted,
          uint64_t first = 0, uint64_t segment = 1)
{
    for (int i = 0; i < n; ++i) {
        const auto phase = tau * hz * (first + i) / rate;
        const auto harmonics = distorted ? 50 * std::cos(2 * phase + 1.1) +
                                            20 * std::sin(3 * phase - 0.7) : 0;
        const auto value = 425 + 1000 * std::sin(phase) + harmonics;
        analyzer.push({float(value), segment}, first + i);
    }
}

void check_thd()
{
    const dmr::FmSettings fm{dmr::FmPath::wide, 1100, 10000, -75};
    const dmr::FmBandwidth wide{42000, 19000, 18000};
    const dmr::FmSpectrumConfig cfg;
    for (auto hz : {86.0 * rate / cfg.bins, 1000.0, 1003.7}) {
        for (auto manual : {false, true}) {
            auto config = cfg;
            config.fundamental_hz = manual ? hz : 0;
            dmr::FmSpectrumAnalyzer analyzer(config, fm, wide);
            feed(analyzer, cfg.bins, hz, true);
            auto* reading = analyzer.reading();
            CHECK(reading && reading->highest_harmonic == 10);
            CHECK(near(reading->fundamental_hz, hz, 0.1));
            CHECK(near(reading->harmonics[0].rms_hz, fundamental_rms, 1));
            CHECK(near(reading->thd_percent, std::sqrt(29.0), 0.1));
            CHECK(near(reading->harmonics[1].dbc, -26.0206, 0.3));
            CHECK(near(reading->harmonics[2].dbc, -33.9794, 0.3));
            CHECK(!reading->bandwidth_limited);
        }
        dmr::FmSpectrumAnalyzer pure(cfg, fm, wide);
        feed(pure, cfg.bins, hz, false);
        CHECK(pure.reading() && near(pure.reading()->thd_percent, 0, 0.1));
    }

    dmr::FmSpectrumAnalyzer limited(cfg, fm, {12000, 5000, 18000});
    feed(limited, cfg.bins, 1000, true);
    auto* r = limited.reading();
    CHECK(r && r->bandwidth_limited && r->highest_harmonic == 3);
    CHECK(near(r->thd_percent, std::sqrt(29.0), 0.1));
    for (int h = 3; h < cfg.harmonics; ++h) {
        CHECK(!r->harmonics[h].rms_hz && !r->harmonics[h].dbc);
    }
    dmr::FmSpectrumAnalyzer no_harmonics(cfg, fm, {5800, 2900, 18000});
    feed(no_harmonics, cfg.bins, 1000, true);
    CHECK(no_harmonics.reading() && no_harmonics.reading()->highest_harmonic == 1 &&
          !no_harmonics.reading()->thd_percent);
}

void check_normalization()
{
    const dmr::FmSettings fm{};
    const dmr::FmBandwidth bandwidth{42000, 19000, 18000};
    dmr::FmSpectrumConfig cfg;
    for (auto window : {dmr::FftWindow::rectangular, dmr::FftWindow::hann,
                        dmr::FftWindow::hamming, dmr::FftWindow::blackman,
                        dmr::FftWindow::blackman_harris}) {
        cfg.window = window;
        cfg.remove_dc = true;
        constexpr int bin = 128;
        const auto freq = bin * double(rate) / cfg.bins;
        dmr::FmSpectrumAnalyzer analyzer(cfg, fm, bandwidth);
        feed(analyzer, cfg.bins, freq, false);
        const auto& r = *analyzer.reading();
        CHECK(near(std::sqrt(r.bin_rms_squared_hz2[bin]), fundamental_rms, 0.01));
        const auto power = std::accumulate(r.bin_rms_squared_hz2.begin(),
                                          r.bin_rms_squared_hz2.end(), 0.0);
        CHECK(near(power * r.bin_hz / r.enbw_hz, fundamental_rms * fundamental_rms, 15));
        if (window == dmr::FftWindow::hann) {
            CHECK(near(r.coherent_gain, (cfg.bins - 1) / (2.0 * cfg.bins), 1e-10));
            CHECK(near(r.enbw_hz / r.bin_hz, 1.5 * cfg.bins / (cfg.bins - 1), 1e-10));
        }
    }

    for (bool remove : {false, true}) {
        cfg.remove_dc = remove;
        cfg.window = dmr::FftWindow::rectangular;
        dmr::FmSpectrumAnalyzer dc(cfg, fm, bandwidth);
        for (int i = 0; i < cfg.bins; ++i) {
            dc.push({425, 1}, i);
        }
        const auto& d = *dc.reading();
        CHECK(near(d.dc_hz, 425, 1e-10));
        CHECK(near(std::sqrt(d.bin_rms_squared_hz2.front()), remove ? 0 : 425, 1e-10));
        CHECK(!d.fundamental_hz && !d.thd_percent);

        dmr::FmSpectrumAnalyzer nyquist(cfg, fm, bandwidth);
        for (int i = 0; i < cfg.bins; ++i) {
            nyquist.push({i % 2 ? -500.f : 500.f, 1}, i);
        }
        CHECK(near(std::sqrt(nyquist.reading()->bin_rms_squared_hz2.back()), 500, 1e-10));
        CHECK(!nyquist.reading()->fundamental_hz);
    }
}

void check_windows()
{
    dmr::FmSpectrumConfig cfg;
    cfg.averages = 3;
    dmr::FmSpectrumAnalyzer analyzer(cfg, {}, {42000, 19000, 18000});
    uint64_t index = 0;
    for (int i = 1; i <= 4; ++i) {
        feed(analyzer, cfg.bins, 1000, false, index);
        index += cfg.bins;
        const auto* r = analyzer.reading();
        CHECK(r && r->averages == (i - 1) % 3 + 1);
        CHECK(r->end_sample == index && r->first_sample == index - r->averages * cfg.bins);
    }
    feed(analyzer, cfg.bins, 1100, false, index);
    index += cfg.bins;
    CHECK(analyzer.reading()->averages == 1);
    CHECK(analyzer.push({0, 0}, index++));
    CHECK(!analyzer.reading());
    feed(analyzer, cfg.bins - 1, 1000, false, index, 2);
    CHECK(!analyzer.reading());
    const auto after_gap = index + cfg.bins + 37;
    feed(analyzer, cfg.bins, 1000, false, after_gap, 2);
    CHECK(analyzer.reading() && analyzer.reading()->first_sample == after_gap &&
          analyzer.reading()->segment == 2 && analyzer.reading()->averages == 1);
}
}

int main()
{
    check_thd();
    check_normalization();
    check_windows();
}
