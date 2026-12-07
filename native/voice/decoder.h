// clang-format Language: C
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* One owner per instance. Input is continuous discriminator Hz at 48 kS/s.
 * Keep the instance across calls. */
/* A complete verified sync burst on the continuous sample clock. pattern 0..3
 * identifies BS, MS, DM-TS1, DM-TS2 voice, 4..7 the corresponding data.
 * Patterns 8..11 carry embedded data from B..E in the first 16 dibits. */
typedef struct {
    int64_t sample;
    int32_t slot;
    int32_t pattern;
    uint8_t dibits[132];
} dmr_slot_event;
enum {
    DMR_VOICE_BOTH = 3
};
void dmr_voice_select(void *decoder,
                      int slot); /* 0 auto, 1 TS1, 2 TS2, 3 both */
const dmr_slot_event *dmr_voice_events(void *decoder,
                                       int *count); /* until next process */
void *dmr_voice_create(int enable_audio);
int dmr_voice_has_audio(void *decoder);
void dmr_voice_destroy(void *decoder);
/* Discard timing and audio state while preserving the sample clock and count
 * of decoded bursts. Call before feeding samples with a different delay. */
void dmr_voice_resync(void *decoder);
/* With a NULL buffer, process events without writing PCM. Returns PCM frames. Reserve (count+5)/6 samples per channel.
 * Both produces interleaved stereo frames with TS1 left and TS2 right. */
int dmr_voice_process(void *decoder, const float *hz, int count, int16_t *pcm);
uint64_t dmr_voice_bursts(void *decoder);
/* Returns 1 and writes the estimated bit error ratio when available. */
int dmr_voice_ber(void *decoder, double *ratio);
#ifdef __cplusplus
}
#endif
