// clang-format Language: C
#ifndef DMR_AUDIO_DECODER_PLUGIN_H
#define DMR_AUDIO_DECODER_PLUGIN_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DMR_AUDIO_DECODER_ABI_V1 1u
#define DMR_AUDIO_DECODER_ENTRY_V1 "dmr_audio_decoder_get_v1"
#define DMR_AUDIO_DECODER_STATS_ENTRY_V1                                       \
    "dmr_audio_decoder_decode_with_stats_v1"

/* A host-defined frame format. The strings and format are borrowed during
 * create(). PCM is signed 16-bit native-endian mono. */
typedef struct {
    const char *encoding;
    uint32_t frame_bytes;
    uint32_t sample_rate;
    uint32_t samples_per_frame;
} dmr_audio_decoder_format;

typedef struct {
    uint32_t abi_version;
    /* Return NULL for unsupported formats or if initialization fails.
     * Each handle represents one independent stream. */
    void *(*create)(const dmr_audio_decoder_format *format);
    void (*destroy)(void *stream);
    void (*reset)(void *stream);
    /* Return 0 after writing exactly samples_per_frame samples. On a
     * nonzero return the host substitutes silence for that frame. */
    int (*decode)(void *stream, const uint8_t *frame, int16_t *pcm);
} dmr_audio_decoder_api_v1;

/* Export this symbol from the shared object. The returned table remains
 * valid until unload. Callbacks for a stream are serialized. */
const dmr_audio_decoder_api_v1 *dmr_audio_decoder_get_v1(void);

typedef struct {
    uint32_t estimated_bit_errors;
    uint32_t observed_bits;
} dmr_audio_decoder_frame_stats;

/* Optional entry point on the same shared object. The host calls this
 * instead of decode(), with the same stream, PCM contract and return value.
 * Report estimated errors before correction and the number of input bits
 * examined. Set observed_bits to zero when no estimate is available. */
int dmr_audio_decoder_decode_with_stats_v1(
    void *stream,
    const uint8_t *frame,
    int16_t *pcm,
    dmr_audio_decoder_frame_stats *stats);

#ifdef __cplusplus
}
#endif

#endif
