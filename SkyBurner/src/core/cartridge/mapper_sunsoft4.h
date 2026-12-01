#pragma once

#include "rom_identity.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t prg_bank;       /* $F000 bits 0-3 (masked to ROM bank count) */
    bool wram_enabled;      /* $F000 bit 4 */
    uint8_t chr_bank[4];    /* $8000-$BFFF: four 2 KiB CHR banks */
    uint8_t nt_rom_bank[2]; /* $C000/$D000: two 1 KiB CHR-ROM nametable banks */
    uint8_t nt_ctrl;        /* $E000: mirroring (0-1) + ROM nametable enable (bit 4) */
    uint64_t prg_writes;
    uint64_t chr_writes;
    uint64_t nt_rom_writes;
    uint64_t nt_ctrl_writes;
    uint32_t prg_banks_seen_mask;
} Sunsoft4State;

void sunsoft4_reset(Sunsoft4State *m);
void sunsoft4_write(Sunsoft4State *m, const SkyburnerRom *rom, uint16_t addr, uint8_t val);
uint8_t sunsoft4_read_prg(const Sunsoft4State *m, const SkyburnerRom *rom, uint16_t addr);
unsigned sunsoft4_prg_bank4(const Sunsoft4State *m, const SkyburnerRom *rom, uint16_t addr);
unsigned sunsoft4_prg_bank8(const Sunsoft4State *m, const SkyburnerRom *rom, uint16_t addr);
uint8_t sunsoft4_read_chr(const Sunsoft4State *m, const SkyburnerRom *rom, uint16_t addr);
bool sunsoft4_uses_rom_nametables(const Sunsoft4State *m);
uint16_t sunsoft4_map_ciram_addr(const Sunsoft4State *m, uint16_t nt_addr);
uint8_t sunsoft4_read_nt_rom(const Sunsoft4State *m, const SkyburnerRom *rom, uint16_t nt_addr);

#ifdef __cplusplus
}
#endif
