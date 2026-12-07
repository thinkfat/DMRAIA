#include "../gui/session.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <fstream>
#include <iostream>
#include <stdexcept>

using std::chrono_literals::operator""ms;
using std::chrono_literals::operator""s;
void require(bool ok, const char* why)
{
    if (!ok) {
        throw std::runtime_error(why);
    }
}
int main(int argc, char** argv)
{
    if (argc == 2 && std::string(argv[1]) == "--live-controls") {
        dmr::InputProfile p;
        p.live = p.cu8 = true;
        p.rate = p.rtl.rate;
        p.rtl.channel = 438312500;
        p.scale.calibration = {-35., {192, 21}};
        dmr::Session s;
        s.start(p);
        auto wait = [&](auto condition) {
            auto deadline = std::chrono::steady_clock::now() + 5s;
            while (s.running() && std::chrono::steady_clock::now() < deadline) {
                auto f = s.snapshot();
                if (f && condition(*f)) {
                    return f->samples;
                }
                std::this_thread::sleep_for(2ms);
            }
            throw std::runtime_error("Live control test: " + s.state());
        };
        wait([](const auto& f) {
            return f.samples > 20000 && f.power_calibration_offset_db == -35.;
        });
        const auto gains = s.tuner_gains();
        require(gains && gains->rf_tenths == std::vector<int>{0, 192, 250} &&
                    gains->applied_rf_tenths == 192,
                "RF gain capabilities");
        require(gains->default_if_db == 21 && gains->if_db.size() == 54 &&
                    gains->if_db.front() == 3 && gains->if_db.back() == 56,
                "E4000 IF gain capabilities");
        require(dmr::RtlInput::legacy_if_gain_total(30) == 29,
                "Legacy IF gain migration");
        s.bandwidth = 10000;
        s.threshold = -65;
        s.rf_gain = 250;
        s.if_gain = 30;
        auto uncalibrated = wait([](const auto& f) {
            return f.samples > 80000 && !f.power_calibration_offset_db;
        });
        s.rf_gain = 192;
        s.if_gain = 2;
        auto calibrated = wait([&](const auto& f) {
            return f.samples > uncalibrated &&
                   f.power_calibration_offset_db == -35.;
        });
        s.rf_gain = 250;
        s.if_gain = 30;
        auto previous = wait([&](const auto& f) {
            return f.samples > calibrated && !f.power_calibration_offset_db;
        });
        s.frequency = 438325000;
        wait([&](const auto& f) {
            return f.samples > 0 && f.samples < previous;
        });
        s.stop();
        require(s.state() == "Stopped", "Stop after live retune");
        return 0;
    }
    if (argc != 3 && argc != 4) {
        return 2;
    }
    dmr::InputProfile p;
    p.file = argv[1];
    p.scale.update_interval_ms = 25;
    constexpr uint64_t final_sample = 949379;
    const uint64_t update_interval =
        uint64_t(p.scale.update_interval_ms) * 48000 / 1000;
    if (argc == 4) {
        p.rate = std::stoi(argv[3]);
        p.cu8 = true;
        p.rtl.offset = 96000;
    }
    dmr::Session session;
    std::vector<int16_t> pcm;
    int updates = 0;
    int measurement_updates = 0;
    int spectrum_reading_updates = 0;
    std::optional<double> shown_power;
    uint64_t measured_symbols = 0;
    uint64_t pos = 0;
    std::shared_ptr<const dmr::DisplayFrame> held;
    std::vector<uint32_t> previous_water;
    bool delayed_gui_checked = false;
    session.start(p);
    while (session.running()) {
        int16_t block[1024];
        std::size_t n = session.take_audio(block, 1024);
        pcm.insert(pcm.end(), block, block + n);
        // A GUI stall must not stop PCM production or mutate a displayed image.
        if (held && !delayed_gui_checked && pcm.size() < 50000) {
            std::this_thread::sleep_for(10ms);
            continue;
        }
        auto frame = session.snapshot();
        if (held && !delayed_gui_checked) {
            require(frame && frame->samples > held->samples + 48000,
                    "Display did not catch up");
            require(held->water_pixels == previous_water,
                    "Snapshot mutated during painting");
            delayed_gui_checked = true;
        }
        if (!held && frame && frame->samples >= 180000) {
            held = frame;
            previous_water = frame->water_pixels;
        }
        if (frame && pos != frame->samples) {
            // The final snapshot is published even when the interval has not elapsed.
            if (frame->samples != final_sample) {
                require(frame->samples - pos >= update_interval,
                        "Display updated before the configured interval");
            }
            pos = frame->samples;
            ++updates;
            const auto count = frame->measurements.modulation.symbols;
            if (count != measured_symbols) {
                measured_symbols = count;
                ++measurement_updates;
            }
            if (frame->spectrum_readings &&
                frame->spectrum_readings->channel_dbfs != shown_power) {
                shown_power = frame->spectrum_readings->channel_dbfs;
                ++spectrum_reading_updates;
            }
        }
        std::this_thread::sleep_for(10ms);
    }
    for (;;) {
        int16_t block[1024];
        std::size_t n = session.take_audio(block, 1024);
        if (!n) {
            break;
        }
        pcm.insert(pcm.end(), block, block + n);
    }
    auto end = session.snapshot();
    require(session.state() == "End of file" && end, "Replay did not finish");
    require(delayed_gui_checked && updates > 95 && end->water_rows == 231 &&
                end->water_pixels.size() == 231 * 512 &&
                end->eye_pixels.size() == 480 * 300,
            "Display updates");
    require(measurement_updates > 10 && measurement_updates * 3 < updates,
            "Measurement refresh did not stay slower than plot refresh");
    require(spectrum_reading_updates > 10 &&
                spectrum_reading_updates * 3 < updates,
            "Spectrum readings did not stay slower than plot refresh");
    require(end->samples == final_sample && end->bursts == 84,
            "Timing or voice");
    require(end->lanes[1].source == 2636678 && end->lanes[1].tg == 9 &&
                !end->lanes[0].tg,
            "Last heard");
    std::ifstream reference(argv[2], std::ios::binary | std::ios::ate);
    require(reference &&
                reference.tellg() == std::streamoff(44 + 2 * pcm.size()),
            "PCM length");
    reference.seekg(44);
    std::vector<int16_t> expected(pcm.size());
    reference.read(reinterpret_cast<char*>(expected.data()),
                   expected.size() * 2);
    require(reference && expected == pcm,
            "GUI worker PCM differs from reference");
    session.start(p);
    session.selection = 1;
    std::this_thread::sleep_for(250ms);
    require(session.snapshot() && !session.snapshot()->lanes[1].tg,
            "Replay restart carried last heard");
    // While TS2 is carrying speech, switch from the silent slot to TS2, then back.
    auto wait_sample = [&](uint64_t sample) {
        while (session.running()) {
            auto f = session.snapshot();
            if (f && f->samples >= sample) {
                return;
            }
            std::this_thread::sleep_for(10ms);
        }
        throw std::runtime_error("Premature EOF");
    };
    auto audible = [&] {
        int16_t block[2048];
        std::size_t n = session.take_audio(block, 2048);
        require(n > 0, "Empty audio queue");
        return std::any_of(block, block + n, [](auto x) {
            return x != 0;
        });
    };
    wait_sample(300000);
    require(!audible(), "TS1 not silent");
    session.selection = 2;
    wait_sample(332000);
    require(audible(), "TS2 selection did not unmute speech");
    session.selection = 1;
    wait_sample(350000);
    require(!audible(), "Old TS2 PCM after slot change");
    session.selection = DMR_VOICE_BOTH;
    wait_sample(365000);
    auto check_stereo = [&] {
        int16_t stereo[2 * 2048];
        require(session.take_audio(stereo, 2048) == 0,
                "Stereo queue was read as mono");
        const auto stereo_frames = session.take_audio(stereo, 2048, 2);
        bool right_audible = false;
        for (std::size_t i = 0; i < stereo_frames; ++i) {
            require(stereo[2 * i] == 0,
                    "Silent TS1 appeared on the left channel");
            right_audible |= stereo[2 * i + 1] != 0;
        }
        require(right_audible, "TS2 missing from the right channel");
    };
    check_stereo();
    session.selection = dmr::Session::both_downmix;
    wait_sample(380000);
    check_stereo();
    session.selection = 1;
    wait_sample(395000);
    require(!audible(), "Old stereo PCM after returning to mono");
    const auto before_filter = session.snapshot();
    require(before_filter->measurements.modulation.symbols > 256,
            "Missing modulation history before filter switch");
    session.receive_filter = dmr::ReceiveFilter::rc_05;
    wait_sample(before_filter->samples + 10000);
    const auto after_filter = session.snapshot();
    require(after_filter->measurements.modulation.symbols <
                    before_filter->measurements.modulation.symbols &&
                after_filter->bursts >= before_filter->bursts &&
                after_filter->water_rows >= before_filter->water_rows,
            "Replay filter switch did not restart timing on the same stream");
    session.stop();
    std::cout << "Session: " << updates
              << " snapshots, 84 TS2 bursts, PCM identical, restart OK\n";
}
