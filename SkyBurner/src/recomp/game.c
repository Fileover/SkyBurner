#include "game.h"
#include "cheats.h"
#include "cyc_hooks_rt.h"

static SkyburnerGameTelemetry g_telemetry = {0};
static bool g_hooks_enabled = false;

static int skyburner_hook_observer(uint16_t pc, void *user_ctx) {
    (void)user_ctx;
    if (pc == 0xE4B7u) {
        g_telemetry.nmi_hits++;
    } else if (pc == 0xC4D3u) {
        g_telemetry.ctrl_hits++;
    }
    /* Passive observer preserves exact stock execution by returning 0. */
    return 0;
}

bool skyburner_game_register_hooks(bool enable_hooks) {
    skyburner_hook_reset_registry();
    skyburner_game_reset_telemetry();
    g_hooks_enabled = false;

    if (!skyburner_hook_register("skyburner.nmi.frame_sync", 0xE4B7u,
                                 skyburner_hook_observer, &g_telemetry) ||
        !skyburner_hook_register("skyburner.input.poll_controllers", 0xC4D3u,
                                 skyburner_hook_observer, &g_telemetry) ||
        !skyburner_hook_register("skyburner.gameplay.enemy_collision", 0xD9F0u,
                                 cheats_on_enemy_collision_hook, NULL) ||
        !skyburner_hook_register("skyburner.gameplay.canyon_collision", 0xE14Cu,
                                 cheats_on_canyon_collision_hook, NULL) ||
        !skyburner_hook_register("skyburner.gameplay.stage_init", 0xDD12u,
                                 cheats_on_stage_init_hook, NULL) ||
        !skyburner_hook_register("skyburner.gameplay.life_lost", 0xE1F1u,
                                 cheats_on_life_lost_hook, NULL) ||
        !cyc_hooks_validate()) {
        return false;
    }

    skyburner_game_set_hooks_enabled(enable_hooks);
    cheats_sync_hooks();
    return true;
}

void skyburner_game_set_hooks_enabled(bool enable_hooks) {
    g_hooks_enabled = enable_hooks;
    skyburner_hook_set_enabled("skyburner.nmi.frame_sync", enable_hooks);
    skyburner_hook_set_enabled("skyburner.input.poll_controllers", enable_hooks);
}

bool skyburner_game_hooks_enabled(void) {
    return g_hooks_enabled;
}

void skyburner_game_reset_telemetry(void) {
    g_telemetry.nmi_hits = 0;
    g_telemetry.ctrl_hits = 0;
}

SkyburnerGameTelemetry skyburner_game_telemetry(void) {
    return g_telemetry;
}
