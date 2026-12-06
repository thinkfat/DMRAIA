#include "power_calibration.hpp"

#include "raw_frontend.hpp"
#include "spectrum.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>

namespace dmr {
std::string power_profile_key(const std::string& device,
                              const RtlSettings& rtl,
                              int bandwidth)
{
    if (device.empty()) {
        return {};
    }
    return device + "_" + std::to_string(rtl.channel) + "_" +
           std::to_string(rtl.rate) + "_" + std::to_string(rtl.offset) + "_" +
           std::to_string(rtl.ppm) + "_" + std::to_string(bandwidth) + "_";
}
std::string power_gain_key(const std::string& profile,
                           const RtlGainLevels& gain)
{
    if (profile.empty() || !gain.rf_tenths) {
        return {};
    }
    return profile + std::to_string(*gain.rf_tenths) + "_" +
           (gain.if_db ? std::to_string(*gain.if_db) : "none");
}

namespace {
struct Tone {
    double dbfs;
    double hz;
};
std::optional<Tone> measure_tone(const Spectrum& spec, int tuner_offset)
{
    if (!spec.last_spectrum_end || spec.channel_dbfs > -10) {
        return {};
    }
    const double df = double(Spectrum::rate) / spec.bin_count();
    const int mid = spec.bin_count() / 2;
    const int half_channel = int(6250 / df);
    const auto first = spec.dbfs_hz.begin() + mid - half_channel;
    const auto peak =
        std::max_element(first, spec.dbfs_hz.begin() + mid + half_channel + 1);
    const double hz = spec.frequency(peak - spec.dbfs_hz.begin());
    // At least 95% of the channel power must belong to the carrier.
    if (std::abs(hz) > 2000 || std::abs(hz - tuner_offset) < 100) {
        return {};
    }
    double carrier = 0;
    for (auto it = peak - 6; it <= peak + 6; ++it) {
        carrier += std::pow(10., *it / 10.) * df;
    }
    if (carrier < .95 * std::pow(10., spec.channel_dbfs / 10.)) {
        return {};
    }
    return Tone{spec.channel_dbfs, hz};
}

std::optional<double> measure_gain(RtlInput& input,
                                   const RtlSettings& rtl,
                                   int bandwidth,
                                   CalibrationProgress& progress,
                                   bool& timed_out)
{
    using namespace std::chrono;
    std::array<unsigned char, 8192> bytes{};
    const auto deadline = steady_clock::now() + seconds(3);
    auto sample = [&](std::size_t pairs) {
        if (progress.cancel) {
            return std::size_t{0};
        }
        if (steady_clock::now() >= deadline) {
            timed_out = true;
            return std::size_t{0};
        }
        return input.read(bytes.data(), 2 * std::min(pairs, bytes.size() / 2)) /
               2;
    };
    for (std::size_t left = rtl.rate / 10;
         left && !progress.cancel && !timed_out;) {
        left -= sample(left);
    }
    RawFrontend frontend(rtl.rate, rtl.offset, bandwidth);
    IQResampler channel_resampler;
    IQResampler wide_resampler;
    std::array<float, 8192> iq{};
    std::vector<float> channel;
    std::vector<float> wide;
    std::vector<IQ> channel48;
    std::vector<IQ> wide48;
    std::size_t clipped = 0;
    std::array<std::optional<Tone>, 2> tones;
    const std::size_t window = rtl.rate / 5;
    for (auto& tone : tones) {
        Spectrum spec(false,
                      -150); // The calibration uses channel power and PSD only.
        for (std::size_t left = window;
             left && !progress.cancel && !timed_out;) {
            const auto count = sample(left);
            left -= count;
            for (std::size_t i = 0; i < 2 * count; ++i) {
                clipped += bytes[i] == 0 || bytes[i] == 255;
                iq[i] = (bytes[i] - 127.5f) / 128.f;
            }
            frontend.process(iq.data(), count, channel, &wide);
            channel_resampler.process(
                channel.data(), channel.size() / 2, channel48);
            wide_resampler.process(wide.data(), wide.size() / 2, wide48);
            spec.process(wide48.data(), channel48.data(), channel48.size());
        }
        if (progress.cancel || timed_out) {
            return {};
        }
        tone = measure_tone(spec, rtl.offset);
    }
    const std::size_t components = tones.size() * 2 * window;
    if (clipped > components / 1000 || !tones[0] || !tones[1] ||
        std::abs(tones[0]->dbfs - tones[1]->dbfs) > .5 ||
        std::abs(tones[0]->hz - tones[1]->hz) > 100) {
        return {};
    }
    const double a = std::pow(10., tones[0]->dbfs / 10.);
    const double b = std::pow(10., tones[1]->dbfs / 10.);
    return 10 * std::log10((a + b) / 2);
}
}

CalibrationSweep calibrate_power(RtlSettings rtl,
                                 int bandwidth,
                                 double reference_dbm,
                                 CalibrationProgress& progress)
{
    rtl.exact_if_gain = true;
    RtlInput input(rtl);
    const auto profile =
        power_profile_key(input.calibration_device_id(), rtl, bandwidth);
    if (profile.empty()) {
        return {{}, 0, CalibrationFailure::device_id};
    }
    CalibrationSweep result;
    const auto gains = input.gains();
    result.total = progress.total = int(gains.rf_tenths.size());
    for (int rf : gains.rf_tenths) {
        if (progress.cancel) {
            break;
        }
        input.restart_with_gains(rf, rtl.if_db);
        bool timed_out = false;
        const auto level =
            measure_gain(input, rtl, bandwidth, progress, timed_out);
        if (timed_out) {
            return {{}, result.total, CalibrationFailure::no_samples};
        }
        if (level) {
            result.offsets.emplace(
                power_gain_key(profile, input.applied_gains()),
                reference_dbm - *level);
        }
        ++progress.done;
    }
    return result;
}
}
