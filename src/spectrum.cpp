#include "spectrum.hpp"
#include "taps.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace dmr {
void IQResampler::process(const float* pairs,size_t count,std::vector<IQ>& out) {
    out.clear();
    for (size_t i=0;i<count;++i) {
        if (--wait==0) {
            IQ v{};
            for (unsigned k=0;k<44;++k) v+=data[cursor+k]*resampler_taps[phase+3*(43-k)];
            out.push_back(v);
            phase+=4; wait=phase/3; phase%=3;
        }
        data[cursor]=data[cursor+44]={pairs[2*i],pairs[2*i+1]};
        cursor=(cursor+1)%44;
    }
}
static double db(double p) {return 10*std::log10(std::max(1e-30,p));}
void Spectrum::set_threshold(double value) {threshold=std::pow(10.,value/10);}
Spectrum::Spectrum(bool wideband,double threshold_db,double waterfall_floor,bool retain):wide(wideband),keep_power(retain),floor_db(waterfall_floor),past(12) {
    set_threshold(threshold_db);
    const double turn=2*std::acos(-1.);
    for (int i=0;i<bins;++i) {
        win[i]=.5-.5*std::cos(turn*i/(bins-1));
        norm+=win[i]*win[i];
        reversed[i]=(reversed[i/2]>>1)|((i&1)*(bins/2));
        if (i<bins/2) roots[i]=std::polar(1.,-turn*i/bins);
    }
    for (int j=0;j<=width;++j)
        edges[j]=int(std::ceil((-12500.+25000.*j/width)*bins/rate))+bins/2;
}
void Spectrum::process(const IQ* signal,const IQ* gate,size_t count) {
    for (size_t i=0;i<count;++i) {
        auto pos=samples%bins;
        buf[pos]=signal[i]; gate_power[pos]=std::norm(gate[i]);
        ++samples;
        if (samples>=bins && samples%(bins/2)==0) frame();
    }
}
Spectrum::PowerView Spectrum::power_by_age(size_t age) const {
    if(age>=std::min<uint64_t>(rows,history)) throw std::out_of_range("waterfall age");
    return powers[(rows-1-age)%history];
}
const Spectrum::Row& Spectrum::row_by_age(size_t age) const {
    if (age>=std::min<uint64_t>(rows,history)) throw std::out_of_range("waterfall age");
    return waterfall[(rows-1-age)%history];
}
void Spectrum::frame() {
    ++frames;
    bool on=std::accumulate(gate_power.begin(),gate_power.end(),0.)/bins>=threshold;
    if (!on && frames%2==0) return;
    for (int i=0;i<bins;++i)
        fft[reversed[i]]=std::complex<double>(buf[(samples+i)%bins])*win[i];
    for (int span=2;span<=bins;span*=2)
        for (int base=0;base<bins;base+=span)
            for (int k=0;k<span/2;++k) {
                auto a=fft[base+k], b=fft[base+k+span/2]*roots[k*(bins/span)];
                fft[base+k]=a+b; fft[base+k+span/2]=a-b;
            }
    for (int i=0;i<bins;++i) psd[i]=std::norm(fft[(i+bins/2)%bins])/(rate*norm);
    if (frames%2) {
        size_t index=rows++%history;
        auto& row=waterfall[index];
        auto power=keep_power ? std::make_shared<PowerRow>() : nullptr;
        for (int j=0;j<width;++j) {
            double sum=std::accumulate(psd.begin()+edges[j],psd.begin()+edges[j+1],0.);
            double mean=sum/(edges[j+1]-edges[j]);
            if(power) (*power)[j]=float(mean);
            double level=db(mean);
            row[j]=uint8_t(std::nearbyint(255*std::clamp((level-floor_db)/(-50.-floor_db),0.,1.)));
        }
        powers[index]=std::move(power);
    }
    if (!on) return;
    past[active++%past.size()]=psd;
    if (active%2) return;
    size_t n=std::min<uint64_t>(active,past.size());
    for (int i=0;i<bins;++i) {
        double sum=0;
        for (size_t j=0;j<n;++j) sum+=past[j][i];
        avg[i]=sum/n; dbfs_hz[i]=db(avg[i]);
    }
    constexpr double df=double(rate)/bins;
    const int lo=bins/2+int(std::ceil(-6250/df)),hi=bins/2+int(std::ceil(6250/df));
    channel_dbfs=db(std::accumulate(avg.begin()+lo,avg.begin()+hi,0.)*df);
    last_spectrum_end=samples;
    if (wide) measure();
}
void Spectrum::measure() {
    std::vector<double> noise;
    for (int i=0;i<bins;++i)
        if (std::abs(frequency(i))>=20500 && std::abs(frequency(i))<=22000) noise.push_back(avg[i]);
    std::sort(noise.begin(),noise.end());
    double floor=(noise[(noise.size()-1)/2]+noise[noise.size()/2])/2;
    double central=0,lower=0,upper=0,outside=0;
    std::vector<double> cumulative;
    double sum=0,first=0;
    constexpr double df=double(rate)/bins;
    for (int i=0;i<bins;++i) {
        double f=frequency(i),power=avg[i]*df,corrected=std::max(0.,avg[i]-floor)*df;
        if (f>=-6250 && f<6250) central+=power;
        if (f>=-18750 && f< -6250) {lower+=power; outside+=corrected;}
        if (f>=6250 && f<18750) {upper+=power; outside+=corrected;}
        if (std::abs(f)<=10000) {
            if (cumulative.empty()) first=f;
            sum+=corrected; cumulative.push_back(sum);
        }
    }
    auto percentile=[&](double fraction) {
        double p=sum*fraction;
        auto it=std::upper_bound(cumulative.begin(),cumulative.end(),p);
        if (it==cumulative.begin()) return first;
        size_t j=it-cumulative.begin()-1;
        return first+df*(j+(p-cumulative[j])/(cumulative[j+1]-cumulative[j]));
    };
    metrics=BandMetrics{sum>0 ? percentile(.995)-percentile(.005) : NAN,
        db(lower)-db(central),db(upper)-db(central),db(outside)-db(central),db(floor),db(central),
        std::min(lower,upper)<floor*12500*4};
}
std::array<std::array<uint8_t,3>,256> Spectrum::palette() {
    constexpr int stops[][3]={{9,16,30},{26,42,107},{14,107,150},{224,74,95},{255,157,77},{255,248,222}};
    auto linear=[](int b){double x=b/255.;return x<=.04045 ? x/12.92 : std::pow((x+.055)/1.055,2.4);};
    std::array<std::array<uint8_t,3>,256> table{};
    for (int i=0;i<256;++i) {
        double x=5*std::pow(i/255.,.6);
        int k=std::min(4,int(x));
        for (int c=0;c<3;++c) {
            double v=linear(stops[k][c])*(1-(x-k))+linear(stops[k+1][c])*(x-k);
            table[i][c]=uint8_t(std::lround(255*(v<=.0031308 ? 12.92*v : 1.055*std::pow(v,1/2.4)-.055)));
        }
    }
    return table;
}
}
