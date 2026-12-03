#pragma once
#include "modulation.hpp"
#include "power_calibration.hpp"
#include "rtl_input.hpp"
#include "spectrum.hpp"
#include "slot_state.hpp"
#include "decoder.h"
#include <atomic>
#include <deque>
#include <iosfwd>
#include <mutex>
#include <thread>

namespace dmr {
struct PowerCalibration {
    std::optional<double> offset_db;
    RtlGainLevels reference_gain;
    bool gain_specific() const {return reference_gain.rf_tenths || reference_gain.if_db;}
    std::optional<double> offset_for(const RtlGainLevels& gain) const {
        if((reference_gain.rf_tenths && reference_gain.rf_tenths!=gain.rf_tenths) ||
           (reference_gain.if_db && reference_gain.if_db!=gain.if_db)) return {};
        return offset_db;
    }
};
struct PlotScale {
    int noise_floor=-110;
    int deviation_hz=4000;
    int histogram_max=50;
    std::size_t eye_traces=Modulation::default_eye_traces;
    PowerCalibration calibration;
};
struct InputProfile {
    PlotScale scale;
    bool live=false,cu8=false;
    std::string file;
    int rate=64000, bandwidth=12000;
    RtlSettings rtl;
    RtlGainLevels recorded_gain;
    PowerOffsets power_offsets;
};
struct DisplayFrame {
    uint64_t samples=0,bursts=0;
    bool measuring=false,locked=false,has_spectrum=false;
    double channel_dbfs=0,correlation=0,snr=-999;
    std::optional<double> power_calibration_offset_db;
    std::string pattern;
    ModulationReading modulation;
    double plot_center_hz=0;
    std::array<SlotRow,2> lanes{};
    std::array<unsigned,160> histogram{};
    std::vector<uint32_t> eye_pixels,water_pixels;
    std::vector<Spectrum::PowerView> water_power;
    size_t water_rows=0;
    std::array<float,Spectrum::bins> spectrum{};
    std::optional<BandMetrics> bands;
};
class Session {
public:
    static constexpr int both_downmix=4;
    // Written by UI, consumed on DSP block boundaries.
    std::atomic<int> selection{2},threshold{-75};
    std::atomic<bool> centered{true},eye_enabled{true},tracking{false};
    std::atomic<int> bandwidth{12000},rf_gain{190},if_gain{2};
    std::atomic<uint32_t> frequency{0};
    std::atomic<bool> audio_available{false};
    void start(InputProfile profile);
    void stop();
    ~Session() {stop();}
    std::shared_ptr<const DisplayFrame> snapshot();
    std::shared_ptr<const RtlGains> tuner_gains();
    std::string state();
    bool running() const {return active.load();}
    static int audio_channels(int mode) {return mode==DMR_VOICE_BOTH || mode==both_downmix ? 2 : 1;}
    // Count and return value are frames; stereo frames are interleaved.
    size_t take_audio(int16_t* buffer,size_t count,int channels=1);
    void clear_audio();
private:
    void run(const InputProfile&);
    bool receive(const InputProfile&,RtlInput*,std::ifstream&);
    std::thread worker;
    std::atomic<bool> stopping{false},active{false};
    std::mutex mx;
    std::deque<int16_t> audio;
    int queued_slot=2;
    std::shared_ptr<const DisplayFrame> frame;
    std::shared_ptr<const RtlGains> gains;
    std::string message="Ready";
};
}
