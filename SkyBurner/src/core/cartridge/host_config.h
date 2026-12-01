#pragma once

#include "menu_state.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SKYBURNER_HOST_CONFIG_VERSION 1u

typedef struct {
    uint32_t version;
    bool extended_mode;
    bool coop_2jets;
    int coop_lives_policy; /* 0 = shared, 1 = independent */
    bool integer_scale;
    bool aspect_4_3;       /* mirrored from aspect_mode == SB_ASPECT_4_3 */
    SkyburnerAspectMode aspect_mode;
    SkyburnerResolutionPreset resolution_preset;
    bool ultrawide_wings;
    bool wide_static_camera;
    SkyburnerScanlineMode scanlines;
    bool hud_banner;
    bool audio_muted;
    bool fullscreen;
    int window_scale; /* 1..6, default 3 */
} SkyburnerHostConfig;

void host_config_set_defaults(SkyburnerHostConfig *cfg);
bool host_config_parse_scanlines(const char *name, SkyburnerScanlineMode *out_mode);
const char *host_config_scanlines_key(SkyburnerScanlineMode mode);
bool host_config_parse_aspect(const char *name, SkyburnerAspectMode *out_mode);
const char *host_config_aspect_key(SkyburnerAspectMode mode);
bool host_config_parse_resolution(const char *name, SkyburnerResolutionPreset *out_preset);
const char *host_config_resolution_key(SkyburnerResolutionPreset preset);
void host_config_resolution_dims(SkyburnerResolutionPreset preset, int scale, int *out_w, int *out_h);
void host_config_resolution_dims_for_aspect(SkyburnerResolutionPreset preset, SkyburnerAspectMode aspect,
                                            int scale, bool extended, int *out_w, int *out_h);
bool host_config_parse_coop_lives(const char *name, int *out_policy);
const char *host_config_coop_lives_key(int policy);
bool host_config_save_file(const SkyburnerHostConfig *cfg, const char *path,
                           char *err_buf, size_t err_cap);
bool host_config_load_file(const char *path, SkyburnerHostConfig *out_cfg,
                           char *err_buf, size_t err_cap);

#ifdef __cplusplus
}
#endif
