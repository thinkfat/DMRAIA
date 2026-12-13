#include "fm_transfer.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>

namespace {
constexpr double tau = 6.2831853071795864769;
constexpr int rate = dmr::FmMeasurement::rate;

void require(bool accepted, int line)
{
    if (!accepted) {
        std::fprintf(stderr, "FM transfer check failed at line %d\n", line);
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

dmr::FmResidualResult source(std::size_t count, double delay = 0)
{
    dmr::FmResidualResult r;
    r.rate = rate;
    r.inner_hz = 648;
    // The affine fit parameters must not alter the x or y samples used below.
    r.modeled = dmr::FmResidualFit{delay, 327, .63, .99, 2};
    r.nominal = dmr::FmResidualFit{delay, 0, 1, .99, 2};
    r.samples.resize(count);
    return r;
}

void check_static()
{
    auto input = source(24000);
    for (std::size_t i = 0; i < input.samples.size(); ++i) {
        const double x = 850 * std::sin(i * .031) + 60 * std::sin(i * .097);
        const double y = 120 + 1.12 * x + .00022 * x * x;
        input.samples[i] = {float(y), float(x / 2), float(x), true, true};
    }
    const auto result = dmr::analyze_fm_transfer(input);
    CHECK(result.quadratic && result.linear);
    const auto& fit = *result.quadratic;
    CHECK(near(fit.coefficients[0], 120, .01));
    CHECK(near(fit.coefficients[1], 1.12, .0001));
    CHECK(near(fit.coefficients[2], .00022, .000001));
    CHECK(fit.fit_count == input.samples.size() / 2);
    CHECK(fit.validation_count && near(fit.validation_rms_hz, 0, .001));
    CHECK(result.linear->validation_rms_hz && *result.linear->validation_rms_hz > 20);
    const auto measured = result.static_bins[0].front();
    CHECK(measured.count >= 8 && measured.q05_y_hz < measured.q95_y_hz);
    CHECK(result.scatter[0].size() <= 6000);
    CHECK(!result.scatter[1].empty() && !result.scatter[2].empty());

    dmr::FmTransferConfig nominal;
    nominal.reference = dmr::TransferReference::nominal;
    const auto nominal_fit = dmr::analyze_fm_transfer(input, nominal).quadratic;
    CHECK(nominal_fit && near(nominal_fit->coefficients[1], 2.24, .0001));

    for (auto& sample : input.samples) {
        sample.measured_hz = std::max(-350.f, sample.modeled_hz);
    }
    const auto clipped = dmr::analyze_fm_transfer(input);
    for (int direction : {0, 1, 2}) {
        const auto& lowest = clipped.static_bins[direction].front();
        CHECK(lowest.count >= 8);
        CHECK(near(lowest.q05_y_hz, -350, .01) && near(lowest.q95_y_hz, -350, .01));
        CHECK(near(lowest.stddev_y_hz, 0, .01));
        CHECK(clipped.static_bins[direction].back().mean_y_hz > 800);
    }
    CHECK(clipped.linear && *clipped.linear->validation_rms_hz > 70);

    for (std::size_t i = 0; i < input.samples.size() / 2; ++i) {
        auto& sample = input.samples[i];
        sample.modeled_hz *= .2;
        sample.measured_hz = sample.modeled_hz;
    }
    const auto unsupported = dmr::analyze_fm_transfer(input);
    CHECK(unsupported.linear && unsupported.linear->unsupported_validation_count > 1000);
    CHECK(unsupported.linear->validation_count > 0);
}

float noise(uint32_t& seed)
{
    seed = 1664525u * seed + 1013904223u;
    return float((double(seed) / UINT32_MAX - .5) * 2000);
}

void check_welch()
{
    constexpr auto removed = 7;
    constexpr std::array<double, 4> fir{.7, .26, -.09, .07};
    constexpr unsigned size = 96000;
    auto input = source(size, removed);
    std::vector<float> x(size + fir.size()), y(size + removed);
    uint32_t seed = 103;
    for (auto& sample : x) {
        sample = noise(seed);
    }
    for (std::size_t i = 0; i < size; ++i) {
        for (std::size_t k = 0; k < fir.size(); ++k) {
            y[i + removed] += fir[k] * x[i + fir.size() - 1 - k];
        }
    }
    for (std::size_t i = 0; i < size; ++i) {
        const bool valid = i < 21517 || i > 28123;
        input.samples[i] = {y[i + removed], 0, x[i + fir.size() - 1], valid, valid};
    }
    dmr::FmTransferConfig cfg;
    cfg.fft_size = 2048;
    const auto result = dmr::analyze_fm_transfer(input, cfg);
    CHECK(result.removed_delay_samples == removed);
    const uint64_t expected_windows = 1 + (21517 - 2048) / 1024 +
                                      1 + (size - 28124 - 2048) / 1024;
    CHECK(result.dynamic_segments == expected_windows);
    CHECK(result.frequency_bins.front().quality == dmr::TransferBinQuality::dc);
    const auto exact = [&](double f) {
        std::complex<double> h{};
        for (std::size_t k = 0; k < fir.size(); ++k) {
            h += std::polar(1., -tau * k * f / rate) * fir[k];
        }
        return h;
    };
    for (int k : {11, 43, 102, 236, 541, 800}) {
        const auto& bin = result.frequency_bins[k];
        const auto h = exact(bin.frequency_hz);
        CHECK(bin.quality == dmr::TransferBinQuality::valid);
        CHECK(near(bin.magnitude_db, 20 * std::log10(std::abs(h)), .5));
        CHECK(near(bin.phase_deg, std::arg(h) * 360 / tau, 5));
        CHECK(bin.coherence && *bin.coherence > .99);
        const auto df = double(rate) / cfg.fft_size;
        const auto group = -std::arg(exact(bin.frequency_hz + df) /
                                     exact(bin.frequency_hz - df)) / (2 * tau * df);
        CHECK(near(bin.group_delay_seconds, group, .000015));
    }
}

void check_quality()
{
    auto input = source(48000);
    uint32_t seed = 2871;
    constexpr double ratio = 48.0 / 512;
    for (std::size_t i = 0; i < input.samples.size(); ++i) {
        const auto x = 400 * std::cos(tau * i * ratio) +
                        400 * std::sin(tau * i * ratio * 3);
        const auto y = .4 * x + .0013 * x * x + 5 * noise(seed);
        input.samples[i] = {float(y), 0, float(x), true, true};
    }
    dmr::FmTransferConfig strict;
    strict.minimum_coherence = .99;
    const auto result = dmr::analyze_fm_transfer(input, strict);
    const auto& excited = result.frequency_bins[48];
    CHECK(excited.quality == dmr::TransferBinQuality::low_coherence && excited.coherence);
    CHECK(!excited.phase_deg && !excited.magnitude_db && !excited.group_delay_seconds);
    const auto& quiet = result.frequency_bins[200];
    CHECK(quiet.quality == dmr::TransferBinQuality::weak_reference && !quiet.coherence);
    CHECK(!quiet.magnitude_db);
    for (std::size_t i = 600; i < input.samples.size(); ++i) {
        input.samples[i].comparison_valid = false;
    }
    const auto scarce = dmr::analyze_fm_transfer(input);
    CHECK(scarce.dynamic_segments == 1);
    CHECK(scarce.frequency_bins[48].quality == dmr::TransferBinQuality::insufficient_segments);
    CHECK(!scarce.frequency_bins[48].coherence);
}
}

int main()
{
    check_static();
    check_welch();
    check_quality();
}
