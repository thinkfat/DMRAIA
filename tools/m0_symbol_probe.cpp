#include "analyzer.hpp"
#include "frontend.hpp"
#include "m17_receiver.hpp"
#include "modulation.hpp"

#include <array>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void probe(std::istream& iq, bool m17)
{
    const auto filter =
        m17 ? dmr::ReceiveFilter::rrc_05 : dmr::ReceiveFilter::rrc;
    dmr::ChannelFrontend frontend(filter, m17 ? 48000 : 64000);
    dmr::Analyzer dmr_timing;
    std::optional<dmr::M17Receiver> m17_receiver;
    if (m17) {
        m17_receiver.emplace();
    }
    dmr::Modulation modulation;
    dmr::ChannelBlock block;
    dmr::Output decisions;
    dmr::M17Samples m17_decisions;
    std::vector<dmr::M17LinkSetup> links;
    std::array<float, 2 * 4096> input;
    uint64_t samples = 0;
    uint64_t valid_windows = 0;
    dmr::ModulationReading last_valid;
    for (;;) {
        iq.read(reinterpret_cast<char*>(input.data()), sizeof(input));
        const auto bytes = iq.gcount();
        if (iq.bad() || bytes % (2 * sizeof(float))) {
            throw std::runtime_error("Invalid CF32 input");
        }
        if (!bytes) {
            break;
        }
        frontend.process(input.data(), bytes / (2 * sizeof(float)), block);
        samples += block.hz.size();
        if (m17_receiver) {
            m17_receiver->process(block.hz.data(), block.power.data(),
                                  block.hz.size(), links, &m17_decisions);
        } else {
            dmr_timing.process(block.hz.data(), block.power.data(),
                               block.hz.size(), decisions);
        }
        const auto& symbols =
            m17 ? m17_decisions.symbols : decisions.symbols;
        for (float hz : symbols) {
            if (modulation.symbol(hz) && modulation.reading().valid) {
                last_valid = modulation.reading();
                ++valid_windows;
            }
        }
    }
    const auto& fit = last_valid;
    std::cout << std::setprecision(10)
              << "samples48=" << samples
              << " symbols=" << modulation.reading().symbols
              << " valid_windows=" << valid_windows
              << " last_valid_symbol_count=" << fit.symbols << '\n';
    if (valid_windows) {
        std::cout << "offset_hz=" << fit.offset << " inner_hz=" << fit.inner
                  << " outer_hz=" << fit.outer() << " rms_hz=" << fit.rms
                  << " rms_over_inner=" << fit.relative
                  << " display_center_hz=" << fit.display_center << '\n';
        if (fit.tones) {
            std::cout << "tone_hz=";
            for (double hz : fit.tones->hz) {
                std::cout << ' ' << hz;
            }
            std::cout << " tone_center_hz=" << fit.tones->center_hz()
                      << " asymmetry_hz=" << fit.tones->asymmetry_hz() << '\n';
        }
    }
}
}

int main(int argc, char** argv)
{
    try {
        if (argc != 3 || (std::string(argv[1]) != "dmr" &&
                          std::string(argv[1]) != "m17")) {
            throw std::runtime_error("Usage: m0_symbol_probe dmr|m17 IQ.cf32");
        }
        std::ifstream iq(argv[2], std::ios::binary);
        if (!iq) {
            throw std::runtime_error("Cannot open IQ input");
        }
        probe(iq, std::string(argv[1]) == "m17");
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
