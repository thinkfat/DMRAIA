#include "cohort.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numeric>

namespace {
void require(bool result, int line)
{
    if (!result) {
        std::fprintf(stderr, "Cohort check failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(value) require((value), __LINE__)

std::size_t expected_matches(const dmr::SymbolHistory::Statistics& scope,
                             dmr::CohortSelection selected)
{
    const auto wanted = [](int selection, int bin) {
        return !selection || selection == bin + 1;
    };
    std::size_t expected = 0;
    for (int b = 0; b < 4; ++b) {
        if (!wanted(selected.current, b)) {
            continue;
        }
        if (!selected.previous && !selected.next) {
            expected += scope.unconditional[b].count;
        } else if (!selected.previous) {
            expected += scope.pairs[b][selected.next - 1].count;
        } else if (!selected.next) {
            expected += scope.pairs[selected.previous - 1][b].count;
        } else {
            expected += scope.triples[selected.previous - 1][b][selected.next - 1].count;
        }
    }
    return expected;
}

void check_selections(dmr::Protocol protocol)
{
    std::vector<dmr::SymbolObservation> symbols;
    dmr::SymbolHistory reference(protocol);
    for (unsigned a = 0; a < 4; ++a) {
        for (unsigned b = 0; b < 4; ++b) {
            for (unsigned c = 0; c < 4; ++c) {
                for (unsigned level : {a, b, c}) {
                    dmr::SymbolObservation symbol;
                    symbol.sample_index = 20 + symbols.size() * 10;
                    symbol.fractional_sample = .25;
                    symbol.ordinal = symbols.size();
                    symbol.segment = symbols.size() / 3 + 1;
                    symbol.deviation_hz = 2 * symbol.sample_index + .5;
                    symbol.protocol = protocol;
                    symbol.timeslot = protocol == dmr::Protocol::dmr
                        ? 1 + symbol.segment % 2 : 0;
                    symbol.level = static_cast<dmr::SymbolLevel>(level);
                    symbol.confidence = dmr::SymbolConfidence::known;
                    symbols.push_back(symbol);
                    reference.observe(symbol);
                }
            }
        }
    }
    std::vector<float> wave(symbols.back().sample_index + 16);
    for (std::size_t i = 0; i < wave.size(); ++i) {
        wave[i] = 2 * i;
    }
    const int scopes = protocol == dmr::Protocol::dmr ? 3 : 1;
    for (int slot = 0; slot < scopes; ++slot) {
        for (int a = 0; a <= 4; ++a) {
            for (int b = 0; b <= 4; ++b) {
                for (int c = 0; c <= 4; ++c) {
                    const dmr::CohortSelection selected{a, b, c, slot};
                    dmr::CohortAnalysis analysis(protocol, selected, 25, 0);
                    analysis.samples(wave.data(), wave.size());
                    for (const auto& symbol : symbols) {
                        analysis.observe(symbol);
                    }
                    const auto reading = analysis.reading(0, 4000);
                    const auto& scope = slot ? reference.slot(slot - 1) : reference.all();
                    for (int row = 0; row < 4; ++row) {
                        for (int col = 0; col < 4; ++col) {
                            CHECK(reading.matrix[row][col].count == scope.pairs[row][col].count);
                        }
                    }
                    if (selected.filtered()) {
                        const auto expected = expected_matches(scope, selected);
                        CHECK(reading.matches == expected);
                        CHECK(reading.trace_count == std::min<std::size_t>(expected, 25));
                        CHECK(std::accumulate(reading.histogram.begin(),
                                              reading.histogram.end(), 0u) == expected);
                        for (const auto& trace : analysis.eye()) {
                            CHECK(trace.front() == trace[10] - 20);
                            CHECK(trace.back() == trace[10] + 20);
                            CHECK(std::fmod(trace[10], 20) == .5);
                        }
                    }
                }
            }
        }
    }
}

void check_boundary_and_reset()
{
    const auto protocol = dmr::Protocol::m17;
    dmr::CohortAnalysis pending(protocol, {0, 1, 0, 0}, 2, 0);
    std::array<float, 53> wave;
    for (std::size_t i = 0; i < wave.size(); ++i) {
        wave[i] = i;
    }
    pending.samples(wave.data(), 25);
    dmr::SymbolObservation first;
    first.protocol = protocol;
    first.segment = 1;
    first.sample_index = 22;
    first.fractional_sample = .75;
    first.deviation_hz = 22.75;
    first.confidence = dmr::SymbolConfidence::hard_decision;
    pending.observe(first);
    CHECK(pending.reading(0, 100).matches == 1 && pending.eye().empty());
    pending.samples(wave.data() + 25, 28);
    CHECK(pending.eye().size() == 1 && pending.eye()[0][10] == 22.75);

    dmr::CohortAnalysis changed(protocol, {0, 1, 1, 0}, 2, 32);
    changed.samples(wave.data() + 32, 21);
    changed.observe(first);
    first.sample_index = 32;
    ++first.segment;
    ++first.ordinal;
    changed.observe(first);
    CHECK(changed.reading(0, 100).matches == 0 && changed.eye().empty());

    const auto density = dmr::cohort_eye_density(pending.eye(), 22.75, 20);
    const auto a = 239 + 150 * 480;
    const auto b = 240 + 149 * 480;
    CHECK(density[a] == 1 && density[b] == 1);
}

void check_bounded_plots()
{
    const auto protocol = dmr::Protocol::dmr;
    dmr::CohortAnalysis analysis(protocol, {0, 1, 0, 0}, 3, 0);
    std::array<float, 100> wave;
    for (unsigned block = 0; block < 100; ++block) {
        const auto start = block * wave.size();
        for (std::size_t n = 0; n < wave.size(); ++n) {
            wave[n] = start + n;
        }
        analysis.samples(wave.data(), wave.size());
        for (unsigned n = 0; n < 10; ++n) {
            dmr::SymbolObservation symbol;
            symbol.confidence = dmr::SymbolConfidence::known;
            symbol.sample_index = start + 5 + 10 * n;
            symbol.ordinal = block * 10 + n;
            symbol.deviation_hz = symbol.sample_index;
            analysis.observe(symbol);
        }
    }
    const auto reading = analysis.reading(7500, 7600);
    CHECK(reading.matches == 1000 && reading.histogram_samples == 512);
    CHECK(std::accumulate(reading.histogram.begin(), reading.histogram.end(), 0u) == 512);
    CHECK(analysis.eye().size() == 3);
    const auto largest = std::max_element(analysis.eye().begin(), analysis.eye().end());
    CHECK((*largest)[10] == 9985);
}
}

int main()
{
    check_selections(dmr::Protocol::dmr);
    check_selections(dmr::Protocol::m17);
    check_boundary_and_reset();
    check_bounded_plots();
}
