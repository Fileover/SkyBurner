#pragma once

#include "ppu.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SKYBURNER_WIDE_MAX_VULCAN   8u
#define SKYBURNER_WIDE_MAX_MISSILES 4u

typedef struct {
    bool active;
    int16_t x;
    uint8_t y;
    int16_t start_x;
    uint8_t start_y;
    int16_t target_x;
    uint8_t target_y;
    uint8_t age;
    uint8_t max_age;
} SkyburnerWideVulcanShot;

typedef struct {
    bool active;
    bool homing;
    uint8_t target_slot;
    int16_t x;
    uint8_t y;
    int16_t start_x;
    uint8_t start_y;
    int16_t target_x;
    uint8_t target_y;
    uint8_t age;
    uint8_t max_age;
} SkyburnerWideMissile;

typedef struct {
    bool active_flight;
    bool d9f0_hook_seen;
    int16_t p1_gx;
    uint8_t p1_y;
    uint8_t p1_pose;
    int16_t ret_gx;
    uint8_t ret_y;
    int8_t locked_slot;
    uint8_t vulcan_cooldown;
    uint8_t missile_cooldown;
    uint8_t missile_side;
    uint8_t prev_p1_buttons;
    uint8_t prev_stage;
    uint8_t prev_enemy_active[6];
    uint32_t frame_tick;
    SkyburnerWideVulcanShot vulcan[SKYBURNER_WIDE_MAX_VULCAN];
    SkyburnerWideMissile missiles[SKYBURNER_WIDE_MAX_MISSILES];
} SkyburnerWidePlayfieldState;

void wide_playfield_init(void);
void wide_playfield_reset_runtime(void);
bool wide_playfield_set_enabled(bool enabled);
bool wide_playfield_is_enabled(void);
bool wide_playfield_is_active_flight(void);
const SkyburnerWidePlayfieldState *wide_playfield_get_state(void);
void wide_playfield_restore_state(const SkyburnerWidePlayfieldState *st);
uint32_t wide_playfield_config_hash(void);

void wide_playfield_on_enemy_hook(void);
void wide_playfield_step_frame(void);

PpuWideBgMode wide_playfield_ppu_bg_mode(int scanline);
void wide_playfield_composite_560x240(const uint32_t *bg_560x240,
                                      const uint32_t *ppu_256x240,
                                      uint32_t *dst_560x240);

bool wide_playfield_find_closest_enemy(int rx, int ry, int radius, int8_t *out_slot);
bool wide_playfield_get_enemy_pos(uint8_t slot, int16_t *out_gx, int16_t *out_gy);
void wide_playfield_queue_sfx(uint8_t sfx_id);

#ifdef __cplusplus
}
#endif
