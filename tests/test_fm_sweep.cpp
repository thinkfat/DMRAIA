#include "fm_sweep.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
constexpr int rate = dmr::FmMeasurement::rate;
constexpr double tau = 6.2831853071795864769;
constexpr double gain_hz_per_v = 20000;
constexpr double corner_hz = 1000;

void require(bool accepted, int line)
{
    if (!accepted) {
        std::fprintf(stderr, "FM sweep check failed at line %d\n", line);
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

double response(double hz)
{
    return 1 / std::hypot(1, hz / corner_hz);
}

dmr::FmSweepSource wide_source()
{
    dmr::FmSweepSource source;
    source.source = "synthetic";
    source.format = "cf32";
    source.protocol = "dmr";
    source.input_rate = 64000;
    source.fft.bins = 16384;
    source.fm = {dmr::FmPath::wide, 2200, 10000, -75};
    source.bandwidth = {42000, 19000, 18000};
    return source;
}

dmr::FmSweepPoint acquire(dmr::FmSweepInput input, double stimulus,
                          dmr::FmSweepSource source = wide_source())
{
    dmr::FmSpectrumAnalyzer analyzer(source.fft, source.fm, source.bandwidth);
    constexpr double carrier = -425;
    const auto peak = std::sqrt(2.0) * gain_hz_per_v * input.voltage_rms.value_or(.08) *
                      response(stimulus);
    for (int i = 0; i < source.fft.bins; ++i) {
        const auto angle = tau * stimulus * i / rate;
        analyzer.push({float(carrier + peak * std::sin(angle)), 1}, i);
    }
    CHECK(analyzer.reading() != nullptr);
    return dmr::fm_sweep_point(input, source, *analyzer.reading(), "2026-12-13T00:00:00.000Z");
}

void check_frequency_response()
{
    dmr::FmSweep sweep;
    dmr::FmSweepInput input{dmr::FmSweepMode::frequency, dmr::FmInputLevel::measured,
                            .08, 1000, 500};
    for (int hz : dmr::fm_sweep_frequencies) {
        input.requested_hz = hz;
        auto point = acquire(input, hz);
        CHECK(point.quality == dmr::FmSweepQuality::valid);
        CHECK(near(point.frequency_hz, hz, .2));
        CHECK(near(point.carrier_hz, -425, 100)); // Finite window mean.
        CHECK(near(point.ac_rms_hz, point.fundamental_rms_hz.value_or(0), 30));
        CHECK(point.peak_positive_hz > 0 && point.peak_negative_hz < 0);
        sweep.add(point);
    }
    CHECK(sweep.reference_row() == 6);
    for (std::size_t row = 0; row < sweep.points().size(); ++row) {
        const auto hz = sweep.points()[row].input.requested_hz;
        const double expected = 20 * std::log10(response(hz) / response(1000));
        CHECK(near(sweep.relative_db(row), expected, .3));
        CHECK(near(sweep.points()[row].measured_hz_per_volt(),
                   gain_hz_per_v * response(hz), 30));
    }
    CHECK(sweep.points().back().bandwidth_limited);
    CHECK(sweep.points().back().highest_harmonic < 3);
    CHECK(!sweep.points().back().h3_dbc);

    CHECK(sweep.set_reference(5));
    CHECK(sweep.remove(0) && sweep.explicit_reference() == 4);
    CHECK(near(sweep.relative_db(4), 0, .001));
    CHECK(sweep.remove(4) && !sweep.explicit_reference());
    CHECK(sweep.points()[*sweep.reference_row()].input.requested_hz == 1000);

    input.requested_hz = 500;
    input.voltage_rms = .12;
    sweep.add(acquire(input, 500));
    CHECK(!sweep.relative_db(sweep.points().size() - 1));
    input.voltage_rms = .08;
    input.level_type = dmr::FmInputLevel::nominal;
    CHECK(sweep.replace(sweep.points().size() - 1, acquire(input, 500)));
    CHECK(!sweep.relative_db(sweep.points().size() - 1));
    CHECK(!sweep.points().back().measured_hz_per_volt());
}

void check_level_and_quality()
{
    dmr::FmSweepInput input{dmr::FmSweepMode::level, dmr::FmInputLevel::measured,
                            .03, 1000, 500};
    const auto low = acquire(input, 1000);
    input.voltage_rms = .06;
    const auto high = acquire(input, 1000);
    CHECK(dmr::valid_fm_sweep_input(input));
    CHECK(near(20 * std::log10(*high.fundamental_rms_hz / *low.fundamental_rms_hz),
               6.0206, .3));
    CHECK(near(low.measured_hz_per_volt(), *high.measured_hz_per_volt(), 1));

    CHECK(acquire(input, 1200).quality == dmr::FmSweepQuality::frequency_mismatch);
    auto narrow = wide_source();
    narrow.bandwidth = {6000, 2000, 18000};
    CHECK(acquire(input, 1000, narrow).quality == dmr::FmSweepQuality::tone_out_of_band);

    const auto source = wide_source();
    dmr::FmSpectrumAnalyzer low_snr(source.fft, source.fm, source.bandwidth);
    uint32_t seed = 193;
    for (int i = 0; i < source.fft.bins; ++i) {
        seed = 1664525u * seed + 1013904223u;
        const auto noise = (double(seed) / UINT32_MAX - .5) * 100;
        low_snr.push({float(noise + 0.01 * std::sin(tau * 1000 * i / rate)), 1}, i);
    }
    const auto rejected = dmr::fm_sweep_point(input, source, *low_snr.reading(), {});
    CHECK(rejected.quality == dmr::FmSweepQuality::no_tone);
    CHECK(!rejected.fundamental_rms_hz && !rejected.thd_percent &&
          !rejected.measured_hz_per_volt());

    input.level_type = dmr::FmInputLevel::unrecorded;
    input.voltage_rms.reset();
    CHECK(!dmr::valid_fm_sweep_input(input));
    input.mode = dmr::FmSweepMode::frequency;
    CHECK(dmr::valid_fm_sweep_input(input));
}

void check_settling()
{
    dmr::FmSpectrumReading window;
    window.first_sample = 0;
    window.end_sample = 4096;
    window.segment = 7;

    dmr::FmSweepCapture capture(500, &window);
    CHECK(!capture.ready(window));
    window.first_sample = 4096 + 24000 - 1;
    window.end_sample = window.first_sample + 4096;
    CHECK(!capture.ready(window));
    ++window.first_sample;
    ++window.end_sample;
    CHECK(capture.ready(window));

    window.segment = 8;
    window.first_sample += 8000;
    window.end_sample = window.first_sample + 4096;
    CHECK(!capture.ready(window));
    window.first_sample = window.end_sample + 24000;
    window.end_sample = window.first_sample + 4096;
    CHECK(capture.ready(window));

    dmr::FmSweepCapture wait_for_signal(0, nullptr);
    CHECK(!wait_for_signal.ready(window));
    window.first_sample = window.end_sample;
    window.end_sample += 4096;
    CHECK(wait_for_signal.ready(window));
}
}

int main()
{
    check_frequency_response();
    check_level_and_quality();
    check_settling();
}
