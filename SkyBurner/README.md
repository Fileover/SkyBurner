# SkyBurner (After Burner NES)

> **Language / Idioma:** **English (en-US, Primary)** | [Português (pt-BR, Secundário)](../docs/pt-BR/SKYBURNER_README.md)

Static recompilation of **After Burner (Japan) (En)** (Mapper 68 / Sunsoft-4) built with **NESRecomp v0.5.0** (multi-bank *cycle-accurate* via `skyburner_seeds.txt`) and **SDL3 3.4.20** (`256×240` video, 48 kHz 2A03 audio, keyboard/gamepad controls, transactional save states, deterministic replays, and rollback netplay core).

## Structure

- `src/recomp/` — configuration (`game.toml` with 6 Bank-7 hook sites), harvested seeds (`skyburner_seeds.txt` — `6,630` seeds across 14 4 KiB banks), hook integration (`game.c`), and generated C sources (`generated/` — 15 bank files, `11,621` compiled instructions).
- `src/core/cpu/` — 6502 core, *cycle-accurate* interpreter, hook manager, and per-cycle trace.
- `src/core/ppu/` — NTSC `256×240` ARGB8888 renderer (plus optional `560×240` unclipped wide horizon scanline render for `21:9`), Sprite 0 Hit, `$3F10/$14/$18/$1C` palette mirror, and CHR-ROM nametables.
- `src/core/apu/` — 5-channel 2A03 synthesis (Pulse 1/2, Triangle, Noise, DMC) at 48 kHz.
- `src/core/cartridge/` — ROM SHA-256/CRC32 validation, Sunsoft-4 mapper, canonical input, persistent remapping (`input_config`), persistent Pure/Extended display & audio preferences (`host_config`, defaulting to `21:9` + `wide_static_camera=true` in Enhanced), menu state machine (`menu_state`), *After Burner* cheats/mods (`cheats`), `[EXT]` `21:9` Static-Camera Full Playfield (`wide_playfield`), `[EXT]` 2-Jet simultaneous co-op (`coop`), save states (`"SBST"` v4 + `64×60` inspection thumbnail), ring-buffer rewind (`rewind`), replays (`"SBRP"` v2), and deterministic rollback netplay core (`netplay`, `"SBNP"` v1 protocol).
- `src/platform/sdl3/` — HiDPI window with aspect-aware `Auto` (`1680×720` in `21:9` scale 3) + `1080p`/`1440p`/`4K`/`21:9`/`32:9` presets (`window.c`), renderer (`video.c` with `1:1` Pure, full-canvas `560×240` `21:9` Static Camera, `[ENH]` `4:3`/`16:9`/`21:9`/`32:9`, and *scanlines*), in-game visual menu (`overlay.c` with startup Pure vs. Enhanced modal, `[PURE]`/`[ENHANCED]` badges, 4 tabs, tactical panels, and slot thumbnails), audio (`audio.c`), input (`input.c`), and host loop (`main.c` with `--pure`/`--enhanced`/`--extended`, `--wide-static-camera`/`--no-wide-static-camera`, `--startup-smoke`, optional `skyburner_settings.cfg`, and `--netplay-selftest`).
- `external/SDL/` — official **SDL3 3.4.20** MinGW-w64 SDK.
- `scripts/` — regeneration (`regen_recomp.ps1`), multi-stage seed harvesting (`harvest_seeds.py`), and 5-scenario cross-validation of RAM, OAM, CIRAM, Palette, `256×240` framebuffer, and 5-channel APU registers against `Mesen 2.2.1` (`mesen_dump.lua`, `compare_mesen.py`).
- `tests/` — deterministic regression and fidelity CTest suite (`skyburner_core_suite`, `skyburner_sdl3_smoke`, `skyburner_sdl3_overlay_smoke`, `skyburner_sdl3_startup_smoke`, `skyburner_sdl3_extended_smoke`, `skyburner_sdl3_wide219_smoke`, `skyburner_mesen_fidelity`).

## Build & Run

```powershell
cmake -S .\SkyBurner -B .\SkyBurner\build -DCMAKE_BUILD_TYPE=Release
cmake --build .\SkyBurner\build --parallel
ctest --test-dir .\SkyBurner\build --output-on-failure -V
```

Launch playable SDL3 host:
```powershell
.\SkyBurner\build\skyburner.exe --rom ".\rom\After Burner (Japan) (En).nes"
```

Record/verify replay or save state in headless mode:
```powershell
.\SkyBurner\build\skyburner.exe --rom ".\rom\After Burner (Japan) (En).nes" --headless --frames 180 --record-replay run.sbr --save-state slot0.sbs
.\SkyBurner\build\skyburner.exe --rom ".\rom\After Burner (Japan) (En).nes" --headless --play-replay run.sbr
```

## Default Controls & Shortcuts

- **D-Pad / Left Stick (radial deadzone) / Arrow keys / WASD**: P1 fighter movement (P2 `[EXT]` fallback: `Keypad 8/5/4/6` or `T/G/F/H`)
- **NES `A` (Vulcan)**: `X` / `J` / `Circle` or `R1` (P2 `[EXT]`: `Keypad 1` / `R`)
- **NES `B` (Missiles)**: `Z` / `K` / `Cross` or `Square` (P2 `[EXT]`: `Keypad 2` / `Y`)
- **NES `Start`**: `Enter` / `Space` / `Options` (P2 `[EXT]`: `Keypad Enter` / `U`)
- **NES `Select` (In-game pause)**: `Right Shift` / `Tab` / `Share/Create` (P2 `[EXT]`: `Keypad 0` / `O`)
- **Rewind (hold)**: `Backspace` / **`L2`** (PlayStation layout)
- **Startup Mode Overlay (`PURE (ORIGINAL)` vs. `ENHANCED`)**: When opening the SDL3 host interactively, an overlay asks you to pick **Pure** (disables all enhancements and locks out all menus/hotkeys so it plays like original `256×240` hardware) or **Enhanced** (default selection — launches `21:9` Static-Camera Full Playfield at `560×240` alongside 2-Jet Co-op, cheats, rewind, save slots, and the `F1` / `L1 + R1` overlay).
- **In-Game Visual Menu (SDL3 Overlay — `F1` or `L1 + R1`, Enhanced Mode Only)**:
  - Navigate with `D-Pad` / Arrows / `WASD`, confirm with `Cross` / `Enter` / `Z`, back/close with `Circle` / `Backspace` / `Esc`, switch tabs with `L1` / `R1` or `PgUp` / `PgDn` / `Tab`.
  - **4 Tabs**: `GAME` (Resume, **Mode: `Pure` / `Enhanced`**, Reset, **`Slot 0..3`** with live `64×60` thumbnail and `READY`/`MISMATCH` status, Pause, Replay), `MODS` (**`[ENH]` 2-Jet Co-op**, **`[ENH]` Co-op Lives `Shared`/`Indep`**, Invulnerability, Infinite Lives/Missiles, Start Stage `1..24`, live HUD telemetry), `CTRL` (single-action visual PlayStation <-> keyboard remapper, `default`/`arcade_triggers` presets, radial deadzone `0.05..0.85`, SOCD), and `DISP` (Integer Scale, `[ENH]` Aspect `1:1`/`4:3`/`16:9`/`21:9`/`32:9`, `[ENH]` Resolution `Auto`/`1080p`/`1440p`/`4K`/`21:9`/`32:9`, **`[ENH]` `21:9 StaticCam`**, `[ENH]` Wide Wings, *scanlines* `OFF`/`Light`/`Medium`, fullscreen, mute, Mini HUD, and `Reset Display Defaults`, optionally persisted in `skyburner_settings.cfg`).
- **Direct SDL3 Hotkeys (menu closed, Enhanced Mode; Pure locks all except `F5`/`F11`/`M`/`Esc`)**: `F1` open menu | `F2` integer scale | `F3` telemetry hooks | `F4` invulnerability | `F5` reset | `F6` save active slot (`.sbs`) | `F7` record/save replay (`.sbr`) | `F8` infinite lives | `F9` load active slot | `F10` infinite missiles | `[` / `]` step start stage (`1..24`) | `F11` fullscreen | `F12` reset default controls | `P` pause | `M` mute | `Esc` quit
- **Extra CLI Flags**: `--pure`, `--enhanced`, `--extended`, `--wide-static-camera`, `--no-wide-static-camera`, `--startup-smoke`, `--coop-2jets`, `--coop-lives <shared|independent>`, `--aspect <1:1|4:3|16:9|21:9|32:9>`, `--aspect-4-3`, `--resolution <auto|1080p|1440p|4k|21:9-1080p|21:9-1440p|32:9-1080p|32:9-1440p>`, `--no-wide-wings`, `--integer-scale`, `--scanlines <off|light|medium>`, `--hud-overlay`, `--settings-config <cfg>`, `--no-settings`, `--netplay-selftest` (with `--headless`), `--print-controls`, `--controls-config <cfg>`, `--input-preset <default|arcade_triggers>`, `--rewind-capacity <N>`, `--rewind-stride <K>`, `--no-rewind`, `--cheat-lives`, `--cheat-missiles`, `--cheat-invuln`, `--start-stage <1..24>`, `--cheat-ram <ADDR:VAL[:CMP]>`, `--cheats-file <cfg>` (see [`docs/RAM_MAP_AND_MODS.md`](../docs/RAM_MAP_AND_MODS.md)).
