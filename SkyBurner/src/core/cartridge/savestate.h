#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SKYBURNER_SAVESTATE_VERSION 4u
#define SKYBURNER_THUMB_WIDTH  64u
#define SKYBURNER_THUMB_HEIGHT 60u

typedef struct {
    bool exists;
    bool valid_format;
    bool compatible;
    uint32_t version;
    uint32_t frames_executed;
    uint32_t cheats_hash;
    bool socd_neutral;
    bool hooks_enabled;
    bool has_ab_hud;
    uint8_t ab_stage;
    uint8_t ab_lives;
    uint8_t ab_missiles;
    uint32_t ab_score;
    char status_reason[96];
} SkyburnerSaveSlotInfo;

size_t savestate_serialized_size(void);
bool savestate_save_buffer(uint8_t *dst, size_t dst_cap, size_t *out_written);
bool savestate_load_buffer(const uint8_t *src, size_t src_len, char *err_buf, size_t err_cap);
bool savestate_save_file(const char *path, char *err_buf, size_t err_cap);
bool savestate_load_file(const char *path, char *err_buf, size_t err_cap);
bool savestate_inspect_buffer(const uint8_t *src, size_t src_len,
                              SkyburnerSaveSlotInfo *out_info,
                              uint32_t *out_thumb_argb64x60);
bool savestate_inspect_file(const char *path,
                            SkyburnerSaveSlotInfo *out_info,
                            uint32_t *out_thumb_argb64x60);

#ifdef __cplusplus
}
#endif
