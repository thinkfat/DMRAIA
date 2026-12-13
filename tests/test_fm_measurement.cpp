#include "fm_measurement.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
void require(bool accepted, int line)
{
    if (!accepted) {
        std::fprintf(stderr, "FM measurement check failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(condition) require((condition), __LINE__)

void check_gate_and_statistics()
{
    using dmr::FmMeasurement;
    const auto bandwidth = dmr::fm_bandwidth(dmr::FmPath::narrow, 48000, 12000);
    FmMeasurement fm({}, bandwidth);
    const auto before = 12000u;
    const auto after = 16000u;
    std::vector<float> hz(after + 16000);
    std::vector<float> power(hz.size(), .25f);
    constexpr double pi = 3.14159265358979323846;
    for (std::size_t n = 0; n < hz.size(); ++n) {
        hz[n] = -250 + 2000 * std::cos(2 * pi * 100 * n / FmMeasurement::rate);
        if (n >= before && n < after) {
            power[n] = 0;
        }
    }

    uint64_t rows = 0;
    uint64_t previous_index = 0;
    std::vector<dmr::FmWindow> windows;
    for (std::size_t pos = 0; pos < hz.size();) {
        const auto count = std::min(hz.size() - pos, std::size_t(321));
        fm.push(hz.data() + pos, power.data() + pos, count, &windows);
        for (const auto& w : windows) {
            CHECK(!w.bandwidth_limited && w.mean_hz && w.rms_hz);
            CHECK(std::abs(*w.mean_hz + 250) < .001);
            CHECK(std::abs(*w.rms_hz - 2000 / std::sqrt(2)) < .001);
            CHECK(w.end_sample - w.first_sample == FmMeasurement::window_samples);
            CHECK(w.end_sample <= before ||
                  w.first_sample >= after + FmMeasurement::settling_samples);
            ++rows;
        }
        fm.drain([&](const dmr::FmSample& sample, uint64_t index) {
            CHECK(index == previous_index++);
            const auto segment = index >= after + FmMeasurement::settling_samples
                ? 2 : index >= FmMeasurement::settling_samples && index < before ? 1 : 0;
            CHECK(sample.segment == unsigned(segment));
        });
        pos += count;
    }
    CHECK(rows == 5 && previous_index == hz.size());
    CHECK(fm.reading().overflows == 0 && fm.reading().dropped_samples == 0);
    fm.reset();
    CHECK(!fm.reading().signal && !fm.reading().window);
    fm.push(hz.data(), power.data(), FmMeasurement::settling_samples + 1);
    fm.drain([&](const dmr::FmSample& sample, uint64_t index) {
        const auto local = index - hz.size();
        CHECK(sample.segment == (local < FmMeasurement::settling_samples ? 0u : 3u));
    });
}

void check_overflow_and_bandwidth()
{
    using dmr::FmMeasurement;
    const auto narrow = dmr::fm_bandwidth(dmr::FmPath::narrow, 64000, 10000);
    const auto wide = dmr::fm_bandwidth(dmr::FmPath::wide, 64000, 10000);
    CHECK(narrow.iq_bandwidth_hz == 10000 && narrow.rf_half_range_hz == 3750);
    CHECK(wide.iq_bandwidth_hz == 42000 && wide.rf_half_range_hz == 19000);
    FmMeasurement fm({dmr::FmPath::narrow, 5000, 1000, -75}, narrow);
    const auto size = FmMeasurement::ring_capacity + 5000;
    std::vector<float> hz(size, 1000);
    std::vector<float> power(size, .25f);
    fm.push(hz.data(), power.data(), size);
    const auto state = fm.reading();
    CHECK(state.overflows == 1 && state.dropped_samples == FmMeasurement::ring_capacity);
    CHECK(state.window && state.window->bandwidth_limited &&
          !state.window->mean_hz && !state.window->rms_hz);
    uint64_t kept = 0;
    fm.drain([&](const dmr::FmSample& sample, uint64_t index) {
        CHECK(index == FmMeasurement::ring_capacity + kept++);
        CHECK(sample.segment == (kept <= FmMeasurement::settling_samples ? 0u : 2u));
    });
    CHECK(kept == 5000);
}
}

int main()
{
    check_gate_and_statistics();
    check_overflow_and_bandwidth();
}
