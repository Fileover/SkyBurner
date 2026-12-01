# Reverse Engineering — After Burner (SkyBurner)

> **Language / Idioma:** **English (en-US, Primary)** | [Português (pt-BR, Secundário)](./pt-BR/ENGENHARIA_REVERSA.md)

Technical record of binary inspection, static 6502 disassembly of fixed/switchable PRG banks, and deterministic execution evidence in the *cycle-accurate* harness. For gameplay RAM addresses, Bank-7 mod hooks, rewind, and input mapping, see [`docs/RAM_MAP_AND_MODS.md`](./RAM_MAP_AND_MODS.md).

---

## 1. ROM Revision Comparison

| Property | `After Burner (Japan) (En).nes` *(Supported target)* | `After Burner (USA) (Unl).nes` *(Rejected by JP build)* |
| :--- | :--- | :--- |
| Format | NES 2.0 (`4e 45 53 1a 08 20 40 48 ... 01`) | NES 2.0 (`4e 45 53 1a 08 20 40 48 ... 01`) |
| Total Size | 393,232 bytes (16 B + 128 KiB PRG + 256 KiB CHR) | 393,232 bytes (16 B + 128 KiB PRG + 256 KiB CHR) |
| Mapper / Submapper | 68 (Sunsoft-4) / 0 | 68 (Sunsoft-4) / 0 |
| Mirroring / Battery | Horizontal / No | Horizontal / No |
| File SHA-256 | `39ebf799007a0aee2c73c664026c711dc7f78c17f108962b9aef834dd69e0f50` | `2924c8f70fa982d4027f7914096ef3a5584ef37c67ab1f8136afad216c2750b2` |
| CRC32 (file / body) | `a4ac4a21` / `f2ce3641` | `a0fb921e` / `f699ee7e` |
| CRC32 (PRG / CHR) | `88f202f0` / `a75cb06d` | `b938b7e9` / `725a53dc` |
| `NMI` Vector | `$E4B7` | `$E596` |
| `RESET` Vector | `$DABB` | `$DB25` |
| `IRQ` Vector | `$DABB` | `$DB25` |
| Diff vs. JP | — | 75,157 / 131,072 PRG bytes differ (banks 0,1,2,4,5,6,7); 60,828 / 262,144 CHR bytes |

**Compatibility Conclusion**: Although both share the NES 2.0 header and an identical PRG Bank 3, the unlicensed Tengen USA revision shifts all interrupt vectors and modifies over 57% of PRG ROM. No RAM address, routine pointer, or hook from the Japan revision may be shared with the USA revision without separate reverse engineering.

---

## 2. Hardware Architecture & Mapper (Sunsoft-4 / iNES 68)

- **PRG Address Space**:
  - `$8000-$BFFF`: switchable 16 KiB PRG bank selected via `$F000-$FFFF` (bits 0–3; bit 4 enables WRAM at `$6000-$7FFF`).
  - `$C000-$FFFF`: fixed 16 KiB PRG bank (16 KiB bank 7; 4 KiB banks `0x1C..0x1F` in NESRecomp numbering).
- **CHR Space & ROM Nametables**:
  - `$8000-$8FFF`, `$9000-$9FFF`, `$A000-$AFFF`, `$B000-$BFFF`: four 2 KiB CHR-ROM banks for `$0000-$1FFF`.
  - `$C000-$CFFF`, `$D000-$DFFF`: 1 KiB CHR-ROM banks (`0x80 | (val & 0x7F)`) mapped directly into PPU nametables.
  - `$E000-$EFFF`: mirroring control (bits 0–1: `0=Vertical, 1=Horizontal, 2=1-screen A, 3=1-screen B`) and CHR-ROM nametable enable (bit 4 = `1`).
- **Recompiler Impact (`skyburner_seeds.txt`)**:
  - Without external seeds, NESRecomp `0.5.0` compiled only **2,655 instructions** in the fixed bank (`$C000-$FFFF`).
  - After multi-stage `--miss-log` harvesting into [`SkyBurner/src/recomp/skyburner_seeds.txt`](../SkyBurner/src/recomp/skyburner_seeds.txt) (**6,630 unique seeds** across 14 4 KiB banks), NESRecomp compiles **11,621 instructions** across **15 bank C files** (`b00, b01, b03, b04, b08, b10, b11, b14, b18, b19, b1A, b1C..b1F`), cutting interpreter fallbacks by >99% while maintaining bit-exact parity.

---

## 3. Confirmed Core Routines & Zero-Page State (Japan Rev `39ebf799...`)

### Verified Boot / NMI / Polling Routines

| Address | Bank | First 8 Bytes | Confirmed Function |
| :--- | :--- | :--- | :--- |
| `$DABB` | Fixed 7 | `78 D8 A2 FF 9A A9 30 8D` | `RESET`: initializes PPU (`$2000/$2001/$2005`), APU (`$4010=0`, `$4015=$0F`, `$4017=$C0`), waits 2 VBlanks, validates warm-reset signature `$0680/$0681 == $77/$33`, clears ZP `$00-$EF`, initializes mapper, enables NMI (`$2000 |= $80`). |
| `$E4B7` | Fixed 7 | `48 86 EE 84 EF A9 00 8D` | `NMI`: saves A/X/Y (`$EE/$EF`), runs OAM DMA from `$0200` (`$4014=$02`), `JSR $C200`, applies scroll (`$FD/$FC`), sets `$2000=$FF`, `$2001=$FE`, writes Sunsoft-4 shadows `$E0-$E7`, polls controllers (`$C4D3`) if `$9A` bit 7 = 0, swaps to bank 5 and calls sound engine (`$8000`), restores bank `$E7`, clears `$F0`, increments `$F9`, calls `$DAA2`. |
| `$C4A4` | Fixed 7 | `A6 FB E8 8E 16 40 CA 8E` | Raw serial read of `$4016` (P1 bit 0 -> `$F5`, bit 1 exp -> `$20`) and `$4017` (P2 bit 0 -> `$F6`, bit 1 exp -> `$21`); `$C4C6` merges expansion bits. |
| `$C4D3` | Fixed 7 | `20 A4 C4 20 C6 C4 A4 F5` | Anti-DPCM double-read poll, swaps A/B bits in `$C4FC`, optionally inverts Up/Down in `$C512` when `$98 != 0`, and computes rising-edge triggers in `$C495`. |
| `$E6B4` | Fixed 7 | `A6 FB E8 8E 16 40 CA 8E` | Demo/attract mode: polls `Start` (`$10`) from `$4016` and feeds scripted inputs from Bank 3 via `($9C),Y`. |
| `$935D` | Bank 4 | `AD 02 20 29 40 F0 F9 20` | Busy-wait for **Sprite 0 Hit** (`LDA $2002; AND #$40; BEQ $935D`) before mid-frame scroll split. |

### Partial Core ZP / System RAM Map

| Address | Confirmed Role | Evidence |
| :--- | :--- | :--- |
| `$20`, `$21`, `$28` | Controller read temporaries & bit manipulation | `$C4B7`, `$C4C0`, `$C500` |
| `$98` | Vertical flight-control invert flag (Up/Down) | `$C4F0-$C4F4` (`LDA $98; BEQ; JSR $C512`) |
| `$9A` | Bit 7 disables live controller polling in NMI (`0xFF` = demo) | `$E506-$E51A` |
| `$9C-$9D` | 16-bit pointer to Bank-3 attract demo script | `$E6DE` (`LDA ($9C),Y`) |
| `$D6` | State flag masking buttons other than `Start` (`$10`) | `$E50D-$E515`, `$E547` |
| `$E0-$E3` | Shadows for 2 KiB CHR banks (`$8000`, `$9000`, `$A000`, `$B000`) | `$E4F2-$E503` |
| `$E4-$E5` | Shadows for 1 KiB CHR-ROM nametables (`$C000`, `$D000`) | `$E4E0-$E4E7` |
| `$E6` | Shadow for `$E000` (mirroring / ROM NT select) | `$E4EA-$E4EF` |
| `$E7` | Shadow for active 16 KiB PRG bank at `$F000` | `$E52F`, `$E6ED` |
| `$EE`, `$EF` | Saved `X` and `Y` registers during `NMI` | `$E4B8-$E4BA`, `$E540-$E542` |
| `$F0` | NMI sync/pending flag (cleared at end of NMI) | `$E539` |
| `$F5`, `$F6` | Newly pressed (rising-edge) buttons P1 / P2 | `$C495-$C4A1` |
| `$F7`, `$F8` | Held controller state P1 / P2 | `$C495-$C4A1` |
| `$F9` | Frame / NMI counter | `$E53B` (`INC $F9`) |
| `$FB` | `$4016` strobe shadow | `$DAE7`, `$C4A4` |
| `$FC`, `$FD` | Scroll Y / Scroll X shadows (`$2005`) | `$E4CC-$E4D3` |
| `$FE`, `$FF` | `PPUMASK` (`$2001`) and `PPUCTRL` (`$2000`) shadows | `$E4D6-$E4DD` |
| `$0200-$02FF` | OAM DMA staging buffer (`$4014=$02`) | `$E4C1-$E4C3` |
| `$0680-$0681` | Warm-reset magic signature (`$77`, `$33`) | `$DAF6-$DB02` |

### Canonical Controller Bit Mapping (NES `$4016/$4017` <-> PlayStation Layout)

| Bit `$4016/$4017` | NES Signal | PlayStation Equivalent |
| :--- | :--- | :--- |
| Bit 0 (`0x01`) | `A` | `Circle` / `R1` (default host mapping; NES `A` = Vulcan) |
| Bit 1 (`0x02`) | `B` | `Cross` / `Square` (default host mapping; NES `B` = Missiles) |
| Bit 2 (`0x04`) | `Select` | `Share/Create` (in-game Pause in *After Burner*) |
| Bit 3 (`0x08`) | `Start` | `Options` |
| Bit 4 (`0x10`) | `Up` | `D-Pad Up` |
| Bit 5 (`0x20`) | `Down` | `D-Pad Down` |
| Bit 6 (`0x40`) | `Left` | `D-Pad Left` |
| Bit 7 (`0x80`) | `Right` | `D-Pad Right` |

*(Note: After Burner's `$C4FC` routine swaps raw `A` and `B` bits in `$F5` internally; full gameplay RAM addresses and all 6 verified Bank-7 hooks in [`SkyBurner/src/recomp/game.toml`](../SkyBurner/src/recomp/game.toml) are documented in [`docs/RAM_MAP_AND_MODS.md`](./RAM_MAP_AND_MODS.md).)*

- **Sunsoft-4 Horizon & Widescreen Findings (`$C000/$D000` & `$FD` Scroll X)**:
  - During active flight, *After Burner* sets `$E000 = $11` (CHR-ROM nametable mode + horizontal mirroring) and points `$C000/$D000` to pre-baked roll-angle nametable banks while keeping PPU `$2005` Scroll X (`$FD`) at `0`. Because the horizontal nametables mirror a single `256px` perspective slice per frame, there are **no hidden off-screen world tiles** left/right of `256×240`.
  - In **21:9 Static-Camera Full Playfield (`[EXT]`, [`wide_playfield.c`](../SkyBurner/src/core/cartridge/wide_playfield.c))**, locking flat-horizon camera registers via `0xD9F0` (`$D0=0`, `$E8=$DF=$FC=$68`, `$FD=0`) causes `CHR NT 0x80..0x84` horizontal scanline bands to tile seamlessly across **`560×240`** when PPU `PPUMASK` bit 1 clipping (`x < 8`) is bypassed (`render_wide_scanline` in `ppu.c`), while canyon stages (`Stage 9`/`18`, `$E074`) switch to vertical mirroring (`$E6=$10`) exposing 512px canyon walls (`PPU_WIDE_BG_CANYON_512`).
- **Verified Bank-0 / Bank-6 / Bank-7 Tables (used by `[EXT]` 2-Jet Co-op & `21:9` Static Camera)**:
  - `B7:$CF86`: 17 LE pointers (`poses 0..8` flight bank/pitch, `poses 9..16` explosion); `B7:$D276[17]` (`dy_sub`) & `B7:$D287[17]` (`dx_sub`) compute `(base_y, base_x)` from `($B4, $B5)`.
  - `B6:$9639..$968E`: two 17-entry afterburner flame offset/tile tables driven by `$0613` and `$F9` bit 1 (`B6:$9639`, `$964A`, `$965B`, `$966C`, `$967D`, `$968E`).
  - `B7:$D150[9]` & `B7:$D159[9]`: sign-magnitude reticle offsets (tile `0x24`, 8×16); verified by `B7:$D0CC..$D14F` which confirms `$00B4` maps to OAM Y and `$00B5` maps to OAM X.
  - `B0:$92D8/$92E1/$92EA/$92F3`: 9-pose player collision `ymin/ymax/xmin/xmax` LUTs relative to `±0x80` screen delta.
  - `B0:$80F6` (`[$95C4]=$95C6`, `$8173`/`$817A` explosions, `$8950` + `$B104` boss projectile) & enemy slots `$0400..$04BF` (stride `0x20`, 6 slots) checked at `B0:$89DE`, `B0:$91C9..$92A6`, and updated/detonated via bit 2 (`0x04`) at `B2:$8029` (incrementing `$066F` and triggering 2A03 explosion SFX via `B7:$FF80`).

---

## 4. Remaining Unexplored Areas

- Exact semantics of WRAM (`$6000-$7FFF`) accesses observed in Banks 5, 6, and 7.
- CHR-ROM nametable decompression/switching tables and horizon perspective lookup routines in Banks 0–6 (needed only if pursuing future rendering/widescreen or 2-jet co-op mods).
