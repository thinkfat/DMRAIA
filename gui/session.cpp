#include "session.hpp"
#include "m17_audio.hpp"

#include "analyzer.hpp"
#include "dsp_stage.hpp"
#include "raw_frontend.hpp"
#include "thread_name.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <fstream>
#include <functional>

namespace dmr {
namespace {
constexpr double measurement_time_constant_s = 2.;
constexpr uint64_t measurement_interval = Spectrum::rate / 4;
constexpr uint64_t fm_enabled = uint64_t{1} << 40;
constexpr uint64_t fm_wide = uint64_t{1} << 41;
constexpr unsigned fm_epoch_shift = 42;

FmSettings unpack_fm(uint64_t request)
{
    return {request & fm_wide ? FmPath::wide : FmPath::narrow,
            int(request & 0xffff), int((request >> 16) & 0xffff),
            int((request >> 32) & 0xff) - 140};
}

double measurement_weight(uint64_t samples)
{
    return -std::expm1(-double(samples) /
                       (Spectrum::rate * measurement_time_constant_s));
}

void smooth_signal(std::optional<double>& average, double value, double weight)
{
    if (std::isfinite(value) && value > -990) {
        const double previous = average.value_or(value);
        average = previous + weight * (value - previous);
    }
}

void smooth_spectrum(SpectrumReadings& average,
                     const Spectrum& spectrum,
                     double weight)
{
    const auto smooth = [weight](double& previous, double value) {
        if (std::isfinite(value)) {
            previous = std::isfinite(previous)
                           ? previous + weight * (value - previous)
                           : value;
        }
    };
    smooth(average.channel_dbfs, spectrum.channel_dbfs);
    if (!spectrum.metrics) {
        return;
    }
    if (!average.bands) {
        average.bands = spectrum.metrics;
        return;
    }
    auto& bands = *average.bands;
    const auto& next = *spectrum.metrics;
    if (std::isfinite(next.obw())) {
        smooth(bands.obw_lower_hz, next.obw_lower_hz);
        smooth(bands.obw_upper_hz, next.obw_upper_hz);
    } else {
        bands.obw_lower_hz = next.obw_lower_hz;
        bands.obw_upper_hz = next.obw_upper_hz;
    }
    smooth(bands.lower_acp, next.lower_acp);
    smooth(bands.upper_acp, next.upper_acp);
    smooth(bands.out_of_channel, next.out_of_channel);
    bands.floor_limited = next.floor_limited;
}

void smooth_fit(ModulationReading& average,
                const ModulationReading& fit,
                double weight)
{
    if (!average.symbols) {
        average = fit;
        return;
    }
    average.symbols = fit.symbols;
    average.offset += weight * (fit.offset - average.offset);
    average.inner += weight * (fit.inner - average.inner);
    average.rms += weight * (fit.rms - average.rms);
    average.relative = average.rms / average.inner;
    if (fit.tones) {
        if (!average.tones) {
            average.tones = fit.tones;
            return;
        }
        for (std::size_t i = 0; i < fit.tones->hz.size(); ++i) {
            auto& hz = average.tones->hz[i];
            hz += weight * (fit.tones->hz[i] - hz);
        }
    }
}

struct PlotJob {
    std::shared_ptr<DisplayFrame> frame;
    Modulation modulation;
    bool center;
    int deviation_hz;
    std::vector<Spectrum::Row> waterfall;
    std::vector<CohortTrace> cohort_traces;
    std::shared_ptr<const FmTrace> scope_trace;
};

void color_eye(const std::vector<unsigned>& density, std::vector<uint32_t>& pixels)
{
    unsigned peak = *std::max_element(density.begin(), density.end());
    std::vector<uint32_t> colors(peak + 1, 0xff0c1320u);
    double scale = std::log1p(std::max(1u, peak));
    for (unsigned n = 1; n <= peak; ++n) {
        double t = std::log1p(n) / scale;
        double b = std::min(1., 1.55 * std::pow(t, 1.4));
        double w = std::max(0., 2 * t - 1);
        colors[n] = 0xff000000u | (uint32_t(24 + 190 * w) << 16) |
                    (uint32_t(62 + 150 * b + 30 * w) << 8) |
                    uint32_t(108 + 128 * b - 60 * w);
    }
    pixels.resize(density.size());
    std::transform(
        density.begin(), density.end(), pixels.begin(), [&](unsigned n) {
            return colors[n];
        });
}

void prepare(PlotJob& job)
{
    auto& f = *job.frame;
    f.water_rows = job.waterfall.size();
    f.water_levels.reserve(f.water_rows * Spectrum::width);
    for (const auto& row : job.waterfall) {
        f.water_levels.insert(f.water_levels.end(), row.begin(), row.end());
    }
    f.plot_center_hz = job.center ? f.modulation.display_center : 0.;
    f.histogram = job.modulation.histogram(job.center, job.deviation_hz);
    color_eye(job.modulation.eye_density(job.center, job.deviation_hz), f.eye_pixels);
    if (!job.cohort_traces.empty()) {
        color_eye(cohort_eye_density(job.cohort_traces, f.plot_center_hz,
                                     job.deviation_hz), f.cohort_eye_pixels);
    }
}

void publish_cohort(PlotJob& job, uint64_t request, const CohortAnalysis* cohort)
{
    auto& frame = *job.frame;
    frame.cohort_request = request;
    if (cohort) {
        const auto center = job.center ? frame.modulation.display_center : 0.;
        frame.cohort = cohort->reading(center, job.deviation_hz);
        job.cohort_traces = cohort->eye();
    }
}

// Single-slot mailbox. Drain the final snapshot before announcing EOF or restarting.
class PlotWorker {
    std::function<void(std::shared_ptr<DisplayFrame>)> deliver;
    std::mutex mutex;
    std::condition_variable ready;
    std::unique_ptr<PlotJob> pending;
    bool closing = false;
    std::exception_ptr failure;
    std::thread thread;
    void loop()
    {
        name_current_thread("dmr-plots");
        std::shared_ptr<const FmScopeView> scope;
        try {
            for (;;) {
                std::unique_ptr<PlotJob> job;
                {
                    std::unique_lock<std::mutex> lock(mutex);
                    ready.wait(lock, [&] {
                        return pending || closing;
                    });
                    if (!pending) {
                        return;
                    }
                    job.swap(pending);
                }
                prepare(*job);
                if (!job->scope_trace) {
                    scope.reset();
                } else if (!scope || scope->trace != job->scope_trace) {
                    scope = prepare_fm_scope(std::move(job->scope_trace));
                }
                job->frame->scope = scope;
                deliver(std::move(job->frame));
            }
        } catch (...) {
            std::lock_guard<std::mutex> lock(mutex);
            failure = std::current_exception();
        }
    }

public:
    explicit PlotWorker(decltype(deliver) callback)
        : deliver(std::move(callback)),
          thread([this] {
              loop();
          })
    {
    }
    void submit(std::unique_ptr<PlotJob> job)
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (failure) {
                std::rethrow_exception(failure);
            }
            job.swap(pending);
        }
        ready.notify_one();
    }
    void finish()
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            closing = true;
        }
        ready.notify_one();
        if (thread.joinable()) {
            thread.join();
        }
    }
    void check() const
    {
        if (failure) {
            std::rethrow_exception(failure);
        }
    } // after join
    ~PlotWorker()
    {
        finish();
    }
};
}
void Session::request_scope(std::optional<FmScopeConfig> config)
{
    std::lock_guard<std::mutex> lock(mx);
    scope_config = config;
    ++scope_request;
}

void Session::request_fm_spectrum(std::optional<FmSpectrumConfig> config)
{
    std::lock_guard<std::mutex> lock(mx);
    fm_spectrum_config = config;
    ++fm_spectrum_request;
    fm_spectrum_display.reset();
    fm_spectrum_source.reset();
}

std::shared_ptr<const FmSpectrumReading> Session::fm_spectrum_snapshot()
{
    return fm_sweep_snapshot().reading;
}

FmSweepSnapshot Session::fm_sweep_snapshot()
{
    std::lock_guard<std::mutex> lock(mx);
    if (fm_spectrum_display_input == fm_request.load() &&
        fm_spectrum_display_request == fm_spectrum_request.load()) {
        return {fm_spectrum_display, fm_spectrum_source};
    }
    return {};
}

void Session::request_fm(std::optional<FmSettings> settings)
{
    const auto epoch = (fm_request.load() >> fm_epoch_shift) + 1;
    uint64_t request = epoch << fm_epoch_shift;
    if (settings) {
        request |= fm_enabled | uint64_t(settings->peak_hz) |
                   (uint64_t(settings->modulation_hz) << 16) |
                   (uint64_t(settings->gate_dbfs + 140) << 32);
        if (settings->path == FmPath::wide) {
            request |= fm_wide;
        }
    }
    fm_request = request;
}

void Session::start(InputProfile p)
{
    stop();
    {
        std::lock_guard<std::mutex> l(mx);
        audio.clear();
        frame.reset();
        fm_spectrum_display.reset();
        fm_spectrum_source.reset();
        gains.reset();
        message = "Starting reception";
    }
    bandwidth = p.bandwidth;
    receive_filter = p.receive_filter;
    rf_gain = p.rtl.gain_tenths;
    if_gain = p.rtl.if_db.value_or(2);
    frequency = p.rtl.channel;
    active_protocol = p.protocol;
    audio_available = false;
    stopping = false;
    active = true;
    worker = std::thread([this, p = std::move(p)] {
        std::string result;
        try {
            run(p);
            result = stopping ? "Stopped" : "End of file";
        } catch (const std::exception& e) {
            result = e.what();
        }
        {
            std::lock_guard<std::mutex> l(mx);
            stopping = true;
        }
        finish_capture();
        {
            std::lock_guard<std::mutex> l(mx);
            message = result;
        }
        active = false;
    });
}
void Session::stop()
{
    stopping = true;
    if (worker.joinable()) {
        worker.join();
    }
}
std::shared_ptr<const DisplayFrame> Session::snapshot()
{
    std::lock_guard<std::mutex> l(mx);
    return frame;
}
std::shared_ptr<const RtlGains> Session::tuner_gains()
{
    std::lock_guard<std::mutex> l(mx);
    return gains;
}
std::string Session::state()
{
    std::lock_guard<std::mutex> l(mx);
    return message;
}
bool Session::start_capture(std::string file, IqCaptureFormat format)
{
    std::lock_guard<std::mutex> l(mx);
    const auto phase = capture_phase.load();
    if (file.empty() || !active || stopping || !gains ||
        phase == CapturePhase::starting || phase == CapturePhase::recording ||
        phase == CapturePhase::stopping) {
        return false;
    }
    capture_path = std::move(file);
    capture_format = format;
    capture_error.clear();
    capture_phase = CapturePhase::starting;
    return true;
}
void Session::stop_capture()
{
    std::lock_guard<std::mutex> l(mx);
    if (capture_phase == CapturePhase::starting ||
        capture_phase == CapturePhase::recording) {
        capture_phase = CapturePhase::stopping;
    }
}
CaptureStatus Session::capture_status()
{
    std::lock_guard<std::mutex> l(mx);
    return {capture_phase.load(), capture_format, capture_path, capture_error};
}
void Session::open_capture(const RtlSettings& rtl,
                           int bandwidth,
                           const RtlGainLevels& gain,
                           Protocol protocol)
{
    const auto request = capture_status();
    if (request.phase != CapturePhase::starting) {
        return;
    }
    try {
        capture = std::make_unique<IqCapture>(request.file, request.format);
        capture->describe(rtl, bandwidth, gain, protocol);
        std::lock_guard<std::mutex> l(mx);
        if (capture_phase == CapturePhase::starting) {
            capture_phase = CapturePhase::recording;
        }
    } catch (const std::exception& e) {
        fail_capture(e);
    }
}
void Session::write_capture(IqCaptureFormat format,
                            const void* data,
                            std::size_t bytes)
{
    if (!capture || capture->format() != format ||
        capture_phase != CapturePhase::recording) {
        return;
    }
    try {
        capture->write(data, bytes);
    } catch (const std::exception& e) {
        fail_capture(e);
    }
}
void Session::finish_capture()
{
    const auto phase = capture_phase.load();
    if (!capture && phase != CapturePhase::starting &&
        phase != CapturePhase::stopping) {
        return;
    }
    try {
        const bool saved = capture && capture->has_samples();
        if (saved) {
            capture->close();
            capture->keep();
        }
        capture.reset();
        std::lock_guard<std::mutex> l(mx);
        capture_phase = saved ? CapturePhase::saved : CapturePhase::idle;
    } catch (const std::exception& e) {
        fail_capture(e);
    }
}
void Session::fail_capture(const std::exception& e)
{
    capture.reset();
    std::lock_guard<std::mutex> l(mx);
    capture_error = e.what();
    capture_phase = CapturePhase::failed;
}
void Session::clear_audio()
{
    std::lock_guard<std::mutex> l(mx);
    audio.clear();
}
std::size_t Session::take_audio(int16_t* dst, std::size_t n, int channels)
{
    std::lock_guard<std::mutex> l(mx);
    if (queued_slot != audio_mode() || channels != audio_channels(queued_slot)) {
        return 0;
    }
    n = std::min(n, audio.size() / channels);
    std::copy_n(audio.begin(), n * channels, dst);
    audio.erase(audio.begin(), audio.begin() + n * channels);
    return n;
}
void Session::run(const InputProfile& p)
{
    name_current_thread("dmr-rf");
    const bool raw = p.raw_iq();
    if (p.rate == 48000 && (p.protocol != Protocol::m17 || p.cu8)) {
        throw std::runtime_error("48 kS/s Channel IQ requires M17 and CF32");
    }
    std::ifstream file;
    std::unique_ptr<RtlInput> rtl;
    InputProfile current = p;
    if (p.live) {
        if (!raw || !p.cu8 || p.rtl.rate != p.rate) {
            throw std::runtime_error("Invalid RTL-SDR profile");
        }
        auto initial = p.rtl;
        initial.exact_if_gain = true;
        rtl = std::make_unique<RtlInput>(initial);
        auto available = std::make_shared<RtlGains>(rtl->gains());
        current.rtl.gain_tenths = available->applied_rf_tenths;
        int requested = p.rtl.gain_tenths;
        rf_gain.compare_exchange_strong(requested, current.rtl.gain_tenths);
        std::lock_guard<std::mutex> lock(mx);
        gains = std::move(available);
    } else {
        file.open(p.file, std::ios::binary);
        if (!file) {
            throw std::runtime_error("Could not open IQ file");
        }
        if (p.replay_start_pair) {
            const auto stride = p.cu8 ? 2 : 8;
            file.seekg(std::streamoff(p.replay_start_pair * stride));
            if (!file) {
                throw std::runtime_error("Could not seek IQ file");
            }
        }
    }
    while (receive(current, rtl.get(), file) && !stopping) {
        current.rtl.channel = frequency.load();
        current.bandwidth = bandwidth.load();
        current.rtl.gain_tenths = rf_gain.load();
        rtl->set_gain(current.rtl.gain_tenths);
        int db = if_gain.load();
        current.rtl.if_db = db >= 3 ? std::optional<int>(db) : std::nullopt;
        if (rtl->has_if_gain()) {
            rtl->set_if_gain(current.rtl.if_db);
        }
        rtl->retune(current.rtl.channel, current.rtl.offset);
        std::lock_guard<std::mutex> lock(mx);
        audio.clear();
        frame.reset();
    }
}
bool Session::receive(const InputProfile& p, RtlInput* rtl, std::ifstream& file)
{
    const bool raw = p.raw_iq();
    std::optional<RawFrontend> rf;
    if (raw) {
        rf.emplace(p.rate, p.rtl.offset, p.bandwidth);
    }
    std::optional<M17Receiver> m17;
    std::optional<M17Audio> m17_audio;
    std::unique_ptr<void, decltype(&dmr_voice_destroy)> voice(
        nullptr, dmr_voice_destroy);
    if (p.protocol == Protocol::m17) {
        m17.emplace();
        m17_audio.emplace();
    } else {
        voice.reset(dmr_voice_create(1));
        if (!voice) {
            throw std::bad_alloc();
        }
    }
    const bool has_audio = m17_audio ? bool(*m17_audio)
                                    : dmr_voice_has_audio(voice.get());
    audio_available = has_audio;
    struct IqBlock {
        std::vector<float> channel;
        std::vector<float> wide;
        int threshold;
        bool final;
        bool reset_spectrum;
        std::optional<double> power_offset;
        bool reset_level_window;
        int applied_bandwidth;
        uint64_t first_iq_pair;
        RtlGainLevels source_gain;
    };
    struct SymbolInput {
        std::vector<float> hz;
        std::vector<float> power;
        std::unique_ptr<PlotJob> display;
        int threshold;
        bool reset_timing;
        bool reset_level_window;
        bool final;
        uint64_t cohort_request;
    };
    struct VoiceInput {
        std::vector<float> hz;
        std::unique_ptr<PlotJob> display;
        bool reset_timing;
        std::vector<SymbolObservation> observations;
        uint64_t cohort_request;
        bool reset_cohort;
        bool final;
    };
    auto start = std::chrono::steady_clock::now();
    PlotWorker plots([this](std::shared_ptr<DisplayFrame> f) {
        std::shared_ptr<const DisplayFrame> next = std::move(f);
        std::lock_guard<std::mutex> lock(mx);
        frame.swap(next);
    });
    SlotState slots;
    std::array<int16_t, 2 * 685> pcm{};
    int previous_slot = -1;
    std::optional<double> displayed_voice_ber;
    uint64_t voice_ber_updated = 0;
    uint64_t voice_samples = 0;
    uint64_t voice_cohort_request = 0;
    std::optional<DmrHistory> cohort_slots;
    std::optional<CohortAnalysis> voice_cohort;
    DspStage<VoiceInput> decoder("dmr-voice", [&](VoiceInput in) {
        if (in.cohort_request != voice_cohort_request || in.reset_cohort) {
            voice_cohort_request = in.cohort_request;
            if (voice_cohort_request & cohort_enabled) {
                voice_cohort.emplace(p.protocol, CohortSelection::decode(in.cohort_request),
                                     p.scale.eye_traces, voice_samples);
                cohort_slots.emplace();
            } else {
                voice_cohort.reset();
                cohort_slots.reset();
            }
        }
        if (in.reset_timing) {
            dmr_voice_resync(voice.get());
            slots = SlotState{};
            displayed_voice_ber.reset();
            clear_audio();
        }
        int slot = selection;
        if (slot != previous_slot) {
            dmr_voice_select(voice.get(),
                             slot == both_downmix ? DMR_VOICE_BOTH : slot);
            previous_slot = slot;
        }
        if (!in.hz.empty()) {
            int n = dmr_voice_process(voice.get(),
                                      in.hz.data(),
                                      int(in.hz.size()),
                                      has_audio ? pcm.data() : nullptr);
            int events;
            auto batch = dmr_voice_events(voice.get(), &events);
            for (int i = 0; i < events; ++i) {
                slots.observe(batch[i]);
            }
            if (voice_cohort) {
                voice_cohort->samples(in.hz.data(), in.hz.size());
                cohort_slots->consume(in.observations, batch, events,
                                      voice_samples + in.hz.size(),
                    [&](const SymbolObservation& symbol) { voice_cohort->observe(symbol); });
            }
            std::lock_guard<std::mutex> lock(mx);
            if (n && slot == selection) {
                const int channels = audio_channels(slot);
                if (slot != queued_slot) {
                    audio.clear();
                }
                queued_slot = slot;
                audio.insert(
                    audio.end(), pcm.begin(), pcm.begin() + n * channels);
                while (audio.size() > std::size_t(2048 * channels)) {
                    audio.pop_front();
                }
            }
        }
        voice_samples += in.hz.size();
        if (voice_cohort && in.final) {
            cohort_slots->finish(
                [&](const SymbolObservation& symbol) { voice_cohort->observe(symbol); });
        }
        if (in.display) {
            publish_cohort(*in.display, in.cohort_request,
                           voice_cohort ? &*voice_cohort : nullptr);
            auto& frame = *in.display->frame;
            if (!displayed_voice_ber ||
                frame.samples - voice_ber_updated >= measurement_interval) {
                double ratio;
                if (dmr_voice_ber(voice.get(), &ratio)) {
                    displayed_voice_ber = ratio;
                    voice_ber_updated = frame.samples;
                }
            }
            frame.measurements.voice_ber = displayed_voice_ber;
            frame.bursts = dmr_voice_bursts(voice.get());
            frame.lanes = slots.snapshot(frame.samples);
            plots.submit(std::move(in.display));
        }
    });

    // Moving average of the last 64 accepted level fits (one hop = 64 symbols).
    struct FitSample {
        double offset{};
        double inner{};
        std::optional<ToneLevels> tones;
    };
    std::array<FitSample, 64> history{};
    double offset_sum = 0;
    double inner_sum = 0;
    ToneLevels tone_sum;
    std::size_t fit_count = 0;
    std::size_t fit_pos = 0;
    std::size_t tone_count = 0;
    Analyzer timing;
    Output out;
    M17Samples m17_samples;
    std::vector<M17LinkSetup> m17_events;
    std::vector<M17VoiceFrame> m17_voice;
    Modulation modulation(p.scale.eye_traces);
    LevelAnalysis level_analysis;
    uint64_t level_request_seen = 0;
    std::optional<int> previous_threshold;
    bool previous_track = false;
    bool previous_measuring = false;
    uint64_t elapsed_start = 0;
    uint64_t elapsed_samples = 0;
    uint64_t previous_snapshot = 0;
    uint64_t panel_updated = 0;
    MeasurementReadings averages;
    MeasurementReadings displayed;
    uint64_t symbol_samples = 0;
    uint64_t timing_base = 0;
    uint64_t m17_cohort_request = 0;
    std::optional<CohortAnalysis> m17_cohort;
    std::vector<SymbolObservation> m17_observations;
    // Each accepted fit adds one hop of 64 symbols at ten samples per symbol.
    const double fit_weight = measurement_weight(64 * 10);
    DspStage<SymbolInput> symbols("dmr-timing", [&](SymbolInput in) {
        const auto cohort = in.cohort_request;
        const bool cohort_active = cohort & cohort_enabled;
        const bool track = tracking;
        const bool reset_cohort = in.reset_timing || in.reset_level_window ||
            (previous_threshold && in.threshold != previous_threshold) ||
            (!m17 && track != previous_track);
        if (m17 && (cohort != m17_cohort_request || reset_cohort)) {
            m17_cohort_request = cohort;
            if (cohort_active) {
                m17_cohort.emplace(p.protocol, CohortSelection::decode(cohort),
                                   p.scale.eye_traces, symbol_samples);
            } else {
                m17_cohort.reset();
            }
        }
        std::vector<SymbolObservation> dmr_observations;
        const auto request = level_request.load();
        if (request != level_request_seen) {
            level_analysis.configure(request & 0xffff);
            level_request_seen = request;
        } else if (in.reset_timing || in.reset_level_window ||
                   (previous_threshold && in.threshold != previous_threshold)) {
            level_analysis.reset();
        }
        if (in.reset_timing) {
            timing_base = symbol_samples;
            if (m17) {
                m17.emplace();
                clear_audio();
            } else {
                timing = Analyzer{};
            }
            modulation = Modulation(p.scale.eye_traces);
            history = {};
            offset_sum = 0;
            inner_sum = 0;
            tone_sum = {};
            fit_count = 0;
            fit_pos = 0;
            tone_count = 0;
            previous_threshold.reset();
            previous_track = false;
            previous_measuring = false;
            elapsed_samples = 0;
            panel_updated = 0;
            averages = {};
            displayed = {};
        }
        if (in.threshold != previous_threshold) {
            if (!m17) {
                timing.set_threshold(in.threshold);
            }
            previous_threshold = in.threshold;
        }
        if (!m17 && track != previous_track) {
            timing.set_tracking(track, out);
            previous_track = track;
        }
        if (!in.hz.empty()) {
            if (m17) {
                m17->process(in.hz.data(), in.power.data(), in.hz.size(),
                             m17_events, &m17_samples, in.threshold,
                             has_audio ? &m17_voice : nullptr,
                             m17_cohort ? &m17_observations : nullptr);
                if (m17_cohort) {
                    m17_cohort->samples(in.hz.data(), in.hz.size());
                    for (auto& symbol : m17_observations) {
                        symbol.sample_index += timing_base;
                        m17_cohort->observe(symbol);
                    }
                }
                for (const auto& voice_frame : m17_voice) {
                    const auto decoded = m17_audio->decode(voice_frame);
                    std::lock_guard<std::mutex> lock(mx);
                    queued_slot = audio_mode();
                    audio.insert(audio.end(), decoded.begin(), decoded.end());
                    while (audio.size() > 2048) {
                        audio.pop_front();
                    }
                }
            } else {
                timing.process(in.hz.data(), in.power.data(), in.hz.size(), out,
                               cohort_active ? &dmr_observations : nullptr);
                for (auto& symbol : dmr_observations) {
                    symbol.sample_index += timing_base;
                }
            }
            if (request & 0xffff) {
                level_analysis.consume(
                    m17 ? m17_samples.symbols : out.symbols,
                    m17 ? m17_samples.symbol_breaks : out.symbol_breaks,
                    [](const LevelWindow&) {});
            }
            for (float symbol : m17 ? m17_samples.symbols : out.symbols) {
                if (!modulation.symbol(symbol)) {
                    continue;
                }
                const auto& fit = modulation.reading();
                if (!fit.valid) {
                    continue;
                }
                smooth_fit(averages.modulation, fit, fit_weight);
                auto& old = history[fit_pos];
                offset_sum += fit.offset - old.offset;
                inner_sum += fit.inner - old.inner;
                if (old.tones) {
                    for (std::size_t i = 0; i < tone_sum.hz.size(); ++i) {
                        tone_sum.hz[i] -= old.tones->hz[i];
                    }
                    --tone_count;
                }
                if (fit.tones) {
                    for (std::size_t i = 0; i < tone_sum.hz.size(); ++i) {
                        tone_sum.hz[i] += fit.tones->hz[i];
                    }
                    ++tone_count;
                }
                old = {fit.offset, fit.inner, fit.tones};
                fit_pos = (fit_pos + 1) % history.size();
                fit_count = std::min(fit_count + 1, history.size());
            }
            for (const auto& e : m17 ? m17_samples.eyes : out.eyes) {
                modulation.eye(e);
            }
        }
        symbol_samples += in.hz.size();
        if (in.display) {
            auto& f = *in.display->frame;
            f.level_window = level_analysis.reading();
            f.level_request = request;
            std::optional<double> correlation;
            std::optional<double> snr;
            std::optional<double> sync_ber;
            if (m17) {
                const auto& status = m17->status();
                f.m17 = status;
                f.measuring = f.locked = status.locked;
                correlation = status.correlation;
                if (status.sync_bits) {
                    sync_ber = double(status.sync_errors) / status.sync_bits;
                }
            } else {
                const auto status = timing.status();
                f.measuring = std::get<bool>(status.at("stream_valid"));
                f.locked = std::get<bool>(status.at("locked"));
                f.pattern = std::get<std::string>(status.at("sync_pattern"));
                correlation = std::get<double>(status.at("sync_correlation"));
                snr = std::get<double>(status.at("channel_snr_db"));
                if (f.measuring) {
                    sync_ber = timing.sync_ber();
                }
            }
            f.modulation = modulation.reading();
            if (f.measuring) {
                if (!previous_measuring) {
                    elapsed_start = f.samples;
                }
                elapsed_samples = f.samples - elapsed_start;
                const auto weight = measurement_weight(
                    previous_measuring ? f.samples - previous_snapshot
                                       : in.hz.size());
                if (snr) {
                    smooth_signal(averages.snr, *snr, weight);
                }
                if (correlation) {
                    smooth_signal(averages.correlation, *correlation, weight);
                }
                const bool update_panel =
                    f.samples - panel_updated >= measurement_interval;
                if (update_panel || !displayed.snr) {
                    displayed.snr = averages.snr;
                }
                if (update_panel || !displayed.correlation) {
                    displayed.correlation = averages.correlation;
                }
                if (update_panel || !displayed.sync_ber) {
                    displayed.sync_ber = sync_ber;
                }
                if (f.modulation.valid &&
                    (update_panel || !displayed.modulation.symbols)) {
                    displayed.modulation = averages.modulation;
                }
                if (update_panel) {
                    panel_updated = f.samples;
                }
            }
            previous_snapshot = f.samples;
            previous_measuring = f.measuring;
            f.elapsed_samples = elapsed_samples;
            f.measurements = displayed;
            if (m17) {
                f.measurements.sync_ber = sync_ber;
                if (!f.measurements.correlation) {
                    f.measurements.correlation = correlation;
                }
                f.modulation.valid &= f.measuring;
                // A short M17 transmission can entirely fit between updates.
                if (averages.modulation.symbols && !f.measuring) {
                    f.measurements.modulation = averages.modulation;
                }
            }
            f.measurements.modulation.valid = f.modulation.valid;
            if (fit_count) {
                f.modulation.offset = offset_sum / fit_count;
                f.modulation.inner = inner_sum / fit_count;
            }
            if (tone_count) {
                f.modulation.tones = tone_sum;
                for (auto& hz : f.modulation.tones->hz) {
                    hz /= tone_count;
                }
            }
            in.display->modulation = modulation;
        }
        if (m17) {
            if (in.display) {
                publish_cohort(*in.display, cohort, m17_cohort ? &*m17_cohort : nullptr);
                plots.submit(std::move(in.display));
            }
        } else {
            decoder.push({std::move(in.hz), std::move(in.display), in.reset_timing,
                          std::move(dmr_observations), cohort, reset_cohort, in.final});
        }
    });

    struct FmSpectrumBlock {
        std::shared_ptr<const FmSweepSource> source;
        std::vector<FmSample> samples;
        uint64_t first = 0;
        uint64_t request = 0;
        uint64_t input_request = 0;
        bool reset = false;
    };
    std::optional<FmSpectrumAnalyzer> fm_analyzer;
    std::shared_ptr<const FmSweepSource> fft_source;
    std::optional<DspStage<FmSpectrumBlock>> fm_fft;
    const auto analyze_fm = [&](FmSpectrumBlock block) {
        if (block.request != fm_spectrum_request.load() ||
            block.input_request != fm_request.load()) {
            return;
        }
        if (block.reset) {
            fm_analyzer.reset();
            fft_source = std::move(block.source);
            if (fft_source) {
                fm_analyzer.emplace(fft_source->fft, fft_source->fm, fft_source->bandwidth);
            }
        }
        bool changed = block.reset;
        if (fm_analyzer) {
            for (std::size_t i = 0; i < block.samples.size(); ++i) {
                changed |= fm_analyzer->push(block.samples[i], block.first + i);
            }
        }
        if (!changed) {
            return;
        }
        const auto* reading = fm_analyzer ? fm_analyzer->reading() : nullptr;
        auto next = reading ? std::make_shared<const FmSpectrumReading>(*reading) : nullptr;
        std::lock_guard<std::mutex> lock(mx);
        if (block.request == fm_spectrum_request.load() &&
            block.input_request == fm_request.load()) {
            fm_spectrum_display = std::move(next);
            fm_spectrum_source = fft_source;
            fm_spectrum_display_request = block.request;
            fm_spectrum_display_input = block.input_request;
        }
    };
    uint64_t fm_spectrum_seen = 0;
    std::optional<FmSpectrumConfig> fm_fft_config;
    auto filter = receive_filter.load();
    const auto channel_rate = p.rate == 48000 ? 48000 : 64000;
    ChannelFrontend frontend(filter, channel_rate);
    uint64_t fm_seen = 0;
    std::optional<FmBranch> fm;
    uint64_t scope_seen = 0;
    std::optional<FmScope> scope;
    ChannelBlock block;
    Spectrum spec(raw, -75, p.scale.noise_floor, true, p.scale.spectrum);
    IQResampler rc;
    IQResampler rw;
    std::vector<IQ> c48;
    std::vector<IQ> w48;
    const uint64_t update_interval =
        uint64_t(p.scale.update_interval_ms) * Spectrum::rate / 1000;
    uint64_t samples = 0;
    uint64_t published = 0;
    uint64_t spectrum_readings_updated = 0;
    std::optional<SpectrumReadings> spectrum_average;
    std::optional<SpectrumReadings> spectrum_displayed;
    DspStage<IqBlock> channel("dmr-channel", [&](IqBlock in) {
        const std::size_t count = in.channel.size() / 2;
        if (in.reset_spectrum) {
            spec =
                Spectrum(raw, -75, p.scale.noise_floor, true, p.scale.spectrum);
            rc = IQResampler{};
            rw = IQResampler{};
            spectrum_average.reset();
            spectrum_displayed.reset();
        }
        spec.set_threshold(in.threshold);
        if (p.rate == 48000) {
            c48.resize(count);
            for (std::size_t i = 0; i < count; ++i) {
                c48[i] = {in.channel[2 * i], in.channel[2 * i + 1]};
            }
        } else {
            rc.process(in.channel.data(), count, c48);
        }
        if (raw) {
            rw.process(in.wide.data(), count, w48);
        }
        const auto previous_readings = spec.active / 2;
        spec.process(raw ? w48.data() : c48.data(), c48.data(), c48.size());
        const auto cohort = cohort_request.load();
        const auto next_filter = receive_filter.load();
        const bool timing_changed = count && next_filter != filter;
        if (timing_changed) {
            filter = next_filter;
            frontend.set_receive_filter(filter);
        }
        const auto request = fm_request.load();
        const bool fm_changed = request != fm_seen || in.reset_level_window;
        if (fm_changed) {
            fm_seen = request;
            const auto settings = unpack_fm(request);
            if ((request & fm_enabled) && (settings.path == FmPath::narrow || raw)) {
                const auto ddc = raw ? std::optional<int>(in.applied_bandwidth)
                                     : p.recorded_fm_bandwidth;
                fm.emplace(settings, channel_rate, fm_bandwidth(settings.path, channel_rate, ddc));
            } else {
                fm.reset();
            }
        }
        if (scope_request.load() != scope_seen || fm_changed) {
            std::optional<FmScopeConfig> requested;
            {
                std::lock_guard<std::mutex> lock(mx);
                scope_seen = scope_request.load();
                requested = scope_config;
            }
            if (fm && requested) {
                fm->measurement.discard();
                scope.emplace(*requested);
            } else {
                scope.reset();
            }
        }
        const bool fm_fft_reset = fm_changed ||
                                  fm_spectrum_request.load() != fm_spectrum_seen;
        if (fm_fft_reset) {
            std::lock_guard<std::mutex> lock(mx);
            fm_spectrum_seen = fm_spectrum_request.load();
            fm_fft_config = fm ? fm_spectrum_config : std::nullopt;
            if (fm_fft_config) {
                fm->measurement.discard();
            }
        }
        if (fm_fft_config && !fm_fft) {
            fm_fft.emplace("dmr-fm-fft", analyze_fm);
        }
        FmSpectrumBlock fft_input;
        fft_input.request = fm_spectrum_seen;
        fft_input.input_request = request;
        fft_input.reset = fm_fft_reset;
        if (fm_fft_reset && fm_fft_config) {
            fft_input.source = std::make_shared<FmSweepSource>(FmSweepSource{
                p.live ? "RTL-SDR #" + std::to_string(p.rtl.index) : p.file,
                p.cu8 ? "cu8" : "cf32", p.protocol == Protocol::m17 ? "m17" : "dmr",
                p.rate, in.first_iq_pair, fm->measurement.reading().samples,
                p.live ? std::optional<uint32_t>(p.rtl.channel) : p.recorded_channel_hz,
                raw ? p.rtl.offset : 0, in.source_gain.rf_tenths, in.source_gain.if_db,
                in.power_offset, unpack_fm(request), fm->measurement.reading().bandwidth,
                *fm_fft_config});
        }
        frontend.process(in.channel.data(), count, block, fm ? fm->narrow_power() : nullptr);
        if (fm) {
            const auto input = fm->input(block, in.wide.data(), count);
            fm->measurement.push(input.hz.data(), input.power.data(), input.hz.size());
            if (scope || fm_fft_config) {
                if (fm_fft_config) {
                    fft_input.samples.reserve(input.hz.size());
                }
                fm->measurement.drain([&](const FmSample& sample, uint64_t index) {
                    if (scope) {
                        scope->push(sample, index);
                    }
                    if (fm_fft_config) {
                        if (fft_input.samples.empty()) {
                            fft_input.first = index;
                        }
                        fft_input.samples.push_back(sample);
                    }
                });
            }
        }
        if (fm_fft && (fm_fft_reset || !fft_input.samples.empty())) {
            fm_fft->push(std::move(fft_input));
        }
        samples += block.hz.size();
        const auto new_readings = spec.active / 2 - previous_readings;
        if (new_readings) {
            if (spectrum_average) {
                // A reading covers two active FFT hops at 50% overlap.
                const auto weight =
                    measurement_weight(new_readings * spec.bin_count());
                smooth_spectrum(*spectrum_average, spec, weight);
            } else {
                spectrum_average =
                    SpectrumReadings{spec.channel_dbfs, spec.metrics};
            }
            if (!spectrum_displayed ||
                samples - spectrum_readings_updated >= measurement_interval) {
                spectrum_displayed = spectrum_average;
                spectrum_readings_updated = samples;
            }
        }
        std::unique_ptr<PlotJob> job;
        if (in.final || timing_changed ||
            samples - published >= update_interval) {
            job = std::make_unique<PlotJob>();
            job->frame = std::make_shared<DisplayFrame>();
            job->center = centered;
            job->deviation_hz = p.scale.deviation_hz;
            auto& f = *job->frame;
            f.samples = samples;
            f.fm_request = request;
            f.scope_request = scope_seen;
            if (scope) {
                job->scope_trace = scope->snapshot();
                f.scope_input = unpack_fm(request);
            }
            if (fm) {
                f.fm = fm->measurement.reading();
                fm->measurement.discard();
            }
            f.has_spectrum = spec.last_spectrum_end != 0;
            f.spectrum_readings = spectrum_displayed;
            f.power_calibration_offset_db = in.power_offset;
            f.spectrum = spec.dbfs_hz;
            std::size_t rows = std::min<uint64_t>(spec.rows, spec.history);
            job->waterfall.reserve(rows);
            f.water_power.reserve(rows);
            for (std::size_t i = 0; i < rows; ++i) {
                job->waterfall.push_back(spec.row_by_age(i));
                f.water_power.push_back(spec.power_by_age(i));
            }
            published = samples;
        }
        symbols.push({std::move(block.hz),
                      std::move(block.power),
                      std::move(job),
                      in.threshold,
                      timing_changed,
                      in.reset_level_window,
                      in.final,
                      cohort});
    });
    std::vector<float> iq(8192);
    std::array<unsigned char, 8192> bytes{};
    uint64_t input_pairs = 0;
    {
        std::lock_guard<std::mutex> l(mx);
        message = p.live ? "Live" : "Replay";
    }
    int applied_bw = p.bandwidth;
    int applied_gain = p.rtl.gain_tenths;
    int applied_if = p.rtl.if_db.value_or(2);
    const auto& calibration = p.scale.calibration;
    const auto device = rtl && !p.power_offsets.empty()
                            ? rtl->calibration_device_id()
                            : std::string{};
    auto profile = power_profile_key(device, p.rtl, applied_bw);
    auto resolve_offset = [&] {
        const auto gain = rtl ? rtl->applied_gains() : p.recorded_gain;
        const auto key = power_gain_key(profile, gain);
        const auto point = p.power_offsets.find(key);
        return point != p.power_offsets.end()
                   ? std::optional<double>(point->second)
                   : calibration.offset_for(gain);
    };
    auto power_offset = resolve_offset();
    bool reset_spectrum = false;
    bool reset_level_window = false;
    bool retuning = false;
    while (!stopping) {
        int bw = bandwidth.load();
        int gain = rf_gain.load();
        int db = if_gain.load();
        const bool if_changed = rtl && rtl->has_if_gain() && db != applied_if;
        retuning = rtl && frequency.load() != p.rtl.channel;
        if (rtl && (capture_phase == CapturePhase::stopping ||
                    (capture && (retuning || bw != applied_bw ||
                                 gain != applied_gain || if_changed)))) {
            finish_capture();
        }
        if (retuning) {
            break;
        }
        if (rf && bw != applied_bw) {
            reset_level_window = true;
            rf->set_bandwidth(bw);
            applied_bw = bw;
            profile = power_profile_key(device, p.rtl, applied_bw);
            const auto next = resolve_offset();
            if (next != power_offset) {
                power_offset = next;
                reset_spectrum = true;
            }
        }
        if (rtl && (gain != applied_gain || if_changed)) {
            reset_level_window = true;
            const auto if_db = db >= 3 ? std::optional<int>(db) : std::nullopt;
            const auto first = p.power_offsets.lower_bound(profile);
            const bool calibrated_profile =
                !profile.empty() && first != p.power_offsets.end() &&
                first->first.compare(0, profile.size(), profile) == 0;
            if (calibration.gain_specific() || calibrated_profile) {
                rtl->restart_with_gains(gain, if_db);
                rf.emplace(p.rate, p.rtl.offset, bw);
                reset_spectrum = true;
                power_offset = resolve_offset();
            } else {
                if (gain != applied_gain) {
                    rtl->set_gain(gain);
                }
                if (if_changed) {
                    rtl->set_if_gain(if_db);
                }
            }
            applied_gain = gain;
            applied_if = db;
        }
        std::size_t count;
        if (rtl) {
            if (capture_phase == CapturePhase::starting) {
                open_capture(
                    p.rtl, applied_bw, rtl->applied_gains(), p.protocol);
                if (capture && capture_phase == CapturePhase::recording) {
                    // Discard queued samples from before the recording's gain settings.
                    rtl->restart_with_gains(applied_gain,
                                            applied_if >= 3
                                                ? std::optional<int>(applied_if)
                                                : std::nullopt);
                    rf.emplace(p.rate, p.rtl.offset, applied_bw);
                    reset_spectrum = true;
                    reset_level_window = true;
                }
            }
            count = rtl->read(bytes.data(), bytes.size()) / 2;
            if (!count) {
                continue;
            }
            write_capture(IqCaptureFormat::raw, bytes.data(), count * 2);
        } else {
            int stride = p.cu8 ? 2 : 8;
            file.read(p.cu8 ? reinterpret_cast<char*>(bytes.data())
                            : reinterpret_cast<char*>(iq.data()),
                      std::min(4096, p.rate / 60) * stride);
            if (file.bad() || file.gcount() % stride) {
                throw std::runtime_error("Invalid IQ file");
            }
            count = file.gcount() / stride;
            if (!count) {
                break;
            }
        }
        if (p.cu8) {
            for (std::size_t i = 0; i < count * 2; ++i) {
                iq[i] = (bytes[i] - 127.5f) / 128.f;
            }
        }
        IqBlock input{
            {}, {}, threshold.load(), false, reset_spectrum, power_offset,
            reset_level_window, applied_bw, p.replay_start_pair + input_pairs,
            rtl ? rtl->applied_gains() : p.recorded_gain};
        if (rf) {
            rf->process(iq.data(), count, input.channel, &input.wide);
        } else {
            input.channel.assign(iq.begin(), iq.begin() + 2 * count);
        }
        if (rtl) {
            write_capture(IqCaptureFormat::channel,
                          input.channel.data(),
                          input.channel.size() * sizeof(float));
        }
        channel.push(std::move(input));
        reset_spectrum = false;
        reset_level_window = false;
        input_pairs += count;
        if (!rtl) {
            std::this_thread::sleep_until(
                start +
                std::chrono::microseconds(input_pairs * 1000000 / p.rate));
        }
    }
    if (rtl && !retuning) {
        rtl->stop();
    }
    channel.push(
        {{}, {}, threshold.load(), true, reset_spectrum, power_offset,
         reset_level_window, applied_bw, p.replay_start_pair + input_pairs,
         rtl ? rtl->applied_gains() : p.recorded_gain});
    channel.finish();
    if (fm_fft) {
        fm_fft->finish();
    }
    symbols.finish();
    decoder.finish();
    plots.finish();
    plots.check();
    return retuning;
}
}
