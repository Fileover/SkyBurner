#include "mapper_sunsoft4.h"
#include <string.h>

void sunsoft4_reset(Sunsoft4State *m) {
    if (!m) return;
    memset(m, 0, sizeof(*m));
    m->prg_banks_seen_mask = 1u;
}

void sunsoft4_write(Sunsoft4State *m, const SkyburnerRom *rom, uint16_t addr, uint8_t val) {
    switch (addr & 0xF000u) {
    case 0x8000u:
        m->chr_bank[0] = val;
        m->chr_writes++;
        break;
    case 0x9000u:
        m->chr_bank[1] = val;
        m->chr_writes++;
        break;
    case 0xA000u:
        m->chr_bank[2] = val;
        m->chr_writes++;
        break;
    case 0xB000u:
        m->chr_bank[3] = val;
        m->chr_writes++;
        break;
    case 0xC000u:
        m->nt_rom_bank[0] = (uint8_t)(val & 0x7Fu);
        m->nt_rom_writes++;
        break;
    case 0xD000u:
        m->nt_rom_bank[1] = (uint8_t)(val & 0x7Fu);
        m->nt_rom_writes++;
        break;
    case 0xE000u:
        m->nt_ctrl = val;
        m->nt_ctrl_writes++;
        break;
    case 0xF000u: {
        uint32_t banks_16k = (rom && rom->prg_size) ? (uint32_t)(rom->prg_size / 16384u) : 8u;
        m->prg_bank = (uint8_t)((val & 0x0Fu) % banks_16k);
        m->wram_enabled = (val & 0x10u) != 0;
        m->prg_writes++;
        m->prg_banks_seen_mask |= (1u << (m->prg_bank & 31u));
        break;
    }
    default:
        break;
    }
}

uint8_t sunsoft4_read_prg(const Sunsoft4State *m, const SkyburnerRom *rom, uint16_t addr) {
    if (!rom || !rom->prg || rom->prg_size == 0) return 0;
    uint32_t banks_16k = (uint32_t)(rom->prg_size / 16384u);
    uint32_t bank16 = (addr < 0xC000u) ? (m->prg_bank % banks_16k) : (banks_16k - 1u);
    return rom->prg[(bank16 * 16384u) + (addr & 0x3FFFu)];
}

unsigned sunsoft4_prg_bank4(const Sunsoft4State *m, const SkyburnerRom *rom, uint16_t addr) {
    if (addr < 0x8000u) return 0xFFFFFFFFu;
    uint32_t banks_16k = (rom && rom->prg_size) ? (uint32_t)(rom->prg_size / 16384u) : 8u;
    uint32_t bank16 = (addr < 0xC000u) ? (m->prg_bank % banks_16k) : (banks_16k - 1u);
    return (bank16 << 2) | ((addr >> 12) & 3u);
}

unsigned sunsoft4_prg_bank8(const Sunsoft4State *m, const SkyburnerRom *rom, uint16_t addr) {
    if (addr < 0x8000u) return 0xFFFFFFFFu;
    uint32_t banks_16k = (rom && rom->prg_size) ? (uint32_t)(rom->prg_size / 16384u) : 8u;
    uint32_t bank16 = (addr < 0xC000u) ? (m->prg_bank % banks_16k) : (banks_16k - 1u);
    return (bank16 << 1) | ((addr >> 13) & 1u);
}

uint8_t sunsoft4_read_chr(const Sunsoft4State *m, const SkyburnerRom *rom, uint16_t addr) {
    if (!rom || !rom->chr || rom->chr_size == 0) return 0;
    uint32_t slot = (addr >> 11) & 3u;
    uint32_t bank_count_2k = (uint32_t)(rom->chr_size / 2048u);
    uint32_t bank = m->chr_bank[slot] % bank_count_2k;
    return rom->chr[(bank * 2048u) + (addr & 0x07FFu)];
}

bool sunsoft4_uses_rom_nametables(const Sunsoft4State *m) {
    return (m->nt_ctrl & 0x10u) != 0;
}

static uint16_t select_nt_page(const Sunsoft4State *m, uint16_t nt_addr) {
    uint16_t nt = (uint16_t)((nt_addr >> 10) & 3u);
    switch (m->nt_ctrl & 0x03u) {
    case 0: return nt & 1u;         /* Vertical */
    case 1: return (nt >> 1) & 1u;  /* Horizontal */
    case 2: return 0u;              /* 1-screen A */
    case 3:
    default: return 1u;             /* 1-screen B */
    }
}

uint16_t sunsoft4_map_ciram_addr(const Sunsoft4State *m, uint16_t nt_addr) {
    uint16_t page = select_nt_page(m, nt_addr);
    return (uint16_t)((page << 10) | (nt_addr & 0x03FFu));
}

uint8_t sunsoft4_read_nt_rom(const Sunsoft4State *m, const SkyburnerRom *rom, uint16_t nt_addr) {
    if (!rom || !rom->chr || rom->chr_size == 0) return 0;
    uint16_t page = select_nt_page(m, nt_addr);
    uint32_t bank_count_1k = (uint32_t)(rom->chr_size / 1024u);
    uint32_t bank_1k = (0x80u | (uint32_t)(m->nt_rom_bank[page] & 0x7Fu)) % bank_count_1k;
    return rom->chr[(bank_1k * 1024u) + (nt_addr & 0x03FFu)];
}
