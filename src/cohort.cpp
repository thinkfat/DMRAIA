#include "cohort.hpp"

#include <algorithm>
#include <cmath>

namespace dmr {
CohortAnalysis::CohortAnalysis(Protocol protocol, CohortSelection filter,
                               std::size_t limit, uint64_t first_sample)
    : history(protocol),
      selected(filter),
      wave_start(first_sample),
      wave_end(first_sample),
      trace_limit(limit)
{
    if (selected.filtered()) {
        traces.reserve(limit);
    }
}

void CohortAnalysis::samples(const float* hz, std::size_t count)
{
    if (!selected.filtered()) {
        return;
    }
    for (std::size_t i = 0; i < count; ++i) {
        wave[wave_end++ % wave_size] = hz[i];
    }
    if (wave_end - wave_start > wave_size) {
        wave_start = wave_end - wave_size;
    }
    const auto pending = waiting_count;
    waiting_count = 0;
    for (std::size_t i = 0; i < pending; ++i) {
        trace(waiting[i]);
    }
}

bool CohortAnalysis::matches_level(int wanted, SymbolLevel actual)
{
    return !wanted || wanted == 1 + int(actual);
}

void CohortAnalysis::observe(const SymbolObservation& symbol)
{
    if (symbol.sample_index < wave_start || symbol.protocol != history.mode()) {
        return;
    }
    history.observe(symbol);
    if (!selected.filtered()) {
        return;
    }
    if (!trusted_symbol(symbol) ||
        (selected.timeslot && symbol.timeslot != selected.timeslot)) {
        previous_count = 0;
        return;
    }
    if (previous_count && !adjacent_symbols(previous[0], symbol)) {
        previous_count = 0;
    }
    if (!selected.next) {
        if (matches_level(selected.current, symbol.level) &&
            (!selected.previous ||
             (previous_count && matches_level(selected.previous, previous[0].level)))) {
            match(symbol);
        }
    } else if (previous_count &&
               matches_level(selected.current, previous[0].level) &&
               matches_level(selected.next, symbol.level) &&
               (!selected.previous ||
                (previous_count == 2 && matches_level(selected.previous, previous[1].level)))) {
        match(previous[0]);
    }
    previous[1] = previous[0];
    previous[0] = symbol;
    previous_count = std::min(2u, previous_count + 1);
}

void CohortAnalysis::match(const SymbolObservation& symbol)
{
    deviations[total++ % deviations.size()] = symbol.deviation_hz;
    trace(symbol);
}

void CohortAnalysis::trace(const SymbolObservation& symbol)
{
    constexpr uint64_t radius = 10;
    if (!trace_limit || symbol.sample_index < wave_start ||
        symbol.sample_index - wave_start < radius) {
        return;
    }
    const auto end = symbol.sample_index + radius + (symbol.fractional_sample > 0);
    if (end >= wave_end) {
        // At most the tail decisions of the timing block still need samples.
        if (waiting_count < waiting.size()) {
            waiting[waiting_count++] = symbol;
        }
        return;
    }
    const auto start = symbol.sample_index - radius;
    const double fraction = symbol.fractional_sample;
    CohortTrace next;
    for (std::size_t i = 0; i < next.size(); ++i) {
        const auto pos = start + i;
        next[i] = wave[pos % wave_size];
        if (fraction) {
            next[i] = (1 - fraction) * next[i] +
                      fraction * wave[(pos + 1) % wave_size];
        }
        if (!std::isfinite(next[i])) {
            return;
        }
    }
    if (traces.size() < trace_limit) {
        traces.push_back(next);
    } else {
        traces[trace_next] = next;
        trace_next = (trace_next + 1) % traces.size();
    }
}

CohortReading CohortAnalysis::reading(double center, double range) const
{
    const auto& stats = selected.timeslot ? history.slot(selected.timeslot - 1)
                                          : history.all();
    CohortReading result;
    result.unconditional = stats.unconditional;
    result.matrix = stats.pairs;
    result.matches = total;
    result.trace_count = traces.size();
    result.histogram_samples = std::min<uint64_t>(total, deviations.size());
    for (std::size_t i = 0; i < result.histogram_samples; ++i) {
        const double x = deviations[i] - center;
        if (std::abs(x) <= range) {
            constexpr int bins = 160;
            const auto bin = int((x + range) / (2 * range) * bins);
            ++result.histogram[std::min(bins - 1, bin)];
        }
    }
    return result;
}

std::vector<unsigned> cohort_eye_density(const std::vector<CohortTrace>& traces,
                                          double center, double half_range)
{
    std::vector<unsigned> counts(300 * 480);
    for (const auto& trace : traces) {
        for (int x = 0; x < 480; ++x) {
            const double phase = x * 20. / 479;
            const int i = std::min(19, int(phase));
            const double f = phase - i;
            const double hz = trace[i] * (1 - f) + trace[i + 1] * f - center;
            const double row = std::nearbyint((half_range - hz) / (2 * half_range) * 299);
            if (row >= 0 && row < 300) {
                ++counts[int(row) * 480 + x];
            }
        }
    }
    return counts;
}
}
