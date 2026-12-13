#pragma once

#include "fm_residual.hpp"

#include <array>

namespace dmr {
enum class TransferReference { nominal, receiver_model };
enum class TransferDirection { all, rising, falling };
enum class TransferBinQuality { dc, insufficient_segments, weak_reference, low_coherence, valid };

struct FmTransferConfig {
    static constexpr int validation_guard_samples = 8;
    TransferReference reference = TransferReference::receiver_model;
    int static_bins = 48;
    int minimum_bin_count = 8;
    int fft_size = 512;
    int minimum_segments = 4;
    double reference_floor_db = -45;
    double minimum_coherence = .8;
};

struct TransferScatterPoint {
    float x_hz = 0;
    float y_hz = 0;
};

struct TransferStaticBin {
    double low_hz = 0;
    double high_hz = 0;
    uint64_t count = 0;
    std::optional<double> mean_x_hz;
    std::optional<double> mean_y_hz;
    std::optional<double> stddev_y_hz;
    std::optional<double> q05_y_hz;
    std::optional<double> median_y_hz;
    std::optional<double> q95_y_hz;
};

struct TransferStaticModel {
    int degree = 0;
    // y = c0 + c1 * x + c2 * x². Both x and y are in Hz.
    std::array<double, 3> coefficients{};
    uint64_t fit_count = 0;
    uint64_t validation_count = 0;
    uint64_t unsupported_validation_count = 0;
    double min_fit_x_hz = 0;
    double max_fit_x_hz = 0;
    double fit_rms_hz = 0;
    std::optional<double> validation_rms_hz;
    std::vector<unsigned> fit_bin_counts;
};

struct TransferFrequencyBin {
    double frequency_hz = 0;
    double reference_psd = 0;
    double measured_psd = 0;
    TransferBinQuality quality = TransferBinQuality::dc;
    std::optional<double> coherence;
    std::optional<double> magnitude_db;
    std::optional<double> phase_deg;
    std::optional<double> group_delay_seconds;
};

struct FmTransferResult {
    int rate = 0;
    uint64_t sample_count = 0;
    uint64_t valid_samples = 0;
    uint64_t dynamic_segments = 0;
    double reference_floor_psd = 0;
    std::optional<double> removed_delay_samples;
    std::array<std::vector<TransferScatterPoint>, 3> scatter;
    std::array<std::vector<TransferStaticBin>, 3> static_bins;
    std::optional<TransferStaticModel> linear;
    std::optional<TransferStaticModel> quadratic;
    std::vector<TransferFrequencyBin> frequency_bins;
};

FmTransferResult analyze_fm_transfer(const FmResidualResult& source,
                                    const FmTransferConfig& config = {},
                                    const ResidualCancel& cancel = {});
}
