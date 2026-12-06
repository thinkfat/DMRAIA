/* A silence-only backend for testing plugin discovery and audio delivery. */
#include "dmr/audio_decoder_plugin.h"

#include <stdlib.h>
#include <string.h>

static void *create(const dmr_audio_decoder_format *format)
{
    if (!format->samples_per_frame) {
        return NULL;
    }
    uint32_t *samples = malloc(sizeof(*samples));
    if (samples) {
        *samples = format->samples_per_frame;
    }
    return samples;
}
static void reset(void *stream)
{
    (void)stream;
}
static int decode(void *stream, const uint8_t *frame, int16_t *pcm)
{
    (void)frame;
    memset(pcm, 0, *(uint32_t *)stream * sizeof(*pcm));
    return 0;
}
const dmr_audio_decoder_api_v1 *dmr_audio_decoder_get_v1(void)
{
    static const dmr_audio_decoder_api_v1 api = {
        DMR_AUDIO_DECODER_ABI_V1, create, free, reset, decode};
    return &api;
}
