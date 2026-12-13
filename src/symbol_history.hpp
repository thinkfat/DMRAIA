#pragma once

#include "decoder.h"
#include "modulation.hpp"
#include "symbol_observation.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>

namespace dmr {
bool adjacent_symbols(const SymbolObservation& left,
                      const SymbolObservation& right);
inline bool trusted_symbol(const SymbolObservation& observation)
{
    return observation.confidence != SymbolConfidence::uncertain &&
           std::isfinite(observation.deviation_hz);
}

class SymbolHistory {
public:
    using Levels = std::array<LevelMoments, 4>;
    using Matrix = std::array<Levels, 4>;
    using Tensor = std::array<Matrix, 4>;

    struct Statistics {
        Levels unconditional{};
        Matrix pairs{};
        Tensor triples{};
        uint64_t chains = 0;
    };

    explicit SymbolHistory(Protocol mode) : protocol(mode)
    {
    }
    void observe(const SymbolObservation& observation);
    void reset();
    const Statistics& all() const
    {
        return aggregate;
    }
    const Statistics& slot(std::size_t index) const
    {
        return per_slot[index];
    }
    Protocol mode() const
    {
        return protocol;
    }
    const std::optional<SymbolObservation>& first() const
    {
        return first_seen;
    }
    const std::optional<SymbolObservation>& last() const
    {
        return last_seen;
    }
    const std::array<uint64_t, 4>& confidence_counts() const
    {
        return counts;
    }

private:
    Protocol protocol;
    Statistics aggregate{};
    std::array<Statistics, 2> per_slot{};
    std::optional<SymbolObservation> first_seen;
    std::optional<SymbolObservation> last_seen;
    std::array<uint64_t, 4> counts{};
    std::array<SymbolObservation, 2> previous{};
    unsigned previous_count = 0;
};

// DMR burst events arrive at the last decision. Delay the measurement path
// so those events can label the preceding decisions on the same 48 kHz clock.
class DmrHistory {
public:
    using Sink = std::function<void(const SymbolObservation&)>;
    void consume(const std::vector<SymbolObservation>& observations,
                 const dmr_slot_event* events, int count,
                 uint64_t samples_seen, SymbolHistory& history);
    void finish(SymbolHistory& history); // Drain the observations at EOF.
    void consume(const std::vector<SymbolObservation>& observations,
                 const dmr_slot_event* events, int count,
                 uint64_t samples_seen, const Sink& sink);
    void finish(const Sink& sink);

private:
    // At most one observation per ten-sample DMR timing frame is retained.
    static constexpr uint64_t delay = 1400;
    struct Burst {
        int64_t sync_sample;
        uint8_t timeslot;
    };
    void observe(SymbolObservation observation, const Sink& sink);

    std::deque<Burst> bursts;
    std::array<SymbolObservation, delay / 10 + 2> pending{};
    std::size_t pending_count = 0;
    std::optional<int64_t> previous_burst;
    uint64_t previous_clock_segment = 0;
    uint64_t segment = 0;
};
}
