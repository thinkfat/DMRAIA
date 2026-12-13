#include "modulation.hpp"
#include "protocol.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numeric>
#include <stdexcept>

void check(bool value)
{
    if (!value) {
        throw std::runtime_error("Modulation regression");
    }
}
void check_tones(const std::array<double, 4>& expected,
                 double offset,
                 double asymmetry)
{
    dmr::Modulation modulation;
    constexpr int counts[] = {48, 64, 80, 64};
    for (std::size_t i = 0; i < expected.size(); ++i) {
        for (int j = 0; j < counts[i]; ++j) {
            modulation.symbol(float(offset + expected[i] + (j % 2 ? 12 : -12)));
        }
    }
    const auto& reading = modulation.reading();
    check(reading.valid && reading.tones.has_value());
    const auto& tones = *reading.tones;
    check(tones.center_hz() == offset && tones.asymmetry_hz() == asymmetry);
    for (std::size_t i = 0; i < expected.size(); ++i) {
        check(tones.hz[i] - tones.center_hz() == expected[i]);
    }
}
void check_level_fit()
{
    for (auto protocol : {dmr::Protocol::dmr, dmr::Protocol::m17}) {
        const auto nominal = dmr::nominal_inner_hz(protocol);
        for (auto gain : {.8, 1., 1.2}) {
            for (auto offset : {-1000., 0., 1000.}) {
                std::array<dmr::LevelMoments, 4> levels;
                for (std::size_t i = 0; i < levels.size(); ++i) {
                    for (std::size_t n = 0; n < i + 2; ++n) {
                        levels[i].add(offset + gain * (2 * int(i) - 3) * nominal);
                    }
                }
                const auto fit = dmr::analyze_levels(levels, nominal, 15);
                check(fit.gain && std::abs(*fit.gain - gain) <= 1e-6);
                check(fit.offset_hz && std::abs(*fit.offset_hz - offset) <= .01);
                check(fit.nonlinearity_rms_hz &&
                      *fit.nonlinearity_rms_hz <= .01);
                for (std::size_t i = 0; i < fit.spacing_hz.size(); ++i) {
                    check(fit.spacing_hz[i] &&
                          std::abs(*fit.spacing_hz[i] - 2 * nominal * gain) <= .01);
                    check(!fit.separation[i]);
                }
                for (auto error : fit.residual_hz) {
                    check(error && std::abs(*error) <= .01);
                }
            }
        }
    }

    std::array<dmr::LevelMoments, 4> db0fda;
    constexpr double screenshot[] = {-1921.4, -917.3, 624.7, 2214.0};
    for (std::size_t i = 0; i < db0fda.size(); ++i) {
        db0fda[i].add(screenshot[i]);
    }
    const auto fit = dmr::analyze_levels(db0fda, 648, 14);
    check(fit.gain && std::abs(*fit.gain - 1.2081) <= .001);
    check(fit.residual_hz[0] && std::abs(*fit.residual_hz[0] - 569) <= 1);
    constexpr double gaps[] = {1004.1, 1542, 1589.3};
    for (std::size_t i = 0; i < 3; ++i) {
        check(fit.spacing_hz[i] && std::abs(*fit.spacing_hz[i] - gaps[i]) <= .1);
        check(!fit.separation[i]);
    }
    db0fda[0] = {};
    check(!dmr::analyze_levels(db0fda, 648, 15).gain);
    const auto partial = dmr::analyze_levels(db0fda, 648, 6);
    check(partial.gain && partial.fit_count == 2 &&
          !partial.nonlinearity_rms_hz && !partial.residual_hz[0] &&
          partial.residual_hz[3]);
    check(!dmr::analyze_levels(db0fda, 648, 2).gain);
    std::swap(db0fda[1], db0fda[2]);
    check(!dmr::analyze_levels(db0fda, 648, 6).gain);
}

void check_level_window()
{
    dmr::LevelAnalysis analysis;
    analysis.configure(256);
    constexpr int counts[] = {48, 64, 80, 64};
    std::vector<float> symbols;
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < counts[i]; ++j) {
            symbols.push_back(1000 + (2 * i - 3) * 648 + (j % 2 ? 12 : -12));
        }
    }
    unsigned windows = 0;
    analysis.consume(symbols, {128}, [&](const auto&) { ++windows; });
    check(!windows && !analysis.reading());
    analysis.reset();
    analysis.consume(symbols, {}, [&](const auto& reading) {
        check(reading.classified && reading.window_symbols == symbols.size());
        const auto fit = dmr::analyze_levels(reading.levels, 648, 15);
        check(fit.gain && std::abs(*fit.gain - 1) <= 1e-6);
        for (std::size_t i = 0; i < reading.levels.size(); ++i) {
            const auto& level = reading.levels[i];
            const double expected =
                12 * std::sqrt(double(counts[i]) / (counts[i] - 1));
            check(level.count == unsigned(counts[i]) && level.deviation() &&
                  std::abs(*level.deviation() - expected) < 1e-8);
        }
        check(fit.separation[0] &&
              std::abs(*fit.separation[0] - 1296 /
                  (*reading.levels[0].deviation() +
                   *reading.levels[1].deviation())) < 1e-8);
        ++windows;
    });
    check(windows == 1 && analysis.reading());
    analysis.configure(512);
    check(!analysis.reading());
    analysis.consume(symbols, {}, [&](const auto&) { ++windows; });
    check(windows == 1);
}

int main()
{
    check_level_fit();
    check_level_window();
    dmr::Modulation m;
    for (int i = 0; i < 256; ++i) {
        check(m.symbol(400 + (2 * (i % 4) - 3) * 648) == (i == 255));
    }
    auto r = m.reading();
    check(r.valid && r.display_center == 400 && r.inner == 648 &&
          r.outer() == 1944 && r.rms == 0);
    check(r.tones && r.tones->center_hz() == 400 &&
          r.tones->asymmetry_hz() == 0);
    check_tones({-2100, -620, 820, 1900}, 0, 200);
    check_tones({-2100, -620, 820, 1900}, 750, 200);
    check_tones({-1900, -820, 620, 2100}, -750, -200);
    check_tones({-2100, -540, 540, 2100}, 400, 0);
    auto hist = m.histogram();
    for (int level : {-1944, -648, 648, 1944}) {
        check(hist[int((3500 + level) / 43.75)] == 64);
    }
    for (int i = 0; i < 512; ++i) {
        m.symbol(100);
    }
    check(!m.reading().valid);
    check(m.reading().tones.has_value());
    const auto held_tones = m.reading().tones->hz;
    double center = m.reading().display_center;
    for (int i = 0; i < 256; ++i) {
        m.symbol(100);
    }
    check(m.reading().display_center == center);
    check(m.reading().tones && m.reading().tones->hz == held_tones);
    hist = m.histogram(false);
    check(hist[82] == 512);
    std::array<float, 480> frame{};
    for (int i = 0; i < 10; ++i) {
        m.eye(frame);
    }
    auto pixels = m.eye_density(false);
    check(pixels[150 * 480 + 456] == 200 && pixels[150 * 480 + 457] == 0);
    check(std::accumulate(pixels.begin(), pixels.end(), 0u) == 457 * 200);
    dmr::Modulation edges;
    edges.symbol(-4000);
    edges.symbol(4000);
    edges.symbol(4001);
    auto expanded = edges.histogram(false, 4000);
    check(expanded.front() == 1 && expanded.back() == 1);
    check(std::accumulate(expanded.begin(), expanded.end(), 0u) == 2);
    frame.fill(4000);
    edges.eye(frame);
    check(edges.eye_density(false, 4000)[0] == 24);
    check(edges.eye_density(false, 5000)[30 * 480] == 24);

    dmr::Modulation limited(25);
    frame.fill(4000);
    limited.eye(frame);
    frame.fill(-4000);
    limited.eye(frame);
    auto latest = limited.eye_density(false, 4000);
    check(latest[0] == 1 && latest[299 * 480] == 24);

    dmr::Modulation extended(250);
    for (int i = 0; i < 11; ++i) {
        extended.eye(frame);
    }
    check(extended.eye_density(false, 4000)[299 * 480] == 250);
}
