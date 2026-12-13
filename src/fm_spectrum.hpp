#pragma once

#include "fm_measurement.hpp"
#include "spectrum.hpp"

namespace dmr {
struct FmSpectrumConfig {
    static constexpr int max_harmonics = 16;
    static constexpr int max_averages = 32;
    int bins = 4096;
    FftWindow window = FftWindow::hann;
    int averages = 1;
    bool remove_dc = true;
    double fundamental_hz = 0; // Zero selects automatic detection.
    int harmonics = 10;
};

struct FmHarmonic {
    std::optional<double> rms_hz;
    std::optional<double> dbc;
};

struct FmSpectrumReading {
    uint64_t first_sample = 0;
    uint64_t end_sample = 0;
    uint64_t segment = 0;
    int averages = 0;
    int highest_harmonic = 0;
    double dc_hz = 0;
    double ac_rms_hz = 0;
    double peak_positive_hz = 0;
    double peak_negative_hz = 0;
    double bin_hz = 0;
    double coherent_gain = 0;
    double enbw_hz = 0;
    double usable_hz = 0;
    bool bandwidth_known = false;
    bool bandwidth_limited = false;
    std::optional<double> fundamental_hz;
    std::optional<double> thd_percent;
    std::array<FmHarmonic, FmSpectrumConfig::max_harmonics> harmonics{};
    std::vector<double> bin_rms_squared_hz2;
};

class FmSpectrumAnalyzer {
public:
    FmSpectrumAnalyzer(FmSpectrumConfig config, FmSettings fm, FmBandwidth bandwidth);

    // Non-overlapping windows and power averages never cross segment boundaries.
    // True means that a reading was produced or invalidated.
    bool push(const FmSample& sample, uint64_t index);

    const FmSpectrumReading* reading() const
    {
        return result.averages ? &result : nullptr;
    }

private:
    void analyze(uint64_t end_sample);
    double find_fundamental(double ac_power, const std::vector<double>& ac_bins);
    double tone_power(double bin) const;
    void fit(double frequency, int order);
    void clear_average();

    FmSpectrumConfig config;
    FmSettings fm;
    FmBandwidth bandwidth;
    FftPlan plan;
    std::vector<float> samples;
    std::vector<double> window;
    std::vector<double> tuning_window;
    std::vector<double> tapered;
    std::vector<std::complex<double>> fft;
    std::vector<std::complex<double>> window_fft;
    std::vector<double> bin_power;
    std::vector<double> ac_bin_power;
    std::vector<double> floor_bins;
    std::array<double, FmSpectrumConfig::max_harmonics> fit_power{};
    std::array<double, FmSpectrumConfig::max_harmonics> harmonic_power{};
    double norm = 0;
    double noise_floor = 0;
    double batch_frequency = 0;
    double mean_ac_power = 0;
    int count = 0;
    uint64_t segment = 0;
    uint64_t previous_index = 0;
    FmSpectrumReading result;
};
}
