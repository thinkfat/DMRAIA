#pragma once
#include "rtl_input.hpp"

#include <atomic>
#include <map>

namespace dmr {
using PowerOffsets = std::map<std::string, double>;
std::string
power_profile_key(const std::string& device, const RtlSettings&, int bandwidth);
std::string power_gain_key(const std::string& profile, const RtlGainLevels&);

enum class CalibrationFailure {
    none,
    device_id,
    no_samples
};
struct CalibrationSweep {
    PowerOffsets offsets;
    int total = 0;
    CalibrationFailure failure = CalibrationFailure::none;
};
struct CalibrationProgress {
    std::atomic<bool> cancel{false};
    std::atomic<int> done{0};
    std::atomic<int> total{0};
};
CalibrationSweep calibrate_power(RtlSettings,
                                 int bandwidth,
                                 double reference_dbm,
                                 CalibrationProgress&);
}
