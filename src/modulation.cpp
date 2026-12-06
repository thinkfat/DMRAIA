#include "modulation.hpp"

#include "level_fit.hpp"

#include <cstddef>

namespace dmr {
namespace {
constexpr int min_symbols_per_tone = 9;
std::optional<ToneLevels> fit_tones(const std::vector<double>& sorted,
                                    const LevelFit& seed)
{
    std::optional<ToneLevels> measured;
    std::array<double, 3> thresholds{
        seed.center - 2 * seed.step, seed.center, seed.center + 2 * seed.step};
    for (int pass = 0; pass < 5; ++pass) {
        ToneLevels next;
        auto first = sorted.begin();
        for (std::size_t i = 0; i < next.hz.size(); ++i) {
            const auto end =
                i < thresholds.size()
                    ? std::upper_bound(first, sorted.end(), thresholds[i])
                    : sorted.end();
            const auto count = end - first;
            if (count < min_symbols_per_tone) {
                return measured;
            }
            next.hz[i] = std::accumulate(first, end, 0.) / count;
            first = end;
        }
        if (measured && next.hz == measured->hz) {
            break;
        }
        measured = next;
        for (std::size_t i = 0; i < thresholds.size(); ++i) {
            thresholds[i] = (next.hz[i] + next.hz[i + 1]) / 2;
        }
    }
    return measured;
}
}

bool Modulation::symbol(float deviation)
{
    history[last.symbols % history.size()] = deviation;
    ++last.symbols;
    if (last.symbols < 256 || last.symbols % 64) {
        return false;
    }
    values.clear();
    for (auto pos = last.symbols - 256; pos < last.symbols; ++pos) {
        float x = history[pos % history.size()];
        if (!std::isfinite(x)) {
            last.valid = false;
            return true;
        }
        values.push_back(x);
    }
    auto fit = fit_levels(values, sorted);
    last.valid = fit.step > 200 && fit.step < 1300 && fit.normalized_mse < .5 &&
                 fit.least >= min_symbols_per_tone;
    if (last.valid) {
        last.offset = fit.center;
        last.inner = fit.step;
        last.relative = std::sqrt(fit.normalized_mse);
        last.rms = last.relative * last.inner;
        last.tones = fit_tones(sorted, fit);
        // Center candidates cross the float32 measurement boundary in the reference.
        float candidate = static_cast<float>(last.offset);
        if (!last_update || std::abs(candidate - previous_center) > 1e-5) {
            double error = candidate - last.display_center;
            double tau = std::abs(error) > 350 ? .4 : 2.;
            double dt = (last.symbols - last_update) / 4800.;
            last.display_center +=
                last_update ? -std::expm1(-dt / tau) * error : error;
            last_update = last.symbols;
            previous_center = candidate;
        }
    }
    return true;
}
void Modulation::eye(const std::array<float, 480>& frame)
{
    for (auto it = frame.begin(); it != frame.end(); it += 20) {
        if (!std::all_of(it, it + 20, [](float x) {
                return std::isfinite(x);
            })) {
            continue;
        }
        std::copy_n(it, 20, traces[next_trace].begin());
        next_trace = (next_trace + 1) % traces.size();
        trace_count = std::min(trace_count + 1, traces.size());
    }
}
std::array<unsigned, 160> Modulation::histogram(bool centered,
                                                double half_range) const
{
    std::array<unsigned, 160> bins{};
    float center = centered ? static_cast<float>(last.display_center) : 0;
    for (std::size_t i = 0;
         i < std::min<uint64_t>(last.symbols, history.size());
         ++i) {
        float x = history[i] - center;
        if (x >= -half_range && x <= half_range) {
            ++bins[std::min(
                159, int((double(x) + half_range) / (2 * half_range / 160)))];
        }
    }
    return bins;
}
std::vector<unsigned> Modulation::eye_density(bool centered,
                                              double half_range) const
{
    std::vector<unsigned> counts(300 * 480);
    double center = centered ? last.display_center : 0.;
    for (std::size_t t = 0; t < trace_count; ++t) {
        for (int x = 0; x <= 456; ++x) {
            int i = std::min(18, x / 24);
            double f = (x - i * 24) / 24.;
            double hz = traces[t][i] * (1 - f) + traces[t][i + 1] * f - center;
            double row =
                std::nearbyint((half_range - hz) / (2 * half_range) * 299);
            if (row >= 0 && row < 300) {
                ++counts[static_cast<int>(row) * 480 + x];
            }
        }
    }
    return counts;
}
}
