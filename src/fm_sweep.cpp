#include "fm_sweep.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace dmr {
namespace {
bool reference_candidate(const FmSweepPoint& point)
{
    return point.input.mode == FmSweepMode::frequency &&
           point.quality == FmSweepQuality::valid &&
           point.frequency_hz && point.fundamental_rms_hz &&
           *point.frequency_hz > 0 && *point.fundamental_rms_hz > 0;
}

bool same_input_level(const FmSweepInput& a, const FmSweepInput& b)
{
    if (a.level_type != b.level_type) {
        return false;
    }
    if (a.level_type == FmInputLevel::unrecorded) {
        return true;
    }
    return a.voltage_rms && b.voltage_rms &&
           std::abs(*a.voltage_rms - *b.voltage_rms) <= 0.01 * *b.voltage_rms;
}
}

bool valid_fm_sweep_input(const FmSweepInput& input)
{
    if (!(input.requested_hz > 0 && input.requested_hz < FmMeasurement::rate / 2) ||
        input.settle_ms < 0 || input.settle_ms > 30000) {
        return false;
    }
    if (input.level_type == FmInputLevel::unrecorded) {
        return !input.voltage_rms && input.mode == FmSweepMode::frequency;
    }
    return input.voltage_rms && std::isfinite(*input.voltage_rms) && *input.voltage_rms > 0;
}

std::optional<double> FmSweepPoint::measured_hz_per_volt() const
{
    if (quality == FmSweepQuality::valid && input.level_type == FmInputLevel::measured &&
        input.voltage_rms && *input.voltage_rms > 0 && fundamental_rms_hz) {
        return *fundamental_rms_hz / *input.voltage_rms;
    }
    return {};
}

FmSweepPoint fm_sweep_point(const FmSweepInput& input, const FmSweepSource& source,
                            const FmSpectrumReading& reading, std::string utc)
{
    FmSweepPoint point;
    point.input = input;
    point.source = source;
    point.utc = std::move(utc);
    point.first_sample = reading.first_sample;
    point.end_sample = reading.end_sample;
    point.segment = reading.segment;
    point.bin_hz = reading.bin_hz;
    point.enbw_hz = reading.enbw_hz;
    point.usable_hz = reading.usable_hz;
    point.carrier_hz = reading.dc_hz;
    point.ac_rms_hz = reading.ac_rms_hz;
    point.peak_positive_hz = reading.peak_positive_hz;
    point.peak_negative_hz = reading.peak_negative_hz;
    point.highest_harmonic = reading.highest_harmonic;
    point.averages = reading.averages;
    point.bandwidth_known = reading.bandwidth_known;
    point.bandwidth_limited = reading.bandwidth_limited;
    point.frequency_hz = reading.fundamental_hz;
    point.fundamental_rms_hz = reading.harmonics[0].rms_hz;
    point.h2_dbc = reading.harmonics[1].dbc;
    point.h3_dbc = reading.harmonics[2].dbc;
    point.thd_percent = reading.thd_percent;
    if (!reading.fundamental_hz) {
        point.quality = FmSweepQuality::no_tone;
    } else if (std::abs(*reading.fundamental_hz - input.requested_hz) >
               std::max(reading.bin_hz, 0.005 * input.requested_hz)) {
        point.quality = FmSweepQuality::frequency_mismatch;
    } else if (!point.fundamental_rms_hz) {
        point.quality = FmSweepQuality::tone_out_of_band;
    } else {
        point.quality = FmSweepQuality::valid;
    }
    return point;
}

FmSweepCapture::FmSweepCapture(int settle_ms, const FmSpectrumReading* current)
    : settling_samples(uint64_t(std::clamp(settle_ms, 0, 30000)) *
                       FmMeasurement::rate / 1000),
      after(current ? current->end_sample : 0),
      segment(current ? current->segment : 0)
{
}

bool FmSweepCapture::ready(const FmSpectrumReading& reading)
{
    if (reading.segment != segment || reading.end_sample < after) {
        segment = reading.segment;
        after = reading.end_sample;
        return false;
    }
    return segment && reading.first_sample >= after &&
           reading.first_sample - after >= settling_samples;
}

void FmSweep::add(FmSweepPoint point)
{
    rows.push_back(std::move(point));
}

bool FmSweep::replace(std::size_t row, FmSweepPoint point)
{
    if (row >= rows.size()) {
        return false;
    }
    rows[row] = std::move(point);
    if (reference == row && !reference_candidate(rows[row])) {
        reference.reset();
    }
    return true;
}

bool FmSweep::remove(std::size_t row)
{
    if (row >= rows.size()) {
        return false;
    }
    rows.erase(rows.begin() + row);
    if (reference == row) {
        reference.reset();
    } else if (reference && *reference > row) {
        --*reference;
    }
    return true;
}

bool FmSweep::set_reference(std::optional<std::size_t> row)
{
    if (row && (*row >= rows.size() || !reference_candidate(rows[*row]))) {
        return false;
    }
    reference = row;
    return true;
}

std::optional<std::size_t> FmSweep::reference_row() const
{
    if (reference) {
        return reference;
    }
    std::optional<std::size_t> best;
    double distance = 10;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (!reference_candidate(rows[i])) {
            continue;
        }
        const auto error = std::abs(*rows[i].frequency_hz - 1000);
        if (!best || (error <= distance && error <= 10)) {
            best = i;
            distance = error;
            if (distance == 0) {
                break;
            }
        }
    }
    return best;
}

std::optional<double> FmSweep::relative_db(std::size_t row) const
{
    const auto ref = reference_row();
    if (!ref || row >= rows.size()) {
        return {};
    }
    const auto& point = rows[row];
    const auto& baseline = rows[*ref];
    if (!reference_candidate(point) || !same_input_level(point.input, baseline.input) ||
        point.source.fm.path != baseline.source.fm.path ||
        point.source.bandwidth.rf_half_range_hz != baseline.source.bandwidth.rf_half_range_hz ||
        point.source.bandwidth.baseband_limit_hz != baseline.source.bandwidth.baseband_limit_hz) {
        return {};
    }
    return 20 * std::log10(*point.fundamental_rms_hz / *baseline.fundamental_rms_hz);
}
}
