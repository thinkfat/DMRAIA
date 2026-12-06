#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <vector>
namespace dmr {
struct LevelFit {
    double center;
    double step;
    double normalized_mse;
    int least;
};
// Caller supplies at least 64 finite samples and reusable sort workspace.
inline LevelFit fit_levels(const std::vector<double>& sampled,
                           std::vector<double>& scratch)
{
    const int n = static_cast<int>(sampled.size());
    scratch = sampled;
    std::sort(scratch.begin(), scratch.end());
    auto quantile = [&](double q) {
        double ix = q * (n - 1);
        int lo = int(ix);
        return scratch[lo] + (ix - lo) * (scratch[lo + 1] - scratch[lo]);
    };
    double low_q = quantile(.1);
    double high_q = quantile(.9);
    double center = (low_q + high_q) / 2;
    double step = std::max(1e-6, (high_q - low_q) / 6);
    auto bin = [&](double x) {
        double z = (x - center) / step;
        return z <= -2 ? 0 : z <= 0 ? 1 : z <= 2 ? 2 : 3;
    };
    double mean = std::accumulate(sampled.begin(), sampled.end(), 0.) / n;
    for (int iter = 0; iter < 5; ++iter) {
        double sum = 0;
        double sum2 = 0;
        double cov = 0;
        for (double x : sampled) {
            int q = 2 * bin(x) - 3;
            sum += q;
            sum2 += q * q;
            cov += q * (x - mean);
        }
        double denom = sum2 - sum * sum / n;
        if (denom < .1 * n) {
            break;
        }
        step = std::max(1e-6, cov / denom);
        center = mean - step * sum / n;
    }
    std::array<int, 4> counts{};
    double err = 0;
    for (double x : sampled) {
        int i = bin(x);
        ++counts[i];
        double r = (x - center) / step - (2 * i - 3);
        err += r * r;
    }
    int least = *std::min_element(counts.begin(), counts.end());
    return {center, step, err / n, least};
}
}
