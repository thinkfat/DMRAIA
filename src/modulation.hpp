#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace dmr {
struct ToneLevels {
    // Frequencies relative to the receiver's tuned channel, in ascending order.
    std::array<double, 4> hz{};
    double center_hz() const
    {
        return (hz[0] + hz[1] + hz[2] + hz[3]) / 4;
    }
    // Inner midpoint minus outer midpoint, evaluated using the two side gaps.
    double asymmetry_hz() const
    {
        return ((hz[1] - hz[0]) - (hz[3] - hz[2])) / 2;
    }
};
struct ModulationReading {
    uint64_t symbols{};
    bool valid{};
    double offset{};
    double inner{};
    double rms{};
    double relative{};
    double display_center{};
    std::optional<ToneLevels> tones;
    double outer() const
    {
        return 3 * inner;
    }
};
class Modulation {
public:
    static constexpr std::size_t default_eye_traces = 200;
    explicit Modulation(std::size_t eye_traces = default_eye_traces)
        : traces(eye_traces ? eye_traces : 1)
    {
    }
    // Single DSP-thread owner. Returns true on each new 256-symbol window (hop 64).
    bool symbol(float deviation);
    void eye(const std::array<float, 480>& frame);
    const ModulationReading& reading() const
    {
        return last;
    }
    std::array<unsigned, 160> histogram(bool centered = true,
                                        double half_range = 3500) const;
    // Row-major 300 x 480, top +half_range Hz. Compute only when a snapshot is requested.
    std::vector<unsigned> eye_density(bool centered = true,
                                      double half_range = 3500) const;

private:
    ModulationReading last;
    std::array<float, 512> history{};
    std::vector<std::array<float, 20>> traces;
    std::size_t next_trace = 0;
    std::size_t trace_count = 0;
    uint64_t last_update = 0;
    float previous_center = 0;
    std::vector<double> values;
    std::vector<double> sorted;
};
}
