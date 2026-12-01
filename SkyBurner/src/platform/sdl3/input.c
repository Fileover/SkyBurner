#include "platform_sdl3.h"
#include "controller_input.h"

#include <stdio.h>
#include <string.h>

static void rebuild_scancode_cache(Sdl3Input *inp) {
    for (int p = 0; p < 2; ++p) {
        const SkyburnerPlayerProfile *prof = &inp->config.players[p];
        for (int a = 0; a < SB_ACT_COUNT; ++a) {
            inp->key_scancodes_pri[p][a] = prof->key_primary[a][0]
                ? SDL_GetScancodeFromName(prof->key_primary[a])
                : SDL_SCANCODE_UNKNOWN;
            inp->key_scancodes_alt[p][a] = prof->key_alt[a][0]
                ? SDL_GetScancodeFromName(prof->key_alt[a])
                : SDL_SCANCODE_UNKNOWN;
        }
    }
}

static void assign_gamepad(Sdl3Input *inp, SDL_JoystickID id) {
    for (int i = 0; i < SKYBURNER_MAX_GAMEPADS; ++i) {
        if (inp->devices[i] && inp->device_ids[i] == id) return;
    }
    for (int i = 0; i < SKYBURNER_MAX_GAMEPADS; ++i) {
        if (!inp->devices[i]) {
            SDL_Gamepad *gp = SDL_OpenGamepad(id);
            if (gp) {
                inp->devices[i] = gp;
                inp->device_ids[i] = id;
                inp->trig_l2_down[i] = false;
                inp->trig_r2_down[i] = false;
            }
            return;
        }
    }
}

static void remove_gamepad(Sdl3Input *inp, SDL_JoystickID id) {
    for (int i = 0; i < SKYBURNER_MAX_GAMEPADS; ++i) {
        if (inp->devices[i] && inp->device_ids[i] == id) {
            SDL_CloseGamepad(inp->devices[i]);
            inp->devices[i] = NULL;
            inp->device_ids[i] = 0;
            inp->trig_l2_down[i] = false;
            inp->trig_r2_down[i] = false;
        }
    }
}

static SDL_Gamepad *resolve_seat_gamepad(const Sdl3Input *inp, int seat, int *out_slot) {
    if (!inp || seat < 0 || seat > 1) return NULL;

    int used_by_p1 = -1;
    if (seat == 1) {
        resolve_seat_gamepad(inp, 0, &used_by_p1);
    }

    int pref = inp->config.players[seat].assigned_gamepad_slot;
    if (pref >= 0 && pref < SKYBURNER_MAX_GAMEPADS) {
        if (pref != used_by_p1 && inp->devices[pref]) {
            if (out_slot) *out_slot = pref;
            return inp->devices[pref];
        }
        if (out_slot) *out_slot = -1;
        return NULL;
    }

    for (int i = 0; i < SKYBURNER_MAX_GAMEPADS; ++i) {
        if (i != used_by_p1 && inp->devices[i]) {
            if (out_slot) *out_slot = i;
            return inp->devices[i];
        }
    }
    if (out_slot) *out_slot = -1;
    return NULL;
}

static bool is_ps_button_pressed(SDL_Gamepad *gp, SkyburnerPsButton btn) {
    if (!gp || btn == PS_BTN_NONE) return false;
    switch (btn) {
    case PS_BTN_CROSS:      return SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_SOUTH);
    case PS_BTN_CIRCLE:     return SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_EAST);
    case PS_BTN_SQUARE:     return SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_WEST);
    case PS_BTN_TRIANGLE:   return SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_NORTH);
    case PS_BTN_L1:         return SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
    case PS_BTN_R1:         return SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    case PS_BTN_L2:         return SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 12000;
    case PS_BTN_R2:         return SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 12000;
    case PS_BTN_L3:         return SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_LEFT_STICK);
    case PS_BTN_R3:         return SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_RIGHT_STICK);
    case PS_BTN_DPAD_UP:    return SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_DPAD_UP);
    case PS_BTN_DPAD_DOWN:  return SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    case PS_BTN_DPAD_LEFT:  return SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
    case PS_BTN_DPAD_RIGHT: return SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    case PS_BTN_OPTIONS:    return SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_START);
    case PS_BTN_SHARE:      return SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_BACK);
    default:                return false;
    }
}

static SkyburnerPsButton sdl_button_to_ps(uint8_t button) {
    switch ((SDL_GamepadButton)button) {
    case SDL_GAMEPAD_BUTTON_SOUTH:          return PS_BTN_CROSS;
    case SDL_GAMEPAD_BUTTON_EAST:           return PS_BTN_CIRCLE;
    case SDL_GAMEPAD_BUTTON_WEST:           return PS_BTN_SQUARE;
    case SDL_GAMEPAD_BUTTON_NORTH:          return PS_BTN_TRIANGLE;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:  return PS_BTN_L1;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return PS_BTN_R1;
    case SDL_GAMEPAD_BUTTON_LEFT_STICK:     return PS_BTN_L3;
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK:    return PS_BTN_R3;
    case SDL_GAMEPAD_BUTTON_DPAD_UP:        return PS_BTN_DPAD_UP;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:      return PS_BTN_DPAD_DOWN;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:      return PS_BTN_DPAD_LEFT;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:     return PS_BTN_DPAD_RIGHT;
    case SDL_GAMEPAD_BUTTON_START:          return PS_BTN_OPTIONS;
    case SDL_GAMEPAD_BUTTON_BACK:           return PS_BTN_SHARE;
    default:                                return PS_BTN_NONE;
    }
}

static bool is_player_action_held(const Sdl3Input *inp, int player, SkyburnerAction act, SDL_Gamepad *gp) {
    if (!inp || player < 0 || player > 1 || (unsigned)act >= SB_ACT_COUNT) return false;
    SDL_Scancode sc1 = inp->key_scancodes_pri[player][act];
    SDL_Scancode sc2 = inp->key_scancodes_alt[player][act];
    if (sc1 != SDL_SCANCODE_UNKNOWN && sc1 < SDL_SCANCODE_COUNT && inp->key_state[sc1]) return true;
    if (sc2 != SDL_SCANCODE_UNKNOWN && sc2 < SDL_SCANCODE_COUNT && inp->key_state[sc2]) return true;

    const SkyburnerPlayerProfile *prof = &inp->config.players[player];
    if (gp) {
        if (is_ps_button_pressed(gp, prof->pad_primary[act])) return true;
        if (is_ps_button_pressed(gp, prof->pad_alt[act])) return true;
    }
    return false;
}

static void push_menu_nav(Sdl3HostActions *actions, SkyburnerMenuNav nav) {
    if (!actions || nav == SB_MENU_NAV_NONE) return;
    if (actions->menu_nav_count < SKYBURNER_MAX_MENU_NAV_EVENTS) {
        actions->menu_nav[actions->menu_nav_count++] = nav;
    }
}

static void handle_single_bind_key(Sdl3Input *inp, SkyburnerAction act, SDL_Scancode sc,
                                   Sdl3HostActions *actions) {
    if (sc == SDL_SCANCODE_ESCAPE) {
        actions->bind_cancelled = true;
        snprintf(actions->bind_notice, sizeof(actions->bind_notice), "Bind Cancelled");
        return;
    }

    const char *kname = SDL_GetScancodeName(sc);
    if (!kname || !kname[0]) return;

    char err[96];
    SkyburnerAction conflict = SB_ACT_COUNT;
    if (!input_config_rebind_key(&inp->config, 0, act, kname, true, &conflict, err, sizeof(err))) {
        snprintf(actions->bind_notice, sizeof(actions->bind_notice), "%.90s", err);
        return;
    }

    rebuild_scancode_cache(inp);
    actions->bind_captured = true;
    if (conflict < SB_ACT_COUNT) {
        snprintf(actions->bind_notice, sizeof(actions->bind_notice),
                 "Swapped %s <-> %s",
                 input_config_action_label(act),
                 input_config_action_label(conflict));
    } else {
        snprintf(actions->bind_notice, sizeof(actions->bind_notice),
                 "Bound %s <- %s",
                 input_config_action_label(act),
                 kname);
    }
}

static void handle_single_bind_ps(Sdl3Input *inp, SkyburnerAction act, SkyburnerPsButton psb,
                                  Sdl3HostActions *actions) {
    if (psb == PS_BTN_NONE) return;

    char err[96];
    SkyburnerAction conflict = SB_ACT_COUNT;
    if (!input_config_rebind_pad(&inp->config, 0, act, psb, true, &conflict, err, sizeof(err))) {
        snprintf(actions->bind_notice, sizeof(actions->bind_notice), "%.90s", err);
        return;
    }

    actions->bind_captured = true;
    if (conflict < SB_ACT_COUNT) {
        snprintf(actions->bind_notice, sizeof(actions->bind_notice),
                 "Swapped %s <-> %s",
                 input_config_action_label(act),
                 input_config_action_label(conflict));
    } else {
        snprintf(actions->bind_notice, sizeof(actions->bind_notice),
                 "Bound %s <- %s",
                 input_config_action_label(act),
                 input_config_ps_button_name(psb));
    }
}

static int find_device_index(const Sdl3Input *inp, SDL_JoystickID id) {
    for (int i = 0; i < SKYBURNER_MAX_GAMEPADS; ++i) {
        if (inp->devices[i] && inp->device_ids[i] == id) return i;
    }
    return -1;
}

void sdl3_input_init(Sdl3Input *inp, const SkyburnerInputConfig *initial_cfg) {
    if (!inp) return;
    memset(inp, 0, sizeof(*inp));
    if (initial_cfg) {
        inp->config = *initial_cfg;
    } else {
        input_config_set_defaults(&inp->config);
    }
    rebuild_scancode_cache(inp);

    int count = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);
    if (ids) {
        for (int i = 0; i < count; ++i) {
            assign_gamepad(inp, ids[i]);
        }
        SDL_free(ids);
    }
}

void sdl3_input_shutdown(Sdl3Input *inp) {
    if (!inp) return;
    for (int i = 0; i < SKYBURNER_MAX_GAMEPADS; ++i) {
        if (inp->devices[i]) {
            SDL_CloseGamepad(inp->devices[i]);
            inp->devices[i] = NULL;
            inp->device_ids[i] = 0;
            inp->trig_l2_down[i] = false;
            inp->trig_r2_down[i] = false;
        }
    }
    memset(inp->key_state, 0, sizeof(inp->key_state));
    inp->menu_blocking = false;
    inp->l1_r1_combo_latched = false;
    inp->stick_up_down = false;
    inp->stick_down_down = false;
    inp->stick_left_down = false;
    inp->stick_right_down = false;
}

void sdl3_input_apply_config(Sdl3Input *inp, const SkyburnerInputConfig *cfg) {
    if (!inp || !cfg) return;
    inp->config = *cfg;
    rebuild_scancode_cache(inp);
}

static SkyburnerMenuNav ps_button_to_menu_nav(SkyburnerPsButton psb) {
    switch (psb) {
    case PS_BTN_DPAD_UP:    return SB_MENU_NAV_UP;
    case PS_BTN_DPAD_DOWN:  return SB_MENU_NAV_DOWN;
    case PS_BTN_DPAD_LEFT:  return SB_MENU_NAV_LEFT;
    case PS_BTN_DPAD_RIGHT: return SB_MENU_NAV_RIGHT;
    case PS_BTN_CROSS:      return SB_MENU_NAV_CONFIRM;
    case PS_BTN_CIRCLE:     return SB_MENU_NAV_BACK;
    case PS_BTN_L1:         return SB_MENU_NAV_PREV_TAB;
    case PS_BTN_R1:         return SB_MENU_NAV_NEXT_TAB;
    case PS_BTN_OPTIONS:    return SB_MENU_NAV_TOGGLE;
    default:                return SB_MENU_NAV_NONE;
    }
}

void sdl3_input_process_events(Sdl3Input *inp, const SkyburnerMenuState *menu, Sdl3HostActions *actions) {
    if (!inp || !actions) return;
    bool startup_open = (menu && menu->startup_prompt);
    bool pure_locked = (menu && menu->locked_pure);
    bool menu_open = (!pure_locked && menu && menu->open);
    bool overlay_active = (startup_open || menu_open);
    bool capturing = (menu_open && !startup_open && menu->capturing_bind);
    inp->menu_blocking = overlay_active;

    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        switch (ev.type) {
        case SDL_EVENT_QUIT:
            actions->quit_requested = true;
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            memset(inp->key_state, 0, sizeof(inp->key_state));
            inp->l1_r1_combo_latched = false;
            inp->stick_up_down = false;
            inp->stick_down_down = false;
            inp->stick_left_down = false;
            inp->stick_right_down = false;
            break;
        case SDL_EVENT_GAMEPAD_ADDED:
            assign_gamepad(inp, ev.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            remove_gamepad(inp, ev.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
            if (pure_locked) break;
            SkyburnerPsButton psb = sdl_button_to_ps(ev.gbutton.button);
            if (startup_open) {
                if (psb == PS_BTN_DPAD_UP)         push_menu_nav(actions, SB_MENU_NAV_UP);
                else if (psb == PS_BTN_DPAD_DOWN)  push_menu_nav(actions, SB_MENU_NAV_DOWN);
                else if (psb == PS_BTN_DPAD_LEFT)  push_menu_nav(actions, SB_MENU_NAV_LEFT);
                else if (psb == PS_BTN_DPAD_RIGHT) push_menu_nav(actions, SB_MENU_NAV_RIGHT);
                else if (psb == PS_BTN_CROSS || psb == PS_BTN_OPTIONS) push_menu_nav(actions, SB_MENU_NAV_CONFIRM);
                else if (psb == PS_BTN_CIRCLE)     push_menu_nav(actions, SB_MENU_NAV_BACK);
                break;
            }
            if (capturing) {
                handle_single_bind_ps(inp, menu->capture_action, psb, actions);
                break;
            }
            int idx = find_device_index(inp, ev.gbutton.which);
            SDL_Gamepad *gp = (idx >= 0) ? inp->devices[idx] : NULL;
            if ((psb == PS_BTN_L1 && is_ps_button_pressed(gp, PS_BTN_R1)) ||
                (psb == PS_BTN_R1 && is_ps_button_pressed(gp, PS_BTN_L1))) {
                if (!inp->l1_r1_combo_latched) {
                    inp->l1_r1_combo_latched = true;
                    push_menu_nav(actions, SB_MENU_NAV_TOGGLE);
                    menu_open = !menu_open;
                    inp->menu_blocking = menu_open;
                }
                break;
            }
            if (menu_open) {
                SkyburnerMenuNav nav = ps_button_to_menu_nav(psb);
                push_menu_nav(actions, nav);
                if (nav == SB_MENU_NAV_TOGGLE) {
                    menu_open = !menu_open;
                    inp->menu_blocking = menu_open;
                } else if (nav == SB_MENU_NAV_BACK) {
                    menu_open = false;
                    inp->menu_blocking = false;
                }
            }
            break;
        }
        case SDL_EVENT_GAMEPAD_BUTTON_UP: {
            SkyburnerPsButton psb = sdl_button_to_ps(ev.gbutton.button);
            if (psb == PS_BTN_L1 || psb == PS_BTN_R1) {
                int idx = find_device_index(inp, ev.gbutton.which);
                SDL_Gamepad *gp = (idx >= 0) ? inp->devices[idx] : NULL;
                if (!gp || (!is_ps_button_pressed(gp, PS_BTN_L1) && !is_ps_button_pressed(gp, PS_BTN_R1))) {
                    inp->l1_r1_combo_latched = false;
                }
            }
            break;
        }
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
            if (pure_locked) break;
            int idx = find_device_index(inp, ev.gaxis.which);
            if (idx < 0) break;
            if (capturing) {
                if (ev.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER) {
                    if (ev.gaxis.value > 20000 && !inp->trig_l2_down[idx]) {
                        inp->trig_l2_down[idx] = true;
                        handle_single_bind_ps(inp, menu->capture_action, PS_BTN_L2, actions);
                    } else if (ev.gaxis.value < 10000) {
                        inp->trig_l2_down[idx] = false;
                    }
                } else if (ev.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
                    if (ev.gaxis.value > 20000 && !inp->trig_r2_down[idx]) {
                        inp->trig_r2_down[idx] = true;
                        handle_single_bind_ps(inp, menu->capture_action, PS_BTN_R2, actions);
                    } else if (ev.gaxis.value < 10000) {
                        inp->trig_r2_down[idx] = false;
                    }
                }
            } else if (overlay_active) {
                if (ev.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) {
                    if (ev.gaxis.value < -20000 && !inp->stick_up_down) {
                        inp->stick_up_down = true;
                        push_menu_nav(actions, SB_MENU_NAV_UP);
                    } else if (ev.gaxis.value > -10000) {
                        inp->stick_up_down = false;
                    }
                    if (ev.gaxis.value > 20000 && !inp->stick_down_down) {
                        inp->stick_down_down = true;
                        push_menu_nav(actions, SB_MENU_NAV_DOWN);
                    } else if (ev.gaxis.value < 10000) {
                        inp->stick_down_down = false;
                    }
                } else if (ev.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX) {
                    if (ev.gaxis.value < -20000 && !inp->stick_left_down) {
                        inp->stick_left_down = true;
                        push_menu_nav(actions, SB_MENU_NAV_LEFT);
                    } else if (ev.gaxis.value > -10000) {
                        inp->stick_left_down = false;
                    }
                    if (ev.gaxis.value > 20000 && !inp->stick_right_down) {
                        inp->stick_right_down = true;
                        push_menu_nav(actions, SB_MENU_NAV_RIGHT);
                    } else if (ev.gaxis.value < 10000) {
                        inp->stick_right_down = false;
                    }
                }
            }
            break;
        }
        case SDL_EVENT_KEY_DOWN:
            if (ev.key.scancode < SDL_SCANCODE_COUNT) {
                inp->key_state[ev.key.scancode] = true;
            }
            if (pure_locked) {
                if (!ev.key.repeat) {
                    if (ev.key.scancode == SDL_SCANCODE_ESCAPE) actions->quit_requested = true;
                    else if (ev.key.scancode == SDL_SCANCODE_F5) actions->request_reset = true;
                    else if (ev.key.scancode == SDL_SCANCODE_F11) actions->toggle_fullscreen = true;
                    else if (ev.key.scancode == SDL_SCANCODE_M) actions->toggle_mute = true;
                }
                break;
            }
            if (startup_open) {
                SDL_Scancode sc = ev.key.scancode;
                if (ev.key.repeat) {
                    if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) push_menu_nav(actions, SB_MENU_NAV_UP);
                    else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) push_menu_nav(actions, SB_MENU_NAV_DOWN);
                    else if (sc == SDL_SCANCODE_LEFT || sc == SDL_SCANCODE_A) push_menu_nav(actions, SB_MENU_NAV_LEFT);
                    else if (sc == SDL_SCANCODE_RIGHT || sc == SDL_SCANCODE_D) push_menu_nav(actions, SB_MENU_NAV_RIGHT);
                    break;
                }
                if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) push_menu_nav(actions, SB_MENU_NAV_UP);
                else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) push_menu_nav(actions, SB_MENU_NAV_DOWN);
                else if (sc == SDL_SCANCODE_LEFT || sc == SDL_SCANCODE_A) push_menu_nav(actions, SB_MENU_NAV_LEFT);
                else if (sc == SDL_SCANCODE_RIGHT || sc == SDL_SCANCODE_D) push_menu_nav(actions, SB_MENU_NAV_RIGHT);
                else if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_SPACE || sc == SDL_SCANCODE_Z) {
                    push_menu_nav(actions, SB_MENU_NAV_CONFIRM);
                } else if (sc == SDL_SCANCODE_ESCAPE) {
                    push_menu_nav(actions, SB_MENU_NAV_BACK);
                }
                break;
            }
            if (capturing) {
                if (!ev.key.repeat) {
                    handle_single_bind_key(inp, menu->capture_action, ev.key.scancode, actions);
                }
                break;
            }
            if (menu_open) {
                SDL_Scancode sc = ev.key.scancode;
                if (ev.key.repeat) {
                    if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) push_menu_nav(actions, SB_MENU_NAV_UP);
                    else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) push_menu_nav(actions, SB_MENU_NAV_DOWN);
                    else if (sc == SDL_SCANCODE_LEFT || sc == SDL_SCANCODE_A) push_menu_nav(actions, SB_MENU_NAV_LEFT);
                    else if (sc == SDL_SCANCODE_RIGHT || sc == SDL_SCANCODE_D) push_menu_nav(actions, SB_MENU_NAV_RIGHT);
                    break;
                }
                if (sc == SDL_SCANCODE_F1) {
                    push_menu_nav(actions, SB_MENU_NAV_TOGGLE);
                    menu_open = false;
                    inp->menu_blocking = false;
                } else if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_BACKSPACE || sc == SDL_SCANCODE_X) {
                    push_menu_nav(actions, SB_MENU_NAV_BACK);
                    menu_open = false;
                    inp->menu_blocking = false;
                } else if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_SPACE || sc == SDL_SCANCODE_Z) {
                    push_menu_nav(actions, SB_MENU_NAV_CONFIRM);
                } else if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) {
                    push_menu_nav(actions, SB_MENU_NAV_UP);
                } else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) {
                    push_menu_nav(actions, SB_MENU_NAV_DOWN);
                } else if (sc == SDL_SCANCODE_LEFT || sc == SDL_SCANCODE_A) {
                    push_menu_nav(actions, SB_MENU_NAV_LEFT);
                } else if (sc == SDL_SCANCODE_RIGHT || sc == SDL_SCANCODE_D) {
                    push_menu_nav(actions, SB_MENU_NAV_RIGHT);
                } else if (sc == SDL_SCANCODE_PAGEUP || sc == SDL_SCANCODE_LEFTBRACKET) {
                    push_menu_nav(actions, SB_MENU_NAV_PREV_TAB);
                } else if (sc == SDL_SCANCODE_PAGEDOWN || sc == SDL_SCANCODE_RIGHTBRACKET || sc == SDL_SCANCODE_TAB) {
                    push_menu_nav(actions, SB_MENU_NAV_NEXT_TAB);
                }
                break;
            }
            if (!ev.key.repeat) {
                if (ev.key.scancode == SDL_SCANCODE_ESCAPE) actions->quit_requested = true;
                else if (ev.key.scancode == SDL_SCANCODE_F1) {
                    push_menu_nav(actions, SB_MENU_NAV_TOGGLE);
                    menu_open = true;
                    inp->menu_blocking = true;
                }
                else if (ev.key.scancode == SDL_SCANCODE_P) actions->toggle_pause = true;
                else if (ev.key.scancode == SDL_SCANCODE_F2) actions->toggle_integer_scale = true;
                else if (ev.key.scancode == SDL_SCANCODE_F3) actions->toggle_hooks = true;
                else if (ev.key.scancode == SDL_SCANCODE_F4) actions->toggle_cheat_invuln = true;
                else if (ev.key.scancode == SDL_SCANCODE_F5) actions->request_reset = true;
                else if (ev.key.scancode == SDL_SCANCODE_F6) actions->request_save_state = true;
                else if (ev.key.scancode == SDL_SCANCODE_F7) actions->toggle_replay_record = true;
                else if (ev.key.scancode == SDL_SCANCODE_F8) actions->toggle_cheat_lives = true;
                else if (ev.key.scancode == SDL_SCANCODE_F9) actions->request_load_state = true;
                else if (ev.key.scancode == SDL_SCANCODE_F10) actions->toggle_cheat_missiles = true;
                else if (ev.key.scancode == SDL_SCANCODE_F11) actions->toggle_fullscreen = true;
                else if (ev.key.scancode == SDL_SCANCODE_F12) actions->reset_controls = true;
                else if (ev.key.scancode == SDL_SCANCODE_LEFTBRACKET) actions->stage_select_delta -= 1;
                else if (ev.key.scancode == SDL_SCANCODE_RIGHTBRACKET) actions->stage_select_delta += 1;
                else if (ev.key.scancode == SDL_SCANCODE_M) actions->toggle_mute = true;
            }
            break;
        case SDL_EVENT_KEY_UP:
            if (ev.key.scancode < SDL_SCANCODE_COUNT) {
                inp->key_state[ev.key.scancode] = false;
            }
            break;
        default:
            break;
        }
    }

    if (!overlay_active && !pure_locked) {
        SDL_Gamepad *p1_pad = resolve_seat_gamepad(inp, 0, NULL);
        actions->rewind_held = is_player_action_held(inp, 0, SB_ACT_REWIND, p1_pad);
    } else {
        actions->rewind_held = false;
    }
}

static uint8_t sample_player_mask(const Sdl3Input *inp, int player, SDL_Gamepad *gp) {
    uint8_t m = 0;

    if (is_player_action_held(inp, player, SB_ACT_UP, gp))     m |= NES_BTN_UP;
    if (is_player_action_held(inp, player, SB_ACT_DOWN, gp))   m |= NES_BTN_DOWN;
    if (is_player_action_held(inp, player, SB_ACT_LEFT, gp))   m |= NES_BTN_LEFT;
    if (is_player_action_held(inp, player, SB_ACT_RIGHT, gp))  m |= NES_BTN_RIGHT;
    if (is_player_action_held(inp, player, SB_ACT_A, gp))      m |= NES_BTN_A;
    if (is_player_action_held(inp, player, SB_ACT_B, gp))      m |= NES_BTN_B;
    if (is_player_action_held(inp, player, SB_ACT_START, gp))  m |= NES_BTN_START;
    if (is_player_action_held(inp, player, SB_ACT_SELECT, gp)) m |= NES_BTN_SELECT;

    if (gp) {
        float dz_norm = inp->config.players[player].analog_deadzone;
        if (dz_norm < 0.05f) dz_norm = 0.05f;
        if (dz_norm > 0.85f) dz_norm = 0.85f;
        double dz = (double)dz_norm * 32767.0;
        double ax = (double)SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_LEFTX);
        double ay = (double)SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_LEFTY);
        double mag_sq = ax * ax + ay * ay;
        if (mag_sq >= dz * dz && mag_sq > 0.0) {
            /* Radial deadzone + uniform 8-way directional sectors (cos^2(67.5 deg) ~= 0.14645). */
            double thresh = 0.1464466 * mag_sq;
            if (ay < 0.0 && (ay * ay) >= thresh) m |= NES_BTN_UP;
            if (ay > 0.0 && (ay * ay) >= thresh) m |= NES_BTN_DOWN;
            if (ax < 0.0 && (ax * ax) >= thresh) m |= NES_BTN_LEFT;
            if (ax > 0.0 && (ax * ax) >= thresh) m |= NES_BTN_RIGHT;
        }
    }

    return m;
}

void sdl3_input_sample_nes(const Sdl3Input *inp, uint8_t *out_p1, uint8_t *out_p2,
                           bool *out_p1_connected, bool *out_p2_connected) {
    uint8_t p1 = 0;
    uint8_t p2 = 0;
    SDL_Gamepad *gp1 = NULL;
    SDL_Gamepad *gp2 = NULL;

    if (inp) {
        gp1 = resolve_seat_gamepad(inp, 0, NULL);
        gp2 = resolve_seat_gamepad(inp, 1, NULL);
        if (!inp->menu_blocking) {
            p1 = sample_player_mask(inp, 0, gp1);
            p2 = sample_player_mask(inp, 1, gp2);
        }
    }

    if (out_p1) *out_p1 = p1;
    if (out_p2) *out_p2 = p2;
    if (out_p1_connected) *out_p1_connected = true;
    if (out_p2_connected) *out_p2_connected = (gp2 != NULL || p2 != 0u);
}

int sdl3_input_connected_gamepad_count(const Sdl3Input *inp) {
    if (!inp) return 0;
    int cnt = 0;
    for (int i = 0; i < SKYBURNER_MAX_GAMEPADS; ++i) {
        if (inp->devices[i]) cnt++;
    }
    return cnt;
}
