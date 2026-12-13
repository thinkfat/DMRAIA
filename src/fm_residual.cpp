#include "fm_residual.hpp"

#include "raw_frontend.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <numeric>
#include <stdexcept>

namespace dmr {
namespace {
constexpr int rate = FmMeasurement::rate;
constexpr double pi = 3.14159265358979323846;
constexpr int interpolation_half = 4;
constexpr int phases = 1024;
constexpr double symbol_rate = 4800;
constexpr uint64_t max_reference_symbols = FmReferenceInput::max_seconds * 4801 + 256;

void check_cancel(const ResidualCancel& cancel)
{
    if (cancel && cancel()) {
        throw std::runtime_error("Reference analysis cancelled");
    }
}

using PhaseWeights = std::array<double, 2 * interpolation_half>;
const auto interpolation = [] {
    std::array<PhaseWeights, phases + 1> table{};
    for (int p = 0; p <= phases; ++p) {
        const double x = double(p) / phases;
        for (int k = 0; k < int(table[p].size()); ++k) {
            double weight = 1;
            for (int j = 0; j < int(table[p].size()); ++j) {
                if (k != j) {
                    weight *= (x - (j - interpolation_half + 1)) / (k - j);
                }
            }
            table[p][k] = weight;
        }
    }
    return table;
}();

double interpolate(const std::vector<float>& values, double at)
{
    const auto floor = std::size_t(at);
    const auto phase = (at - floor) * phases;
    const auto p = std::min(int(phase), phases - 1);
    const auto alpha = phase - p;
    const auto& left = interpolation[p];
    const auto& right = interpolation[p + 1];
    const auto first = floor - interpolation_half + 1;
    double sum = 0;
    for (std::size_t k = 0; k < left.size(); ++k) {
        sum += (left[k] + alpha * (right[k] - left[k])) * values[first + k];
    }
    return sum;
}

std::vector<uint8_t> erode(const std::vector<uint8_t>& valid, std::size_t margin)
{
    std::vector<uint8_t> result(valid.size());
    if (valid.size() <= 2 * margin) {
        return result;
    }
    auto missing = std::count(valid.begin(), valid.begin() + 2 * margin + 1, 0);
    for (auto i = margin; i < valid.size() - margin; ++i) {
        result[i] = missing == 0;
        missing -= !valid[i - margin];
        if (i + margin + 1 < valid.size()) {
            missing += !valid[i + margin + 1];
        }
    }
    return result;
}

class Pulse {
public:
    Pulse(FmReferenceProfile profile, double samples_per_symbol)
        : half_span(profile.half_span_symbols), width(1 / samples_per_symbol),
          pulse(2 * half_span * resolution + 1), primitive(pulse.size())
    {
        const double a = profile.rolloff;
        for (std::size_t i = 0; i < pulse.size(); ++i) {
            const double t = double(i) / resolution - half_span;
            if (t == 0) {
                pulse[i] = 1 - a + 4 * a / pi;
            } else if (std::abs(std::abs(4 * a * t) - 1) < 1e-12) {
                const auto angle = pi / (4 * a);
                pulse[i] = a / std::sqrt(2.) *
                    ((1 + 2 / pi) * std::sin(angle) + (1 - 2 / pi) * std::cos(angle));
            } else {
                pulse[i] = (std::sin(pi * (1 - a) * t) +
                            4 * a * t * std::cos(pi * (1 + a) * t)) /
                           (pi * t * (1 - 16 * a * a * t * t));
            }
        }
        // Normalize to unit symbol energy at the established 10 samples/symbol.
        double energy = 0;
        for (int i = -half_span * 10; i <= half_span * 10; ++i) {
            const auto v = table_at(pulse, i / 10.);
            energy += v * v / 10;
        }
        for (std::size_t i = 0; i < pulse.size(); ++i) {
            pulse[i] *= profile.inner_hz() / std::sqrt(energy);
            if (i) {
                primitive[i] = primitive[i - 1] + (pulse[i - 1] + pulse[i]) / (2 * resolution);
            }
        }
    }

    double deviation(const std::vector<int8_t>& levels, double time, bool integrated) const
    {
        const double guard = integrated ? width / 2 : 0;
        if (time + half_span + guard < 0 ||
            time - half_span - guard >= double(levels.size())) {
            return 0;
        }
        const int first = std::max(0, int(std::ceil(time - half_span - guard)));
        const int last = std::min(int(levels.size()) - 1,
                                  int(std::floor(time + half_span + guard)));
        double hz = 0;
        for (int i = first; i <= last; ++i) {
            const auto t = time - i;
            const auto value = integrated
                ? (table_at(primitive, t + guard) - table_at(primitive, t - guard)) / width
                : table_at(pulse, t);
            hz += levels[i] * value;
        }
        return hz;
    }

private:
    double table_at(const std::vector<double>& table, double t) const
    {
        const auto n = (t + half_span) * resolution;
        if (n <= 0) {
            return table.front();
        }
        if (n >= table.size() - 1) {
            return table.back();
        }
        const auto i = std::size_t(n);
        return table[i] + (n - i) * (table[i + 1] - table[i]);
    }

    static constexpr int resolution = 2048;
    int half_span;
    double width;
    std::vector<double> pulse;
    std::vector<double> primitive;
};

class Receiver {
public:
    explicit Receiver(const FmReferenceInput& config)
        : branch({config.path, 2000, 3600, config.gate_dbfs}, input_channel_rate(config),
                 fm_bandwidth(config.path, input_channel_rate(config),
                    config.format == ReferenceIqFormat::channel_cf32
                        ? std::nullopt : std::optional<int>(config.channel_bandwidth_hz),
                    config.format == ReferenceIqFormat::channel_cf32 && config.channel_bandwidth_hz
                        ? std::optional<int>(config.channel_bandwidth_hz) : std::nullopt)),
          channel(ReceiveFilter::bypass, input_channel_rate(config)),
          source_rate(config.input_rate)
    {
        if (config.format != ReferenceIqFormat::channel_cf32) {
            raw.emplace(config.input_rate, config.tuner_offset_hz, config.channel_bandwidth_hz);
        }
    }

    static int input_channel_rate(const FmReferenceInput& config)
    {
        return config.format == ReferenceIqFormat::channel_cf32 ? config.input_rate : 64000;
    }

    double time_zero() const
    {
        const double fm = source_rate == rate ? -.5 / rate : (64. / 3 - .5) / 64000;
        return fm - (raw ? double(raw->delay_input_samples()) / source_rate : 0);
    }

    int filter_guard() const
    {
        const int raw_memory = raw ? int(std::ceil(2.0 * raw->delay_input_samples() *
                                                  rate / source_rate)) : 0;
        return raw_memory + FmMeasurement::settling_samples;
    }

    void push(const std::vector<float>& iq, bool gate)
    {
        const auto pairs = iq.size() / 2;
        if (raw) {
            const bool use_wide = !branch.narrow_power();
            raw->process(iq.data(), pairs, channel_iq, use_wide ? &wide_iq : nullptr);
            channel.process(channel_iq.data(), channel_iq.size() / 2, block,
                            branch.narrow_power());
        } else {
            channel.process(iq.data(), pairs, block, branch.narrow_power());
        }
        const auto input = branch.input(block, wide_iq.data(), channel_pairs(iq));
        if (gate) {
            branch.measurement.push(input.hz.data(), input.power.data(), input.hz.size());
            branch.measurement.drain([&](const FmSample& sample, uint64_t) {
                hz.push_back(sample.hz);
                valid.push_back(sample.segment != 0);
            });
        } else {
            hz.insert(hz.end(), input.hz.begin(), input.hz.end());
        }
    }

    FmBandwidth bandwidth() const { return branch.measurement.reading().bandwidth; }
    std::vector<float> hz;
    std::vector<uint8_t> valid;

private:
    std::size_t channel_pairs(const std::vector<float>& iq) const
    {
        return (raw ? channel_iq.size() : iq.size()) / 2;
    }

    FmBranch branch;
    ChannelFrontend channel;
    int source_rate;
    std::optional<RawFrontend> raw;
    ChannelBlock block;
    std::vector<float> channel_iq;
    std::vector<float> wide_iq;
};

struct Moments {
    double sum_x = 0;
    double sum_y = 0;
    double xx = 0;
    double xy = 0;
    double yy = 0;

    void add(double x, double y)
    {
        sum_x += x;
        sum_y += y;
        xx += x * x;
        xy += x * y;
        yy += y * y;
    }

    FmResidualFit fit(double delay, std::size_t count) const
    {
        const auto var_x = xx - sum_x * sum_x / count;
        const auto var_y = yy - sum_y * sum_y / count;
        const auto cov = xy - sum_x * sum_y / count;
        if (var_x < count || var_y < count || cov <= 0) {
            return {delay, 0, 0, 0, INFINITY};
        }
        const auto gain = cov / var_x;
        const auto rms = std::sqrt(std::max(0., (var_y - gain * cov) / count));
        return {delay, (sum_y - gain * sum_x) / count, gain,
                cov / std::sqrt(var_x * var_y), rms};
    }
};

std::optional<FmResidualFit> align(const std::vector<float>& measurement,
                                  const std::vector<float>& reference,
                                  const std::vector<std::size_t>& indices,
                                  double max_delay, const ResidualCancel& cancel)
{
    if (indices.size() < 80) {
        return {};
    }
    const auto trial = [&](double delay, std::size_t stride) {
        check_cancel(cancel);
        Moments moments;
        std::size_t count = 0;
        for (std::size_t i = 0; i < indices.size(); i += stride) {
            const auto j = indices[i];
            moments.add(interpolate(reference, j - delay), measurement[j]);
            ++count;
        }
        return moments.fit(delay, count);
    };
    const auto stride = std::max<std::size_t>(1, indices.size() / 8192);
    auto best = trial(0, stride);
    const int steps = int(std::ceil(max_delay));
    for (int k = -steps; k <= steps; ++k) {
        const auto test = trial(std::clamp(double(k), -max_delay, max_delay), stride);
        if (test.rms_hz < best.rms_hz) {
            best = test;
        }
    }
    double lo = std::max(-max_delay, best.delay_samples - 1);
    double hi = std::min(max_delay, best.delay_samples + 1);
    for (int i = 0; i < 21; ++i) {
        const auto left = (2 * lo + hi) / 3;
        const auto right = (lo + 2 * hi) / 3;
        if (trial(left, stride).rms_hz < trial(right, stride).rms_hz) {
            hi = right;
        } else {
            lo = left;
        }
    }
    auto fit = trial((lo + hi) / 2, 1);
    if (!std::isfinite(fit.rms_hz) || fit.correlation < .65) {
        return {};
    }
    return fit;
}

void validate(const FmReferenceInput& in)
{
    const bool raw = in.format != ReferenceIqFormat::channel_cf32;
    if ((raw && (!RawFrontend::valid_rate(in.input_rate) ||
                 !RawFrontend::valid_offset(in.input_rate, in.tuner_offset_hz))) ||
        (!raw && (in.tuner_offset_hz || (in.input_rate != 64000 && in.input_rate != rate) ||
                  in.path == FmPath::wide)) ||
        (in.channel_bandwidth_hz != 0 && (in.channel_bandwidth_hz < 6000 ||
                                         in.channel_bandwidth_hz > 16000)) ||
        (raw && !in.channel_bandwidth_hz) || in.gate_dbfs < -140 || in.gate_dbfs > 0 ||
        !(in.max_delay_samples >= 0 && in.max_delay_samples <= 96) ||
        !(std::abs(in.symbol_clock_ppm) <= 1000) ||
        !std::isfinite(in.first_symbol_iq_pair) ||
        !(std::abs(in.model_carrier_hz) < 10000) || !(in.model_gain > 0 && in.model_gain <= 4) ||
        in.levels.empty() || in.levels.size() > max_reference_symbols) {
        throw std::invalid_argument("Invalid FM reference profile or capture parameters");
    }
}
}

FmReferenceProfile fm_reference_profile(Protocol protocol)
{
    return protocol == Protocol::m17 ? FmReferenceProfile{protocol, .5, 4}
                                     : FmReferenceProfile{protocol, .2, 5};
}

std::optional<FmResidualFit> fit_fm_reference(
    const std::vector<float>& measurement, const std::vector<float>& reference,
    const std::vector<uint8_t>& valid, double max_delay, const ResidualCancel& cancel)
{
    if (measurement.size() != reference.size() || measurement.size() != valid.size() ||
        !(max_delay >= 0 && max_delay <= 96)) {
        throw std::invalid_argument("Invalid FM reference alignment window");
    }
    const auto safe = erode(valid, std::size_t(std::ceil(max_delay)) + interpolation_half);
    std::vector<std::size_t> indices;
    for (std::size_t i = 0; i < safe.size(); ++i) {
        if (safe[i]) {
            indices.push_back(i);
        }
    }
    return align(measurement, reference, indices, max_delay, cancel);
}

double fitted_reference_sample(const FmResidualFit& fit, double aligned_hz)
{
    return fit.offset_hz + fit.gain * aligned_hz;
}

FmResidualResult analyze_fm_reference(const std::filesystem::path& iq,
                                      const FmReferenceInput& in,
                                      const ResidualCancel& cancel)
{
    validate(in);
    check_cancel(cancel);
    const auto profile = fm_reference_profile(in.protocol);
    const auto bytes_per_pair = in.format == ReferenceIqFormat::raw_cu8 ? 2 : 8;
    const auto bytes = std::filesystem::file_size(iq);
    const auto file_pairs = bytes / bytes_per_pair;
    if (bytes % bytes_per_pair || in.first_iq_pair >= file_pairs) {
        throw std::runtime_error("Invalid IQ file or start pair");
    }
    const auto available = file_pairs - in.first_iq_pair;
    const uint64_t limit = uint64_t(in.input_rate) * FmReferenceInput::max_seconds;
    const auto pairs = in.iq_pairs ? in.iq_pairs : std::min(available, limit);
    if (pairs > limit || pairs > available) {
        throw std::runtime_error("Reference interval exceeds ten seconds or the IQ file");
    }
    std::ifstream file(iq, std::ios::binary);
    file.seekg(std::streamoff(in.first_iq_pair * bytes_per_pair));
    if (!file) {
        throw std::runtime_error("Could not open or seek the IQ file");
    }

    Receiver actual(in), expected(in);
    const auto sps = in.input_rate / (symbol_rate * (1 + in.symbol_clock_ppm * 1e-6));
    const Pulse pulse(profile, sps);
    std::vector<float> iq_data, model_iq;
    std::array<unsigned char, 8192> cu8{};
    double phase = 0;
    const double radians = 2 * pi / in.input_rate;
    for (uint64_t at = 0; at < pairs;) {
        check_cancel(cancel);
        const auto count = std::min<uint64_t>(4096, pairs - at);
        iq_data.resize(2 * count);
        model_iq.resize(2 * count);
        if (in.format == ReferenceIqFormat::raw_cu8) {
            file.read(reinterpret_cast<char*>(cu8.data()), 2 * count);
            for (std::size_t j = 0; j < iq_data.size(); ++j) {
                iq_data[j] = (cu8[j] - 127.5f) / 128.f;
            }
        } else {
            file.read(reinterpret_cast<char*>(iq_data.data()), 8 * count);
        }
        if (!file) {
            throw std::runtime_error("Could not read the IQ interval");
        }
        for (std::size_t j = 0; j < count; ++j) {
            const auto time = (in.first_iq_pair + at + j - .5 - in.first_symbol_iq_pair) / sps;
            const auto mod = pulse.deviation(in.levels, time, true);
            phase = std::remainder(phase + radians *
                (in.model_carrier_hz - in.tuner_offset_hz + in.model_gain * mod), 2 * pi);
            model_iq[2 * j] = .5 * std::cos(phase);
            model_iq[2 * j + 1] = .5 * std::sin(phase);
        }
        actual.push(iq_data, true);
        expected.push(model_iq, false);
        at += count;
    }

    FmResidualResult result;
    result.iq_pairs = pairs;
    result.inner_hz = profile.inner_hz();
    result.bandwidth = actual.bandwidth();
    result.source_time_zero_seconds = double(in.first_iq_pair) / in.input_rate + actual.time_zero();
    const auto count = actual.hz.size();
    result.samples.resize(count);
    std::vector<float> nominal(count);
    std::vector<uint8_t> known(count);
    std::vector<unsigned> missing(in.levels.size() + 1);
    for (std::size_t i = 0; i < in.levels.size(); ++i) {
        missing[i + 1] = missing[i] + (in.levels[i] == 0);
    }
    const double origin = (result.source_time_zero_seconds * in.input_rate -
                           in.first_symbol_iq_pair) / sps;
    const double symbols_per_sample = in.input_rate / (rate * sps);
    for (std::size_t i = 0; i < count; ++i) {
        if (i % 4096 == 0) {
            check_cancel(cancel);
        }
        const double t = origin + i * symbols_per_sample;
        auto& sample = result.samples[i];
        sample.measured_hz = actual.hz[i];
        sample.measured_valid = actual.valid[i];
        const double first = std::floor(t) - profile.half_span_symbols;
        const double last = std::ceil(t) + profile.half_span_symbols;
        if (first < 0 || last >= double(in.levels.size())) {
            continue;
        }
        if (missing[std::size_t(last) + 1] == missing[std::size_t(first)]) {
            known[i] = 1;
            nominal[i] = pulse.deviation(in.levels, t, false);
        }
    }
    const auto guard = std::size_t(actual.filter_guard());
    const auto measured = erode(actual.valid, guard);
    const auto safe = erode(known, guard + interpolation_half + std::size_t(std::ceil(in.max_delay_samples)));
    std::vector<std::size_t> indices;
    for (std::size_t i = 0; i < count; ++i) {
        if (measured[i] && safe[i]) {
            indices.push_back(i);
        }
    }
    result.nominal = align(actual.hz, nominal, indices, in.max_delay_samples, cancel);
    result.modeled = align(actual.hz, expected.hz, indices, in.max_delay_samples, cancel);
    if (!result.nominal || !result.modeled) {
        return result;
    }
    result.valid = indices.size();
    double uncorrected = 0;
    for (auto i : indices) {
        auto& sample = result.samples[i];
        sample.nominal_hz = interpolate(nominal, i - result.nominal->delay_samples);
        sample.modeled_hz = interpolate(expected.hz, i - result.modeled->delay_samples);
        sample.comparison_valid = true;
        const auto raw = sample.measured_hz - sample.nominal_hz;
        uncorrected += raw * raw;
    }
    result.uncorrected_rms_hz = std::sqrt(uncorrected / result.valid);
    return result;
}
}
