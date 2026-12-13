#include "symbol_history.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
void require(bool condition, int line)
{
    if (!condition) {
        std::fprintf(stderr, "Symbol history check failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(condition) require((condition), __LINE__)

dmr::SymbolObservation symbol(unsigned level, uint64_t ordinal,
                              dmr::Protocol protocol, uint8_t slot = 0)
{
    dmr::SymbolObservation observation;
    observation.sample_index = 100 + 10 * ordinal;
    observation.ordinal = ordinal;
    observation.segment = 1;
    observation.fractional_sample = .25;
    observation.deviation_hz = (2 * int(level) - 3) *
                               dmr::nominal_inner_hz(protocol);
    observation.level = static_cast<dmr::SymbolLevel>(level);
    observation.confidence = dmr::SymbolConfidence::known;
    observation.protocol = protocol;
    observation.timeslot = slot;
    return observation;
}

void check_sequence(dmr::Protocol protocol)
{
    dmr::SymbolHistory history(protocol);
    const uint8_t slot = protocol == dmr::Protocol::dmr ? 1 : 0;
    for (unsigned i = 0; i < 5; ++i) {
        history.observe(symbol(i % 4, i < 3 ? i : i + 1, protocol, slot));
    }
    const auto& all = history.all();
    CHECK(all.chains == 2);
    CHECK(all.unconditional[0].count == 2);
    CHECK(all.pairs[0][1].count == 1 && all.pairs[1][2].count == 1);
    CHECK(all.pairs[2][3].count == 0 && all.pairs[3][0].count == 1);
    CHECK(all.triples[0][1][2].count == 1);
    CHECK(all.triples[0][1][2].mean == -dmr::nominal_inner_hz(protocol));

    auto observation = symbol(1, 6, protocol, slot);
    observation.confidence = dmr::SymbolConfidence::uncertain;
    history.observe(observation);
    history.observe(symbol(2, 7, protocol, slot));
    auto shifted = symbol(3, 8, protocol, slot);
    shifted.sample_index += 5;
    history.observe(shifted);
    CHECK(all.pairs[0][1].count == 1 && all.pairs[2][3].count == 0);
    auto new_segment = symbol(1, 9, protocol, slot);
    new_segment.sample_index += 5;
    ++new_segment.segment;
    history.observe(new_segment);
    CHECK(all.pairs[3][1].count == 0 && all.chains == 5);
    CHECK(history.confidence_counts()[0] == 1);
    if (slot) {
        for (unsigned i : {10, 11}) {
            auto other_slot = symbol(i - 8, i, protocol, 2);
            other_slot.sample_index += 5;
            other_slot.segment = new_segment.segment;
            history.observe(other_slot);
        }
        CHECK(all.pairs[1][2].count == 1);
        CHECK(history.slot(0).pairs[2][3].count == 0);
        CHECK(history.slot(1).pairs[2][3].count == 1);
    }
    history.reset();
    CHECK(!history.first() && !history.last());
    CHECK(history.all().chains == 0 && history.all().pairs[0][1].count == 0);
    CHECK(history.slot(0).pairs[0][1].count == 0);
}

void check_models(dmr::Protocol protocol)
{
    const auto inner = dmr::nominal_inner_hz(protocol);
    dmr::SymbolHistory clipped(protocol);
    dmr::SymbolHistory memory(protocol);
    uint64_t segment = 0;
    for (unsigned a = 0; a < 4; ++a) {
        for (unsigned b = 0; b < 4; ++b) {
            for (unsigned c = 0; c < 4; ++c) {
                ++segment;
                const auto before = symbol(a, 3 * segment, protocol);
                const auto current = symbol(b, 3 * segment + 1, protocol);
                const auto next = symbol(c, 3 * segment + 2, protocol);
                auto x = before;
                auto y = current;
                auto z = next;
                x.segment = y.segment = z.segment = segment;
                x.deviation_hz = std::max(-1920., 1.2 * before.deviation_hz);
                y.deviation_hz = std::max(-1920., 1.2 * current.deviation_hz);
                z.deviation_hz = std::max(-1920., 1.2 * next.deviation_hz);
                for (const auto& observation : {x, y, z}) {
                    clipped.observe(observation);
                }
                y.deviation_hz = .8 * current.deviation_hz + .2 * before.deviation_hz;
                z.deviation_hz = .8 * next.deviation_hz + .2 * current.deviation_hz;
                for (const auto& observation : {x, y, z}) {
                    memory.observe(observation);
                }
            }
        }
    }
    for (unsigned a = 0; a < 4; ++a) {
        for (unsigned b = 0; b < 4; ++b) {
            const double level = (2 * int(b) - 3) * inner;
            const double expected = .8 * level + .2 * (2 * int(a) - 3) * inner;
            const auto& stat = clipped.all().pairs[a][b];
            CHECK(stat.count == 8);
            CHECK(std::abs(stat.mean - std::max(-1920., 1.2 * level)) <= .01);
            CHECK(std::abs(stat.mean - clipped.all().unconditional[b].mean) <= .01);
            CHECK(stat.deviation() && *stat.deviation() == 0);
            CHECK(memory.all().pairs[a][b].count == 8);
            CHECK(std::abs(memory.all().pairs[a][b].mean - expected) <= .01);
            for (unsigned c = 0; c < 4; ++c) {
                CHECK(clipped.all().triples[a][b][c].count == 1);
                const auto& model = memory.all().triples[a][b][c];
                CHECK(model.count == 1 && !model.deviation());
                CHECK(std::abs(model.mean - expected) <= .01);
            }
        }
    }
    const auto& pairs = memory.all().pairs;
    CHECK(std::abs((pairs[3][1].mean - pairs[0][1].mean) - 1.2 * inner) <= .01);
}

void check_dmr_alignment()
{
    const auto protocol = dmr::Protocol::dmr;
    dmr::SymbolHistory history(protocol);
    dmr::DmrHistory dmr;
    std::vector<dmr::SymbolObservation> observations;
    for (uint64_t i = 0; i < 280; ++i) {
        observations.push_back(symbol(i % 4, i, protocol));
    }
    const dmr_slot_event events[] = {{640, 1, 0, {}}, {2080, 2, 0, {}}};
    const std::vector<dmr::SymbolObservation> first(
        observations.begin(), observations.begin() + 100);
    const std::vector<dmr::SymbolObservation> rest(
        observations.begin() + 100, observations.end());
    dmr.consume(first, nullptr, 0, 1100, history);
    CHECK(!history.first());
    dmr.consume(rest, events, 2, 2900, history);
    dmr.finish(history);
    std::size_t sum[2]{};
    for (std::size_t i = 0; i < 2; ++i) {
        for (const auto& cell : history.slot(i).unconditional) {
            sum[i] += cell.count;
        }
        CHECK(history.slot(i).chains == 1);
    }
    CHECK(sum[0] == 132 && sum[1] == 132);
    CHECK(history.all().chains == 4); // two bursts and two unassigned runs
}
}

int main()
{
    for (const auto protocol : {dmr::Protocol::dmr, dmr::Protocol::m17}) {
        check_sequence(protocol);
        check_models(protocol);
    }
    check_dmr_alignment();
}
