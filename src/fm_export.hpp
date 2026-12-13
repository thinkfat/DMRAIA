#pragma once

#include "fm_measurement.hpp"
#include "fm_spectrum_export.hpp"
#include "iq_capture.hpp"
#include "level_export.hpp"
#include "version.hpp"

#include <algorithm>
#include <iomanip>
#include <sstream>

namespace dmr {
struct FmReplaySource {
    std::string file;
    int rate;
    bool cu8;
    std::optional<int> tuner_offset_hz;
    std::string wide_file;
    double origin_seconds;
};

class FmExport {
public:
    explicit FmExport(const std::filesystem::path& directory)
        : raw(directory / "fm_hz.f32"),
          intervals(directory / "valid_intervals.csv"),
          windows(directory / "measurements.jsonl"),
          metadata(directory / "metadata.json")
    {
        const std::string header = "first_sample_48k,end_sample_48k,segment\n";
        intervals.write(header.data(), header.size());
    }

    void enable_spectrum(const std::filesystem::path& directory, FmSpectrumConfig config,
                         FmSettings fm, FmBandwidth bandwidth, bool m17)
    {
        spectrum.emplace(directory, config, fm, bandwidth, m17);
    }

    void push(FmMeasurement& measurement, FmBranch::Input input)
    {
        raw.write(input.hz.data(), input.hz.size() * sizeof(float));
        constexpr std::size_t batch = 4096;
        for (std::size_t pos = 0; pos < input.hz.size(); pos += batch) {
            const auto count = std::min(batch, input.hz.size() - pos);
            measurement.push(input.hz.data() + pos, input.power.data() + pos,
                             count, &readings);
            measurement.drain([this](const FmSample& sample, uint64_t index) {
                if (spectrum) {
                    spectrum->push(sample, index);
                }
                if (sample.segment != segment) {
                    close_interval(index);
                    segment = sample.segment;
                    first = index;
                }
            });
            for (const auto& window : readings) {
                std::ostringstream line;
                line.imbue(std::locale::classic());
                line << std::setprecision(12)
                     << "{\"first_sample_48k\":" << window.first_sample
                     << ",\"end_sample_48k\":" << window.end_sample
                     << ",\"segment\":" << window.segment
                     << ",\"required_rf_half_range_hz\":" << window.required_half_range_hz
                     << ",\"bandwidth_limited\":" << (window.bandwidth_limited ? "true" : "false")
                     << ",\"mean_hz\":";
                optional_number(line, window.mean_hz);
                line << ",\"rms_deviation_hz\":";
                optional_number(line, window.rms_hz);
                line << "}\n";
                write(windows, line);
            }
        }
    }

    void finish(const FmReading& reading, FmSettings settings,
                const FmReplaySource& source)
    {
        close_interval(reading.samples);
        std::ostringstream info;
        info.imbue(std::locale::classic());
        info << std::setprecision(13)
             << "{\"schema_version\":1,\"software\":\"dmr_replay\",\"software_version\":"
             << json_string(software_version)
             << ",\"signal_stage\":\"prefilter_fm_hz\",\"center_reference\":\"tuned_channel\""
             << ",\"path\":\"" << (settings.path == FmPath::wide ? "wide" : "narrow") << '"'
             << ",\"source\":" << json_string(source.file) << ",\"source_rate\":" << source.rate
             << ",\"source_format\":\"" << (source.cu8 ? "cu8" : "cf32") << '"'
             << ",\"wide_iq_source\":";
        if (source.wide_file.empty()) {
            info << "null";
        } else {
            info << json_string(source.wide_file);
        }
        info << ",\"tuner_offset_hz\":";
        optional_number(info, source.tuner_offset_hz);
        info << ",\"sample_rate\":" << FmMeasurement::rate
             << ",\"format\":\"float32_le\",\"units\":\"Hz\""
             << ",\"sample_zero_source_seconds\":" << source.origin_seconds
             << ",\"measure_samples\":" << FmMeasurement::window_samples
             << ",\"gate_dbfs\":" << settings.gate_dbfs
             << ",\"settling_samples\":" << FmMeasurement::settling_samples
             << ",\"declared_peak_hz\":" << settings.peak_hz
             << ",\"declared_modulation_hz\":" << settings.modulation_hz
             << ",\"nominal_iq_bandwidth_hz\":";
        optional_number(info, reading.bandwidth.iq_bandwidth_hz);
        info << ",\"planning_rf_half_range_hz\":";
        optional_number(info, reading.bandwidth.rf_half_range_hz);
        info << ",\"baseband_limit_hz\":" << reading.bandwidth.baseband_limit_hz
             << ",\"sample_count\":" << reading.samples
             << ",\"valid_sample_count\":" << reading.valid_samples
             << ",\"dropped_samples\":" << reading.dropped_samples
             << ",\"overflows\":" << reading.overflows << "}\n";
        write(metadata, info);
        if (spectrum) {
            spectrum->finish();
        }
        for (auto* file : {&raw, &intervals, &windows, &metadata}) {
            file->close();
        }
    }

    void keep()
    {
        if (spectrum) {
            spectrum->keep();
        }
        raw.complete = intervals.complete = windows.complete = metadata.complete = true;
    }

private:
    OutputFile raw;
    OutputFile intervals;
    OutputFile windows;
    OutputFile metadata;
    std::optional<FmSpectrumExport> spectrum;
    uint64_t first = 0;
    uint64_t segment = 0;
    std::vector<FmWindow> readings;

    template <class T>
    static void optional_number(std::ostream& out, std::optional<T> value)
    {
        if (value) {
            out << *value;
        } else {
            out << "null";
        }
    }

    static void write(OutputFile& file, const std::ostringstream& out)
    {
        const auto text = out.str();
        file.write(text.data(), text.size());
    }

    void close_interval(uint64_t end)
    {
        if (!segment) {
            return;
        }
        std::ostringstream line;
        line.imbue(std::locale::classic());
        line << first << ',' << end << ',' << segment << '\n';
        write(intervals, line);
    }
};
}
