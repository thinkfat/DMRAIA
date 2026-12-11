#include "spectrum.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <random>
#include <stdexcept>

#define check(value)                                                           \
    do {                                                                       \
        if (!(value))                                                          \
            throw std::runtime_error(#value);                                  \
    } while (false)
static void check_fft_options()
{
    using dmr::FftWindow;
    constexpr std::array windows = {FftWindow::rectangular,
                                    FftWindow::hann,
                                    FftWindow::hamming,
                                    FftWindow::blackman,
                                    FftWindow::blackman_harris};
    constexpr double side_bins[] = {-160, -6, -7.4, -4.5, -3.3};
    for (int bins : {512, 8192, 16384}) {
        std::vector<dmr::IQ> signal(2 * bins);
        std::vector<dmr::IQ> gate(signal.size(), {1, 0});
        for (std::size_t i = 0; i < signal.size(); ++i) {
            signal[i] =
                std::polar(.5f, float((i % 32) * 2 * std::acos(-1.) / 32));
        }
        for (std::size_t i = 0; i < windows.size(); ++i) {
            dmr::Spectrum spec(false, -75, -110, true, {bins, windows[i]});
            spec.process(signal.data(), gate.data(), signal.size());
            check(spec.bin_count() == bins && spec.frames == 3 &&
                  spec.rows == 2);
            check(spec.dbfs_hz.size() == std::size_t(bins) &&
                  spec.last_spectrum_end == std::size_t(3 * bins / 2));
            const auto peak =
                std::max_element(spec.dbfs_hz.begin(), spec.dbfs_hz.end());
            check(spec.frequency(peak - spec.dbfs_hz.begin()) == 1500);
            const double neighbor = peak[1] - peak[0];
            check(i == 0 ? neighbor < -130
                         : std::abs(neighbor - side_bins[i]) < .1);
            check(std::abs(spec.channel_dbfs - 20 * std::log10(.5)) < .001);
            const auto row = spec.power_by_age(0);
            check(std::all_of(row->begin(), row->end(), [](float power) {
                return std::isfinite(power);
            }));
        }
    }
}
static void check_display_bandwidth()
{
    constexpr int bins = 4096;
    std::vector<dmr::IQ> signal(2 * bins);
    std::vector<dmr::IQ> gate(signal.size(), {1, 0});
    for (std::size_t i = 0; i < signal.size(); ++i) {
        signal[i] =
            std::polar(.5f, float((i % 32) * 2 * std::acos(-1.) / 32));
    }
    const auto window = dmr::FftWindow::rectangular;
    dmr::Spectrum narrow(false, -75, -110, true, {bins, window, 1000});
    dmr::Spectrum zoom(false, -75, -110, true, {bins, window, 8000});
    dmr::Spectrum full(false, -75, -110, true, {bins, window, 48000});
    for (auto* spec : {&narrow, &zoom, &full}) {
        spec->process(signal.data(), gate.data(), signal.size());
    }
    const auto cropped = narrow.power_by_age(0);
    check(*std::max_element(cropped->begin(), cropped->end()) < 1e-10);
    check((*zoom.power_by_age(0))[352] > 1e-3);
    check((*full.power_by_age(0))[272] > 1e-3);
    check(zoom.dbfs_hz == full.dbfs_hz &&
          narrow.channel_dbfs == full.channel_dbfs);
}
static void check_obw_near_noise_floor()
{
    constexpr int bins = dmr::SpectrumConfig::default_bins;
    std::vector<dmr::IQ> signal(8 * bins);
    // Keep the activity gate open to expose noise-limited measurements.
    const std::vector<dmr::IQ> gate(signal.size(), {1, 0});
    for (float amplitude : {0.f, .015f, .125f}) {
        std::mt19937 random(17);
        std::uniform_real_distribution<float> noise(-.01f, .01f);
        for (std::size_t i = 0; i < signal.size(); ++i) {
            const auto tone =
                std::polar(amplitude, float((i % 32) * 2 * std::acos(-1.) / 32));
            const float real = noise(random);
            const float imag = noise(random);
            signal[i] = tone + dmr::IQ(real, imag);
        }
        dmr::Spectrum spectrum(true);
        spectrum.process(signal.data(), gate.data(), signal.size());
        const auto& metrics = spectrum.metrics.value();
        check(std::isfinite(metrics.channel));
        if (amplitude < .1f) {
            check(std::isnan(metrics.obw()));
        } else {
            check(metrics.obw_lower_hz > 1400 && metrics.obw_upper_hz < 1600 &&
                  metrics.obw() > 0);
            for (auto& sample : signal) {
                sample *= .001f;
            }
            dmr::Spectrum attenuated(true);
            attenuated.process(signal.data(), gate.data(), signal.size());
            check(std::abs(attenuated.metrics.value().obw() - metrics.obw()) <
                  .01);
        }
    }
}
int main()
{
    check_fft_options();
    check_display_bandwidth();
    check_obw_near_noise_floor();
    std::vector<dmr::IQ> signal(16384);
    std::vector<dmr::IQ> gate(signal.size());
    for (std::size_t i = 0; i < signal.size(); ++i) {
        auto tone = [i](double f) {
            return std::polar(
                1.f,
                float(std::remainder(i * f / 48000., 1.) * 2 * std::acos(-1.)));
        };
        signal[i] = tone(1500) + .1f * tone(12656.25) + .01f * tone(-12656.25);
    }
    dmr::Spectrum spec(true);
    spec.process(signal.data(), gate.data(), signal.size());
    check(spec.frames == 7 && spec.rows == 4 && !spec.metrics &&
          spec.active == 0);
    auto bright = spec.row_by_age(0);
    check(bright[286] == 255);
    std::fill(gate.begin(), gate.end(), dmr::IQ(1, 0));
    spec.process(signal.data(), gate.data(), signal.size());
    auto m = spec.metrics.value();
    check(m.obw_lower_hz > 1400 && m.obw_upper_hz < 1600 && m.obw() > 0);
    check(std::abs(m.upper_acp + 20) < .001 &&
          std::abs(m.lower_acp + 40) < .001);
    check(std::abs(m.channel) < .001 && !m.floor_limited);
    auto palette = spec.palette();
    check(palette.front()[0] == 9 && palette.back()[0] == 255);
    dmr::Spectrum narrow;
    for (int i = 0; i < 2; ++i) {
        narrow.process(signal.data(), gate.data(), signal.size());
    }
    check(narrow.last_spectrum_end && !narrow.metrics);
    check(std::abs(narrow.channel_dbfs) < .001 &&
          std::abs(spec.channel_dbfs - m.channel) < 1e-8);
    dmr::Spectrum deep(false, -75, -110);
    dmr::Spectrum shallow(false, -75, -100);
    for (auto& sample : signal) {
        sample *= 0.0001f;
    }
    deep.process(signal.data(), gate.data(), signal.size());
    shallow.process(signal.data(), gate.data(), signal.size());
    check(deep.row_by_age(0)[286] > shallow.row_by_age(0)[286]);
    check(deep.dbfs_hz == shallow.dbfs_hz);
    // Probe values must survive saturation of the colour scale and ring wrap.
    dmr::Spectrum probe(false, -75, -110, true);
    std::fill(signal.begin(), signal.end(), dmr::IQ(1e-7f, 0));
    probe.process(signal.data(), gate.data(), signal.size());
    auto held = probe.power_by_age(0);
    const auto power = (*held)[256];
    check(power > 0 && 10 * std::log10(power) < -110 &&
          probe.row_by_age(0)[256] == 0);
    for (auto& sample : signal) {
        sample *= 2.f;
    }
    for (int n = 0; n < 64; ++n) {
        probe.process(signal.data(), gate.data(), signal.size());
    }
    check(probe.rows > probe.history && (*held)[256] == power);
    check(std::abs((*probe.power_by_age(0))[256] / power - 4) < 1e-5);
}
