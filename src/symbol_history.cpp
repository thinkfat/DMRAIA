#include "symbol_history.hpp"

#include <iterator>

namespace dmr {
namespace {
std::size_t index(SymbolLevel level)
{
    return static_cast<std::size_t>(level);
}
}

bool adjacent_symbols(const SymbolObservation& left,
                      const SymbolObservation& right)
{
    if (left.segment != right.segment || left.protocol != right.protocol ||
        left.timeslot != right.timeslot || right.ordinal <= left.ordinal ||
        right.ordinal - left.ordinal != 1 ||
        right.sample_index <= left.sample_index) {
        return false;
    }
    const auto delta = right.sample_index - left.sample_index;
    const auto samples = double(delta) +
                         right.fractional_sample - left.fractional_sample;
    return samples >= 7 && samples <= 13;
}

void SymbolHistory::observe(const SymbolObservation& observation)
{
    if (observation.protocol != protocol) {
        previous_count = 0;
        return;
    }
    if (!first_seen) {
        first_seen = observation;
    }
    last_seen = observation;
    ++counts[static_cast<std::size_t>(observation.confidence)];
    if (!trusted_symbol(observation)) {
        previous_count = 0;
        return;
    }
    if (previous_count && !adjacent_symbols(previous[0], observation)) {
        previous_count = 0;
    }
    const auto current = index(observation.level);
    const auto update = [&](Statistics& stats) {
        stats.unconditional[current].add(observation.deviation_hz);
        if (!previous_count) {
            ++stats.chains;
            return;
        }
        const auto prior = index(previous[0].level);
        stats.pairs[prior][current].add(observation.deviation_hz);
        if (previous_count == 2) {
            const auto older = index(previous[1].level);
            stats.triples[older][prior][current].add(previous[0].deviation_hz);
        }
    };
    update(aggregate);
    if (protocol == Protocol::dmr && observation.timeslot >= 1 &&
        observation.timeslot <= per_slot.size()) {
        update(per_slot[observation.timeslot - 1]);
    }
    previous[1] = previous[0];
    previous[0] = observation;
    if (previous_count < 2) {
        ++previous_count;
    }
}

void SymbolHistory::reset()
{
    *this = SymbolHistory(protocol);
}

void DmrHistory::observe(SymbolObservation observation, const Sink& sink)
{
    const auto time = static_cast<int64_t>(observation.sample_index);
    // Trim half a symbol at either side of the outermost decision centers
    // to the burst edges. The adjacent 12 CACH/guard decisions are unlabelled.
    while (!bursts.empty() && time >= bursts.front().sync_sample + 775) {
        bursts.pop_front();
    }
    std::optional<int64_t> burst;
    if (!bursts.empty() && time >= bursts.front().sync_sample - 545) {
        burst = bursts.front().sync_sample;
        observation.timeslot = bursts.front().timeslot;
        for (auto it = std::next(bursts.begin()); it != bursts.end() &&
             time >= it->sync_sample - 545; ++it) {
            if (observation.timeslot != it->timeslot) {
                observation.timeslot = 0;
                break;
            }
        }
    }
    if (burst != previous_burst || observation.segment != previous_clock_segment) {
        ++segment;
        previous_burst = burst;
        previous_clock_segment = observation.segment;
    }
    observation.segment = segment;
    sink(observation);
}

void DmrHistory::consume(const std::vector<SymbolObservation>& observations,
                         const dmr_slot_event* events, int count,
                         uint64_t samples_seen, SymbolHistory& history)
{
    consume(observations, events, count, samples_seen,
            [&history](const SymbolObservation& symbol) { history.observe(symbol); });
}

void DmrHistory::consume(const std::vector<SymbolObservation>& observations,
                         const dmr_slot_event* events, int count,
                         uint64_t samples_seen, const Sink& sink)
{
    for (int i = 0; i < count; ++i) {
        bursts.push_back({events[i].sample, uint8_t(events[i].slot)});
    }
    const auto ready = [&](const SymbolObservation& observation) {
        return samples_seen > observation.sample_index &&
               samples_seen - observation.sample_index > delay;
    };
    std::size_t keep = 0;
    for (std::size_t i = 0; i < pending_count; ++i) {
        if (ready(pending[i])) {
            observe(pending[i], sink);
        } else {
            pending[keep++] = pending[i];
        }
    }
    for (const auto& observation : observations) {
        if (ready(observation)) {
            observe(observation, sink);
        } else {
            pending[keep++] = observation;
        }
    }
    pending_count = keep;
    // Keep only ranges that could still label an observation. This also
    // bounds state during long stretches without timing lock.
    const auto cutoff = int64_t(samples_seen) - int64_t(delay);
    while (!bursts.empty() && bursts.front().sync_sample + 775 <= cutoff) {
        bursts.pop_front();
    }
}

void DmrHistory::finish(SymbolHistory& history)
{
    finish([&history](const SymbolObservation& symbol) { history.observe(symbol); });
}

void DmrHistory::finish(const Sink& sink)
{
    for (std::size_t i = 0; i < pending_count; ++i) {
        observe(pending[i], sink);
    }
    pending_count = 0;
    bursts.clear();
}
}
