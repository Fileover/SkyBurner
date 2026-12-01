#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint64_t nmi_hits;
    uint64_t ctrl_hits;
} SkyburnerGameTelemetry;

bool skyburner_game_register_hooks(bool enable_hooks);
void skyburner_game_set_hooks_enabled(bool enable_hooks);
bool skyburner_game_hooks_enabled(void);
void skyburner_game_reset_telemetry(void);
SkyburnerGameTelemetry skyburner_game_telemetry(void);

#ifdef __cplusplus
}
#endif
