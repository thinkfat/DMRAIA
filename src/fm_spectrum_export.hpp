#pragma once

#include "fm_spectrum.hpp"
#include "iq_capture.hpp"

#include <iomanip>
#include <sstream>

namespace dmr {
class FmSpectrumExport {
public:
    FmSpectrumExport(const std::filesystem::path& directory, FmSpectrumConfig config,
                     FmSettings fm, FmBandwidth bandwidth, bool m17)
        : config(config), m17(m17), analyzer(config, fm, bandwidth),
          reports(directory / "fm_spectrum.jsonl"),
          bins(directory / "fm_spectrum.csv")
    {
    }

    void push(const FmSample& sample, uint64_t index)
    {
        if (!analyzer.push(sample, index)) {
            return;
        }
        const auto* reading = analyzer.reading();
        if (!reading) {
            return;
        }
        last = *reading;
        std::ostringstream line;
        line.imbue(std::locale::classic());
        line << std::setprecision(12)
             << "{\"schema_version\":1,\"signal_stage\":\"prefilter_fm_hz\",\"protocol\":\""
             << (m17 ? "m17" : "dmr") << "\",\"sample_rate\":" << FmMeasurement::rate
             << ",\"first_sample_48k\":" << reading->first_sample
             << ",\"end_sample_48k\":" << reading->end_sample
             << ",\"segment\":" << reading->segment
             << ",\"fft_size\":" << config.bins
             << ",\"fft_window\":\"" << fft_window_name(config.window) << '"'
             << ",\"requested_averages\":" << config.averages
             << ",\"averages\":" << reading->averages
             << ",\"dc_removed\":" << boolean(config.remove_dc)
             << ",\"dc_hz\":" << reading->dc_hz
             << ",\"ac_rms_hz\":" << reading->ac_rms_hz
             << ",\"peak_positive_hz\":" << reading->peak_positive_hz
             << ",\"peak_negative_hz\":" << reading->peak_negative_hz
             << ",\"coherent_gain\":" << reading->coherent_gain
             << ",\"enbw_hz\":" << reading->enbw_hz
             << ",\"bin_hz\":" << reading->bin_hz
             << ",\"fundamental_mode\":\"" << (config.fundamental_hz ? "manual" : "auto") << '"'
             << ",\"requested_fundamental_hz\":";
        number(line, config.fundamental_hz ? std::optional<double>(config.fundamental_hz) :
                                            std::nullopt);
        line << ",\"fundamental_hz\":";
        number(line, reading->fundamental_hz);
        line << ",\"fundamental_rms_hz\":";
        number(line, reading->harmonics[0].rms_hz);
        line << ",\"requested_harmonics\":" << config.harmonics
             << ",\"highest_harmonic\":" << reading->highest_harmonic
             << ",\"usable_hz\":" << reading->usable_hz
             << ",\"rf_bandwidth_known\":" << boolean(reading->bandwidth_known)
             << ",\"bandwidth_limited\":" << boolean(reading->bandwidth_limited)
             << ",\"thd_percent\":";
        number(line, reading->thd_percent);
        line << ",\"harmonics\":[";
        for (int h = 0; h < config.harmonics; ++h) {
            if (h) {
                line << ',';
            }
            line << "{\"order\":" << h + 1 << ",\"rms_hz\":";
            number(line, reading->harmonics[h].rms_hz);
            line << ",\"dbc\":";
            number(line, reading->harmonics[h].dbc);
            line << '}';
        }
        line << "]}\n";
        write(reports, line);
    }

    void finish()
    {
        std::ostringstream csv;
        csv.imbue(std::locale::classic());
        csv << std::setprecision(12)
            << "first_sample_48k,end_sample_48k,segment,bin_hz,bin_rms_hz,psd_hz2_per_hz\n";
        if (last) {
            for (std::size_t k = 0; k < last->bin_rms_squared_hz2.size(); ++k) {
                const auto p = last->bin_rms_squared_hz2[k];
                csv << last->first_sample << ',' << last->end_sample << ',' << last->segment
                    << ',' << k * last->bin_hz << ',' << std::sqrt(p)
                    << ',' << p / last->enbw_hz << '\n';
            }
        }
        write(bins, csv);
        reports.close();
        bins.close();
    }

    void keep()
    {
        reports.complete = bins.complete = true;
    }

private:
    static const char* boolean(bool value)
    {
        return value ? "true" : "false";
    }

    static void number(std::ostream& out, std::optional<double> value)
    {
        if (value) {
            out << *value;
        } else {
            out << "null";
        }
    }

    static void write(OutputFile& file, const std::ostringstream& contents)
    {
        const auto text = contents.str();
        file.write(text.data(), text.size());
    }

    FmSpectrumConfig config;
    bool m17;
    FmSpectrumAnalyzer analyzer;
    OutputFile reports;
    OutputFile bins;
    std::optional<FmSpectrumReading> last;
};
}
