#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SKYBURNER_INPUT_CONFIG_VERSION 1u
#define SKYBURNER_KEY_NAME_MAX 24u

typedef enum {
    SB_ACT_UP = 0,
    SB_ACT_DOWN,
    SB_ACT_LEFT,
    SB_ACT_RIGHT,
    SB_ACT_A,
    SB_ACT_B,
    SB_ACT_START,
    SB_ACT_SELECT,
    SB_ACT_REWIND,
    SB_ACT_COUNT
} SkyburnerAction;

typedef enum {
    PS_BTN_NONE = 0,
    PS_BTN_CROSS,
    PS_BTN_CIRCLE,
    PS_BTN_SQUARE,
    PS_BTN_TRIANGLE,
    PS_BTN_L1,
    PS_BTN_R1,
    PS_BTN_L2,
    PS_BTN_R2,
    PS_BTN_L3,
    PS_BTN_R3,
    PS_BTN_DPAD_UP,
    PS_BTN_DPAD_DOWN,
    PS_BTN_DPAD_LEFT,
    PS_BTN_DPAD_RIGHT,
    PS_BTN_OPTIONS,
    PS_BTN_SHARE,
    PS_BTN_COUNT
} SkyburnerPsButton;

typedef struct {
    char key_primary[SB_ACT_COUNT][SKYBURNER_KEY_NAME_MAX];
    char key_alt[SB_ACT_COUNT][SKYBURNER_KEY_NAME_MAX];
    SkyburnerPsButton pad_primary[SB_ACT_COUNT];
    SkyburnerPsButton pad_alt[SB_ACT_COUNT];
    int assigned_gamepad_slot; /* -1 = auto-assign, 0..3 = specific connected gamepad index */
    float analog_deadzone;     /* radial deadzone in [0.05f, 0.85f] */
} SkyburnerPlayerProfile;

typedef struct {
    uint32_t version;
    char profile_name[32];
    bool socd_neutral;
    SkyburnerPlayerProfile players[2];
} SkyburnerInputConfig;

void input_config_set_defaults(SkyburnerInputConfig *cfg);
bool input_config_apply_preset(SkyburnerInputConfig *cfg, const char *preset_name);

const char *input_config_action_name(SkyburnerAction act);
const char *input_config_action_label(SkyburnerAction act);
const char *input_config_ps_button_name(SkyburnerPsButton btn);
bool input_config_parse_ps_button(const char *name, SkyburnerPsButton *out_btn);
bool input_config_is_reserved_key(const char *key_name);

bool input_config_rebind_key(SkyburnerInputConfig *cfg, int player, SkyburnerAction action,
                             const char *key_name, bool allow_swap,
                             SkyburnerAction *out_conflict_action,
                             char *err_buf, size_t err_cap);
bool input_config_rebind_pad(SkyburnerInputConfig *cfg, int player, SkyburnerAction action,
                             SkyburnerPsButton btn, bool allow_swap,
                             SkyburnerAction *out_conflict_action,
                             char *err_buf, size_t err_cap);

bool input_config_save_file(const SkyburnerInputConfig *cfg, const char *path,
                            char *err_buf, size_t err_cap);
bool input_config_load_file(const char *path, SkyburnerInputConfig *out_cfg,
                            char *err_buf, size_t err_cap);
void input_config_print_summary(const SkyburnerInputConfig *cfg);

#ifdef __cplusplus
}
#endif
