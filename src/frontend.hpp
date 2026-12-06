#pragma once
#include <array>
#include <cstddef>
#include <vector>

namespace dmr {
struct ChannelBlock {
    std::vector<float> fm64;
    std::vector<float> fm48;
    std::vector<float> hz;
    std::vector<float> power;
};
// Each instance owns one continuous, centered cf32 IQ stream at 64 kS/s.
class ChannelFrontend {
public:
    explicit ChannelFrontend(bool matched_filter = true)
        : matched(matched_filter)
    {
    }
    void set_matched_filter(bool enabled)
    {
        matched = enabled;
    }
    void
    process(const float* interleaved, std::size_t pairs, ChannelBlock& out);

private:
    bool matched;
    float prev_i = 0;
    float prev_q = 0;
    std::array<float, 88> fm{};
    std::array<float, 88> mag{};
    std::array<float, 202> history{};
    std::array<float, 50> delay{};
    unsigned write = 0;
    unsigned rrc_write = 0;
    unsigned delay_write = 0;
    unsigned phase = 0;
    unsigned until_output = 45;
};
}
