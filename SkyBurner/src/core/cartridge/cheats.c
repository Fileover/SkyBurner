#include "cheats.h"
#include "coop.h"
#include "cyc_hooks_rt.h"
#include "machine.h"
#include "wide_playfield.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static SkyburnerCheatConfig g_cfg;
static bool g_missiles_has_orig = false;
static uint8_t g_missiles_orig = 0;

static void set_err(char *err_buf, size_t err_cap, const char *msg) {
    if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "%s", msg);
}

static bool rom_verified_or_unloaded(void) {
    if (!g_sb.rom.prg) return true;
    return g_sb.rom.verified_japan_rev;
}

static bool is_in_active_gameplay(void) {
    if (!g_sb.rom.prg || !g_sb.rom.verified_japan_rev) return false;
    return g_sb.ram[AB_RAM_DEMO_FLAG] == 0u &&
           g_sb.ram[AB_RAM_PRG_BANK] == 6u &&
           g_sb.ram[AB_RAM_STAGE] < 25u;
}

static uint32_t fnv1a_byte(uint32_t h, uint8_t b) {
    h ^= b;
    h *= 0x01000193u;
    return h;
}

void cheats_init(void) {
    memset(&g_cfg, 0, sizeof(g_cfg));
    g_missiles_has_orig = false;
    g_missiles_orig = 0;
    cheats_sync_hooks();
}

void cheats_reset_runtime_backups(void) {
    g_missiles_has_orig = false;
    g_missiles_orig = 0;
    for (size_t i = 0; i < g_cfg.ram_freeze_count; ++i) {
        g_cfg.ram_freezes[i].has_original = false;
        g_cfg.ram_freezes[i].original_value = 0;
    }
}

const SkyburnerCheatConfig *cheats_get_config(void) {
    return &g_cfg;
}

bool cheats_any_active(void) {
    if (g_cfg.infinite_lives || g_cfg.infinite_missiles ||
        g_cfg.invulnerable || g_cfg.start_stage >= 2u) {
        return true;
    }
    for (size_t i = 0; i < g_cfg.ram_freeze_count; ++i) {
        if (g_cfg.ram_freezes[i].enabled) return true;
    }
    return false;
}

uint32_t cheats_config_hash(void) {
    bool coop_on = coop_is_enabled();
    bool wide_on = wide_playfield_is_enabled();
    if (!cheats_any_active() && !coop_on && !wide_on) return 0u;
    uint32_t h = 0x811C9DC5u;
    h = fnv1a_byte(h, g_cfg.infinite_lives ? 1u : 0u);
    h = fnv1a_byte(h, g_cfg.infinite_missiles ? 1u : 0u);
    h = fnv1a_byte(h, g_cfg.invulnerable ? 1u : 0u);
    h = fnv1a_byte(h, g_cfg.start_stage >= 2u ? g_cfg.start_stage : 0u);
    for (size_t i = 0; i < g_cfg.ram_freeze_count; ++i) {
        const SkyburnerRamFreeze *rf = &g_cfg.ram_freezes[i];
        if (!rf->enabled) continue;
        h = fnv1a_byte(h, (uint8_t)(rf->addr & 0xFFu));
        h = fnv1a_byte(h, (uint8_t)((rf->addr >> 8) & 0xFFu));
        h = fnv1a_byte(h, rf->value);
        h = fnv1a_byte(h, rf->has_compare ? 1u : 0u);
        h = fnv1a_byte(h, rf->compare);
    }
    if (coop_on) {
        uint32_t ch = coop_config_hash();
        h = fnv1a_byte(h, (uint8_t)(ch & 0xFFu));
        h = fnv1a_byte(h, (uint8_t)((ch >> 8) & 0xFFu));
        h = fnv1a_byte(h, (uint8_t)((ch >> 16) & 0xFFu));
        h = fnv1a_byte(h, (uint8_t)((ch >> 24) & 0xFFu));
    }
    if (wide_on) {
        uint32_t wh = wide_playfield_config_hash();
        h = fnv1a_byte(h, (uint8_t)(wh & 0xFFu));
        h = fnv1a_byte(h, (uint8_t)((wh >> 8) & 0xFFu));
        h = fnv1a_byte(h, (uint8_t)((wh >> 16) & 0xFFu));
        h = fnv1a_byte(h, (uint8_t)((wh >> 24) & 0xFFu));
    }
    if (h == 0u) h = 1u;
    return h;
}

void cheats_sync_hooks(void) {
    skyburner_hook_set_enabled("skyburner.gameplay.enemy_collision",
                               g_cfg.invulnerable || wide_playfield_is_enabled());
    skyburner_hook_set_enabled("skyburner.gameplay.canyon_collision", g_cfg.invulnerable);
    skyburner_hook_set_enabled("skyburner.gameplay.stage_init", g_cfg.start_stage >= 2u);
    skyburner_hook_set_enabled("skyburner.gameplay.life_lost", g_cfg.infinite_lives);
}

bool cheats_set_infinite_lives(bool enabled) {
    if (enabled && !rom_verified_or_unloaded()) return false;
    g_cfg.infinite_lives = enabled;
    cheats_sync_hooks();
    return true;
}

bool cheats_set_infinite_missiles(bool enabled) {
    if (enabled && !rom_verified_or_unloaded()) return false;
    if (!enabled && g_cfg.infinite_missiles) {
        if (is_in_active_gameplay() && g_missiles_has_orig && g_sb.ram[AB_RAM_MISSILES] == 70u) {
            g_sb.ram[AB_RAM_MISSILES] = g_missiles_orig;
        }
        g_missiles_has_orig = false;
        g_missiles_orig = 0;
    }
    g_cfg.infinite_missiles = enabled;
    cheats_sync_hooks();
    return true;
}

bool cheats_set_invulnerable(bool enabled) {
    if (enabled && !rom_verified_or_unloaded()) return false;
    if (!enabled && g_cfg.invulnerable && g_sb.rom.prg && g_sb.rom.verified_japan_rev) {
        g_sb.ram[AB_RAM_COLLISION_FLAGS] &= (uint8_t)~0x40u;
    }
    g_cfg.invulnerable = enabled;
    cheats_sync_hooks();
    return true;
}

bool cheats_set_start_stage(uint8_t stage_1_to_24_or_0) {
    if (stage_1_to_24_or_0 > 24u) return false;
    if (stage_1_to_24_or_0 >= 2u && !rom_verified_or_unloaded()) return false;
    g_cfg.start_stage = stage_1_to_24_or_0;
    cheats_sync_hooks();
    return true;
}

bool cheats_add_ram_freeze(uint16_t addr, uint8_t value, bool has_compare, uint8_t compare,
                           char *err_buf, size_t err_cap) {
    if (!rom_verified_or_unloaded()) {
        set_err(err_buf, err_cap, "Cheats are restricted to verified Japan ROM revision.");
        return false;
    }
    if (addr >= 0x0800u) {
        set_err(err_buf, err_cap, "Cheat RAM address must be in NES internal RAM ($0000-$07FF).");
        return false;
    }
    for (size_t i = 0; i < g_cfg.ram_freeze_count; ++i) {
        if (g_cfg.ram_freezes[i].addr == addr) {
            set_err(err_buf, err_cap, "Duplicate cheat target address.");
            return false;
        }
    }
    if (g_cfg.ram_freeze_count >= SKYBURNER_MAX_RAM_CHEATS) {
        set_err(err_buf, err_cap, "Maximum number of RAM freeze codes reached.");
        return false;
    }
    SkyburnerRamFreeze *rf = &g_cfg.ram_freezes[g_cfg.ram_freeze_count++];
    memset(rf, 0, sizeof(*rf));
    rf->addr = addr;
    rf->value = value;
    rf->compare = compare;
    rf->has_compare = has_compare;
    rf->enabled = true;
    return true;
}

static bool parse_hex_u32(const char *s, size_t expected_min, size_t expected_max, uint32_t *out) {
    if (!s) return false;
    size_t len = strlen(s);
    if (len < expected_min || len > expected_max) return false;
    for (size_t i = 0; i < len; ++i) {
        if (!isxdigit((unsigned char)s[i])) return false;
    }
    char *end = NULL;
    unsigned long v = strtoul(s, &end, 16);
    if (!end || *end != '\0') return false;
    *out = (uint32_t)v;
    return true;
}

bool cheats_parse_and_add_ram_code(const char *spec, char *err_buf, size_t err_cap) {
    if (!spec || !spec[0]) {
        set_err(err_buf, err_cap, "Empty RAM cheat code.");
        return false;
    }
    if (strlen(spec) >= 64u) {
        set_err(err_buf, err_cap, "RAM cheat code string too long.");
        return false;
    }
    char buf[64];
    snprintf(buf, sizeof(buf), "%s", spec);

    char *p1 = strchr(buf, ':');
    if (!p1) {
        set_err(err_buf, err_cap, "Invalid cheat format; expected ADDR:VAL or ADDR:VAL:CMP.");
        return false;
    }
    *p1 = '\0';
    char *val_str = p1 + 1;
    char *cmp_str = strchr(val_str, ':');
    bool has_cmp = false;
    if (cmp_str) {
        *cmp_str = '\0';
        cmp_str++;
        has_cmp = true;
    }

    const char *addr_str = buf;
    if (addr_str[0] == '$') addr_str++;
    else if (addr_str[0] == '0' && (addr_str[1] == 'x' || addr_str[1] == 'X')) addr_str += 2;

    uint32_t addr = 0, val = 0, cmp = 0;
    if (!parse_hex_u32(addr_str, 1u, 4u, &addr) || addr > 0xFFFFu) {
        set_err(err_buf, err_cap, "Invalid hex RAM address.");
        return false;
    }
    if (!parse_hex_u32(val_str, 1u, 2u, &val) || val > 0xFFu) {
        set_err(err_buf, err_cap, "Invalid hex cheat value (00..FF).");
        return false;
    }
    if (has_cmp && (!parse_hex_u32(cmp_str, 1u, 2u, &cmp) || cmp > 0xFFu)) {
        set_err(err_buf, err_cap, "Invalid hex compare byte (00..FF).");
        return false;
    }
    return cheats_add_ram_freeze((uint16_t)addr, (uint8_t)val, has_cmp, (uint8_t)cmp, err_buf, err_cap);
}

bool cheats_set_ram_freeze_enabled(size_t index, bool enabled) {
    if (index >= g_cfg.ram_freeze_count) return false;
    if (enabled && !rom_verified_or_unloaded()) return false;
    SkyburnerRamFreeze *rf = &g_cfg.ram_freezes[index];
    if (!enabled && rf->enabled && rf->has_original && g_sb.rom.prg) {
        g_sb.ram[rf->addr & 0x07FFu] = rf->original_value;
        rf->has_original = false;
        rf->original_value = 0;
    }
    rf->enabled = enabled;
    return true;
}

void cheats_clear_ram_freezes(void) {
    for (size_t i = 0; i < g_cfg.ram_freeze_count; ++i) {
        cheats_set_ram_freeze_enabled(i, false);
    }
    g_cfg.ram_freeze_count = 0;
}

static char *trim_ws(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1u])) {
        s[--len] = '\0';
    }
    return s;
}

bool cheats_load_file(const char *path, char *err_buf, size_t err_cap) {
    if (!path || !path[0]) {
        set_err(err_buf, err_cap, "Invalid cheats file path.");
        return false;
    }
    if (!rom_verified_or_unloaded()) {
        set_err(err_buf, err_cap, "Cheats are restricted to verified Japan ROM revision.");
        return false;
    }
    FILE *fp = fopen(path, "r");
    if (!fp) {
        set_err(err_buf, err_cap, "Unable to open cheats file.");
        return false;
    }

    SkyburnerCheatConfig backup = g_cfg;
    bool backup_mh = g_missiles_has_orig;
    uint8_t backup_mo = g_missiles_orig;

    cheats_init();
    char line[256];
    size_t line_no = 0;
    while (fgets(line, sizeof(line), fp)) {
        line_no++;
        char *hash = strchr(line, '#');
        if (hash) *hash = '\0';
        char *semi = strchr(line, ';');
        if (semi) *semi = '\0';
        char *t = trim_ws(line);
        if (!t[0]) continue;

        char *eq = strchr(t, '=');
        if (!eq) {
            fclose(fp);
            g_cfg = backup;
            g_missiles_has_orig = backup_mh;
            g_missiles_orig = backup_mo;
            cheats_sync_hooks();
            if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "Malformed line %zu in cheats file.", line_no);
            return false;
        }
        *eq = '\0';
        char *k = trim_ws(t);
        char *v = trim_ws(eq + 1);

        if (strcmp(k, "infinite_lives") == 0) {
            g_cfg.infinite_lives = (atoi(v) != 0);
        } else if (strcmp(k, "infinite_missiles") == 0) {
            g_cfg.infinite_missiles = (atoi(v) != 0);
        } else if (strcmp(k, "invulnerable") == 0) {
            g_cfg.invulnerable = (atoi(v) != 0);
        } else if (strcmp(k, "start_stage") == 0) {
            char *end = NULL;
            unsigned long st = strtoul(v, &end, 10);
            if (!end || *end != '\0' || st > 24ul) {
                fclose(fp);
                g_cfg = backup;
                g_missiles_has_orig = backup_mh;
                g_missiles_orig = backup_mo;
                cheats_sync_hooks();
                set_err(err_buf, err_cap, "Invalid start_stage value in cheats file (expected 0..24).");
                return false;
            }
            g_cfg.start_stage = (uint8_t)st;
        } else if (strcmp(k, "ram") == 0) {
            if (!cheats_parse_and_add_ram_code(v, err_buf, err_cap)) {
                fclose(fp);
                g_cfg = backup;
                g_missiles_has_orig = backup_mh;
                g_missiles_orig = backup_mo;
                cheats_sync_hooks();
                return false;
            }
        } else {
            fclose(fp);
            g_cfg = backup;
            g_missiles_has_orig = backup_mh;
            g_missiles_orig = backup_mo;
            cheats_sync_hooks();
            if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "Unknown key '%s' in cheats file.", k);
            return false;
        }
    }
    fclose(fp);
    cheats_sync_hooks();
    return true;
}

bool cheats_save_file(const char *path, char *err_buf, size_t err_cap) {
    if (!path || !path[0]) {
        set_err(err_buf, err_cap, "Invalid cheats save path.");
        return false;
    }
    FILE *fp = fopen(path, "w");
    if (!fp) {
        set_err(err_buf, err_cap, "Unable to open cheats file for writing.");
        return false;
    }
    fprintf(fp, "# SkyBurner Cheats/Mods Config (After Burner Japan Rev)\n");
    fprintf(fp, "infinite_lives=%d\n", g_cfg.infinite_lives ? 1 : 0);
    fprintf(fp, "infinite_missiles=%d\n", g_cfg.infinite_missiles ? 1 : 0);
    fprintf(fp, "invulnerable=%d\n", g_cfg.invulnerable ? 1 : 0);
    fprintf(fp, "start_stage=%u\n", (unsigned)g_cfg.start_stage);
    for (size_t i = 0; i < g_cfg.ram_freeze_count; ++i) {
        const SkyburnerRamFreeze *rf = &g_cfg.ram_freezes[i];
        if (!rf->enabled) continue;
        if (rf->has_compare) {
            fprintf(fp, "ram=%04X:%02X:%02X\n", (unsigned)rf->addr, (unsigned)rf->value, (unsigned)rf->compare);
        } else {
            fprintf(fp, "ram=%04X:%02X\n", (unsigned)rf->addr, (unsigned)rf->value);
        }
    }
    fclose(fp);
    return true;
}

void cheats_apply_frame(void) {
    if (!cheats_any_active() || !g_sb.rom.prg || !g_sb.rom.verified_japan_rev) {
        return;
    }

    if (g_cfg.infinite_missiles && is_in_active_gameplay() && g_sb.ram[AB_RAM_LIVES] > 0u) {
        if (!g_missiles_has_orig) {
            g_missiles_orig = g_sb.ram[AB_RAM_MISSILES];
            g_missiles_has_orig = true;
        }
        if (g_sb.ram[AB_RAM_MISSILES] < 70u) {
            g_sb.ram[AB_RAM_MISSILES] = 70u;
        }
    }

    for (size_t i = 0; i < g_cfg.ram_freeze_count; ++i) {
        SkyburnerRamFreeze *rf = &g_cfg.ram_freezes[i];
        if (!rf->enabled || rf->addr >= 0x0800u) continue;
        uint8_t cur = g_sb.ram[rf->addr];
        if (rf->has_compare && cur != rf->compare) continue;
        if (!rf->has_original) {
            rf->original_value = cur;
            rf->has_original = true;
        }
        g_sb.ram[rf->addr] = rf->value;
    }
}

SkyburnerGameplayHud cheats_read_hud_telemetry(void) {
    SkyburnerGameplayHud hud;
    memset(&hud, 0, sizeof(hud));
    if (!g_sb.rom.prg) return hud;
    hud.verified_rom = g_sb.rom.verified_japan_rev;
    if (!hud.verified_rom) return hud;

    uint8_t demo = g_sb.ram[AB_RAM_DEMO_FLAG];
    uint8_t bank = g_sb.ram[AB_RAM_PRG_BANK];
    uint8_t stg = g_sb.ram[AB_RAM_STAGE];
    hud.in_demo = (demo != 0u);
    hud.in_gameplay = (!hud.in_demo && bank == 6u && stg < 25u);
    hud.paused = (hud.in_gameplay && (g_sb.ram[AB_RAM_PAUSE_HUD_FLAG] & 0x80u) != 0u);
    hud.lives = g_sb.ram[AB_RAM_LIVES];
    hud.missiles = g_sb.ram[AB_RAM_MISSILES];
    hud.stage_num = hud.in_gameplay ? (uint8_t)(stg + 1u) : 0u;
    hud.stage_kills = g_sb.ram[AB_RAM_STAGE_KILLS];
    hud.hit_state = g_sb.ram[AB_RAM_HIT_STATE];
    hud.hud_timer = g_sb.ram[AB_RAM_HUD_TIMER];
    hud.speed_level = g_sb.ram[AB_RAM_SPEED_D8];
    hud.score = (uint32_t)g_sb.ram[AB_RAM_SCORE_B0] |
                ((uint32_t)g_sb.ram[AB_RAM_SCORE_B0 + 1u] << 8) |
                ((uint32_t)g_sb.ram[AB_RAM_SCORE_B0 + 2u] << 16) |
                ((uint32_t)g_sb.ram[AB_RAM_SCORE_B0 + 3u] << 24);
    return hud;
}

void cheats_format_summary(char *dst, size_t dst_cap) {
    if (!dst || dst_cap == 0) return;
    bool coop_on = coop_is_enabled();
    if (!cheats_any_active() && !coop_on) {
        snprintf(dst, dst_cap, "OFF");
        return;
    }
    size_t ram_on = 0;
    for (size_t i = 0; i < g_cfg.ram_freeze_count; ++i) {
        if (g_cfg.ram_freezes[i].enabled) ram_on++;
    }
    if (coop_on) {
        snprintf(dst, dst_cap, "lives=%s missiles=%s invuln=%s stage=%u ram_codes=%zu coop=2P(%s)",
                 g_cfg.infinite_lives ? "INF" : "off",
                 g_cfg.infinite_missiles ? "INF" : "off",
                 g_cfg.invulnerable ? "ON" : "off",
                 (unsigned)g_cfg.start_stage,
                 ram_on,
                 coop_get_lives_policy() == SB_COOP_LIVES_INDEPENDENT ? "indep" : "shared");
    } else {
        snprintf(dst, dst_cap, "lives=%s missiles=%s invuln=%s stage=%u ram_codes=%zu",
                 g_cfg.infinite_lives ? "INF" : "off",
                 g_cfg.infinite_missiles ? "INF" : "off",
                 g_cfg.invulnerable ? "ON" : "off",
                 (unsigned)g_cfg.start_stage,
                 ram_on);
    }
}

int cheats_on_enemy_collision_hook(uint16_t pc, void *user_ctx) {
    (void)pc;
    (void)user_ctx;
    if (g_cfg.invulnerable && g_sb.rom.prg && g_sb.rom.verified_japan_rev &&
        g_sb.ram[AB_RAM_DEMO_FLAG] == 0u) {
        g_sb.ram[AB_RAM_COLLISION_FLAGS] |= 0x40u;
    }
    wide_playfield_on_enemy_hook();
    return 0;
}

int cheats_on_canyon_collision_hook(uint16_t pc, void *user_ctx) {
    (void)pc;
    (void)user_ctx;
    if (g_cfg.invulnerable && g_sb.rom.prg && g_sb.rom.verified_japan_rev &&
        g_sb.ram[AB_RAM_DEMO_FLAG] == 0u) {
        /* Clear crash flag bit 7 right before B7:$E14C: LDA $BC; BPL $E153. */
        g_sb.ram[AB_RAM_HIT_STATE] &= 0x7Fu;
    }
    return 0;
}

int cheats_on_stage_init_hook(uint16_t pc, void *user_ctx) {
    (void)pc;
    (void)user_ctx;
    if (g_cfg.start_stage >= 2u && g_cfg.start_stage <= 24u &&
        g_sb.rom.prg && g_sb.rom.verified_japan_rev &&
        g_sb.ram[AB_RAM_DEMO_FLAG] == 0u &&
        g_sb.ram[AB_RAM_STAGE] == 0xFFu) {
        /* $DD12 executes INC $C0 immediately after this hook. */
        g_sb.ram[AB_RAM_STAGE] = (uint8_t)(g_cfg.start_stage - 2u);
    }
    return 0;
}

int cheats_on_life_lost_hook(uint16_t pc, void *user_ctx) {
    (void)pc;
    (void)user_ctx;
    if (g_cfg.infinite_lives && g_sb.rom.prg && g_sb.rom.verified_japan_rev &&
        g_sb.ram[AB_RAM_DEMO_FLAG] == 0u) {
        /* $E1F1 executes DEC $BE immediately after this hook; keep single-digit HUD range 1..9. */
        uint8_t cur = g_sb.ram[AB_RAM_LIVES];
        if (cur < 1u) cur = 1u;
        if (cur > 9u) cur = 9u;
        g_sb.ram[AB_RAM_LIVES] = (uint8_t)(cur + 1u);
    }
    return 0;
}
