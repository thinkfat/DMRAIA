#include "fm_spectrum.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace dmr {
namespace {
constexpr double tau = 6.2831853071795864769;
constexpr int rate = FmMeasurement::rate;
constexpr int min_bin = 6;
constexpr int max_order = FmSpectrumConfig::max_harmonics;
constexpr int matrix_size = 1 + max_order;
using Vector = std::array<double, matrix_size>;
using Matrix = std::array<Vector, matrix_size>;

Vector solve(Matrix matrix, Vector rhs, int size)
{
    // The analytic Gram matrix is positive definite for the supported tones.
    for (int i = 0; i < size; ++i) {
        for (int j = i + 1; j < size; ++j) {
            const auto factor = matrix[j][i] / matrix[i][i];
            rhs[j] -= factor * rhs[i];
            for (int k = i + 1; k < size; ++k) {
                matrix[j][k] -= factor * matrix[i][k];
            }
        }
    }
    for (int i = size - 1; i >= 0; --i) {
        for (int j = i + 1; j < size; ++j) {
            rhs[i] -= matrix[i][j] * rhs[j];
        }
        rhs[i] /= matrix[i][i];
    }
    return rhs;
}
}

FmSpectrumAnalyzer::FmSpectrumAnalyzer(FmSpectrumConfig config, FmSettings fm,
                                       FmBandwidth bandwidth)
    : config(config), fm(fm), bandwidth(bandwidth), plan(config.bins),
      samples(config.bins), window(config.bins), tuning_window(config.bins),
      tapered(config.bins),
      fft(config.bins), bin_power(config.bins / 2 + 1),
      floor_bins(config.bins / 2 + 1)
{
    if (config.averages < 1 || config.averages > FmSpectrumConfig::max_averages ||
        config.harmonics < 2 || config.harmonics > max_order ||
        !std::isfinite(config.fundamental_hz) || config.fundamental_hz < 0 ||
        config.fundamental_hz >= rate / 2) {
        throw std::invalid_argument("Invalid FM spectrum configuration");
    }
    for (int i = 0; i < config.bins; ++i) {
        const auto phase = tau * i / (config.bins - 1);
        window[i] = fft_window_weight(config.window, phase);
        tuning_window[i] = fft_window_weight(FftWindow::hann, phase);
    }
    if (!config.remove_dc) {
        window_fft.resize(config.bins);
        ac_bin_power.resize(bin_power.size());
        for (int i = 0; i < config.bins; ++i) {
            window_fft[plan.input_index(i)] = window[i];
        }
        plan.execute(window_fft.data());
    }
    norm = std::accumulate(window.begin(), window.end(), 0.0);
    const auto energy = std::inner_product(window.begin(), window.end(),
                                          window.begin(), 0.0);
    result.bin_hz = double(rate) / config.bins;
    result.coherent_gain = norm / config.bins;
    result.enbw_hz = rate * energy / (norm * norm);
    result.bandwidth_known = bandwidth.rf_half_range_hz.has_value();
    result.bin_rms_squared_hz2.resize(bin_power.size());
}

void FmSpectrumAnalyzer::clear_average()
{
    result.averages = 0;
    batch_frequency = 0;
}

bool FmSpectrumAnalyzer::push(const FmSample& sample, uint64_t index)
{
    const auto current = std::isfinite(sample.hz) ? sample.segment : 0;
    const bool reset = current != segment || (current && index != previous_index + 1);
    const bool invalidated = reset && result.averages;
    if (reset) {
        segment = current;
        count = 0;
        clear_average();
    }
    previous_index = index;
    if (!current) {
        return invalidated;
    }
    samples[count++] = sample.hz;
    if (count != config.bins) {
        return invalidated;
    }
    count = 0;
    analyze(index + 1);
    return true;
}

double FmSpectrumAnalyzer::tone_power(double bin) const
{
    const auto step = std::polar(1.0, -tau * bin / config.bins);
    std::complex<double> wave{1, 0}, sum{};
    for (auto value : tapered) {
        sum += value * wave;
        wave *= step;
    }
    return std::norm(sum);
}

double FmSpectrumAnalyzer::find_fundamental(double ac_power,
                                             const std::vector<double>& ac_bins)
{
    const int last = config.bins / 2 - 2;
    if (ac_power < 1e-8) {
        return 0;
    }
    const auto first_bin = ac_bins.begin() + min_bin;
    const auto end_bin = ac_bins.begin() + last + 1;
    auto floor_end = std::copy(first_bin, end_bin, floor_bins.begin());
    const auto middle = floor_bins.begin() + (floor_end - floor_bins.begin()) / 2;
    std::nth_element(floor_bins.begin(), middle, floor_end);
    noise_floor = *middle;
    if (config.fundamental_hz) {
        const auto bin = config.fundamental_hz / result.bin_hz;
        return bin >= min_bin && bin <= last ? config.fundamental_hz : 0;
    }
    const auto peak = std::max_element(first_bin, end_bin);
    if (*peak < 20 * noise_floor || *peak < 0.1 * ac_power) {
        return 0;
    }
    const double k = peak - ac_bins.begin();
    double lo = std::max(double(min_bin), k - 1);
    double hi = std::min(double(last), k + 1);
    // Refine on a Hann-tapered DTFT, independently of the display window.
    constexpr double ratio = 0.6180339887498948482;
    auto left = hi - ratio * (hi - lo);
    auto right = lo + ratio * (hi - lo);
    auto left_power = tone_power(left);
    auto right_power = tone_power(right);
    for (int i = 0; i < 17; ++i) {
        if (left_power < right_power) {
            lo = left;
            left = right;
            left_power = right_power;
            right = lo + ratio * (hi - lo);
            right_power = tone_power(right);
        } else {
            hi = right;
            right = left;
            right_power = left_power;
            left = hi - ratio * (hi - lo);
            left_power = tone_power(left);
        }
    }
    return (lo + hi) / 2 * result.bin_hz;
}

void FmSpectrumAnalyzer::fit(double frequency, int order)
{
    Vector cos_rhs{}, sin_rhs{};
    const auto omega = tau * frequency / rate;
    const auto center = (config.bins - 1) / 2.0;
    const auto step = std::polar(1.0, omega);
    auto fundamental = std::polar(1.0, -omega * center);
    for (float sample : samples) {
        const auto value = sample - result.dc_hz;
        cos_rhs[0] += value;
        auto harmonic = fundamental;
        for (int h = 1; h <= order; ++h) {
            cos_rhs[h] += value * harmonic.real();
            sin_rhs[h - 1] += value * harmonic.imag();
            harmonic *= fundamental;
        }
        fundamental *= step;
    }

    // On the centered grid, sine/cosine cross products sum to zero.
    // Product-to-sum identities reduce the remaining Gram entries to
    // finite cosine sums, keeping sample work linear in harmonic count.
    std::array<double, 2 * max_order + 1> sums{};
    sums[0] = config.bins;
    for (int h = 1; h <= 2 * order; ++h) {
        const auto angle = h * omega / 2;
        sums[h] = std::sin(config.bins * angle) / std::sin(angle);
    }
    Matrix cos_gram{}, sin_gram{};
    for (int j = 0; j <= order; ++j) {
        for (int k = 0; k <= order; ++k) {
            const auto diff = sums[std::abs(j - k)];
            const auto sum = sums[j + k];
            cos_gram[j][k] = (diff + sum) / 2;
            if (j && k) {
                sin_gram[j - 1][k - 1] = (diff - sum) / 2;
            }
        }
    }
    const auto cos_fit = solve(cos_gram, cos_rhs, order + 1);
    const auto sin_fit = solve(sin_gram, sin_rhs, order);
    for (int h = 0; h < order; ++h) {
        fit_power[h] = (cos_fit[h + 1] * cos_fit[h + 1] + sin_fit[h] * sin_fit[h]) / 2;
    }
}

void FmSpectrumAnalyzer::analyze(uint64_t end_sample)
{
    result.dc_hz = std::accumulate(samples.begin(), samples.end(), 0.0) / config.bins;
    const auto bounds = std::minmax_element(samples.begin(), samples.end());
    const auto peak = std::max({double(fm.peak_hz), *bounds.second - result.dc_hz,
                               result.dc_hz - *bounds.first});
    const auto rf_limit = bandwidth.rf_half_range_hz.value_or(rate / 2);
    result.usable_hz = std::clamp(rf_limit - std::abs(result.dc_hz) - peak, 0.0,
                                  double(bandwidth.baseband_limit_hz));
    const auto dc = config.remove_dc ? result.dc_hz : 0;
    double ac_power = 0;
    for (int i = 0; i < config.bins; ++i) {
        const auto ac = samples[i] - result.dc_hz;
        ac_power += ac * ac;
        tapered[i] = ac * tuning_window[i];
        fft[plan.input_index(i)] = (samples[i] - dc) * window[i];
    }
    ac_power /= config.bins;
    plan.execute(fft.data());
    for (int k = 0; k <= config.bins / 2; ++k) {
        const auto sides = k == 0 || k == config.bins / 2 ? 1 : 2;
        bin_power[k] = sides * std::norm(fft[k]) / (norm * norm);
    }
    if (!config.remove_dc) {
        for (int k = 0; k <= config.bins / 2; ++k) {
            const auto without_dc = fft[k] - result.dc_hz * window_fft[k];
            const auto sides = k == 0 || k == config.bins / 2 ? 1 : 2;
            ac_bin_power[k] = sides * std::norm(without_dc) / (norm * norm);
        }
    }
    auto frequency = find_fundamental(ac_power, config.remove_dc ? bin_power : ac_bin_power);
    int order = 0;
    if (frequency > 0) {
        const auto fit_limit = rate / 2 - 2 * result.bin_hz;
        const auto fit_order = std::min(config.harmonics, int(fit_limit / frequency));
        fit(frequency, fit_order);
        if (fit_power[0] >= std::max(16 * noise_floor, 0.05 * ac_power)) {
            const auto usable = std::max(0.0, result.usable_hz - result.bin_hz);
            order = std::min(fit_order, int(usable / frequency));
        } else {
            frequency = 0;
        }
    }

    if (result.averages == config.averages ||
        std::abs(frequency - batch_frequency) > 0.25 * result.bin_hz ||
        order != result.highest_harmonic) {
        clear_average();
    }
    if (!result.averages) {
        result.first_sample = end_sample - config.bins;
        batch_frequency = frequency;
    }
    result.end_sample = end_sample;
    result.segment = segment;
    result.highest_harmonic = order;
    result.bandwidth_limited = (frequency > 0 && order < config.harmonics) ||
                               fm.modulation_hz > result.usable_hz;
    result.fundamental_hz = frequency > 0 ? std::optional<double>(frequency) : std::nullopt;
    result.thd_percent.reset();
    const auto weight = 1.0 / ++result.averages;
    mean_ac_power += (ac_power - mean_ac_power) * weight;
    result.ac_rms_hz = std::sqrt(mean_ac_power);
    result.peak_positive_hz += (*bounds.second - result.dc_hz - result.peak_positive_hz) * weight;
    result.peak_negative_hz += (*bounds.first - result.dc_hz - result.peak_negative_hz) * weight;
    for (std::size_t k = 0; k < bin_power.size(); ++k) {
        auto& average = result.bin_rms_squared_hz2[k];
        average += (bin_power[k] - average) * weight;
    }
    for (auto& harmonic : result.harmonics) {
        harmonic = {};
    }
    double distortion = 0;
    for (int h = 0; h < order; ++h) {
        auto& power = harmonic_power[h];
        power += (fit_power[h] - power) * weight;
        auto& harmonic = result.harmonics[h];
        harmonic.rms_hz = std::sqrt(power);
        if (h > 0) {
            distortion += power;
            if (power > 0) {
                harmonic.dbc = 10 * std::log10(power / harmonic_power[0]);
            }
        }
    }
    if (order >= 2) {
        result.thd_percent = 100 * std::sqrt(distortion / harmonic_power[0]);
    }
}
}
