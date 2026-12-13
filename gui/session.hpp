#pragma once
#include "cohort.hpp"
#include "decoder.h"
#include "fm_measurement.hpp"
#include "fm_scope.hpp"
#include "fm_spectrum.hpp"
#include "fm_sweep.hpp"
#include "frontend.hpp"
#include "iq_capture.hpp"
#include "m17_receiver.hpp"
#include "modulation.hpp"
#include "power_calibration.hpp"
#include "rtl_input.hpp"
#include "slot_state.hpp"
#include "spectrum.hpp"

#include <atomic>
#include <cstddef>
#include <deque>
#include <iosfwd>
#include <mutex>
#include <thread>

namespace dmr {
struct PowerCalibration {
    std::optional<double> offset_db;
    RtlGainLevels reference_gain;
    bool gain_specific() const
    {
        return reference_gain.rf_tenths || reference_gain.if_db;
    }
    std::optional<double> offset_for(const RtlGainLevels& gain) const
    {
        if ((reference_gain.rf_tenths &&
             reference_gain.rf_tenths != gain.rf_tenths) ||
            (reference_gain.if_db && reference_gain.if_db != gain.if_db)) {
            return {};
        }
        return offset_db;
    }
};
struct PlotScale {
    static constexpr int default_update_interval_ms = 80;
    int noise_floor = -110;
    int deviation_hz = 4000;
    int histogram_max = 50;
    std::size_t eye_traces = Modulation::default_eye_traces;
    PowerCalibration calibration;
    SpectrumConfig spectrum;
    int update_interval_ms = default_update_interval_ms;
};
struct InputProfile {
    PlotScale scale;
    bool live = false;
    bool cu8 = false;
    Protocol protocol = Protocol::dmr;
    ReceiveFilter receive_filter = ReceiveFilter::rrc;
    std::string file;
    int rate = 64000;
    uint64_t replay_start_pair = 0;
    int bandwidth = 12000;
    std::optional<int> recorded_fm_bandwidth;
    std::optional<uint32_t> recorded_channel_hz;
    RtlSettings rtl;
    RtlGainLevels recorded_gain;
    PowerOffsets power_offsets;
    bool raw_iq() const { return rate != 64000 && rate != 48000; }
};
struct MeasurementReadings {
    std::optional<double> correlation;
    std::optional<double> snr;
    std::optional<double> sync_ber;
    std::optional<double> voice_ber;
    ModulationReading modulation;
};
struct SpectrumReadings {
    double channel_dbfs;
    std::optional<BandMetrics> bands;
};
struct FmSweepSnapshot {
    std::shared_ptr<const FmSpectrumReading> reading;
    std::shared_ptr<const FmSweepSource> source;
};
struct DisplayFrame {
    uint64_t samples = 0;
    uint64_t elapsed_samples = 0;
    uint64_t bursts = 0;
    bool measuring = false;
    bool locked = false;
    bool has_spectrum = false;
    std::optional<SpectrumReadings> spectrum_readings;
    std::optional<double> power_calibration_offset_db;
    std::string pattern;
    std::optional<M17Status> m17;
    MeasurementReadings measurements;
    std::optional<LevelWindow> level_window;
    uint64_t level_request = 0;
    std::optional<FmReading> fm;
    uint64_t fm_request = 0;
    uint64_t scope_request = 0;
    FmSettings scope_input;
    std::shared_ptr<const FmScopeView> scope;
    uint64_t cohort_request = 0;
    std::optional<CohortReading> cohort;
    std::vector<uint32_t> cohort_eye_pixels;
    ModulationReading modulation;
    double plot_center_hz = 0;
    std::array<SlotRow, 2> lanes{};
    std::array<unsigned, 160> histogram{};
    std::vector<uint32_t> eye_pixels;
    std::vector<uint8_t> water_levels;
    std::vector<Spectrum::PowerView> water_power;
    std::size_t water_rows = 0;
    std::vector<float> spectrum;
};
enum class CapturePhase {
    idle,
    starting,
    recording,
    stopping,
    saved,
    failed
};
struct CaptureStatus {
    CapturePhase phase;
    IqCaptureFormat format;
    std::string file;
    std::string error;
    bool busy() const
    {
        return phase == CapturePhase::starting ||
               phase == CapturePhase::recording ||
               phase == CapturePhase::stopping;
    }
};
class Session {
public:
    static constexpr int both_downmix = 4;
    // Written by UI, consumed on DSP block boundaries.
    std::atomic<int> selection{2};
    std::atomic<int> threshold{-75};
    std::atomic<bool> centered{true};
    std::atomic<bool> tracking{false};
    std::atomic<ReceiveFilter> receive_filter{ReceiveFilter::rrc};
    std::atomic<int> bandwidth{12000};
    std::atomic<int> rf_gain{190};
    std::atomic<int> if_gain{2};
    std::atomic<uint32_t> frequency{0};
    std::atomic<bool> audio_available{false};
    // The GUI is the only writer. One atomic publishes the window and epoch.
    std::atomic<uint64_t> level_request{0};
    std::atomic<uint64_t> fm_request{0};
    void request_fm(std::optional<FmSettings> settings);
    std::atomic<uint64_t> scope_request{0};
    void request_scope(std::optional<FmScopeConfig> config);
    void request_fm_spectrum(std::optional<FmSpectrumConfig> config);
    std::shared_ptr<const FmSpectrumReading> fm_spectrum_snapshot();
    FmSweepSnapshot fm_sweep_snapshot();
    static constexpr uint64_t cohort_enabled = 1u << 11;
    std::atomic<uint64_t> cohort_request{0};
    void request_cohort(CohortSelection selected, bool enabled)
    {
        const auto epoch = (cohort_request.load() >> 12) + 1;
        cohort_request = (epoch << 12) | selected.encode() |
                         (enabled ? cohort_enabled : 0);
    }
    void request_level_analysis(unsigned window)
    {
        level_request = ((level_request.load() >> 16) + 1) << 16 | window;
    }
    void start(InputProfile profile);
    void stop();
    ~Session()
    {
        stop();
    }
    std::shared_ptr<const DisplayFrame> snapshot();
    std::shared_ptr<const RtlGains> tuner_gains();
    std::string state();
    bool start_capture(std::string file, IqCaptureFormat format);
    void stop_capture();
    CaptureStatus capture_status();
    bool running() const
    {
        return active.load();
    }
    int audio_mode() const
    {
        return active_protocol.load() == Protocol::m17 ? 0 : selection.load();
    }
    static int audio_channels(int mode)
    {
        return mode == DMR_VOICE_BOTH || mode == both_downmix ? 2 : 1;
    }
    // Count and return value are frames; stereo frames are interleaved.
    std::size_t
    take_audio(int16_t* buffer, std::size_t count, int channels = 1);
    void clear_audio();

private:
    void run(const InputProfile&);
    bool receive(const InputProfile&, RtlInput*, std::ifstream&);
    void open_capture(const RtlSettings&, int bandwidth, const RtlGainLevels&,
                      Protocol);
    void write_capture(IqCaptureFormat, const void* data, std::size_t bytes);
    void finish_capture();
    void fail_capture(const std::exception&);
    std::thread worker;
    std::atomic<bool> stopping{false};
    std::atomic<bool> active{false};
    std::atomic<Protocol> active_protocol{Protocol::dmr};
    std::mutex mx;
    std::optional<FmScopeConfig> scope_config;
    std::optional<FmSpectrumConfig> fm_spectrum_config;
    std::atomic<uint64_t> fm_spectrum_request{0};
    uint64_t fm_spectrum_display_request = 0;
    uint64_t fm_spectrum_display_input = 0;
    std::shared_ptr<const FmSpectrumReading> fm_spectrum_display;
    std::shared_ptr<const FmSweepSource> fm_spectrum_source;
    std::deque<int16_t> audio;
    int queued_slot = 2;
    std::shared_ptr<const DisplayFrame> frame;
    std::shared_ptr<const RtlGains> gains;
    std::string message = "Ready";
    std::atomic<CapturePhase> capture_phase{CapturePhase::idle};
    IqCaptureFormat capture_format = IqCaptureFormat::raw;
    std::string capture_path;
    std::string capture_error;
    std::unique_ptr<IqCapture> capture; // Receiver thread only.
};
}
