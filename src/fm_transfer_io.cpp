#include "fm_transfer_io.hpp"

#include "iq_capture.hpp"
#include "level_export.hpp"
#include "version.hpp"

#include <iomanip>
#include <sstream>

namespace dmr {
namespace {
constexpr std::array<const char*, 3> directions{"all", "rising", "falling"};

const char* quality_name(TransferBinQuality quality)
{
    switch (quality) {
    case TransferBinQuality::dc: return "dc";
    case TransferBinQuality::insufficient_segments: return "insufficient_segments";
    case TransferBinQuality::weak_reference: return "weak_reference";
    case TransferBinQuality::low_coherence: return "low_coherence";
    case TransferBinQuality::valid: return "valid";
    }
    throw std::invalid_argument("Unknown transfer quality");
}

template<class T>
void field(std::ostream& out, std::optional<T> value, const char* invalid = "")
{
    if (value) {
        out << *value;
    } else {
        out << invalid;
    }
}

void write(OutputFile& output, const std::ostringstream& stream)
{
    const auto text = stream.str();
    output.write(text.data(), text.size());
}

void write_model(std::ostream& out, const std::optional<TransferStaticModel>& model)
{
    if (!model) {
        out << "null";
        return;
    }
    out << "{\"degree\":" << model->degree
        << ",\"offset_hz\":" << model->coefficients[0]
        << ",\"gain\":" << model->coefficients[1]
        << ",\"quadratic_per_hz\":" << model->coefficients[2]
        << ",\"fit_count\":" << model->fit_count
        << ",\"validation_count\":" << model->validation_count
        << ",\"unsupported_validation_count\":" << model->unsupported_validation_count
        << ",\"min_fit_x_hz\":" << model->min_fit_x_hz
        << ",\"max_fit_x_hz\":" << model->max_fit_x_hz
        << ",\"fit_rms_hz\":" << model->fit_rms_hz
        << ",\"validation_rms_hz\":";
    field(out, model->validation_rms_hz, "null");
    out << ",\"fit_bin_counts\":[";
    const char* sep = "";
    for (auto count : model->fit_bin_counts) {
        out << sep << count;
        sep = ",";
    }
    out << "]}";
}
}

void export_fm_transfer(const std::filesystem::path& output,
                        const std::filesystem::path& iq,
                        const std::filesystem::path& reference,
                        const FmReferenceInput& input,
                        const FmResidualResult& source,
                        const FmTransferConfig& config,
                        const FmTransferResult& transfer)
{
    std::filesystem::create_directories(output);
    OutputFile stat(output / "transfer_static.csv");
    OutputFile dynamic(output / "transfer_dynamic.csv");
    OutputFile scatter(output / "transfer_scatter.csv");
    OutputFile metadata(output / "transfer_metadata.json");
    std::ostringstream bins, response, points, info;
    for (auto* stream : {&bins, &response, &points, &info}) {
        stream->imbue(std::locale::classic());
        *stream << std::setprecision(12);
    }

    bins << "direction,low_hz,high_hz,count,mean_reference_hz,mean_measured_hz,"
            "stddev_measured_hz,p05_measured_hz,p50_measured_hz,p95_measured_hz\n";
    points << "direction,reference_hz,measured_hz\n";
    for (std::size_t direction = 0; direction < directions.size(); ++direction) {
        for (const auto& bin : transfer.static_bins[direction]) {
            bins << directions[direction] << ',' << bin.low_hz << ',' << bin.high_hz
                 << ',' << bin.count;
            for (auto value : {bin.mean_x_hz, bin.mean_y_hz, bin.stddev_y_hz,
                               bin.q05_y_hz, bin.median_y_hz, bin.q95_y_hz}) {
                bins << ',';
                field(bins, value);
            }
            bins << '\n';
        }
        for (const auto& p : transfer.scatter[direction]) {
            points << directions[direction] << ',' << p.x_hz << ',' << p.y_hz << '\n';
        }
    }

    response << "frequency_hz,reference_psd_hz2_per_hz,measured_psd_hz2_per_hz,"
                "quality,coherence,magnitude_db,phase_deg,group_delay_seconds\n";
    for (const auto& bin : transfer.frequency_bins) {
        response << bin.frequency_hz << ',' << bin.reference_psd << ',' << bin.measured_psd
                 << ',' << quality_name(bin.quality);
        for (auto value : {bin.coherence, bin.magnitude_db, bin.phase_deg, bin.group_delay_seconds}) {
            response << ',';
            field(response, value);
        }
        response << '\n';
    }

    const char* format = input.format == ReferenceIqFormat::raw_cu8 ? "raw-cu8"
                        : input.format == ReferenceIqFormat::raw_cf32 ? "raw-cf32" : "channel-cf32";
    info << "{\"schema_version\":1,\"software_version\":" << json_string(software_version)
         << ",\"signal_stage\":\"prefilter_fm_hz\",\"dynamic_model\":\"best_linear_approximation\""
         << ",\"reference_source\":" << json_string(fm_reference_source_name(input.symbol_source))
         << ",\"source\":" << json_string(iq.string())
         << ",\"symbol_file\":" << json_string(reference.string())
         << ",\"protocol\":\"" << (input.protocol == Protocol::m17 ? "m17" : "dmr") << '"'
         << ",\"iq_format\":\"" << format << "\",\"input_rate\":" << input.input_rate
         << ",\"path\":\"" << (input.path == FmPath::wide ? "wide" : "narrow") << '"'
         << ",\"first_iq_pair\":" << input.first_iq_pair << ",\"iq_pairs\":" << source.iq_pairs
         << ",\"rf_hz\":";
    field(info, input.rf_hz, "null");
    info << ",\"rf_gain_db\":";
    field(info, input.rf_gain_db, "null");
    info << ",\"if_gain_db\":";
    field(info, input.if_gain_db, "null");
    info << ",\"tuner_offset_hz\":" << input.tuner_offset_hz
         << ",\"channel_bandwidth_hz\":";
    field(info, input.channel_bandwidth_hz ? std::optional<int>(input.channel_bandwidth_hz)
                                           : std::nullopt, "null");
    info << ",\"gate_dbfs\":" << input.gate_dbfs
         << ",\"sample_zero_source_seconds\":" << source.source_time_zero_seconds
         << ",\"first_symbol_iq_pair\":" << input.first_symbol_iq_pair
         << ",\"symbol_clock_ppm\":" << input.symbol_clock_ppm
         << ",\"model_gain\":" << input.model_gain
         << ",\"model_carrier_hz\":" << input.model_carrier_hz
         << ",\"reference\":\""
         << (config.reference == TransferReference::receiver_model ? "rx_model" : "nominal") << '"'
         << ",\"sample_rate\":" << transfer.rate << ",\"sample_count\":" << transfer.sample_count
         << ",\"valid_sample_count\":" << transfer.valid_samples
         << ",\"removed_delay_samples_48k\":";
    field(info, transfer.removed_delay_samples, "null");
    info << ",\"static_bins\":" << config.static_bins
         << ",\"minimum_static_bin_count\":" << config.minimum_bin_count
         << ",\"fit_end_sample_48k_exclusive\":" << transfer.sample_count / 2
         << ",\"validation_first_sample_48k\":"
         << transfer.sample_count / 2 + FmTransferConfig::validation_guard_samples
         << ",\"linear\":";
    write_model(info, transfer.linear);
    info << ",\"quadratic\":";
    write_model(info, transfer.quadratic);
    info << ",\"welch_fft_size\":" << config.fft_size
         << ",\"welch_window\":\"hann\",\"welch_hop_samples\":" << config.fft_size / 2
         << ",\"welch_segments\":" << transfer.dynamic_segments
         << ",\"minimum_segments\":" << config.minimum_segments
         << ",\"reference_floor_db\":" << config.reference_floor_db
         << ",\"reference_floor_hz2_per_hz\":" << transfer.reference_floor_psd
         << ",\"minimum_coherence\":" << config.minimum_coherence << "}\n";

    write(stat, bins);
    write(dynamic, response);
    write(scatter, points);
    write(metadata, info);
    for (auto* file : {&stat, &dynamic, &scatter, &metadata}) {
        file->close();
    }
    stat.complete = dynamic.complete = scatter.complete = metadata.complete = true;
}
}
