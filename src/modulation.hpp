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

struct LevelMoments {
    std::size_t count = 0;
    double mean = 0;
    double m2 = 0;
    void add(double hz);
    std::optional<double> deviation() const;
};

struct LevelFitDetails {
    unsigned fit_mask = 0;
    unsigned fit_count = 0;
    std::optional<double> offset_hz;
    std::optional<double> gain;
    std::optional<double> gain_percent;
    std::optional<double> gain_db;
    std::array<std::optional<double>, 4> residual_hz;
    std::optional<double> nonlinearity_rms_hz;
    std::array<std::optional<double>, 3> spacing_hz;
    std::array<std::optional<double>, 3> spacing_percent;
    std::array<std::optional<double>, 3> separation;
};

LevelFitDetails analyze_levels(const std::array<LevelMoments, 4>& levels,
                               double nominal_inner_hz, unsigned fit_mask);

struct LevelWindow {
    std::array<LevelMoments, 4> levels;
    uint64_t accepted_symbols = 0;
    uint64_t segment = 0;
    std::size_t window_symbols = 0;
    bool classified = false;
};

// Separate measurement window using the existing four-tone classifier.
class LevelAnalysis {
public:
    static constexpr int default_window = 256;
    static constexpr int hop = 64;
    static constexpr int default_minimum_count = 30;
    static constexpr unsigned all_levels = 15;
    static constexpr std::array<int, 5> windows{256, 512, 1024, 2048, 4096};
    static bool valid_window(int size);
    void configure(int size);
    void reset();
    bool symbol(float hz);
    const std::optional<LevelWindow>& reading() const
    {
        return last;
    }
    template <class Publish>
    void consume(const std::vector<float>& symbols,
                 const std::vector<std::size_t>& breaks, Publish publish)
    {
        if (history.empty()) {
            return;
        }
        std::size_t pos = 0;
        for (auto boundary : breaks) {
            while (pos < boundary) {
                if (symbol(symbols[pos++])) {
                    publish(*last);
                }
            }
            reset();
        }
        while (pos < symbols.size()) {
            if (symbol(symbols[pos++])) {
                publish(*last);
            }
        }
    }

private:
    std::vector<float> history;
    std::vector<double> values;
    std::vector<double> sorted;
    uint64_t count = 0;
    uint64_t accepted_symbols = 0;
    uint64_t segment = 0;
    std::optional<LevelWindow> last;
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
