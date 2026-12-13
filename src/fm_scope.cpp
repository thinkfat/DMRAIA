#include "fm_scope.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace dmr {
namespace {
constexpr int rate = FmMeasurement::rate;

double crossing(float left, float right, double threshold)
{
    return (threshold - left) / (right - left);
}

struct Edge {
    double at;
    bool rising;
};

bool crossed(float left, float right, double threshold, bool rising)
{
    return rising ? left < threshold && right >= threshold
                  : left > threshold && right <= threshold;
}

std::optional<double> find_crossing(const std::vector<float>& hz,
                                    std::size_t begin, std::size_t end,
                                    double threshold, bool rising)
{
    for (auto i = begin + 1; i <= end; ++i) {
        if (crossed(hz[i - 1], hz[i], threshold, rising)) {
            return i - 1 + crossing(hz[i - 1], hz[i], threshold);
        }
    }
    return {};
}

double median(std::vector<double> values)
{
    auto middle = values.begin() + values.size() / 2;
    std::nth_element(values.begin(), middle, values.end());
    return values.size() % 2 ? *middle
                             : (*middle + *std::max_element(values.begin(), middle)) / 2;
}

struct Plateau {
    double mean = 0;
    double range = 0;
    double slope = 0;
    double droop = 0;
    std::size_t center = 0;
};

Plateau plateau(const std::vector<float>& hz, double first, double last)
{
    const auto begin = std::size_t(std::ceil(first + (last - first) * 0.3));
    const auto limit = std::size_t(std::floor(first + (last - first) * 0.7));
    if (limit <= begin || limit - begin < 3) {
        return {};
    }
    const auto bounds = std::minmax_element(hz.begin() + begin, hz.begin() + limit + 1);
    const auto count = limit - begin + 1;
    const auto mean = std::accumulate(hz.begin() + begin, hz.begin() + limit + 1, 0.0) / count;
    const auto center = (begin + limit) / 2.0;
    double moment = 0;
    double square = 0;
    for (auto i = begin; i <= limit; ++i) {
        const auto x = i - center;
        moment += x * (hz[i] - mean);
        square += x * x;
    }
    return {mean, *bounds.second - *bounds.first, moment / square * rate,
            moment / square * (limit - begin), std::size_t(center)};
}

struct EdgeResults {
    std::vector<double> transition;
    std::vector<double> overshoot;
    std::vector<double> settle;
};

void measure_edge(const std::vector<float>& hz, const Edge& edge, double end,
                  const Plateau& before, const Plateau& after, EdgeResults& out)
{
    const auto delta = after.mean - before.mean;
    const auto begin10 = find_crossing(hz, before.center, after.center,
                                      before.mean + 0.1 * delta, edge.rising);
    if (!begin10) {
        return;
    }
    const auto end90 = find_crossing(hz, std::size_t(*begin10), after.center,
                                    before.mean + 0.9 * delta, edge.rising);
    if (!end90 || *end90 <= *begin10) {
        return;
    }
    out.transition.push_back((*end90 - *begin10) / rate);
    const auto limit = std::size_t(std::floor(edge.at + 0.9 * (end - edge.at)));
    const auto start = std::size_t(std::ceil(*end90));
    if (limit <= start) {
        return;
    }
    auto stable = start;
    double overshoot = 0;
    for (auto i = start; i <= limit; ++i) {
        overshoot = std::max(overshoot, (hz[i] - after.mean) / delta);
        if (std::abs(hz[i] - after.mean) > 0.02 * std::abs(delta)) {
            stable = i + 1;
        }
    }
    out.overshoot.push_back(100 * overshoot);
    if (stable <= limit && limit - stable >= (end - edge.at) * 0.1) {
        out.settle.push_back((stable - *begin10) / rate);
    }
}
constexpr int sinc_radius = 4;
constexpr int sinc_taps = 2 * sinc_radius;

double sinc(double x)
{
    constexpr double pi = 3.14159265358979323846;
    return x == 0 ? 1 : std::sin(pi * x) / (pi * x);
}

const auto sinc_weights = [] {
    std::array<std::array<float, sinc_taps>, fm_scope_sinc_divisions - 1> weights{};
    for (int phase = 1; phase < fm_scope_sinc_divisions; ++phase) {
        auto& row = weights[phase - 1];
        const double fraction = double(phase) / fm_scope_sinc_divisions;
        for (int tap = 0; tap < sinc_taps; ++tap) {
            const double distance = fraction - (tap - sinc_radius + 1);
            row[tap] = sinc(distance) * sinc(distance / sinc_radius);
        }
        const auto total = std::accumulate(row.begin(), row.end(), 0.0);
        for (auto& coefficient : row) {
            coefficient /= total;
        }
    }
    return weights;
}();

template <typename Sample>
std::vector<FmScopeBin> scope_bins(std::size_t sample_count, Sample sample)
{
    const auto count = std::min<std::size_t>(sample_count, 1200);
    std::vector<FmScopeBin> bins;
    bins.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const auto first = i * sample_count / count;
        const auto last = (i + 1) * sample_count / count;
        const auto initial = sample(first);
        FmScopeBin bin{initial, initial};
        for (auto n = first + 1; n < last; ++n) {
            const auto value = sample(n);
            bin.min_hz = std::min(bin.min_hz, value);
            bin.max_hz = std::max(bin.max_hz, value);
        }
        bins.push_back(bin);
    }
    return bins;
}

}

FmScope::FmScope(FmScopeConfig settings)
    : config(settings),
      length(uint64_t(std::clamp(settings.time_us_per_div, 50, 1000000)) *
                 divisions * rate / 1000000 + 1),
      pretrigger((length - 1) * std::clamp(settings.pretrigger_percent, 0, 90) / 100),
      average_limit(settings.trigger == FmTrigger::free_run ||
                            settings.mode == FmCaptureMode::single
                        ? 1 : std::clamp(settings.averages, 1, 64)),
      history(length + 1), sum(average_limit > 1 ? length : 0)
{
    trace.hz.resize(length);
}

void FmScope::complete(const Acquisition& acquisition)
{
    const bool average = acquisition.trigger && average_limit > 1;
    const double fraction = average ? *acquisition.trigger - pretrigger : 0;
    if (average && averaged == average_limit) {
        averaged = 0;
    }
    auto cursor = acquisition.first % history.size();
    for (std::size_t i = 0; i < length; ++i) {
        const auto value = history[cursor];
        if (++cursor == history.size()) {
            cursor = 0;
        }
        if (average) {
            const auto aligned = value + fraction * (history[cursor] - value);
            sum[i] = (averaged ? sum[i] : 0) + aligned;
            trace.hz[i] = sum[i] / (averaged + 1);
        } else {
            trace.hz[i] = value;
        }
    }
    if (average) {
        ++averaged;
    }
    trace.averages = average ? averaged : 1;
    trace.trigger_sample = average ? std::optional<double>(pretrigger) : acquisition.trigger;
    complete_trace = true;
    dirty = true;
}

void FmScope::push(const FmSample& sample, uint64_t index)
{
    if (config.mode == FmCaptureMode::single && complete_trace) {
        return;
    }
    if (!sample.segment || !std::isfinite(sample.hz)) {
        segment = 0;
        return;
    }
    const bool fresh = segment != sample.segment || index != previous_index + 1;
    if (fresh) {
        segment = sample.segment;
        segment_start = index;
        auto_start = index;
        next_trigger = index;
        pending.reset();
        averaged = 0;
        armed = false;
    }
    history[index % history.size()] = sample.hz;
    if (config.trigger != FmTrigger::free_run) {
        const auto rising = config.trigger == FmTrigger::rising;
        const double half = std::max(0, config.hysteresis_hz) * 0.5;
        const double threshold = config.threshold_hz;
        const bool at_arm_level = rising ? sample.hz <= threshold - half
                                         : sample.hz >= threshold + half;
        if (!fresh && armed && crossed(previous_hz, sample.hz, threshold, rising)) {
            if (!pending && index - segment_start > pretrigger && index - 1 >= next_trigger) {
                const auto f = crossing(previous_hz, sample.hz, threshold);
                pending = Acquisition{index - 1 - pretrigger, pretrigger + f};
                next_trigger = index + uint64_t(std::max(0, config.holdoff_ms)) * rate / 1000;
            }
            armed = false;
        }
        armed |= at_arm_level;
    }
    previous_index = index;
    previous_hz = sample.hz;
    if (pending) {
        if (index - pending->first >= length - (average_limit > 1 ? 0 : 1)) {
            complete(*pending);
            pending.reset();
            auto_start = index + 1;
        }
    } else if (index >= auto_start && index - auto_start + 1 >= length) {
        const bool automatic = config.trigger == FmTrigger::free_run ||
                               (config.mode == FmCaptureMode::continuous &&
                                index - auto_start + 1 >= std::max(length, std::size_t(rate / 4)));
        if (automatic) {
            complete({index - length + 1, {}});
            auto_start = index + 1;
        }
    }
}

std::shared_ptr<const FmTrace> FmScope::snapshot()
{
    if (dirty) {
        published = std::make_shared<const FmTrace>(trace);
        dirty = false;
    }
    return published;
}

FmTraceMetrics measure_fm_trace(const FmTrace& trace)
{
    FmTraceMetrics result;
    const auto& hz = trace.hz;
    if (hz.empty()) {
        return result;
    }
    const auto peaks = std::minmax_element(hz.begin(), hz.end());
    result.low_hz = *peaks.first;
    result.high_hz = *peaks.second;
    result.dc_hz = std::accumulate(hz.begin(), hz.end(), 0.0) / hz.size();
    const auto ac_energy = std::accumulate(hz.begin(), hz.end(), 0.0,
        [&](double sum, float value) {
            const auto ac = value - result.dc_hz;
            return sum + ac * ac;
        });
    result.ac_rms_hz = std::sqrt(ac_energy / hz.size());

    const auto span = result.high_hz - result.low_hz;
    if (span <= 0) {
        return result;
    }
    const auto midpoint = result.low_hz + span / 2;
    std::vector<Edge> edges;
    std::optional<bool> rising;
    for (std::size_t i = 1; i < hz.size(); ++i) {
        const auto previous = hz[i - 1];
        if (previous <= midpoint - 0.1 * span) {
            rising = true;
        } else if (previous >= midpoint + 0.1 * span) {
            rising = false;
        }
        if (rising && crossed(previous, hz[i], midpoint, *rising)) {
            const Edge edge{i - 1 + crossing(previous, hz[i], midpoint), *rising};
            if (!edges.empty() && edges.back().rising == edge.rising) {
                edges.back() = edge;
            } else {
                edges.push_back(edge);
            }
            rising.reset();
        }
    }
    if (edges.size() < 3) {
        return result;
    }
    std::vector<double> periods;
    for (std::size_t i = 2; i < edges.size(); ++i) {
        periods.push_back(edges[i].at - edges[i - 2].at);
    }
    const auto period = median(periods);
    const auto limits = std::minmax_element(periods.begin(), periods.end());
    if (*limits.second - *limits.first > period * 0.05) {
        return result;
    }
    result.frequency_hz = rate / period;

    std::vector<Plateau> plateaus;
    std::vector<double> high, low, high_slope, low_slope, high_droop, low_droop;
    for (std::size_t i = 1; i < edges.size(); ++i) {
        const auto p = plateau(hz, edges[i - 1].at, edges[i].at);
        if (p.center == 0) {
            return result;
        }
        plateaus.push_back(p);
        if (edges[i - 1].rising) {
            high.push_back(p.mean);
            high_slope.push_back(p.slope);
            high_droop.push_back(p.droop);
        } else {
            low.push_back(p.mean);
            low_slope.push_back(p.slope);
            low_droop.push_back(p.droop);
        }
    }
    const auto top = median(high);
    const auto bottom = median(low);
    const auto step = top - bottom;
    for (std::size_t i = 0; i < plateaus.size(); ++i) {
        const auto expected = edges[i].rising ? top : bottom;
        if (step <= 0 || plateaus[i].range > 0.08 * step ||
            std::abs(plateaus[i].mean - expected) > 0.08 * step) {
            return result;
        }
    }
    result.high_plateau_hz = top;
    result.low_plateau_hz = bottom;
    result.high_slope_hz_s = median(high_slope);
    result.low_slope_hz_s = median(low_slope);
    result.high_droop_hz = median(high_droop);
    result.low_droop_hz = median(low_droop);
    EdgeResults up, down;
    for (std::size_t i = 1; i + 1 < edges.size(); ++i) {
        measure_edge(hz, edges[i], edges[i + 1].at, plateaus[i - 1], plateaus[i],
                     edges[i].rising ? up : down);
    }
    const auto optional_median = [](const std::vector<double>& values) -> std::optional<double> {
        return values.empty() ? std::nullopt : std::optional<double>(median(values));
    };
    result.rise_s = optional_median(up.transition);
    result.fall_s = optional_median(down.transition);
    result.high_settle_s = optional_median(up.settle);
    result.low_settle_s = optional_median(down.settle);
    result.overshoot_percent = optional_median(up.overshoot);
    result.undershoot_percent = optional_median(down.overshoot);
    return result;
}

std::shared_ptr<const FmScopeView>
prepare_fm_scope(std::shared_ptr<const FmTrace> trace)
{
    auto view = std::make_shared<FmScopeView>();
    const auto& values = trace->hz;
    view->trace = std::move(trace);
    view->metrics = measure_fm_trace(*view->trace);
    view->bins = scope_bins(values.size(), [&](std::size_t n) { return values[n]; });
    return view;
}

std::vector<FmScopeBin> reconstruct_fm_scope_sinc(const FmTrace& trace)
{
    const auto& hz = trace.hz;
    if (hz.empty()) {
        return {};
    }
    const auto expanded = (hz.size() - 1) * fm_scope_sinc_divisions + 1;
    return scope_bins(expanded, [&](std::size_t n) {
        const auto sample = std::ptrdiff_t(n / fm_scope_sinc_divisions);
        const auto phase = n % fm_scope_sinc_divisions;
        if (!phase) {
            return hz[sample];
        }
        const auto& weights = sinc_weights[phase - 1];
        const auto start = sample - sinc_radius + 1;
        if (start >= 0 && start + sinc_taps <= std::ptrdiff_t(hz.size())) {
            return std::inner_product(weights.begin(), weights.end(), hz.begin() + start, 0.f);
        }
        // Repeat the endpoint value beyond the captured interval.
        float value = 0;
        for (int tap = 0; tap < sinc_taps; ++tap) {
            const auto index = std::clamp(start + tap, std::ptrdiff_t(0),
                                          std::ptrdiff_t(hz.size() - 1));
            value += weights[tap] * hz[index];
        }
        return value;
    });
}
}
