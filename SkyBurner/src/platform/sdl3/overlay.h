#pragma once

#include "cheats.h"
#include "coop.h"
#include "input_config.h"
#include "menu_state.h"
#include "platform_sdl3.h"
#include "savestate.h"

#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    SDL_Texture *slot_thumbs[SKYBURNER_SAVE_SLOT_COUNT];
    SkyburnerSaveSlotInfo slot_info[SKYBURNER_SAVE_SLOT_COUNT];
    bool slot_has_thumb[SKYBURNER_SAVE_SLOT_COUNT];
} Sdl3Overlay;

typedef struct {
    bool paused;
    bool muted;
    bool fullscreen;
    bool extended_mode;
    bool coop_2jets;
    SkyburnerCoopLivesPolicy coop_lives_policy;
    SkyburnerCoopState coop_state;
    bool integer_scale;
    bool aspect_4_3;
    SkyburnerAspectMode aspect_mode;
    SkyburnerResolutionPreset resolution_preset;
    bool ultrawide_wings;
    bool wide_static_camera;
    SkyburnerScanlineMode scanlines;
    bool hud_banner;
    bool settings_persistent;
    bool hooks_enabled;
    bool recording_replay;
    bool playing_replay;
    bool rewind_enabled;
    double rewind_seconds;
    size_t rewind_slots;
    int connected_gamepads;
    const SkyburnerInputConfig *input_cfg;
    const SkyburnerCheatConfig *cheat_cfg;
    SkyburnerGameplayHud hud;
    uint32_t cheats_hash;
    uint32_t frames_executed;
} Sdl3OverlaySnapshot;

void sdl3_overlay_init(Sdl3Overlay *ov, SDL_Renderer *renderer);
void sdl3_overlay_destroy(Sdl3Overlay *ov);
void sdl3_overlay_refresh_slot(Sdl3Overlay *ov, SDL_Renderer *renderer, int slot, const char *path);
void sdl3_overlay_refresh_all_slots(Sdl3Overlay *ov, SDL_Renderer *renderer, const char *slot0_override);
void sdl3_overlay_render(const Sdl3Overlay *ov, const Sdl3Video *vid,
                         const SkyburnerMenuState *menu, const Sdl3OverlaySnapshot *snap);

#ifdef __cplusplus
}
#endif
