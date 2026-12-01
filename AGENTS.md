# AGENTS.md — SkyBurner (After Burner NES Recomp)

> **Language / Idioma:** **English (en-US, Primary)** | [Português (pt-BR, Secundário)](./docs/pt-BR/AGENTS.md)

This repository contains the static recompilation of **After Burner (NES / Famicom)** built with **NESRecomp v0.5.0** (*cycle-accurate* backend) and **SDL3 3.4.20** in [`SkyBurner/`](./SkyBurner/README.md), along with support skills in [`.agents/skills/`](./.agents/skills/).

> **Skills Rule**: Before planning or modifying code, consult the relevant skills in `.agents/skills/` (e.g., `nes-reverse-engineering`, `nes-testing-validation`, `nes-controller-system`, `nes-save-replay-system`, `nes-mod-framework`, `nes-rollback-netplay`). If existing rules already exist in `AGENTS.md`, do not overwrite them destructively; extend them cleanly.

---

## Project Target & ROM Identity

- **Project**: `SkyBurner/` (`output_prefix = "skyburner"`, `console = "famicom"`, `cycle_accurate = true`, `cycle_seed_file = "skyburner_seeds.txt"`)
- **Primary Verified ROM** (`NESRecomp.bat` and `SkyBurner/src/recomp/game.toml`):
  - File: `rom/After Burner (Japan) (En).nes`
  - Format: NES 2.0 (393,232 bytes = 16 B header + 128 KiB PRG [8×16 KiB] + 256 KiB CHR [32×8 KiB])
  - Mapper: **68 (Sunsoft-4)**, submapper 0, initial horizontal mirroring, no battery, no trainer
  - SHA-256: `39ebf799007a0aee2c73c664026c711dc7f78c17f108962b9aef834dd69e0f50`
  - CRC32: file `a4ac4a21` | body `f2ce3641` | PRG `88f202f0` | CHR `a75cb06d`
  - Vectors (fixed bank `$C000-$FFFF`): `NMI=$E4B7`, `RESET=$DABB`, `IRQ=$DABB`
- **Incompatible ROM revision in `rom/`**:
  - `rom/After Burner (USA) (Unl).nes` — SHA-256 `2924c8f70fa982d4027f7914096ef3a5584ef37c67ab1f8136afad216c2750b2`, vectors `NMI=$E596`, `RESET=$DB25`, `IRQ=$DB25`, differing by 75,157 bytes in PRG. Never declare compatibility or share addresses/hooks between the two revisions.

---

## Directory Structure (`SkyBurner/`)

- `SkyBurner/src/recomp/` — `game.c/.h`, `game.toml`, `skyburner_seeds.txt` (`6,630` seeds across 14 4 KiB banks), `framework/include/`, and `generated/skyburner_cyc*.c` (15 compiled bank files, `11,621` instructions)
- `SkyBurner/src/core/cpu/` — 6502 core, `cpu6502_interp.c`, hook runtime, and per-cycle trace
- `SkyBurner/src/core/ppu/` — NTSC `256×240` renderer (`ppu.c/.h` + optional `560×240` unclipped wide horizon scanline render), Sprite 0 Hit, and CHR-ROM nametables
- `SkyBurner/src/core/apu/` — 5-channel 2A03 synthesis at 48 kHz (`apu.c/.h`)
- `SkyBurner/src/core/cartridge/` — `rom_identity`, `mapper_sunsoft4`, `controller_input`, `input_config`, `host_config`, `menu_state`, `machine`, `cheats`, `coop` (`[EXT]` 2-jet co-op), `wide_playfield` (`[EXT]` `21:9` static-camera `560×240` full playfield), `savestate` (`"SBST"` v4 + inspection/`64×60` thumbnail), `rewind`, `replay` (`"SBRP"` v2), `netplay` (`"SBNP"` v1)
- `SkyBurner/src/platform/sdl3/` — `window.c` (HiDPI + aspect-aware `Auto` + `1080p`/`1440p`/`4K`/`21:9`/`32:9` presets), `video.c` (`1:1` Pure / default `21:9` Static-Camera `560×240` / `[ENH]` `4:3`, `16:9`, `21:9`, `32:9` + optional Extended Horizon Wings + *scanlines*), `overlay.c` (startup `PURE (ORIGINAL)` vs `ENHANCED` chooser + `F1`/`L1+R1` menu with `[PURE]`/`[ENHANCED]` badges, slots `0..3` with thumbnails, `Reset Display Defaults`, Mini HUD, tactical cockpit radar/wingman wings), `audio.c`, `input.c` (PlayStation <-> keyboard + P2 keyboard fallback + radial deadzone + single-action visual remap), `main.c` (`--pure`/`--enhanced`/`--extended`, `--wide-static-camera`/`--no-wide-static-camera`, `--startup-smoke`, `skyburner_controls.cfg`, optional `skyburner_settings.cfg`, rewind ring buffer)
- `SkyBurner/external/SDL/` — SDL3 `3.4.20` (MinGW-w64)
- `SkyBurner/scripts/` — `regen_recomp.ps1`, `harvest_seeds.py`, `mesen_dump.lua`, and `compare_mesen.py` (cross-validation of memory, framebuffer, and APU across 5 scenarios against `Mesen 2.2.1`)
- `SkyBurner/assets/` — optional UI/media assets
- `SkyBurner/tests/` — CTest suite (`skyburner_core_suite`, `skyburner_sdl3_smoke`, `skyburner_sdl3_overlay_smoke`, `skyburner_sdl3_startup_smoke`, `skyburner_sdl3_extended_smoke`, `skyburner_sdl3_wide219_smoke`, and `skyburner_mesen_fidelity`)

---

## Regeneration, Build & Test Commands

### 1. Regenerate C sources and interpreter from the ROM (NESRecomp 0.5.0)
```powershell
powershell -ExecutionPolicy Bypass -File .\SkyBurner\scripts\regen_recomp.ps1
```

### 2. Harvest additional seeds / full 24-stage sweep
```powershell
python .\SkyBurner\scripts\harvest_seeds.py
.\SkyBurner\build\skyburner.exe --rom ".\rom\After Burner (Japan) (En).nes" --headless --no-trace --frames 1200 --miss-log ".\SkyBurner\src\recomp\skyburner_seeds.txt"
```

### 3. Build complete project (SDL3 + Core + Recomp) and run CTest
```powershell
cmake -S .\SkyBurner -B .\SkyBurner\build -DCMAKE_BUILD_TYPE=Release
cmake --build .\SkyBurner\build --parallel
ctest --test-dir .\SkyBurner\build --output-on-failure -V
```

### 4. Cross-validation against reference emulator (Mesen 2.2.1)
```powershell
python .\SkyBurner\scripts\compare_mesen.py --verify
```

### 5. Run playable mode (SDL3), deterministic headless, cheats, or netplay self-test
```powershell
.\SkyBurner\build\skyburner.exe --rom ".\rom\After Burner (Japan) (En).nes"
.\SkyBurner\build\skyburner.exe --print-controls
.\SkyBurner\build\skyburner.exe --rom ".\rom\After Burner (Japan) (En).nes" --headless --frames 180
.\SkyBurner\build\skyburner.exe --rom ".\rom\After Burner (Japan) (En).nes" --headless --frames 180 --record-replay run.sbr --save-state slot0.sbs
.\SkyBurner\build\skyburner.exe --rom ".\rom\After Burner (Japan) (En).nes" --headless --play-replay run.sbr
.\SkyBurner\build\skyburner.exe --rom ".\rom\After Burner (Japan) (En).nes" --start-stage 5 --cheat-missiles --cheat-invuln
.\SkyBurner\build\skyburner.exe --rom ".\rom\After Burner (Japan) (En).nes" --extended --coop-2jets --aspect 21:9 --resolution 4k --scanlines light --hud-overlay
.\SkyBurner\build\skyburner.exe --rom ".\rom\After Burner (Japan) (En).nes" --pure
.\SkyBurner\build\skyburner.exe --rom ".\rom\After Burner (Japan) (En).nes" --settings-config skyburner_settings.cfg
.\SkyBurner\build\skyburner.exe --rom ".\rom\After Burner (Japan) (En).nes" --headless --netplay-selftest --frames 240
```

---

## Mandatory Repository Rules

1. **Never modify ROMs in `rom/`** and **never store ROM data inside save states (`.sbs`) or replays (`.sbr`)**.
2. **Do not hand-edit auto-generated files** in `SkyBurner/src/recomp/generated/`, `SkyBurner/src/recomp/CMakeLists.txt`, or `SkyBurner/src/recomp/framework/` — re-running `nesrecomp build --force` overwrites them. Keep custom integration in `SkyBurner/src/recomp/game.c/.h`, `SkyBurner/src/core/`, `SkyBurner/src/platform/sdl3/`, `SkyBurner/src/recomp/game.toml`, and `skyburner_seeds.txt`.
3. **Never invent memory addresses, seeds, or hooks**. Every `[[mod_function_hook]]` requires an exact address and `bytes` sequence verified via disassembly; seeds must come from real execution capture (`--miss-log`).
4. **Preserve stock behavior by default**. Optional features (hooks, SOCD filters, presentation enhancements, cheats/mods) must default to OFF and maintain exact stock parity when disabled.
5. **Language Policy**: Keep all code, code comments, identifiers, CLI/test strings, and primary documentation in **English (`en-US`)**; maintain secondary mirrored documentation in **Brazilian Portuguese (`pt-BR`)** under `docs/pt-BR/`. Always use PlayStation controller button names (`Cross`, `Square`, `Triangle`, `Circle`, `L1`, `R1`, `L2`, `R2`, `L3`, `R3`, `D-Pad`, `Options`, `Share/Create`) when discussing game controls.
