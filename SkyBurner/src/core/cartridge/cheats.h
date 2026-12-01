#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Verified RAM addresses for After Burner (Japan) (En)
 * ROM SHA-256: 39ebf799007a0aee2c73c664026c711dc7f78c17f108962b9aef834dd69e0f50
 * NOT compatible with After Burner (USA) (Unl).
 */
#define AB_RAM_DEMO_FLAG       0x009Au /* 0x00=player, 0xFF=attract demo */
#define AB_RAM_CONTINUE_STAGE  0x009Fu /* 0..23 saved continue stage */
#define AB_RAM_ONEUP_STAGE     0x00AAu /* 1-UP threshold table index */
#define AB_RAM_PAUSE_HUD_FLAG  0x00AEu /* bit 7 set while pause HUD open */
#define AB_RAM_SPEED_AF        0x00AFu /* base speed / scroll tier */
#define AB_RAM_PLAYER_X        0x00B4u /* clamped fighter X */
#define AB_RAM_PLAYER_Y        0x00B5u /* clamped fighter Y */
#define AB_RAM_HIT_STATE       0x00BCu /* 0x00=ok, 0x81/0x82/0xFF=crash */
#define AB_RAM_MISSILES        0x00BDu /* remaining missiles (starts at 70) */
#define AB_RAM_LIVES           0x00BEu /* remaining extra planes (starts 3) */
#define AB_RAM_STAGE           0x00C0u /* current stage 0..24, 0xFF=uninit */
#define AB_RAM_COLLISION_FLAGS 0x00CCu /* bit 6 (0x40)=player invulnerable */
#define AB_RAM_ANGLE_STATE     0x00D0u /* roll / sprite orientation 0..15 */
#define AB_RAM_DIFFICULTY      0x00D5u /* 0..3 difficulty setting */
#define AB_RAM_SPEED_D7        0x00D7u /* scroll frame divider (3..7) */
#define AB_RAM_SPEED_D8        0x00D8u /* scroll speed tier */
#define AB_RAM_PRG_BANK        0x00E7u /* current PRG bank in $8000-$BFFF */
#define AB_RAM_CONTROLLER_P1   0x00F5u /* swapped controller P1 bits */
#define AB_RAM_CONTROLLER_TRIG 0x00F7u /* newly pressed P1 buttons */

#define AB_RAM_HUD_TIMER       0x061Bu /* overlay HUD display countdown */
#define AB_RAM_HUD_OLD_CHRBANK 0x061Cu /* saved CHR bank during HUD */
#define AB_RAM_HUD_SCORE_DIGITS 0x0650u /* 8 decimal digits LE ($0650..$0657) */
#define AB_RAM_SCORE_B0        0x0658u /* 32-bit LE score ($0658..$065B) */
#define AB_RAM_HUD_MISS_DIGITS 0x0663u /* 3 missile digits LE */
#define AB_RAM_STAGE_KILLS     0x066Fu /* enemies destroyed in current stage */

#define SKYBURNER_MAX_RAM_CHEATS 16u

typedef struct {
    uint16_t addr;
    uint8_t value;
    uint8_t compare;
    bool has_compare;
    bool enabled;
    bool has_original;
    uint8_t original_value;
} SkyburnerRamFreeze;

typedef struct {
    bool infinite_lives;
    bool infinite_missiles;
    bool invulnerable;
    uint8_t start_stage; /* 0 = stock progression, 1..24 = Stage 1..24 */
    SkyburnerRamFreeze ram_freezes[SKYBURNER_MAX_RAM_CHEATS];
    size_t ram_freeze_count;
} SkyburnerCheatConfig;

typedef struct {
    bool verified_rom;
    bool in_gameplay;
    bool in_demo;
    bool paused;
    uint8_t lives;
    uint8_t missiles;
    uint8_t stage_num; /* 1..25 when in gameplay, 0 otherwise */
    uint8_t stage_kills;
    uint8_t hit_state;
    uint8_t hud_timer;
    uint8_t speed_level;
    uint32_t score;
} SkyburnerGameplayHud;

void cheats_init(void);
void cheats_reset_runtime_backups(void);
const SkyburnerCheatConfig *cheats_get_config(void);
bool cheats_any_active(void);
uint32_t cheats_config_hash(void);

bool cheats_set_infinite_lives(bool enabled);
bool cheats_set_infinite_missiles(bool enabled);
bool cheats_set_invulnerable(bool enabled);
bool cheats_set_start_stage(uint8_t stage_1_to_24_or_0);

bool cheats_add_ram_freeze(uint16_t addr, uint8_t value, bool has_compare, uint8_t compare,
                           char *err_buf, size_t err_cap);
bool cheats_parse_and_add_ram_code(const char *spec, char *err_buf, size_t err_cap);
bool cheats_set_ram_freeze_enabled(size_t index, bool enabled);
void cheats_clear_ram_freezes(void);

bool cheats_load_file(const char *path, char *err_buf, size_t err_cap);
bool cheats_save_file(const char *path, char *err_buf, size_t err_cap);

void cheats_sync_hooks(void);
void cheats_apply_frame(void);
SkyburnerGameplayHud cheats_read_hud_telemetry(void);
void cheats_format_summary(char *dst, size_t dst_cap);

/* Verified fixed-Bank-7 hook callbacks (always return 0 to continue stock instruction). */
int cheats_on_enemy_collision_hook(uint16_t pc, void *user_ctx);
int cheats_on_canyon_collision_hook(uint16_t pc, void *user_ctx);
int cheats_on_stage_init_hook(uint16_t pc, void *user_ctx);
int cheats_on_life_lost_hook(uint16_t pc, void *user_ctx);

#ifdef __cplusplus
}
#endif
