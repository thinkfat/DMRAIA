#include "spectrum.hpp"
#include <cmath>
#include <stdexcept>

#define check(value) do { if (!(value)) throw std::runtime_error(#value); } while(false)
int main() {
    std::vector<dmr::IQ> signal(16384),gate(signal.size());
    for (size_t i=0;i<signal.size();++i) {
        auto tone=[i](double f){return std::polar(1.f,float(std::remainder(i*f/48000.,1.)*2*std::acos(-1.)));};
        signal[i]=tone(1500)+.1f*tone(12656.25)+.01f*tone(-12656.25);
    }
    dmr::Spectrum spec(true);
    spec.process(signal.data(),gate.data(),signal.size());
    check(spec.frames==7 && spec.rows==4 && !spec.metrics && spec.active==0);
    auto bright=spec.row_by_age(0);
    check(bright[286]==255);
    std::fill(gate.begin(),gate.end(),dmr::IQ(1,0));
    spec.process(signal.data(),gate.data(),signal.size());
    auto m=spec.metrics.value();
    check(std::abs(m.upper_acp+20)<.001 && std::abs(m.lower_acp+40)<.001);
    check(std::abs(m.channel)<.001 && !m.floor_limited);
    auto palette=spec.palette();
    check(palette.front()[0]==9 && palette.back()[0]==255);
    dmr::Spectrum narrow;
    for (int i=0;i<2;++i) narrow.process(signal.data(),gate.data(),signal.size());
    check(narrow.last_spectrum_end && !narrow.metrics);
    check(std::abs(narrow.channel_dbfs)<.001 && std::abs(spec.channel_dbfs-m.channel)<1e-8);
    dmr::Spectrum deep(false,-75,-110), shallow(false,-75,-100);
    for(auto& sample:signal) sample*=0.0001f;
    deep.process(signal.data(),gate.data(),signal.size());
    shallow.process(signal.data(),gate.data(),signal.size());
    check(deep.row_by_age(0)[286]>shallow.row_by_age(0)[286]);
    check(deep.dbfs_hz==shallow.dbfs_hz);
    // Probe values must survive saturation of the colour scale and ring wrap.
    dmr::Spectrum probe(false,-75,-110,true);
    std::fill(signal.begin(),signal.end(),dmr::IQ(1e-7f,0));
    probe.process(signal.data(),gate.data(),signal.size());
    auto held=probe.power_by_age(0);
    const auto power=(*held)[256];
    check(power>0 && 10*std::log10(power)<-110 && probe.row_by_age(0)[256]==0);
    for(auto& sample:signal) sample*=2.f;
    for(int n=0;n<64;++n) probe.process(signal.data(),gate.data(),signal.size());
    check(probe.rows>probe.history && (*held)[256]==power);
    check(std::abs((*probe.power_by_age(0))[256]/power-4)<1e-5);
}
