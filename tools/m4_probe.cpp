#include "analyzer.hpp"
#include "cohort.hpp"
#include "decoder.h"
#include "frontend.hpp"
#include "raw_frontend.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <stdexcept>
#include <string_view>

namespace {
namespace fs = std::filesystem;
constexpr double pi = 3.14159265358979323846;
constexpr int raw_rate = 256000;
constexpr int offset = 96000;
constexpr int timing_rate = 48000;
constexpr int trace_limit = 200;

void number(std::optional<double> value)
{
    if (value && std::isfinite(*value)) {
        std::cout << *value;
    } else {
        std::cout << "null";
    }
}

void moments(const dmr::LevelMoments& value)
{
    std::cout << "{\"count\":" << value.count << ",\"mean\":";
    number(value.count ? std::optional<double>(value.mean) : std::nullopt);
    std::cout << ",\"stddev\":";
    number(value.deviation());
    std::cout << '}';
}

void ppm(const fs::path& file, const std::vector<dmr::CohortTrace>& traces)
{
    constexpr int width = 480;
    constexpr int height = 300;
    const auto density = dmr::cohort_eye_density(traces, 0, 4000);
    const auto peak = *std::max_element(density.begin(), density.end());
    const double scale = std::log1p(std::max(1u, peak));
    std::vector<unsigned char> image;
    image.reserve(width * height * 3);
    for (std::size_t i = 0; i < density.size(); ++i) {
        const double t = std::log1p(density[i]) / scale;
        if (i % width == width / 2 && i / width % 8 < 4) {
            image.insert(image.end(), {255, 180, 84});
        } else {
            image.push_back(12 + std::lround(120 * t));
            image.push_back(19 + std::lround(213 * t));
            image.push_back(32 + std::lround(221 * t));
        }
    }
    std::ofstream out(file, std::ios::binary);
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out << "P6\n" << width << ' ' << height << "\n255\n";
    out.write(reinterpret_cast<const char*>(image.data()), image.size());
    out.close();
}

struct RunLengths {
    using Bins = std::array<std::array<dmr::LevelMoments, 5>, 4>;
    std::optional<dmr::SymbolObservation> previous;
    dmr::LevelMoments current;
    Bins positions{};
    Bins lengths{};

    static std::size_t bin(std::size_t count)
    {
        return count <= 3 ? count - 1 : count < 8 ? 3 : 4;
    }

    void finish()
    {
        if (!previous) {
            return;
        }
        auto& next = lengths[static_cast<std::size_t>(previous->level)][bin(current.count)];
        // Combine the moments of the complete run without retaining its symbols.
        const auto count = next.count + current.count;
        const double delta = current.mean - next.mean;
        next.mean += delta * current.count / count;
        next.m2 += current.m2 + delta * delta * next.count * current.count / count;
        next.count = count;
        current = {};
        previous.reset();
    }

    void observe(const dmr::SymbolObservation& symbol)
    {
        if (!dmr::trusted_symbol(symbol)) {
            finish();
            return;
        }
        if (previous && (previous->level != symbol.level ||
                         !dmr::adjacent_symbols(*previous, symbol))) {
            finish();
        }
        current.add(symbol.deviation_hz);
        positions[static_cast<std::size_t>(symbol.level)][bin(current.count)].add(
            symbol.deviation_hz);
        previous = symbol;
    }

    static void write(const Bins& bins)
    {
        std::cout << '[';
        for (std::size_t level = 0; level < bins.size(); ++level) {
            std::cout << (level ? ",[" : "[");
            for (std::size_t i = 0; i < bins[level].size(); ++i) {
                if (i) {
                    std::cout << ',';
                }
                moments(bins[level][i]);
            }
            std::cout << ']';
        }
        std::cout << ']';
    }
};

struct Diagnostics {
    const fs::path& output;
    dmr::Analyzer timing;
    dmr::DmrHistory alignment;
    std::unique_ptr<void, decltype(&dmr_voice_destroy)> voice{
        dmr_voice_create(1), dmr_voice_destroy};
    RunLengths run_lengths;
    std::vector<dmr::CohortAnalysis> eyes;
    dmr::LevelMoments correlation;
    double phase_x = 0;
    double phase_y = 0;
    dmr::LevelMoments snr;
    dmr::LevelMoments sync_ber;
    dmr::LevelMoments voice_ber;
    std::optional<double> last_voice_ber;
    uint64_t samples = 0;
    uint64_t decisions = 0;
    uint64_t trusted = 0;
    uint64_t syncs = 0;

    explicit Diagnostics(const fs::path& path) : output(path)
    {
        if (!voice) {
            throw std::runtime_error("Can't create the DMR burst observer");
        }
        dmr_voice_select(voice.get(), DMR_VOICE_BOTH);
        eyes.reserve(8);
        for (int current : {1, 4}) {
            for (int previous = 1; previous <= 4; ++previous) {
                eyes.emplace_back(dmr::Protocol::dmr,
                                  dmr::CohortSelection{previous, current, 0, 0},
                                  trace_limit, 0);
            }
        }
    }

    void observe(const dmr::SymbolObservation& symbol)
    {
        ++decisions;
        trusted += dmr::trusted_symbol(symbol);
        run_lengths.observe(symbol);
        for (auto& eye : eyes) {
            eye.observe(symbol);
        }
    }

    void process(std::istream& frequency, std::istream& power)
    {
        std::array<float, 4096> hz;
        std::array<float, 4096> rf;
        dmr::Output decoded;
        std::vector<dmr::SymbolObservation> observations;
        const dmr::DmrHistory::Sink sink =
            [this](const dmr::SymbolObservation& symbol) { observe(symbol); };
        for (;;) {
            frequency.read(reinterpret_cast<char*>(hz.data()), sizeof(hz));
            power.read(reinterpret_cast<char*>(rf.data()), sizeof(rf));
            const auto bytes = frequency.gcount();
            if (frequency.bad() || power.bad() || bytes != power.gcount() ||
                bytes % sizeof(float)) {
                throw std::runtime_error("Invalid aligned FM/power checkpoints");
            }
            if (!bytes) {
                break;
            }
            const auto count = bytes / sizeof(float);
            samples += count;
            timing.process(hz.data(), rf.data(), count, decoded, &observations);
            dmr_voice_process(voice.get(), hz.data(), count, nullptr);
            int events = 0;
            const auto* bursts = dmr_voice_events(voice.get(), &events);
            for (auto& eye : eyes) {
                eye.samples(hz.data(), count);
            }
            alignment.consume(observations, bursts, events, samples, sink);
            for (const auto& event : decoded.events) {
                if (event.kind == "sync_accepted") {
                    ++syncs;
                    correlation.add(std::get<double>(event.fields.at("corr")));
                    const auto angle = std::get<double>(event.fields.at("phase")) *
                                       (2 * pi / 10);
                    phase_x += std::cos(angle);
                    phase_y += std::sin(angle);
                }
            }
            if (!observations.empty()) {
                const auto status = timing.status();
                const auto value = std::get<double>(status.at("channel_snr_db"));
                if (std::get<bool>(status.at("stream_valid")) && value > -990) {
                    snr.add(value);
                }
                if (auto ber = timing.sync_ber()) {
                    sync_ber.add(*ber);
                }
                double ber = 0;
                if (dmr_voice_ber(voice.get(), &ber)) {
                    voice_ber.add(ber);
                    last_voice_ber = ber;
                }
            }
        }
        alignment.finish(sink);
        run_lengths.finish();
    }

    void write() const
    {
        const auto status = timing.status();
        const auto stat = [&](const char* name) {
            return std::get<dmr::Index>(status.at(name));
        };
        std::cout << "{\"samples_48k\":" << samples
                  << ",\"measured_decisions\":" << decisions
                  << ",\"trusted_decisions\":" << trusted
                  << ",\"accepted_syncs\":" << syncs
                  << ",\"sync_acquisitions\":" << stat("sync_locks")
                  << ",\"sync_rescues\":" << stat("sync_rescue_locks")
                  << ",\"expired_locks\":" << stat("expired_locks")
                  << ",\"muted_symbols\":" << stat("muted_symbols")
                  << ",\"identified_voice_bursts\":" << dmr_voice_bursts(voice.get())
                  << ",\"voice_plugin\":" << (dmr_voice_has_audio(voice.get()) ? "true" : "false")
                  << ",\"sync_ber_last\":";
        number(timing.sync_ber());
        std::cout << ",\"voice_ber_last\":";
        number(last_voice_ber);
        std::cout << ",\"sync_correlation\":";
        moments(correlation);
        std::cout << ",\"sync_phase_samples\":{\"count\":" << syncs
                  << ",\"circular_mean\":";
        const auto angle = std::atan2(phase_y, phase_x);
        number(syncs ? std::optional<double>(std::fmod(angle + 2 * pi, 2 * pi) *
                                             (10 / (2 * pi))) : std::nullopt);
        std::cout << ",\"circular_stddev\":";
        const auto resultant = syncs ? std::hypot(phase_x, phase_y) / syncs : 0;
        number(resultant > 0 ? std::optional<double>(
            std::sqrt(-2 * std::log(std::min(1., resultant))) * (10 / (2 * pi)))
            : std::nullopt);
        std::cout << '}';
        std::cout << ",\"channel_snr_db\":";
        moments(snr);
        std::cout << ",\"rolling_sync_ber\":";
        moments(sync_ber);
        std::cout << ",\"rolling_voice_ber\":";
        moments(voice_ber);
        std::cout << ",\"run_positions\":";
        RunLengths::write(run_lengths.positions);
        std::cout << ",\"run_lengths\":";
        RunLengths::write(run_lengths.lengths);
        std::cout << ",\"eyes\":[";
        for (std::size_t i = 0; i < eyes.size(); ++i) {
            const auto current = i < 4 ? -3 : 3;
            const int previous = 2 * int(i % 4) - 3;
            const auto file = "eye-prev" + std::to_string(previous) + "-current" +
                              std::to_string(current) + ".ppm";
            ppm(output / file, eyes[i].eye());
            const auto reading = eyes[i].reading(0, 4000);
            std::cout << (i ? ",{" : "{") << "\"previous\":" << previous
                      << ",\"current\":" << current
                      << ",\"matches\":" << reading.matches
                      << ",\"traces\":" << reading.trace_count
                      << ",\"file\":\"" << file << "\"}";
        }
        std::cout << "]}\n";
    }
};

double channel_gain(int bandwidth, int frequency)
{
    dmr::RawFrontend frontend(raw_rate, offset, bandwidth);
    std::vector<float> iq(8192);
    for (std::size_t i = 0; i < iq.size() / 2; ++i) {
        const double phase = 2 * pi * (frequency - offset) * i / raw_rate;
        iq[2 * i] = std::cos(phase);
        iq[2 * i + 1] = std::sin(phase);
    }
    std::vector<float> channel;
    frontend.process(iq.data(), iq.size() / 2, channel);
    double sum = 0;
    for (std::size_t i = 256; i < channel.size(); ++i) {
        sum += double(channel[i]) * channel[i];
    }
    return 10 * std::log10(2 * sum / (channel.size() - 256));
}

double pulse_gain(dmr::ReceiveFilter filter, int frequency)
{
    dmr::ChannelFrontend frontend(filter, timing_rate);
    const auto count = timing_rate + 256;
    std::vector<float> iq(2 * count);
    double phase = 0;
    for (int i = 0; i < count; ++i) {
        phase += 2 * pi * 100 * std::cos(2 * pi * frequency * i / timing_rate) /
                 timing_rate;
        iq[2 * i] = std::cos(phase);
        iq[2 * i + 1] = std::sin(phase);
    }
    dmr::ChannelBlock block;
    frontend.process(iq.data(), count, block);
    double input = 0;
    double output = 0;
    for (int i = 256; i < count; ++i) {
        input += double(block.fm48[i]) * block.fm48[i];
        output += double(block.hz[i]) * block.hz[i];
    }
    return 10 * std::log10(output / input);
}

void measure_filters()
{
    using dmr::ReceiveFilter;
    std::cout << "hz,ddc10_db,ddc12_db,ddc14_db,ddc16_db,rrc02_db,rc05_db,bypass_db\n";
    for (int hz : {0, 1000, 2000, 2400, 2880, 3600, 4800, 5000,
                   6000, 7000, 8000, 10000}) {
        std::cout << hz;
        for (int width : {10000, 12000, 14000, 16000}) {
            std::cout << ',' << channel_gain(width, hz);
        }
        for (auto filter : {ReceiveFilter::rrc, ReceiveFilter::rc_05,
                            ReceiveFilter::bypass}) {
            std::cout << ',' << pulse_gain(filter, hz);
        }
        std::cout << '\n';
    }
}
}

int main(int argc, char** argv)
{
    try {
        std::cout << std::setprecision(12);
        if (argc == 2 && std::string_view(argv[1]) == "--filters") {
            measure_filters();
            return 0;
        }
        if (argc != 3) {
            throw std::runtime_error("Usage: m4_probe CHECKPOINT_DIR OUT_DIR | --filters");
        }
        const fs::path checkpoints = argv[1];
        const fs::path output = argv[2];
        std::ifstream frequency(checkpoints / "rrc48_hz.f32", std::ios::binary);
        std::ifstream power(checkpoints / "aligned48_power.f32", std::ios::binary);
        if (!frequency || !power) {
            throw std::runtime_error("Can't open FM/power checkpoints");
        }
        Diagnostics study(output);
        study.process(frequency, power);
        study.write();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
