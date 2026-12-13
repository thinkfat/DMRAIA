#include "fm_transfer.hpp"

#include "spectrum.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>
#include <stdexcept>
#include <utility>

namespace dmr {
namespace {
constexpr double tau = 6.2831853071795864769;
constexpr double absolute_floor = 1e-8; // (Hz deviation)² / Hz.
constexpr int derivative_radius = 1;
constexpr std::size_t scatter_limit = 6000;

using Point = TransferScatterPoint;
using Samples = std::vector<Point>;
using Mask = std::vector<uint8_t>;

void check_cancel(const ResidualCancel& cancel)
{
    if (cancel && cancel()) {
        throw std::runtime_error("Transfer analysis cancelled");
    }
}

struct Levels {
    std::vector<float> measured;
    double sum_x = 0;
    double mean = 0;
    double m2 = 0;

    void add(Point point)
    {
        measured.push_back(point.y_hz);
        sum_x += point.x_hz;
        const double delta = point.y_hz - mean;
        mean += delta / measured.size();
        m2 += delta * (point.y_hz - mean);
    }

    double quantile(double probability) const
    {
        const double index = (measured.size() - 1) * probability;
        const auto first = std::size_t(index);
        const auto last = std::min(first + 1, measured.size() - 1);
        return (1 - (index - first)) * measured[first] + (index - first) * measured[last];
    }
};

struct BinGrid {
    double low;
    double step;
    int count;

    std::size_t index(double x) const
    {
        return std::clamp(int((x - low) / step), 0, count - 1);
    }
};

void fit_bins(const Samples& samples, const Mask& mask, const BinGrid& grid,
              double derivative_floor, const FmTransferConfig& config,
              FmTransferResult& result, const ResidualCancel& cancel)
{
    std::array<std::vector<Levels>, 3> bins;
    for (auto& series : bins) {
        series.resize(grid.count);
    }
    const auto stride = std::max<std::size_t>(1, (result.valid_samples + scatter_limit - 1) /
                                                   scatter_limit);
    std::array<std::size_t, 3> seen{};
    const auto collect = [&](TransferDirection direction, std::size_t bin, Point point) {
        const auto group = std::size_t(direction);
        bins[group][bin].add(point);
        if (seen[group]++ % stride == 0) {
            result.scatter[group].push_back(point);
        }
    };
    for (std::size_t i = 0; i < samples.size(); ++i) {
        if (i % 4096 == 0) {
            check_cancel(cancel);
        }
        if (!mask[i]) {
            continue;
        }
        const auto index = grid.index(samples[i].x_hz);
        collect(TransferDirection::all, index, samples[i]);
        if (i < derivative_radius || i + derivative_radius >= samples.size() ||
            !mask[i - derivative_radius] || !mask[i + derivative_radius]) {
            continue;
        }
        const double dx = (samples[i + derivative_radius].x_hz -
                           samples[i - derivative_radius].x_hz) / (2 * derivative_radius);
        if (dx > derivative_floor) {
            collect(TransferDirection::rising, index, samples[i]);
        } else if (dx < -derivative_floor) {
            collect(TransferDirection::falling, index, samples[i]);
        }
    }
    for (std::size_t direction = 0; direction < bins.size(); ++direction) {
        auto& dst = result.static_bins[direction];
        dst.resize(grid.count);
        for (int i = 0; i < grid.count; ++i) {
            check_cancel(cancel);
            auto& in = bins[direction][i];
            auto& out = dst[i];
            out.low_hz = grid.low + i * grid.step;
            out.high_hz = out.low_hz + grid.step;
            out.count = in.measured.size();
            if (out.count < std::size_t(config.minimum_bin_count)) {
                continue;
            }
            out.mean_x_hz = in.sum_x / out.count;
            out.mean_y_hz = in.mean;
            out.stddev_y_hz = std::sqrt(std::max(0., in.m2) / out.count);
            std::sort(in.measured.begin(), in.measured.end());
            out.q05_y_hz = in.quantile(.05);
            out.median_y_hz = in.quantile(.5);
            out.q95_y_hz = in.quantile(.95);
        }
    }
}

using Coefficients = std::array<double, 3>;
using NormalEquations = std::array<std::array<double, 4>, 3>;

std::optional<Coefficients> solve(NormalEquations eq, int size, uint64_t count)
{
    for (int i = 0; i < size; ++i) {
        auto pivot = i;
        for (int j = i + 1; j < size; ++j) {
            if (std::abs(eq[j][i]) > std::abs(eq[pivot][i])) {
                pivot = j;
            }
        }
        std::swap(eq[i], eq[pivot]);
        const auto diagonal = eq[i][i];
        if (std::abs(diagonal) < count * 1e-9) {
            return {};
        }
        for (int k = i; k <= size; ++k) {
            eq[i][k] /= diagonal;
        }
        for (int j = 0; j < size; ++j) {
            if (j != i) {
                const auto factor = eq[j][i];
                for (int k = i; k <= size; ++k) {
                    eq[j][k] -= eq[i][k] * factor;
                }
            }
        }
    }
    Coefficients coefficients{};
    for (int i = 0; i < size; ++i) {
        coefficients[i] = eq[i][size];
    }
    return coefficients;
}

std::optional<TransferStaticModel> fit_model(const Samples& samples, const Mask& mask,
                                              const BinGrid& grid, int degree, int min_count,
                                              const ResidualCancel& cancel)
{
    TransferStaticModel model;
    model.degree = degree;
    model.min_fit_x_hz = std::numeric_limits<double>::infinity();
    model.max_fit_x_hz = -model.min_fit_x_hz;
    const auto center = grid.low + grid.step * grid.count / 2;
    const auto scale = grid.step * grid.count / 2;
    const auto middle = samples.size() / 2;
    const int size = degree + 1;
    NormalEquations equations{};
    std::vector<unsigned> occupied(grid.count);
    for (std::size_t i = 0; i < middle; ++i) {
        if (i % 4096 == 0) {
            check_cancel(cancel);
        }
        if (!mask[i]) {
            continue;
        }
        const auto& p = samples[i];
        const double z = (p.x_hz - center) / scale;
        const Coefficients terms{1, z, z * z};
        for (int j = 0; j < size; ++j) {
            for (int k = 0; k < size; ++k) {
                equations[j][k] += terms[j] * terms[k];
            }
            equations[j][size] += terms[j] * p.y_hz;
        }
        ++occupied[grid.index(p.x_hz)];
        ++model.fit_count;
        model.min_fit_x_hz = std::min(model.min_fit_x_hz, double(p.x_hz));
        model.max_fit_x_hz = std::max(model.max_fit_x_hz, double(p.x_hz));
    }
    const auto fit = model.fit_count >= 32 ? solve(equations, size, model.fit_count) : std::nullopt;
    if (!fit) {
        return {};
    }
    const auto curvature = (*fit)[2] / (scale * scale);
    model.coefficients = {(*fit)[0] - (*fit)[1] * center / scale + curvature * center * center,
                          (*fit)[1] / scale - 2 * curvature * center, curvature};
    const auto residual = [&](Point p) {
        const auto z = (p.x_hz - center) / scale;
        const auto e = p.y_hz - ((*fit)[0] + z * ((*fit)[1] + z * (*fit)[2]));
        return e * e;
    };
    double fit_error = 0;
    double validation_error = 0;
    for (std::size_t i = 0; i < samples.size(); ++i) {
        if (i % 4096 == 0) {
            check_cancel(cancel);
        }
        if (!mask[i]) {
            continue;
        }
        const auto& p = samples[i];
        if (i < middle) {
            fit_error += residual(p);
        } else if (i >= middle + FmTransferConfig::validation_guard_samples) {
            if (p.x_hz < model.min_fit_x_hz || p.x_hz > model.max_fit_x_hz ||
                occupied[grid.index(p.x_hz)] < unsigned(min_count)) {
                ++model.unsupported_validation_count;
            } else {
                ++model.validation_count;
                validation_error += residual(p);
            }
        }
    }
    model.fit_rms_hz = std::sqrt(fit_error / model.fit_count);
    if (model.validation_count) {
        model.validation_rms_hz = std::sqrt(validation_error / model.validation_count);
    }
    model.fit_bin_counts = std::move(occupied);
    return model;
}

struct SpectralSum {
    double xx = 0;
    double yy = 0;
    std::complex<double> yx{};
};

void welch(const Samples& samples, const Mask& mask, const FmTransferConfig& cfg,
           FmTransferResult& result, const ResidualCancel& cancel)
{
    const auto nfft = std::size_t(cfg.fft_size);
    const auto hop = nfft / 2;
    FftPlan plan(cfg.fft_size);
    std::vector<std::complex<double>> x(nfft), y(nfft);
    std::vector<double> window(nfft);
    std::vector<SpectralSum> sums(nfft / 2 + 1);
    double energy = 0;
    for (std::size_t i = 0; i < nfft; ++i) {
        window[i] = fft_window_weight(FftWindow::hann, tau * i / (nfft - 1));
        energy += window[i] * window[i];
    }
    for (std::size_t first = 0; first < mask.size();) {
        check_cancel(cancel);
        const auto begin = std::find(mask.begin() + first, mask.end(), 1);
        if (begin == mask.end()) {
            break;
        }
        const auto end = std::find(begin, mask.end(), 0);
        first = end - mask.begin();
        for (auto start = std::size_t(begin - mask.begin()); start + nfft <= first; start += hop) {
            check_cancel(cancel);
            double mean_x = 0;
            double mean_y = 0;
            for (std::size_t i = 0; i < nfft; ++i) {
                mean_x += samples[start + i].x_hz;
                mean_y += samples[start + i].y_hz;
            }
            mean_x /= nfft;
            mean_y /= nfft;
            for (std::size_t i = 0; i < nfft; ++i) {
                const auto at = plan.input_index(i);
                x[at] = window[i] * (samples[start + i].x_hz - mean_x);
                y[at] = window[i] * (samples[start + i].y_hz - mean_y);
            }
            plan.execute(x.data());
            plan.execute(y.data());
            for (std::size_t k = 0; k < sums.size(); ++k) {
                sums[k].xx += std::norm(x[k]);
                sums[k].yy += std::norm(y[k]);
                sums[k].yx += y[k] * std::conj(x[k]);
            }
            ++result.dynamic_segments;
        }
        if (first < mask.size()) {
            ++first;
        }
    }
    const auto df = double(result.rate) / nfft;
    const auto normalization = 1 / (energy * result.rate * std::max(uint64_t(1), result.dynamic_segments));
    double peak_psd = 0;
    result.frequency_bins.resize(sums.size());
    for (std::size_t k = 0; k < sums.size(); ++k) {
        const auto factor = (k == 0 || k == nfft / 2 ? 1 : 2) * normalization;
        auto& row = result.frequency_bins[k];
        row.frequency_hz = k * df;
        row.reference_psd = factor * sums[k].xx;
        row.measured_psd = factor * sums[k].yy;
        if (k) {
            peak_psd = std::max(peak_psd, row.reference_psd);
        }
    }
    result.reference_floor_psd = std::max(absolute_floor, peak_psd * std::pow(10., cfg.reference_floor_db / 10));
    std::optional<double> previous_phase;
    for (std::size_t k = 1; k < sums.size(); ++k) {
        const auto& in = sums[k];
        auto& row = result.frequency_bins[k];
        if (result.dynamic_segments < uint64_t(cfg.minimum_segments)) {
            row.quality = TransferBinQuality::insufficient_segments;
        } else if (row.reference_psd < result.reference_floor_psd) {
            row.quality = TransferBinQuality::weak_reference;
        } else {
            const auto coherence = in.yy > 0
                ? std::clamp(std::norm(in.yx) / (in.xx * in.yy), 0., 1.) : 0.;
            row.coherence = coherence;
            if (coherence >= cfg.minimum_coherence && std::norm(in.yx) > 0) {
                row.quality = TransferBinQuality::valid;
                const auto response = in.yx / in.xx;
                const double angle = std::arg(response) * 360 / tau;
                const double phase = previous_phase
                    ? *previous_phase + std::remainder(angle - *previous_phase, 360.) : angle;
                row.magnitude_db = 20 * std::log10(std::abs(response));
                row.phase_deg = phase;
            } else {
                row.quality = TransferBinQuality::low_coherence;
            }
        }
        previous_phase = row.phase_deg;
    }
    for (std::size_t k = 1; k + 1 < sums.size(); ++k) {
        auto& row = result.frequency_bins[k];
        const auto& left = result.frequency_bins[k - 1].phase_deg;
        const auto& right = result.frequency_bins[k + 1].phase_deg;
        if (left && row.phase_deg && right) {
            row.group_delay_seconds = (*left - *right) / (720 * df);
        }
    }
}
}

FmTransferResult analyze_fm_transfer(const FmResidualResult& source,
                                    const FmTransferConfig& config,
                                    const ResidualCancel& cancel)
{
    if (!SpectrumConfig::valid_bins(config.fft_size) || source.rate <= 0 ||
        config.static_bins < 8 || config.static_bins > 256 ||
        config.minimum_bin_count < 2 || config.minimum_segments < 2 ||
        !(config.reference_floor_db >= -120 && config.reference_floor_db < 0) ||
        !(config.minimum_coherence > 0 && config.minimum_coherence <= 1)) {
        throw std::invalid_argument("Invalid transfer analysis settings");
    }
    check_cancel(cancel);
    const bool modeled = config.reference == TransferReference::receiver_model;
    const auto& fit = modeled ? source.modeled : source.nominal;
    FmTransferResult result;
    result.rate = source.rate;
    result.sample_count = source.samples.size();
    if (fit) {
        result.removed_delay_samples = fit->delay_samples;
    }
    Samples samples(source.samples.size());
    Mask mask(samples.size());
    double low = std::numeric_limits<double>::infinity();
    double high = -low;
    if (fit) {
        for (std::size_t i = 0; i < samples.size(); ++i) {
            if (i % 4096 == 0) {
                check_cancel(cancel);
            }
            const auto& s = source.samples[i];
            const auto x = modeled ? s.modeled_hz : s.nominal_hz;
            if (!s.comparison_valid || !s.measured_valid ||
                !std::isfinite(x) || !std::isfinite(s.measured_hz)) {
                continue;
            }
            samples[i] = {x, s.measured_hz};
            mask[i] = 1;
            ++result.valid_samples;
            low = std::min(low, double(x));
            high = std::max(high, double(x));
        }
    }
    if (low < high) {
        const BinGrid grid{low, (high - low) / config.static_bins, config.static_bins};
        fit_bins(samples, mask, grid, std::max(0.5, source.inner_hz * .001), config, result, cancel);
        result.linear = fit_model(samples, mask, grid, 1, config.minimum_bin_count, cancel);
        result.quadratic = fit_model(samples, mask, grid, 2, config.minimum_bin_count, cancel);
    }
    welch(samples, mask, config, result, cancel);
    return result;
}
}
