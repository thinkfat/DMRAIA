#pragma once

#include "frontend.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace dmr {
enum class FmPath { narrow, wide };

struct FmSettings {
    FmPath path = FmPath::narrow;
    int peak_hz = 2000;
    int modulation_hz = 1000;
    int gate_dbfs = -75;
};

struct FmBandwidth {
    std::optional<int> iq_bandwidth_hz;
    std::optional<int> rf_half_range_hz;
    int baseband_limit_hz;
};

FmBandwidth fm_bandwidth(FmPath path, int input_rate,
                         std::optional<int> ddc_bandwidth,
                         std::optional<int> supplied_bandwidth = {});

struct FmBandwidthCheck {
    double required_half_range_hz;
    bool limited;
};

FmBandwidthCheck check_fm_bandwidth(const FmSettings& settings,
                                    const FmBandwidth& bandwidth,
                                    double mean, double low, double high);

struct FmSample {
    float hz;
    uint64_t segment; // Zero means outside a valid signal-energy interval.
};

struct FmWindow {
    uint64_t first_sample;
    uint64_t end_sample;
    uint64_t segment;
    double required_half_range_hz;
    bool bandwidth_limited;
    std::optional<double> mean_hz;
    std::optional<double> rms_hz; // AC RMS around the window mean.
};

struct FmReading {
    FmBandwidth bandwidth;
    std::optional<FmWindow> window;
    uint64_t samples;
    uint64_t valid_samples;
    uint64_t dropped_samples;
    uint64_t overflows;
    bool signal;
};

class FmMeasurement {
public:
    static constexpr int rate = 48000;
    static constexpr int window_samples = rate / 10;
    static constexpr unsigned settling_samples = 64;
    static constexpr std::size_t ring_capacity = 65536;

    FmMeasurement(FmSettings settings, FmBandwidth bandwidth);
    void push(const float* hz, const float* power, std::size_t count,
              std::vector<FmWindow>* windows = nullptr);
    void reset();
    FmReading reading() const;

    // Drain every retained sample in index order. Overwritten data are counted
    // and the surviving samples begin a new segment.
    template <class Sink>
    void drain(Sink&& sink)
    {
        while (oldest < next) {
            sink(next_sample(oldest), oldest);
            ++oldest;
        }
    }

    void discard()
    {
        oldest = next;
    }

private:
    FmSample& next_sample(uint64_t index)
    {
        return ring[index % ring.size()];
    }
    void break_signal();
    void observe(float hz, std::vector<FmWindow>* windows);

    FmSettings settings;
    FmBandwidth bandwidth;
    double gate_power;
    std::vector<FmSample> ring;
    uint64_t oldest = 0;
    uint64_t next = 0;
    uint64_t valid_samples = 0;
    uint64_t dropped = 0;
    uint64_t overflows = 0;
    uint64_t segment = 0;
    unsigned settling = settling_samples;
    bool signal = false;
    unsigned count = 0;
    double mean = 0;
    double m2 = 0;
    double low = 0;
    double high = 0;
    std::optional<FmWindow> latest;
};

// The narrow branch borrows the decoder's prefilter output. Only Wide owns
// a second discriminator, which uses the existing wide IQ input.
class FmBranch {
public:
    struct Input {
        const std::vector<float>& hz;
        const std::vector<float>& power;
    };
    FmBranch(FmSettings settings, int input_rate, FmBandwidth bandwidth);
    std::vector<float>* narrow_power()
    {
        return wide ? nullptr : &power;
    }
    Input input(const ChannelBlock& narrow, const float* wide_iq,
                std::size_t pairs);

    FmMeasurement measurement;

private:
    std::optional<ChannelFrontend> wide;
    ChannelBlock wide_block;
    std::vector<float> power;
};
}
