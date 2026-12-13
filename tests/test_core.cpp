#include "analyzer.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

static void require(bool value, const char* message)
{
    if (!value) {
        throw std::runtime_error(message);
    }
}
static void check_channel_snr()
{
    dmr::Analyzer analyzer;
    dmr::Output out;
    std::array<float, 100> hz{};
    std::array<float, 100> power;
    auto feed = [&](float level, int frames) {
        power.fill(level);
        analyzer.process(hz.data(), power.data(), 10 * frames, out);
        return std::get<double>(analyzer.status().at("channel_snr_db"));
    };
    constexpr float noise = 1e-9f;
    require(feed(noise, 10) == -999, "Noise-only channel has an SNR");
    require(feed(1e-4f, 2) == -999, "SNR displayed before the RF gate opens");
    require(std::abs(feed(1e-4f, 1) - 50) < .01, "First reception SNR");
    require(feed(noise, 10) == -999, "SNR persists after the RF gate closes");
    require(feed(2 * noise, 10) == -999, "Changing idle noise has an SNR");
    require(std::abs(feed(1e-7f, 3) - 20) < .1,
            "New reception carries over old signal power");
}
static void check_sync_ber()
{
    dmr::Analyzer analyzer;
    dmr::Output out;
    std::array<float, 1440> hz;
    std::array<float, 1440> power;
    power.fill(.001f);
    auto feed = [&](int bit_errors) {
        hz.fill(648);
        constexpr std::uint64_t word = 0xdff57d75df5d;
        for (int i = 0; i < 24; ++i) {
            const auto dibit = (word >> (46 - 2 * i)) & 3;
            const float outer = dibit == 1 ? 1944.f : -1944.f;
            float level = outer;
            if (i == 9 && bit_errors) {
                level = bit_errors == 1 ? outer / 3.f : -outer / 3.f;
            }
            for (int j = 0; j < 10; ++j) {
                hz[(44 + i) * 10 + j] = level;
            }
        }
        analyzer.process(hz.data(), power.data(), hz.size(), out);
    };
    auto require_ber = [&](double expected) {
        const auto ber = analyzer.sync_ber();
        require(ber && std::abs(*ber - expected) < 1e-12, "Wrong sync BER");
    };
    require(!analyzer.sync_ber(), "BER available before sync");
    feed(0);
    require_ber(0.);
    feed(1);
    require_ber(1. / 96.);
    feed(2);
    require_ber(3. / 144.);
    for (int i = 0; i < 64; ++i) {
        feed(0);
    }
    require_ber(0.);
}
int main()
{
    check_channel_snr();
    check_sync_ber();
    dmr::Analyzer analyzer;
    dmr::Output out;
    constexpr int frames = 240;
    std::vector<dmr::SymbolObservation> observations;
    std::vector<float> hz(10 * frames, 648);
    std::vector<float> power(hz.size(), .001f);
    constexpr std::uint64_t word = 0xdff57d75df5d;
    for (int i = 0; i < 24; ++i) {
        auto dibit = (word >> (46 - 2 * i)) & 3;
        for (int j = 0; j < 10; ++j) {
            hz[(44 + i) * 10 + j] = dibit == 1 ? 1944 : -1944;
        }
    }
    analyzer.process(hz.data(), power.data(), 7, out, &observations);
    require(out.symbols.empty() && observations.empty(),
            "partial frame produced output");
    analyzer.process(hz.data() + 7, power.data() + 7, hz.size() - 7, out,
                     &observations);
    require(!out.symbols.empty() && !out.eyes.empty(), "missing output");
    require(observations.size() == out.symbols.size(), "missed observation");
    for (std::size_t i = 0; i < observations.size(); ++i) {
        const auto& obs = observations[i];
        const auto index = obs.sample_index;
        require(obs.protocol == dmr::Protocol::dmr && obs.timeslot == 0 &&
                obs.segment > 0 && obs.ordinal == index / 10 &&
                index + 1 < hz.size(), "invalid observation coordinates");
        const auto part = obs.fractional_sample;
        const float interpolated = (1 - part) * hz[index] + part * hz[index + 1];
        require(interpolated == obs.deviation_hz && obs.deviation_hz == out.symbols[i],
                "observation does not address the measured sample");
    }
    auto s = analyzer.status();
    require(std::get<bool>(s.at("locked")), "missing timing lock");
    require(std::get<std::string>(s.at("sync_pattern")) == "BS-DATA",
            "wrong sync");
    require(std::get<dmr::Index>(s.at("input_sample_index_48k")) == 10 * frames,
            "wrong RF index");
    analyzer.set_threshold(0);
    analyzer.process(hz.data(), power.data(), hz.size(), out, &observations);
    require(out.symbols.empty() && observations.empty(), "below-threshold leakage");
    std::cout << "PASS standalone C++ API\n";
}
