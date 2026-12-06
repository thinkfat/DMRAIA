#include "raw_frontend.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <vector>

int main()
{
    using dmr::RawFrontend;
    for (int rate : {225000, 300001, 900000, 3200001}) {
        if (RawFrontend::valid_rate(rate)) {
            throw std::runtime_error("Invalid RTL rate accepted");
        }
    }
    for (int rate : {256000, 1024000}) {
        int offset = rate == 256000 ? 96000 : 100000;
        dmr::RawFrontend rx(rate, offset);
        std::vector<float> x(2 * (rate / 32));
        std::vector<float> narrow;
        std::vector<float> wide;
        for (std::size_t i = 0; i < x.size() / 2; ++i) {
            // Pure receiver DC. It must be rejected before decimation.
            x[2 * i] = 1;
        }
        dmr::RawFrontend changed(rate, offset);
        dmr::RawFrontend reference(rate, offset, 8000);
        std::vector<float> expected;
        std::vector<float> actual;
        const std::size_t split = 1237;
        changed.process(x.data(), split, actual);
        reference.process(x.data(), split, expected);
        changed.set_bandwidth(8000);
        changed.process(x.data() + 2 * split, x.size() / 2 - split, actual);
        reference.process(x.data() + 2 * split, x.size() / 2 - split, expected);
        if (actual != expected) {
            throw std::runtime_error(
                "Live bandwidth change broke filter continuity");
        }
        rx.process(x.data(), x.size() / 2, narrow, &wide);
        if (wide.size() != 4000 || narrow.size() != wide.size()) {
            throw std::runtime_error("raw rate");
        }
        for (const auto* stream : {&wide, &narrow}) {
            for (std::size_t i = 200; i < stream->size(); i += 2) {
                if (std::hypot((*stream)[i], (*stream)[i + 1]) > .001) {
                    throw std::runtime_error("DC suppression below 60 dB");
                }
            }
        }
        // Check group delay and the sign of the mixer, including a legacy file offset.
        if (rate == 1024000) {
            offset = 250000;
        }
        dmr::RawFrontend impulse(rate, offset);
        std::fill(x.begin(), x.end(), 0);
        int t = 2 * rate / 64000 * 100 - impulse.delay_input_samples();
        x[2 * t] = 1;
        impulse.process(x.data(), x.size() / 2, narrow, &wide);
        auto phase = std::polar(1., 2 * std::acos(-1.) * offset * t / rate);
        for (const auto* stream : {&wide, &narrow}) {
            double peak = 0;
            std::size_t pos = 0;
            for (std::size_t j = 0; j < stream->size() / 2; ++j) {
                auto value = std::complex<double>((*stream)[2 * j],
                                                  (*stream)[2 * j + 1]);
                if (std::abs(value) > peak) {
                    peak = std::abs(value);
                    pos = j;
                }
            }
            auto actual = std::complex<double>((*stream)[2 * pos],
                                               (*stream)[2 * pos + 1]);
            if (pos != 200 || std::abs(actual / peak - phase) > 1e-6) {
                throw std::runtime_error("FIR branch timing or mixer sign");
            }
        }
    }

    for (int rate :
         {225001, 300000, 900001, 2048000, 2400000, 3199999, 3200000}) {
        const int offset = 80000;
        const std::size_t count = rate / 100;
        const double turn = 2 * std::acos(-1.);
        RawFrontend rx(rate, offset);
        RawFrontend chunked(rate, offset);
        std::vector<float> input(2 * count);
        std::vector<float> narrow;
        std::vector<float> wide;
        std::vector<float> part_narrow;
        std::vector<float> part_wide;
        for (std::size_t i = 0; i < count; ++i) {
            const auto center =
                .125 * std::polar(1., turn * (1500 - offset) * i / rate);
            const auto adjacent =
                .0625 * std::polar(1., turn * (18000 - offset) * i / rate);
            input[2 * i] = .25 + center.real() + adjacent.real();
            input[2 * i + 1] = center.imag() + adjacent.imag();
        }
        rx.process(input.data(), count, narrow, &wide);
        const auto outputs = 1 + (count - 1) * RawFrontend::output_rate / rate;
        if (narrow.size() != 2 * outputs || wide.size() != narrow.size()) {
            throw std::runtime_error("Fractional raw sample count");
        }
        std::size_t pos = 0;
        for (std::size_t i = 0; i < count;) {
            const auto take = std::min(count - i, i % 173 + 1);
            chunked.process(
                input.data() + 2 * i, take, part_narrow, &part_wide);
            if (part_narrow.size() != part_wide.size() ||
                !std::equal(part_narrow.begin(),
                            part_narrow.end(),
                            narrow.begin() + pos) ||
                !std::equal(
                    part_wide.begin(), part_wide.end(), wide.begin() + pos)) {
                throw std::runtime_error(
                    "Raw fractional timing changed at a block boundary");
            }
            pos += part_narrow.size();
            i += take;
        }
        if (pos != narrow.size()) {
            throw std::runtime_error("Lost fractional output");
        }
        for (std::size_t j = 160; j < outputs; ++j) {
            const double time = double(j) / RawFrontend::output_rate -
                                double(rx.delay_input_samples()) / rate;
            const auto signal = .125 * std::polar(1., turn * 1500 * time);
            const auto adjacent = .0625 * std::polar(1., turn * 18000 * time);
            const std::complex<double> actual(narrow[2 * j], narrow[2 * j + 1]);
            const std::complex<double> actual_wide(wide[2 * j],
                                                   wide[2 * j + 1]);
            if (std::abs(actual - signal) > .0005 ||
                std::abs(actual_wide - signal - adjacent) > .0005) {
                throw std::runtime_error(
                    "Raw fractional frequency, gain, or delay");
            }
        }
    }
}
