#include "fm_scope.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
constexpr int rate = dmr::FmMeasurement::rate;
constexpr double pi = 3.14159265358979323846;

void require(bool accepted, int line)
{
    if (!accepted) {
        std::fprintf(stderr, "FM scope check failed at line %d\n", line);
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

double ideal_square(double t)
{
    return t < 0.005 ? 1425 : -575;
}

void check_waveforms()
{
    dmr::FmTrace square, sine, exponential, ringing, droop;
    constexpr double delay = 0.00027;
    constexpr double tau = 0.00023;
    for (int i = 0; i < rate / 10; ++i) {
        const double t = (i % 480) / double(rate);
        square.hz.push_back(ideal_square(t));
        sine.hz.push_back(-125 + 900 * std::sin(2 * pi * 100 * t));
        const auto sign = t < 0.005 ? 1 : -1;
        const double elapsed = std::fmod(t, 0.005) - delay;
        const double level = elapsed < 0 ? -1 : 1 - 2 * std::exp(-elapsed / tau);
        exponential.hz.push_back(425 + sign * 1000 * level);
        const double overshoot = elapsed >= 0 && elapsed < 0.001 ? 200 : 0;
        ringing.hz.push_back(425 + sign * (elapsed < 0 ? -1000 : 1000 + overshoot));
        droop.hz.push_back(ideal_square(t) - sign * 20000 * std::fmod(t, 0.005));
    }

    auto m = dmr::measure_fm_trace(sine);
    CHECK(near(m.dc_hz, -125, 0.1));
    CHECK(near(m.high_hz - m.dc_hz, 900, 9));
    CHECK(near(m.low_hz - m.dc_hz, -900, 9));
    CHECK(near(m.ac_rms_hz, 900 / std::sqrt(2), 0.01));
    CHECK(near(m.frequency_hz, 100, 0.1));
    CHECK(!m.high_plateau_hz && !m.rise_s);

    m = dmr::measure_fm_trace(square);
    CHECK(near(m.dc_hz, 425, 0.1));
    CHECK(near(m.ac_rms_hz, 1000, 10));
    CHECK(near(m.frequency_hz, 100, 0.1));
    CHECK(near(m.high_plateau_hz, 1425, 0.1));
    CHECK(near(m.low_plateau_hz, -575, 0.1));
    CHECK(near(m.rise_s, 0.8 / rate, 0.001 / rate));
    CHECK(near(m.fall_s, 0.8 / rate, 0.001 / rate));
    CHECK(near(m.overshoot_percent, 0, 0.01));
    CHECK(near(m.high_droop_hz, 0, 0.01));

    m = dmr::measure_fm_trace(exponential);
    CHECK(near(m.frequency_hz, 100, 0.1));
    CHECK(near(m.high_plateau_hz, 1425, 10));
    CHECK(near(m.low_plateau_hz, -575, 10));
    CHECK(near(m.rise_s, tau * std::log(9), 2.0 / rate));
    CHECK(near(m.fall_s, tau * std::log(9), 2.0 / rate));
    CHECK(near(m.high_settle_s, tau * std::log(45), 2.0 / rate));
    CHECK(near(m.low_settle_s, tau * std::log(45), 2.0 / rate));

    m = dmr::measure_fm_trace(ringing);
    CHECK(near(m.overshoot_percent, 10, 0.1));
    CHECK(near(m.undershoot_percent, 10, 0.1));
    CHECK(near(m.high_settle_s, 0.001, 2.0 / rate));

    m = dmr::measure_fm_trace(droop);
    CHECK(near(m.high_slope_hz_s, -20000, 1));
    CHECK(near(m.low_slope_hz_s, 20000, 1));
    CHECK(near(m.high_droop_hz, -40, 1));
    CHECK(near(m.low_droop_hz, 40, 1));

    const dmr::FmTrace dc{std::vector<float>(4800, 125), {}, 1};
    m = dmr::measure_fm_trace(dc);
    CHECK(!m.frequency_hz && !m.high_plateau_hz && m.ac_rms_hz == 0);

    auto long_trace = std::make_shared<dmr::FmTrace>();
    long_trace->hz.resize(480001);
    long_trace->hz[431] = -8000;
    long_trace->hz[432] = 9000;
    const auto view = dmr::prepare_fm_scope(long_trace);
    CHECK(view->bins.size() == 1200 && view->bins[1].min_hz == -8000 &&
          view->bins[1].max_hz == 9000);
}

void check_sinc_reconstruction()
{
    constexpr auto divisions = dmr::fm_scope_sinc_divisions;
    dmr::FmTrace trace;
    trace.hz.resize(64, 425);
    const auto dc = dmr::reconstruct_fm_scope_sinc(trace);
    CHECK(dc.size() == (trace.hz.size() - 1) * divisions + 1);
    for (const auto& bin : dc) {
        CHECK(near(bin.min_hz, 425, 0.001) && bin.min_hz == bin.max_hz);
    }

    const auto sine = [](double n) { return 1000 * std::cos(2 * pi * n / 8); };
    for (std::size_t i = 0; i < trace.hz.size(); ++i) {
        trace.hz[i] = sine(i);
    }
    const auto curve = dmr::reconstruct_fm_scope_sinc(trace);
    for (std::size_t i = 0; i < trace.hz.size(); ++i) {
        CHECK(curve[i * divisions].min_hz == trace.hz[i]);
    }
    for (std::size_t i = 4 * divisions; i < curve.size() - 4 * divisions; ++i) {
        CHECK(near(curve[i].max_hz, sine(double(i) / divisions), 10));
    }
    CHECK(curve[8 * divisions + 2].min_hz > (trace.hz[8] + trace.hz[9]) / 2 + 50);

    trace.hz.assign(480001, 0);
    trace.hz[431] = -8000;
    trace.hz[432] = 9000;
    const auto dense = dmr::reconstruct_fm_scope_sinc(trace);
    CHECK(dense.size() == 1200 && dense[1].min_hz <= -8000 && dense[1].max_hz >= 9000);
}

void check_capture()
{
    dmr::FmScopeConfig cfg{50, dmr::FmTrigger::rising, dmr::FmCaptureMode::single,
                           0, 20, 25, 0, 1};
    dmr::FmScope single(cfg);
    for (uint64_t i = 0; i < 10; ++i) {
        single.push({i < 9 ? -100.f : 50.f, 1}, i);
    }
    CHECK(!single.snapshot());
    single.push({0, 0}, 10);
    for (uint64_t i = 11; i < 60; ++i) {
        single.push({50, 2}, i);
    }
    CHECK(!single.snapshot());
    for (uint64_t i = 60; i < 100; ++i) {
        single.push({i < 69 ? -100.f : 100.f, 2}, i);
    }
    const auto captured = single.snapshot();
    CHECK(captured && captured->hz.size() == 25 && captured->trigger_sample == 6.5);
    CHECK(captured->hz[6] == -100 && captured->hz[7] == 100);
    single.push({0, 0}, 100);
    for (uint64_t i = 101; i < 200; ++i) {
        single.push({i % 60 < 30 ? -200.f : 200.f, 3}, i);
    }
    CHECK(single.snapshot() == captured);

    cfg.trigger = dmr::FmTrigger::falling;
    cfg.mode = dmr::FmCaptureMode::normal;
    cfg.holdoff_ms = 8;
    cfg.averages = 3;
    dmr::FmScope averaging(cfg);
    const auto feed = [&](int begin, int end) {
        for (auto i = begin; i < end; ++i) {
            // Alternating sub-sample phase. The falling ramps span four samples.
            const auto frac = i / 120 % 2 ? 0.75 : 0.25;
            const auto hz = std::clamp(50 * (60 + frac - i % 120), -100.0, 100.0);
            averaging.push({float(hz), 1}, i);
        }
    };
    feed(0, 115);
    auto first = averaging.snapshot();
    CHECK(first && first->averages == 1 && first->trigger_sample == 6);
    CHECK(std::abs(first->hz[6]) < 0.001);
    feed(115, 455);
    CHECK(averaging.snapshot() == first);
    feed(455, 590);
    const auto second = averaging.snapshot();
    CHECK(second->averages == 2 && std::abs(second->hz[6]) < 0.001);
    feed(590, 1110);
    CHECK(averaging.snapshot()->averages == 3);
    averaging.push({0, 0}, 1110);
    for (uint64_t i = 1111; i < 1200; ++i) {
        averaging.push({i < 1140 ? 100.f : -100.f, 2}, i);
    }
    CHECK(averaging.snapshot()->averages == 1);

    cfg.mode = dmr::FmCaptureMode::continuous;
    cfg.threshold_hz = 9999;
    dmr::FmScope automatic(cfg);
    for (int i = 0; i < rate / 4; ++i) {
        automatic.push({50, 1}, i);
    }
    CHECK(automatic.snapshot() && !automatic.snapshot()->trigger_sample);
    CHECK(automatic.snapshot()->averages == 1);

    cfg.mode = dmr::FmCaptureMode::normal;
    dmr::FmScope normal(cfg);
    for (int i = 0; i < rate; ++i) {
        normal.push({50, 1}, i);
    }
    CHECK(!normal.snapshot());

    cfg.trigger = dmr::FmTrigger::free_run;
    cfg.time_us_per_div = 1000000;
    dmr::FmScope long_window(cfg);
    for (int i = 0; i < rate * 10; ++i) {
        long_window.push({25, 1}, i);
    }
    CHECK(!long_window.snapshot());
    long_window.push({25, 1}, rate * 10);
    CHECK(long_window.snapshot()->hz.size() == 480001);
}

void check_wide_iq()
{
    constexpr auto iq_rate = 64000;
    const dmr::FmSettings settings{dmr::FmPath::wide, 1600, 5000, -75};
    dmr::FmBranch branch(settings, iq_rate,
                         dmr::fm_bandwidth(settings.path, iq_rate, 12000));
    dmr::FmScope scope({10000, dmr::FmTrigger::rising, dmr::FmCaptureMode::single,
                        425, 50, 25, 0, 1});
    dmr::ChannelBlock unused;
    double phase = 0;
    for (int offset = 0; offset < iq_rate / 3; offset += 291) {
        std::vector<float> iq;
        for (int n = offset; n < offset + 291; ++n) {
            phase += 2 * pi * ideal_square((n % 640) / double(iq_rate)) / iq_rate;
            iq.push_back(0.5 * std::cos(phase));
            iq.push_back(0.5 * std::sin(phase));
        }
        const auto input = branch.input(unused, iq.data(), iq.size() / 2);
        branch.measurement.push(input.hz.data(), input.power.data(), input.hz.size());
        branch.measurement.drain([&](const dmr::FmSample& sample, uint64_t index) {
            scope.push(sample, index);
        });
    }
    CHECK(branch.measurement.reading().overflows == 0);
    const auto trace = scope.snapshot();
    CHECK(trace && trace->trigger_sample);
    const auto m = dmr::measure_fm_trace(*trace);
    CHECK(near(m.frequency_hz, 100, 0.1));
    CHECK(near(m.high_plateau_hz, 1425, 10));
    CHECK(near(m.low_plateau_hz, -575, 10));
    CHECK(near(m.rise_s, 23.86e-6, 3e-6));
    CHECK(near(m.fall_s, 23.86e-6, 3e-6));
    CHECK(near(m.overshoot_percent, 7.32, 0.5));
    CHECK(near(m.undershoot_percent, 7.32, 0.5));
    std::printf("Wide IQ: f=%.4f Hz, high/low %.2f/%.2f Hz, rise/fall %.2f/%.2f us, "
                "overshoot/undershoot %.2f/%.2f %%\n",
                *m.frequency_hz, *m.high_plateau_hz, *m.low_plateau_hz,
                1e6 * *m.rise_s, 1e6 * *m.fall_s, *m.overshoot_percent,
                *m.undershoot_percent);
}
}

int main()
{
    check_waveforms();
    check_sinc_reconstruction();
    check_capture();
    check_wide_iq();
}
