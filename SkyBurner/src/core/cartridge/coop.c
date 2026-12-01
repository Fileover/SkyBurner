#include "coop.h"
#include "cheats.h"
#include "controller_input.h"
#include "machine.h"
#include "mapper_sunsoft4.h"
#include "ppu.h"

#include <stdlib.h>
#include <string.h>

/*
 * Verified After Burner (Japan) RAM layout used here:
 * - $00B4 (AB_RAM_PLAYER_X in cheats.h) = vertical screen Y
 * - $00B5 (AB_RAM_PLAYER_Y in cheats.h) = horizontal screen X
 * - $00B0 = pose 0..8 (flight), 9..16 (crash)
 * - $0607 bit 7 (0x80) = autopilot active (takeoff/refuel/stage clear)
 * - 6 enemy slots at $0400 + slot*0x20: +0x00 flags (bit 2 = trigger explosion),
 *   +0x0D z-depth, +0x1A/+0x1B screen Y, +0x1C/+0x1D screen X
 * - Boss projectile at $04C0: flags $04C0, depth $04CD, screen Y $04DA/$04DB, X $04DC/$04DD
 * - Shared 32-bit LE score at $0658..$065B; stage kills at $066F.
 */
#define AB_RAM_POSE            0x00B0u
#define AB_RAM_AUTOPILOT       0x0607u
#define AB_ENEMY_SLOT_COUNT    6u
#define AB_ENEMY_STRIDE        0x20u
#define AB_ENEMY_BASE          0x0400u
#define AB_BOSS_PROJ_BASE      0x04C0u

#define P2_MIN_X               28
#define P2_MAX_X               228
#define P2_MIN_Y               48
#define P2_MAX_Y               186

static SkyburnerCoopConfig g_coop_cfg = { false, SB_COOP_LIVES_SHARED };
static SkyburnerCoopState g_coop_st;

static uint8_t clamp_u8(int v, int lo, int hi) {
    if (v < lo) return (uint8_t)lo;
    if (v > hi) return (uint8_t)hi;
    return (uint8_t)v;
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

static uint32_t fnv1a_byte(uint32_t h, uint8_t b) {
    h ^= b;
    h *= 0x01000193u;
    return h;
}

static void add_shared_guest_score(uint32_t points) {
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

static bool get_enemy_screen_pos(uint8_t slot, uint8_t *out_x, uint8_t *out_y) {
    if (slot >= AB_ENEMY_SLOT_COUNT) return false;
    uint16_t base = (uint16_t)(AB_ENEMY_BASE + (uint16_t)slot * AB_ENEMY_STRIDE);
    uint8_t flags = g_sb.ram[base];
    if ((flags & 0x80u) == 0u || (flags & 0x1Cu) != 0u) {
        return false;
    }
    if (g_sb.ram[base + 0x1Bu] != 0u || g_sb.ram[base + 0x1Du] != 0u) {
        return false;
    }
    if (out_y) *out_y = g_sb.ram[base + 0x1Au];
    if (out_x) *out_x = g_sb.ram[base + 0x1Cu];
    return true;
}

static void kill_enemy_slot(uint8_t slot, uint32_t points) {
    if (slot >= AB_ENEMY_SLOT_COUNT) return;
    uint16_t base = (uint16_t)(AB_ENEMY_BASE + (uint16_t)slot * AB_ENEMY_STRIDE);
    uint8_t flags = g_sb.ram[base];
    if ((flags & 0x80u) == 0u || (flags & 0x1Cu) != 0u) return;
    /* Bit 2 (0x04) tells Bank 2 enemy updater ($8029) to detonate and increment $066F. */
    g_sb.ram[base] = (uint8_t)(flags | 0x04u);
    g_coop_st.kills++;
    g_coop_st.score += points;
    add_shared_guest_score(points);
}

static int8_t find_closest_lock_enemy(int rx, int ry, int radius) {
    int best_dist = radius * radius + 1;
    int8_t best_slot = -1;
    for (uint8_t s = 0; s < AB_ENEMY_SLOT_COUNT; ++s) {
        uint8_t ex = 0, ey = 0;
        if (!get_enemy_screen_pos(s, &ex, &ey)) continue;
        int dx = (int)ex - rx;
        int dy = (int)ey - ry;
        if (abs_i(dx) > radius || abs_i(dy) > radius) continue;
        int d2 = dx * dx + dy * dy;
        if (d2 < best_dist) {
            best_dist = d2;
            best_slot = (int8_t)s;
        }
    }
    return best_slot;
}

static void clear_projectiles(void) {
    memset(g_coop_st.vulcan, 0, sizeof(g_coop_st.vulcan));
    memset(g_coop_st.missiles_in_flight, 0, sizeof(g_coop_st.missiles_in_flight));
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

static void spawn_vulcan_tracer(int x0, int y0, int tx, int ty) {
    for (size_t i = 0; i < SKYBURNER_COOP_MAX_VULCAN; ++i) {
        SkyburnerP2VulcanShot *v = &g_coop_st.vulcan[i];
        if (!v->active) {
            v->active = true;
            v->start_x = clamp_u8(x0, 0, NES_PPU_WIDTH - 1);
            v->start_y = clamp_u8(y0, 0, NES_PPU_HEIGHT - 1);
            v->x = v->start_x;
            v->y = v->start_y;
            v->target_x = clamp_u8(tx, 0, NES_PPU_WIDTH - 1);
            v->target_y = clamp_u8(ty, 0, NES_PPU_HEIGHT - 1);
            v->age = 0;
            v->max_age = 8;
            return;
        }
    }
}

static void update_projectiles(void) {
    for (size_t i = 0; i < SKYBURNER_COOP_MAX_VULCAN; ++i) {
        SkyburnerP2VulcanShot *v = &g_coop_st.vulcan[i];
        if (!v->active) continue;
        v->age++;
        if (v->age >= v->max_age) {
            v->active = false;
            continue;
        }
        int num = (int)v->age;
        int den = (int)v->max_age;
        v->x = clamp_u8((int)v->start_x + ((int)v->target_x - (int)v->start_x) * num / den,
                        0, NES_PPU_WIDTH - 1);
        v->y = clamp_u8((int)v->start_y + ((int)v->target_y - (int)v->start_y) * num / den,
                        0, NES_PPU_HEIGHT - 1);
    }

    for (size_t i = 0; i < SKYBURNER_COOP_MAX_MISSILES; ++i) {
        SkyburnerP2Missile *m = &g_coop_st.missiles_in_flight[i];
        if (!m->active) continue;
        m->age++;
        if (m->homing) {
            uint8_t ex = 0, ey = 0;
            if (get_enemy_screen_pos(m->target_slot, &ex, &ey)) {
                m->target_x = ex;
                m->target_y = ey;
            }
        }
        int num = (int)m->age;
        int den = (int)m->max_age;
        m->x = clamp_u8((int)m->start_x + ((int)m->target_x - (int)m->start_x) * num / den,
                        0, NES_PPU_WIDTH - 1);
        m->y = clamp_u8((int)m->start_y + ((int)m->target_y - (int)m->start_y) * num / den,
                        0, NES_PPU_HEIGHT - 1);
        if (m->age >= m->max_age) {
            if (m->homing) {
                kill_enemy_slot(m->target_slot, 5000u);
            } else {
                int8_t hit = find_closest_lock_enemy((int)m->target_x, (int)m->target_y, 16);
                if (hit >= 0) {
                    kill_enemy_slot((uint8_t)hit, 5000u);
                }
            }
            m->active = false;
        }
    }
}

static bool detect_p2_threat_hit(uint8_t p2x, uint8_t p2y) {
    for (uint8_t s = 0; s < AB_ENEMY_SLOT_COUNT; ++s) {
        uint16_t base = (uint16_t)(AB_ENEMY_BASE + (uint16_t)s * AB_ENEMY_STRIDE);
        uint8_t flags = g_sb.ram[base];
        if ((flags & 0x81u) != 0x81u || (flags & 0x1Cu) != 0u) continue;
        uint8_t depth = g_sb.ram[base + 0x0Du];
        if (depth < 0x30u || depth >= 0x50u) continue;
        if (g_sb.ram[base + 0x1Bu] != 0u || g_sb.ram[base + 0x1Du] != 0u) continue;
        int ey = (int)g_sb.ram[base + 0x1Au];
        int ex = (int)g_sb.ram[base + 0x1Cu];
        if (abs_i(ey - (int)p2y) <= 12 && abs_i(ex - (int)p2x) <= 14) {
            return true;
        }
    }

    uint8_t bflags = g_sb.ram[AB_BOSS_PROJ_BASE];
    if ((bflags & 0x80u) != 0u) {
        uint8_t bdepth = g_sb.ram[0x04CDu];
        if (bdepth >= 0x81u && bdepth <= 0x87u &&
            g_sb.ram[0x04DBu] == 0u && g_sb.ram[0x04DDu] == 0u) {
            int py = (int)g_sb.ram[0x04DAu];
            int px = (int)g_sb.ram[0x04DCu];
            if (abs_i(py - (int)p2y) <= 12 && abs_i(px - (int)p2x) <= 14) {
                return true;
            }
        }
    }
    return false;
}

void coop_init(void) {
    g_coop_cfg.enabled = false;
    g_coop_cfg.lives_policy = SB_COOP_LIVES_SHARED;
    coop_reset_runtime();
}

void coop_reset_runtime(void) {
    memset(&g_coop_st, 0, sizeof(g_coop_st));
    g_coop_st.state = SB_P2_INACTIVE;
    g_coop_st.prev_stage = 0xFFu;
    g_coop_st.locked_enemy_slot = -1;
}

bool coop_set_enabled(bool enabled) {
    if (enabled && g_sb.rom.prg && !g_sb.rom.verified_japan_rev) {
        return false;
    }
    if (g_coop_cfg.enabled != enabled) {
        g_coop_cfg.enabled = enabled;
        coop_reset_runtime();
    }
    return true;
}

bool coop_is_enabled(void) {
    return g_coop_cfg.enabled;
}

void coop_set_lives_policy(SkyburnerCoopLivesPolicy policy) {
    if (policy != SB_COOP_LIVES_SHARED && policy != SB_COOP_LIVES_INDEPENDENT) {
        policy = SB_COOP_LIVES_SHARED;
    }
    g_coop_cfg.lives_policy = policy;
}

SkyburnerCoopLivesPolicy coop_get_lives_policy(void) {
    return g_coop_cfg.lives_policy;
}

const SkyburnerCoopConfig *coop_get_config(void) {
    return &g_coop_cfg;
}

const SkyburnerCoopState *coop_get_state(void) {
    return &g_coop_st;
}

void coop_restore_state(const SkyburnerCoopState *st) {
    if (!st) return;
    g_coop_st = *st;
}

uint32_t coop_config_hash(void) {
    if (!g_coop_cfg.enabled) return 0u;
    uint32_t h = 0x811C9DC5u;
    h = fnv1a_byte(h, 0x2Au);
    h = fnv1a_byte(h, 1u);
    h = fnv1a_byte(h, (uint8_t)g_coop_cfg.lives_policy);
    if (h == 0u) h = 1u;
    return h;
}

void coop_step_frame(void) {
    if (!g_coop_cfg.enabled || !g_sb.rom.prg || !g_sb.rom.verified_japan_rev) {
        return;
    }

    uint8_t demo = g_sb.ram[AB_RAM_DEMO_FLAG];
    uint8_t bank = g_sb.ram[AB_RAM_PRG_BANK];
    uint8_t stage = g_sb.ram[AB_RAM_STAGE];
    bool in_gameplay = (demo == 0u && bank == 6u && stage < 25u);
    if (!in_gameplay) {
        if (g_coop_st.state != SB_P2_INACTIVE) {
            coop_reset_runtime();
        }
        return;
    }

    if ((g_sb.ram[AB_RAM_PAUSE_HUD_FLAG] & 0x80u) != 0u) {
        return;
    }

    uint8_t p1_y = g_sb.ram[AB_RAM_PLAYER_X];
    uint8_t p1_x = g_sb.ram[AB_RAM_PLAYER_Y];
    uint8_t p1_pose = g_sb.ram[AB_RAM_POSE];
    uint8_t p1_missiles = g_sb.ram[AB_RAM_MISSILES];
    bool autopilot = (g_sb.ram[AB_RAM_AUTOPILOT] & 0x80u) != 0u;
    const SkyburnerCheatConfig *cc = cheats_get_config();

    if (stage != g_coop_st.prev_stage) {
        bool fresh_start = (g_coop_st.prev_stage == 0xFFu);
        int rx = 0, ry = 0;
        read_reticle_offset(0u, &rx, &ry);
        g_coop_st.x = clamp_u8((int)p1_x + 42, 36, 220);
        g_coop_st.y = clamp_u8((int)p1_y + 10, 52, 176);
        g_coop_st.pose = 0u;
        g_coop_st.reticle_x = clamp_u8((int)g_coop_st.x + rx, 8, 240);
        g_coop_st.reticle_y = clamp_u8((int)g_coop_st.y + ry, 24, 210);
        g_coop_st.invuln_timer = 90u;
        g_coop_st.vulcan_cooldown = 0u;
        g_coop_st.missile_cooldown = 0u;
        g_coop_st.locked_enemy_slot = -1;
        g_coop_st.lock_flash_timer = 0u;
        clear_projectiles();
        if (fresh_start) {
            g_coop_st.state = SB_P2_ALIVE;
            g_coop_st.lives = 3u;
            g_coop_st.missiles = 70u;
            g_coop_st.kills = 0u;
            g_coop_st.score = 0u;
        } else if (g_coop_st.state == SB_P2_DOWN) {
            uint8_t shared_l = g_sb.ram[AB_RAM_LIVES];
            if (g_coop_cfg.lives_policy == SB_COOP_LIVES_INDEPENDENT) {
                g_coop_st.state = SB_P2_ALIVE;
                g_coop_st.lives = 1u;
                g_coop_st.missiles = 70u;
            } else if (shared_l > 0u) {
                g_coop_st.state = SB_P2_ALIVE;
                g_coop_st.lives = shared_l;
                g_coop_st.missiles = 70u;
            }
        } else {
            g_coop_st.state = SB_P2_ALIVE;
            if (stage == 4u || p1_missiles > g_coop_st.missiles) {
                g_coop_st.missiles = 70u;
            }
        }
        g_coop_st.prev_stage = stage;
        g_coop_st.prev_p1_missiles = p1_missiles;
    }

    if (p1_missiles > g_coop_st.prev_p1_missiles) {
        uint16_t delta = (uint16_t)(p1_missiles - g_coop_st.prev_p1_missiles);
        uint16_t next_m = (uint16_t)g_coop_st.missiles + delta;
        g_coop_st.missiles = (uint8_t)(next_m > 70u ? 70u : next_m);
    }
    g_coop_st.prev_p1_missiles = p1_missiles;
    if (cc && cc->infinite_missiles) {
        g_coop_st.missiles = 70u;
    }

    g_coop_st.frame_tick++;
    update_projectiles();

    uint8_t p2_btn = g_sb.input.seats[1].effective_buttons;
    uint8_t p2_trig = (uint8_t)(p2_btn & (uint8_t)~g_coop_st.prev_p2_buttons);
    g_coop_st.prev_p2_buttons = p2_btn;

    if (g_coop_st.invuln_timer > 0u) g_coop_st.invuln_timer--;
    if (g_coop_st.vulcan_cooldown > 0u) g_coop_st.vulcan_cooldown--;
    if (g_coop_st.missile_cooldown > 0u) g_coop_st.missile_cooldown--;
    if (g_coop_st.lock_flash_timer > 0u) g_coop_st.lock_flash_timer--;

    if (autopilot) {
        if (g_coop_st.state == SB_P2_ALIVE || g_coop_st.state == SB_P2_RESPAWN_WAIT) {
            g_coop_st.state = SB_P2_ALIVE;
            int target_x = clamp_u8((int)p1_x + 36, 36, 220);
            int target_y = clamp_u8((int)p1_y + 8, 52, 180);
            g_coop_st.x = (uint8_t)step_toward((int)g_coop_st.x, target_x, 2);
            g_coop_st.y = (uint8_t)step_toward((int)g_coop_st.y, target_y, 2);
            g_coop_st.pose = (p1_pose <= 8u) ? p1_pose : 0u;
            int rx = 0, ry = 0;
            read_reticle_offset(g_coop_st.pose, &rx, &ry);
            g_coop_st.reticle_x = (uint8_t)step_toward((int)g_coop_st.reticle_x,
                                                        clamp_u8((int)g_coop_st.x + rx, 8, 240), 2);
            g_coop_st.reticle_y = (uint8_t)step_toward((int)g_coop_st.reticle_y,
                                                        clamp_u8((int)g_coop_st.y + ry, 24, 210), 2);
        }
        g_coop_st.locked_enemy_slot = -1;
        return;
    }

    switch (g_coop_st.state) {
    case SB_P2_ALIVE: {
        int nx = (int)g_coop_st.x;
        int ny = (int)g_coop_st.y;
        uint8_t pitch = 0u;
        uint8_t bank_off = 0u;

        if (p2_btn & NES_BTN_LEFT) {
            nx -= 2;
            bank_off = 3u;
        } else if (p2_btn & NES_BTN_RIGHT) {
            nx += 2;
            bank_off = 6u;
        }
        if (p2_btn & NES_BTN_UP) {
            ny -= 2;
            pitch = 1u;
        } else if (p2_btn & NES_BTN_DOWN) {
            ny += 2;
            pitch = 2u;
        }

        g_coop_st.x = clamp_u8(nx, P2_MIN_X, P2_MAX_X);
        g_coop_st.y = clamp_u8(ny, P2_MIN_Y, P2_MAX_Y);
        g_coop_st.pose = (uint8_t)(pitch + bank_off);

        int rx = 0, ry = 0;
        read_reticle_offset(g_coop_st.pose, &rx, &ry);
        int target_rx = (int)clamp_u8((int)g_coop_st.x + rx, 8, 240);
        int target_ry = (int)clamp_u8((int)g_coop_st.y + ry, 24, 210);
        g_coop_st.reticle_x = (uint8_t)step_toward((int)g_coop_st.reticle_x, target_rx, 2);
        g_coop_st.reticle_y = (uint8_t)step_toward((int)g_coop_st.reticle_y, target_ry, 2);

        int8_t prev_lock = g_coop_st.locked_enemy_slot;
        g_coop_st.locked_enemy_slot = find_closest_lock_enemy(
            (int)g_coop_st.reticle_x + 4, (int)g_coop_st.reticle_y + 4, 16);
        if (g_coop_st.locked_enemy_slot >= 0 && g_coop_st.locked_enemy_slot != prev_lock) {
            g_coop_st.lock_flash_timer = 12u;
        }

        if ((p2_btn & NES_BTN_A) != 0u && g_coop_st.vulcan_cooldown == 0u) {
            g_coop_st.vulcan_cooldown = 4u;
            int tx = (int)g_coop_st.reticle_x + 4;
            int ty = (int)g_coop_st.reticle_y + 4;
            spawn_vulcan_tracer((int)g_coop_st.x - 6, (int)g_coop_st.y + 4, tx - 3, ty);
            spawn_vulcan_tracer((int)g_coop_st.x + 6, (int)g_coop_st.y + 4, tx + 3, ty);
            int8_t hit = find_closest_lock_enemy(tx, ty, 14);
            if (hit >= 0) {
                kill_enemy_slot((uint8_t)hit, 2000u);
            }
        }

        if ((p2_trig & NES_BTN_B) != 0u && g_coop_st.missile_cooldown == 0u && g_coop_st.missiles > 0u) {
            for (size_t i = 0; i < SKYBURNER_COOP_MAX_MISSILES; ++i) {
                SkyburnerP2Missile *m = &g_coop_st.missiles_in_flight[i];
                if (m->active) continue;
                int sx = (int)g_coop_st.x + ((g_coop_st.missile_side & 1u) ? 8 : -8);
                int sy = (int)g_coop_st.y + 6;
                m->active = true;
                m->start_x = clamp_u8(sx, 0, NES_PPU_WIDTH - 1);
                m->start_y = clamp_u8(sy, 0, NES_PPU_HEIGHT - 1);
                m->x = m->start_x;
                m->y = m->start_y;
                m->age = 0u;
                m->max_age = 10u;
                if (g_coop_st.locked_enemy_slot >= 0) {
                    uint8_t ex = 0, ey = 0;
                    if (get_enemy_screen_pos((uint8_t)g_coop_st.locked_enemy_slot, &ex, &ey)) {
                        m->homing = true;
                        m->target_slot = (uint8_t)g_coop_st.locked_enemy_slot;
                        m->target_x = ex;
                        m->target_y = ey;
                    } else {
                        m->homing = false;
                        m->target_slot = 0u;
                        m->target_x = clamp_u8((int)g_coop_st.reticle_x + 4, 0, NES_PPU_WIDTH - 1);
                        m->target_y = clamp_u8((int)g_coop_st.reticle_y + 4, 0, NES_PPU_HEIGHT - 1);
                    }
                } else {
                    m->homing = false;
                    m->target_slot = 0u;
                    m->target_x = clamp_u8((int)g_coop_st.reticle_x + 4, 0, NES_PPU_WIDTH - 1);
                    m->target_y = clamp_u8((int)g_coop_st.reticle_y + 4, 0, NES_PPU_HEIGHT - 1);
                }
                g_coop_st.missile_side ^= 1u;
                g_coop_st.missile_cooldown = 12u;
                if (!cc || !cc->infinite_missiles) {
                    g_coop_st.missiles--;
                }
                break;
            }
        }

        if (g_coop_st.invuln_timer == 0u && (!cc || !cc->invulnerable) &&
            detect_p2_threat_hit(g_coop_st.x, g_coop_st.y)) {
            g_coop_st.state = SB_P2_DYING;
            g_coop_st.state_timer = 40u;
            g_coop_st.pose = 9u;
            g_coop_st.locked_enemy_slot = -1;
            if (!cc || !cc->infinite_lives) {
                if (g_coop_cfg.lives_policy == SB_COOP_LIVES_SHARED) {
                    if (g_sb.ram[AB_RAM_LIVES] > 1u) {
                        g_sb.ram[AB_RAM_LIVES]--;
                        g_coop_st.lives = g_sb.ram[AB_RAM_LIVES];
                    } else {
                        g_coop_st.lives = 0u;
                    }
                } else {
                    if (g_coop_st.lives > 0u) g_coop_st.lives--;
                }
            }
        }
        break;
    }
    case SB_P2_DYING: {
        if (g_coop_st.state_timer > 0u) g_coop_st.state_timer--;
        uint32_t elapsed = 40u - (uint32_t)g_coop_st.state_timer;
        uint8_t exp_pose = (uint8_t)(9u + (elapsed / 5u));
        if (exp_pose > 16u) exp_pose = 16u;
        g_coop_st.pose = exp_pose;
        if (g_coop_st.state_timer == 0u) {
            bool can_respawn = (cc && cc->infinite_lives) ||
                ((g_coop_cfg.lives_policy == SB_COOP_LIVES_SHARED)
                 ? (g_coop_st.lives > 0u && g_sb.ram[AB_RAM_LIVES] > 0u)
                 : (g_coop_st.lives > 0u));
            if (can_respawn) {
                g_coop_st.state = SB_P2_RESPAWN_WAIT;
                g_coop_st.state_timer = 20u;
            } else {
                g_coop_st.state = SB_P2_DOWN;
            }
        }
        break;
    }
    case SB_P2_RESPAWN_WAIT:
        if (g_coop_st.state_timer > 0u) g_coop_st.state_timer--;
        if (g_coop_st.state_timer == 0u) {
            g_coop_st.state = SB_P2_ALIVE;
            g_coop_st.x = clamp_u8((int)p1_x + 42, 36, 220);
            g_coop_st.y = clamp_u8((int)p1_y + 10, 52, 176);
            g_coop_st.pose = 0u;
            int rx = 0, ry = 0;
            read_reticle_offset(0u, &rx, &ry);
            g_coop_st.reticle_x = clamp_u8((int)g_coop_st.x + rx, 8, 240);
            g_coop_st.reticle_y = clamp_u8((int)g_coop_st.y + ry, 24, 210);
            g_coop_st.invuln_timer = 120u;
        }
        break;
    case SB_P2_DOWN:
        if (g_coop_cfg.lives_policy == SB_COOP_LIVES_SHARED &&
            (p2_trig & NES_BTN_START) != 0u &&
            g_sb.ram[AB_RAM_LIVES] > 1u) {
            if (!cc || !cc->infinite_lives) {
                g_sb.ram[AB_RAM_LIVES]--;
            }
            g_coop_st.lives = g_sb.ram[AB_RAM_LIVES];
            g_coop_st.state = SB_P2_ALIVE;
            g_coop_st.x = clamp_u8((int)p1_x + 42, 36, 220);
            g_coop_st.y = clamp_u8((int)p1_y + 10, 52, 176);
            g_coop_st.pose = 0u;
            g_coop_st.invuln_timer = 120u;
        }
        break;
    case SB_P2_INACTIVE:
    default:
        break;
    }
}

static void put_px(uint32_t *fb, int x, int y, uint32_t argb) {
    if ((unsigned)x >= NES_PPU_WIDTH || (unsigned)y >= NES_PPU_HEIGHT) return;
    fb[y * NES_PPU_WIDTH + x] = argb;
}

static void draw_chr_sprite_8x16(uint32_t *fb, int sx, int sy, uint8_t tile,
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
            if ((unsigned)dx >= NES_PPU_WIDTH) continue;
            int src_col = hflip ? (7 - col) : col;
            int bit = 7 - src_col;
            uint8_t c = (uint8_t)(((lo >> bit) & 1u) | (((hi >> bit) & 1u) << 1));
            if (c != 0u) {
                fb[dy * NES_PPU_WIDTH + dx] = pal[c];
            }
        }
    }
}

static void draw_p2_badge(uint32_t *fb, int cx, int top_y) {
    static const uint8_t GLYPH_P[5] = { 0x0E, 0x09, 0x0E, 0x08, 0x08 };
    static const uint8_t GLYPH_2[5] = { 0x0E, 0x01, 0x0E, 0x08, 0x0F };
    int x0 = cx - 4;
    if (x0 < 2) x0 = 2;
    if (x0 > NES_PPU_WIDTH - 11) x0 = NES_PPU_WIDTH - 11;
    if (top_y < 1 || top_y > NES_PPU_HEIGHT - 7) return;
    for (int r = 0; r < 5; ++r) {
        for (int c = 0; c < 4; ++c) {
            if ((GLYPH_P[r] >> (3 - c)) & 1u) {
                put_px(fb, x0 + c + 1, top_y + r + 1, 0xFF001428u);
                put_px(fb, x0 + c, top_y + r, 0xFF64E6FFu);
            }
            if ((GLYPH_2[r] >> (3 - c)) & 1u) {
                put_px(fb, x0 + 5 + c + 1, top_y + r + 1, 0xFF001428u);
                put_px(fb, x0 + 5 + c, top_y + r, 0xFF64E6FFu);
            }
        }
    }
}

void coop_composite_framebuffer(const uint32_t *src_256x240, uint32_t *dst_256x240) {
    if (!src_256x240 || !dst_256x240) return;
    if (src_256x240 != dst_256x240) {
        memcpy(dst_256x240, src_256x240, (size_t)NES_PPU_WIDTH * NES_PPU_HEIGHT * sizeof(uint32_t));
    }

    if (!g_coop_cfg.enabled || !g_sb.rom.prg || !g_sb.rom.chr || !g_sb.rom.verified_japan_rev) {
        return;
    }
    if (g_coop_st.state == SB_P2_INACTIVE || g_coop_st.state == SB_P2_DOWN ||
        g_coop_st.state == SB_P2_RESPAWN_WAIT) {
        return;
    }
    if ((g_sb.ppu.ppumask & 0x10u) == 0u ||
        (g_sb.ram[AB_RAM_PAUSE_HUD_FLAG] & 0x80u) != 0u ||
        g_sb.ram[AB_RAM_HUD_TIMER] != 0u) {
        return;
    }

    /* 1. Vulcan tracer rounds */
    for (size_t i = 0; i < SKYBURNER_COOP_MAX_VULCAN; ++i) {
        const SkyburnerP2VulcanShot *v = &g_coop_st.vulcan[i];
        if (!v->active) continue;
        put_px(dst_256x240, (int)v->x, (int)v->y, 0xFFFFFEFFu);
        put_px(dst_256x240, (int)v->x + 1, (int)v->y, 0xFFFFD840u);
        put_px(dst_256x240, (int)v->x, (int)v->y + 1, 0xFF64E6FFu);
    }

    /* 2. P2 missiles in flight */
    for (size_t i = 0; i < SKYBURNER_COOP_MAX_MISSILES; ++i) {
        const SkyburnerP2Missile *m = &g_coop_st.missiles_in_flight[i];
        if (!m->active) continue;
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                uint32_t c = (dx == 0 && dy == 0) ? 0xFFFFFEFFu : 0xFFEA9E22u;
                put_px(dst_256x240, (int)m->x + dx, (int)m->y + dy, c);
            }
        }
        put_px(dst_256x240, (int)m->x, (int)m->y + 2, 0xFFB53120u);
    }

    /* 3. P2 targeting reticle (authentic CHR-ROM tile 0x24 tinted Wingman cyan/gold) */
    if (g_coop_st.state == SB_P2_ALIVE) {
        bool locked = (g_coop_st.locked_enemy_slot >= 0);
        bool flash = locked && ((g_coop_st.frame_tick & 2u) != 0u);
        uint32_t ret_pal[4] = {
            0u,
            flash ? 0xFFB53120u : 0xFF007C8Du,
            flash ? 0xFFEA9E22u : 0xFF48CDDEu,
            flash ? 0xFFFFFEFFu : 0xFFC0DFFFu
        };
        draw_chr_sprite_8x16(dst_256x240, (int)g_coop_st.reticle_x, (int)g_coop_st.reticle_y,
                             0x24u, false, false, ret_pal);
    }

    /* 4. P2 F-14 Jet or explosion metasprite directly from Bank 7 $CF86 table */
    if (g_coop_st.state == SB_P2_ALIVE && (g_coop_st.invuln_timer & 4u) != 0u) {
        return;
    }

    uint8_t pose = g_coop_st.pose;
    if (pose > 16u) pose = 0u;
    const uint8_t *b7 = g_sb.rom.prg + 7u * 16384u;
    uint16_t ptr_off = (uint16_t)((0xCF86u - 0xC000u) + (uint16_t)pose * 2u);
    uint16_t ptr = (uint16_t)b7[ptr_off] | ((uint16_t)b7[ptr_off + 1u] << 8);
    if (ptr < 0xC000u || ptr >= 0xFFF0u) return;

    uint8_t dy_sub = b7[(0xD276u - 0xC000u) + pose];
    uint8_t dx_sub = b7[(0xD287u - 0xC000u) + pose];
    int base_y = (int)g_coop_st.y - (int)dy_sub;
    int base_x = (int)g_coop_st.x - (int)dx_sub;

    const uint8_t *rec = b7 + (ptr - 0xC000u);
    uint8_t count = rec[0];
    if (count > 16u) count = 16u;

    uint32_t jet_pal[4];
    if (g_coop_st.state == SB_P2_DYING) {
        jet_pal[0] = 0u;
        jet_pal[1] = 0xFFB53120u;
        jet_pal[2] = 0xFFEA9E22u;
        jet_pal[3] = 0xFFFFFEFFu;
    } else {
        jet_pal[0] = 0u;
        jet_pal[1] = 0xFF155FD9u; /* Wingman Deep Blue */
        jet_pal[2] = 0xFF64B0FFu; /* Wingman Cyan Accent */
        jet_pal[3] = 0xFFFFFEFFu; /* Wingman Pure White */
    }

    int max_sprite_y = base_y;
    for (uint8_t i = 0; i < count; ++i) {
        uint8_t oy = rec[1u + i * 3u];
        uint8_t tile = rec[2u + i * 3u];
        uint8_t adx = rec[3u + i * 3u];
        bool hflip = (adx & 0x40u) != 0u;
        bool vflip = (adx & 0x80u) != 0u;
        int sx = base_x + (int)(adx & 0x3Fu);
        int sy = base_y + (int)oy + 1;
        draw_chr_sprite_8x16(dst_256x240, sx, sy, tile, hflip, vflip, jet_pal);
        if (sy + 16 > max_sprite_y) max_sprite_y = sy + 16;
    }

    if (g_coop_st.state == SB_P2_ALIVE) {
        draw_p2_badge(dst_256x240, (int)g_coop_st.x, max_sprite_y + 1);
    }
}
