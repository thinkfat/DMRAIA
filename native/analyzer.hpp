#pragma once
#include "symbol_observation.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace dmr {
using Index = std::int64_t;
using Value = std::variant<std::nullptr_t, bool, Index, double, std::string>;
using Fields = std::map<std::string, Value>;
struct Config {
    double threshold_db = -75;
    double hysteresis_db = 3;
    int window_symbols = 96;
    int update_symbols = 24;
    double phase_step = .25;
    double follow = .25;
    double lock_metric = .15;
    double sync_min_corr = .94;
    double max_smoothness = 1.2;
    double max_sync_age_ms = 900;
    bool decision_tracking = false;
};
struct Event {
    std::string kind;
    Fields fields;
};
struct Output {
    std::vector<float> symbols;
    // Breaks precede these indices in this call's symbols, including its end.
    std::vector<std::size_t> symbol_breaks;
    std::vector<std::array<float, 480>> eyes;
    std::vector<Event> events;
};
class Analyzer {
public:
    explicit Analyzer(Config config = {});
    // Single owner. Inputs are aligned Hz and linear power at 48 kS/s.
    // Incomplete frames carry across calls. Output is replaced each call.
    void process(const float* hz,
                 const float* power,
                 std::size_t samples,
                 Output& out,
                 std::vector<SymbolObservation>* observations = nullptr);
    void set_threshold(double db);
    void set_tracking(bool enabled, Output& out);
    Fields status() const;
    std::optional<double> sync_ber() const;

private:
    void frame(Output& out, std::vector<SymbolObservation>* observations);
    void optimize(const float* window, Output& out);
    void update_weak_clock(const float* window, int frames, Output& out);
    void track(const float* window, Output& out);
    void event(Output&, const char*, Fields extra = {}) const;
    void phase_change(Output&, double, const char*, Fields extra = {});
    void observe_sync_errors(unsigned bit_errors);
    Config cfg;
    double on_power;
    double off_power;
    double phase = 6;
    double anchor = -1;
    double metric = -999;
    double corr = -999;
    double smooth = -999;
    double noise = -1;
    double signal = -1;
    double power_db = -999;
    double snr = -999;
    double peak_ms = 0;
    std::vector<float> ring;
    std::vector<float> sync_filtered;
    bool weak_sync = false;
    bool clock_valid = false;
    double clock_x = 0;
    double clock_y = 0;
    double clock_power = 0;
    int clock_frames = 0;
    std::vector<double> sampled;
    std::vector<double> scratch;
    std::array<float, 10> data{};
    std::array<float, 10> power_frame{};
    std::array<unsigned, 64> sync_error_history{};
    unsigned sync_error_sum = 0;
    std::size_t sync_error_pos = 0;
    std::size_t sync_word_count = 0;
    std::size_t partial = 0;
    std::size_t cursor = 0;
    std::size_t filled = 0;
    Index input = 0;
    Index active_index = 0;
    Index last_seen = -1;
    Index verified = -1;
    Index last_rescue = -1000000;
    Index acquired = 0;
    Index confirmed = 0;
    Index rescues = 0;
    Index rescue_scans = 0;
    Index expired = 0;
    Index full = 0;
    Index local = 0;
    Index misses = 0;
    Index rejects = 0;
    Index muted = 0;
    Index phase_events = 0;
    Index since = 0;
    Index check = 0;
    Index tracker = 0;
    Index eye_since = 0;
    Index bad = 0;
    int high = 0;
    int low = 0;
    int errors = -1;
    bool active = false;
    bool locked = false;
    bool valid = false;
    bool clean = false;
    bool measuring_symbols = false;
    uint64_t observation_segment = 0;
    double observation_phase = 0;
    double sync_center = 0;
    double sync_step = 0;
    std::string source = "WAIT_SYNC";
    std::string mode = "ACQUIRE";
    std::string reason = "INIT";
    std::string pattern = "—";
};
}
