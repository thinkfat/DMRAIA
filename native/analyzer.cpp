#include "analyzer.hpp"

#include "level_fit.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numeric>
#include <stdexcept>

namespace dmr {
namespace {
constexpr int width = 24;
double wrap(double x)
{
    return x - 10 * std::floor(x / 10);
}
double delta(double p, double ref)
{
    return wrap(p - ref + 5) - 5;
}
double db(double x)
{
    return 10 * std::log10(std::max(x, 1e-30));
}
double interpolate(const float* x, int i, double f)
{
    return f == 0 ? x[i] : (1 - f) * x[i] + f * x[i + 1];
}
struct Pattern {
    const char* name;
    std::array<double, width> levels{};
    std::array<double, width> centered{};
    double mean = 0;
    double norm = 0;
    Pattern(const char* n, std::uint64_t bits)
        : name(n)
    {
        for (int i = 0; i < width; ++i) {
            levels[i] = ((bits >> (46 - 2 * i)) & 3) == 1 ? 3 : -3;
            mean += levels[i] / width;
        }
        for (int i = 0; i < width; ++i) {
            centered[i] = levels[i] - mean;
            norm += centered[i] * centered[i];
        }
    }
};
const Pattern patterns[] = {{"BS-VOICE", 0x755FD7DF75F7},
                            {"BS-DATA", 0xDFF57D75DF5D},
                            {"MS-VOICE", 0x7F7D5DD57DFD},
                            {"MS-DATA", 0xD5D7F77FD757},
                            {"MS-RC", 0x77D55F7DFD77},
                            {"DM-TS1-VOICE", 0x5D577F7757FF},
                            {"DM-TS2-VOICE", 0x7DFFD5F55D5F},
                            {"DM-TS1-DATA", 0xF7FDD5DDFD55},
                            {"DM-TS2-DATA", 0xD7557F5FF7F5}};
struct Match {
    int start = -1;
    int errors = 0;
    unsigned bit_errors = 0;
    double phase = 0;
    double corr = 0;
    double score = 0;
    double center = 0;
    double step = 0;
    const char* name = "";
};
void scan_phase(const float* window,
                std::vector<double>& y,
                double phase,
                Index first,
                double min_corr,
                int allowed,
                Match& best)
{
    int lo = int(phase);
    double frac = phase - lo;
    int n = int(y.size()) - (lo == 9 && frac > 0);
    for (int i = 0; i < n; ++i) {
        y[i] = interpolate(window, 10 * i + lo, frac);
    }
    for (Index start = first; start + width <= n; ++start) {
        const auto x = y.data() + start;
        double sum = 0;
        double squares = 0;
        for (int i = 0; i < width; ++i) {
            sum += x[i];
            squares += x[i] * x[i];
        }
        double norm = squares - sum * sum / width;
        if (!(norm > 0)) {
            continue;
        }
        for (const auto& p : patterns) {
            double dot =
                std::inner_product(x, x + width, p.centered.begin(), 0.);
            double step = dot / p.norm;
            if (step < 250 || dot * dot < min_corr * min_corr * norm * p.norm) {
                continue;
            }
            double offset = sum / width - step * p.mean;
            std::array<double, width> residual;
            int errors = 0;
            for (int i = 0; i < width; ++i) {
                double r = (x[i] - offset) / step - p.levels[i];
                residual[i] = r * r;
                errors += std::abs(r) > 1;
            }
            if (errors > allowed) {
                continue;
            }
            auto end = residual.end() - allowed;
            std::nth_element(residual.begin(), end, residual.end());
            double rms = std::sqrt(std::accumulate(residual.begin(), end, 0.) /
                                   (width - allowed));
            double score = rms + .22 * errors;
            if (rms <= 1.25 &&
                (best.start < 0 || start > best.start + 2 ||
                 (std::abs(start - best.start) <= 2 && score < best.score))) {
                unsigned bit_errors = 0;
                for (int i = 0; i < width; ++i) {
                    const double level = (x[i] - offset) / step;
                    // The sync dibits are outer levels (01 and 11).
                    bit_errors += (level >= 0) != (p.levels[i] > 0);
                    bit_errors += std::abs(level) < 2.;
                }
                best = {int(start),
                        errors,
                        bit_errors,
                        phase,
                        dot / std::sqrt(norm * p.norm),
                        score,
                        offset,
                        step,
                        p.name};
            }
        }
    }
}
}

Analyzer::Analyzer(Config c)
    : cfg(c)
{
    if (c.window_symbols < 64 || c.window_symbols > 100000 ||
        c.update_symbols < 8 || !(c.phase_step > 0 && c.phase_step <= 1) ||
        !(c.follow > 0 && c.follow <= 1) ||
        !(c.sync_min_corr >= .7 && c.sync_min_corr <= 1) ||
        !(c.max_sync_age_ms > 0 && std::isfinite(c.max_sync_age_ms)) ||
        !(c.max_smoothness > 0) || !(c.hysteresis_db >= 0)) {
        throw std::invalid_argument("Invalid DMR analyzer configuration");
    }
    ring.resize(c.window_symbols * 20);
    sync_filtered.resize(c.window_symbols * 10);
    sampled.resize(c.window_symbols);
    scratch.resize(c.window_symbols);
    set_threshold(c.threshold_db);
}
void Analyzer::set_threshold(double value)
{
    if (!std::isfinite(value)) {
        throw std::invalid_argument("Nonfinite RF threshold");
    }
    cfg.threshold_db = value;
    on_power = std::pow(10., value / 10);
    off_power = std::pow(10., (value - cfg.hysteresis_db) / 10);
}
void Analyzer::event(Output& out, const char* kind, Fields f) const
{
    f.insert({{"input_sample_index_48k", input},
              {"active_symbol_index", active_index},
              {"phase", phase},
              {"anchor", anchor < 0 ? Value(nullptr) : Value(anchor)},
              {"locked", locked},
              {"active", active},
              {"signal_valid", valid},
              {"last_verified", verified},
              {"last_seen_sync", last_seen},
              {"tracking", cfg.decision_tracking},
              {"sync_mode", mode},
              {"lock_source", source}});
    out.events.push_back({kind, std::move(f)});
}
void Analyzer::phase_change(Output& out,
                            double next,
                            const char* why,
                            Fields extra)
{
    double old = phase;
    phase = wrap(next);
    reason = why;
    ++phase_events;
    extra.insert({{"old_phase", old},
                  {"new_phase", phase},
                  {"phase_delta", delta(phase, old)},
                  {"reason", reason}});
    event(out, "phase_change", std::move(extra));
}
void Analyzer::set_tracking(bool enabled, Output& out)
{
    if (cfg.decision_tracking == enabled) {
        return;
    }
    cfg.decision_tracking = enabled;
    event(out, "tracking_mode_changed", {{"enabled", enabled}});
}
void Analyzer::process(const float* hz,
                       const float* power,
                       std::size_t n,
                       Output& out,
                       std::vector<SymbolObservation>* observations)
{
    prepare_observations(observations, n);
    out.events.clear();
    out.symbols.clear();
    out.symbol_breaks.clear();
    out.eyes.clear();
    while (n) {
        auto take = std::min(n, 10 - partial);
        std::copy_n(hz, take, data.begin() + partial);
        std::copy_n(power, take, power_frame.begin() + partial);
        partial += take;
        hz += take;
        power += take;
        n -= take;
        input += take;
        if (partial == 10) {
            partial = 0;
            frame(out, observations);
        }
    }
}
void Analyzer::frame(Output& out, std::vector<SymbolObservation>* observations)
{
    double level = 0;
    for (float v : power_frame) {
        level += std::max(0.f, v) * .1;
    }
    power_db = db(level);
    bool was_active = active;
    bool was_locked = locked;
    bool was_valid = valid;
    if (active) {
        low = level < off_power ? low + 1 : 0;
        if (low >= 10) {
            active = false;
        }
    } else {
        high = level >= on_power ? high + 1 : 0;
        if (high >= 3) {
            active = true;
        }
    }
    // Keep the noise estimate between receptions and start a fresh signal estimate.
    if (!active) {
        signal = -1;
        if (level < off_power && level > 1e-20) {
            noise = noise < 0 ? level : noise + .00035 * (level - noise);
        }
    } else if (level >= on_power) {
        signal = signal < 0 ? level : signal + .0007 * (level - signal);
    }
    snr = signal > noise && noise > 0 ? db((signal - noise) / noise) : -999;
    if (active != was_active) {
        low = high = since = check = tracker = eye_since = bad = 0;
        cursor = filled = 0;
        locked = valid = clean = weak_sync = clock_valid = false;
        clock_x = clock_y = clock_power = 0;
        clock_frames = 0;
        anchor = -1;
        verified = last_seen = -1;
        source = (!active && acquired) ? "HOLDOVER" : "WAIT_SYNC";
        mode = "ACQUIRE";
        event(out,
              "rf_gate_changed",
              {{"previous", was_active}, {"current", active}});
    }
    if (active) {
        auto capacity = ring.size() / 2;
        std::copy(data.begin(), data.end(), ring.begin() + cursor);
        std::copy(data.begin(), data.end(), ring.begin() + cursor + capacity);
        cursor = (cursor + 10) % capacity;
        filled = std::min(filled + 10, capacity);
        const float* window = ring.data() + cursor;
        ++active_index;
        ++since;
        ++eye_since;
        if (filled == capacity && since >= cfg.update_symbols) {
            optimize(window, out);
        }
        if (locked && valid && level >= off_power) {
            int i = int(phase);
            double f = phase - i;
            out.symbols.push_back((1 - f) * data[i] +
                                  f * data[std::min(i + 1, 9)]);
            if (observations) {
                const double position = std::min(phase, 9.);
                if (!measuring_symbols ||
                    std::abs(position - observation_phase) > 3.) {
                    ++observation_segment;
                }
                observation_phase = position;
                SymbolObservation symbol;
                symbol.sample_index = input - 10 + i;
                symbol.ordinal = input / 10 - 1;
                symbol.segment = observation_segment;
                symbol.fractional_sample = position - i;
                symbol.deviation_hz = out.symbols.back();
                classify_symbol(symbol, sync_center, sync_step);
                observations->push_back(symbol);
            }
            if (eye_since >= 48) {
                eye_since = 0;
                auto& eye = out.eyes.emplace_back();
                int origin = int(capacity) - 505 + i;
                for (int j = 0; j < 480; ++j) {
                    eye[j] = interpolate(window, origin + j, f);
                }
            }
        } else {
            ++muted;
        }
    }
    const bool measure = active && locked && valid && level >= off_power;
    if (measuring_symbols && !measure) {
        out.symbol_breaks.push_back(out.symbols.size());
    }
    measuring_symbols = measure;
    if (locked != was_locked) {
        event(out,
              "lock_state_changed",
              {{"previous", was_locked}, {"current", locked}});
    }
    if (valid != was_valid) {
        event(out,
              "signal_valid_changed",
              {{"previous", was_valid}, {"current", valid}});
    }
}
void Analyzer::optimize(const float* window, Output& out)
{
    int frames = static_cast<int>(std::min<Index>(since, cfg.window_symbols));
    check += since;
    tracker += since;
    since = 0;
    int n = cfg.window_symbols * 10;
    double mean = std::accumulate(window, window + n, 0.) / n;
    double variance = 0;
    double diff = 0;
    for (int i = 0; i < n; ++i) {
        double v = window[i] - mean;
        variance += v * v;
        if (i) {
            double d = double(window[i]) - window[i - 1];
            diff += d * d;
        }
    }
    smooth = diff / (n - 1) / std::max(variance / n, 1.);
    clean = std::isfinite(smooth) && smooth < cfg.max_smoothness;
    bad = clean ? 0 : bad + 1;
    Index age = active_index - verified;
    if (locked && age > cfg.max_sync_age_ms * 4.8) {
        event(out,
              "sync_lock_expired",
              {{"age_symbols", age},
               {"max_age_symbols", cfg.max_sync_age_ms * 4.8}});
        weak_sync = clock_valid = false;
        clock_x = clock_y = clock_power = 0;
        clock_frames = 0;
        locked = false;
        anchor = -1;
        last_seen = -1;
        tracker = bad = 0;
        source = "WAIT_SYNC";
        ++expired;
    }
    valid = clean || (locked && bad <= 3);
    if (check >= 48) {
        check %= 48;
        bool rescue =
            locked && age >= 2400 && active_index - last_rescue >= 192;
        bool verify = locked && !rescue;
        mode = rescue ? "RESCUE" : verify ? "VERIFY" : "ACQUIRE";
        if (rescue) {
            ++rescue_scans;
            last_rescue = active_index;
        } else if (verify) {
            ++local;
        } else {
            ++full;
        }
        auto t = std::chrono::steady_clock::now();
        Index base = active_index - cfg.window_symbols;
        Index first =
            last_seen < 0 ? 0 : std::max<Index>(0, last_seen + width - base);
        Match m;
        auto scan = [&](const float* samples) {
            for (int i = 0; i < (verify ? 5 : 20); ++i) {
                scan_phase(samples,
                           sampled,
                           verify ? wrap(phase + (i - 2) * .25) : i * .5,
                           first,
                           verify ? std::max(.88, cfg.sync_min_corr - .03)
                                  : cfg.sync_min_corr,
                           verify ? 4 : 2,
                           m);
            }
        };
        scan(window);
        bool filtered_match = false;
        if (m.start < 0 && (!verify || weak_sync || age >= 288)) {
            // Centered average over 0.9 symbol for sync evidence only.
            // Replicate edge samples; no group delay on interior candidates.
            double sum = 0;
            constexpr int radius = 4;
            for (int j = -radius; j <= radius; ++j) {
                sum += window[std::max(j, 0)];
            }
            for (int j = 0; j < n; ++j) {
                sync_filtered[j] = sum / (2 * radius + 1);
                sum += double(window[std::min(n - 1, j + radius + 1)]) -
                       window[std::max(0, j - radius)];
            }
            scan(sync_filtered.data());
            filtered_match = m.start >= 0;
        }
        peak_ms = std::max(peak_ms,
                           std::chrono::duration<double, std::milli>(
                               std::chrono::steady_clock::now() - t)
                               .count());
        if (m.start < 0 || m.step <= 250 || m.step >= 1300) {
            ++misses;
        } else {
            Index at = base + m.start;
            bool accept = !verify || (std::abs(delta(m.phase, phase)) <= 1 &&
                                      std::abs(delta(m.phase, anchor)) <= 1);
            Fields info = {{"sync_symbol", at},
                           {"pattern", std::string(m.name)},
                           {"errors", Index(m.errors)},
                           {"correlation", m.corr}};
            if (accept) {
                if (!verify || filtered_match) {
                    if (weak_sync != filtered_match) {
                        clock_valid = false;
                        clock_frames = 0;
                        clock_x = clock_y = clock_power = 0;
                    }
                    weak_sync = filtered_match;
                }
                info["averaged_sync"] = filtered_match;
                double next = m.phase;
                if (verify) {
                    anchor = wrap(anchor + .25 * delta(m.phase, anchor));
                    next = anchor +
                           std::clamp(delta(phase + .35 * delta(m.phase, phase),
                                            anchor),
                                      -.5,
                                      .5);
                    ++confirmed;
                } else {
                    anchor = m.phase;
                    if (rescue) {
                        ++rescues;
                    } else {
                        ++acquired;
                    }
                }
                phase_change(out,
                             next,
                             rescue   ? "SYNC_RESCUE"
                             : verify ? "SYNC_VERIFY"
                                      : "SYNC_ACQUIRE",
                             info);
                source = rescue ? "SYNC-RESCUE" : "SYNC";
                if (!verify) {
                    ++observation_segment;
                }
                sync_center = m.center;
                sync_step = m.step;
                locked = valid = true;
                bad = 0;
                last_seen = at;
                verified = at + width;
                pattern = m.name;
                errors = m.errors;
                corr = m.corr;
                if (!filtered_match) {
                    observe_sync_errors(m.bit_errors);
                }
                info["age_symbols"] = active_index - verified;
                info["corr"] = corr;
                event(out, "sync_accepted", std::move(info));
            } else {
                ++rejects;
                info["reason"] = std::string("phase_disagreement");
                info["candidate_phase"] = m.phase;
                info["corr"] = m.corr;
                event(out, "sync_rejected", std::move(info));
            }
        }
    }
    if (locked && weak_sync) {
        update_weak_clock(window, frames, out);
        valid = valid && clock_valid;
        return;
    }
    if (locked && valid && tracker >= 192) {
        tracker = 0;
        if (cfg.decision_tracking) {
            track(window, out);
        }
    }
}
// Recover the symbol clock from transition energy. An eight-sample difference
// is located at its midpoint; the decision instant is half a symbol later.
void Analyzer::update_weak_clock(const float* window, int frames, Output& out)
{
    constexpr int lag = 8;
    constexpr double tau = 240.; // integration length in active symbols
    constexpr double radians = 6.283185307179586 / 10;
    static const auto cosine = [] {
        std::array<double, 10> table{};
        for (int k = 0; k < 10; ++k) {
            table[k] = std::cos(radians * (k + lag / 2));
        }
        return table;
    }();
    const int end = cfg.window_symbols * 10;
    const int start = std::max(lag, end - frames * 10);
    std::array<double, 10> energy{};
    for (int k = start; k < end; ++k) {
        double diff =
            std::clamp(double(window[k]) - window[k - lag], -3500., 3500.);
        energy[(k - lag) % 10] += diff * diff;
    }
    double decay = std::exp(-frames / tau);
    clock_x *= decay;
    clock_y *= decay;
    clock_power *= decay;
    for (int k = 0; k < 10; ++k) {
        clock_x += energy[k] * cosine[k];
        clock_y += energy[k] * std::sin(radians * (k + lag / 2));
        clock_power += energy[k];
    }
    clock_frames = std::min(96, clock_frames + frames);
    const double strength =
        std::hypot(clock_x, clock_y) / std::max(clock_power, 1.);
    // Hysteresis keeps individual noisy windows from flickering the display.
    if (clock_frames < 96 || !(strength > (clock_valid ? .035 : .055))) {
        clock_valid = false;
        return;
    }
    double measured = wrap(std::atan2(clock_y, clock_x) / radians + 5.);
    double error = delta(measured, phase);
    double correction = std::clamp(.4 * error, -.35, .35);
    anchor = wrap(phase + correction);
    phase_change(out, anchor, "WEAK_CLOCK", {{"clock_strength", strength}});
    clock_valid = std::abs(error) < (clock_valid ? 1.8 : 1.2);
}
void Analyzer::track(const float* window, Output& out)
{
    const int n = cfg.window_symbols;
    double best = std::numeric_limits<double>::infinity();
    double best_phase = 0;
    double best_center = 0;
    double best_step = 0;
    for (int k = -3; k <= 3; ++k) {
        double ph = wrap(phase + k * cfg.phase_step);
        for (int j = 0; j < n; ++j) {
            int i = j * 10 + int(ph);
            sampled[j] = i == 10 * n - 1 ? window[i]
                                         : interpolate(window, i, ph - int(ph));
        }
        if (!std::all_of(sampled.begin(), sampled.end(), [](double x) {
                return std::isfinite(x);
            })) {
            continue;
        }
        const auto fit = fit_levels(sampled, scratch);
        double center = fit.center;
        double step = fit.step;
        if (step <= 250 || step >= 1300 || fit.least < 3) {
            continue;
        }
        double score = fit.normalized_mse + (fit.least < n * .035 ? 2. : 0.);
        if (score < best) {
            best = score;
            best_phase = ph;
            best_center = center;
            best_step = step;
        }
    }
    if (!std::isfinite(best)) {
        ++rejects;
        return;
    }
    metric = best;
    double d = delta(best_phase, phase);
    double next = wrap(phase + cfg.follow * d);
    bool anchor_ok = std::abs(delta(next, anchor)) <= .5;
    if (metric < cfg.lock_metric && std::abs(d) <= .75 && anchor_ok) {
        phase_change(out,
                     next,
                     "DECISION_TRACK",
                     {{"metric", metric},
                      {"fit_center_hz", best_center},
                      {"fit_step_hz", best_step},
                      {"candidate_phase", best_phase}});
        source = "SYNC+TRACK";
    } else {
        ++rejects;
        event(out,
              "track_rejected",
              {{"metric", metric},
               {"candidate_phase", best_phase},
               {"delta", d},
               {"anchor_ok", anchor_ok}});
    }
}

void Analyzer::observe_sync_errors(unsigned bit_errors)
{
    auto& old = sync_error_history[sync_error_pos];
    sync_error_sum = sync_error_sum - old + bit_errors;
    old = bit_errors;
    sync_error_pos = (sync_error_pos + 1) % sync_error_history.size();
    sync_word_count = std::min(sync_word_count + 1, sync_error_history.size());
}

std::optional<double> Analyzer::sync_ber() const
{
    if (!sync_word_count) {
        return {};
    }
    return double(sync_error_sum) / (sync_word_count * 2 * width);
}

Fields Analyzer::status() const
{
    return {
        {"kind", std::string("timing")},
        {"active", active},
        {"locked", locked},
        {"stream_valid", active && locked && valid},
        {"signal_valid", valid},
        {"lock_source",
         locked && !valid ? std::string("SYNC-LOCKED · DATA-MUTED") : source},
        {"phase_samples", phase},
        {"decision_metric", metric},
        {"decision_limit", cfg.lock_metric},
        {"sync_pattern", pattern},
        {"sync_correlation", corr},
        {"sync_errors", Index(errors)},
        {"sync_locks", acquired},
        {"sync_confirms", confirmed},
        {"fallback_locks", Index(0)},
        {"tracking_rejects", rejects},
        {"sync_age_ms", verified < 0 ? -1. : (active_index - verified) / 4.8},
        {"smoothness", std::isfinite(smooth) ? smooth : -999.},
        {"expired_locks", expired},
        {"muted_symbols", muted},
        {"weak_sync", weak_sync},
        {"symbol_clock_valid", locked && (!weak_sync || clock_valid)},
        {"raw_sync_locked", locked},
        {"waveform_smoothness_ok", clean},
        {"quality_bad_windows", Index(bad)},
        {"sync_rescue_scans", rescue_scans},
        {"sync_rescue_locks", rescues},
        {"sync_soft_resets", expired},
        {"sync_full_scans", full},
        {"sync_track_scans", local},
        {"sync_new_hits", acquired + confirmed + rescues},
        {"sync_scan_misses", misses},
        {"sync_scan_mode", mode},
        {"decision_tracking_enabled", cfg.decision_tracking},
        {"phase_reason", reason},
        {"sync_anchor_phase", anchor < 0 ? -999. : anchor},
        {"last_seen_sync_symbol", last_seen},
        {"last_verified_symbol", verified},
        {"active_symbol_index", active_index},
        {"input_sample_index_48k", input},
        {"phase_event_count", phase_events},
        {"sync_verify_corr", std::max(.88, cfg.sync_min_corr - .03)},
        {"sync_scan_peak_ms", peak_ms},
        {"threshold_db", cfg.threshold_db},
        {"channel_power_dbfs", power_db},
        {"channel_snr_db", snr},
        {"dsp_backend", std::string("cpp")}};
}
}
