#pragma once
#include <array>
#include <cstddef>
#include <vector>

namespace dmr {
enum class ReceiveFilter {
    rrc,
    rc_05,
    bypass,
    rrc_05
};

struct ChannelBlock {
    std::vector<float> fm64;
    std::vector<float> fm48;
    std::vector<float> hz;
    std::vector<float> power;
};
// Each instance owns one continuous, centered cf32 IQ stream.
class ChannelFrontend {
public:
    explicit ChannelFrontend(ReceiveFilter filter = ReceiveFilter::rrc,
                             int input_rate = 64000);
    void set_receive_filter(ReceiveFilter filter);
    // Optional linear IQ power aligned with fm48, before the RX filter delay.
    void process(const float* interleaved, std::size_t pairs, ChannelBlock& out,
                 std::vector<float>* prefilter_power = nullptr);

private:
    void filter_sample(float hz, float power, ChannelBlock& out);
    const int input_rate;
    const float hz_scale;
    const float* filter_taps = nullptr;
    float prev_i = 0;
    float prev_q = 0;
    std::array<float, 88> fm{};
    std::array<float, 88> mag{};
    std::array<float, 202> history{};
    std::array<float, 50> delay{};
    unsigned write = 0;
    unsigned filter_write = 0;
    unsigned delay_write = 0;
    unsigned phase = 0;
    unsigned until_output = 45;
};
}
