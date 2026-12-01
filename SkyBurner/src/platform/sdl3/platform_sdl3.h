#pragma once

#include "input_config.h"
#include "menu_state.h"
#include "savestate.h"
#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SKYBURNER_MAX_GAMEPADS 4
#define SKYBURNER_MAX_MENU_NAV_EVENTS 8

typedef struct {
    SDL_Window *window;
    bool fullscreen;
    int scale;
    SkyburnerResolutionPreset res_preset;
} Sdl3Window;

typedef struct {
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    SDL_Texture *wing_tex;
    SDL_Texture *wide_tex;
    uint32_t *coop_fb;
    uint32_t *wide_bg_fb;
    uint32_t *wide_out_fb;
    bool extended_mode;
    bool integer_scale;
    bool aspect_4_3;
    SkyburnerAspectMode aspect_mode;
    bool ultrawide_wings;
    bool wide_static_camera;
    SkyburnerScanlineMode scanlines;
    int logical_w;
    int logical_h;
    int game_x;
    int game_w;
} Sdl3Video;

typedef struct {
    SDL_AudioStream *stream;
    uint32_t sample_rate;
    bool muted;
} Sdl3Audio;

typedef struct {
    bool quit_requested;
    bool toggle_pause;
    bool request_reset;
    bool toggle_fullscreen;
    bool toggle_integer_scale;
    bool toggle_hooks;
    bool toggle_mute;
    bool request_save_state;
    bool request_load_state;
    bool toggle_replay_record;
    bool reset_controls;
    bool toggle_cheat_invuln;
    bool toggle_cheat_lives;
    bool toggle_cheat_missiles;
    int stage_select_delta;
    bool rewind_held;

    SkyburnerMenuNav menu_nav[SKYBURNER_MAX_MENU_NAV_EVENTS];
    int menu_nav_count;
    bool bind_captured;
    bool bind_cancelled;
    char bind_notice[96];
} Sdl3HostActions;

typedef struct {
    SDL_Gamepad *devices[SKYBURNER_MAX_GAMEPADS];
    SDL_JoystickID device_ids[SKYBURNER_MAX_GAMEPADS];
    bool trig_l2_down[SKYBURNER_MAX_GAMEPADS];
    bool trig_r2_down[SKYBURNER_MAX_GAMEPADS];
    bool key_state[SDL_SCANCODE_COUNT];

    SkyburnerInputConfig config;
    SDL_Scancode key_scancodes_pri[2][SB_ACT_COUNT];
    SDL_Scancode key_scancodes_alt[2][SB_ACT_COUNT];

    bool menu_blocking;
    bool l1_r1_combo_latched;
    bool stick_up_down;
    bool stick_down_down;
    bool stick_left_down;
    bool stick_right_down;
} Sdl3Input;

bool sdl3_window_create(Sdl3Window *win, const char *title, int scale);
void sdl3_window_set_title(Sdl3Window *win, const char *title);
bool sdl3_window_apply_resolution(Sdl3Window *win, SkyburnerResolutionPreset preset, int scale);
bool sdl3_window_apply_resolution_for_aspect(Sdl3Window *win, SkyburnerResolutionPreset preset,
                                             SkyburnerAspectMode aspect, int scale, bool extended);
void sdl3_window_toggle_fullscreen(Sdl3Window *win);
void sdl3_window_destroy(Sdl3Window *win);

bool sdl3_video_init(Sdl3Video *vid, Sdl3Window *win);
void sdl3_video_set_extended_mode(Sdl3Video *vid, bool extended);
void sdl3_video_set_integer_scale(Sdl3Video *vid, bool integer_scale);
void sdl3_video_set_aspect_4_3(Sdl3Video *vid, bool aspect_4_3);
void sdl3_video_set_aspect_mode(Sdl3Video *vid, SkyburnerAspectMode mode);
void sdl3_video_set_ultrawide_wings(Sdl3Video *vid, bool enabled);
void sdl3_video_set_wide_static_camera(Sdl3Video *vid, bool enabled);
void sdl3_video_set_scanlines(Sdl3Video *vid, SkyburnerScanlineMode mode);
bool sdl3_video_begin_frame(Sdl3Video *vid, const uint32_t *framebuffer_256x240);
void sdl3_video_end_frame(Sdl3Video *vid);
bool sdl3_video_present(Sdl3Video *vid, const uint32_t *framebuffer_256x240);
void sdl3_video_destroy(Sdl3Video *vid);

bool sdl3_audio_init(Sdl3Audio *aud, uint32_t sample_rate, bool muted);
void sdl3_audio_set_muted(Sdl3Audio *aud, bool muted);
void sdl3_audio_clear(Sdl3Audio *aud);
void sdl3_audio_push(Sdl3Audio *aud, const float *samples, size_t count);
void sdl3_audio_destroy(Sdl3Audio *aud);

void sdl3_input_init(Sdl3Input *inp, const SkyburnerInputConfig *initial_cfg);
void sdl3_input_shutdown(Sdl3Input *inp);
void sdl3_input_apply_config(Sdl3Input *inp, const SkyburnerInputConfig *cfg);
void sdl3_input_process_events(Sdl3Input *inp, const SkyburnerMenuState *menu, Sdl3HostActions *actions);
void sdl3_input_sample_nes(const Sdl3Input *inp, uint8_t *out_p1, uint8_t *out_p2,
                           bool *out_p1_connected, bool *out_p2_connected);
int sdl3_input_connected_gamepad_count(const Sdl3Input *inp);

#ifdef __cplusplus
}
#endif
