#pragma once

#include "input_config.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SKYBURNER_SAVE_SLOT_COUNT 4u

typedef enum {
    SB_MODE_PURE = 0,
    SB_MODE_EXTENDED
} SkyburnerRunMode;

typedef enum {
    SB_ASPECT_1_1 = 0,
    SB_ASPECT_4_3,
    SB_ASPECT_16_9,
    SB_ASPECT_21_9,
    SB_ASPECT_32_9,
    SB_ASPECT_COUNT
} SkyburnerAspectMode;

typedef enum {
    SB_RES_AUTO = 0,
    SB_RES_1080P,
    SB_RES_1440P,
    SB_RES_4K,
    SB_RES_21_9_1080,
    SB_RES_21_9_1440,
    SB_RES_32_9_1080,
    SB_RES_32_9_1440,
    SB_RES_COUNT
} SkyburnerResolutionPreset;

typedef enum {
    SB_MENU_TAB_GAME = 0,
    SB_MENU_TAB_MODS,
    SB_MENU_TAB_CONTROLS,
    SB_MENU_TAB_DISPLAY,
    SB_MENU_TAB_COUNT
} SkyburnerMenuTab;

typedef enum {
    SB_SCANLINES_OFF = 0,
    SB_SCANLINES_LIGHT,
    SB_SCANLINES_MEDIUM,
    SB_SCANLINES_COUNT
} SkyburnerScanlineMode;

typedef enum {
    SB_MENU_NAV_NONE = 0,
    SB_MENU_NAV_UP,
    SB_MENU_NAV_DOWN,
    SB_MENU_NAV_LEFT,
    SB_MENU_NAV_RIGHT,
    SB_MENU_NAV_CONFIRM,
    SB_MENU_NAV_BACK,
    SB_MENU_NAV_PREV_TAB,
    SB_MENU_NAV_NEXT_TAB,
    SB_MENU_NAV_TOGGLE
} SkyburnerMenuNav;

typedef enum {
    SB_MENU_CMD_NONE = 0,
    SB_MENU_CMD_CLOSE,
    SB_MENU_CMD_SELECT_PURE,
    SB_MENU_CMD_SELECT_ENHANCED,
    SB_MENU_CMD_TOGGLE_EXTENDED_MODE,
    SB_MENU_CMD_RESET_MACHINE,
    SB_MENU_CMD_SAVE_SLOT,
    SB_MENU_CMD_LOAD_SLOT,
    SB_MENU_CMD_TOGGLE_PAUSE,
    SB_MENU_CMD_TOGGLE_REPLAY_REC,
    SB_MENU_CMD_QUIT,
    SB_MENU_CMD_TOGGLE_COOP_2JETS,
    SB_MENU_CMD_CYCLE_COOP_LIVES,
    SB_MENU_CMD_TOGGLE_INVULN,
    SB_MENU_CMD_TOGGLE_LIVES,
    SB_MENU_CMD_TOGGLE_MISSILES,
    SB_MENU_CMD_STEP_START_STAGE,
    SB_MENU_CMD_TOGGLE_HOOKS,
    SB_MENU_CMD_APPLY_STAGE_RESET,
    SB_MENU_CMD_CLEAR_CHEATS,
    SB_MENU_CMD_START_BIND_ACTION,
    SB_MENU_CMD_CYCLE_PRESET,
    SB_MENU_CMD_STEP_DEADZONE,
    SB_MENU_CMD_TOGGLE_SOCD,
    SB_MENU_CMD_RESET_CONTROLS,
    SB_MENU_CMD_TOGGLE_INTEGER_SCALE,
    SB_MENU_CMD_CYCLE_ASPECT,
    SB_MENU_CMD_CYCLE_RESOLUTION,
    SB_MENU_CMD_TOGGLE_WIDE_STATIC_CAM,
    SB_MENU_CMD_TOGGLE_WIDE_WINGS,
    SB_MENU_CMD_CYCLE_SCANLINES,
    SB_MENU_CMD_TOGGLE_FULLSCREEN,
    SB_MENU_CMD_TOGGLE_MUTE,
    SB_MENU_CMD_TOGGLE_HUD_BANNER,
    SB_MENU_CMD_CLEAR_REWIND,
    SB_MENU_CMD_RESET_DISPLAY
} SkyburnerMenuCmdType;

typedef struct {
    SkyburnerMenuCmdType type;
    int arg;
} SkyburnerMenuCmd;

typedef struct {
    bool open;
    bool startup_prompt;
    int startup_cursor;
    bool locked_pure;
    SkyburnerMenuTab tab;
    int cursor[SB_MENU_TAB_COUNT];
    int selected_slot;
    bool capturing_bind;
    SkyburnerAction capture_action;
    char status_banner[96];
} SkyburnerMenuState;

void menu_state_init(SkyburnerMenuState *st);
void menu_state_open_startup(SkyburnerMenuState *st, int default_cursor);
void menu_state_lock_pure(SkyburnerMenuState *st, bool locked);
int menu_state_item_count(SkyburnerMenuTab tab);
const char *menu_state_tab_label(SkyburnerMenuTab tab);
const char *menu_state_mode_label(bool extended);
const char *menu_state_aspect_label(SkyburnerAspectMode mode);
const char *menu_state_resolution_label(SkyburnerResolutionPreset preset);
const char *menu_state_scanline_label(SkyburnerScanlineMode mode);
void menu_state_set_status(SkyburnerMenuState *st, const char *msg);
void menu_state_open(SkyburnerMenuState *st, bool open);
SkyburnerMenuCmd menu_state_handle_nav(SkyburnerMenuState *st, SkyburnerMenuNav nav);
void menu_state_slot_path(int slot, const char *slot0_override, char *dst, size_t dst_cap);

#ifdef __cplusplus
}
#endif
