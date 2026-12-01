#include "menu_state.h"

#include <stdio.h>
#include <string.h>

static const int TAB_ITEM_COUNTS[SB_MENU_TAB_COUNT] = {
    9,  /* GAME */
    9,  /* MODS */
    13, /* CTRL */
    11  /* DISP */
};

static const char *TAB_LABELS[SB_MENU_TAB_COUNT] = {
    "GAME",
    "MODS",
    "CTRL",
    "DISP"
};

static const char *ASPECT_LABELS[SB_ASPECT_COUNT] = {
    "1:1 Px",
    "4:3",
    "16:9",
    "21:9",
    "32:9"
};

static const char *RES_LABELS[SB_RES_COUNT] = {
    "Auto",
    "1080p",
    "1440p",
    "4K UHD",
    "21:9 1080",
    "21:9 1440",
    "32:9 1080",
    "32:9 1440"
};

static const char *SCANLINE_LABELS[SB_SCANLINES_COUNT] = {
    "OFF",
    "Light",
    "Medium"
};

void menu_state_init(SkyburnerMenuState *st) {
    if (!st) return;
    memset(st, 0, sizeof(*st));
    st->tab = SB_MENU_TAB_GAME;
    st->selected_slot = 0;
}

void menu_state_open_startup(SkyburnerMenuState *st, int default_cursor) {
    if (!st) return;
    st->startup_prompt = true;
    st->open = false;
    st->locked_pure = false;
    st->capturing_bind = false;
    st->startup_cursor = default_cursor ? 1 : 0;
}

void menu_state_lock_pure(SkyburnerMenuState *st, bool locked) {
    if (!st) return;
    st->locked_pure = locked;
    if (locked) {
        st->open = false;
        st->startup_prompt = false;
        st->capturing_bind = false;
    }
}

int menu_state_item_count(SkyburnerMenuTab tab) {
    if ((unsigned)tab >= SB_MENU_TAB_COUNT) return 0;
    return TAB_ITEM_COUNTS[tab];
}

const char *menu_state_tab_label(SkyburnerMenuTab tab) {
    if ((unsigned)tab >= SB_MENU_TAB_COUNT) return "";
    return TAB_LABELS[tab];
}

const char *menu_state_mode_label(bool extended) {
    return extended ? "Enhanced" : "Pure";
}

const char *menu_state_aspect_label(SkyburnerAspectMode mode) {
    if ((unsigned)mode >= SB_ASPECT_COUNT) return "1:1 Px";
    return ASPECT_LABELS[mode];
}

const char *menu_state_resolution_label(SkyburnerResolutionPreset preset) {
    if ((unsigned)preset >= SB_RES_COUNT) return "Auto";
    return RES_LABELS[preset];
}

const char *menu_state_scanline_label(SkyburnerScanlineMode mode) {
    if ((unsigned)mode >= SB_SCANLINES_COUNT) return "OFF";
    return SCANLINE_LABELS[mode];
}

void menu_state_set_status(SkyburnerMenuState *st, const char *msg) {
    if (!st) return;
    if (!msg) {
        st->status_banner[0] = '\0';
        return;
    }
    snprintf(st->status_banner, sizeof(st->status_banner), "%s", msg);
}

void menu_state_open(SkyburnerMenuState *st, bool open) {
    if (!st) return;
    if (st->locked_pure && open) return;
    st->open = open;
    st->capturing_bind = false;
}

static SkyburnerMenuCmd handle_tab_game(SkyburnerMenuState *st, int cur, SkyburnerMenuNav nav) {
    SkyburnerMenuCmd cmd = { SB_MENU_CMD_NONE, 0 };
    bool is_confirm = (nav == SB_MENU_NAV_CONFIRM);
    bool is_lr = (nav == SB_MENU_NAV_LEFT || nav == SB_MENU_NAV_RIGHT);

    switch (cur) {
    case 0:
        if (is_confirm) {
            st->open = false;
            cmd.type = SB_MENU_CMD_CLOSE;
        }
        break;
    case 1:
        if (is_confirm || is_lr) cmd.type = SB_MENU_CMD_TOGGLE_EXTENDED_MODE;
        break;
    case 2:
        if (is_confirm) cmd.type = SB_MENU_CMD_RESET_MACHINE;
        break;
    case 3:
        if (nav == SB_MENU_NAV_LEFT) {
            st->selected_slot = (st->selected_slot + (int)SKYBURNER_SAVE_SLOT_COUNT - 1)
                                % (int)SKYBURNER_SAVE_SLOT_COUNT;
        } else if (nav == SB_MENU_NAV_RIGHT || is_confirm) {
            st->selected_slot = (st->selected_slot + 1) % (int)SKYBURNER_SAVE_SLOT_COUNT;
        }
        break;
    case 4:
        if (is_confirm) {
            cmd.type = SB_MENU_CMD_SAVE_SLOT;
            cmd.arg = st->selected_slot;
        }
        break;
    case 5:
        if (is_confirm) {
            cmd.type = SB_MENU_CMD_LOAD_SLOT;
            cmd.arg = st->selected_slot;
        }
        break;
    case 6:
        if (is_confirm || is_lr) cmd.type = SB_MENU_CMD_TOGGLE_PAUSE;
        break;
    case 7:
        if (is_confirm) cmd.type = SB_MENU_CMD_TOGGLE_REPLAY_REC;
        break;
    case 8:
        if (is_confirm) cmd.type = SB_MENU_CMD_QUIT;
        break;
    default:
        break;
    }
    return cmd;
}

static SkyburnerMenuCmd handle_tab_mods(int cur, SkyburnerMenuNav nav) {
    SkyburnerMenuCmd cmd = { SB_MENU_CMD_NONE, 0 };
    bool is_confirm = (nav == SB_MENU_NAV_CONFIRM);
    bool is_lr = (nav == SB_MENU_NAV_LEFT || nav == SB_MENU_NAV_RIGHT);

    switch (cur) {
    case 0:
        if (is_confirm || is_lr) cmd.type = SB_MENU_CMD_TOGGLE_COOP_2JETS;
        break;
    case 1:
        if (is_confirm || is_lr) cmd.type = SB_MENU_CMD_CYCLE_COOP_LIVES;
        break;
    case 2:
        if (is_confirm || is_lr) cmd.type = SB_MENU_CMD_TOGGLE_INVULN;
        break;
    case 3:
        if (is_confirm || is_lr) cmd.type = SB_MENU_CMD_TOGGLE_LIVES;
        break;
    case 4:
        if (is_confirm || is_lr) cmd.type = SB_MENU_CMD_TOGGLE_MISSILES;
        break;
    case 5:
        if (nav == SB_MENU_NAV_LEFT) {
            cmd.type = SB_MENU_CMD_STEP_START_STAGE;
            cmd.arg = -1;
        } else if (nav == SB_MENU_NAV_RIGHT || is_confirm) {
            cmd.type = SB_MENU_CMD_STEP_START_STAGE;
            cmd.arg = 1;
        }
        break;
    case 6:
        if (is_confirm || is_lr) cmd.type = SB_MENU_CMD_TOGGLE_HOOKS;
        break;
    case 7:
        if (is_confirm) cmd.type = SB_MENU_CMD_APPLY_STAGE_RESET;
        break;
    case 8:
        if (is_confirm) cmd.type = SB_MENU_CMD_CLEAR_CHEATS;
        break;
    default:
        break;
    }
    return cmd;
}

static SkyburnerMenuCmd handle_tab_controls(SkyburnerMenuState *st, int cur, SkyburnerMenuNav nav) {
    SkyburnerMenuCmd cmd = { SB_MENU_CMD_NONE, 0 };
    bool is_confirm = (nav == SB_MENU_NAV_CONFIRM);
    bool is_lr = (nav == SB_MENU_NAV_LEFT || nav == SB_MENU_NAV_RIGHT);

    if (cur >= 0 && cur < SB_ACT_COUNT) {
        if (is_confirm) {
            st->capturing_bind = true;
            st->capture_action = (SkyburnerAction)cur;
            menu_state_set_status(st, "Press Key or PS Button...");
            cmd.type = SB_MENU_CMD_START_BIND_ACTION;
            cmd.arg = cur;
        }
        return cmd;
    }

    switch (cur) {
    case 9:
        if (nav == SB_MENU_NAV_LEFT) {
            cmd.type = SB_MENU_CMD_CYCLE_PRESET;
            cmd.arg = -1;
        } else if (nav == SB_MENU_NAV_RIGHT || is_confirm) {
            cmd.type = SB_MENU_CMD_CYCLE_PRESET;
            cmd.arg = 1;
        }
        break;
    case 10:
        if (nav == SB_MENU_NAV_LEFT) {
            cmd.type = SB_MENU_CMD_STEP_DEADZONE;
            cmd.arg = -1;
        } else if (nav == SB_MENU_NAV_RIGHT || is_confirm) {
            cmd.type = SB_MENU_CMD_STEP_DEADZONE;
            cmd.arg = 1;
        }
        break;
    case 11:
        if (is_confirm || is_lr) cmd.type = SB_MENU_CMD_TOGGLE_SOCD;
        break;
    case 12:
        if (is_confirm) cmd.type = SB_MENU_CMD_RESET_CONTROLS;
        break;
    default:
        break;
    }
    return cmd;
}

static SkyburnerMenuCmd handle_tab_display(int cur, SkyburnerMenuNav nav) {
    SkyburnerMenuCmd cmd = { SB_MENU_CMD_NONE, 0 };
    bool is_confirm = (nav == SB_MENU_NAV_CONFIRM);
    bool is_lr = (nav == SB_MENU_NAV_LEFT || nav == SB_MENU_NAV_RIGHT);

    switch (cur) {
    case 0:
        if (is_confirm || is_lr) cmd.type = SB_MENU_CMD_TOGGLE_INTEGER_SCALE;
        break;
    case 1:
        if (nav == SB_MENU_NAV_LEFT) {
            cmd.type = SB_MENU_CMD_CYCLE_ASPECT;
            cmd.arg = -1;
        } else if (nav == SB_MENU_NAV_RIGHT || is_confirm) {
            cmd.type = SB_MENU_CMD_CYCLE_ASPECT;
            cmd.arg = 1;
        }
        break;
    case 2:
        if (nav == SB_MENU_NAV_LEFT) {
            cmd.type = SB_MENU_CMD_CYCLE_RESOLUTION;
            cmd.arg = -1;
        } else if (nav == SB_MENU_NAV_RIGHT || is_confirm) {
            cmd.type = SB_MENU_CMD_CYCLE_RESOLUTION;
            cmd.arg = 1;
        }
        break;
    case 3:
        if (is_confirm || is_lr) cmd.type = SB_MENU_CMD_TOGGLE_WIDE_STATIC_CAM;
        break;
    case 4:
        if (is_confirm || is_lr) cmd.type = SB_MENU_CMD_TOGGLE_WIDE_WINGS;
        break;
    case 5:
        if (nav == SB_MENU_NAV_LEFT) {
            cmd.type = SB_MENU_CMD_CYCLE_SCANLINES;
            cmd.arg = -1;
        } else if (nav == SB_MENU_NAV_RIGHT || is_confirm) {
            cmd.type = SB_MENU_CMD_CYCLE_SCANLINES;
            cmd.arg = 1;
        }
        break;
    case 6:
        if (is_confirm || is_lr) cmd.type = SB_MENU_CMD_TOGGLE_FULLSCREEN;
        break;
    case 7:
        if (is_confirm || is_lr) cmd.type = SB_MENU_CMD_TOGGLE_MUTE;
        break;
    case 8:
        if (is_confirm || is_lr) cmd.type = SB_MENU_CMD_TOGGLE_HUD_BANNER;
        break;
    case 9:
        if (is_confirm) cmd.type = SB_MENU_CMD_CLEAR_REWIND;
        break;
    case 10:
        if (is_confirm) cmd.type = SB_MENU_CMD_RESET_DISPLAY;
        break;
    default:
        break;
    }
    return cmd;
}

SkyburnerMenuCmd menu_state_handle_nav(SkyburnerMenuState *st, SkyburnerMenuNav nav) {
    SkyburnerMenuCmd cmd = { SB_MENU_CMD_NONE, 0 };
    if (!st || nav == SB_MENU_NAV_NONE) return cmd;

    if (st->startup_prompt) {
        if (nav == SB_MENU_NAV_UP || nav == SB_MENU_NAV_DOWN ||
            nav == SB_MENU_NAV_LEFT || nav == SB_MENU_NAV_RIGHT) {
            st->startup_cursor ^= 1;
        } else if (nav == SB_MENU_NAV_CONFIRM) {
            st->startup_prompt = false;
            if (st->startup_cursor == 0) {
                st->locked_pure = true;
                st->open = false;
                cmd.type = SB_MENU_CMD_SELECT_PURE;
            } else {
                st->locked_pure = false;
                st->open = false;
                cmd.type = SB_MENU_CMD_SELECT_ENHANCED;
            }
        } else if (nav == SB_MENU_NAV_BACK) {
            cmd.type = SB_MENU_CMD_QUIT;
        }
        return cmd;
    }

    if (st->locked_pure) {
        return cmd;
    }

    if (nav == SB_MENU_NAV_TOGGLE) {
        st->capturing_bind = false;
        st->open = !st->open;
        if (!st->open) {
            cmd.type = SB_MENU_CMD_CLOSE;
        }
        return cmd;
    }

    if (!st->open) return cmd;

    if (st->capturing_bind) {
        if (nav == SB_MENU_NAV_BACK) {
            st->capturing_bind = false;
            menu_state_set_status(st, "Bind Cancelled");
        }
        return cmd;
    }

    if (nav == SB_MENU_NAV_BACK) {
        st->open = false;
        cmd.type = SB_MENU_CMD_CLOSE;
        return cmd;
    }

    if (nav == SB_MENU_NAV_PREV_TAB) {
        st->tab = (SkyburnerMenuTab)(((int)st->tab + (int)SB_MENU_TAB_COUNT - 1)
                                     % (int)SB_MENU_TAB_COUNT);
        return cmd;
    }
    if (nav == SB_MENU_NAV_NEXT_TAB) {
        st->tab = (SkyburnerMenuTab)(((int)st->tab + 1) % (int)SB_MENU_TAB_COUNT);
        return cmd;
    }

    int count = menu_state_item_count(st->tab);
    if (count <= 0) return cmd;
    int cur = st->cursor[st->tab];
    if (cur < 0 || cur >= count) cur = 0;

    if (nav == SB_MENU_NAV_UP) {
        st->cursor[st->tab] = (cur + count - 1) % count;
        return cmd;
    }
    if (nav == SB_MENU_NAV_DOWN) {
        st->cursor[st->tab] = (cur + 1) % count;
        return cmd;
    }

    st->cursor[st->tab] = cur;
    switch (st->tab) {
    case SB_MENU_TAB_GAME:     return handle_tab_game(st, cur, nav);
    case SB_MENU_TAB_MODS:     return handle_tab_mods(cur, nav);
    case SB_MENU_TAB_CONTROLS: return handle_tab_controls(st, cur, nav);
    case SB_MENU_TAB_DISPLAY:  return handle_tab_display(cur, nav);
    default:                   return cmd;
    }
}

void menu_state_slot_path(int slot, const char *slot0_override, char *dst, size_t dst_cap) {
    if (!dst || dst_cap == 0) return;
    if (slot < 0 || slot >= (int)SKYBURNER_SAVE_SLOT_COUNT) slot = 0;
    if (slot == 0 && slot0_override && slot0_override[0]) {
        snprintf(dst, dst_cap, "%s", slot0_override);
        return;
    }
    snprintf(dst, dst_cap, "skyburner_slot%d.sbs", slot);
}
