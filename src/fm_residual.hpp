#pragma once

#include "fm_measurement.hpp"
#include "protocol.hpp"

#include <filesystem>
#include <functional>
#include <optional>
#include <vector>

namespace dmr {
struct FmReferenceProfile {
    Protocol protocol;
    double rolloff;
    int half_span_symbols;

    double inner_hz() const { return nominal_inner_hz(protocol); }
};

FmReferenceProfile fm_reference_profile(Protocol protocol);

enum class ReferenceIqFormat { raw_cu8, raw_cf32, channel_cf32 };
enum class FmReferenceSource { known_tx_symbols, receiver_decisions };

inline const char* fm_reference_source_name(FmReferenceSource source)
{
    return source == FmReferenceSource::receiver_decisions ? "receiver_decisions"
                                                           : "known_tx_symbols";
}

struct FmReferenceInput {
    Protocol protocol = Protocol::dmr;
    FmReferenceSource symbol_source = FmReferenceSource::known_tx_symbols;
    ReferenceIqFormat format = ReferenceIqFormat::channel_cf32;
    FmPath path = FmPath::narrow;
    int input_rate = 64000;
    int tuner_offset_hz = 0;
    int channel_bandwidth_hz = 12000;
    int gate_dbfs = -75;
    uint64_t first_iq_pair = 0;
    uint64_t iq_pairs = 0; // Zero takes the remaining file, up to max_seconds.
    std::optional<uint32_t> rf_hz;
    std::optional<double> rf_gain_db;
    std::optional<double> if_gain_db;
    double first_symbol_iq_pair = 0;
    double symbol_clock_ppm = 0;
    double max_delay_samples = 12;
    double model_carrier_hz = 0;
    double model_gain = 1;
    std::vector<int8_t> levels; // Zero marks unknown or unreliable symbols.
    static constexpr int max_seconds = 10;
};

struct FmResidualFit {
    double delay_samples;
    double offset_hz;
    double gain;
    double correlation;
    double rms_hz;
};

struct FmResidualSample {
    float measured_hz = 0;
    float nominal_hz = 0; // Aligned, before applying the affine fit.
    float modeled_hz = 0;
    bool measured_valid = false;
    bool comparison_valid = false;
};

struct FmResidualResult {
    int rate = FmMeasurement::rate;
    double source_time_zero_seconds = 0;
    double inner_hz = 0;
    FmBandwidth bandwidth{};
    uint64_t iq_pairs = 0;
    uint64_t valid = 0;
    double uncorrected_rms_hz = 0; // Measured minus time-aligned nominal reference.
    std::optional<FmResidualFit> nominal;
    std::optional<FmResidualFit> modeled;
    std::vector<FmResidualSample> samples;
};

using ResidualCancel = std::function<bool()>;

FmResidualResult analyze_fm_reference(const std::filesystem::path& iq,
                                      const FmReferenceInput& input,
                                      const ResidualCancel& cancel = {});

// Align paired 48 kS/s traces. All masks use 0 for an invalid sample.
std::optional<FmResidualFit> fit_fm_reference(
    const std::vector<float>& measurement, const std::vector<float>& reference,
    const std::vector<uint8_t>& valid, double max_delay_samples,
    const ResidualCancel& cancel = {});

double fitted_reference_sample(const FmResidualFit& fit, double aligned_hz);
}
