#include "dmr/audio_decoder_plugin.h"

#include <codec2.h>
#include <stdlib.h>
#include <string.h>

struct decoder {
    struct CODEC2 *codec;
    int mode;
};

static void *create(const dmr_audio_decoder_format *format)
{
    int mode;

    if (!format || !format->encoding || format->sample_rate != 8000 ||
        format->frame_bytes != 8) {
        return NULL;
    }
    if (format->samples_per_frame == 160 &&
        strcmp(format->encoding, "codec2-3200") == 0) {
        mode = CODEC2_MODE_3200;
    } else if (format->samples_per_frame == 320 &&
               strcmp(format->encoding, "codec2-1600") == 0) {
        mode = CODEC2_MODE_1600;
    } else {
        return NULL;
    }
    struct decoder *stream = malloc(sizeof(*stream));

    if (stream) {
        stream->mode = mode;
        stream->codec = codec2_create(mode);
        if (!stream->codec) {
            free(stream);
            return NULL;
        }
    }
    return stream;
}

static void destroy(void *handle)
{
    struct decoder *stream = handle;

    codec2_destroy(stream->codec);
    free(stream);
}

static void reset(void *handle)
{
    struct decoder *stream = handle;
    struct CODEC2 *codec = codec2_create(stream->mode);

    if (codec) {
        codec2_destroy(stream->codec);
        stream->codec = codec;
    }
}

static int decode(void *handle, const uint8_t *frame, int16_t *pcm)
{
    struct decoder *stream = handle;

    codec2_decode(stream->codec, pcm, frame);
    return 0;
}

__attribute__((visibility("default")))
const dmr_audio_decoder_api_v1 *dmr_audio_decoder_get_v1(void)
{
    static const dmr_audio_decoder_api_v1 api = {
        DMR_AUDIO_DECODER_ABI_V1, create, destroy, reset, decode
    };

    return &api;
}
