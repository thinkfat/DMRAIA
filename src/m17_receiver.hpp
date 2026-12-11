#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dmr {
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
};

class M17Receiver {
public:
    M17Receiver();
    // The sample clock starts at zero. Blocks may end anywhere in a frame.
    void process(const float* hz, const float* power, std::size_t count,
                 std::vector<M17LinkSetup>& events);

private:
    static constexpr int samples_per_symbol = 10;
    static constexpr int sync_symbols = 8;
    static constexpr int preamble_symbols = 24;
    static constexpr int payload_symbols = 184;
    static constexpr int phase_search_samples = 5;
    static constexpr int sync_span = (sync_symbols - 1) * samples_per_symbol;
    static constexpr int ring_size =
        sync_span + preamble_symbols * samples_per_symbol + 1;

    struct Sync {
        uint64_t last_sample;
        float correlation;
        float offset;
        float scale;
    };

    std::optional<Sync> match_sync(uint64_t sample) const;
    M17LinkSetup decode() const;

    std::array<float, ring_size> history{};
    std::array<float, payload_symbols> payload{};
    std::optional<Sync> candidate;
    std::optional<Sync> frame;
    uint64_t search_end = 0;
    uint64_t samples = 0;
    std::size_t payload_count = 0;
};
}
