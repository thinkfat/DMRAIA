#include "spectrum.hpp"

#include "taps.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numeric>
#include <stdexcept>
#if (defined(__GNUC__) || defined(__clang__)) &&                               \
    (defined(__x86_64__) || defined(__i386__))
#include <immintrin.h>
#define DMR_SPECTRUM_AVX 1
#endif

namespace dmr {
void IQResampler::process(const float* pairs,
                          std::size_t count,
                          std::vector<IQ>& out)
{
    out.clear();
    for (std::size_t i = 0; i < count; ++i) {
        if (--wait == 0) {
            IQ v{};
            for (unsigned k = 0; k < 44; ++k) {
                v += data[cursor + k] * resampler_taps[phase + 3 * (43 - k)];
            }
            out.push_back(v);
            phase += 4;
            wait = phase / 3;
            phase %= 3;
        }
        data[cursor] = data[cursor + 44] = {pairs[2 * i], pairs[2 * i + 1]};
        cursor = (cursor + 1) % 44;
    }
}
static double db(double p)
{
    return 10 * std::log10(std::max(1e-30, p));
}
void Spectrum::set_threshold(double value)
{
    threshold = std::pow(10., value / 10);
}
namespace {
int checked_bins(int bins)
{
    if (!SpectrumConfig::valid_bins(bins)) {
        throw std::invalid_argument("Unsupported spectrum FFT size");
    }
    return bins;
}
}

double fft_window_weight(FftWindow window, double phase)
{
    switch (window) {
    case FftWindow::rectangular:
        return 1.;
    case FftWindow::hamming:
        return .54 - .46 * std::cos(phase);
    case FftWindow::blackman:
        return .42 - .5 * std::cos(phase) + .08 * std::cos(2 * phase);
    case FftWindow::blackman_harris:
        return .35875 - .48829 * std::cos(phase) +
               .14128 * std::cos(2 * phase) - .01168 * std::cos(3 * phase);
    case FftWindow::hann:
        return .5 - .5 * std::cos(phase);
    }
    throw std::invalid_argument("Unsupported spectrum window");
}

const char* fft_window_name(FftWindow window)
{
    switch (window) {
    case FftWindow::rectangular: return "rectangular";
    case FftWindow::hann: return "hann";
    case FftWindow::hamming: return "hamming";
    case FftWindow::blackman: return "blackman";
    case FftWindow::blackman_harris: return "blackman-harris";
    }
    throw std::invalid_argument("Unsupported spectrum window");
}

std::optional<FftWindow> parse_fft_window(const std::string& name)
{
    for (auto window : {FftWindow::rectangular, FftWindow::hann, FftWindow::hamming,
                        FftWindow::blackman, FftWindow::blackman_harris}) {
        if (name == fft_window_name(window)) {
            return window;
        }
    }
    return {};
}

namespace {
using Complex = std::complex<double>;

void fft_stage(Complex* data, const Complex* twiddles, int bins, int half)
{
    for (int base = 0; base < bins; base += 2 * half) {
        auto* low = data + base;
        auto* high = low + half;
        for (int k = 0; k < half; ++k) {
            const auto a = low[k];
            const auto b = high[k] * twiddles[k];
            low[k] = a + b;
            high[k] = a - b;
        }
    }
}

void fft_scalar(Complex* data, const Complex* twiddles, int bins)
{
    for (int half = 1; half < bins; half *= 2) {
        fft_stage(data, twiddles + half - 1, bins, half);
    }
}

#if defined(DMR_SPECTRUM_AVX)
__attribute__((target("avx"))) void
fft_avx(Complex* data, const Complex* twiddles, int bins)
{
    fft_stage(data, twiddles, bins, 1);
    for (int half = 2; half < bins; half *= 2) {
        const auto* weights =
            reinterpret_cast<const double*>(twiddles + half - 1);
        for (int base = 0; base < bins; base += 2 * half) {
            auto* low = reinterpret_cast<double*>(data + base);
            auto* high = low + 2 * half;
            for (int k = 0; k < 2 * half; k += 4) {
                const auto a = _mm256_loadu_pd(low + k);
                const auto b = _mm256_loadu_pd(high + k);
                const auto w = _mm256_loadu_pd(weights + k);
                // Each lane pair carries the real and imaginary parts of one bin.
                const auto real = _mm256_movedup_pd(w);
                const auto imag = _mm256_permute_pd(w, 0xf);
                const auto crossed =
                    _mm256_mul_pd(_mm256_permute_pd(b, 0x5), imag);
                const auto product =
                    _mm256_addsub_pd(_mm256_mul_pd(b, real), crossed);
                _mm256_storeu_pd(low + k, _mm256_add_pd(a, product));
                _mm256_storeu_pd(high + k, _mm256_sub_pd(a, product));
            }
        }
    }
}
#endif

void transform(Complex* data, const Complex* twiddles, int bins)
{
#if defined(DMR_SPECTRUM_AVX)
    static const auto fft =
        __builtin_cpu_supports("avx") ? fft_avx : fft_scalar;
    fft(data, twiddles, bins);
#else
    fft_scalar(data, twiddles, bins);
#endif
}
}
FftPlan::FftPlan(int bins)
    : roots(checked_bins(bins) - 1), reversed(bins)
{
    const double turn = 2 * std::acos(-1.);
    for (int i = 0; i < bins; ++i) {
        reversed[i] = (reversed[i / 2] >> 1) | ((i & 1) * (bins / 2));
    }
    // Store each stage's roots contiguously for the butterfly loads.
    const int last_stage = bins / 2 - 1;
    for (int k = 0; k < bins / 2; ++k) {
        roots[last_stage + k] = std::polar(1., -turn * k / bins);
    }
    for (int half = 1; half < bins / 2; half *= 2) {
        for (int k = 0; k < half; ++k) {
            roots[half - 1 + k] = roots[last_stage + k * (bins / (2 * half))];
        }
    }
}

void FftPlan::execute(std::complex<double>* data) const
{
    transform(data, roots.data(), reversed.size());
}

Spectrum::Spectrum(bool wideband,
                   double threshold_db,
                   double waterfall_floor,
                   bool retain,
                   SpectrumConfig config)
    : nfft(checked_bins(config.bins)),
      dbfs_hz(nfft),
      wide(wideband),
      keep_power(retain),
      floor_db(waterfall_floor),
      win(nfft),
      gate_power(nfft),
      psd(nfft),
      avg(nfft),
      fft_plan(nfft),
      buf(nfft),
      fft(nfft),
      past(12, std::vector<double>(nfft))
{
    set_threshold(threshold_db);
    const double turn = 2 * std::acos(-1.);
    for (int i = 0; i < nfft; ++i) {
        win[i] = fft_window_weight(config.window, turn * i / (nfft - 1));
        norm += win[i] * win[i];
    }
    const double bandwidth = std::clamp(config.bandwidth_hz, 1, rate);
    for (int j = 0; j <= width; ++j) {
        const double offset = bandwidth * (double(j) / width - .5);
        edges[j] = int(std::ceil(offset * nfft / rate)) + nfft / 2;
    }
}
void Spectrum::process(const IQ* signal, const IQ* gate, std::size_t count)
{
    for (std::size_t i = 0; i < count; ++i) {
        auto pos = samples & (nfft - 1);
        buf[pos] = signal[i];
        gate_power[pos] = std::norm(gate[i]);
        ++samples;
        if (samples >= nfft && (samples & (nfft / 2 - 1)) == 0) {
            frame();
        }
    }
}
Spectrum::PowerView Spectrum::power_by_age(std::size_t age) const
{
    if (age >= std::min<uint64_t>(rows, history)) {
        throw std::out_of_range("waterfall age");
    }
    return powers[(rows - 1 - age) % history];
}
const Spectrum::Row& Spectrum::row_by_age(std::size_t age) const
{
    if (age >= std::min<uint64_t>(rows, history)) {
        throw std::out_of_range("waterfall age");
    }
    return waterfall[(rows - 1 - age) % history];
}
void Spectrum::frame()
{
    ++frames;
    bool on =
        std::accumulate(gate_power.begin(), gate_power.end(), 0.) / nfft >=
        threshold;
    if (!on && frames % 2 == 0) {
        return;
    }
    for (int i = 0; i < nfft; ++i) {
        fft[fft_plan.input_index(i)] =
            std::complex<double>(buf[(samples + i) & (nfft - 1)]) * win[i];
    }
    fft_plan.execute(fft.data());
    for (int i = 0; i < nfft; ++i) {
        psd[i] = std::norm(fft[(i + nfft / 2) & (nfft - 1)]) / (rate * norm);
    }
    if (frames % 2) {
        std::size_t index = rows++ % history;
        auto& row = waterfall[index];
        auto power = keep_power ? std::make_shared<PowerRow>() : nullptr;
        for (int j = 0; j < width; ++j) {
            const int start = std::min(edges[j], edges.back() - 1);
            const int end = std::max(start + 1, edges[j + 1]);
            double sum =
                std::accumulate(psd.begin() + start, psd.begin() + end, 0.);
            double mean = sum / (end - start);
            if (power) {
                (*power)[j] = float(mean);
            }
            double level = db(mean);
            row[j] = uint8_t(std::nearbyint(
                255 *
                std::clamp((level - floor_db) / (-50. - floor_db), 0., 1.)));
        }
        powers[index] = std::move(power);
    }
    if (!on) {
        return;
    }
    past[active++ % past.size()] = psd;
    if (active % 2) {
        return;
    }
    std::size_t n = std::min<uint64_t>(active, past.size());
    for (int i = 0; i < nfft; ++i) {
        double sum = 0;
        for (std::size_t j = 0; j < n; ++j) {
            sum += past[j][i];
        }
        avg[i] = sum / n;
        dbfs_hz[i] = db(avg[i]);
    }
    const double df = double(rate) / nfft;
    const int lo = nfft / 2 + int(std::ceil(-6250 / df));
    const int hi = nfft / 2 + int(std::ceil(6250 / df));
    channel_dbfs =
        db(std::accumulate(avg.begin() + lo, avg.begin() + hi, 0.) * df);
    last_spectrum_end = samples;
    if (wide) {
        measure();
    }
}
void Spectrum::measure()
{
    std::vector<double> noise;
    std::vector<double> obw_noise;
    for (int i = 0; i < nfft; ++i) {
        const double offset = std::abs(frequency(i));
        if (offset >= 20500 && offset <= 22000) {
            noise.push_back(avg[i]);
        }
        // Keep the OBW reference away from the wide filter's transition.
        if (offset >= 18750 && offset <= 19500) {
            obw_noise.push_back(avg[i]);
        }
    }
    const auto median = [](std::vector<double>& bins) {
        std::sort(bins.begin(), bins.end());
        return (bins[(bins.size() - 1) / 2] + bins[bins.size() / 2]) / 2;
    };
    const double floor = median(noise);
    const double obw_floor = median(obw_noise);
    double obw_noise_residual = 0;
    for (double psd : obw_noise) {
        obw_noise_residual += std::max(0., psd - obw_floor);
    }
    double central = 0;
    double lower = 0;
    double upper = 0;
    double outside = 0;
    std::vector<double> cumulative;
    double sum = 0;
    double first = 0;
    const double df = double(rate) / nfft;
    for (int i = 0; i < nfft; ++i) {
        double f = frequency(i);
        double power = avg[i] * df;
        double corrected = std::max(0., avg[i] - floor) * df;
        if (f >= -6250 && f < 6250) {
            central += power;
        }
        if (f >= -18750 && f < -6250) {
            lower += power;
            outside += corrected;
        }
        if (f >= 6250 && f < 18750) {
            upper += power;
            outside += corrected;
        }
        if (std::abs(f) <= 10000) {
            if (cumulative.empty()) {
                first = f;
            }
            sum += std::max(0., avg[i] - obw_floor) * df;
            cumulative.push_back(sum);
        }
    }
    auto percentile = [&](double fraction) {
        double p = sum * fraction;
        auto it = std::upper_bound(cumulative.begin(), cumulative.end(), p);
        if (it == cumulative.begin()) {
            return first;
        }
        std::size_t j = it - cumulative.begin() - 1;
        return first + df * (j + (p - cumulative[j]) /
                                     (cumulative[j + 1] - cumulative[j]));
    };
    // Clamping leaves positive noise fluctuations in the integral. Reject
    // the width when that residual can account for the full excluded 1%.
    constexpr double obw_tail = .005;
    const double residual =
        obw_noise_residual / obw_noise.size() * cumulative.size() * df;
    const bool obw_valid = sum > 0 && residual < 2 * obw_tail * sum;
    metrics = BandMetrics{obw_valid ? percentile(obw_tail) : NAN,
                          obw_valid ? percentile(1 - obw_tail) : NAN,
                          db(lower) - db(central),
                          db(upper) - db(central),
                          db(outside) - db(central),
                          db(floor),
                          db(central),
                          std::min(lower, upper) < floor * 12500 * 4};
}
std::array<std::array<uint8_t, 3>, 256> Spectrum::palette()
{
    constexpr int stops[][3] = {{9, 16, 30},
                                {26, 42, 107},
                                {14, 107, 150},
                                {224, 74, 95},
                                {255, 157, 77},
                                {255, 248, 222}};
    auto linear = [](int b) {
        double x = b / 255.;
        return x <= .04045 ? x / 12.92 : std::pow((x + .055) / 1.055, 2.4);
    };
    std::array<std::array<uint8_t, 3>, 256> table{};
    for (int i = 0; i < 256; ++i) {
        double x = 5 * std::pow(i / 255., .6);
        int k = std::min(4, int(x));
        for (int c = 0; c < 3; ++c) {
            double v = linear(stops[k][c]) * (1 - (x - k)) +
                       linear(stops[k + 1][c]) * (x - k);
            table[i][c] = uint8_t(std::lround(
                255 * (v <= .0031308 ? 12.92 * v
                                     : 1.055 * std::pow(v, 1 / 2.4) - .055)));
        }
    }
    return table;
}
}
