#include "analyzer.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

static void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
int main() {
    dmr::Analyzer analyzer;
    dmr::Output out;
    constexpr int frames=240;
    std::vector<float> hz(10*frames,648),power(hz.size(),.001f);
    constexpr std::uint64_t word=0xdff57d75df5d;
    for(int i=0;i<24;++i) {
        auto dibit=(word>>(46-2*i))&3;
        for(int j=0;j<10;++j) hz[(44+i)*10+j]=dibit==1 ? 1944 : -1944;
    }
    analyzer.process(hz.data(),power.data(),7,out);
    require(out.symbols.empty(),"partial frame produced output");
    analyzer.process(hz.data()+7,power.data()+7,hz.size()-7,out);
    require(!out.symbols.empty() && !out.eyes.empty(),"missing output");
    auto s=analyzer.status();
    require(std::get<bool>(s.at("locked")),"missing timing lock");
    require(std::get<std::string>(s.at("sync_pattern"))=="BS-DATA","wrong sync");
    require(std::get<dmr::Index>(s.at("input_sample_index_48k"))==10*frames,"wrong RF index");
    analyzer.set_threshold(0);
    analyzer.process(hz.data(),power.data(),hz.size(),out);
    require(out.symbols.empty(),"below-threshold leakage");
    std::cout<<"PASS standalone C++ API\n";
}
