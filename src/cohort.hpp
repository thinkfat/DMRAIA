#pragma once

#include "symbol_history.hpp"

namespace dmr {
struct CohortSelection {
    int previous = 0; // 0 is Any, 1..4 are increasing frequency.
    int current = 0;
    int next = 0;
    int timeslot = 0;

    static CohortSelection decode(uint64_t request)
    {
        return {int(request & 7), int((request >> 3) & 7),
                int((request >> 6) & 7), int((request >> 9) & 3)};
    }
    unsigned encode() const
    {
        return previous | (current << 3) | (next << 6) | (timeslot << 9);
    }
    bool filtered() const
    {
        return encode() != 0;
    }
};

using CohortTrace = std::array<float, 21>;

struct CohortReading {
    SymbolHistory::Levels unconditional{};
    SymbolHistory::Matrix matrix{};
    std::array<unsigned, 160> histogram{};
    std::size_t histogram_samples = 0;
    uint64_t matches = 0;
    std::size_t trace_count = 0;
};

class CohortAnalysis {
public:
    CohortAnalysis(Protocol protocol, CohortSelection selected,
                   std::size_t trace_limit, uint64_t first_sample);
    void samples(const float* hz, std::size_t count);
    void observe(const SymbolObservation& symbol);
    CohortReading reading(double center, double range) const;
    const std::vector<CohortTrace>& eye() const
    {
        return traces;
    }

private:
    void match(const SymbolObservation& symbol);
    void trace(const SymbolObservation& symbol);
    static bool matches_level(int wanted, SymbolLevel actual);

    static constexpr std::size_t wave_size = 8192;
    static constexpr std::size_t histogram_size = 512;
    SymbolHistory history;
    CohortSelection selected;
    std::array<float, wave_size> wave;
    uint64_t wave_start;
    uint64_t wave_end;
    std::array<float, histogram_size> deviations;
    uint64_t total = 0;
    std::vector<CohortTrace> traces;
    std::size_t trace_limit;
    std::size_t trace_next = 0;
    std::array<SymbolObservation, 3> waiting{};
    std::size_t waiting_count = 0;
    std::array<SymbolObservation, 2> previous{};
    unsigned previous_count = 0;
};

std::vector<unsigned> cohort_eye_density(const std::vector<CohortTrace>& traces,
                                          double center, double half_range);
}
