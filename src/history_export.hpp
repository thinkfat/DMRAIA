#pragma once

#include "symbol_history.hpp"

#include <iomanip>
#include <locale>
#include <ostream>

namespace dmr {
inline void write_history(std::ostream& out, const SymbolHistory& history)
{
    const double nominal = nominal_inner_hz(history.mode());
    out.imbue(std::locale::classic());
    out << std::setprecision(12);
    const auto number = [&](std::optional<double> value) {
        if (value) {
            out << *value;
        } else {
            out << "null";
        }
    };
    const auto cell = [&](const LevelMoments& moments, std::size_t current,
                          const LevelMoments& unconditional) {
        out << "{\"count\":" << moments.count << ",\"mean_hz\":";
        number(moments.count ? std::optional<double>(moments.mean) : std::nullopt);
        out << ",\"stddev_hz\":";
        number(moments.deviation());
        out << ",\"nominal_residual_hz\":";
        number(moments.count
                   ? std::optional<double>(moments.mean - (2 * int(current) - 3) * nominal)
                   : std::nullopt);
        out << ",\"unconditional_residual_hz\":";
        number(moments.count && unconditional.count
                   ? std::optional<double>(moments.mean - unconditional.mean)
                   : std::nullopt);
        out << '}';
    };
    const auto scope = [&](const SymbolHistory::Statistics& stats, int slot) {
        out << "{\"timeslot\":";
        if (slot) {
            out << slot;
        } else {
            out << "null";
        }
        out << ",\"chains\":" << stats.chains << ",\"unconditional\":[";
        for (std::size_t i = 0; i < 4; ++i) {
            if (i) {
                out << ',';
            }
            cell(stats.unconditional[i], i, stats.unconditional[i]);
        }
        out << "],\"matrix\":[";
        for (std::size_t i = 0; i < 4; ++i) {
            out << (i ? ",[" : "[");
            for (std::size_t j = 0; j < 4; ++j) {
                if (j) {
                    out << ',';
                }
                cell(stats.pairs[i][j], j, stats.unconditional[j]);
            }
            out << ']';
        }
        out << "],\"tensor\":[";
        for (std::size_t i = 0; i < 4; ++i) {
            out << (i ? ",[" : "[");
            for (std::size_t j = 0; j < 4; ++j) {
                out << (j ? ",[" : "[");
                for (std::size_t k = 0; k < 4; ++k) {
                    if (k) {
                        out << ',';
                    }
                    cell(stats.triples[i][j][k], j, stats.unconditional[j]);
                }
                out << ']';
            }
            out << ']';
        }
        out << "]}";
    };
    out << ",\"nominal_hz\":[" << -3 * nominal << ',' << -nominal << ','
        << nominal << ',' << 3 * nominal << ']';
    const auto position = [&](const std::optional<SymbolObservation>& observation) {
        if (observation) {
            out << "{\"sample_index_48k\":" << observation->sample_index
                << ",\"fractional_sample\":" << observation->fractional_sample
                << ",\"ordinal\":" << observation->ordinal
                << ",\"segment\":" << observation->segment << ",\"timeslot\":";
            if (observation->timeslot) {
                out << unsigned(observation->timeslot);
            } else {
                out << "null";
            }
            out << '}';
        } else {
            out << "null";
        }
    };
    out << ",\"first_observation\":";
    position(history.first());
    out << ",\"last_observation\":";
    position(history.last());
    const auto& counts = history.confidence_counts();
    out << ",\"confidence_counts\":{\"uncertain\":" << counts[0]
        << ",\"hard_decision\":" << counts[1] << ",\"known\":" << counts[2]
        << ",\"corrected\":" << counts[3] << "},\"scopes\":[";
    scope(history.all(), 0);
    if (history.mode() == Protocol::dmr) {
        out << ',';
        scope(history.slot(0), 1);
        out << ',';
        scope(history.slot(1), 2);
    }
    out << "]}\n";
}
}
