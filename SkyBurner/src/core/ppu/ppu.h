#pragma once

#include "mapper_sunsoft4.h"
#include "rom_identity.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NES_PPU_WIDTH  256
#define NES_PPU_HEIGHT 240
#define SKYBURNER_WIDE_WIDTH    560
#define SKYBURNER_WIDE_OFFSET_X 152

typedef enum {
    PPU_WIDE_BG_NONE = 0,
    PPU_WIDE_BG_CENTERED_EDGE,
    PPU_WIDE_BG_SEAMLESS_TILE,
    PPU_WIDE_BG_CANYON_512
} PpuWideBgMode;

typedef PpuWideBgMode (*PpuWideBgModeCallback)(int scanline);

typedef struct {
    uint8_t y;
    uint8_t tile;
    uint8_t attr;
    uint8_t x;
    uint8_t oam_index;
} PpuScanSprite;

typedef struct {
    uint8_t ppuctrl;
    uint8_t ppumask;
    uint8_t ppustatus;
    uint8_t oamaddr;
    uint16_t v;
    uint16_t t;
    uint8_t fine_x;
    uint8_t w;
    uint8_t read_buf;
    uint8_t io_bus;
    int scanline;
    int dot;
    bool odd_frame;
    uint64_t frame_count;
    uint64_t sprite0_hits;
    uint64_t nmi_count;
    uint8_t ciram[2048];
    uint8_t palette[32];
    uint8_t oam[256];

    PpuScanSprite scan_sprites[8];
    int scan_sprite_count;
    uint32_t framebuffer[NES_PPU_WIDTH * NES_PPU_HEIGHT];
} NesPpu;

typedef void (*PpuNmiCallback)(bool asserted);

void ppu_reset(NesPpu *p);
uint32_t ppu_ntsc_color(uint8_t nes_color);
void ppu_set_wide_bg_target(uint32_t *dst_560x240, PpuWideBgModeCallback mode_cb);
uint8_t ppu_reg_read(NesPpu *p, const Sunsoft4State *mapper, const SkyburnerRom *rom,
                     uint16_t addr, PpuNmiCallback nmi_cb);
void ppu_reg_write(NesPpu *p, const Sunsoft4State *mapper, uint16_t addr, uint8_t val,
                   PpuNmiCallback nmi_cb);
void ppu_step_dot(NesPpu *p, const Sunsoft4State *mapper, const SkyburnerRom *rom,
                  bool *frame_done, bool *frame_end_hit,
                  int observe_line, bool *observe_hit,
                  PpuNmiCallback nmi_cb);

#ifdef __cplusplus
}
#endif
