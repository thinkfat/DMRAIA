#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <variant>
#include <vector>

namespace dmr {
using Index = std::int64_t;
using Value = std::variant<std::nullptr_t, bool, Index, double, std::string>;
using Fields = std::map<std::string, Value>;
struct Config {
    double threshold_db=-75, hysteresis_db=3;
    int window_symbols=96, update_symbols=24;
    double phase_step=.25, follow=.25, lock_metric=.15, sync_min_corr=.94,
           max_smoothness=1.2, max_sync_age_ms=900;
    bool decision_tracking=false;
};
struct Event { std::string kind; Fields fields; };
struct Output {
    std::vector<float> symbols;
    std::vector<std::array<float,480>> eyes;
    std::vector<Event> events;
};
class Analyzer {
public:
    explicit Analyzer(Config config={});
    // Single owner. Inputs are aligned Hz and linear power at 48 kS/s.
    // Incomplete frames carry across calls. Output is replaced each call.
    void process(const float* hz,const float* power,std::size_t samples,Output& out);
    void set_threshold(double db);
    void set_tracking(bool enabled, Output& out);
    Fields status() const;
private:
    void frame(Output& out);
    void optimize(const float* window,Output& out);
    void update_weak_clock(const float* window, int frames, Output& out);
    void track(const float* window,Output& out);
    void event(Output&,const char*,Fields extra={}) const;
    void phase_change(Output&,double,const char*,Fields extra={});
    Config cfg;
    double on_power,off_power,phase=6,anchor=-1,metric=-999,corr=-999,
           smooth=-999,noise=-1,signal=-1,power_db=-999,snr=-999,peak_ms=0;
    std::vector<float> ring, sync_filtered;
    bool weak_sync=false, clock_valid=false;
    double clock_x=0, clock_y=0, clock_power=0;
    int clock_frames=0;
    std::vector<double> sampled, scratch;
    std::array<float,10> data{},power_frame{};
    std::size_t partial=0,cursor=0,filled=0;
    Index input=0,active_index=0,last_seen=-1,verified=-1,last_rescue=-1000000,
          acquired=0,confirmed=0,rescues=0,rescue_scans=0,expired=0,
          full=0,local=0,misses=0,rejects=0,muted=0,phase_events=0;
    Index since=0,check=0,tracker=0,eye_since=0,bad=0;
    int high=0,low=0,errors=-1;
    bool active=false,locked=false,valid=false,clean=false;
    std::string source="WAIT_SYNC",mode="ACQUIRE",reason="INIT",pattern="—";
};
}
