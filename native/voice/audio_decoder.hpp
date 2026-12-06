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
    int decode(std::size_t stream, const uint8_t* frame, int16_t* pcm) const
    {
        return api->decode(streams[stream], frame, pcm);
    }

private:
    void* library = nullptr;
    const dmr_audio_decoder_api_v1* api = nullptr;
    std::vector<void*> streams;
};
}
