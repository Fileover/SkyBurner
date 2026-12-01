#include "cyc_hooks_rt.h"
#include "cyc_recomp.h"
#include "rom_identity.h"

#include <stdio.h>
#include <string.h>

#define SKYBURNER_MAX_PLUGINS 32
#define SKYBURNER_MAX_SITES   32

typedef struct {
    char id[64];
    uint16_t addr;
    SkyburnerHookCallback cb;
    void *user_ctx;
    bool enabled;
    int site_index;
} HookPlugin;

uint8_t cyc_hooks_armed = 0;
int32_t cyc_hook_passed = -1;
bool cyc_hook_hit = false;

static HookPlugin g_plugins[SKYBURNER_MAX_PLUGINS];
static int g_plugin_count = 0;
static CycHookStats g_site_stats[SKYBURNER_MAX_SITES];
static bool g_suspended = false;

extern uint8_t machine_peek_cpu(uint16_t addr);

static void recompute_armed(void) {
    if (g_suspended) {
        cyc_hooks_armed = 0;
        return;
    }
    for (int i = 0; i < g_plugin_count; ++i) {
        if (g_plugins[i].enabled) {
            cyc_hooks_armed = 1;
            return;
        }
    }
    cyc_hooks_armed = 0;
}

void skyburner_hook_reset_registry(void) {
    memset(g_plugins, 0, sizeof(g_plugins));
    memset(g_site_stats, 0, sizeof(g_site_stats));
    g_plugin_count = 0;
    g_suspended = false;
    cyc_hooks_armed = 0;
    cyc_hook_passed = -1;
    cyc_hook_hit = false;
}

int skyburner_hook_find_site(const char *id) {
    if (!id) return -1;
    for (uint32_t i = 0; i < cyc_native_hook_site_count; ++i) {
        if (cyc_native_hook_sites[i].id && strcmp(cyc_native_hook_sites[i].id, id) == 0) {
            return (int)i;
        }
    }
    return -1;
}

bool skyburner_hook_register(const char *id, uint16_t addr,
                             SkyburnerHookCallback cb, void *user_ctx) {
    if (!id || !id[0] || !cb || strlen(id) >= 64) return false;
    for (int i = 0; i < g_plugin_count; ++i) {
        if (strcmp(g_plugins[i].id, id) == 0) {
            return g_plugins[i].addr == addr && g_plugins[i].cb == cb;
        }
    }
    if (g_plugin_count >= SKYBURNER_MAX_PLUGINS) return false;
    HookPlugin *p = &g_plugins[g_plugin_count++];
    memset(p, 0, sizeof(*p));
    snprintf(p->id, sizeof(p->id), "%s", id);
    p->addr = addr;
    p->cb = cb;
    p->user_ctx = user_ctx;
    p->enabled = false;
    p->site_index = -1;
    return true;
}

bool skyburner_hook_set_enabled(const char *id, bool enabled) {
    if (!id) return false;
    for (int i = 0; i < g_plugin_count; ++i) {
        if (strcmp(g_plugins[i].id, id) == 0) {
            g_plugins[i].enabled = enabled;
            recompute_armed();
            return true;
        }
    }
    return false;
}

void skyburner_hook_disable_all(void) {
    for (int i = 0; i < g_plugin_count; ++i) {
        g_plugins[i].enabled = false;
    }
    recompute_armed();
}

bool cyc_hooks_validate(void) {
    for (int i = 0; i < g_plugin_count; ++i) {
        int site = -1;
        for (uint32_t s = 0; s < cyc_native_hook_site_count; ++s) {
            const CycHookSite *cs = &cyc_native_hook_sites[s];
            if (cs->id && strcmp(cs->id, g_plugins[i].id) == 0) {
                site = (int)s;
                break;
            }
        }
        if (site < 0) {
            fprintf(stderr, "[cyc_hooks] ERROR: plugin '%s' ($%04X) has no matching [[mod_function_hook]] site.\n",
                    g_plugins[i].id, g_plugins[i].addr);
            return false;
        }
        if (cyc_native_hook_sites[site].addr != g_plugins[i].addr) {
            fprintf(stderr, "[cyc_hooks] ERROR: plugin '%s' addr $%04X != site addr $%04X.\n",
                    g_plugins[i].id, g_plugins[i].addr, cyc_native_hook_sites[site].addr);
            return false;
        }
        g_plugins[i].site_index = site;
    }
    return true;
}

static bool site_content_matches(const CycHookSite *site) {
    if (site->len == 0) return true;
    uint8_t buf[256];
    size_t len = site->len;
    for (size_t i = 0; i < len; ++i) {
        buf[i] = machine_peek_cpu((uint16_t)(site->addr + (uint16_t)i));
    }
    return skyburner_crc32(buf, len) == site->crc32;
}

bool cyc_hooks_due(uint16_t pc) {
    if (!cyc_hooks_armed) return false;
    for (int i = 0; i < g_plugin_count; ++i) {
        if (g_plugins[i].enabled && g_plugins[i].addr == pc) {
            return true;
        }
    }
    return false;
}

void cyc_hooks_fire(uint16_t pc) {
    if (!cyc_hooks_armed) return;
    bool handled = false;
    for (int i = 0; i < g_plugin_count; ++i) {
        HookPlugin *p = &g_plugins[i];
        if (!p->enabled || p->addr != pc) continue;
        int s = p->site_index;
        if (s < 0 || (uint32_t)s >= cyc_native_hook_site_count) {
            s = skyburner_hook_find_site(p->id);
            p->site_index = s;
        }
        if (s < 0 || s >= SKYBURNER_MAX_SITES) continue;

        if (!site_content_matches(&cyc_native_hook_sites[s])) {
            g_site_stats[s].mismatched++;
            continue;
        }

        g_site_stats[s].fired++;
        if (p->cb(pc, p->user_ctx) != 0) {
            g_site_stats[s].handled++;
            uint8_t lo = machine_peek_cpu((uint16_t)(0x0100u | (uint8_t)(cpu.s + 1u)));
            uint8_t hi = machine_peek_cpu((uint16_t)(0x0100u | (uint8_t)(cpu.s + 2u)));
            cpu.s = (uint8_t)(cpu.s + 2u);
            cpu.pc = (uint16_t)((lo | ((uint16_t)hi << 8)) + 1u);
            handled = true;
            break;
        }
    }
    if (!handled) {
        cyc_hook_passed = (int32_t)pc;
    }
}

void cyc_hooks_suspend(bool suspended) {
    g_suspended = suspended;
    recompute_armed();
}

void cyc_hooks_frame_end(void) {
}

void cyc_hooks_stats(int site, CycHookStats *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (site < 0) {
        uint32_t count = cyc_native_hook_site_count;
        if (count > SKYBURNER_MAX_SITES) count = SKYBURNER_MAX_SITES;
        for (uint32_t i = 0; i < count; ++i) {
            out->fired += g_site_stats[i].fired;
            out->handled += g_site_stats[i].handled;
            out->mismatched += g_site_stats[i].mismatched;
        }
        return;
    }
    if ((uint32_t)site < cyc_native_hook_site_count && site < SKYBURNER_MAX_SITES) {
        *out = g_site_stats[site];
    }
}
