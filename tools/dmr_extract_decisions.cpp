#include "analyzer.hpp"
#include "decoder.h"
#include "iq_capture.hpp"
#include "raw_frontend.hpp"
#include "symbol_history.hpp"

#include <array>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
// The replay checkpoints must use the 101-tap RRC filter at alpha 0.2.
constexpr int rx_rrc_delay_48k_samples = 50;

int integer(std::string_view text)
{
    int result = 0;
    const auto* end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, result);
    if (parsed.ec != std::errc{} || parsed.ptr != end) {
        throw std::invalid_argument("Invalid integer: " + std::string(text));
    }
    return result;
}

void flush(dmr::OutputFile& file, std::ostringstream& buffer)
{
    const auto data = buffer.str();
    file.write(data.data(), data.size());
    buffer.str({});
    buffer.clear();
}

void extract(const std::filesystem::path& checkpoints,
             const std::filesystem::path& output, int raw_rate, int offset,
             int bandwidth)
{
    const dmr::RawFrontend raw(raw_rate, offset, bandwidth);
    std::ifstream frequency(checkpoints / "rrc48_hz.f32", std::ios::binary);
    std::ifstream power(checkpoints / "aligned48_power.f32", std::ios::binary);
    if (!frequency || !power) {
        throw std::runtime_error("Missing rrc48_hz.f32 or aligned48_power.f32");
    }
    // This program uses the burst decoder for timeslot labels only.
    if (setenv("DMR_AUDIO_DECODER_DIR", "", 1) != 0) {
        throw std::runtime_error("Could not disable the audio decoder plugin");
    }
    std::unique_ptr<void, decltype(&dmr_voice_destroy)> voice(
        dmr_voice_create(1), dmr_voice_destroy);
    if (!voice) {
        throw std::runtime_error("Cannot initialize the DMR burst observer");
    }
    dmr_voice_select(voice.get(), DMR_VOICE_BOTH);

    std::filesystem::create_directories(output);
    dmr::OutputFile decision_file(output / "decisions.csv");
    dmr::OutputFile sync_file(output / "sync-timing.csv");
    dmr::OutputFile clock_file(output / "checkpoint-clock.json");
    std::ostringstream decisions;
    std::ostringstream sync;
    std::ostringstream clock;
    for (auto* buffer : {&decisions, &sync, &clock}) {
        buffer->imbue(std::locale::classic());
        *buffer << std::setprecision(12);
    }
    decisions << "sample_48k,ordinal,segment,timeslot,level,trusted,"
                 "deviation_hz\n";
    sync << "sample_48k,phase,anchor,correlation,errors\n";

    dmr::Analyzer timing;
    dmr::Output decoded;
    dmr::DmrHistory history;
    const auto emit = [&](const dmr::SymbolObservation& s) {
        decisions << s.sample_index + s.fractional_sample << ',' << s.ordinal
                  << ',' << s.segment << ',' << int(s.timeslot)
                  << ',' << 2 * int(s.level) - 3 << ',' << dmr::trusted_symbol(s)
                  << ',' << s.deviation_hz << '\n';
    };

    std::array<float, 4096> hz{};
    std::array<float, 4096> rf{};
    std::vector<dmr::SymbolObservation> observations;
    std::uint64_t samples = 0;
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
        for (const auto& event : decoded.events) {
            if (event.kind == "sync_accepted") {
                const auto index = std::get<dmr::Index>(
                    event.fields.at("input_sample_index_48k"));
                sync << index << ','
                     << std::get<double>(event.fields.at("phase")) << ','
                     << std::get<double>(event.fields.at("anchor")) << ','
                     << std::get<double>(event.fields.at("corr")) << ','
                     << std::get<dmr::Index>(event.fields.at("errors")) << '\n';
            }
        }
        dmr_voice_process(voice.get(), hz.data(), count, nullptr);
        int event_count = 0;
        const auto* events = dmr_voice_events(voice.get(), &event_count);
        history.consume(observations, events, event_count, samples, emit);
        flush(decision_file, decisions);
        flush(sync_file, sync);
    }

    history.finish(emit);
    flush(decision_file, decisions);
    flush(sync_file, sync);
    clock << "{\"schema_version\":1,\"raw_rate\":" << raw_rate
          << ",\"tuner_offset_hz\":" << offset
          << ",\"channel_bandwidth_hz\":" << bandwidth
          << ",\"processed_samples_48k\":" << samples
          << ",\"ddc_delay_iq_pairs\":" << raw.delay_input_samples()
          << ",\"rx_rrc_delay_48k_samples\":" << rx_rrc_delay_48k_samples
          << "}\n";
    flush(clock_file, clock);
    for (auto* file : {&decision_file, &sync_file, &clock_file}) {
        file->close();
    }
    decision_file.complete = true;
    sync_file.complete = true;
    clock_file.complete = true;
}
}

int main(int argc, char** argv)
{
    if (argc != 6) {
        std::cerr << "Usage: dmr_extract_decisions CHECKPOINT_DIR OUT_DIR"
                     " RAW_RATE TUNER_OFFSET_HZ CHANNEL_BANDWIDTH_HZ\n";
        return argc == 2 && std::string_view(argv[1]) == "--help" ? 0 : 2;
    }
    try {
        extract(argv[1], argv[2], integer(argv[3]), integer(argv[4]), integer(argv[5]));
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
