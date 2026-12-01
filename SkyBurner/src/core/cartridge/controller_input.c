#include "controller_input.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void controller_init(ControllerSystem *sys, bool socd_neutral) {
    if (!sys) return;
    memset(sys, 0, sizeof(*sys));
    sys->socd_neutral = socd_neutral;
    sys->seats[0].connected = true;
    sys->seats[1].connected = true;
}

uint8_t controller_sanitize(uint8_t raw, bool socd_neutral) {
    if (!socd_neutral) return raw;
    if ((raw & (NES_BTN_UP | NES_BTN_DOWN)) == (NES_BTN_UP | NES_BTN_DOWN)) {
        raw = (uint8_t)(raw & ~(NES_BTN_UP | NES_BTN_DOWN));
    }
    if ((raw & (NES_BTN_LEFT | NES_BTN_RIGHT)) == (NES_BTN_LEFT | NES_BTN_RIGHT)) {
        raw = (uint8_t)(raw & ~(NES_BTN_LEFT | NES_BTN_RIGHT));
    }
    return raw;
}

static void refresh_effective(ControllerSystem *sys, int port) {
    ControllerSeat *seat = &sys->seats[port];
    if (!seat->connected) {
        seat->effective_buttons = 0;
        if (sys->strobe) seat->shift_reg = 0;
        return;
    }
    seat->effective_buttons = controller_sanitize(seat->raw_buttons, sys->socd_neutral);
    if (sys->strobe) {
        seat->shift_reg = seat->effective_buttons;
    }
}

void controller_set_connected(ControllerSystem *sys, int port, bool connected) {
    if (!sys || port < 0 || port > 1) return;
    sys->seats[port].connected = connected;
    if (!connected) {
        sys->seats[port].raw_buttons = 0;
        sys->seats[port].effective_buttons = 0;
        sys->seats[port].shift_reg = 0;
    } else {
        refresh_effective(sys, port);
    }
}

void controller_set_buttons(ControllerSystem *sys, int port, uint8_t raw_buttons) {
    if (!sys || port < 0 || port > 1) return;
    sys->seats[port].raw_buttons = raw_buttons;
    refresh_effective(sys, port);
}

void controller_write_4016(ControllerSystem *sys, uint8_t value) {
    if (!sys) return;
    bool new_strobe = (value & 1u) != 0;
    if (sys->strobe || new_strobe) {
        sys->seats[0].shift_reg = sys->seats[0].connected ? sys->seats[0].effective_buttons : 0;
        sys->seats[1].shift_reg = sys->seats[1].connected ? sys->seats[1].effective_buttons : 0;
    }
    sys->strobe = new_strobe;
}

uint8_t controller_read_port(ControllerSystem *sys, int port, uint8_t open_bus) {
    if (!sys || port < 0 || port > 1) return (uint8_t)(open_bus & 0xE0u);
    ControllerSeat *seat = &sys->seats[port];
    uint8_t bit0 = 0;
    if (!seat->connected) {
        bit0 = 0;
    } else if (sys->strobe) {
        bit0 = seat->effective_buttons & 1u;
    } else {
        bit0 = seat->shift_reg & 1u;
        seat->shift_reg = (uint8_t)((seat->shift_reg >> 1) | 0x80u);
    }
    return (uint8_t)((open_bus & 0xE0u) | bit0);
}

static uint8_t parse_button_token(const char *tok, bool *ok) {
    if (!tok || !*tok) {
        *ok = false;
        return 0;
    }
    if (tok[0] == '0' && (tok[1] == 'x' || tok[1] == 'X')) {
        char *end = NULL;
        unsigned long val = strtoul(tok, &end, 16);
        *ok = (end && *end == '\0' && val <= 0xFFul);
        return (uint8_t)val;
    }
    if (isdigit((unsigned char)tok[0])) {
        char *end = NULL;
        unsigned long val = strtoul(tok, &end, 16);
        *ok = (end && *end == '\0' && val <= 0xFFul);
        return (uint8_t)val;
    }
    uint8_t mask = 0;
    const char *p = tok;
    while (*p) {
        if (*p == '|' || *p == '+') {
            p++;
            continue;
        }
        if (strncmp(p, "NONE", 4) == 0) { p += 4; }
        else if (strncmp(p, "SELECT", 6) == 0) { mask |= NES_BTN_SELECT; p += 6; }
        else if (strncmp(p, "START", 5) == 0) { mask |= NES_BTN_START; p += 5; }
        else if (strncmp(p, "RIGHT", 5) == 0) { mask |= NES_BTN_RIGHT; p += 5; }
        else if (strncmp(p, "DOWN", 4) == 0) { mask |= NES_BTN_DOWN; p += 4; }
        else if (strncmp(p, "LEFT", 4) == 0) { mask |= NES_BTN_LEFT; p += 4; }
        else if (strncmp(p, "UP", 2) == 0) { mask |= NES_BTN_UP; p += 2; }
        else if (*p == 'A') { mask |= NES_BTN_A; p += 1; }
        else if (*p == 'B') { mask |= NES_BTN_B; p += 1; }
        else {
            *ok = false;
            return 0;
        }
    }
    *ok = true;
    return mask;
}

bool skyburner_input_load_script(const char *path, SkyburnerInputEvent *out_events,
                                 size_t max_events, size_t *out_count,
                                 char *err_buf, size_t err_cap) {
    if (!path || !out_events || !out_count) return false;
    *out_count = 0;
    FILE *fp = fopen(path, "r");
    if (!fp) {
        if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "Unable to open input script: %s", path);
        return false;
    }
    char line[256];
    size_t line_no = 0;
    while (fgets(line, sizeof(line), fp)) {
        line_no++;
        char *hash = strchr(line, '#');
        if (hash) *hash = '\0';
        char tok1[64], tok2[64], tok3[64], tok4[64];
        int n = sscanf(line, "%63s %63s %63s %63s", tok1, tok2, tok3, tok4);
        if (n <= 0) continue;
        if (n < 3) {
            fclose(fp);
            if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "Malformed input script line %zu", line_no);
            return false;
        }
        if (*out_count >= max_events) {
            fclose(fp);
            if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "Input script exceeds max events (%zu)", max_events);
            return false;
        }
        char *end1 = NULL, *end2 = NULL;
        unsigned long s = strtoul(tok1, &end1, 10);
        unsigned long e = strtoul(tok2, &end2, 10);
        bool ok1 = false, ok2 = true;
        uint8_t p1 = parse_button_token(tok3, &ok1);
        uint8_t p2 = (n >= 4) ? parse_button_token(tok4, &ok2) : 0;
        if (!end1 || *end1 != '\0' || !end2 || *end2 != '\0' || s > e || !ok1 || !ok2) {
            fclose(fp);
            if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "Invalid token on input script line %zu", line_no);
            return false;
        }
        out_events[*out_count].start_frame = (uint32_t)s;
        out_events[*out_count].end_frame = (uint32_t)e;
        out_events[*out_count].p1 = p1;
        out_events[*out_count].p2 = p2;
        (*out_count)++;
    }
    fclose(fp);
    return true;
}

void skyburner_input_apply_frame(ControllerSystem *sys, const SkyburnerInputEvent *events,
                                 size_t event_count, uint32_t frame) {
    if (!sys) return;
    uint8_t p1 = 0;
    uint8_t p2 = 0;
    for (size_t i = 0; i < event_count; ++i) {
        if (frame >= events[i].start_frame && frame <= events[i].end_frame) {
            p1 |= events[i].p1;
            p2 |= events[i].p2;
        }
    }
    controller_set_buttons(sys, 0, p1);
    controller_set_buttons(sys, 1, p2);
}
