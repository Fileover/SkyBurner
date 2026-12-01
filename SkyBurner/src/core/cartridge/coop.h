#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SKYBURNER_COOP_MAX_VULCAN   6u
#define SKYBURNER_COOP_MAX_MISSILES 3u

typedef enum {
    SB_COOP_LIVES_SHARED = 0,
    SB_COOP_LIVES_INDEPENDENT = 1
} SkyburnerCoopLivesPolicy;

typedef enum {
    SB_P2_INACTIVE = 0,
    SB_P2_ALIVE,
    SB_P2_DYING,
    SB_P2_RESPAWN_WAIT,
    SB_P2_DOWN
} SkyburnerP2FlightState;

typedef struct {
    bool active;
    uint8_t x;
    uint8_t y;
    uint8_t start_x;
    uint8_t start_y;
    uint8_t target_x;
    uint8_t target_y;
    int16_t wide_x;
    int16_t wide_start_x;
    int16_t wide_target_x;
    uint8_t age;
    uint8_t max_age;
} SkyburnerP2VulcanShot;

typedef struct {
    bool active;
    bool homing;
    uint8_t target_slot;
    uint8_t x;
    uint8_t y;
    uint8_t start_x;
    uint8_t start_y;
    uint8_t target_x;
    uint8_t target_y;
    int16_t wide_x;
    int16_t wide_start_x;
    int16_t wide_target_x;
    uint8_t age;
    uint8_t max_age;
} SkyburnerP2Missile;

typedef struct {
    bool enabled;
    SkyburnerCoopLivesPolicy lives_policy;
} SkyburnerCoopConfig;

typedef struct {
    SkyburnerP2FlightState state;
    uint8_t x;
    uint8_t y;
    int16_t wide_x;
    uint8_t pose;
    uint8_t reticle_x;
    uint8_t reticle_y;
    int16_t wide_reticle_x;
    uint8_t lives;
    uint8_t missiles;
    uint32_t kills;
    uint32_t score;
    uint16_t invuln_timer;
    uint16_t state_timer;
    uint8_t vulcan_cooldown;
    uint8_t missile_cooldown;
    uint8_t missile_side;
    uint8_t prev_p2_buttons;
    uint8_t prev_stage;
    uint8_t prev_p1_missiles;
    int8_t locked_enemy_slot;
    uint8_t lock_flash_timer;
    SkyburnerP2VulcanShot vulcan[SKYBURNER_COOP_MAX_VULCAN];
    SkyburnerP2Missile missiles_in_flight[SKYBURNER_COOP_MAX_MISSILES];
    uint32_t frame_tick;
} SkyburnerCoopState;

void coop_init(void);
void coop_reset_runtime(void);

bool coop_set_enabled(bool enabled);
bool coop_is_enabled(void);
void coop_set_lives_policy(SkyburnerCoopLivesPolicy policy);
SkyburnerCoopLivesPolicy coop_get_lives_policy(void);
const SkyburnerCoopConfig *coop_get_config(void);
const SkyburnerCoopState *coop_get_state(void);
void coop_restore_state(const SkyburnerCoopState *st);
uint32_t coop_config_hash(void);

void coop_step_frame(void);
void coop_composite_framebuffer(const uint32_t *src_256x240, uint32_t *dst_256x240);
void coop_composite_wide_560x240(uint32_t *dst_560x240);

#ifdef __cplusplus
}
#endif
