#include "fm_measurement.hpp"
#include "raw_frontend.hpp"

#include <algorithm>
#include <cmath>

namespace dmr {
FmBandwidth fm_bandwidth(FmPath path, int input_rate,
                         std::optional<int> ddc_bandwidth,
                         std::optional<int> supplied_bandwidth)
{
    // At 64 kS/s the FM resampler is within 0.1 dB to approximately 19 kHz.
    FmBandwidth result{{}, {}, input_rate == 64000 ? 18000 : 24000};
    if (ddc_bandwidth) {
        const bool wide = path == FmPath::wide;
        const int cutoff = wide ? RawFrontend::wide_cutoff_hz : *ddc_bandwidth / 2;
        const int transition = wide ? RawFrontend::wide_transition_hz
                                    : RawFrontend::narrow_transition_hz;
        result.iq_bandwidth_hz = 2 * cutoff;
        result.rf_half_range_hz = cutoff - transition / 2;
    } else if (supplied_bandwidth) {
        result.iq_bandwidth_hz = supplied_bandwidth;
        result.rf_half_range_hz = *supplied_bandwidth / 2;
    }
    return result;
}

FmMeasurement::FmMeasurement(FmSettings config, FmBandwidth limits)
    : settings(config),
      bandwidth(limits),
      gate_power(std::pow(10., settings.gate_dbfs / 10.)),
      ring(ring_capacity)
{
}

void FmMeasurement::break_signal()
{
    signal = false;
    settling = settling_samples;
    count = 0;
    latest.reset();
}

void FmMeasurement::reset()
{
    discard();
    break_signal();
}

FmBandwidthCheck check_fm_bandwidth(const FmSettings& settings,
                                    const FmBandwidth& bandwidth,
                                    double mean, double low, double high)
{
    const auto peak = std::max({double(settings.peak_hz), mean - low, high - mean});
    const auto required = std::abs(mean) + peak + settings.modulation_hz;
    const auto rf_limit = bandwidth.rf_half_range_hz.value_or(FmMeasurement::rate / 2);
    return {required, required >= rf_limit ||
                      settings.modulation_hz >= bandwidth.baseband_limit_hz};
}

void FmMeasurement::observe(float hz, std::vector<FmWindow>* windows)
{
    if (!count) {
        mean = m2 = 0;
        low = high = hz;
    } else {
        low = std::min(low, double(hz));
        high = std::max(high, double(hz));
    }
    ++count;
    const auto delta = hz - mean;
    mean += delta / count;
    m2 += delta * (hz - mean);
    if (count != window_samples) {
        return;
    }
    const auto check = check_fm_bandwidth(settings, bandwidth, mean, low, high);
    latest = FmWindow{next + 1 - count, next + 1, segment, check.required_half_range_hz,
                       check.limited, std::nullopt, std::nullopt};
    if (!check.limited) {
        latest->mean_hz = mean;
        latest->rms_hz = std::sqrt(std::max(0., m2) / count);
    }
    if (windows) {
        windows->push_back(*latest);
    }
    count = 0;
}

void FmMeasurement::push(const float* hz, const float* power, std::size_t size,
                         std::vector<FmWindow>* windows)
{
    if (windows) {
        windows->clear();
    }
    for (std::size_t i = 0; i < size; ++i) {
        if (next - oldest == ring.size()) {
            dropped += next - oldest;
            ++overflows;
            reset();
        }
        // The aligned power crosses the gate as a signal arrives. Allow the
        // discriminator and resampling support to clear the transition.
        if (!std::isfinite(hz[i]) || !std::isfinite(power[i]) ||
            !(power[i] >= gate_power)) {
            break_signal();
        } else if (settling) {
            --settling;
        } else {
            if (!signal) {
                ++segment;
                signal = true;
            }
            ++valid_samples;
            observe(hz[i], windows);
        }
        next_sample(next) = {hz[i], signal ? segment : 0};
        ++next;
    }
}

FmReading FmMeasurement::reading() const
{
    return {bandwidth, latest, next, valid_samples, dropped, overflows, signal};
}

FmBranch::FmBranch(FmSettings settings, int input_rate, FmBandwidth bandwidth)
    : measurement(settings, bandwidth)
{
    if (settings.path == FmPath::wide) {
        wide.emplace(ReceiveFilter::bypass, input_rate);
    }
}

FmBranch::Input FmBranch::input(const ChannelBlock& narrow, const float* wide_iq,
                                std::size_t pairs)
{
    if (wide) {
        wide->process(wide_iq, pairs, wide_block, &power);
    }
    return {wide ? wide_block.fm48 : narrow.fm48, power};
}
}
