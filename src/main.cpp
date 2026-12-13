#include "analyzer.hpp"
#include "decoder.h"
#include "fm_export.hpp"
#include "fm_residual_io.hpp"
#include "fm_transfer_io.hpp"
#include "frontend.hpp"
#include "history_export.hpp"
#include "iq_capture.hpp"
#include "level_export.hpp"
#include "m17_receiver.hpp"
#include "m17_audio.hpp"
#include "modulation.hpp"
#include "raw_frontend.hpp"
#include "rtl_input.hpp"
#include "version.hpp"
#include "slot_state.hpp"
#include "spectrum.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <sstream>
#include <stdexcept>

namespace fs = std::filesystem;

using dmr::OutputFile;
volatile std::sig_atomic_t interrupted = 0;
void interrupt_live(int)
{
    interrupted = 1;
}
struct Options {
    std::optional<dmr::RtlSettings> live;
    int seconds = 0;
    fs::path capture;
    fs::path input;
    fs::path wav;
    fs::path events;
    fs::path states;
    fs::path checkpoints;
    fs::path measurements;
    fs::path level_stats;
    fs::path symbol_history;
    fs::path fm_analysis;
    dmr::FmSettings fm;
    std::optional<dmr::FmSpectrumConfig> fm_spectrum;
    std::optional<int> fm_input_bandwidth;
    bool fm_only = false;
    int level_window = dmr::LevelAnalysis::default_window;
    int level_minimum = dmr::LevelAnalysis::default_minimum_count;
    int level_mask = dmr::LevelAnalysis::all_levels;
    fs::path spectrum;
    fs::path wide_iq;
    std::vector<int> blocks{4096};
    int slot = 2;
    int raw_rate = 0;
    std::optional<int> channel_rate;
    bool m17 = false;
    std::optional<int> tuner_offset;
    std::optional<int> channel_bw;
    std::string raw_format;
    std::optional<dmr::ReceiveFilter> receive_filter;
};
int integer(const std::string& s, int low, int high)
{
    int v = 0;
    auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    if (r.ec != std::errc{} || r.ptr != s.data() + s.size() || v < low ||
        v > high) {
        throw std::runtime_error("Invalid number: " + s);
    }
    return v;
}
Options parse(int argc, char** argv)
{
    if (argc < 2) {
        throw std::runtime_error("Expected channel IQ input. See --help.");
    }
    Options o;
    o.input = argv[1];
    int first = 2;
    if (o.input == "--rtl") {
        if (argc < 3) {
            throw std::runtime_error("--rtl needs a device index");
        }
        o.live.emplace();
        o.live->index = integer(argv[2], 0, 65535);
        o.raw_rate = 256000;
        first = 3;
    }
    for (int i = first; i < argc; ++i) {
        std::string opt = argv[i];
        if (opt == "--rrc-bypass") {
            o.receive_filter = dmr::ReceiveFilter::bypass;
            continue;
        }
        if (opt == "--fm-only") {
            o.fm_only = true;
            continue;
        }
        if (opt == "--fm-spectrum") {
            if (!o.fm_spectrum) {
                o.fm_spectrum.emplace();
            }
            continue;
        }
        if (++i == argc) {
            throw std::runtime_error("Missing value for " + opt);
        }
        std::string value = argv[i];
        if (opt == "--rx-filter") {
            if (value == "rrc-0.2") {
                o.receive_filter = dmr::ReceiveFilter::rrc;
            } else if (value == "rrc-0.5") {
                o.receive_filter = dmr::ReceiveFilter::rrc_05;
            } else if (value == "rc-0.5") {
                o.receive_filter = dmr::ReceiveFilter::rc_05;
            } else if (value == "bypass") {
                o.receive_filter = dmr::ReceiveFilter::bypass;
            } else {
                throw std::runtime_error("Invalid receive filter: " + value);
            }
        } else if (opt == "--protocol") {
            if (value != "dmr" && value != "m17") {
                throw std::runtime_error("Expected protocol dmr or m17");
            }
            o.m17 = value == "m17";
        } else if (opt == "--channel-rate") {
            o.channel_rate = integer(value, 48000, 64000);
            if (*o.channel_rate != 48000 && *o.channel_rate != 64000) {
                throw std::runtime_error("Channel IQ rate must be 48000 or 64000");
            }
        } else if (opt == "--channel-hz" && o.live) {
            o.live->channel = integer(value, 1, 2000000000);
        } else if (opt == "--ppm" && o.live) {
            o.live->ppm = integer(value, -100000, 100000);
        } else if (opt == "--gain-db" && o.live) {
            std::size_t end = 0;
            double gain = std::stod(value, &end);
            if (!std::isfinite(gain) || end != value.size() || gain < -10 ||
                gain > 100) {
                throw std::runtime_error("Invalid RF gain");
            }
            o.live->gain_tenths = std::lround(gain * 10);
        } else if (opt == "--if-gain-db" && o.live) {
            o.live->if_db = integer(value, 3, 56);
        } else if (opt == "--seconds" && o.live) {
            o.seconds = integer(value, 1, 86400);
        } else if (opt == "--record-iq" && o.live) {
            o.capture = value;
        } else if (opt == "--slot") {
            o.slot = integer(value, 0, 2);
        } else if (opt == "--raw-rate") {
            o.raw_rate = integer(
                value, dmr::RawFrontend::min_rate, dmr::RawFrontend::max_rate);
        } else if (opt == "--tuner-offset") {
            o.tuner_offset = integer(value,
                                     -dmr::RawFrontend::max_rate / 2,
                                     dmr::RawFrontend::max_rate / 2);
        } else if (opt == "--channel-bw") {
            o.channel_bw = integer(value, 6000, 16000);
        } else if (opt == "--raw-format") {
            o.raw_format = value;
        } else if (opt == "--wav") {
            o.wav = value;
        } else if (opt == "--spectrum") {
            o.spectrum = value;
        } else if (opt == "--wide-iq") {
            o.wide_iq = value;
        } else if (opt == "--fm-analysis") {
            o.fm_analysis = value;
        } else if (opt == "--fm-path") {
            if (value != "narrow" && value != "wide") {
                throw std::runtime_error("Expected FM path narrow or wide");
            }
            o.fm.path = value == "wide" ? dmr::FmPath::wide : dmr::FmPath::narrow;
        } else if (opt == "--fm-peak-hz") {
            o.fm.peak_hz = integer(value, 0, 48000);
        } else if (opt == "--fm-modulation-hz") {
            o.fm.modulation_hz = integer(value, 0, 48000);
        } else if (opt == "--fm-gate-dbfs") {
            o.fm.gate_dbfs = integer(value, -140, 0);
        } else if (opt == "--fm-input-bw") {
            o.fm_input_bandwidth = integer(value, 1, 64000);
        } else if (opt == "--fm-fft-size" || opt == "--fm-fft-window" ||
                   opt == "--fm-fft-averages" || opt == "--fm-fft-dc" ||
                   opt == "--fm-fundamental-hz" || opt == "--fm-harmonics") {
            auto& fft = o.fm_spectrum ? *o.fm_spectrum : o.fm_spectrum.emplace();
            if (opt == "--fm-fft-size") {
                fft.bins = integer(value, 512, 16384);
                if (!dmr::SpectrumConfig::valid_bins(fft.bins)) {
                    throw std::runtime_error("FM FFT length must be a power of two");
                }
            } else if (opt == "--fm-fft-window") {
                const auto window = dmr::parse_fft_window(value);
                if (!window) {
                    throw std::runtime_error("Unknown FM FFT window: " + value);
                }
                fft.window = *window;
            } else if (opt == "--fm-fft-averages") {
                fft.averages = integer(value, 1, dmr::FmSpectrumConfig::max_averages);
            } else if (opt == "--fm-fft-dc") {
                if (value != "keep" && value != "remove") {
                    throw std::runtime_error("Expected --fm-fft-dc keep or remove");
                }
                fft.remove_dc = value == "remove";
            } else if (opt == "--fm-fundamental-hz") {
                if (value == "auto") {
                    fft.fundamental_hz = 0;
                } else {
                    std::istringstream input(value);
                    input.imbue(std::locale::classic());
                    double hz = 0;
                    if (!(input >> hz) || input.peek() != EOF || !(hz > 0 && hz < 24000)) {
                        throw std::runtime_error("Invalid FM fundamental: " + value);
                    }
                    fft.fundamental_hz = hz;
                }
            } else {
                fft.harmonics = integer(value, 2, dmr::FmSpectrumConfig::max_harmonics);
            }
        } else if (opt == "--measurements") {
            o.measurements = value;
        } else if (opt == "--level-stats") {
            o.level_stats = value;
        } else if (opt == "--symbol-history") {
            o.symbol_history = value;
        } else if (opt == "--level-window") {
            o.level_window = integer(value, 256, 4096);
            if (!dmr::LevelAnalysis::valid_window(o.level_window)) {
                throw std::runtime_error("Expected level window 256/512/1024/2048/4096");
            }
        } else if (opt == "--level-min-count") {
            o.level_minimum = integer(value, 1, 4096);
        } else if (opt == "--level-fit-mask") {
            o.level_mask = integer(value, 1, 15);
            if (!(o.level_mask & (o.level_mask - 1))) {
                throw std::runtime_error("Level fit requires at least two selected tones");
            }
        } else if (opt == "--slot-states") {
            o.states = value;
        } else if (opt == "--events") {
            o.events = value;
        } else if (opt == "--checkpoints") {
            o.checkpoints = value;
        } else if (opt == "--block-size") {
            std::istringstream in(value);
            std::string item;
            o.blocks.clear();
            while (std::getline(in, item, ',')) {
                o.blocks.push_back(integer(item, 1, 1048576));
            }
            if (o.blocks.empty() || value.back() == ',') {
                throw std::runtime_error("Empty block size");
            }
        } else {
            throw std::runtime_error("Unknown option: " + opt);
        }
    }
    if (o.events.empty() && !o.fm_only) {
        throw std::runtime_error("--events is required");
    }
    if (o.fm_only && (o.fm_analysis.empty() || !o.wav.empty() || !o.states.empty() ||
                      !o.measurements.empty() || !o.checkpoints.empty() ||
                      !o.level_stats.empty() || !o.symbol_history.empty())) {
        throw std::runtime_error("--fm-only requires --fm-analysis and excludes decoder exports");
    }
    if (o.fm_spectrum && o.fm_analysis.empty()) {
        throw std::runtime_error("--fm-spectrum requires --fm-analysis");
    }
    const bool wide_fm = !o.fm_analysis.empty() && o.fm.path == dmr::FmPath::wide;
    if (wide_fm && !o.raw_rate && o.wide_iq.empty()) {
        throw std::runtime_error("Wide FM requires Raw IQ or a centered --wide-iq companion");
    }
    if (o.fm_input_bandwidth && (o.raw_rate || o.fm_analysis.empty() ||
                               *o.fm_input_bandwidth > o.channel_rate.value_or(64000))) {
        throw std::runtime_error("--fm-input-bw describes usable bandwidth for Channel IQ FM replay");
    }
    if ((o.raw_rate || o.live) && o.channel_rate) {
        throw std::runtime_error("--channel-rate is for Channel IQ replay");
    }
    if (!o.fm_only && !o.m17 && (o.channel_rate == 48000 ||
                   o.receive_filter == dmr::ReceiveFilter::rrc_05)) {
        throw std::runtime_error("48 kS/s Channel IQ and RRC 0.5 require M17 mode");
    }
    if (o.m17 && (!o.states.empty() || !o.measurements.empty() ||
                  !o.checkpoints.empty())) {
        throw std::runtime_error(
            "DMR slot states, measurements and checkpoints require DMR mode");
    }
    if (!o.wide_iq.empty() && o.spectrum.empty() && !wide_fm) {
        throw std::runtime_error("--wide-iq requires --spectrum or Wide FM analysis");
    }
    if (o.raw_rate && !dmr::RawFrontend::valid_rate(o.raw_rate)) {
        throw std::runtime_error(
            "Raw rate must be 225001–300000 or 900001–3200000 S/s");
    }
    if (!o.raw_rate &&
        (o.tuner_offset || o.channel_bw || !o.raw_format.empty())) {
        throw std::runtime_error("Raw input options require --raw-rate");
    }
    if (o.raw_rate && !o.wide_iq.empty()) {
        throw std::runtime_error("Raw input provides both branches");
    }
    if (!o.raw_format.empty() && o.raw_format != "cf32" &&
        o.raw_format != "cu8") {
        throw std::runtime_error("Expected raw format cf32 or cu8");
    }
    if (o.live) {
        if (!o.fm_analysis.empty()) {
            throw std::runtime_error("--fm-analysis exports IQ file replay; use the GUI for live FM");
        }
        if (!o.symbol_history.empty()) {
            throw std::runtime_error("--symbol-history requires IQ file replay");
        }
        if (!o.level_stats.empty()) {
            throw std::runtime_error("--level-stats requires IQ file replay");
        }
        if (!o.live->channel) {
            throw std::runtime_error("--rtl requires --channel-hz");
        }
        if (!o.raw_format.empty() && o.raw_format != "cu8") {
            throw std::runtime_error("RTL input is cu8");
        }
        o.raw_format = "cu8";
    }
    if (o.raw_rate && !o.tuner_offset) {
        o.tuner_offset = o.raw_rate > 300000 ? 100000
                         : dmr::RawFrontend::valid_offset(o.raw_rate, 96000)
                             ? 96000
                             : 80000;
    }
    if (o.live) {
        o.live->rate = o.raw_rate;
        o.live->offset = *o.tuner_offset;
    }
    return o;
}
void wav_header(OutputFile& file, uint32_t bytes, uint16_t channels)
{
    if (std::fseek(file.stream, 0, SEEK_SET)) {
        throw std::runtime_error("Cannot seek WAV");
    }
    uint32_t riff = bytes + 36;
    uint32_t fmt = 16;
    uint32_t rate = 8000;
    uint16_t align = channels * sizeof(int16_t);
    uint32_t byte_rate = rate * align;
    uint16_t pcm = 1;
    uint16_t bits = 16;
    file.write("RIFF", 4);
    file.write(&riff, 4);
    file.write("WAVEfmt ", 8);
    file.write(&fmt, 4);
    file.write(&pcm, 2);
    file.write(&channels, 2);
    file.write(&rate, 4);
    file.write(&byte_rate, 4);
    file.write(&align, 2);
    file.write(&bits, 2);
    file.write("data", 4);
    file.write(&bytes, 4);
}
// Export a snapshot with the same frequency and time orientation as the live panels.
void export_spectrum(const dmr::Spectrum& spec,
                     bool wide,
                     OutputFile& curve,
                     OutputFile& image,
                     OutputFile& meta)
{
    std::string columns = "frequency_hz,psd_dbfs_hz\n";
    curve.write(columns.data(), columns.size());
    for (int i = 0; spec.last_spectrum_end && i < spec.bin_count(); ++i) {
        double f = spec.frequency(i);
        if (std::abs(f) <= 12500 &&
            std::fprintf(curve.stream, "%.9g,%.9g\n", f, spec.dbfs_hz[i]) < 0) {
            throw std::runtime_error("PSD write failed");
        }
    }
    std::string header = "P6\n512 235\n255\n";
    image.write(header.data(), header.size());
    auto palette = spec.palette();
    std::array<unsigned char, 3 * dmr::Spectrum::width> line{};
    for (int age = 0; age < spec.history; ++age) {
        const auto* row = static_cast<uint64_t>(age) < spec.rows
                              ? &spec.row_by_age(age)
                              : nullptr;
        for (int x = 0; x < spec.width; ++x) {
            const auto& rgb = palette[row ? (*row)[x] : 0];
            std::copy(rgb.begin(), rgb.end(), line.begin() + 3 * x);
        }
        image.write(line.data(), line.size());
    }
    std::ostringstream info;
    info.precision(12);
    info << "profile=" << (wide ? "wideband" : "channel_filtered")
         << "\nframes=" << spec.frames << "\nactive_frames=" << spec.active
         << "\nlast_spectrum_end_48k=" << spec.last_spectrum_end
         << "\nwaterfall_rows_total=" << spec.rows
         << "\nlast_waterfall_end_48k=" << 4096 * spec.rows << "\n";
    if (spec.metrics) {
        const auto& m = *spec.metrics;
        info << "obw99_hz=" << m.obw() << "\nacp_lower_dbc=" << m.lower_acp
             << "\nacp_upper_dbc=" << m.upper_acp
             << "\nout_of_channel_dbc=" << m.out_of_channel
             << "\nnoise_floor_dbfs_hz=" << m.noise
             << "\nchannel_power_dbfs=" << m.channel
             << "\nfloor_limited=" << m.floor_limited << "\n";
    }
    const auto str = info.str();
    meta.write(str.data(), str.size());
}
void replay(const Options& o)
{
    static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
    uint16_t one = 1;
    if (*reinterpret_cast<const unsigned char*>(&one) != 1) {
        throw std::runtime_error("Little-endian host required");
    }
    std::ifstream in;
    if (!o.live) {
        in.open(o.input, std::ios::binary);
        if (!in) {
            throw std::runtime_error("Cannot open IQ: " + o.input.string());
        }
    }
    std::optional<dmr::M17Receiver> m17;
    std::optional<dmr::M17Audio> m17_audio;
    std::unique_ptr<void, decltype(&dmr_voice_destroy)> voice(
        nullptr, dmr_voice_destroy);
    if (!o.fm_only && o.m17) {
        m17.emplace();
        if (!o.wav.empty()) {
            m17_audio.emplace();
        }
    } else if (!o.fm_only) {
        voice.reset(dmr_voice_create(!o.wav.empty()));
        if (!voice) {
            throw std::bad_alloc();
        }
        dmr_voice_select(voice.get(), o.slot);
    }
    std::unique_ptr<OutputFile> wav;
    const uint16_t wav_channels = m17 ? 2 : 1;
    if (!o.wav.empty()) {
        if (m17_audio ? !*m17_audio : !dmr_voice_has_audio(voice.get())) {
            throw std::runtime_error(
                "WAV export requires a compatible audio decoder plugin. Omit --wav to analyze without audio.");
        }
        wav = std::make_unique<OutputFile>(o.wav);
        wav_header(*wav, 0, wav_channels);
    }
    std::unique_ptr<OutputFile> events;
    if (!o.events.empty()) {
        events = std::make_unique<OutputFile>(o.events);
    }
    std::optional<dmr::RawFrontend> raw;
    if (o.raw_rate) {
        raw.emplace(o.raw_rate, *o.tuner_offset, o.channel_bw.value_or(12000));
    }
    std::ifstream wide;
    std::unique_ptr<dmr::Spectrum> spectrum;
    std::unique_ptr<OutputFile> curve;
    std::unique_ptr<OutputFile> waterfall;
    std::unique_ptr<OutputFile> spectral_info;
    dmr::IQResampler channel_resampler;
    dmr::IQResampler wide_resampler;
    std::vector<dmr::IQ> channel48;
    std::vector<dmr::IQ> wide48;
    if (!o.wide_iq.empty()) {
        wide.open(o.wide_iq, std::ios::binary);
        if (!wide) {
            throw std::runtime_error("Cannot open wideband IQ");
        }
    }
    if (!o.spectrum.empty()) {
        fs::create_directories(o.spectrum);
        spectrum =
            std::make_unique<dmr::Spectrum>(raw.has_value() || wide.is_open());
        curve = std::make_unique<OutputFile>(o.spectrum / "spectrum.csv");
        waterfall = std::make_unique<OutputFile>(o.spectrum / "waterfall.ppm");
        spectral_info =
            std::make_unique<OutputFile>(o.spectrum / "spectrum.txt");
    }
    dmr::Modulation modulation;
    std::unique_ptr<OutputFile> quality;
    std::unique_ptr<OutputFile> histogram;
    std::unique_ptr<OutputFile> eye;
    if (!o.measurements.empty()) {
        fs::create_directories(o.measurements);
        quality =
            std::make_unique<OutputFile>(o.measurements / "modulation.csv");
        histogram =
            std::make_unique<OutputFile>(o.measurements / "histogram.u32");
        eye = std::make_unique<OutputFile>(o.measurements / "eye.u32");
        std::string columns =
            "symbols,valid,offset_hz,inner_hz,outer_hz,rms_hz,rms_over_inner,display_center_hz\n";
        quality->write(columns.data(), columns.size());
    }
    dmr::SlotState slot_state;
    std::unique_ptr<OutputFile> states;
    if (!o.states.empty()) {
        states = std::make_unique<OutputFile>(o.states);
        std::string columns =
            "sample_48k,ts1_state,ts1_tg,ts1_source,ts2_state,ts2_tg,ts2_source,"
            "ts1_destination_type,ts1_destination,ts2_destination_type,ts2_destination\n";
        states->write(columns.data(), columns.size());
    }
    std::string previous;
    auto record = [&](int64_t sample) {
        if (!states) {
            return;
        }
        std::string fields;
        const auto rows = slot_state.snapshot(sample);
        for (const auto& row : rows) {
            fields += ",";
            fields += dmr::label(row.state);
            for (auto id : {row.tg, row.source}) {
                fields += ",";
                if (id) {
                    fields += std::to_string(*id);
                }
            }
        }
        for (const auto& row : rows) {
            if (row.destination) {
                fields += row.destination->kind == dmr::DestinationKind::group
                              ? ",group,"
                              : ",individual,";
                fields += std::to_string(row.destination->id);
            } else {
                fields += ",,";
            }
        }
        if (fields != previous) {
            std::string line = std::to_string(sample) + fields + "\n";
            states->write(line.data(), line.size());
            previous = fields;
        }
    };
    std::vector<std::unique_ptr<OutputFile>> dumps;
    if (!o.checkpoints.empty()) {
        fs::create_directories(o.checkpoints);
        for (auto name : {"fm64_hz",
                          "fm48_hz",
                          "rrc48_hz",
                          "aligned48_power",
                          "symbols_hz"}) {
            dumps.emplace_back(std::make_unique<OutputFile>(
                o.checkpoints / (std::string(name) + ".f32")));
        }
    }
    if (!dumps.empty() && raw) {
        for (auto name : {"channel64.cf32", "wide64.cf32"}) {
            dumps.emplace_back(
                std::make_unique<OutputFile>(o.checkpoints / name));
        }
    }
    const std::string header =
        m17 ? "sample_48k,frame,crc_ok,source,destination,type,offset_hz,"
              "correlation,inverted,lsf_hex\n"
            : "sample_48k,slot,pattern\n";
    if (events) {
        events->write(header.data(), header.size());
    }
    const int channel_rate = o.channel_rate.value_or(64000);
    const auto receive_filter = o.receive_filter.value_or(
        m17 ? dmr::ReceiveFilter::rrc_05 : dmr::ReceiveFilter::rrc);
    const auto protocol = m17 ? dmr::Protocol::m17 : dmr::Protocol::dmr;
    constexpr const char* filters[] = {"rrc-0.2", "rc-0.5", "bypass", "rrc-0.5"};
    const auto* filter_name = filters[static_cast<int>(receive_filter)];
    std::unique_ptr<OutputFile> history_output;
    std::optional<dmr::SymbolHistory> history;
    std::optional<dmr::DmrHistory> dmr_history;
    std::vector<dmr::SymbolObservation> observations;
    if (!o.symbol_history.empty()) {
        history_output = std::make_unique<OutputFile>(o.symbol_history);
        history.emplace(protocol);
        if (!m17) {
            dmr_history.emplace();
        }
    }
    auto* observed = history ? &observations : nullptr;
    std::unique_ptr<OutputFile> level_output;
    dmr::LevelAnalysis levels;
    dmr::M17Samples level_samples;
    if (!o.level_stats.empty()) {
        level_output = std::make_unique<OutputFile>(o.level_stats);
        levels.configure(o.level_window);
        std::ostringstream info;
        info.imbue(std::locale::classic());
        info << "{\"kind\":\"metadata\",\"schema_version\":1,\"software\":\"dmr_replay\""
             << ",\"software_version\":\"" << dmr::software_version
             << "\",\"protocol\":\""
             << (m17 ? "m17" : "dmr")
             << "\",\"signal_stage\":\"symbol_sample_hz\",\"source_kind\":\"iq_file\""
             << ",\"source\":" << dmr::json_string(o.input.string())
             << ",\"input_rate\":" << (raw ? o.raw_rate : channel_rate)
             << ",\"input_format\":\"" << (o.raw_format == "cu8" ? "cu8" : "cf32")
             << "\",\"rx_filter\":\"" << filter_name
             << "\",\"symbol_rate\":4800,\"sample_clock_hz\":48000"
             << ",\"gate_dbfs\":-75,\"classification\":\"existing_four_tone_fit\""
             << ",\"timing\":\"" << (m17 ? "frame_sync" : "native_timing_lock") << '"'
             << ",\"center_reference\":\"tuned_channel\",\"fit_method\":\"equal_cluster_means\""
             << ",\"window_symbols\":" << o.level_window
             << ",\"hop_symbols\":" << dmr::LevelAnalysis::hop
             << ",\"minimum_count\":" << o.level_minimum
             << ",\"fit_mask\":" << o.level_mask;
        if (raw) {
            info << ",\"channel_bandwidth_hz\":" << o.channel_bw.value_or(12000)
                 << ",\"tuner_offset_hz\":" << *o.tuner_offset;
        }
        info << "}\n";
        const auto metadata = info.str();
        level_output->write(metadata.data(), metadata.size());
    }
    const auto export_levels = [&](const dmr::LevelWindow& window) {
        const auto json = dmr::level_json(window, dmr::nominal_inner_hz(protocol),
                                         o.level_mask, o.level_minimum);
        level_output->write(json.data(), json.size());
    };
    dmr::ChannelFrontend frontend(receive_filter, channel_rate);
    std::optional<dmr::FmBranch> fm;
    std::optional<dmr::FmExport> fm_export;
    const bool wide_fm = !o.fm_analysis.empty() && o.fm.path == dmr::FmPath::wide;
    if (!o.fm_analysis.empty()) {
        fs::create_directories(o.fm_analysis);
        fm_export.emplace(o.fm_analysis);
        auto bandwidth = dmr::fm_bandwidth(o.fm.path, channel_rate,
            raw ? std::optional<int>(o.channel_bw.value_or(12000)) : std::nullopt,
            o.fm_input_bandwidth);
        fm.emplace(o.fm, channel_rate, bandwidth);
        if (o.fm_spectrum) {
            fm_export->enable_spectrum(o.fm_analysis, *o.fm_spectrum, o.fm, bandwidth, o.m17);
        }
    }
    const auto spectrum_iq = [&](dmr::IQResampler& resampler,
                                 const float* input, std::size_t count,
                                 std::vector<dmr::IQ>& out) {
        if (channel_rate == 64000) {
            resampler.process(input, count, out);
        } else {
            out.resize(count);
            for (std::size_t i = 0; i < count; ++i) {
                out[i] = {input[2 * i], input[2 * i + 1]};
            }
        }
    };
    dmr::ChannelBlock block;
    dmr::Analyzer timing;
    dmr::Output output;
    std::vector<dmr::M17LinkSetup> link_setup;
    std::vector<dmr::M17VoiceFrame> m17_frames;
    uint64_t valid_links = 0;
    uint64_t rejected_links = 0;
    uint64_t recovered_links = 0;
    std::size_t max_block = *std::max_element(o.blocks.begin(), o.blocks.end());
    std::vector<float> iq(2 * max_block);
    std::vector<float> channel64;
    std::vector<float> wide64;
    const bool cu8 = o.raw_format == "cu8";
    const int pair_bytes = cu8 ? 2 : 8;
    std::vector<unsigned char> rtl(cu8 ? 2 * max_block : 0);
    std::vector<float> wide_raw(wide.is_open() ? 2 * max_block : 0);
    std::vector<int16_t> audio(wav ? (max_block + 5) / 6 + 1 : 0);
    uint64_t samples = 0;
    uint64_t pcm = 0;
    uint64_t syncs = 0;
    uint64_t eyes = 0;
    uint64_t symbols = 0;
    uint64_t slots = 0;
    std::unique_ptr<dmr::IqCapture> capture;
    if (!o.capture.empty()) {
        capture = std::make_unique<dmr::IqCapture>(o.capture);
    }
    std::unique_ptr<dmr::RtlInput> receiver;
    if (o.live) {
        std::signal(SIGINT, interrupt_live);
        std::signal(SIGTERM, interrupt_live);
        receiver = std::make_unique<dmr::RtlInput>(*o.live);
    }
    if (capture) {
        capture->describe(
            *o.live, o.channel_bw.value_or(12000), receiver->applied_gains(),
            o.m17 ? dmr::Protocol::m17 : dmr::Protocol::dmr);
    }
    uint64_t live_pairs = 0;
    uint64_t limit = uint64_t(o.seconds) * o.raw_rate;
    double dsp_total = 0;
    std::string rx_error;
    for (std::size_t index = 0;; index = (index + 1) % o.blocks.size()) {
        std::streamsize bytes;
        if (receiver) {
            if (interrupted || (limit && live_pairs >= limit)) {
                break;
            }
            std::size_t requested = o.blocks[index];
            if (limit) {
                requested = std::min<uint64_t>(requested, limit - live_pairs);
            }
            try {
                bytes = receiver->read(rtl.data(), requested * 2);
            } catch (const std::runtime_error& e) {
                rx_error = e.what();
                break;
            }
            if (!bytes) {
                continue;
            }
            live_pairs += bytes / 2;
            if (capture) {
                capture->write(rtl.data(), bytes);
            }
        } else {
            in.read(cu8 ? reinterpret_cast<char*>(rtl.data())
                        : reinterpret_cast<char*>(iq.data()),
                    pair_bytes * o.blocks[index]);
            bytes = in.gcount();
            if (in.bad() || (in.fail() && !in.eof())) {
                throw std::runtime_error("IQ read failure");
            }
        }
        auto started = receiver ? std::chrono::steady_clock::now()
                                : std::chrono::steady_clock::time_point{};
        if (bytes % pair_bytes) {
            throw std::runtime_error("Truncated IQ pair");
        }
        if (!bytes) {
            break;
        }
        std::size_t pairs = bytes / pair_bytes;
        if (cu8) {
            for (std::size_t k = 0; k < pairs * 2; ++k) {
                iq[k] = (rtl[k] - 127.5f) / 128.f;
            }
        }
        const float* channel = iq.data();
        if (raw) {
            raw->process(iq.data(),
                         pairs,
                         channel64,
                         (spectrum || !dumps.empty() || wide_fm) ? &wide64 : nullptr);
            pairs = channel64.size() / 2;
            channel = channel64.data();
            if (!dumps.empty()) {
                dumps[5]->write(channel, channel64.size() * sizeof(float));
                dumps[6]->write(wide64.data(), wide64.size() * sizeof(float));
            }
        }
        if (wide.is_open() &&
            !wide.read(reinterpret_cast<char*>(wide_raw.data()), bytes)) {
            throw std::runtime_error("Wideband IQ incomplete");
        }
        if (spectrum) {
            spectrum_iq(channel_resampler, channel, pairs, channel48);
            if (raw) {
                wide_resampler.process(wide64.data(), pairs, wide48);
            }
            if (wide.is_open()) {
                spectrum_iq(wide_resampler, wide_raw.data(), bytes / 8, wide48);
            }
            spectrum->process((raw || wide.is_open()) ? wide48.data()
                                                      : channel48.data(),
                              channel48.data(),
                              channel48.size());
        }
        if (!o.fm_only || !wide_fm) {
            frontend.process(channel, pairs, block, fm ? fm->narrow_power() : nullptr);
        }
        if (fm) {
            const auto* wide_data = raw ? wide64.data() : wide_raw.data();
            fm_export->push(fm->measurement, fm->input(block, wide_data, pairs));
        }
        if (o.fm_only) {
            continue;
        }
        if (m17) {
            m17->process(block.hz.data(), block.power.data(), block.hz.size(),
                         link_setup, level_output ? &level_samples : nullptr, -75,
                         m17_audio ? &m17_frames : nullptr, observed);
            if (history) {
                for (const auto& symbol : observations) {
                    history->observe(symbol);
                }
            }
            if (level_output) {
                levels.consume(level_samples.symbols, level_samples.symbol_breaks,
                               export_levels);
            }
            for (const auto& link : link_setup) {
                valid_links += link.crc_ok && !link.from_lich;
                rejected_links += !link.crc_ok;
                recovered_links += link.from_lich;
                const auto type = link.crc_ok ? std::to_string(link.type) : "";
                if (std::fprintf(
                        events->stream, "%llu,%s,%d,%s,%s,%s,%.6g,%.6g,%d,%s\n",
                        static_cast<unsigned long long>(link.sync_sample),
                        link.from_lich ? "lich" : "lsf",
                        int(link.crc_ok), link.source.c_str(),
                        link.destination.c_str(), type.c_str(),
                        link.offset_hz, link.correlation, int(link.inverted),
                        link.lsf_hex.c_str()) < 0) {
                    throw std::runtime_error("M17 event write failed");
                }
            }
            for (const auto& m17_frame : m17_frames) {
                const auto mono = m17_audio->decode(m17_frame);
                std::array<int16_t, 2 * dmr::M17Audio::Pcm{}.size()> stereo;
                for (std::size_t i = 0; i < mono.size(); ++i) {
                    stereo[2 * i] = stereo[2 * i + 1] = mono[i];
                }
                wav->write(stereo.data(), sizeof(stereo));
                pcm += mono.size();
            }
            samples += block.hz.size();
            if (receiver) {
                dsp_total += std::chrono::duration<double>(
                                 std::chrono::steady_clock::now() - started)
                                 .count();
            }
            continue;
        }
        timing.process(
            block.hz.data(), block.power.data(), block.hz.size(), output, observed);
        if (level_output) {
            levels.consume(output.symbols, output.symbol_breaks, export_levels);
        }
        syncs += std::count_if(
            output.events.begin(), output.events.end(), [](const auto& e) {
                return e.kind == "sync_accepted";
            });
        if (quality) {
            for (float hz : output.symbols) {
                if (!modulation.symbol(hz)) {
                    continue;
                }
                const auto& m = modulation.reading();
                if (std::fprintf(
                        quality->stream,
                        "%llu,%d,%.10g,%.10g,%.10g,%.10g,%.10g,%.10g\n",
                        static_cast<unsigned long long>(m.symbols),
                        int(m.valid),
                        m.offset,
                        m.inner,
                        m.outer(),
                        m.rms,
                        m.relative,
                        m.display_center) < 0) {
                    throw std::runtime_error("Measurement write failed");
                }
            }
            for (const auto& frame : output.eyes) {
                modulation.eye(frame);
            }
        }
        symbols += output.symbols.size();
        eyes += output.eyes.size();
        samples += block.hz.size();
        if (!dumps.empty()) {
            std::size_t i = 0;
            for (auto* v : {&block.fm64,
                            &block.fm48,
                            &block.hz,
                            &block.power,
                            &output.symbols}) {
                dumps[i++]->write(v->data(), v->size() * sizeof(float));
            }
        }
        int count = dmr_voice_process(voice.get(),
                                      block.hz.data(),
                                      static_cast<int>(block.hz.size()),
                                      wav ? audio.data() : nullptr);
        if (wav) {
            pcm += count;
            if (pcm > (UINT32_MAX - 36) / 2) {
                throw std::runtime_error("RIFF size limit reached");
            }
            wav->write(audio.data(), count * 2);
        }
        int n;
        auto* batch = dmr_voice_events(voice.get(), &n);
        if (dmr_history) {
            dmr_history->consume(observations, batch, n, samples, *history);
        }
        slots += n;
        for (int j = 0; j < n; ++j) {
            const auto& e = batch[j];
            slot_state.observe(e);
            record(e.sample);
            if (std::fprintf(events->stream,
                             "%lld,%d,%d\n",
                             static_cast<long long>(e.sample),
                             e.slot,
                             e.pattern) < 0) {
                throw std::runtime_error("Slot event write failed");
            }
        }
        if (receiver) {
            dsp_total += std::chrono::duration<double>(
                             std::chrono::steady_clock::now() - started)
                             .count();
        }
    }
    if (receiver) {
        receiver->stop();
        receiver->report();
        std::cerr << "processed_pairs=" << live_pairs
                  << " dsp_seconds=" << dsp_total << "\n";
    }
    if (capture) {
        capture->close();
    }
    if (wav) {
        const uint64_t bytes = pcm * wav_channels * sizeof(int16_t);
        if (bytes > UINT32_MAX - 36) {
            throw std::runtime_error("PCM exceeds the WAV size limit");
        }
        wav_header(*wav, static_cast<uint32_t>(bytes), wav_channels);
    }
    if (wide.is_open() &&
        (wide.peek() != std::ifstream::traits_type::eof() || wide.bad())) {
        throw std::runtime_error("Wideband IQ length or read error");
    }
    if (spectrum) {
        export_spectrum(*spectrum,
                        raw || wide.is_open(),
                        *curve,
                        *waterfall,
                        *spectral_info);
        for (auto* f : {curve.get(), waterfall.get(), spectral_info.get()}) {
            f->close();
        }
    }
    record(static_cast<int64_t>(samples));
    if (states) {
        states->close();
    }
    if (quality) {
        static_assert(sizeof(unsigned) == 4);
        const auto bins = modulation.histogram();
        const auto pixels = modulation.eye_density();
        histogram->write(bins.data(), sizeof(bins));
        eye->write(pixels.data(), pixels.size() * sizeof(unsigned));
        for (auto* f : {quality.get(), histogram.get(), eye.get()}) {
            f->close();
        }
    }
    if (wav) {
        wav->close();
    }
    if (events) {
        events->close();
    }
    if (fm_export) {
        double origin = channel_rate == 64000 ? (64. / 3 - .5) / 64000 : -.5 / 48000;
        if (raw) {
            origin -= double(raw->delay_input_samples()) / o.raw_rate;
        }
        fm_export->finish(fm->measurement.reading(), o.fm,
                         {o.input.string(), raw ? o.raw_rate : channel_rate, cu8,
                          o.tuner_offset, wide_fm ? o.wide_iq.string() : "", origin});
    }
    if (level_output) {
        level_output->close();
    }
    if (history_output) {
        if (dmr_history) {
            dmr_history->finish(*history);
        }
        std::ostringstream json;
        json.imbue(std::locale::classic());
        json << "{\"kind\":\"symbol_history\",\"schema_version\":1"
             << ",\"software_version\":\"" << dmr::software_version
             << "\",\"protocol\":\"" << (m17 ? "m17" : "dmr")
             << "\",\"signal_stage\":\"symbol_sample_hz\",\"source\":"
             << dmr::json_string(o.input.string())
             << ",\"input_rate\":" << (raw ? o.raw_rate : channel_rate)
             << ",\"input_format\":\"" << (cu8 ? "cu8" : "cf32")
             << "\",\"rx_filter\":\"" << filter_name << '"'
             << ",\"sample_clock_hz\":48000,\"processed_samples_48k\":" << samples
             << ",\"gate_dbfs\":-75,\"classification\":\"sync_fit_hard_decision\"";
        if (raw) {
            json << ",\"channel_bandwidth_hz\":" << o.channel_bw.value_or(12000)
                 << ",\"tuner_offset_hz\":" << *o.tuner_offset;
        }
        dmr::write_history(json, *history);
        const auto data = json.str();
        history_output->write(data.data(), data.size());
        history_output->close();
    }
    for (auto& f : dumps) {
        f->close();
    }
    if (quality) {
        quality->complete = histogram->complete = eye->complete = true;
    }
    if (states) {
        states->complete = true;
    }
    if (spectrum) {
        curve->complete = waterfall->complete = spectral_info->complete = true;
    }
    if (capture) {
        capture->keep();
    }
    if (wav) {
        wav->complete = true;
    }
    if (events) {
        events->complete = true;
    }
    if (fm_export) {
        fm_export->keep();
    }
    if (level_output) {
        level_output->complete = true;
    }
    if (history_output) {
        history_output->complete = true;
    }
    for (auto& f : dumps) {
        f->complete = true;
    }
    if (o.fm_only) {
        const auto reading = fm->measurement.reading();
        std::cout << "fm_samples48=" << reading.samples
                  << " valid=" << reading.valid_samples << '\n';
    } else if (m17) {
        const auto& status = m17->status();
        std::cout << "samples48=" << samples << " m17_lsf=" << valid_links
                  << " m17_lsf_bad_crc=" << rejected_links
                  << " m17_lich=" << recovered_links
                  << " m17_sync_errors=" << status.sync_errors
                  << " m17_sync_bits=" << status.sync_bits
                  << " m17_bert_errors=" << status.bert_errors
                  << " m17_bert_bits=" << status.bert_bits
                  << " m17_lost_frames=" << status.lost_frames
                  << " m17_stream_frames=" << status.stream_frames
                  << " m17_packets=" << status.packets
                  << " m17_packets_bad_crc=" << status.bad_packets
                  << " pcm=" << pcm << "\n";
    } else {
        std::cout << "samples48=" << samples << " syncs=" << syncs
                  << " symbols=" << symbols << " eyes=" << eyes
                  << " slot_events=" << slots
                  << " voice_bursts=" << dmr_voice_bursts(voice.get())
                  << " pcm=" << pcm << "\n";
    }
    if (!rx_error.empty()) {
        throw std::runtime_error(rx_error);
    }
}
void identify_transfer(int argc, char** argv)
{
    if (argc < 5) {
        throw std::runtime_error("--identify-transfer expects IQ, SYMBOLS.csv and OUT_DIR");
    }
    dmr::FmTransferConfig config;
    for (int i = 5; i < argc; ++i) {
        const std::string option = argv[i];
        if (++i == argc) {
            throw std::runtime_error("Missing value for " + option);
        }
        const std::string value = argv[i];
        if (option == "--reference") {
            if (value != "nominal" && value != "rx-model") {
                throw std::runtime_error("Expected reference nominal or rx-model");
            }
            config.reference = value == "nominal" ? dmr::TransferReference::nominal :
                                                     dmr::TransferReference::receiver_model;
        } else if (option == "--welch-size") {
            config.fft_size = integer(value, 512, 16384);
        } else if (option == "--minimum-segments") {
            config.minimum_segments = integer(value, 2, 1024);
        } else if (option == "--static-bins") {
            config.static_bins = integer(value, 8, 256);
        } else if (option == "--minimum-coherence" || option == "--reference-floor-db") {
            std::istringstream number(value);
            number.imbue(std::locale::classic());
            auto& target = option == "--minimum-coherence" ? config.minimum_coherence :
                                                            config.reference_floor_db;
            if (!(number >> target) || number.peek() != EOF) {
                throw std::runtime_error("Invalid value for " + option);
            }
        } else {
            throw std::runtime_error("Unknown transfer option: " + option);
        }
    }
    const auto input = dmr::read_fm_reference(argv[3]);
    const auto source = dmr::analyze_fm_reference(argv[2], input);
    const auto result = dmr::analyze_fm_transfer(source, config);
    dmr::export_fm_transfer(argv[4], argv[2], argv[3], input, source, config, result);
    std::cout << "valid_samples48=" << result.valid_samples
              << " welch_segments=" << result.dynamic_segments << '\n';
}

int main(int argc, char** argv)
{
    if (argc == 2 && std::string(argv[1]) == "--help") {
        std::cout
            << "dmr_replay --list-devices\ndmr_replay --rtl INDEX --channel-hz HZ --events OUT.csv [--wav OUT.wav] [--seconds N] [--ppm N] [--gain-db DB] [--if-gain-db DB] [--record-iq OUT.cu8] [raw and analysis options]\n";
        std::cout
            << "dmr_replay CHANNEL.cf32 --events OUT.csv [--wav OUT.wav] [--slot 0|1|2] "
               "[--block-size N[,M,...]] [--raw-rate SAMPLES_PER_SECOND [--raw-format cf32|cu8] [--tuner-offset Hz] [--channel-bw Hz]] [--rx-filter rrc-0.2|rc-0.5|bypass] [--spectrum DIR [--wide-iq WIDE.cf32]] [--measurements DIR] [--slot-states OUT.csv] [--checkpoints DIR]\n"
               "--rrc-bypass is an alias for --rx-filter bypass.\n"
               "Raw rates: 225001–300000 or 900001–3200000 S/s\n";
        std::cout << "M17: add --protocol m17 [--channel-rate 48000|64000]"
                     " [--rx-filter rrc-0.5|bypass]. Exports link events"
                     " and optional stereo WAV with a Codec 2 plugin.\n";
        std::cout << "Level statistics: --level-stats OUT.jsonl"
                     " [--level-window 256|512|1024|2048|4096]"
                     " [--level-min-count N] [--level-fit-mask MASK]\n";
        std::cout << "Symbol history (IQ replay): --symbol-history OUT.json\n";
        std::cout << "FM analysis (IQ replay): --fm-analysis DIR [--fm-only]"
                     " [--fm-path narrow|wide] [--fm-peak-hz N]"
                     " [--fm-modulation-hz N] [--fm-gate-dbfs N]"
                     " [--fm-input-bw HZ]\n";
        std::cout << "FM baseband spectrum: --fm-spectrum [--fm-fft-size N]"
                     " [--fm-fft-window rectangular|hann|hamming|blackman|blackman-harris]"
                     " [--fm-fft-averages N] [--fm-fft-dc keep|remove]"
                     " [--fm-fundamental-hz auto|HZ] [--fm-harmonics N]\n";
        std::cout << "FM reference residual: --reference-residual IQ SYMBOLS.csv OUT_DIR\n";
        std::cout << "FM transfer: --identify-transfer IQ SYMBOLS.csv OUT_DIR"
                     " [--reference nominal|rx-model] [--welch-size N] [--minimum-segments N]"
                     " [--static-bins N] [--minimum-coherence X] [--reference-floor-db DB]\n";
        return 0;
    }
    try {
        if (argc == 2 && std::string(argv[1]) == "--list-devices") {
            dmr::RtlInput::list();
        } else if (argc >= 2 && std::string(argv[1]) == "--identify-transfer") {
            identify_transfer(argc, argv);
        } else if (argc >= 2 && std::string(argv[1]) == "--reference-residual") {
            if (argc != 5) {
                throw std::runtime_error("--reference-residual expects IQ, SYMBOLS.csv and OUT_DIR");
            }
            const auto input = dmr::read_fm_reference(argv[3]);
            const auto result = dmr::analyze_fm_reference(argv[2], input);
            dmr::export_fm_residual(argv[4], argv[2], argv[3], input, result);
            if (result.modeled) {
                std::cout << "valid_samples48=" << result.valid
                          << " rx_model_rms_hz=" << result.modeled->rms_hz << '\n';
            } else {
                std::cout << "No reliable FM reference alignment\n";
            }
        } else {
            replay(parse(argc, argv));
        }
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
