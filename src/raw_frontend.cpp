#include "raw_frontend.hpp"
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace dmr {
namespace {
std::vector<float> lowpass(int rate,double cutoff,int transition) {
    // Hamming-window firdes.low_pass, attenuation 53 dB, odd number of taps.
    int count=int(53.*rate/(22.*transition))|1;
    int mid=count/2;
    std::vector<float> taps(count);
    const double pi=std::acos(-1.);
    for (int i=0;i<count;++i) {
        int n=i-mid;
        double sinc=n ? std::sin(2*pi*cutoff*n/rate)/(pi*n) : 2.*cutoff/rate;
        taps[i]=sinc*(.54-.46*std::cos(2*pi*i/(count-1)));
    }
    double sum=std::accumulate(taps.begin(),taps.end(),0.);
    for (auto& x:taps) x/=sum;
    return taps;
}
}
RawFrontend::RawFrontend(int rate,int offset,int bw) {
    if (rate!=256000 && rate!=1024000) throw std::invalid_argument("Raw rate must be 256000 or 1024000");
    if (offset<=-rate/2+24000 || offset>=rate/2-24000)
        throw std::invalid_argument("Channel and wide analysis band must fit inside raw Nyquist interval");
    decimation=rate/64000;
    set_bandwidth(bw);
    wide_taps=lowpass(rate,21000,4000);
    ring_i.resize(2*channel_taps.size());
    ring_q.resize(2*channel_taps.size());
    int divisor=std::gcd(offset,rate);
    int period=rate/divisor;
    oscillator.resize(period);
    const double turn=2*std::acos(-1.);
    for (int k=0;k<period;++k) {
        auto cycles=(static_cast<long long>(k)*(offset/divisor))%period;
        oscillator[k]=std::polar(1.,turn*cycles/period);
    }
}
void RawFrontend::set_bandwidth(int hz) {
    if (hz<6000 || hz>16000) throw std::invalid_argument("Channel bandwidth must be 6000..16000 Hz");
    channel_taps=lowpass(decimation*64000,hz/2.,2500);
}
// GCC generates a baseline implementation and selects AVX2 only on capable CPUs.
#if defined(__GNUC__) && !defined(__clang__) && defined(__x86_64__) && defined(__ELF__)
__attribute__((target_clones("avx2","default")))
#endif
void RawFrontend::filter(const std::vector<float>& taps,std::vector<float>& output) const {
    // Align both symmetric FIRs on the same input sample.
    const size_t start=cursor+(channel_taps.size()-taps.size())/2;
    const float* i=ring_i.data()+start;
    const float* q=ring_q.data()+start;
    const size_t mid=taps.size()/2, last=2*mid;
    // Independent lanes let the compiler vectorize both FIR dot products
    // without fast-math or a target-specific instruction set.
    constexpr size_t lanes=8;
    float part_i[lanes]{},part_q[lanes]{};
    size_t k=0;
    for(;k+lanes<=mid;k+=lanes){
        for(size_t lane=0;lane<lanes;++lane){
            size_t n=k+lane;
            part_i[lane]+=(i[n]+i[last-n])*taps[n];
            part_q[lane]+=(q[n]+q[last-n])*taps[n];
        }
    }
    float sum_i=i[mid]*taps[mid],sum_q=q[mid]*taps[mid];
    for(size_t lane=0;lane<lanes;++lane){
        sum_i+=part_i[lane];
        sum_q+=part_q[lane];
    }
    for(;k<mid;++k){
        sum_i+=(i[k]+i[last-k])*taps[k];
        sum_q+=(q[k]+q[last-k])*taps[k];
    }
    output.push_back(sum_i);
    output.push_back(sum_q);
}
void RawFrontend::process(const float* input,size_t pairs,std::vector<float>& channel,
                          std::vector<float>* wide) {
    channel.clear();
    const size_t outputs=pairs>size_t(countdown) ? 1+(pairs-1-countdown)/decimation : 0;
    channel.reserve(2*outputs);
    if (wide) {wide->clear();wide->reserve(2*outputs);}
    const size_t size=channel_taps.size();
    for (size_t j=0;j<pairs;++j) {
        auto mixed=std::complex<float>(input[2*j],input[2*j+1])*oscillator[phase];
        if (++phase==oscillator.size()) phase=0;
        ring_i[cursor]=ring_i[cursor+size]=mixed.real();
        ring_q[cursor]=ring_q[cursor+size]=mixed.imag();
        if (++cursor==size) cursor=0;
        if (countdown==0) {
            filter(channel_taps,channel);
            if (wide) filter(wide_taps,*wide);
            countdown=decimation;
        }
        --countdown;
    }
}
}
