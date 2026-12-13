#pragma once

#include "symbol_observation.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dmr {
enum class M17FrameType { link_setup, stream, packet, bert, end };

struct M17LinkSetup {
    uint64_t sync_sample;
    float correlation;
    float offset_hz;
    bool inverted;
    bool crc_ok;
    std::string source;
    std::string destination;
    uint16_t type = 0;
    std::string lsf_hex;
    bool from_lich = false;
};

struct M17VoiceFrame {
    std::array<uint8_t, 16> payload;
    bool voice_and_data;
    bool new_stream;
    bool missing = false;
};

struct M17Packet {
    bool crc_ok;
    std::string text;
};

struct M17Status {
    bool locked = false;
    M17FrameType frame = M17FrameType::link_setup;
    std::optional<M17LinkSetup> link;
    std::optional<M17Packet> packet;
    std::string stream_data;
    uint64_t stream_frames = 0;
    uint64_t packets = 0;
    uint64_t bad_packets = 0;
    std::optional<double> correlation;
    uint64_t sync_errors = 0;
    uint64_t sync_bits = 0;
    uint64_t bert_errors = 0;
    uint64_t bert_bits = 0;
    uint64_t lost_frames = 0;
};

struct M17Samples {
    std::vector<float> symbols;
    // Breaks precede these indices in this call's symbols, including its end.
    std::vector<std::size_t> symbol_breaks;
    std::vector<std::array<float, 480>> eyes;
};

class M17Receiver {
public:
    M17Receiver();
    static bool available();
    // The sample clock starts at zero. Blocks may end anywhere in a frame.
    void process(const float* hz, const float* power, std::size_t count,
                 std::vector<M17LinkSetup>& events,
                 M17Samples* measurements = nullptr, int threshold_dbfs = -75,
                 std::vector<M17VoiceFrame>* voice = nullptr,
                 std::vector<SymbolObservation>* observations = nullptr);
    const M17Status& status() const { return reading; }

private:
    static constexpr int samples_per_symbol = 10;
    static constexpr int sync_symbols = 8;
    static constexpr int preamble_symbols = 24;
    static constexpr int payload_symbols = 184;
    static constexpr int phase_search_samples = 5;
    static constexpr int tracking_window = 4;
    static constexpr int frame_samples =
        (sync_symbols + payload_symbols) * samples_per_symbol;
    static constexpr int sync_span = (sync_symbols - 1) * samples_per_symbol;
    static constexpr int ring_size =
        sync_span + preamble_symbols * samples_per_symbol + 1;

    struct Sync {
        uint64_t last_sample;
        float correlation;
        float offset;
        float scale;
        M17FrameType type;
        unsigned errors;
    };

    std::optional<Sync> match_sync(uint64_t sample, M17FrameType type) const;
    void accept_sync(const Sync& sync, uint64_t sample);
    void decode_bert();
    void decode_stream(std::vector<M17LinkSetup>& events,
                       std::vector<M17VoiceFrame>* voice);
    void decode_packet();
    void reset_prbs();
    M17LinkSetup decode_link() const;
    M17LinkSetup check_link(const std::array<uint8_t, 30>& bytes) const;

    std::array<float, ring_size> history{};
    std::array<float, payload_symbols> payload{};
    std::optional<Sync> candidate;
    std::optional<Sync> frame;
    uint64_t search_end = 0;
    uint64_t expected_sync = 0;
    unsigned missed = 0;
    bool bert = false;
    bool inverted = false;
    bool measuring_symbols = false;
    bool tentative_stream = false;
    bool new_voice_stream = true;
    unsigned gap = 0;
    std::optional<uint16_t> lich_cycle;
    unsigned lich_mask = 0;
    std::array<uint8_t, 30> lich_bytes{};
    std::vector<uint8_t> packet_bytes;
    bool assembling_packet = false;
    float tracked_offset = 0;
    float tracked_scale = 0;
    M17Status reading;
    std::array<float, 480> eye{};
    std::size_t eye_count = 0;
    uint16_t prbs = 0;
    unsigned prbs_good = 0;
    std::array<bool, 128> prbs_window{};
    unsigned prbs_window_errors = 0;
    unsigned prbs_position = 0;
    uint64_t samples = 0;
    uint64_t observation_segment = 0;
    bool observing_payload = false;
    std::size_t payload_count = 0;
};
}
