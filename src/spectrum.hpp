#pragma once
#include <array>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace dmr {
using IQ = std::complex<float>;
class IQResampler {
    std::array<IQ, 88> data{};
    unsigned cursor = 0;
    unsigned phase = 0;
    unsigned wait = 45;

public:
    void process(const float* pairs, std::size_t count, std::vector<IQ>& out);
};
struct BandMetrics {
    double obw_lower_hz;
    double obw_upper_hz;
    double lower_acp;
    double upper_acp;
    double out_of_channel;
    double noise;
    double channel;
    bool floor_limited;
    double obw() const
    {
        return obw_upper_hz - obw_lower_hz;
    }
};
enum class FftWindow {
    rectangular,
    hann,
    hamming,
    blackman,
    blackman_harris
};
double fft_window_weight(FftWindow window, double phase);
const char* fft_window_name(FftWindow window);
std::optional<FftWindow> parse_fft_window(const std::string& name);

class FftPlan {
public:
    explicit FftPlan(int bins);

    int input_index(int sample) const
    {
        return reversed[sample];
    }

    // Input is in bit-reversed order. Output is in ordinary bin order.
    void execute(std::complex<double>* data) const;

private:
    std::vector<std::complex<double>> roots;
    std::vector<int> reversed;
};

struct SpectrumConfig {
    static constexpr int default_bins = 4096;
    static constexpr int default_bandwidth_hz = 25000;
    int bins = default_bins;
    FftWindow window = FftWindow::hann;
    int bandwidth_hz = default_bandwidth_hz;
    static bool valid_bins(int value)
    {
        return value >= 512 && value <= 16384 && (value & (value - 1)) == 0;
    }
};
class Spectrum {
    int nfft;

public:
    static constexpr int width = 512;
    static constexpr int rate = 48000;
    static constexpr int history = 235;
    using Row = std::array<uint8_t, width>;
    using PowerRow = std::array<float, width>;
    using PowerView = std::shared_ptr<const PowerRow>;
    explicit Spectrum(bool wideband = false,
                      double threshold_db = -75,
                      double waterfall_floor = -100,
                      bool keep_power = false,
                      SpectrumConfig config = {});
    void set_threshold(double db);
    // gate and signal on the same centered, continuous 48 kS/s clock.
    void process(const IQ* signal, const IQ* gate, std::size_t count);
    static double frequency(int bin, int bins)
    {
        return (bin - bins / 2) * (double(rate) / bins);
    }
    double frequency(int bin) const
    {
        return frequency(bin, nfft);
    }
    int bin_count() const
    {
        return nfft;
    }
    uint64_t frames = 0;
    uint64_t active = 0;
    uint64_t last_spectrum_end = 0;
    uint64_t rows = 0;
    std::vector<float> dbfs_hz;
    double channel_dbfs = 0; // Valid once last_spectrum_end is set.
    std::optional<BandMetrics> metrics;
    PowerView power_by_age(std::size_t age) const;
    const Row& row_by_age(std::size_t age) const;
    static std::array<std::array<uint8_t, 3>, 256> palette();

private:
    void frame();
    void measure();
    bool wide;
    bool keep_power;
    std::array<PowerView, history> powers{};
    double floor_db;
    double threshold;
    double norm = 0;
    std::vector<double> win;
    std::vector<double> gate_power;
    std::vector<double> psd;
    std::vector<double> avg;
    FftPlan fft_plan;
    std::vector<IQ> buf;
    std::vector<std::complex<double>> fft;
    std::vector<std::vector<double>> past;
    std::array<Row, history> waterfall{};
    std::array<int, width + 1> edges{};
    uint64_t samples = 0;
};
}
