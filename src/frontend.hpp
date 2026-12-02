#pragma once
#include <array>
#include <cstddef>
#include <vector>

namespace dmr {
struct ChannelBlock {
    std::vector<float> fm64, fm48, hz, power;
};
// Each instance owns one continuous, centered cf32 IQ stream at 64 kS/s.
class ChannelFrontend {
public:
    explicit ChannelFrontend(bool matched_filter = true) : matched(matched_filter) {}
    void process(const float* interleaved, std::size_t pairs, ChannelBlock& out);
private:
    bool matched;
    float prev_i=0, prev_q=0;
    std::array<float,88> fm{}, mag{};
    std::array<float,202> history{};
    std::array<float,50> delay{};
    unsigned write=0, rrc_write=0, delay_write=0, phase=0, until_output=45;
};
}
