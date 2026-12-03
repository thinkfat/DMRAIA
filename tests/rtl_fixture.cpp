// Test-only librtlsdr ABI double. Built in the reference test's temporary directory.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>
#include <cstdint>
struct Radio {std::atomic<bool> stop{false}; int rate{},ppm{},gain{},if_gain[6]{}; uint32_t hz{};};
extern "C" {
uint32_t rtlsdr_get_device_count(){return 1;}
const char* rtlsdr_get_device_name(uint32_t){return "fixture";}
int rtlsdr_open(Radio** dev,uint32_t index){if(index) return -1; *dev=new Radio;return 0;}
int rtlsdr_close(Radio* dev){delete dev;return 0;}
int rtlsdr_set_freq_correction(Radio* d,int ppm){d->ppm=ppm;return 0;}
int rtlsdr_set_sample_rate(Radio* d,uint32_t rate){d->rate=rate;return 0;}
int rtlsdr_set_center_freq(Radio* d,uint32_t hz){d->hz=hz;return 0;}
int rtlsdr_set_agc_mode(Radio*,int agc){return agc;}
int rtlsdr_set_tuner_gain_mode(Radio*,int manual){return manual==1 ? 0 : -1;}
int rtlsdr_get_tuner_gains(Radio*,int* a){if(a){a[0]=0;a[1]=192;a[2]=250;}return 3;}
int rtlsdr_set_tuner_gain(Radio* d,int gain){
    if(gain!=0 && gain!=192 && gain!=250) return -1;
    d->gain=gain;return 0;
}
int rtlsdr_get_tuner_type(Radio*){return 1;}
int rtlsdr_set_tuner_if_gain(Radio* d,int stage,int gain){
    constexpr int low[]={-30,0,0,0,30,30},high[]={60,90,90,20,150,150},step[]={90,30,30,10,30,30};
    int i=stage-1;
    if(i<0 || i>=6 || gain<low[i] || gain>high[i] || (gain-low[i])%step[i]) return -1;
    d->if_gain[i]=gain;return 0;
}
int rtlsdr_reset_buffer(Radio* d){
    int sum=0;for(auto g:d->if_gain) sum+=g;
    if(d->stop) {
        if(d->hz==438325000u+96000) {
            if(d->gain!=250 || sum!=300) return -3;
        } else if(d->hz!=438312500u+96000 ||
                  (d->gain!=192 && d->gain!=250) || (sum!=210 && sum!=300)) return -3;
        d->stop=false;
        return 0;
    }
    return d->ppm==(d->rate==1024000?-17:0) && d->hz==438312500u+(d->rate==256000 ? 96000 : 100000) && d->gain==192 && sum==210 ? 0 : -2;
}
int rtlsdr_cancel_async(Radio* d){d->stop=true;return 0;}
int rtlsdr_read_async(Radio* d,void(*cb)(unsigned char*,uint32_t,void*),void* ctx,uint32_t,uint32_t len){
    auto mode=std::getenv("RTL_FIXTURE_MODE");
    std::vector<unsigned char> buf(len,128);
    if (mode && std::strcmp(mode,"overflow")==0) {
        buf.resize(2*1024*1024);cb(buf.data(),buf.size(),ctx);
    } else {
        FILE* input=std::fopen(std::getenv("RTL_FIXTURE_IQ"),"rb");
        if (!input) return -1;
        while (!d->stop) {
            size_t n=std::fread(buf.data(),1,len,input);
            if (!n) break;
            cb(buf.data(),n,ctx);
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        std::fclose(input);
        if (mode && std::strcmp(mode,"disconnect")==0) return -4;
    }
    while(!d->stop) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return 0;
}
}
