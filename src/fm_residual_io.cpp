#include "fm_residual_io.hpp"

#include "iq_capture.hpp"
#include "level_export.hpp"
#include "version.hpp"

#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>

namespace dmr {
namespace {
constexpr int max_symbols = FmReferenceInput::max_seconds * 4801 + 256;

std::string trim(std::string text)
{
    const auto first = text.find_first_not_of(" \t\r");
    const auto last = text.find_last_not_of(" \t\r");
    return first == std::string::npos ? std::string{} : text.substr(first, last - first + 1);
}

template <class T>
T number(const std::string& value, const std::string& key)
{
    std::istringstream in(value);
    in.imbue(std::locale::classic());
    T out{};
    if (!(in >> out) || in.peek() != std::char_traits<char>::eof()) {
        throw std::runtime_error("Invalid reference value for " + key);
    }
    return out;
}

void set_option(FmReferenceInput& in, const std::string& key, const std::string& value)
{
    if (key == "fm_reference") {
        if (value != "1") {
            throw std::runtime_error("Unsupported FM reference schema");
        }
    } else if (key == "protocol") {
        if (value != "dmr" && value != "m17") {
            throw std::runtime_error("Expected DMR or M17 reference protocol");
        }
        in.protocol = value == "dmr" ? Protocol::dmr : Protocol::m17;
    } else if (key == "symbol_source") {
        if (value != "known_tx_symbols" && value != "receiver_decisions") {
            throw std::runtime_error("Invalid FM symbol reference source");
        }
        in.symbol_source = value == "receiver_decisions" ? FmReferenceSource::receiver_decisions
                                                         : FmReferenceSource::known_tx_symbols;
    } else if (key == "format") {
        if (value == "raw-cu8") {
            in.format = ReferenceIqFormat::raw_cu8;
        } else if (value == "raw-cf32") {
            in.format = ReferenceIqFormat::raw_cf32;
        } else if (value == "channel-cf32") {
            in.format = ReferenceIqFormat::channel_cf32;
        } else {
            throw std::runtime_error("Unsupported reference IQ format");
        }
    } else if (key == "path") {
        if (value != "wide" && value != "narrow") {
            throw std::runtime_error("Expected FM path narrow or wide");
        }
        in.path = value == "wide" ? FmPath::wide : FmPath::narrow;
    } else if (key == "input_rate") {
        in.input_rate = number<int>(value, key);
    } else if (key == "tuner_offset_hz") {
        in.tuner_offset_hz = number<int>(value, key);
    } else if (key == "channel_bandwidth_hz") {
        in.channel_bandwidth_hz = number<int>(value, key);
    } else if (key == "gate_dbfs") {
        in.gate_dbfs = number<int>(value, key);
    } else if (key == "first_iq_pair" || key == "iq_pairs") {
        const auto count = number<int64_t>(value, key);
        if (count < 0) {
            throw std::runtime_error("Invalid reference sample interval");
        }
        (key == "first_iq_pair" ? in.first_iq_pair : in.iq_pairs) = count;
    } else if (key == "rf_hz") {
        const auto hz = number<int64_t>(value, key);
        if (hz <= 0 || hz > std::numeric_limits<uint32_t>::max()) {
            throw std::runtime_error("Invalid reference RF frequency");
        }
        in.rf_hz = hz;
    } else if (key == "rf_gain_db") {
        in.rf_gain_db = number<double>(value, key);
    } else if (key == "if_gain_db") {
        in.if_gain_db = number<double>(value, key);
    } else if (key == "first_symbol_iq_pair") {
        in.first_symbol_iq_pair = number<double>(value, key);
    } else if (key == "symbol_clock_ppm") {
        in.symbol_clock_ppm = number<double>(value, key);
    } else if (key == "max_delay_samples") {
        in.max_delay_samples = number<double>(value, key);
    } else if (key == "model_carrier_hz") {
        in.model_carrier_hz = number<double>(value, key);
    } else if (key == "model_gain") {
        in.model_gain = number<double>(value, key);
    } else {
        throw std::runtime_error("Unknown FM reference field: " + key);
    }
}

template<class T>
void optional_number(std::ostream& out, std::optional<T> value)
{
    if (value && std::isfinite(*value)) {
        out << *value;
    } else {
        out << "null";
    }
}

void write_fit(std::ostream& out, const std::optional<FmResidualFit>& fit, double inner)
{
    if (!fit) {
        out << "null";
        return;
    }
    out << "{\"delay_samples_48k\":" << fit->delay_samples
        << ",\"offset_hz\":" << fit->offset_hz << ",\"gain\":" << fit->gain
        << ",\"correlation\":" << fit->correlation << ",\"rms_hz\":" << fit->rms_hz
        << ",\"rms_over_nominal_inner\":" << fit->rms_hz / inner << '}';
}

void write_csv(OutputFile& output, const FmResidualResult& result,
               const ResidualCancel& cancel)
{
    std::ostringstream csv;
    csv.imbue(std::locale::classic());
    const auto flush = [&] {
        const auto text = csv.str();
        output.write(text.data(), text.size());
        csv.str({});
        csv.clear();
    };
    csv << std::setprecision(10)
        << "sample_48k,source_seconds,measured_valid,comparison_valid,measured_hz,"
           "aligned_nominal_hz,aligned_rx_model_hz,nominal_fit_hz,rx_model_fit_hz,"
           "nominal_residual_hz,rx_model_residual_hz,uncorrected_nominal_residual_hz\n";
    for (std::size_t i = 0; i < result.samples.size(); ++i) {
        if (i % 4096 == 0) {
            if (cancel && cancel()) {
                throw std::runtime_error("Reference export cancelled");
            }
            flush();
        }
        const auto& row = result.samples[i];
        csv << i << ',' << result.source_time_zero_seconds + double(i) / result.rate
            << ',' << row.measured_valid << ',' << row.comparison_valid << ',';
        if (row.measured_valid) {
            csv << row.measured_hz;
        }
        if (row.comparison_valid) {
            const auto nominal = fitted_reference_sample(*result.nominal, row.nominal_hz);
            const auto modeled = fitted_reference_sample(*result.modeled, row.modeled_hz);
            csv << ',' << row.nominal_hz << ',' << row.modeled_hz
                << ',' << nominal << ',' << modeled
                << ',' << row.measured_hz - nominal << ',' << row.measured_hz - modeled
                << ',' << row.measured_hz - row.nominal_hz;
        } else {
            csv << ",,,,,,,";
        }
        csv << '\n';
    }
    flush();
}
}

FmReferenceInput read_fm_reference(const std::filesystem::path& path)
{
    std::ifstream file(path);
    if (!file) {
        throw std::runtime_error("Could not open the TX symbol reference");
    }
    FmReferenceInput input;
    std::set<std::string> seen;
    bool header = false;
    for (std::string line; std::getline(file, line);) {
        line = trim(std::move(line));
        if (line.empty()) {
            continue;
        }
        if (line.front() == '#') {
            if (header) {
                continue;
            }
            const auto split = line.find('=');
            if (split != std::string::npos) {
                const auto key = trim(line.substr(1, split - 1));
                if (!seen.insert(key).second) {
                    throw std::runtime_error("Duplicate FM reference field: " + key);
                }
                set_option(input, key, trim(line.substr(split + 1)));
            }
        } else if (!header) {
            if (line != "symbol_index,level") {
                throw std::runtime_error("Expected the TX symbol column header");
            }
            header = true;
        } else {
            const auto split = line.find(',');
            if (split == std::string::npos) {
                throw std::runtime_error("Invalid TX symbol row");
            }
            const auto index = number<int>(trim(line.substr(0, split)), "symbol index");
            const auto value = trim(line.substr(split + 1));
            const auto level = value == "?" ? 0 : number<int>(value, "symbol level");
            if (index < int(input.levels.size()) || index >= max_symbols ||
                (level != 0 && std::abs(int64_t(level)) != 1 && std::abs(int64_t(level)) != 3)) {
                throw std::runtime_error("Invalid or unordered TX symbol row");
            }
            input.levels.resize(index + 1);
            input.levels[index] = level;
        }
    }
    if (file.bad() || !header || input.levels.empty() ||
        !seen.count("fm_reference") || !seen.count("protocol") || !seen.count("format") ||
        !seen.count("input_rate") || !seen.count("first_symbol_iq_pair") ||
        (input.format != ReferenceIqFormat::channel_cf32 && !seen.count("tuner_offset_hz"))) {
        throw std::runtime_error("Incomplete FM reference profile");
    }
    if (input.format == ReferenceIqFormat::channel_cf32 && !seen.count("channel_bandwidth_hz")) {
        input.channel_bandwidth_hz = 0; // A captured channel filter may be unknown.
    }
    return input;
}

void export_fm_residual(const std::filesystem::path& output,
                        const std::filesystem::path& iq,
                        const std::filesystem::path& reference,
                        const FmReferenceInput& input, const FmResidualResult& result,
                        const ResidualCancel& cancel)
{
    std::filesystem::create_directories(output);
    const auto data_path = output / "residual.csv";
    const auto meta_path = output / "metadata.json";
    if (std::filesystem::exists(data_path) || std::filesystem::exists(meta_path)) {
        throw std::runtime_error("Choose an output directory without residual export files");
    }
    OutputFile data(data_path);
    OutputFile metadata(meta_path);
    write_csv(data, result, cancel);

    const auto profile = fm_reference_profile(input.protocol);
    const char* format = input.format == ReferenceIqFormat::raw_cu8 ? "raw-cu8"
                        : input.format == ReferenceIqFormat::raw_cf32 ? "raw-cf32"
                                                                     : "channel-cf32";
    std::ostringstream json;
    json.imbue(std::locale::classic());
    json << std::setprecision(13)
         << "{\"schema_version\":1,\"software_version\":" << json_string(software_version)
         << ",\"signal_stage\":\"prefilter_fm_hz\",\"reference_source\":"
         << json_string(fm_reference_source_name(input.symbol_source))
         << ",\"source\":" << json_string(iq.string())
         << ",\"symbol_file\":" << json_string(reference.string())
         << ",\"protocol\":\"" << (input.protocol == Protocol::m17 ? "m17" : "dmr") << '"'
         << ",\"iq_format\":\"" << format << "\",\"input_rate\":" << input.input_rate
         << ",\"path\":\"" << (input.path == FmPath::wide ? "wide" : "narrow") << '"'
         << ",\"first_iq_pair\":" << input.first_iq_pair << ",\"iq_pairs\":" << result.iq_pairs
         << ",\"first_symbol_iq_pair\":" << input.first_symbol_iq_pair
         << ",\"symbol_clock_ppm\":" << input.symbol_clock_ppm
         << ",\"max_delay_samples_48k\":" << input.max_delay_samples
         << ",\"sample_zero_source_seconds\":" << result.source_time_zero_seconds
         << ",\"sample_rate\":" << result.rate << ",\"sample_count\":" << result.samples.size()
         << ",\"valid_sample_count\":" << result.valid << ",\"gate_dbfs\":" << input.gate_dbfs
         << ",\"tuner_offset_hz\":" << input.tuner_offset_hz
         << ",\"channel_bandwidth_hz\":";
    optional_number(json, input.channel_bandwidth_hz ? std::optional<int>(input.channel_bandwidth_hz)
                                                     : std::nullopt);
    json << ",\"model_rf_half_range_hz\":";
    optional_number(json, result.bandwidth.rf_half_range_hz);
    json << ",\"rf_hz\":";
    optional_number(json, input.rf_hz);
    json << ",\"rf_gain_db\":";
    optional_number(json, input.rf_gain_db);
    json << ",\"if_gain_db\":";
    optional_number(json, input.if_gain_db);
    json << ",\"pulse_rolloff\":" << profile.rolloff
         << ",\"pulse_span_symbols\":" << 2 * profile.half_span_symbols
         << ",\"nominal_inner_hz\":" << result.inner_hz
         << ",\"model_gain\":" << input.model_gain
         << ",\"model_carrier_hz\":" << input.model_carrier_hz
         << ",\"uncorrected_nominal_rms_hz\":";
    optional_number(json, result.valid ? std::optional<double>(result.uncorrected_rms_hz) :
                                        std::nullopt);
    json << ",\"uncorrected_nominal_rms_over_nominal_inner\":";
    optional_number(json, result.valid ? std::optional<double>(result.uncorrected_rms_hz / result.inner_hz)
                                        : std::nullopt);
    json << ",\"nominal_fit\":";
    write_fit(json, result.nominal, result.inner_hz);
    json << ",\"rx_model_fit\":";
    write_fit(json, result.modeled, result.inner_hz);
    json << "}\n";
    const auto info = json.str();
    metadata.write(info.data(), info.size());
    data.close();
    metadata.close();
    data.complete = metadata.complete = true;
}
}
