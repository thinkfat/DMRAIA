#include "raw_frontend.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

int main() {
    for (int rate:{256000,1024000}) {
        int offset=rate==256000 ? 96000 : 100000;
        dmr::RawFrontend rx(rate,offset);
        std::vector<float> x(2*(rate/32)),narrow,wide;
        for (std::size_t i=0;i<x.size()/2;++i) {
            // Pure receiver DC. It must be rejected before decimation.
            x[2*i]=1;
        }
        dmr::RawFrontend changed(rate,offset),reference(rate,offset,8000);
        std::vector<float> expected,actual;
        const size_t split=1237;
        changed.process(x.data(),split,actual);
        reference.process(x.data(),split,expected);
        changed.set_bandwidth(8000);
        changed.process(x.data()+2*split,x.size()/2-split,actual);
        reference.process(x.data()+2*split,x.size()/2-split,expected);
        if(actual!=expected)throw std::runtime_error("Live bandwidth change broke filter continuity");
        rx.process(x.data(),x.size()/2,narrow,&wide);
        if (wide.size()!=4000 || narrow.size()!=wide.size()) throw std::runtime_error("raw rate");
        for (const auto* stream:{&wide,&narrow})
            for (std::size_t i=200;i<stream->size();i+=2)
                if (std::hypot((*stream)[i],(*stream)[i+1])>.001)
                    throw std::runtime_error("DC suppression below 60 dB");
        // Check group delay and the sign of the mixer, including a legacy file offset.
        if (rate==1024000) offset=250000;
        dmr::RawFrontend impulse(rate,offset);
        std::fill(x.begin(),x.end(),0);
        int t=2*rate/64000*100-impulse.delay_input_samples();
        x[2*t]=1;
        impulse.process(x.data(),x.size()/2,narrow,&wide);
        auto phase=std::polar(1.,2*std::acos(-1.)*offset*t/rate);
        for (const auto* stream:{&wide,&narrow}) {
            double peak=0; std::size_t pos=0;
            for (std::size_t j=0;j<stream->size()/2;++j) {
                auto value=std::complex<double>((*stream)[2*j],(*stream)[2*j+1]);
                if (std::abs(value)>peak) {peak=std::abs(value); pos=j;}
            }
            auto actual=std::complex<double>((*stream)[2*pos],(*stream)[2*pos+1]);
            if (pos!=200 || std::abs(actual/peak-phase)>1e-6)
                throw std::runtime_error("FIR branch timing or mixer sign");
        }
    }
}
