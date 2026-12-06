#pragma once
#include <array>
#include <complex>
#include <cstdint>
#include <optional>
#include <memory>
#include <vector>

namespace dmr {
using IQ=std::complex<float>;
class IQResampler {
    std::array<IQ,88> data{};
    unsigned cursor=0, phase=0, wait=45;
public:
    void process(const float* pairs,size_t count,std::vector<IQ>& out);
};
struct BandMetrics {
    double obw,lower_acp,upper_acp,out_of_channel,noise,channel;
    bool floor_limited;
};
enum class FftWindow { rectangular, hann, hamming, blackman, blackman_harris };
struct SpectrumConfig {
    static constexpr int default_bins=4096;
    int bins=default_bins;
    FftWindow window=FftWindow::hann;
    static bool valid_bins(int value) {
        return value>=512 && value<=16384 && (value&(value-1))==0;
    }
};
class Spectrum {
    int nfft;
public:
    static constexpr int width=512, rate=48000, history=235;
    using Row=std::array<uint8_t,width>;
    using PowerRow=std::array<float,width>;
    using PowerView=std::shared_ptr<const PowerRow>;
    explicit Spectrum(bool wideband=false,double threshold_db=-75,double waterfall_floor=-100,bool keep_power=false,
                      SpectrumConfig config={});
    void set_threshold(double db);
    // gate and signal on the same centered, continuous 48 kS/s clock.
    void process(const IQ* signal,const IQ* gate,size_t count);
    static double frequency(int bin,int bins) {return (bin-bins/2)*(double(rate)/bins);}
    double frequency(int bin) const {return frequency(bin,nfft);}
    int bin_count() const {return nfft;}
    uint64_t frames=0, active=0, last_spectrum_end=0, rows=0;
    std::vector<float> dbfs_hz;
    double channel_dbfs=0; // Valid once last_spectrum_end is set.
    std::optional<BandMetrics> metrics;
    PowerView power_by_age(size_t age) const;
    const Row& row_by_age(size_t age) const;
    static std::array<std::array<uint8_t,3>,256> palette();
private:
    void frame();
    void measure();
    bool wide,keep_power;
    std::array<PowerView,history> powers{};
    double floor_db,threshold,norm=0;
    std::vector<double> win,gate_power,psd,avg;
    std::vector<std::complex<double>> roots;
    std::vector<int> reversed;
    std::vector<IQ> buf;
    std::vector<std::complex<double>> fft;
    std::vector<std::vector<double>> past;
    std::array<Row,history> waterfall{};
    std::array<int,width+1> edges{};
    uint64_t samples=0;
};
}
