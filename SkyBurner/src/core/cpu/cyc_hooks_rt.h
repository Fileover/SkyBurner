#pragma once

#include "cyc_hooks.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int (*SkyburnerHookCallback)(uint16_t pc, void *user_ctx);

bool skyburner_hook_register(const char *id, uint16_t addr,
                             SkyburnerHookCallback cb, void *user_ctx);
bool skyburner_hook_set_enabled(const char *id, bool enabled);
void skyburner_hook_disable_all(void);
void skyburner_hook_reset_registry(void);
int  skyburner_hook_find_site(const char *id);

#ifdef __cplusplus
}
#endif
