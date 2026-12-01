#include "input_config.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void set_err(char *err_buf, size_t err_cap, const char *msg) {
    if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "%s", msg);
}

static int ci_cmp(const char *a, const char *b) {
    while (*a && *b) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static const char *ACTION_NAMES[SB_ACT_COUNT] = {
    "up", "down", "left", "right", "a", "b", "start", "select", "rewind"
};

static const char *ACTION_LABELS[SB_ACT_COUNT] = {
    "Up", "Down", "Left", "Right", "A (Vulcan)", "B (Missiles)", "Start", "Select (Pause)", "Rewind"
};

static const char *PS_NAMES[PS_BTN_COUNT] = {
    "None",
    "Cross",
    "Circle",
    "Square",
    "Triangle",
    "L1",
    "R1",
    "L2",
    "R2",
    "L3",
    "R3",
    "D-Pad Up",
    "D-Pad Down",
    "D-Pad Left",
    "D-Pad Right",
    "Options",
    "Share"
};

static void set_key_slot(char dst[SKYBURNER_KEY_NAME_MAX], const char *src) {
    if (!src || !src[0] || ci_cmp(src, "None") == 0) {
        dst[0] = '\0';
        return;
    }
    snprintf(dst, SKYBURNER_KEY_NAME_MAX, "%s", src);
}

static void init_ps_layout_profile(SkyburnerPlayerProfile *p, bool with_keyboard) {
    memset(p, 0, sizeof(*p));
    p->assigned_gamepad_slot = -1;
    p->analog_deadzone = 0.30f;

    if (with_keyboard) {
        set_key_slot(p->key_primary[SB_ACT_UP], "Up");
        set_key_slot(p->key_alt[SB_ACT_UP], "W");
        set_key_slot(p->key_primary[SB_ACT_DOWN], "Down");
        set_key_slot(p->key_alt[SB_ACT_DOWN], "S");
        set_key_slot(p->key_primary[SB_ACT_LEFT], "Left");
        set_key_slot(p->key_alt[SB_ACT_LEFT], "A");
        set_key_slot(p->key_primary[SB_ACT_RIGHT], "Right");
        set_key_slot(p->key_alt[SB_ACT_RIGHT], "D");
        set_key_slot(p->key_primary[SB_ACT_A], "X");
        set_key_slot(p->key_alt[SB_ACT_A], "J");
        set_key_slot(p->key_primary[SB_ACT_B], "Z");
        set_key_slot(p->key_alt[SB_ACT_B], "K");
        set_key_slot(p->key_primary[SB_ACT_START], "Return");
        set_key_slot(p->key_alt[SB_ACT_START], "Space");
        set_key_slot(p->key_primary[SB_ACT_SELECT], "Right Shift");
        set_key_slot(p->key_alt[SB_ACT_SELECT], "Tab");
        set_key_slot(p->key_primary[SB_ACT_REWIND], "Backspace");
    } else {
        set_key_slot(p->key_primary[SB_ACT_UP], "Keypad 8");
        set_key_slot(p->key_alt[SB_ACT_UP], "T");
        set_key_slot(p->key_primary[SB_ACT_DOWN], "Keypad 5");
        set_key_slot(p->key_alt[SB_ACT_DOWN], "G");
        set_key_slot(p->key_primary[SB_ACT_LEFT], "Keypad 4");
        set_key_slot(p->key_alt[SB_ACT_LEFT], "F");
        set_key_slot(p->key_primary[SB_ACT_RIGHT], "Keypad 6");
        set_key_slot(p->key_alt[SB_ACT_RIGHT], "H");
        set_key_slot(p->key_primary[SB_ACT_A], "Keypad 1");
        set_key_slot(p->key_alt[SB_ACT_A], "R");
        set_key_slot(p->key_primary[SB_ACT_B], "Keypad 2");
        set_key_slot(p->key_alt[SB_ACT_B], "Y");
        set_key_slot(p->key_primary[SB_ACT_START], "Keypad Enter");
        set_key_slot(p->key_alt[SB_ACT_START], "U");
        set_key_slot(p->key_primary[SB_ACT_SELECT], "Keypad 0");
        set_key_slot(p->key_alt[SB_ACT_SELECT], "O");
    }

    p->pad_primary[SB_ACT_UP] = PS_BTN_DPAD_UP;
    p->pad_primary[SB_ACT_DOWN] = PS_BTN_DPAD_DOWN;
    p->pad_primary[SB_ACT_LEFT] = PS_BTN_DPAD_LEFT;
    p->pad_primary[SB_ACT_RIGHT] = PS_BTN_DPAD_RIGHT;
    p->pad_primary[SB_ACT_A] = PS_BTN_CIRCLE;
    p->pad_alt[SB_ACT_A] = PS_BTN_R1;
    p->pad_primary[SB_ACT_B] = PS_BTN_CROSS;
    p->pad_alt[SB_ACT_B] = PS_BTN_SQUARE;
    p->pad_primary[SB_ACT_START] = PS_BTN_OPTIONS;
    p->pad_primary[SB_ACT_SELECT] = PS_BTN_SHARE;
    p->pad_primary[SB_ACT_REWIND] = PS_BTN_L2;
}

void input_config_set_defaults(SkyburnerInputConfig *cfg) {
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->version = SKYBURNER_INPUT_CONFIG_VERSION;
    snprintf(cfg->profile_name, sizeof(cfg->profile_name), "%s", "default");
    cfg->socd_neutral = false;
    init_ps_layout_profile(&cfg->players[0], true);
    init_ps_layout_profile(&cfg->players[1], false);
}

bool input_config_apply_preset(SkyburnerInputConfig *cfg, const char *preset_name) {
    if (!cfg || !preset_name) return false;
    if (strcmp(preset_name, "default") == 0) {
        bool keep_socd = cfg->socd_neutral;
        input_config_set_defaults(cfg);
        cfg->socd_neutral = keep_socd;
        return true;
    }
    if (strcmp(preset_name, "arcade_triggers") == 0) {
        bool keep_socd = cfg->socd_neutral;
        input_config_set_defaults(cfg);
        cfg->socd_neutral = keep_socd;
        snprintf(cfg->profile_name, sizeof(cfg->profile_name), "%s", "arcade_triggers");
        for (int p = 0; p < 2; ++p) {
            cfg->players[p].pad_primary[SB_ACT_A] = PS_BTN_R2;
            cfg->players[p].pad_alt[SB_ACT_A] = PS_BTN_CIRCLE;
            cfg->players[p].pad_primary[SB_ACT_B] = PS_BTN_R1;
            cfg->players[p].pad_alt[SB_ACT_B] = PS_BTN_CROSS;
            cfg->players[p].pad_primary[SB_ACT_REWIND] = PS_BTN_L2;
        }
        return true;
    }
    return false;
}

const char *input_config_action_name(SkyburnerAction act) {
    if ((unsigned)act >= SB_ACT_COUNT) return "unknown";
    return ACTION_NAMES[act];
}

const char *input_config_action_label(SkyburnerAction act) {
    if ((unsigned)act >= SB_ACT_COUNT) return "Unknown";
    return ACTION_LABELS[act];
}

const char *input_config_ps_button_name(SkyburnerPsButton btn) {
    if ((unsigned)btn >= PS_BTN_COUNT) return "None";
    return PS_NAMES[btn];
}

static void normalize_token(const char *in, char *out, size_t out_cap) {
    size_t j = 0;
    for (size_t i = 0; in[i] && j + 1u < out_cap; ++i) {
        unsigned char c = (unsigned char)in[i];
        if (isalnum(c)) {
            out[j++] = (char)tolower(c);
        }
    }
    out[j] = '\0';
}

bool input_config_parse_ps_button(const char *name, SkyburnerPsButton *out_btn) {
    if (!name || !out_btn) return false;
    char norm[48];
    normalize_token(name, norm, sizeof(norm));
    if (!norm[0] || strcmp(norm, "none") == 0) {
        *out_btn = PS_BTN_NONE;
        return true;
    }
    if (strcmp(norm, "sharecreate") == 0 || strcmp(norm, "create") == 0 || strcmp(norm, "share") == 0) {
        *out_btn = PS_BTN_SHARE;
        return true;
    }
    for (int i = 1; i < PS_BTN_COUNT; ++i) {
        char pnorm[48];
        normalize_token(PS_NAMES[i], pnorm, sizeof(pnorm));
        if (strcmp(norm, pnorm) == 0) {
            *out_btn = (SkyburnerPsButton)i;
            return true;
        }
    }
    return false;
}

bool input_config_is_reserved_key(const char *key_name) {
    if (!key_name || !key_name[0]) return false;
    if (ci_cmp(key_name, "Escape") == 0) return true;
    if ((key_name[0] == 'F' || key_name[0] == 'f') && isdigit((unsigned char)key_name[1])) {
        char *end = NULL;
        unsigned long fnum = strtoul(key_name + 1, &end, 10);
        if (end && *end == '\0' && fnum >= 1ul && fnum <= 12ul) {
            return true;
        }
    }
    return false;
}

bool input_config_rebind_key(SkyburnerInputConfig *cfg, int player, SkyburnerAction action,
                             const char *key_name, bool allow_swap,
                             SkyburnerAction *out_conflict_action,
                             char *err_buf, size_t err_cap) {
    if (out_conflict_action) *out_conflict_action = SB_ACT_COUNT;
    if (!cfg || player < 0 || player > 1 || (unsigned)action >= SB_ACT_COUNT || !key_name) {
        set_err(err_buf, err_cap, "Invalid key rebind parameters.");
        return false;
    }
    if (strlen(key_name) >= SKYBURNER_KEY_NAME_MAX) {
        set_err(err_buf, err_cap, "Key name exceeds max length.");
        return false;
    }
    if (!key_name[0] || ci_cmp(key_name, "None") == 0) {
        cfg->players[player].key_primary[action][0] = '\0';
        return true;
    }
    if (input_config_is_reserved_key(key_name)) {
        set_err(err_buf, err_cap, "Reserved host key (Escape/F1-F12) cannot be bound.");
        return false;
    }

    SkyburnerPlayerProfile *prof = &cfg->players[player];
    char prev_key[SKYBURNER_KEY_NAME_MAX];
    snprintf(prev_key, sizeof(prev_key), "%s", prof->key_primary[action]);

    for (int a = 0; a < SB_ACT_COUNT; ++a) {
        if (a == (int)action) continue;
        bool match_pri = prof->key_primary[a][0] && ci_cmp(prof->key_primary[a], key_name) == 0;
        bool match_alt = prof->key_alt[a][0] && ci_cmp(prof->key_alt[a], key_name) == 0;
        if (match_pri || match_alt) {
            if (out_conflict_action) *out_conflict_action = (SkyburnerAction)a;
            if (!allow_swap) {
                if (err_buf && err_cap > 0) {
                    snprintf(err_buf, err_cap, "Key '%s' is already bound to '%s'.",
                             key_name, input_config_action_label((SkyburnerAction)a));
                }
                return false;
            }
            if (match_pri) {
                set_key_slot(prof->key_primary[a], prev_key);
            } else {
                set_key_slot(prof->key_alt[a], prev_key);
            }
        }
    }

    set_key_slot(prof->key_primary[action], key_name);
    return true;
}

bool input_config_rebind_pad(SkyburnerInputConfig *cfg, int player, SkyburnerAction action,
                             SkyburnerPsButton btn, bool allow_swap,
                             SkyburnerAction *out_conflict_action,
                             char *err_buf, size_t err_cap) {
    if (out_conflict_action) *out_conflict_action = SB_ACT_COUNT;
    if (!cfg || player < 0 || player > 1 || (unsigned)action >= SB_ACT_COUNT ||
        (unsigned)btn >= PS_BTN_COUNT) {
        set_err(err_buf, err_cap, "Invalid gamepad rebind parameters.");
        return false;
    }
    SkyburnerPlayerProfile *prof = &cfg->players[player];
    if (btn == PS_BTN_NONE) {
        prof->pad_primary[action] = PS_BTN_NONE;
        return true;
    }

    SkyburnerPsButton prev_btn = prof->pad_primary[action];
    for (int a = 0; a < SB_ACT_COUNT; ++a) {
        if (a == (int)action) continue;
        bool match_pri = (prof->pad_primary[a] == btn);
        bool match_alt = (prof->pad_alt[a] == btn);
        if (match_pri || match_alt) {
            if (out_conflict_action) *out_conflict_action = (SkyburnerAction)a;
            if (!allow_swap) {
                if (err_buf && err_cap > 0) {
                    snprintf(err_buf, err_cap, "Button '%s' is already bound to '%s'.",
                             input_config_ps_button_name(btn),
                             input_config_action_label((SkyburnerAction)a));
                }
                return false;
            }
            if (match_pri) prof->pad_primary[a] = prev_btn;
            else prof->pad_alt[a] = prev_btn;
        }
    }

    prof->pad_primary[action] = btn;
    return true;
}

bool input_config_save_file(const SkyburnerInputConfig *cfg, const char *path,
                            char *err_buf, size_t err_cap) {
    if (!cfg || !path || !path[0]) {
        set_err(err_buf, err_cap, "Invalid input config save arguments.");
        return false;
    }
    FILE *fp = fopen(path, "w");
    if (!fp) {
        set_err(err_buf, err_cap, "Unable to open controller config file for writing.");
        return false;
    }
    fprintf(fp, "# SkyBurner Persistent Controller Configuration (PlayStation + Keyboard)\n");
    fprintf(fp, "version=%u\n", (unsigned)SKYBURNER_INPUT_CONFIG_VERSION);
    fprintf(fp, "profile=%s\n", cfg->profile_name[0] ? cfg->profile_name : "default");
    fprintf(fp, "socd_neutral=%d\n", cfg->socd_neutral ? 1 : 0);

    for (int p = 0; p < 2; ++p) {
        const SkyburnerPlayerProfile *prof = &cfg->players[p];
        fprintf(fp, "\n[player%d]\n", p + 1);
        fprintf(fp, "gamepad_slot=%d\n", prof->assigned_gamepad_slot);
        fprintf(fp, "deadzone=%.2f\n", (double)prof->analog_deadzone);
        for (int a = 0; a < SB_ACT_COUNT; ++a) {
            const char *an = ACTION_NAMES[a];
            fprintf(fp, "%s.key=%s\n", an, prof->key_primary[a][0] ? prof->key_primary[a] : "None");
            fprintf(fp, "%s.key_alt=%s\n", an, prof->key_alt[a][0] ? prof->key_alt[a] : "None");
            fprintf(fp, "%s.ps=%s\n", an, input_config_ps_button_name(prof->pad_primary[a]));
            fprintf(fp, "%s.ps_alt=%s\n", an, input_config_ps_button_name(prof->pad_alt[a]));
        }
    }
    if (ferror(fp)) {
        fclose(fp);
        set_err(err_buf, err_cap, "Write error saving controller config file.");
        return false;
    }
    fclose(fp);
    return true;
}

static char *trim_ws(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1u])) {
        s[--len] = '\0';
    }
    return s;
}

static bool find_action_index(const char *name, SkyburnerAction *out_act) {
    for (int a = 0; a < SB_ACT_COUNT; ++a) {
        if (strcmp(name, ACTION_NAMES[a]) == 0) {
            *out_act = (SkyburnerAction)a;
            return true;
        }
    }
    return false;
}

bool input_config_load_file(const char *path, SkyburnerInputConfig *out_cfg,
                            char *err_buf, size_t err_cap) {
    if (!path || !out_cfg) {
        set_err(err_buf, err_cap, "Invalid input config load arguments.");
        return false;
    }
    FILE *fp = fopen(path, "r");
    if (!fp) {
        set_err(err_buf, err_cap, "Unable to open controller config file.");
        return false;
    }

    SkyburnerInputConfig tmp;
    input_config_set_defaults(&tmp);
    bool seen_version = false;
    int section = 0; /* 0=global, 1=player1, 2=player2 */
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

        if (t[0] == '[') {
            size_t len = strlen(t);
            if (len < 3u || t[len - 1u] != ']') {
                fclose(fp);
                if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "Malformed section on line %zu.", line_no);
                return false;
            }
            t[len - 1u] = '\0';
            char *sec = trim_ws(t + 1);
            if (strcmp(sec, "player1") == 0) section = 1;
            else if (strcmp(sec, "player2") == 0) section = 2;
            else {
                fclose(fp);
                if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "Unknown section [%s] on line %zu.", sec, line_no);
                return false;
            }
            continue;
        }

        char *eq = strchr(t, '=');
        if (!eq) {
            fclose(fp);
            if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "Malformed key=value on line %zu.", line_no);
            return false;
        }
        *eq = '\0';
        char *k = trim_ws(t);
        char *v = trim_ws(eq + 1);

        if (section == 0) {
            if (strcmp(k, "version") == 0) {
                char *end = NULL;
                unsigned long ver = strtoul(v, &end, 10);
                if (!end || *end != '\0' || ver != SKYBURNER_INPUT_CONFIG_VERSION) {
                    fclose(fp);
                    set_err(err_buf, err_cap, "Unsupported controller config version.");
                    return false;
                }
                seen_version = true;
            } else if (strcmp(k, "profile") == 0) {
                snprintf(tmp.profile_name, sizeof(tmp.profile_name), "%s", v[0] ? v : "default");
            } else if (strcmp(k, "socd_neutral") == 0) {
                tmp.socd_neutral = (atoi(v) != 0);
            } else {
                fclose(fp);
                if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "Unknown global key '%s'.", k);
                return false;
            }
            continue;
        }

        SkyburnerPlayerProfile *prof = &tmp.players[section - 1];
        if (strcmp(k, "gamepad_slot") == 0) {
            char *end = NULL;
            long slot = strtol(v, &end, 10);
            if (!end || *end != '\0' || slot < -1l || slot > 3l) {
                fclose(fp);
                set_err(err_buf, err_cap, "gamepad_slot must be between -1 and 3.");
                return false;
            }
            prof->assigned_gamepad_slot = (int)slot;
        } else if (strcmp(k, "deadzone") == 0) {
            char *end = NULL;
            double dz = strtod(v, &end);
            if (!end || *end != '\0' || dz < 0.05 || dz > 0.85) {
                fclose(fp);
                set_err(err_buf, err_cap, "deadzone must be between 0.05 and 0.85.");
                return false;
            }
            prof->analog_deadzone = (float)dz;
        } else {
            char *dot = strchr(k, '.');
            if (!dot) {
                fclose(fp);
                if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "Unknown player key '%s'.", k);
                return false;
            }
            *dot = '\0';
            const char *act_str = k;
            const char *field = dot + 1;
            SkyburnerAction act = SB_ACT_COUNT;
            if (!find_action_index(act_str, &act)) {
                fclose(fp);
                if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "Unknown action '%s'.", act_str);
                return false;
            }
            if (strcmp(field, "key") == 0 || strcmp(field, "key_alt") == 0) {
                if (strlen(v) >= SKYBURNER_KEY_NAME_MAX) {
                    fclose(fp);
                    set_err(err_buf, err_cap, "Key name too long in controller config.");
                    return false;
                }
                if (v[0] && ci_cmp(v, "None") != 0 && input_config_is_reserved_key(v)) {
                    fclose(fp);
                    set_err(err_buf, err_cap, "Reserved host key found in controller config.");
                    return false;
                }
                if (strcmp(field, "key") == 0) set_key_slot(prof->key_primary[act], v);
                else set_key_slot(prof->key_alt[act], v);
            } else if (strcmp(field, "ps") == 0 || strcmp(field, "ps_alt") == 0) {
                SkyburnerPsButton btn = PS_BTN_NONE;
                if (!input_config_parse_ps_button(v, &btn)) {
                    fclose(fp);
                    if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "Unknown PlayStation button '%s'.", v);
                    return false;
                }
                if (strcmp(field, "ps") == 0) prof->pad_primary[act] = btn;
                else prof->pad_alt[act] = btn;
            } else {
                fclose(fp);
                if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "Unknown binding field '%s'.", field);
                return false;
            }
        }
    }
    fclose(fp);

    if (!seen_version) {
        set_err(err_buf, err_cap, "Missing required 'version=1' header in controller config.");
        return false;
    }

    *out_cfg = tmp;
    return true;
}

void input_config_print_summary(const SkyburnerInputConfig *cfg) {
    if (!cfg) return;
    printf("SkyBurner Controller Configuration (version=%u, profile=%s, socd=%s)\n",
           (unsigned)cfg->version,
           cfg->profile_name,
           cfg->socd_neutral ? "ON" : "OFF");
    for (int p = 0; p < 2; ++p) {
        const SkyburnerPlayerProfile *prof = &cfg->players[p];
        printf("  Player %d (gamepad_slot=%d, radial_deadzone=%.2f):\n",
               p + 1, prof->assigned_gamepad_slot, (double)prof->analog_deadzone);
        for (int a = 0; a < SB_ACT_COUNT; ++a) {
            printf("    %-14s | Key: %-11s (alt %-6s) | PlayStation: %-11s (alt %-6s)\n",
                   ACTION_LABELS[a],
                   prof->key_primary[a][0] ? prof->key_primary[a] : "None",
                   prof->key_alt[a][0] ? prof->key_alt[a] : "None",
                   input_config_ps_button_name(prof->pad_primary[a]),
                   input_config_ps_button_name(prof->pad_alt[a]));
        }
    }
}
