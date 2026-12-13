#pragma once

#include "protocol.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace dmr {
enum class SymbolLevel : uint8_t { minus_three, minus_one, plus_one, plus_three };
enum class SymbolConfidence : uint8_t { uncertain, hard_decision, known, corrected };

struct SymbolObservation {
    uint64_t sample_index = 0;
    uint64_t ordinal = 0;
    uint64_t segment = 0;
    double fractional_sample = 0;
    float deviation_hz = 0;
    Protocol protocol = Protocol::dmr;
    uint8_t timeslot = 0; // 0 means unidentified DMR slot or not applicable.
    SymbolLevel level = SymbolLevel::minus_three;
    SymbolConfidence confidence = SymbolConfidence::uncertain;
};

inline void prepare_observations(std::vector<SymbolObservation>* out,
                                 std::size_t sample_count)
{
    if (!out) {
        return;
    }
    out->clear();
    const auto needed = sample_count / 10 + 2;
    if (out->capacity() < needed) {
        out->reserve(needed + needed / 2);
    }
}

inline void classify_symbol(SymbolObservation& observation, double center,
                            double inner)
{
    if (!(inner > 0)) {
        return;
    }
    const double level = (observation.deviation_hz - center) / inner;
    if (!std::isfinite(level) || std::abs(level) > 4.5) {
        return;
    }
    const auto bin = level < -2 ? 0 : level < 0 ? 1 : level < 2 ? 2 : 3;
    observation.level = static_cast<SymbolLevel>(bin);
    if (std::abs(level - (2 * bin - 3)) <= .85) {
        observation.confidence = SymbolConfidence::hard_decision;
    }
}
}
