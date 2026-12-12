#pragma once

#include "audio_decoder.hpp"
#include "m17_receiver.hpp"

#include <array>

namespace dmr {
class M17Audio {
public:
    using Pcm = std::array<int16_t, 320>;

    M17Audio()
    {
        voice.load({"codec2-3200", 8, 8000, 160});
        mixed.load({"codec2-1600", 8, 8000, 320});
    }

    explicit operator bool() const { return bool(voice) || bool(mixed); }

    Pcm decode(const M17VoiceFrame& frame)
    {
        Pcm pcm{};
        auto& decoder = frame.voice_and_data ? mixed : voice;
        if (!decoder || frame.missing) {
            return pcm;
        }
        if (frame.new_stream) {
            decoder.reset(0);
        }
        dmr_audio_decoder_frame_stats stats{};
        const unsigned codec_frames = frame.voice_and_data ? 1 : 2;
        const auto samples = pcm.size() / codec_frames;
        for (unsigned i = 0; i < codec_frames; ++i) {
            if (decoder.decode(0, frame.payload.data() + i * 8,
                               pcm.data() + i * samples, stats)) {
                return {};
            }
        }
        return pcm;
    }

private:
    AudioDecoder voice{1};
    AudioDecoder mixed{1};
};
}
