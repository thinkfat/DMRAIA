#pragma once

#include "modulation.hpp"

#include <iomanip>
#include <locale>
#include <sstream>
#include <string>

namespace dmr {
inline std::string json_string(const std::string& value)
{
    const char* hex = "0123456789abcdef";
    std::string encoded = "\"";
    for (unsigned char c : value) {
        if (c == '"' || c == '\\') {
            encoded += '\\';
            encoded += char(c);
        } else if (c < 32) {
            encoded += "\\u00";
            encoded += hex[c >> 4];
            encoded += hex[c & 15];
        } else {
            encoded += char(c);
        }
    }
    return encoded + '"';
}

inline std::string level_json(const LevelWindow& window, double nominal,
                              unsigned mask, unsigned minimum)
{
    const auto fit = analyze_levels(window.levels, nominal, mask);
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(12);
    const auto number = [&](std::optional<double> x) {
        if (x) {
            out << *x;
        } else {
            out << "null";
        }
    };
    const auto array = [&](const auto& values) {
        out << '[';
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (i) {
                out << ',';
            }
            number(values[i]);
        }
        out << ']';
    };
    out << "{\"kind\":\"window\",\"segment\":" << window.segment
        << ",\"first_accepted_symbol\":"
        << window.accepted_symbols - window.window_symbols + 1
        << ",\"accepted_symbols\":" << window.accepted_symbols
        << ",\"sample_index_48k\":null,\"timeslot\":null"
        << ",\"classified\":" << (window.classified ? "true" : "false")
        << ",\"levels\":[";
    for (std::size_t i = 0; i < window.levels.size(); ++i) {
        const auto& level = window.levels[i];
        if (i) {
            out << ',';
        }
        out << "{\"nominal_hz\":" << (2 * int(i) - 3) * nominal
            << ",\"count\":" << level.count << ",\"mean_hz\":";
        number(level.count ? std::optional<double>(level.mean) : std::nullopt);
        out << ",\"stddev_hz\":";
        number(level.deviation());
        out << ",\"preliminary\":"
            << (!window.classified || level.count < minimum ? "true" : "false")
            << ",\"included\":" << ((mask & (1u << i)) ? "true" : "false")
            << '}';
    }
    out << "],\"spacing_hz\":";
    array(fit.spacing_hz);
    out << ",\"spacing_error_percent\":";
    array(fit.spacing_percent);
    out << ",\"separation\":";
    array(fit.separation);
    out << ",\"fit\":{\"mask\":" << fit.fit_mask
        << ",\"count\":" << fit.fit_count << ",\"residual_dof\":";
    number(fit.gain ? std::optional<double>(fit.fit_count - 2) : std::nullopt);
    out << ",\"offset_hz\":";
    number(fit.offset_hz);
    out << ",\"gain\":";
    number(fit.gain);
    out << ",\"gain_error_percent\":";
    number(fit.gain_percent);
    out << ",\"gain_db\":";
    number(fit.gain_db);
    out << ",\"residual_hz\":";
    array(fit.residual_hz);
    out << ",\"nonlinearity_rms_hz\":";
    number(fit.nonlinearity_rms_hz);
    out << "}}\n";
    return out.str();
}
}
