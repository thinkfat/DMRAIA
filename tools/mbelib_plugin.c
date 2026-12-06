/* Adapter for a locally supplied mbelib. The vocoder itself is external. */
#include "dmr/audio_decoder_plugin.h"
#include "mbelib.h"

#include <stdlib.h>
#include <string.h>

#define _MAIN
#include "dmr_ambe_interleave.h"
#undef _MAIN

typedef struct {
    mbe_parms current;
    mbe_parms previous;
    mbe_parms enhanced;
} stream_state;

static void reset(void *stream)
{
    stream_state *state = stream;
    mbe_initMbeParms(&state->current, &state->previous, &state->enhanced);
}

static void *create(const dmr_audio_decoder_format *format)
{
    if (strcmp(format->encoding, "dmr.voice.channel-frame.v1") ||
        format->frame_bytes != 9 || format->sample_rate != 8000 ||
        format->samples_per_frame != 160) {
        return NULL;
    }
    stream_state *state = calloc(1, sizeof(*state));
    if (state) {
        reset(state);
    }
    return state;
}

static int decode(void *stream, const uint8_t *input, int16_t *pcm)
{
    stream_state *state = stream;
    char frame[4][24] = {{0}};
    char bits[49];
    char status[128];
    int errors = 0;
    int corrected = 0;
    for (int j = 0; j < 36; ++j) {
        unsigned dibit = (input[j / 4] >> (6 - 2 * (j % 4))) & 3;
        frame[rW[j]][rX[j]] = dibit >> 1;
        frame[rY[j]][rZ[j]] = dibit & 1;
    }
    mbe_processAmbe3600x2450Frame(pcm,
                                  &errors,
                                  &corrected,
                                  status,
                                  frame,
                                  bits,
                                  &state->current,
                                  &state->previous,
                                  &state->enhanced,
                                  3);
    return 0;
}

__attribute__((visibility("default"))) const dmr_audio_decoder_api_v1 *
dmr_audio_decoder_get_v1(void)
{
    static const dmr_audio_decoder_api_v1 api = {
        DMR_AUDIO_DECODER_ABI_V1, create, free, reset, decode};
    return &api;
}
