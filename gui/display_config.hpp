#pragma once
#include "session.hpp"

#include <QSettings>

#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

namespace display_config {
struct IntegerSetting {
    const char* key;
    int initial;
    int minimum;
    int maximum;
    int load(const QSettings& settings) const
    {
        bool ok = false;
        const int value = settings.value(key).toInt(&ok);
        return ok && value >= minimum && value <= maximum ? value : initial;
    }
};
inline constexpr IntegerSetting noise_floor{
    "display/noise_floor_dbfs_hz", -110, -300, -51};
inline constexpr IntegerSetting spectrum_bandwidth{
    "display/spectrum_bandwidth_hz",
    dmr::SpectrumConfig::default_bandwidth_hz,
    1000,
    dmr::Spectrum::rate};
inline constexpr IntegerSetting deviation{
    "display/deviation_half_range_hz", 4000, 1, 100000};
inline constexpr IntegerSetting histogram{
    "display/histogram_max_count", 50, 1, 1000000};
inline constexpr IntegerSetting eye_traces{
    "display/eye_trace_count", dmr::Modulation::default_eye_traces, 1, 2000};
inline constexpr IntegerSetting interval{
    "display/update_interval_ms",
    dmr::PlotScale::default_update_interval_ms,
    20,
    1000};
inline constexpr std::array integers{
    &interval, &noise_floor, &spectrum_bandwidth, &deviation, &histogram,
    &eye_traces};
inline constexpr std::array<const char*, 5> windows{
    "rectangular", "hann", "hamming", "blackman", "blackman-harris"};
inline constexpr std::array<int, 6> bins{512, 1024, 2048, 4096, 8192, 16384};
inline constexpr auto bins_key = "display/spectrum_bins";
inline constexpr auto window_key = "display/spectrum_window";
inline constexpr auto offset_key = "display/power_calibration_offset_db";
inline constexpr auto rf_key = "display/power_calibration_rf_gain_db";
inline constexpr auto if_key = "display/power_calibration_if_gain_db";
inline constexpr double min_offset = -1000000;
inline constexpr double max_offset = 1000000;
inline constexpr int min_rf = -100;
inline constexpr int max_rf = 1000;
inline constexpr int min_if = 3;
inline constexpr int max_if = 56;

inline std::optional<int> gain(const QVariant& value, int scale = 1)
{
    bool ok = false;
    const double input = value.toDouble(&ok) * scale;
    const double rounded = std::round(input);
    if (ok && std::isfinite(input) && std::abs(input - rounded) < 1e-6 &&
        rounded >= std::numeric_limits<int>::min() &&
        rounded <= std::numeric_limits<int>::max()) {
        return int(rounded);
    }
    return {};
}

inline dmr::PowerCalibration calibration(const QSettings& settings)
{
    bool ok = false;
    const double offset = settings.value(offset_key).toDouble(&ok);
    if (!ok || !std::isfinite(offset) || offset < min_offset ||
        offset > max_offset) {
        return {};
    }
    const auto rf = settings.value(rf_key);
    const auto iff = settings.value(if_key);
    const dmr::RtlGainLevels reference{gain(rf, 10), gain(iff)};
    if ((rf.isValid() &&
         (!reference.rf_tenths || *reference.rf_tenths < min_rf ||
          *reference.rf_tenths > max_rf)) ||
        (iff.isValid() && (!reference.if_db || *reference.if_db < min_if ||
                           *reference.if_db > max_if))) {
        return {};
    }
    return {offset, reference};
}

inline dmr::SpectrumConfig spectrum(const QSettings& settings)
{
    dmr::SpectrumConfig config;
    config.bandwidth_hz = spectrum_bandwidth.load(settings);
    const int size = settings.value(bins_key).toInt();
    if (dmr::SpectrumConfig::valid_bins(size)) {
        config.bins = size;
    }
    const auto name = settings.value(window_key).toString().trimmed().toLower();
    for (std::size_t i = 0; i < windows.size(); ++i) {
        if (name == windows[i]) {
            config.window = static_cast<dmr::FftWindow>(i);
        }
    }
    return config;
}

inline dmr::PlotScale load(const QSettings& settings)
{
    return {noise_floor.load(settings),
            deviation.load(settings),
            histogram.load(settings),
            std::size_t(eye_traces.load(settings)),
            calibration(settings),
            spectrum(settings),
            interval.load(settings)};
}
}
