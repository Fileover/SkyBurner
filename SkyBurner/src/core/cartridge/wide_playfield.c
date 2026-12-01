#include "wide_playfield.h"
#include "cheats.h"
#include "controller_input.h"
#include "coop.h"
#include "machine.h"
#include "mapper_sunsoft4.h"
#include "ppu.h"

#include <stdlib.h>
#include <string.h>

/*
 * Verified After Burner (Japan) RAM & ROM layout used by 21:9 Static-Camera mode:
 * - $009A (demo), $00E7 (bank == 6), $00C0 (stage 0..24), $00C4 (stage mode flag),
 *   $00D6 (input lock), $00C3 (stage exit), $00AE (pause bit 7), $00BC (hit bit 7),
 *   $0607 (autopilot/roll lock bit 7)
 * - Static camera & horizon: $D0=0 (flat), $E8=$DF=$FC=$68 (mid horizon), $FD=0 (scroll X=0),
 *   $BF=0, $04E6=$68, $04E7=0, $0600=0, $0609=0
 * - Enemies: 6 slots at $0400 + s*0x20: +0x00 flags (bit 7 active, bit 6 lock-on,
 *   bits 0x1C exploding/inactive, bit 2 kill trigger), +0x08 orientation, +0x09 path/type,
 *   +0x0A z-scale/phase, +0x0D collision depth, +0x14/$15 world X, +0x18/$19 view X,
 *   +0x1A/$1B screen Y (signed 16-bit), +0x1C/$1D screen X (signed 16-bit)
 * - Boss projectile: $04C0 flags, $04C1 type, $04CD depth, $04DA/$04DB Y, $04DC/$04DD X
 * - Player hitbox tables in Bank 0: $92D8/$92E1/$92EA/$92F3 (indexed by pose 0..8)
 * - Player metasprites in Bank 7: $CF86 pointers, $D276/$D287 offsets, $D150/$D159 reticle
 * - Afterburner flames in Bank 6: $9639..$968E (controlled by $0613 and $F9 bit 1)
 */
#define AB_RAM_POSE            0x00B0u
#define AB_RAM_AUTOPILOT       0x0607u
#define AB_RAM_FLAME_FLAG      0x0613u
#define AB_RAM_BOSS_PROJ_BASE  0x04C0u
#define AB_ENEMY_SLOT_COUNT    6u
#define AB_ENEMY_STRIDE        0x20u
#define AB_ENEMY_BASE          0x0400u

#define WIDE_MIN_GX            (-120)
#define WIDE_MAX_GX            (376)
#define WIDE_MIN_Y             36
#define WIDE_MAX_Y             204

static bool g_wide_enabled = false;
static SkyburnerWidePlayfieldState g_wst;

static int clamp_i(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static int abs_i(int v) {
    return v < 0 ? -v : v;
}

static int step_toward(int cur, int target, int max_step) {
    int diff = target - cur;
    if (diff > max_step) return cur + max_step;
    if (diff < -max_step) return cur - max_step;
    return target;
}

static int decode_sign_mag_i7(uint8_t raw) {
    int mag = (int)(raw & 0x7Fu);
    return (raw & 0x80u) ? -mag : mag;
}

static int16_t read_s16_le(uint16_t addr) {
    uint16_t lo = g_sb.ram[addr];
    uint16_t hi = g_sb.ram[(uint16_t)(addr + 1u)];
    return (int16_t)(lo | (hi << 8));
}

static void write_s16_le(uint16_t addr, int16_t v) {
    uint16_t u = (uint16_t)v;
    g_sb.ram[addr] = (uint8_t)(u & 0xFFu);
    g_sb.ram[(uint16_t)(addr + 1u)] = (uint8_t)((u >> 8) & 0xFFu);
}

static uint32_t fnv1a_byte(uint32_t h, uint8_t b) {
    h ^= b;
    h *= 0x01000193u;
    return h;
}

static void add_guest_score(uint32_t points) {
    uint32_t cur =
        (uint32_t)g_sb.ram[AB_RAM_SCORE_B0] |
        ((uint32_t)g_sb.ram[AB_RAM_SCORE_B0 + 1u] << 8) |
        ((uint32_t)g_sb.ram[AB_RAM_SCORE_B0 + 2u] << 16) |
        ((uint32_t)g_sb.ram[AB_RAM_SCORE_B0 + 3u] << 24);
    uint32_t next = cur + points;
    if (next < cur) next = 0xFFFFFFFFu;
    g_sb.ram[AB_RAM_SCORE_B0]      = (uint8_t)(next & 0xFFu);
    g_sb.ram[AB_RAM_SCORE_B0 + 1u] = (uint8_t)((next >> 8) & 0xFFu);
    g_sb.ram[AB_RAM_SCORE_B0 + 2u] = (uint8_t)((next >> 16) & 0xFFu);
    g_sb.ram[AB_RAM_SCORE_B0 + 3u] = (uint8_t)((next >> 24) & 0xFFu);
}

static bool is_eligible_combat_state(void) {
    if (!g_wide_enabled || !g_sb.rom.prg || !g_sb.rom.verified_japan_rev) {
        return false;
    }
    uint8_t demo = g_sb.ram[AB_RAM_DEMO_FLAG];
    uint8_t bank = g_sb.ram[AB_RAM_PRG_BANK];
    uint8_t stage = g_sb.ram[AB_RAM_STAGE];
    if (demo != 0u || bank != 6u || stage < 1u || stage >= 24u) {
        return false;
    }
    if (g_sb.ram[0x00C4u] != 0u || g_sb.ram[0x00D6u] != 0u || g_sb.ram[0x00C3u] != 0u) {
        return false;
    }
    if ((g_sb.ram[AB_RAM_PAUSE_HUD_FLAG] & 0x80u) != 0u ||
        (g_sb.ram[AB_RAM_HIT_STATE] & 0x80u) != 0u ||
        (g_sb.ram[AB_RAM_AUTOPILOT] & 0x80u) != 0u) {
        return false;
    }
    return true;
}

static void read_reticle_offset(uint8_t pose, int *out_dx, int *out_dy) {
    uint8_t p = (pose <= 8u) ? pose : 0u;
    int dx = 0;
    int dy = -25;
    if (g_sb.rom.prg && g_sb.rom.prg_size >= 131072u) {
        const uint8_t *b7 = g_sb.rom.prg + 7u * 16384u;
        dy = decode_sign_mag_i7(b7[(0xD150u - 0xC000u) + p]);
        dx = decode_sign_mag_i7(b7[(0xD159u - 0xC000u) + p]);
    }
    if (out_dx) *out_dx = dx;
    if (out_dy) *out_dy = dy;
}

void wide_playfield_queue_sfx(uint8_t sfx_id) {
    if (!g_sb.rom.prg || !g_sb.rom.verified_japan_rev) return;
    /* Mirrors Bank 7 $FF80 SFX dispatcher */
    g_sb.ram[0x0090u] = 2u;
    for (int i = 0; i < 3; ++i) {
        if (g_sb.ram[0x0091u + (uint16_t)i] == sfx_id) return;
    }
    for (int i = 0; i < 3; ++i) {
        if ((g_sb.ram[0x0091u + (uint16_t)i] & 0x80u) != 0u) {
            g_sb.ram[0x0091u + (uint16_t)i] = sfx_id;
            return;
        }
    }
}

bool wide_playfield_get_enemy_pos(uint8_t slot, int16_t *out_gx, int16_t *out_gy) {
    if (slot >= AB_ENEMY_SLOT_COUNT) return false;
    uint16_t base = (uint16_t)(AB_ENEMY_BASE + (uint16_t)slot * AB_ENEMY_STRIDE);
    uint8_t flags = g_sb.ram[base];
    if ((flags & 0x80u) == 0u || (flags & 0x1Cu) != 0u) {
        return false;
    }
    int16_t ex = read_s16_le((uint16_t)(base + 0x1Cu));
    int16_t ey = read_s16_le((uint16_t)(base + 0x1Au));
    if (ex < -140 || ex > 396 || ey < -24 || ey > 260) {
        return false;
    }
    if (out_gx) *out_gx = ex;
    if (out_gy) *out_gy = ey;
    return true;
}

bool wide_playfield_find_closest_enemy(int rx, int ry, int radius, int8_t *out_slot) {
    int best_d2 = radius * radius + 1;
    int8_t best_slot = -1;
    for (uint8_t s = 0; s < AB_ENEMY_SLOT_COUNT; ++s) {
        int16_t ex = 0, ey = 0;
        if (!wide_playfield_get_enemy_pos(s, &ex, &ey)) continue;
        int dx = (int)ex - rx;
        int dy = (int)ey - ry;
        if (abs_i(dx) > radius || abs_i(dy) > radius) continue;
        int d2 = dx * dx + dy * dy;
        if (d2 < best_d2) {
            best_d2 = d2;
            best_slot = (int8_t)s;
        }
    }
    if (out_slot) *out_slot = best_slot;
    return best_slot >= 0;
}

static void kill_enemy_slot_wide(uint8_t slot, uint32_t points) {
    if (slot >= AB_ENEMY_SLOT_COUNT) return;
    uint16_t base = (uint16_t)(AB_ENEMY_BASE + (uint16_t)slot * AB_ENEMY_STRIDE);
    uint8_t flags = g_sb.ram[base];
    if ((flags & 0x80u) == 0u || (flags & 0x1Cu) != 0u) return;
    g_sb.ram[base] = (uint8_t)(flags | 0x04u);
    add_guest_score(points);
}

static void spawn_vulcan_tracer(int x0, int y0, int tx, int ty) {
    for (size_t i = 0; i < SKYBURNER_WIDE_MAX_VULCAN; ++i) {
        SkyburnerWideVulcanShot *v = &g_wst.vulcan[i];
        if (!v->active) {
            v->active = true;
            v->start_x = (int16_t)clamp_i(x0, -152, 407);
            v->start_y = (uint8_t)clamp_i(y0, 0, NES_PPU_HEIGHT - 1);
            v->x = v->start_x;
            v->y = v->start_y;
            v->target_x = (int16_t)clamp_i(tx, -152, 407);
            v->target_y = (uint8_t)clamp_i(ty, 0, NES_PPU_HEIGHT - 1);
            v->age = 0u;
            v->max_age = 8u;
            return;
        }
    }
}

static void update_projectiles(void) {
    for (size_t i = 0; i < SKYBURNER_WIDE_MAX_VULCAN; ++i) {
        SkyburnerWideVulcanShot *v = &g_wst.vulcan[i];
        if (!v->active) continue;
        v->age++;
        if (v->age >= v->max_age) {
            v->active = false;
            continue;
        }
        int num = (int)v->age;
        int den = (int)v->max_age;
        v->x = (int16_t)(v->start_x + ((int)v->target_x - (int)v->start_x) * num / den);
        v->y = (uint8_t)clamp_i((int)v->start_y + ((int)v->target_y - (int)v->start_y) * num / den,
                                0, NES_PPU_HEIGHT - 1);
    }

    for (size_t i = 0; i < SKYBURNER_WIDE_MAX_MISSILES; ++i) {
        SkyburnerWideMissile *m = &g_wst.missiles[i];
        if (!m->active) continue;
        m->age++;
        if (m->homing) {
            int16_t ex = 0, ey = 0;
            if (wide_playfield_get_enemy_pos(m->target_slot, &ex, &ey)) {
                m->target_x = ex;
                m->target_y = (uint8_t)clamp_i((int)ey, 0, NES_PPU_HEIGHT - 1);
            }
        }
        int num = (int)m->age;
        int den = (int)m->max_age;
        m->x = (int16_t)(m->start_x + ((int)m->target_x - (int)m->start_x) * num / den);
        m->y = (uint8_t)clamp_i((int)m->start_y + ((int)m->target_y - (int)m->start_y) * num / den,
                                0, NES_PPU_HEIGHT - 1);
        if (m->age >= m->max_age) {
            if (m->homing) {
                kill_enemy_slot_wide(m->target_slot, 5000u);
            } else {
                int8_t hit = -1;
                if (wide_playfield_find_closest_enemy((int)m->target_x, (int)m->target_y, 16, &hit)) {
                    kill_enemy_slot_wide((uint8_t)hit, 5000u);
                }
            }
            m->active = false;
        }
    }
}

static bool detect_wide_p1_hit(int16_t p1x, uint8_t p1y, uint8_t pose) {
    if (!g_sb.rom.prg || g_sb.rom.prg_size < 131072u) return false;
    const uint8_t *b0 = g_sb.rom.prg;
    uint8_t p = (pose <= 8u) ? pose : 0u;
    uint8_t ymin = b0[(0x92D8u - 0x8000u) + p];
    uint8_t ymax = b0[(0x92E1u - 0x8000u) + p];
    uint8_t xmin = b0[(0x92EAu - 0x8000u) + p];
    uint8_t xmax = b0[(0x92F3u - 0x8000u) + p];

    for (uint8_t s = 0; s < AB_ENEMY_SLOT_COUNT; ++s) {
        uint16_t base = (uint16_t)(AB_ENEMY_BASE + (uint16_t)s * AB_ENEMY_STRIDE);
        uint8_t flags = g_sb.ram[base];
        if ((flags & 0x81u) != 0x81u || (flags & 0x1Cu) != 0u) continue;
        uint8_t depth = g_sb.ram[base + 0x0Du];
        if (depth < 0x30u || depth >= 0x50u) continue;
        int16_t ey = read_s16_le((uint16_t)(base + 0x1Au));
        int16_t ex = read_s16_le((uint16_t)(base + 0x1Cu));
        int dy = (int)ey - (int)p1y + 0x80;
        int dx = (int)ex - (int)p1x + 0x80;
        if (dy >= (int)ymin && dy < (int)ymax && dx >= (int)xmin && dx < (int)xmax) {
            return true;
        }
    }

    uint8_t bflags = g_sb.ram[AB_RAM_BOSS_PROJ_BASE];
    if ((bflags & 0x80u) != 0u) {
        uint8_t bdepth = g_sb.ram[0x04CDu];
        if (bdepth >= 0x81u && bdepth <= 0x87u) {
            int16_t by = read_s16_le(0x04DAu);
            int16_t bx = read_s16_le(0x04DCu);
            int dy = (int)by - (int)p1y + 0x80;
            int dx = (int)bx - (int)p1x + 0x80;
            if (dy >= (int)ymin && dy < (int)ymax && dx >= (int)xmin && dx < (int)xmax) {
                return true;
            }
        }
    }
    return false;
}

static void enforce_static_camera_ram(void) {
    g_sb.ram[AB_RAM_ANGLE_STATE] = 0u; /* $00D0 roll = 0 (flat horizon) */
    g_sb.ram[0x00E8u] = 0x68u;
    g_sb.ram[0x00DFu] = 0x68u;
    g_sb.ram[0x00FCu] = 0x68u;
    g_sb.ram[0x00FDu] = 0x00u;
    g_sb.ram[0x00BFu] = 0x00u;
    g_sb.ram[0x04E6u] = 0x68u;
    g_sb.ram[0x04E7u] = 0x00u;
    g_sb.ram[0x0600u] = 0x00u;
    g_sb.ram[AB_RAM_AUTOPILOT] = 0x00u;
    g_sb.ram[0x0609u] = 0x00u;
    if (g_sb.ram[AB_RAM_HUD_TIMER] == 0u) {
        g_sb.ram[0x00E6u] = 0x11u;
    }
    g_sb.ram[AB_RAM_PLAYER_Y] = 0x80u; /* keep guest $B5 parked at center */
    g_sb.ram[0x04C5u] = 0x80u;
    g_sb.ram[0x00BAu] = 0xF8u;         /* hide guest center reticle off-screen */
    g_sb.ram[0x00BBu] = 0xF8u;
}

void wide_playfield_init(void) {
    g_wide_enabled = false;
    wide_playfield_reset_runtime();
}

void wide_playfield_reset_runtime(void) {
    memset(&g_wst, 0, sizeof(g_wst));
    g_wst.p1_gx = 128;
    g_wst.p1_y = 124u;
    g_wst.ret_gx = 128;
    g_wst.ret_y = 99u;
    g_wst.locked_slot = -1;
    g_wst.prev_stage = 0xFFu;
}

bool wide_playfield_set_enabled(bool enabled) {
    if (enabled && g_sb.rom.prg && !g_sb.rom.verified_japan_rev) {
        return false;
    }
    if (g_wide_enabled != enabled) {
        g_wide_enabled = enabled;
        wide_playfield_reset_runtime();
        cheats_sync_hooks();
    }
    return true;
}

bool wide_playfield_is_enabled(void) {
    return g_wide_enabled;
}

bool wide_playfield_is_active_flight(void) {
    return g_wide_enabled && g_wst.active_flight;
}

const SkyburnerWidePlayfieldState *wide_playfield_get_state(void) {
    return &g_wst;
}

void wide_playfield_restore_state(const SkyburnerWidePlayfieldState *st) {
    if (!st) return;
    g_wst = *st;
}

uint32_t wide_playfield_config_hash(void) {
    if (!g_wide_enabled) return 0u;
    uint32_t h = 0x811C9DC5u;
    h = fnv1a_byte(h, 0x57u);
    h = fnv1a_byte(h, 1u);
    if (h == 0u) h = 1u;
    return h;
}

void wide_playfield_on_enemy_hook(void) {
    if (!is_eligible_combat_state()) return;
    g_wst.d9f0_hook_seen = true;
    /* Keep Start/Select (Pause), mask directional/fire bits so guest doesn't pan world or double-spend */
    g_sb.ram[AB_RAM_CONTROLLER_P1] &= 0x30u;
    g_sb.ram[AB_RAM_CONTROLLER_TRIG] &= 0x30u;
    enforce_static_camera_ram();
    g_sb.ram[AB_RAM_COLLISION_FLAGS] |= 0x40u;
}

void wide_playfield_step_frame(void) {
    bool hook_fired = g_wst.d9f0_hook_seen;
    g_wst.d9f0_hook_seen = false;

    if (!g_wide_enabled || !g_sb.rom.prg || !g_sb.rom.verified_japan_rev) {
        g_wst.active_flight = false;
        return;
    }

    uint8_t demo = g_sb.ram[AB_RAM_DEMO_FLAG];
    uint8_t bank = g_sb.ram[AB_RAM_PRG_BANK];
    uint8_t stage = g_sb.ram[AB_RAM_STAGE];
    if (demo != 0u || bank != 6u || stage >= 25u) {
        if (g_wst.active_flight || g_wst.prev_stage != 0xFFu) {
            wide_playfield_reset_runtime();
        }
        return;
    }

    if (stage != g_wst.prev_stage) {
        g_wst.p1_gx = 128;
        g_wst.p1_y = 124u;
        g_wst.p1_pose = 0u;
        int rx = 0, ry = 0;
        read_reticle_offset(0u, &rx, &ry);
        g_wst.ret_gx = (int16_t)(128 + rx);
        g_wst.ret_y = (uint8_t)clamp_i(124 + ry, 20, 216);
        g_wst.locked_slot = -1;
        g_wst.vulcan_cooldown = 0u;
        g_wst.missile_cooldown = 0u;
        memset(g_wst.vulcan, 0, sizeof(g_wst.vulcan));
        memset(g_wst.missiles, 0, sizeof(g_wst.missiles));
        memset(g_wst.prev_enemy_active, 0, sizeof(g_wst.prev_enemy_active));
        g_wst.prev_stage = stage;
    }

    bool active = hook_fired && is_eligible_combat_state();
    g_wst.active_flight = active;
    if (!active) {
        return;
    }

    enforce_static_camera_ram();
    g_wst.frame_tick++;
    if (g_wst.vulcan_cooldown > 0u) g_wst.vulcan_cooldown--;
    if (g_wst.missile_cooldown > 0u) g_wst.missile_cooldown--;

    /* Widen newly spawned enemy waves across full 560px 21:9 horizon */
    for (uint8_t s = 0; s < AB_ENEMY_SLOT_COUNT; ++s) {
        uint16_t base = (uint16_t)(AB_ENEMY_BASE + (uint16_t)s * AB_ENEMY_STRIDE);
        uint8_t flags = g_sb.ram[base];
        bool now_active = (flags & 0x80u) != 0u && (flags & 0x1Cu) == 0u;
        if (now_active && !g_wst.prev_enemy_active[s]) {
            int16_t orig_x = read_s16_le((uint16_t)(base + 0x14u));
            int32_t wide_x = 128 + ((int32_t)orig_x - 128) * 2;
            wide_x = clamp_i((int)wide_x, -112, 368);
            write_s16_le((uint16_t)(base + 0x14u), (int16_t)wide_x);
            write_s16_le((uint16_t)(base + 0x18u), (int16_t)wide_x);
            write_s16_le((uint16_t)(base + 0x1Cu), (int16_t)wide_x);
        }
        g_wst.prev_enemy_active[s] = now_active ? 1u : 0u;
    }

    update_projectiles();

    uint8_t p1_btn = g_sb.input.seats[0].effective_buttons;
    uint8_t p1_trig = (uint8_t)(p1_btn & (uint8_t)~g_wst.prev_p1_buttons);
    g_wst.prev_p1_buttons = p1_btn;

    int nx = (int)g_wst.p1_gx;
    int ny = (int)g_wst.p1_y;
    uint8_t pitch = 0u;
    uint8_t bank_off = 0u;

    if (p1_btn & NES_BTN_LEFT) {
        nx -= 3;
        bank_off = 3u;
    } else if (p1_btn & NES_BTN_RIGHT) {
        nx += 3;
        bank_off = 6u;
    }
    if (p1_btn & NES_BTN_UP) {
        ny -= 2;
        pitch = 1u;
    } else if (p1_btn & NES_BTN_DOWN) {
        ny += 2;
        pitch = 2u;
    }

    g_wst.p1_gx = (int16_t)clamp_i(nx, WIDE_MIN_GX, WIDE_MAX_GX);
    g_wst.p1_y = (uint8_t)clamp_i(ny, WIDE_MIN_Y, WIDE_MAX_Y);
    g_wst.p1_pose = (uint8_t)(pitch + bank_off);

    int rx = 0, ry = 0;
    read_reticle_offset(g_wst.p1_pose, &rx, &ry);
    int tgt_rx = clamp_i((int)g_wst.p1_gx + rx, -144, 392);
    int tgt_ry = clamp_i((int)g_wst.p1_y + ry, 20, 216);
    g_wst.ret_gx = (int16_t)step_toward((int)g_wst.ret_gx, tgt_rx, 3);
    g_wst.ret_y = (uint8_t)step_toward((int)g_wst.ret_y, tgt_ry, 2);

    g_sb.ram[AB_RAM_POSE] = g_wst.p1_pose;
    g_sb.ram[AB_RAM_PLAYER_X] = g_wst.p1_y;

    /* 16-bit Lock-On across full 560px horizon */
    int8_t best_lock = -1;
    wide_playfield_find_closest_enemy((int)g_wst.ret_gx + 4, (int)g_wst.ret_y + 4, 14, &best_lock);
    g_wst.locked_slot = best_lock;
    if (best_lock >= 0) {
        uint16_t lbase = (uint16_t)(AB_ENEMY_BASE + (uint16_t)best_lock * AB_ENEMY_STRIDE);
        if ((g_sb.ram[lbase] & 0x40u) == 0u) {
            g_sb.ram[lbase] |= 0x40u;
            wide_playfield_queue_sfx(0x09u);
        }
    }

    /* 16-bit Vulcan cannon */
    if ((p1_btn & NES_BTN_A) != 0u && g_wst.vulcan_cooldown == 0u) {
        g_wst.vulcan_cooldown = 4u;
        int tx = (int)g_wst.ret_gx + 4;
        int ty = (int)g_wst.ret_y + 4;
        spawn_vulcan_tracer((int)g_wst.p1_gx - 6, (int)g_wst.p1_y + 4, tx - 3, ty);
        spawn_vulcan_tracer((int)g_wst.p1_gx + 6, (int)g_wst.p1_y + 4, tx + 3, ty);
        wide_playfield_queue_sfx(0x08u);
        int8_t hit = -1;
        if (wide_playfield_find_closest_enemy(tx, ty, 14, &hit)) {
            kill_enemy_slot_wide((uint8_t)hit, 2000u);
        }
    }

    /* 16-bit Homing Missiles */
    const SkyburnerCheatConfig *cc = cheats_get_config();
    if ((p1_trig & NES_BTN_B) != 0u && g_wst.missile_cooldown == 0u && g_sb.ram[AB_RAM_MISSILES] > 0u) {
        for (size_t i = 0; i < SKYBURNER_WIDE_MAX_MISSILES; ++i) {
            SkyburnerWideMissile *m = &g_wst.missiles[i];
            if (m->active) continue;
            int sx = (int)g_wst.p1_gx + ((g_wst.missile_side & 1u) ? 8 : -8);
            int sy = (int)g_wst.p1_y + 6;
            m->active = true;
            m->start_x = (int16_t)clamp_i(sx, -152, 407);
            m->start_y = (uint8_t)clamp_i(sy, 0, NES_PPU_HEIGHT - 1);
            m->x = m->start_x;
            m->y = m->start_y;
            m->age = 0u;
            m->max_age = 10u;
            if (g_wst.locked_slot >= 0) {
                int16_t ex = 0, ey = 0;
                if (wide_playfield_get_enemy_pos((uint8_t)g_wst.locked_slot, &ex, &ey)) {
                    m->homing = true;
                    m->target_slot = (uint8_t)g_wst.locked_slot;
                    m->target_x = ex;
                    m->target_y = (uint8_t)clamp_i((int)ey, 0, NES_PPU_HEIGHT - 1);
                } else {
                    m->homing = false;
                    m->target_slot = 0u;
                    m->target_x = (int16_t)clamp_i((int)g_wst.ret_gx + 4, -152, 407);
                    m->target_y = (uint8_t)clamp_i((int)g_wst.ret_y + 4, 0, NES_PPU_HEIGHT - 1);
                }
            } else {
                m->homing = false;
                m->target_slot = 0u;
                m->target_x = (int16_t)clamp_i((int)g_wst.ret_gx + 4, -152, 407);
                m->target_y = (uint8_t)clamp_i((int)g_wst.ret_y + 4, 0, NES_PPU_HEIGHT - 1);
            }
            g_wst.missile_side ^= 1u;
            g_wst.missile_cooldown = 10u;
            if (!cc || !cc->infinite_missiles) {
                g_sb.ram[AB_RAM_MISSILES]--;
            }
            wide_playfield_queue_sfx(0x07u);
            break;
        }
    }

    /* 16-bit player collision (respects invulnerability cheat) */
    if ((!cc || !cc->invulnerable) &&
        detect_wide_p1_hit(g_wst.p1_gx, g_wst.p1_y, g_wst.p1_pose)) {
        g_sb.ram[AB_RAM_HIT_STATE] = 0x82u;
    }
}

PpuWideBgMode wide_playfield_ppu_bg_mode(int scanline) {
    (void)scanline;
    if (!g_wide_enabled || !g_sb.rom.prg || !g_sb.rom.verified_japan_rev) {
        return PPU_WIDE_BG_NONE;
    }
    uint8_t demo = g_sb.ram[AB_RAM_DEMO_FLAG];
    uint8_t bank = g_sb.ram[AB_RAM_PRG_BANK];
    uint8_t stage = g_sb.ram[AB_RAM_STAGE];
    if (demo != 0u || bank != 6u || stage >= 24u) {
        return PPU_WIDE_BG_CENTERED_EDGE;
    }
    /* Canyon stages (Stage 9 -> idx 8, Stage 18 -> idx 17) use 512px vertical-mirrored canyon walls */
    if (stage == 8u || stage == 17u) {
        return PPU_WIDE_BG_CANYON_512;
    }
    /* Carrier takeoff / ending / active combat / refuel tile cleanly across 560px */
    return PPU_WIDE_BG_SEAMLESS_TILE;
}

static void put_wide_px(uint32_t *fb, int wx, int y, uint32_t argb) {
    if ((unsigned)wx >= SKYBURNER_WIDE_WIDTH || (unsigned)y >= NES_PPU_HEIGHT) return;
    fb[y * SKYBURNER_WIDE_WIDTH + wx] = argb;
}

static void draw_chr_sprite_8x16_wide(uint32_t *fb, int sx, int sy, uint8_t tile,
                                      bool hflip, bool vflip, const uint32_t pal[4]) {
    uint16_t bank = (tile & 1u) ? 0x1000u : 0x0000u;
    for (int row = 0; row < 16; ++row) {
        int dy = sy + row;
        if ((unsigned)dy >= NES_PPU_HEIGHT) continue;
        int src_row = vflip ? (15 - row) : row;
        uint8_t t_idx = (uint8_t)((tile & 0xFEu) + ((src_row >= 8) ? 1u : 0u));
        uint16_t addr = (uint16_t)(bank | ((uint16_t)t_idx << 4) | (uint16_t)(src_row & 7));
        uint8_t lo = sunsoft4_read_chr(&g_sb.mapper, &g_sb.rom, addr);
        uint8_t hi = sunsoft4_read_chr(&g_sb.mapper, &g_sb.rom, (uint16_t)(addr + 8u));
        for (int col = 0; col < 8; ++col) {
            int dx = sx + col;
            if ((unsigned)dx >= SKYBURNER_WIDE_WIDTH) continue;
            int src_col = hflip ? (7 - col) : col;
            int bit = 7 - src_col;
            uint8_t c = (uint8_t)(((lo >> bit) & 1u) | (((hi >> bit) & 1u) << 1));
            if (c != 0u) {
                fb[dy * SKYBURNER_WIDE_WIDTH + dx] = pal[c];
            }
        }
    }
}

static void read_sprite_palette(uint8_t pal_idx, uint32_t out_pal[4]) {
    uint8_t base = (uint8_t)(0x10u | ((pal_idx & 3u) << 2));
    out_pal[0] = 0u;
    for (uint8_t c = 1u; c < 4u; ++c) {
        out_pal[c] = ppu_ntsc_color(g_sb.ppu.palette[(base + c) & 0x1Fu]);
    }
}

static void draw_b0_metasprite_list(uint32_t *fb, const uint8_t *b0, uint16_t ptr,
                                    int cx, int cy, uint8_t hflip_xor, const uint32_t *pal_override) {
    if (ptr < 0x8000u || ptr >= 0xBFF0u) return;
    const uint8_t *rec = b0 + (ptr - 0x8000u);
    uint8_t count = rec[0];
    if (count > 16u) count = 16u;
    for (uint8_t i = 0; i < count; ++i) {
        int8_t oy = (int8_t)rec[1u + i * 4u];
        uint8_t tile = rec[2u + i * 4u];
        uint8_t attr = rec[3u + i * 4u] ^ hflip_xor;
        int8_t ox = (int8_t)rec[4u + i * 4u];
        bool hflip = (attr & 0x40u) != 0u;
        bool vflip = (attr & 0x80u) != 0u;
        uint32_t pal[4];
        if (pal_override) {
            memcpy(pal, pal_override, sizeof(pal));
        } else {
            read_sprite_palette((uint8_t)(attr & 3u), pal);
        }
        draw_chr_sprite_8x16_wide(fb, cx + (int)ox, cy + (int)oy + 1, tile, hflip, vflip, pal);
    }
}

static void draw_lock_brackets_wide(uint32_t *fb, int wx, int wy) {
    uint32_t pal[4];
    read_sprite_palette(3u, pal);
    draw_chr_sprite_8x16_wide(fb, wx - 9, wy - 16, 0x10u, false, false, pal);
    draw_chr_sprite_8x16_wide(fb, wx + 1, wy - 16, 0x10u, true, false, pal);
    draw_chr_sprite_8x16_wide(fb, wx - 9, wy + 2, 0x10u, false, true, pal);
    draw_chr_sprite_8x16_wide(fb, wx + 1, wy + 2, 0x10u, true, true, pal);
}

static void draw_player_jet_and_flames_wide(uint32_t *fb) {
    const uint8_t *b7 = g_sb.rom.prg + 7u * 16384u;
    const uint8_t *b6 = g_sb.rom.prg + 6u * 16384u;
    uint8_t pose = g_wst.p1_pose;
    if (pose > 8u) pose = 0u;

    uint16_t ptr_off = (uint16_t)((0xCF86u - 0xC000u) + (uint16_t)pose * 2u);
    uint16_t ptr = (uint16_t)b7[ptr_off] | ((uint16_t)b7[ptr_off + 1u] << 8);
    if (ptr < 0xC000u || ptr >= 0xFFF0u) return;

    uint8_t dy_sub = b7[(0xD276u - 0xC000u) + pose];
    uint8_t dx_sub = b7[(0xD287u - 0xC000u) + pose];
    int base_y = (int)g_wst.p1_y - (int)dy_sub;
    int base_x = (int)g_wst.p1_gx + SKYBURNER_WIDE_OFFSET_X - (int)dx_sub;

    uint32_t jet_pal[4];
    read_sprite_palette((uint8_t)(g_sb.ram[0x00B3u] & 3u), jet_pal);

    const uint8_t *rec = b7 + (ptr - 0xC000u);
    uint8_t count = rec[0];
    if (count > 16u) count = 16u;
    for (uint8_t i = 0; i < count; ++i) {
        uint8_t oy = rec[1u + i * 3u];
        uint8_t tile = rec[2u + i * 3u];
        uint8_t adx = rec[3u + i * 3u];
        bool hflip = (adx & 0x40u) != 0u;
        bool vflip = (adx & 0x80u) != 0u;
        int sx = base_x + (int)(adx & 0x3Fu);
        int sy = base_y + (int)oy + 1;
        draw_chr_sprite_8x16_wide(fb, sx, sy, tile, hflip, vflip, jet_pal);
    }

    /* Afterburner flames from Bank 6 $9639..$968E */
    if (g_sb.ram[AB_RAM_FLAME_FLAG] != 0u && (g_sb.ram[0x00F9u] & 2u) == 0u) {
        uint32_t flame_pal[4];
        read_sprite_palette(1u, flame_pal);
        uint8_t f0a = b6[(0x9639u - 0x8000u) + pose];
        uint8_t f0x = b6[(0x964Au - 0x8000u) + pose];
        uint8_t f0t = b6[(0x965Bu - 0x8000u) + pose];
        draw_chr_sprite_8x16_wide(fb, base_x + (int)f0x, base_y + (int)(f0a & 0x3Fu) + 1,
                                  f0t, (f0a & 0x40u) != 0u, (f0a & 0x80u) != 0u, flame_pal);

        uint8_t f1a = b6[(0x966Cu - 0x8000u) + pose];
        uint8_t f1x = b6[(0x967Du - 0x8000u) + pose];
        uint8_t f1t = b6[(0x968Eu - 0x8000u) + pose];
        draw_chr_sprite_8x16_wide(fb, base_x + (int)f1x, base_y + (int)(f1a & 0x3Fu) + 1,
                                  f1t, (f1a & 0x40u) != 0u, (f1a & 0x80u) != 0u, flame_pal);
    }
}

void wide_playfield_composite_560x240(const uint32_t *bg_560x240,
                                      const uint32_t *ppu_256x240,
                                      uint32_t *dst_560x240) {
    if (!dst_560x240 || !ppu_256x240) return;
    if (bg_560x240) {
        memcpy(dst_560x240, bg_560x240, (size_t)SKYBURNER_WIDE_WIDTH * NES_PPU_HEIGHT * sizeof(uint32_t));
    } else {
        for (int y = 0; y < NES_PPU_HEIGHT; ++y) {
            uint32_t *dst_row = dst_560x240 + y * SKYBURNER_WIDE_WIDTH;
            const uint32_t *src_row = ppu_256x240 + y * NES_PPU_WIDTH;
            for (int x = 0; x < SKYBURNER_WIDE_OFFSET_X; ++x) dst_row[x] = src_row[8];
            memcpy(dst_row + SKYBURNER_WIDE_OFFSET_X, src_row, NES_PPU_WIDTH * sizeof(uint32_t));
            for (int x = SKYBURNER_WIDE_OFFSET_X + NES_PPU_WIDTH; x < SKYBURNER_WIDE_WIDTH; ++x) {
                dst_row[x] = src_row[NES_PPU_WIDTH - 9];
            }
        }
    }

    if (!g_wide_enabled || !g_sb.rom.prg || !g_sb.rom.chr || !g_sb.rom.verified_japan_rev) {
        return;
    }

    if (!g_wst.active_flight) {
        /* Non-flight scenes (title, takeoff, refuel, canyon, pause, crash, ending):
           composite centered 256x240 frame directly onto the 560x240 wide canvas */
        uint8_t stage = g_sb.ram[AB_RAM_STAGE];
        bool in_gp_stage = (g_sb.ram[AB_RAM_DEMO_FLAG] == 0u &&
                            g_sb.ram[AB_RAM_PRG_BANK] == 6u &&
                            stage < 24u);
        bool is_canyon = (in_gp_stage && (stage == 8u || stage == 17u));
        if (!is_canyon) {
            bool skip_left8 = (in_gp_stage && (g_sb.ppu.ppumask & 0x02u) == 0u);
            for (int y = 0; y < NES_PPU_HEIGHT; ++y) {
                if (skip_left8) {
                    memcpy(dst_560x240 + y * SKYBURNER_WIDE_WIDTH + SKYBURNER_WIDE_OFFSET_X + 8,
                           ppu_256x240 + y * NES_PPU_WIDTH + 8,
                           (NES_PPU_WIDTH - 8u) * sizeof(uint32_t));
                } else {
                    memcpy(dst_560x240 + y * SKYBURNER_WIDE_WIDTH + SKYBURNER_WIDE_OFFSET_X,
                           ppu_256x240 + y * NES_PPU_WIDTH,
                           NES_PPU_WIDTH * sizeof(uint32_t));
                }
            }
        } else {
            /* Canyon keeps the 512px canyon walls and shifts the centered 256px OAM/player area */
            int spr_h = (g_sb.ppu.ppuctrl & 0x20u) ? 16 : 8;
            for (int i = 63; i >= 0; --i) {
                uint8_t y0 = g_sb.ppu.oam[i * 4];
                if (y0 >= 0xEFu) continue;
                uint8_t tile = g_sb.ppu.oam[i * 4 + 1];
                uint8_t attr = g_sb.ppu.oam[i * 4 + 2];
                uint8_t x0 = g_sb.ppu.oam[i * 4 + 3];
                uint32_t pal[4];
                read_sprite_palette((uint8_t)(attr & 3u), pal);
                if (spr_h == 16) {
                    draw_chr_sprite_8x16_wide(dst_560x240, (int)x0 + SKYBURNER_WIDE_OFFSET_X,
                                              (int)y0 + 1, tile,
                                              (attr & 0x40u) != 0u, (attr & 0x80u) != 0u, pal);
                }
            }
        }
        if (coop_is_enabled()) {
            coop_composite_wide_560x240(dst_560x240);
        }
        return;
    }

    if ((g_sb.ppu.ppumask & 0x10u) == 0u) {
        return;
    }

    const uint8_t *b0 = g_sb.rom.prg;
    uint16_t b0_meta_tbl = (uint16_t)b0[0x95C4u - 0x8000u] |
                           ((uint16_t)b0[0x95C5u - 0x8000u] << 8);
    if (b0_meta_tbl >= 0x8000u && b0_meta_tbl <= 0xBFFEu) {
        /* 1. Draw all 6 Enemy Slots at full 16-bit X across 560px */
        for (int s = (int)AB_ENEMY_SLOT_COUNT - 1; s >= 0; --s) {
            uint16_t base = (uint16_t)(AB_ENEMY_BASE + (uint16_t)s * AB_ENEMY_STRIDE);
            uint8_t flags = g_sb.ram[base];
            if ((flags & 0x80u) == 0u) continue;
            int16_t ey = read_s16_le((uint16_t)(base + 0x1Au));
            int16_t ex = read_s16_le((uint16_t)(base + 0x1Cu));
            int wx = (int)ex + SKYBURNER_WIDE_OFFSET_X;
            int wy = (int)ey;
            if (wx < -32 || wx > SKYBURNER_WIDE_WIDTH + 32 || wy < -32 || wy > NES_PPU_HEIGHT + 32) {
                continue;
            }

            if ((flags & 0x20u) != 0u) {
                /* Enemy radar / distant marker tile */
                uint32_t rpal[4];
                read_sprite_palette(1u, rpal);
                draw_chr_sprite_8x16_wide(dst_560x240, (wx >> 3) + 203, (wy >> 3) + 15,
                                          0x14u, false, false, rpal);
            }

            uint8_t type_idx = (flags & 0x01u) ? 1u : g_sb.ram[base + 0x09u];
            uint32_t tptr_off32 = (uint32_t)(b0_meta_tbl - 0x8000u) + (uint32_t)type_idx * 2u;
            if (tptr_off32 >= 0x3FFFu) continue;
            uint16_t tptr_off = (uint16_t)tptr_off32;
            uint16_t tptr = (uint16_t)b0[tptr_off] | ((uint16_t)b0[tptr_off + 1u] << 8);
            if (tptr < 0x8000u || tptr > 0xBFFEu) continue;

            uint8_t frame_idx = g_sb.ram[base + 0x0Au];
            if ((flags & 0x08u) != 0u) {
                uint8_t exp_base = b0[(0x8173u - 0x8000u) + (frame_idx & 7u)];
                uint8_t sub = (g_sb.ram[base + 0x04u] >> 4) & 3u;
                frame_idx = b0[(0x817Au - 0x8000u) + ((exp_base + sub) & 0x1Fu)];
            }
            uint32_t fptr_off32 = (uint32_t)(tptr - 0x8000u) + (uint32_t)frame_idx * 2u;
            if (fptr_off32 >= 0x3FFFu) continue;
            uint16_t fptr_off = (uint16_t)fptr_off32;
            uint16_t fptr = (uint16_t)b0[fptr_off] | ((uint16_t)b0[fptr_off + 1u] << 8);
            if (fptr < 0x8000u || fptr > 0xBFFEu) continue;

            uint8_t orient = (flags & 0x01u) ? 0u : (g_sb.ram[base + 0x08u] & 0x0Fu);
            uint32_t sptr_off32 = (uint32_t)(fptr - 0x8000u) + (uint32_t)orient * 2u;
            if (sptr_off32 >= 0x3FFFu) continue;
            uint16_t sptr_off = (uint16_t)sptr_off32;
            uint16_t sptr = (uint16_t)b0[sptr_off] | ((uint16_t)b0[sptr_off + 1u] << 8);
            if (sptr < 0x8000u || sptr > 0xBFF0u) continue;

            uint8_t hflip_xor = g_sb.ram[0x0500u + (uint16_t)s * AB_ENEMY_STRIDE];
            draw_b0_metasprite_list(dst_560x240, b0, sptr, wx, wy, hflip_xor, NULL);

            if ((flags & 0x40u) != 0u) {
                draw_lock_brackets_wide(dst_560x240, wx, wy);
            }
        }
    }

    /* 2. Draw Boss Projectile ($04C0) */
    if ((g_sb.ram[AB_RAM_BOSS_PROJ_BASE] & 0x80u) != 0u) {
        int16_t by = read_s16_le(0x04DAu);
        int16_t bx = read_s16_le(0x04DCu);
        uint8_t bidx = (uint8_t)(g_sb.ram[0x04CDu] >> 4);
        uint8_t bbase = b0[(0x8950u - 0x8000u) + (bidx & 0x0Fu)];
        uint8_t btype = (uint8_t)(bbase | (g_sb.ram[0x04C1u] & 0x02u));
        uint32_t boff = (0xB104u - 0x8000u) + (uint32_t)btype;
        if (boff + 1u < 16384u) {
            uint16_t bptr = (uint16_t)b0[boff] | ((uint16_t)b0[boff + 1u] << 8);
            if (bptr >= 0x8000u && bptr <= 0xBFF0u) {
                draw_b0_metasprite_list(dst_560x240, b0, bptr, (int)bx + SKYBURNER_WIDE_OFFSET_X, (int)by, 0x01u, NULL);
            }
        }
    }

    /* 3. Draw P1 Vulcan tracers */
    for (size_t i = 0; i < SKYBURNER_WIDE_MAX_VULCAN; ++i) {
        const SkyburnerWideVulcanShot *v = &g_wst.vulcan[i];
        if (!v->active) continue;
        int vx = (int)v->x + SKYBURNER_WIDE_OFFSET_X;
        put_wide_px(dst_560x240, vx, (int)v->y, 0xFFFFFEFFu);
        put_wide_px(dst_560x240, vx + 1, (int)v->y, 0xFFFFD840u);
        put_wide_px(dst_560x240, vx, (int)v->y + 1, 0xFFEA9E22u);
    }

    /* 4. Draw P1 Homing Missiles */
    for (size_t i = 0; i < SKYBURNER_WIDE_MAX_MISSILES; ++i) {
        const SkyburnerWideMissile *m = &g_wst.missiles[i];
        if (!m->active) continue;
        int mx = (int)m->x + SKYBURNER_WIDE_OFFSET_X;
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                uint32_t c = (dx == 0 && dy == 0) ? 0xFFFFFEFFu : 0xFFEA9E22u;
                put_wide_px(dst_560x240, mx + dx, (int)m->y + dy, c);
            }
        }
        put_wide_px(dst_560x240, mx, (int)m->y + 2, 0xFFB53120u);
    }

    /* 5. Draw P2 Wingman if 2-Jet Co-op is active */
    if (coop_is_enabled()) {
        coop_composite_wide_560x240(dst_560x240);
    }

    /* 6. Draw P1 Reticle */
    {
        uint32_t rpal[4];
        read_sprite_palette(3u, rpal);
        draw_chr_sprite_8x16_wide(dst_560x240, (int)g_wst.ret_gx + SKYBURNER_WIDE_OFFSET_X,
                                  (int)g_wst.ret_y + 1, 0x24u, false, false, rpal);
    }

    /* 7. Draw P1 Jet & Afterburner flames */
    draw_player_jet_and_flames_wide(dst_560x240);

    /* 8. Overlay HUD timer banner sprites (if active) centered on canvas */
    if (g_sb.ram[AB_RAM_HUD_TIMER] != 0u) {
        int spr_h = (g_sb.ppu.ppuctrl & 0x20u) ? 16 : 8;
        for (int i = 63; i >= 0; --i) {
            uint8_t y0 = g_sb.ppu.oam[i * 4];
            if (y0 >= 0xEFu) continue;
            uint8_t tile = g_sb.ppu.oam[i * 4 + 1];
            uint8_t attr = g_sb.ppu.oam[i * 4 + 2];
            uint8_t x0 = g_sb.ppu.oam[i * 4 + 3];
            uint32_t pal[4];
            read_sprite_palette((uint8_t)(attr & 3u), pal);
            if (spr_h == 16) {
                draw_chr_sprite_8x16_wide(dst_560x240, (int)x0 + SKYBURNER_WIDE_OFFSET_X,
                                          (int)y0 + 1, tile,
                                          (attr & 0x40u) != 0u, (attr & 0x80u) != 0u, pal);
            }
        }
    }
}
