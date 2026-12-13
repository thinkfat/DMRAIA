#pragma once

#include "fm_measurement.hpp"

#include <memory>

namespace dmr {
enum class FmTrigger { free_run, rising, falling };
enum class FmCaptureMode { continuous, normal, single };

struct FmScopeConfig {
    int time_us_per_div = 10000;
    FmTrigger trigger = FmTrigger::free_run;
    FmCaptureMode mode = FmCaptureMode::continuous;
    int threshold_hz = 0;
    int hysteresis_hz = 50;
    int pretrigger_percent = 25;
    int holdoff_ms = 0;
    int averages = 1;
};

struct FmTrace {
    std::vector<float> hz;
    std::optional<double> trigger_sample;
    unsigned averages = 1;
};

class FmScope {
public:
    static constexpr int divisions = 10;
    explicit FmScope(FmScopeConfig config);
    void push(const FmSample& sample, uint64_t index);
    std::shared_ptr<const FmTrace> snapshot();

private:
    struct Acquisition {
        uint64_t first;
        std::optional<double> trigger;
    };

    void complete(const Acquisition& acquisition);

    FmScopeConfig config;
    std::size_t length;
    std::size_t pretrigger;
    unsigned average_limit;
    std::vector<float> history;
    std::vector<double> sum;
    FmTrace trace;
    std::shared_ptr<const FmTrace> published;
    std::optional<Acquisition> pending;
    uint64_t segment = 0;
    uint64_t segment_start = 0;
    uint64_t previous_index = 0;
    uint64_t next_trigger = 0;
    uint64_t auto_start = 0;
    float previous_hz = 0;
    bool armed = false;
    bool complete_trace = false;
    bool dirty = false;
    unsigned averaged = 0;
};

struct FmTraceMetrics {
    double low_hz = 0;
    double high_hz = 0;
    double dc_hz = 0;
    double ac_rms_hz = 0;
    std::optional<double> frequency_hz;
    std::optional<double> high_plateau_hz;
    std::optional<double> low_plateau_hz;
    std::optional<double> rise_s;
    std::optional<double> fall_s;
    std::optional<double> overshoot_percent;
    std::optional<double> undershoot_percent;
    std::optional<double> high_settle_s;
    std::optional<double> low_settle_s;
    std::optional<double> high_slope_hz_s;
    std::optional<double> low_slope_hz_s;
    std::optional<double> high_droop_hz;
    std::optional<double> low_droop_hz;
};

FmTraceMetrics measure_fm_trace(const FmTrace& trace);

struct FmScopeBin {
    float min_hz;
    float max_hz;
};

inline constexpr int fm_scope_sinc_divisions = 4;
std::vector<FmScopeBin> reconstruct_fm_scope_sinc(const FmTrace& trace);

struct FmScopeView {
    std::shared_ptr<const FmTrace> trace;
    FmTraceMetrics metrics;
    std::vector<FmScopeBin> bins;
};

std::shared_ptr<const FmScopeView>
prepare_fm_scope(std::shared_ptr<const FmTrace> trace);
}
