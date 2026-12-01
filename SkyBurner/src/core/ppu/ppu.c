#include "ppu.h"
#include <string.h>

/* Classic NTSC 2C02 64-color palette in ARGB8888 (0xFFRRGGBB). */
static const uint32_t NTSC_PALETTE[64] = {
    0xFF666666u, 0xFF002A88u, 0xFF1412A7u, 0xFF3B00A4u, 0xFF5C007Eu, 0xFF6E0040u, 0xFF6C0600u, 0xFF561D00u,
    0xFF333500u, 0xFF0B4800u, 0xFF005200u, 0xFF004F08u, 0xFF00404Du, 0xFF000000u, 0xFF000000u, 0xFF000000u,
    0xFFADADADu, 0xFF155FD9u, 0xFF4240FFu, 0xFF7527FEu, 0xFFA01ACCu, 0xFFB71E7Bu, 0xFFB53120u, 0xFF994E00u,
    0xFF6B6D00u, 0xFF388700u, 0xFF0C9300u, 0xFF008F32u, 0xFF007C8Du, 0xFF000000u, 0xFF000000u, 0xFF000000u,
    0xFFFFFEFFu, 0xFF64B0FFu, 0xFF9290FFu, 0xFFC676FFu, 0xFFF36AFFu, 0xFFFE6ECCu, 0xFFFE8170u, 0xFFEA9E22u,
    0xFFBCBE00u, 0xFF88D800u, 0xFF5CE430u, 0xFF45E082u, 0xFF48CDDEu, 0xFF4F4F4Fu, 0xFF000000u, 0xFF000000u,
    0xFFFFFEFFu, 0xFFC0DFFFu, 0xFFD3D2FFu, 0xFFE8C8FFu, 0xFFFBC2FFu, 0xFFFEC4EAu, 0xFFFECCC5u, 0xFFF7D8A5u,
    0xFFE4E594u, 0xFFCFEF96u, 0xFFBDF4ABu, 0xFFB3F3CCu, 0xFFB5EBF2u, 0xFFB8B8B8u, 0xFF000000u, 0xFF000000u,
};

static uint32_t *g_wide_bg_dst = NULL;
static PpuWideBgModeCallback g_wide_bg_mode_cb = NULL;

uint32_t ppu_ntsc_color(uint8_t nes_color) {
    return NTSC_PALETTE[nes_color & 0x3Fu];
}

void ppu_set_wide_bg_target(uint32_t *dst_560x240, PpuWideBgModeCallback mode_cb) {
    g_wide_bg_dst = dst_560x240;
    g_wide_bg_mode_cb = mode_cb;
}

static void update_nmi(NesPpu *p, PpuNmiCallback nmi_cb) {
    bool asserted = ((p->ppustatus & 0x80u) != 0) && ((p->ppuctrl & 0x80u) != 0);
    if (nmi_cb) nmi_cb(asserted);
}

static uint8_t ppu_bus_read(const NesPpu *p, const Sunsoft4State *mapper,
                            const SkyburnerRom *rom, uint16_t addr) {
    addr &= 0x3FFFu;
    if (addr < 0x2000u) {
        return sunsoft4_read_chr(mapper, rom, addr);
    }
    if (addr < 0x3F00u) {
        uint16_t nt_addr = (uint16_t)(0x2000u | (addr & 0x0FFFu));
        if (sunsoft4_uses_rom_nametables(mapper)) {
            return sunsoft4_read_nt_rom(mapper, rom, nt_addr);
        }
        return p->ciram[sunsoft4_map_ciram_addr(mapper, nt_addr)];
    }
    uint16_t pal = (uint16_t)(addr & 0x1Fu);
    if ((pal & 0x13u) == 0x10u) pal &= (uint16_t)~0x10u;
    return p->palette[pal];
}

static void ppu_bus_write(NesPpu *p, const Sunsoft4State *mapper, uint16_t addr, uint8_t val) {
    addr &= 0x3FFFu;
    if (addr < 0x2000u) return;
    if (addr < 0x3F00u) {
        uint16_t nt_addr = (uint16_t)(0x2000u | (addr & 0x0FFFu));
        p->ciram[sunsoft4_map_ciram_addr(mapper, nt_addr)] = val;
        return;
    }
    uint16_t pal = (uint16_t)(addr & 0x1Fu);
    if ((pal & 0x13u) == 0x10u) pal &= (uint16_t)~0x10u;
    uint8_t c = (uint8_t)(val & 0x3Fu);
    p->palette[pal] = c;
    if ((pal & 0x03u) == 0u) {
        p->palette[pal ^ 0x10u] = c;
    }
}

static void ppu_inc_y(uint16_t *v) {
    if ((*v & 0x7000u) != 0x7000u) {
        *v += 0x1000u;
    } else {
        *v &= (uint16_t)~0x7000u;
        uint16_t y = (uint16_t)((*v & 0x03E0u) >> 5);
        if (y == 29u) {
            y = 0u;
            *v ^= 0x0800u;
        } else if (y == 31u) {
            y = 0u;
        } else {
            y++;
        }
        *v = (uint16_t)((*v & ~0x03E0u) | (y << 5));
    }
}

static void eval_scanline_sprites(NesPpu *p, int scanline) {
    p->scan_sprite_count = 0;
    int h = (p->ppuctrl & 0x20u) ? 16 : 8;
    for (int i = 0; i < 64; ++i) {
        int y0 = (int)p->oam[i * 4] + 1;
        if (scanline >= y0 && scanline < y0 + h) {
            if (p->scan_sprite_count < 8) {
                PpuScanSprite *sp = &p->scan_sprites[p->scan_sprite_count++];
                sp->y = p->oam[i * 4];
                sp->tile = p->oam[i * 4 + 1];
                sp->attr = p->oam[i * 4 + 2];
                sp->x = p->oam[i * 4 + 3];
                sp->oam_index = (uint8_t)i;
            } else {
                p->ppustatus |= 0x20u;
                break;
            }
        }
    }
}

static uint8_t sample_bg_pixel_at(const NesPpu *p, const Sunsoft4State *mapper,
                                  const SkyburnerRom *rom, uint16_t total_x, uint8_t *out_pal) {
    uint16_t nt_x = (uint16_t)((total_x >> 8) & 1u);
    uint16_t coarse_x = (uint16_t)((total_x >> 3) & 0x1Fu);
    int fine_x_px = (int)(total_x & 7u);

    uint16_t coarse_y = (uint16_t)((p->v >> 5) & 0x1Fu);
    uint16_t fine_y = (uint16_t)((p->v >> 12) & 7u);
    uint16_t nt_y = (uint16_t)((p->v >> 11) & 1u);

    uint16_t nt_base = (uint16_t)(0x2000u | (nt_y << 11) | (nt_x << 10));
    uint16_t nt_addr = (uint16_t)(nt_base | (coarse_y << 5) | coarse_x);
    uint8_t bg_tile = ppu_bus_read(p, mapper, rom, nt_addr);

    uint16_t attr_addr = (uint16_t)(nt_base | 0x03C0u | ((coarse_y >> 2) << 3) | (coarse_x >> 2));
    uint8_t attr_byte = ppu_bus_read(p, mapper, rom, attr_addr);
    int attr_shift = (int)(((coarse_y & 2u) << 1) | (coarse_x & 2u));
    *out_pal = (uint8_t)((attr_byte >> attr_shift) & 3u);

    uint16_t bg_base = (p->ppuctrl & 0x10u) ? 0x1000u : 0x0000u;
    uint16_t pat_addr = (uint16_t)(bg_base | ((uint16_t)bg_tile << 4) | fine_y);
    uint8_t lo = ppu_bus_read(p, mapper, rom, pat_addr);
    uint8_t hi = ppu_bus_read(p, mapper, rom, (uint16_t)(pat_addr + 8u));
    int bit = 7 - fine_x_px;
    return (uint8_t)(((lo >> bit) & 1u) | (((hi >> bit) & 1u) << 1));
}

static uint8_t sample_bg_pixel(const NesPpu *p, const Sunsoft4State *mapper,
                               const SkyburnerRom *rom, int x, uint8_t *out_pal) {
    if ((p->ppumask & 0x08u) == 0) {
        *out_pal = 0;
        return 0;
    }
    if (x < 8 && (p->ppumask & 0x02u) == 0) {
        *out_pal = 0;
        return 0;
    }

    uint16_t base_x = (uint16_t)(((p->v & 0x001Fu) << 3) | p->fine_x | (((p->v >> 10) & 1u) << 8));
    uint16_t total_x = (uint16_t)((base_x + (uint16_t)x) & 511u);
    return sample_bg_pixel_at(p, mapper, rom, total_x, out_pal);
}

static void render_wide_scanline(const NesPpu *p, const Sunsoft4State *mapper,
                                 const SkyburnerRom *rom, int scanline) {
    if (!g_wide_bg_dst || !g_wide_bg_mode_cb || (unsigned)scanline >= NES_PPU_HEIGHT) return;
    PpuWideBgMode mode = g_wide_bg_mode_cb(scanline);
    uint32_t *dst_row = g_wide_bg_dst + scanline * SKYBURNER_WIDE_WIDTH;
    const uint32_t *src_row = p->framebuffer + scanline * NES_PPU_WIDTH;

    if (mode == PPU_WIDE_BG_NONE) {
        for (int wx = 0; wx < SKYBURNER_WIDE_WIDTH; ++wx) dst_row[wx] = 0xFF000000u;
        return;
    }

    if (mode == PPU_WIDE_BG_CENTERED_EDGE) {
        uint32_t edge_l = src_row[8];
        uint32_t edge_r = src_row[NES_PPU_WIDTH - 9];
        for (int wx = 0; wx < SKYBURNER_WIDE_OFFSET_X; ++wx) dst_row[wx] = edge_l;
        memcpy(dst_row + SKYBURNER_WIDE_OFFSET_X, src_row, NES_PPU_WIDTH * sizeof(uint32_t));
        for (int wx = SKYBURNER_WIDE_OFFSET_X + NES_PPU_WIDTH; wx < SKYBURNER_WIDE_WIDTH; ++wx) {
            dst_row[wx] = edge_r;
        }
        return;
    }

    if ((p->ppumask & 0x08u) == 0u) {
        uint32_t bg0 = NTSC_PALETTE[p->palette[0] & 0x3Fu];
        for (int wx = 0; wx < SKYBURNER_WIDE_WIDTH; ++wx) dst_row[wx] = bg0;
        return;
    }

    if (mode == PPU_WIDE_BG_CANYON_512) {
        for (int wx = 24; wx < 24 + 512; ++wx) {
            uint8_t bg_pal = 0;
            uint16_t tx = (uint16_t)((wx - 24) & 511);
            uint8_t bg_px = sample_bg_pixel_at(p, mapper, rom, tx, &bg_pal);
            uint8_t pal_idx = (bg_px == 0) ? 0u : (uint8_t)((bg_pal << 2) | bg_px);
            dst_row[wx] = NTSC_PALETTE[p->palette[pal_idx & 0x1Fu] & 0x3Fu];
        }
        uint32_t cl = dst_row[24];
        uint32_t cr = dst_row[24 + 511];
        for (int wx = 0; wx < 24; ++wx) dst_row[wx] = cl;
        for (int wx = 24 + 512; wx < SKYBURNER_WIDE_WIDTH; ++wx) dst_row[wx] = cr;
        return;
    }

    /* PPU_WIDE_BG_SEAMLESS_TILE: unclipped seamless 256px horizontal repetition across 560px. */
    uint16_t base_x = (uint16_t)(((p->v & 0x001Fu) << 3) | p->fine_x | (((p->v >> 10) & 1u) << 8));
    for (int wx = 0; wx < SKYBURNER_WIDE_WIDTH; ++wx) {
        int gx = wx - SKYBURNER_WIDE_OFFSET_X;
        uint16_t x256 = (uint16_t)((unsigned)gx & 255u);
        uint16_t tx = (uint16_t)((base_x + x256) & 511u);
        uint8_t bg_pal = 0;
        uint8_t bg_px = sample_bg_pixel_at(p, mapper, rom, tx, &bg_pal);
        uint8_t pal_idx = (bg_px == 0) ? 0u : (uint8_t)((bg_pal << 2) | bg_px);
        dst_row[wx] = NTSC_PALETTE[p->palette[pal_idx & 0x1Fu] & 0x3Fu];
    }
}

static uint8_t sample_sprite_pixel(const NesPpu *p, const Sunsoft4State *mapper,
                                   const SkyburnerRom *rom, int scanline, int x,
                                   uint8_t *out_pal, bool *out_behind, bool *out_is_spr0) {
    *out_pal = 0;
    *out_behind = false;
    *out_is_spr0 = false;
    if ((p->ppumask & 0x10u) == 0) return 0;
    if (x < 8 && (p->ppumask & 0x04u) == 0) return 0;

    int h = (p->ppuctrl & 0x20u) ? 16 : 8;
    for (int i = 0; i < p->scan_sprite_count; ++i) {
        const PpuScanSprite *sp = &p->scan_sprites[i];
        int x0 = (int)sp->x;
        if (x < x0 || x >= x0 + 8) continue;

        int row = scanline - ((int)sp->y + 1);
        if (row < 0 || row >= h) continue;
        if (sp->attr & 0x80u) row = h - 1 - row;
        int col = x - x0;
        if (sp->attr & 0x40u) col = 7 - col;

        uint16_t spr_addr;
        if (h == 8) {
            uint16_t base = (p->ppuctrl & 0x08u) ? 0x1000u : 0x0000u;
            spr_addr = (uint16_t)(base | ((uint16_t)sp->tile << 4) | (uint16_t)row);
        } else {
            uint16_t bank = (sp->tile & 1u) ? 0x1000u : 0x0000u;
            uint8_t t_idx = (uint8_t)((sp->tile & 0xFEu) + ((row >= 8) ? 1u : 0u));
            spr_addr = (uint16_t)(bank | ((uint16_t)t_idx << 4) | (uint16_t)(row & 7));
        }

        uint8_t lo = ppu_bus_read(p, mapper, rom, spr_addr);
        uint8_t hi = ppu_bus_read(p, mapper, rom, (uint16_t)(spr_addr + 8u));
        int bit = 7 - col;
        uint8_t px = (uint8_t)(((lo >> bit) & 1u) | (((hi >> bit) & 1u) << 1));
        if (px != 0) {
            *out_pal = (uint8_t)(sp->attr & 3u);
            *out_behind = (sp->attr & 0x20u) != 0;
            *out_is_spr0 = (sp->oam_index == 0);
            return px;
        }
    }
    return 0;
}

static void render_visible_pixel(NesPpu *p, const Sunsoft4State *mapper,
                                 const SkyburnerRom *rom, int scanline, int x) {
    uint8_t bg_pal = 0;
    uint8_t bg_px = sample_bg_pixel(p, mapper, rom, x, &bg_pal);

    uint8_t sp_pal = 0;
    bool sp_behind = false;
    bool is_spr0 = false;
    uint8_t sp_px = sample_sprite_pixel(p, mapper, rom, scanline, x, &sp_pal, &sp_behind, &is_spr0);

    if (is_spr0 && bg_px != 0 && sp_px != 0 && x < 255 &&
        !(p->ppustatus & 0x40u) && (p->ppumask & 0x18u) == 0x18u) {
        p->ppustatus |= 0x40u;
        p->sprite0_hits++;
    }

    uint8_t pal_idx = 0;
    if (bg_px == 0 && sp_px == 0) {
        pal_idx = 0;
    } else if (bg_px == 0) {
        pal_idx = (uint8_t)(0x10u | (sp_pal << 2) | sp_px);
    } else if (sp_px == 0) {
        pal_idx = (uint8_t)((bg_pal << 2) | bg_px);
    } else if (sp_behind) {
        pal_idx = (uint8_t)((bg_pal << 2) | bg_px);
    } else {
        pal_idx = (uint8_t)(0x10u | (sp_pal << 2) | sp_px);
    }

    uint8_t nes_color = p->palette[pal_idx & 0x1Fu] & 0x3Fu;
    p->framebuffer[scanline * NES_PPU_WIDTH + x] = NTSC_PALETTE[nes_color];
}

void ppu_reset(NesPpu *p) {
    if (!p) return;
    memset(p, 0, sizeof(*p));
}

uint8_t ppu_reg_read(NesPpu *p, const Sunsoft4State *mapper, const SkyburnerRom *rom,
                     uint16_t addr, PpuNmiCallback nmi_cb) {
    uint8_t reg = (uint8_t)(addr & 7u);
    uint8_t val = p->io_bus;
    switch (reg) {
    case 2: /* $2002 PPUSTATUS */
        val = (uint8_t)((p->ppustatus & 0xE0u) | (p->io_bus & 0x1Fu));
        p->ppustatus &= (uint8_t)~0x80u;
        p->w = 0;
        update_nmi(p, nmi_cb);
        break;
    case 4: /* $2004 OAMDATA */
        val = p->oam[p->oamaddr];
        break;
    case 7: /* $2007 PPUDATA */ {
        uint16_t vaddr = (uint16_t)(p->v & 0x3FFFu);
        if (vaddr >= 0x3F00u) {
            val = (uint8_t)((ppu_bus_read(p, mapper, rom, vaddr) & 0x3Fu) | (p->io_bus & 0xC0u));
            p->read_buf = ppu_bus_read(p, mapper, rom, (uint16_t)(vaddr - 0x1000u));
        } else {
            val = p->read_buf;
            p->read_buf = ppu_bus_read(p, mapper, rom, vaddr);
        }
        p->v = (uint16_t)((p->v + ((p->ppuctrl & 0x04u) ? 32u : 1u)) & 0x7FFFu);
        break;
    }
    default:
        break;
    }
    p->io_bus = val;
    return val;
}

void ppu_reg_write(NesPpu *p, const Sunsoft4State *mapper, uint16_t addr, uint8_t val,
                   PpuNmiCallback nmi_cb) {
    uint8_t reg = (uint8_t)(addr & 7u);
    p->io_bus = val;
    switch (reg) {
    case 0: /* $2000 PPUCTRL */
        p->ppuctrl = val;
        p->t = (uint16_t)((p->t & ~0x0C00u) | (((uint16_t)(val & 0x03u)) << 10));
        update_nmi(p, nmi_cb);
        break;
    case 1: /* $2001 PPUMASK */
        p->ppumask = val;
        break;
    case 3: /* $2003 OAMADDR */
        p->oamaddr = val;
        break;
    case 4: /* $2004 OAMDATA */
        p->oam[p->oamaddr++] = val;
        break;
    case 5: /* $2005 PPUSCROLL */
        if (p->w == 0) {
            p->t = (uint16_t)((p->t & ~0x001Fu) | (val >> 3));
            p->fine_x = (uint8_t)(val & 0x07u);
            p->w = 1;
        } else {
            p->t = (uint16_t)((p->t & ~0x73E0u) |
                              (((uint16_t)(val & 0x07u)) << 12) |
                              (((uint16_t)(val & 0xF8u)) << 2));
            p->w = 0;
        }
        break;
    case 6: /* $2006 PPUADDR */
        if (p->w == 0) {
            p->t = (uint16_t)((p->t & 0x00FFu) | (((uint16_t)(val & 0x3Fu)) << 8));
            p->w = 1;
        } else {
            p->t = (uint16_t)((p->t & 0xFF00u) | val);
            p->v = p->t;
            p->w = 0;
        }
        break;
    case 7: /* $2007 PPUDATA */
        ppu_bus_write(p, mapper, p->v, val);
        p->v = (uint16_t)((p->v + ((p->ppuctrl & 0x04u) ? 32u : 1u)) & 0x7FFFu);
        break;
    default:
        break;
    }
}

void ppu_step_dot(NesPpu *p, const Sunsoft4State *mapper, const SkyburnerRom *rom,
                  bool *frame_done, bool *frame_end_hit,
                  int observe_line, bool *observe_hit,
                  PpuNmiCallback nmi_cb) {
    if (p->scanline >= 0 && p->scanline <= 239) {
        if (p->dot == 0) {
            eval_scanline_sprites(p, p->scanline);
        } else if (p->dot >= 1 && p->dot <= 256) {
            render_visible_pixel(p, mapper, rom, p->scanline, p->dot - 1);
            if (p->dot == 256 && g_wide_bg_dst && g_wide_bg_mode_cb) {
                render_wide_scanline(p, mapper, rom, p->scanline);
            }
        }
        if ((p->ppumask & 0x18u) != 0) {
            if (p->dot == 256) {
                ppu_inc_y(&p->v);
            } else if (p->dot == 257) {
                p->v = (uint16_t)((p->v & ~0x041Fu) | (p->t & 0x041Fu));
            }
        }
    } else if (p->scanline == 241 && p->dot == 1) {
        p->ppustatus |= 0x80u;
        if (frame_done) *frame_done = true;
        if (frame_end_hit) *frame_end_hit = true;
        update_nmi(p, nmi_cb);
    } else if (p->scanline == 261) {
        if (p->dot == 1) {
            p->ppustatus &= 0x1Fu;
            update_nmi(p, nmi_cb);
        } else if ((p->ppumask & 0x18u) != 0) {
            if (p->dot == 257) {
                p->v = (uint16_t)((p->v & ~0x041Fu) | (p->t & 0x041Fu));
            } else if (p->dot >= 280 && p->dot <= 304) {
                p->v = (uint16_t)((p->v & ~0x7BE0u) | (p->t & 0x7BE0u));
            }
        }
    }

    if (observe_line >= 0 && p->scanline == observe_line && p->dot == 0) {
        if (observe_hit) *observe_hit = true;
        if (frame_done) *frame_done = true;
    }

    p->dot++;
    if (p->scanline == 261 && p->odd_frame && (p->ppumask & 0x18u) != 0 && p->dot == 340) {
        p->dot = 0;
        p->scanline = 0;
        p->odd_frame = !p->odd_frame;
        p->frame_count++;
    } else if (p->dot >= 341) {
        p->dot = 0;
        p->scanline++;
        if (p->scanline >= 262) {
            p->scanline = 0;
            p->odd_frame = !p->odd_frame;
            p->frame_count++;
        }
    }
}
