#pragma once
#include "dmr/audio_decoder_plugin.h"

#include <cstddef>
#include <vector>

namespace dmr {
class AudioDecoder {
public:
    explicit AudioDecoder(std::size_t stream_count)
        : streams(stream_count)
    {
    }
    ~AudioDecoder();
    AudioDecoder(const AudioDecoder&) = delete;
    AudioDecoder& operator=(const AudioDecoder&) = delete;
    void load(const dmr_audio_decoder_format& format);
    explicit operator bool() const
    {
        return api != nullptr;
    }
    void reset(std::size_t stream) const
    {
        api->reset(streams[stream]);
    }
    int decode(std::size_t stream,
               const uint8_t* frame,
               int16_t* pcm,
               dmr_audio_decoder_frame_stats& stats) const
    {
        stats = {};
        if (decode_with_stats) {
            return decode_with_stats(streams[stream], frame, pcm, &stats);
        }
        return api->decode(streams[stream], frame, pcm);
    }

private:
    void* library = nullptr;
    const dmr_audio_decoder_api_v1* api = nullptr;
    decltype(&dmr_audio_decoder_decode_with_stats_v1) decode_with_stats =
        nullptr;
    std::vector<void*> streams;
};
}
