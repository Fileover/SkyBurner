#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SKYBURNER_REPLAY_VERSION 2u

typedef struct {
    char magic[4];
    uint32_t version;
    char rom_sha256[65];
    uint8_t socd_neutral;
    uint8_t hooks_enabled;
    uint8_t reserved;
    uint32_t recomp_prg_hash;
    uint32_t recomp_cart_hash;
    uint32_t cheats_hash;
    uint32_t frame_count;
    uint32_t checkpoint_interval;
    uint32_t checkpoint_count;
    uint32_t payload_crc32;
} SkyburnerReplayHeader;

typedef struct {
    uint8_t p1;
    uint8_t p2;
} SkyburnerReplayFrame;

typedef struct {
    uint32_t frame;
    uint32_t fb_crc32;
    uint64_t state_digest;
} SkyburnerReplayCheckpoint;

typedef struct {
    SkyburnerReplayHeader header;
    SkyburnerReplayFrame *frames;
    size_t frame_cap;
    SkyburnerReplayCheckpoint *checkpoints;
    size_t checkpoint_cap;
} SkyburnerReplay;

void replay_init(SkyburnerReplay *rep, uint32_t checkpoint_interval, bool socd_neutral, bool hooks_enabled);
void replay_free(SkyburnerReplay *rep);
bool replay_record_frame(SkyburnerReplay *rep, uint8_t p1, uint8_t p2,
                         uint32_t frame_after_step, uint64_t digest, uint32_t fb_crc32);
bool replay_finalize(SkyburnerReplay *rep, uint32_t frame_after_step, uint64_t digest, uint32_t fb_crc32);
bool replay_save_file(const SkyburnerReplay *rep, const char *path, char *err_buf, size_t err_cap);
bool replay_load_file(const char *path, SkyburnerReplay *out_rep, char *err_buf, size_t err_cap);
bool replay_verify_playback(const SkyburnerReplay *rep, bool trace_enabled,
                            uint32_t *out_desync_frame, char *err_buf, size_t err_cap);

#ifdef __cplusplus
}
#endif
