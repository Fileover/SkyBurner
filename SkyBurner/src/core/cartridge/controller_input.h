#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Canonical NES controller bitmask matching $4016/$4017 serial shift order. */
typedef enum {
    NES_BTN_NONE   = 0x00u,
    NES_BTN_A      = 0x01u,
    NES_BTN_B      = 0x02u,
    NES_BTN_SELECT = 0x04u,
    NES_BTN_START  = 0x08u,
    NES_BTN_UP     = 0x10u,
    NES_BTN_DOWN   = 0x20u,
    NES_BTN_LEFT   = 0x40u,
    NES_BTN_RIGHT  = 0x80u,
} NesButtonMask;

typedef struct {
    bool connected;
    uint8_t raw_buttons;
    uint8_t effective_buttons;
    uint8_t shift_reg;
} ControllerSeat;

typedef struct {
    ControllerSeat seats[2];
    bool strobe;
    bool socd_neutral;
} ControllerSystem;

typedef struct {
    uint32_t start_frame;
    uint32_t end_frame;
    uint8_t p1;
    uint8_t p2;
} SkyburnerInputEvent;

void controller_init(ControllerSystem *sys, bool socd_neutral);
uint8_t controller_sanitize(uint8_t raw, bool socd_neutral);
void controller_set_connected(ControllerSystem *sys, int port, bool connected);
void controller_set_buttons(ControllerSystem *sys, int port, uint8_t raw_buttons);
void controller_write_4016(ControllerSystem *sys, uint8_t value);
uint8_t controller_read_port(ControllerSystem *sys, int port, uint8_t open_bus);

bool skyburner_input_load_script(const char *path, SkyburnerInputEvent *out_events,
                                 size_t max_events, size_t *out_count,
                                 char *err_buf, size_t err_cap);
void skyburner_input_apply_frame(ControllerSystem *sys, const SkyburnerInputEvent *events,
                                 size_t event_count, uint32_t frame);

#ifdef __cplusplus
}
#endif
