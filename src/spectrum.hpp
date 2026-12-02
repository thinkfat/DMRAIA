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
class Spectrum {
public:
    static constexpr int bins=4096, width=512, rate=48000, history=235;
    using Row=std::array<uint8_t,width>;
    using PowerRow=std::array<float,width>;
    using PowerView=std::shared_ptr<const PowerRow>;
    explicit Spectrum(bool wideband=false,double threshold_db=-75,double waterfall_floor=-100,bool keep_power=false);
    void set_threshold(double db);
    // gate and signal on the same centered, continuous 48 kS/s clock.
    void process(const IQ* signal,const IQ* gate,size_t count);
    static double frequency(int bin) {return (bin-bins/2)*(double(rate)/bins);}
    uint64_t frames=0, active=0, last_spectrum_end=0, rows=0;
    std::array<float,bins> dbfs_hz{};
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
    std::array<double,bins> win{},gate_power{},psd{},avg{};
    std::array<std::complex<double>,bins/2> roots{};
    std::array<int,bins> reversed{};
    std::array<IQ,bins> buf{};
    std::array<std::complex<double>,bins> fft{};
    std::vector<std::array<double,bins>> past;
    std::array<Row,history> waterfall{};
    std::array<int,width+1> edges{};
    uint64_t samples=0;
};
}
