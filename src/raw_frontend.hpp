#pragma once
#include <complex>
#include <cstddef>
#include <vector>

namespace dmr {
// Positive offset means tuner frequency minus assigned channel frequency, in Hz.
class RawFrontend {
public:
    RawFrontend(int rate, int offset_hz, int bandwidth_hz=12000);
    // Interleaved I,Q in all buffers. Empty blocks preserve all stream state.
    void process(const float* input,std::size_t pairs,std::vector<float>& channel,
                 std::vector<float>* wide=nullptr);
    void set_bandwidth(int hz);
    int delay_input_samples() const { return channel_taps.size()/2; }
private:
    std::vector<float> channel_taps,wide_taps;
    std::vector<float> ring_i,ring_q;
    std::vector<std::complex<float>> oscillator;
    std::size_t cursor=0,phase=0;
    int decimation=0,countdown=0;
    void filter(const std::vector<float>& taps,std::vector<float>& output) const;
};
}
