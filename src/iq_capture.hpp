#pragma once
#include "raw_frontend.hpp"
#include "rtl_input.hpp"

#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace dmr {
enum class Protocol { dmr, m17 };

enum class IqCaptureFormat {
    raw,
    channel
};

struct OutputFile {
    std::filesystem::path path;
    std::FILE* stream;
    bool complete = false;
    explicit OutputFile(std::filesystem::path name)
        : path(std::move(name)),
          stream(std::fopen(path.c_str(), "wbx"))
    {
        if (!stream) {
            throw std::runtime_error("Cannot create new file: " +
                                     path.string());
        }
    }
    OutputFile(const OutputFile&) = delete;
    ~OutputFile()
    {
        if (stream) {
            std::fclose(stream);
        }
        if (!complete) {
            std::error_code ec;
            std::filesystem::remove(path, ec);
        }
    }
    void write(const void* data, std::size_t bytes)
    {
        if (bytes && std::fwrite(data, 1, bytes, stream) != bytes) {
            throw std::runtime_error("Write failed: " + path.string());
        }
    }
    void close()
    {
        auto* handle = stream;
        stream = nullptr;
        if (std::fclose(handle)) {
            throw std::runtime_error("Close failed: " + path.string());
        }
    }
};

class IqCapture {
    OutputFile samples;
    OutputFile sidecar;
    const IqCaptureFormat capture_format;
    bool written = false;

public:
    explicit IqCapture(const std::filesystem::path& path,
                       IqCaptureFormat format = IqCaptureFormat::raw)
        : samples(path),
          sidecar(path.string() + ".txt"),
          capture_format(format)
    {
    }
    IqCaptureFormat format() const
    {
        return capture_format;
    }
    void
    describe(const RtlSettings& rtl, int bandwidth, const RtlGainLevels& gain,
             Protocol protocol = Protocol::dmr)
    {
        std::ostringstream info;
        info.imbue(std::locale::classic());
        if (capture_format == IqCaptureFormat::channel) {
            info << "format=cf32\ninput_profile=channel\nsample_rate="
                 << RawFrontend::output_rate
                 << "\nsource_sample_rate=" << rtl.rate;
        } else {
            info << "format=cu8\nsample_rate=" << rtl.rate;
        }
        info << "\nprotocol=" << (protocol == Protocol::m17 ? "m17" : "dmr")
             << "\nchannel_hz=" << rtl.channel
             << "\ntuner_hz=" << int64_t(rtl.channel) + rtl.offset
             << "\nfrequency_correction_ppm=" << rtl.ppm
             << "\ntuner_offset_hz=" << rtl.offset
             << "\nchannel_bw_hz=" << bandwidth
             << "\nrf_gain_db=" << gain.rf_tenths.value() / 10. << '\n';
        if (gain.if_db) {
            info << "if_gain_db=" << *gain.if_db << '\n';
        }
        if (capture_format == IqCaptureFormat::raw) {
            info << "replay_options=--raw-format cu8 --raw-rate " << rtl.rate
                 << " --tuner-offset " << rtl.offset << " --channel-bw "
                 << bandwidth;
            if (protocol == Protocol::m17) {
                info << " --protocol m17";
            }
            info << '\n';
        }
        const auto text = info.str();
        sidecar.write(text.data(), text.size());
        sidecar.close();
    }
    void write(const void* data, std::size_t bytes)
    {
        samples.write(data, bytes);
        written |= bytes != 0;
    }
    bool has_samples() const
    {
        return written;
    }
    void close()
    {
        samples.close();
    }
    void keep()
    {
        samples.complete = sidecar.complete = true;
    }
};
}
