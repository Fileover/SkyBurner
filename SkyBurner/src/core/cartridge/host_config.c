#include "host_config.h"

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

static char *trim_ws(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1u])) {
        s[--len] = '\0';
    }
    return s;
}

static bool parse_bool_token(const char *v, bool *out_val) {
    if (!v || !out_val) return false;
    if (strcmp(v, "1") == 0 || ci_cmp(v, "true") == 0 || ci_cmp(v, "on") == 0) {
        *out_val = true;
        return true;
    }
    if (strcmp(v, "0") == 0 || ci_cmp(v, "false") == 0 || ci_cmp(v, "off") == 0) {
        *out_val = false;
        return true;
    }
    return false;
}

void host_config_set_defaults(SkyburnerHostConfig *cfg) {
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->version = SKYBURNER_HOST_CONFIG_VERSION;
    cfg->extended_mode = false;
    cfg->coop_2jets = false;
    cfg->coop_lives_policy = 0;
    cfg->integer_scale = false;
    cfg->aspect_4_3 = false;
    cfg->aspect_mode = SB_ASPECT_21_9;
    cfg->resolution_preset = SB_RES_AUTO;
    cfg->ultrawide_wings = false;
    cfg->wide_static_camera = true;
    cfg->scanlines = SB_SCANLINES_OFF;
    cfg->hud_banner = false;
    cfg->audio_muted = false;
    cfg->fullscreen = false;
    cfg->window_scale = 3;
}

bool host_config_parse_scanlines(const char *name, SkyburnerScanlineMode *out_mode) {
    if (!name || !out_mode) return false;
    if (ci_cmp(name, "off") == 0) {
        *out_mode = SB_SCANLINES_OFF;
        return true;
    }
    if (ci_cmp(name, "light") == 0) {
        *out_mode = SB_SCANLINES_LIGHT;
        return true;
    }
    if (ci_cmp(name, "medium") == 0) {
        *out_mode = SB_SCANLINES_MEDIUM;
        return true;
    }
    return false;
}

const char *host_config_scanlines_key(SkyburnerScanlineMode mode) {
    switch (mode) {
    case SB_SCANLINES_LIGHT:  return "light";
    case SB_SCANLINES_MEDIUM: return "medium";
    case SB_SCANLINES_OFF:
    default:                  return "off";
    }
}

bool host_config_parse_aspect(const char *name, SkyburnerAspectMode *out_mode) {
    if (!name || !out_mode) return false;
    if (ci_cmp(name, "1:1") == 0 || ci_cmp(name, "stock") == 0 || ci_cmp(name, "1x1") == 0) {
        *out_mode = SB_ASPECT_1_1;
        return true;
    }
    if (ci_cmp(name, "4:3") == 0 || ci_cmp(name, "4x3") == 0 || ci_cmp(name, "ntsc") == 0) {
        *out_mode = SB_ASPECT_4_3;
        return true;
    }
    if (ci_cmp(name, "16:9") == 0 || ci_cmp(name, "16x9") == 0) {
        *out_mode = SB_ASPECT_16_9;
        return true;
    }
    if (ci_cmp(name, "21:9") == 0 || ci_cmp(name, "21x9") == 0 || ci_cmp(name, "ultrawide") == 0) {
        *out_mode = SB_ASPECT_21_9;
        return true;
    }
    if (ci_cmp(name, "32:9") == 0 || ci_cmp(name, "32x9") == 0 || ci_cmp(name, "superwide") == 0) {
        *out_mode = SB_ASPECT_32_9;
        return true;
    }
    return false;
}

const char *host_config_aspect_key(SkyburnerAspectMode mode) {
    switch (mode) {
    case SB_ASPECT_4_3:  return "4:3";
    case SB_ASPECT_16_9: return "16:9";
    case SB_ASPECT_21_9: return "21:9";
    case SB_ASPECT_32_9: return "32:9";
    case SB_ASPECT_1_1:
    default:             return "1:1";
    }
}

bool host_config_parse_resolution(const char *name, SkyburnerResolutionPreset *out_preset) {
    if (!name || !out_preset) return false;
    if (ci_cmp(name, "auto") == 0) {
        *out_preset = SB_RES_AUTO;
        return true;
    }
    if (ci_cmp(name, "1080p") == 0 || ci_cmp(name, "1920x1080") == 0) {
        *out_preset = SB_RES_1080P;
        return true;
    }
    if (ci_cmp(name, "1440p") == 0 || ci_cmp(name, "2560x1440") == 0) {
        *out_preset = SB_RES_1440P;
        return true;
    }
    if (ci_cmp(name, "4k") == 0 || ci_cmp(name, "uhd") == 0 || ci_cmp(name, "3840x2160") == 0) {
        *out_preset = SB_RES_4K;
        return true;
    }
    if (ci_cmp(name, "21:9-1080p") == 0 || ci_cmp(name, "21x9_1080") == 0 || ci_cmp(name, "2560x1080") == 0) {
        *out_preset = SB_RES_21_9_1080;
        return true;
    }
    if (ci_cmp(name, "21:9-1440p") == 0 || ci_cmp(name, "21x9_1440") == 0 || ci_cmp(name, "3440x1440") == 0) {
        *out_preset = SB_RES_21_9_1440;
        return true;
    }
    if (ci_cmp(name, "32:9-1080p") == 0 || ci_cmp(name, "32x9_1080") == 0 || ci_cmp(name, "3840x1080") == 0) {
        *out_preset = SB_RES_32_9_1080;
        return true;
    }
    if (ci_cmp(name, "32:9-1440p") == 0 || ci_cmp(name, "32x9_1440") == 0 || ci_cmp(name, "5120x1440") == 0) {
        *out_preset = SB_RES_32_9_1440;
        return true;
    }
    return false;
}

const char *host_config_resolution_key(SkyburnerResolutionPreset preset) {
    switch (preset) {
    case SB_RES_1080P:     return "1080p";
    case SB_RES_1440P:     return "1440p";
    case SB_RES_4K:        return "4k";
    case SB_RES_21_9_1080: return "21:9-1080p";
    case SB_RES_21_9_1440: return "21:9-1440p";
    case SB_RES_32_9_1080: return "32:9-1080p";
    case SB_RES_32_9_1440: return "32:9-1440p";
    case SB_RES_AUTO:
    default:               return "auto";
    }
}

void host_config_resolution_dims(SkyburnerResolutionPreset preset, int scale, int *out_w, int *out_h) {
    if (scale < 1) scale = 1;
    if (scale > 6) scale = 6;
    int w = 256 * scale;
    int h = 240 * scale;
    switch (preset) {
    case SB_RES_1080P:     w = 1920; h = 1080; break;
    case SB_RES_1440P:     w = 2560; h = 1440; break;
    case SB_RES_4K:        w = 3840; h = 2160; break;
    case SB_RES_21_9_1080: w = 2560; h = 1080; break;
    case SB_RES_21_9_1440: w = 3440; h = 1440; break;
    case SB_RES_32_9_1080: w = 3840; h = 1080; break;
    case SB_RES_32_9_1440: w = 5120; h = 1440; break;
    case SB_RES_AUTO:
    default:
        break;
    }
    if (out_w) *out_w = w;
    if (out_h) *out_h = h;
}

void host_config_resolution_dims_for_aspect(SkyburnerResolutionPreset preset, SkyburnerAspectMode aspect,
                                            int scale, bool extended, int *out_w, int *out_h) {
    if (preset != SB_RES_AUTO) {
        host_config_resolution_dims(preset, scale, out_w, out_h);
        return;
    }
    if (scale < 1) scale = 1;
    if (scale > 6) scale = 6;
    int lw = 256;
    if (extended) {
        switch (aspect) {
        case SB_ASPECT_4_3:  lw = 320; break;
        case SB_ASPECT_16_9: lw = 426; break;
        case SB_ASPECT_21_9: lw = 560; break;
        case SB_ASPECT_32_9: lw = 852; break;
        case SB_ASPECT_1_1:
        default:             lw = 256; break;
        }
    }
    if (out_w) *out_w = lw * scale;
    if (out_h) *out_h = 240 * scale;
}

bool host_config_parse_coop_lives(const char *name, int *out_policy) {
    if (!name || !out_policy) return false;
    if (ci_cmp(name, "shared") == 0 || strcmp(name, "0") == 0) {
        *out_policy = 0;
        return true;
    }
    if (ci_cmp(name, "independent") == 0 || strcmp(name, "1") == 0) {
        *out_policy = 1;
        return true;
    }
    return false;
}

const char *host_config_coop_lives_key(int policy) {
    return (policy == 1) ? "independent" : "shared";
}

bool host_config_save_file(const SkyburnerHostConfig *cfg, const char *path,
                           char *err_buf, size_t err_cap) {
    if (!cfg || !path || !path[0]) {
        set_err(err_buf, err_cap, "Invalid host settings save arguments.");
        return false;
    }
    int wscale = cfg->window_scale;
    if (wscale < 1) wscale = 1;
    if (wscale > 6) wscale = 6;
    SkyburnerAspectMode amode = ((unsigned)cfg->aspect_mode < SB_ASPECT_COUNT)
        ? cfg->aspect_mode
        : (cfg->aspect_4_3 ? SB_ASPECT_4_3 : SB_ASPECT_1_1);
    SkyburnerResolutionPreset rpreset = ((unsigned)cfg->resolution_preset < SB_RES_COUNT)
        ? cfg->resolution_preset : SB_RES_AUTO;

    FILE *fp = fopen(path, "w");
    if (!fp) {
        set_err(err_buf, err_cap, "Unable to open host settings file for writing.");
        return false;
    }

    fprintf(fp, "# SkyBurner Host Display, Mode & Audio Preferences\n");
    fprintf(fp, "version=%u\n", (unsigned)SKYBURNER_HOST_CONFIG_VERSION);
    fprintf(fp, "extended_mode=%d\n", cfg->extended_mode ? 1 : 0);
    fprintf(fp, "coop_2jets=%d\n", cfg->coop_2jets ? 1 : 0);
    fprintf(fp, "coop_lives=%s\n", host_config_coop_lives_key(cfg->coop_lives_policy));
    fprintf(fp, "integer_scale=%d\n", cfg->integer_scale ? 1 : 0);
    fprintf(fp, "aspect_4_3=%d\n", (amode == SB_ASPECT_4_3) ? 1 : 0);
    fprintf(fp, "aspect_mode=%s\n", host_config_aspect_key(amode));
    fprintf(fp, "resolution=%s\n", host_config_resolution_key(rpreset));
    fprintf(fp, "ultrawide_wings=%d\n", cfg->ultrawide_wings ? 1 : 0);
    fprintf(fp, "wide_static_camera=%d\n", cfg->wide_static_camera ? 1 : 0);
    fprintf(fp, "scanlines=%s\n", host_config_scanlines_key(cfg->scanlines));
    fprintf(fp, "hud_banner=%d\n", cfg->hud_banner ? 1 : 0);
    fprintf(fp, "audio_muted=%d\n", cfg->audio_muted ? 1 : 0);
    fprintf(fp, "fullscreen=%d\n", cfg->fullscreen ? 1 : 0);
    fprintf(fp, "window_scale=%d\n", wscale);

    if (ferror(fp)) {
        fclose(fp);
        set_err(err_buf, err_cap, "Write error saving host settings file.");
        return false;
    }
    fclose(fp);
    return true;
}

bool host_config_load_file(const char *path, SkyburnerHostConfig *out_cfg,
                           char *err_buf, size_t err_cap) {
    if (!path || !path[0] || !out_cfg) {
        set_err(err_buf, err_cap, "Invalid host settings load arguments.");
        return false;
    }
    FILE *fp = fopen(path, "r");
    if (!fp) {
        set_err(err_buf, err_cap, "Unable to open host settings file.");
        return false;
    }

    SkyburnerHostConfig tmp;
    host_config_set_defaults(&tmp);
    bool seen_version = false;
    bool seen_aspect_mode = false;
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
            if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "Malformed key=value on line %zu.", line_no);
            return false;
        }
        *eq = '\0';
        char *k = trim_ws(t);
        char *v = trim_ws(eq + 1);

        if (strcmp(k, "version") == 0) {
            char *end = NULL;
            unsigned long ver = strtoul(v, &end, 10);
            if (!end || *end != '\0' || ver != SKYBURNER_HOST_CONFIG_VERSION) {
                fclose(fp);
                set_err(err_buf, err_cap, "Unsupported host settings version.");
                return false;
            }
            seen_version = true;
        } else if (strcmp(k, "extended_mode") == 0) {
            if (!parse_bool_token(v, &tmp.extended_mode)) {
                fclose(fp);
                set_err(err_buf, err_cap, "Invalid boolean for extended_mode.");
                return false;
            }
        } else if (strcmp(k, "coop_2jets") == 0) {
            if (!parse_bool_token(v, &tmp.coop_2jets)) {
                fclose(fp);
                set_err(err_buf, err_cap, "Invalid boolean for coop_2jets.");
                return false;
            }
        } else if (strcmp(k, "coop_lives") == 0) {
            if (!host_config_parse_coop_lives(v, &tmp.coop_lives_policy)) {
                fclose(fp);
                set_err(err_buf, err_cap, "Invalid coop_lives policy (expected shared or independent).");
                return false;
            }
        } else if (strcmp(k, "integer_scale") == 0) {
            if (!parse_bool_token(v, &tmp.integer_scale)) {
                fclose(fp);
                set_err(err_buf, err_cap, "Invalid boolean for integer_scale.");
                return false;
            }
        } else if (strcmp(k, "aspect_4_3") == 0) {
            if (!parse_bool_token(v, &tmp.aspect_4_3)) {
                fclose(fp);
                set_err(err_buf, err_cap, "Invalid boolean for aspect_4_3.");
                return false;
            }
            if (!seen_aspect_mode) {
                tmp.aspect_mode = tmp.aspect_4_3 ? SB_ASPECT_4_3 : SB_ASPECT_1_1;
            }
        } else if (strcmp(k, "aspect_mode") == 0) {
            if (!host_config_parse_aspect(v, &tmp.aspect_mode)) {
                fclose(fp);
                set_err(err_buf, err_cap, "Invalid aspect_mode (expected 1:1, 4:3, 16:9, 21:9, or 32:9).");
                return false;
            }
            seen_aspect_mode = true;
        } else if (strcmp(k, "resolution") == 0) {
            if (!host_config_parse_resolution(v, &tmp.resolution_preset)) {
                fclose(fp);
                set_err(err_buf, err_cap, "Invalid resolution preset.");
                return false;
            }
        } else if (strcmp(k, "ultrawide_wings") == 0) {
            if (!parse_bool_token(v, &tmp.ultrawide_wings)) {
                fclose(fp);
                set_err(err_buf, err_cap, "Invalid boolean for ultrawide_wings.");
                return false;
            }
        } else if (strcmp(k, "wide_static_camera") == 0) {
            if (!parse_bool_token(v, &tmp.wide_static_camera)) {
                fclose(fp);
                set_err(err_buf, err_cap, "Invalid boolean for wide_static_camera.");
                return false;
            }
        } else if (strcmp(k, "scanlines") == 0) {
            if (!host_config_parse_scanlines(v, &tmp.scanlines)) {
                fclose(fp);
                set_err(err_buf, err_cap, "Invalid scanlines mode (expected off, light, or medium).");
                return false;
            }
        } else if (strcmp(k, "hud_banner") == 0) {
            if (!parse_bool_token(v, &tmp.hud_banner)) {
                fclose(fp);
                set_err(err_buf, err_cap, "Invalid boolean for hud_banner.");
                return false;
            }
        } else if (strcmp(k, "audio_muted") == 0) {
            if (!parse_bool_token(v, &tmp.audio_muted)) {
                fclose(fp);
                set_err(err_buf, err_cap, "Invalid boolean for audio_muted.");
                return false;
            }
        } else if (strcmp(k, "fullscreen") == 0) {
            if (!parse_bool_token(v, &tmp.fullscreen)) {
                fclose(fp);
                set_err(err_buf, err_cap, "Invalid boolean for fullscreen.");
                return false;
            }
        } else if (strcmp(k, "window_scale") == 0) {
            char *end = NULL;
            long sc = strtol(v, &end, 10);
            if (!end || *end != '\0' || sc < 1l || sc > 6l) {
                fclose(fp);
                set_err(err_buf, err_cap, "window_scale must be between 1 and 6.");
                return false;
            }
            tmp.window_scale = (int)sc;
        } else {
            fclose(fp);
            if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "Unknown host settings key '%s'.", k);
            return false;
        }
    }
    fclose(fp);

    if (!seen_version) {
        set_err(err_buf, err_cap, "Missing required 'version=1' header in host settings.");
        return false;
    }

    tmp.aspect_4_3 = (tmp.aspect_mode == SB_ASPECT_4_3);
    *out_cfg = tmp;
    return true;
}
