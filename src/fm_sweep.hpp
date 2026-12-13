#pragma once

#include "fm_spectrum.hpp"

#include <string>

namespace dmr {
enum class FmSweepMode { frequency, level };
enum class FmInputLevel { unrecorded, nominal, measured };
enum class FmSweepQuality { valid, no_tone, frequency_mismatch, tone_out_of_band };

inline constexpr std::array<int, 10> fm_sweep_frequencies{
    20, 50, 100, 250, 500, 700, 1000, 2400, 4800, 8000
};

struct FmSweepInput {
    FmSweepMode mode = FmSweepMode::frequency;
    FmInputLevel level_type = FmInputLevel::unrecorded;
    std::optional<double> voltage_rms;
    double requested_hz = 1000;
    int settle_ms = 500;
};

struct FmSweepSource {
    std::string source;
    std::string format;
    std::string protocol;
    int input_rate = 0;
    uint64_t first_iq_pair = 0;
    uint64_t fm_sample_at_first_iq_pair = 0;
    std::optional<uint32_t> rf_hz;
    int tuner_offset_hz = 0;
    std::optional<int> rf_gain_tenths;
    std::optional<int> if_gain_db;
    std::optional<double> power_offset_db;
    FmSettings fm;
    FmBandwidth bandwidth{};
    FmSpectrumConfig fft;
};

struct FmSweepPoint {
    FmSweepInput input;
    FmSweepSource source;
    std::string utc;
    uint64_t first_sample = 0;
    uint64_t end_sample = 0;
    uint64_t segment = 0;
    double bin_hz = 0;
    double enbw_hz = 0;
    double usable_hz = 0;
    double carrier_hz = 0;
    double ac_rms_hz = 0;
    double peak_positive_hz = 0;
    double peak_negative_hz = 0;
    int highest_harmonic = 0;
    int averages = 0;
    bool bandwidth_known = false;
    bool bandwidth_limited = false;
    FmSweepQuality quality = FmSweepQuality::no_tone;
    std::optional<double> frequency_hz;
    std::optional<double> fundamental_rms_hz;
    std::optional<double> h2_dbc;
    std::optional<double> h3_dbc;
    std::optional<double> thd_percent;

    std::optional<double> measured_hz_per_volt() const;
};

bool valid_fm_sweep_input(const FmSweepInput& input);

FmSweepPoint fm_sweep_point(const FmSweepInput& input, const FmSweepSource& source,
                            const FmSpectrumReading& reading, std::string utc);

// Sample-clock settling for a manually armed point. Gaps restart settling.
class FmSweepCapture {
public:
    explicit FmSweepCapture(int settle_ms, const FmSpectrumReading* current);
    bool ready(const FmSpectrumReading& reading);

private:
    uint64_t settling_samples;
    uint64_t after = 0;
    uint64_t segment = 0;
};

class FmSweep {
public:
    const std::vector<FmSweepPoint>& points() const { return rows; }
    std::optional<std::size_t> explicit_reference() const { return reference; }
    void add(FmSweepPoint point);
    bool replace(std::size_t row, FmSweepPoint point);
    bool remove(std::size_t row);
    bool set_reference(std::optional<std::size_t> row);
    std::optional<std::size_t> reference_row() const;
    std::optional<double> relative_db(std::size_t row) const;

private:
    std::vector<FmSweepPoint> rows;
    std::optional<std::size_t> reference;
};
}
