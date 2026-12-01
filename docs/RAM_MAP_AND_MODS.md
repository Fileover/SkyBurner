# RAM Map, Hooks, Rewind & Controls — SkyBurner (*After Burner NES*)

> **Language / Idioma:** **English (en-US, Primary)** | [Português (pt-BR, Secundário)](./pt-BR/MAPA_RAM_E_MODS.md)

Technical reference covering gameplay RAM reverse engineering for **After Burner (Japan) (En)**, verified Fixed-Bank-7 hook points, reversible cheats/mods, in-memory rewind ring buffer, and persistent controller remapping (**PlayStation layout <-> keyboard**).

---

## 1. ROM Identity & Revision Incompatibility

- **Compatible ROM (primary verified target)**: `rom/After Burner (Japan) (En).nes`
  - **Mapper**: `68` (Sunsoft-4), `128 KiB` PRG (`8 × 16 KiB`), `256 KiB` CHR (`32 × 8 KiB`), initial horizontal mirroring
  - **SHA-256**: `39ebf799007a0aee2c73c664026c711dc7f78c17f108962b9aef834dd69e0f50`
  - **CRC32**: file `0xA4AC4A21` | body `0xF2CE3641` | PRG `0x88F202F0` | CHR `0xA75CB06D`
- **Incompatible revision**: `rom/After Burner (USA) (Unl).nes` (`SHA-256 2924c8f70fa982d4027f7914096ef3a5584ef37c67ab1f8136afad216c2750b2`, `75,157` PRG byte differences). All mods, gameplay hooks, and RAM cheats in [`cheats.h`](../SkyBurner/src/core/cartridge/cheats.h) refuse activation if an unverified ROM is loaded.

---

## 2. Verified Gameplay RAM Map (*After Burner Japan*)

Confirmed by 6502 disassembly (Banks `0`, `4`, `6`, `7`) and live inspection across **Mesen 2.2.1** + **SkyBurner**:

| Address | Size | Symbolic Name (`cheats.h`) | Function & 6502 / Mesen Evidence |
| :--- | :--- | :--- | :--- |
| `$009A` | 1 B | `AB_RAM_DEMO_FLAG` | `0x00` in active play; `0xFF` in attract demo (`B7:$E68A`, `B7:$DD14`). |
| `$009F` | 1 B | `AB_RAM_CONTINUE_STAGE` | Saved Continue stage (`0..23`, restored at `B7:$DD26`). |
| `$00AA` | 1 B | `AB_RAM_ONEUP_STAGE` | Score threshold table index for `1-UP` (`B6:$9950`). |
| `$00AE` | 1 B | `AB_RAM_PAUSE_HUD_FLAG` | Bit 7 (`0x80`) set while in-game pause screen is open (`B7:$E573`). |
| `$00AF` / `$00D7` / `$00D8` | 1 B each | `AB_RAM_SPEED_*` | Speed tiers / scroll frame divider (`$AF`: `6..7`; `$D7`: `3..7`). |
| `$00B0` | 1 B | `AB_RAM_POSE` *(coop.c)* | Fighter pitch/roll pose `0..8` (`0`=level, `1`=up, `2`=down, `+3`=bank left, `+6`=bank right) and crash/explosion frames `9..16`. |
| `$00B4` / `$00B5` | 1 B each | `AB_RAM_PLAYER_X` / `_Y` | **Note on ROM axes**: `$00B4` holds clamped vertical screen **Y** (`$7C` center -> OAM byte 0), and `$00B5` holds clamped horizontal screen **X** (`$80` center -> OAM byte 3; verified at `B7:$DC81..$DC87`, `B7:$D0DD..$D14D`). |
| `$00BC` | 1 B | `AB_RAM_HIT_STATE` | `0x00` active; `0x81`/`0x82`/`0xFF` during crash sequence (`B0:$925F`, `B7:$DED2`). |
| `$00BD` | 1 B | `AB_RAM_MISSILES` | Remaining missiles (`70` / `0x46` initially at `B7:$DCBB`; decremented at `B0:$8AF2` / `B0:$8C17`). |
| `$00BE` | 1 B | `AB_RAM_LIVES` | Remaining extra fighters (`3` initially at `B7:$DCB3`; decremented at `B7:$E1F1`). **Clamp `1..9`** as `B6:$8FF4` renders a single digit from LUT `B6:$8F48,X`. |
| `$00C0` | 1 B | `AB_RAM_STAGE` | Current stage index (`0..24` = Stages `1..25`; `0xFF` before `INC $C0` at `B7:$DD12`; `B7:$DD7F` holds 25 stage entries). |
| `$00CC` | 1 B | `AB_RAM_COLLISION_FLAGS` | Bit 6 (`0x40`) bypasses enemy collision check at `B0:$921F` (`LDA $CC; AND #$40`); cleared per frame at `B7:$DDD9`. |
| `$00D0` | 1 B | `AB_RAM_ANGLE_STATE` | Fighter roll/banking sprite angle (`0..15`, `B7:$C86D`). |
| `$00D5` | 1 B | `AB_RAM_DIFFICULTY` | Difficulty setting (`0..3`, `B7:$DBC6`). |
| `$00E7` | 1 B | `AB_RAM_PRG_BANK` | Shadow of active 16 KiB PRG bank at `$8000-$BFFF` (`4`=title, `6`=gameplay/HUD). |
| `$00F5` / `$00F7` | 1 B each | `AB_RAM_CONTROLLER_*` | P1 input polled at `B7:$C4A4` and swapped at `B7:$C4FC`: after swap, bit 7 (`0x80`) = `B` (Missiles — `Cross`/`Square`), bit 6 (`0x40`) = `A` (Vulcan — `Circle`/`R1`), bit 5 (`0x20`) = `Select` (Pause — `Share/Create`). |
| `$0400..$04BF` | 6 × 32 B | `AB_ENEMY_BASE` (`coop.c`) | 6 active enemy slots (`slot 0..5`, stride `0x20`): `+0x00` status flags (bit 7 = active, bits `0x18` = exploding, **bit 2 `0x04` = hit/kill trigger handled in `B2:$8029`**), `+0x0D` collision depth (`0x30..0x4F`), `+0x1A/+0x1B` screen Y (lo/hi), `+0x1C/+0x1D` screen X (lo/hi). |
| `$04C0..$04DD` | 30 B | `AB_BOSS_PROJ_BASE` | Enemy missile / boss projectile slot checked at `B0:$91F5`: `$04C0` bit 7 active, `$04CD` depth `0x81..0x87`, `$04DA/$04DB` Y, `$04DC/$04DD` X. |
| `$0607` | 1 B | `AB_RAM_AUTOPILOT` | Bit 7 (`0x80`) active during autopilot sequences (takeoff, mid-air refuel, stage clear fly-out; `B7:$D162`, `B7:$D1F6`). |
| `$061B` / `$061C` | 1 B each | `AB_RAM_HUD_TIMER` / `_OLD_CHRBANK` | Pause/stage HUD overlay countdown timer (swaps `$E1=$33` at `B6:$8DE0`, **do not** freeze for invulnerability). |
| `$0650..$0657` | 8 B | `AB_RAM_HUD_SCORE_DIGITS` | 8 decimal score digits for HUD sprites (`B6:$9795`). |
| `$0658..$065B` | 4 B | `AB_RAM_SCORE_B0` | 32-bit little-endian binary score (`uint32_t`, `B6:$96EF`). |
| `$0663..$0665` | 3 B | `AB_RAM_HUD_MISS_DIGITS` | 3 decimal missile digits displayed on HUD (`B6:$9879`). |
| `$066F` | 1 B | `AB_RAM_STAGE_KILLS` | Enemy kills / quota counter in current stage (`B6:$9728`). |

---

## 3. Verified Hook Points & Optional Cheats/Mods

All hooks in [`game.toml`](../SkyBurner/src/recomp/game.toml) run pre-instruction (**returning `0`** so the original instruction always executes afterward) and default to **OFF** (`cyc_hooks_armed == 0`, `cheats_config_hash() == 0`):

| Hook ID (`game.toml`) | Addr (Bank 7) | Original Bytes | CRC32 (`skyburner_cyc.c`) | Behavior When Enabled |
| :--- | :--- | :--- | :--- | :--- |
| `skyburner.nmi.frame_sync` | `0xE4B7` | `48 86 EE 84 EF A9 00 8D` | `0xD7087D45` | Passive NMI telemetry (`F3` / `--enable-hooks`). |
| `skyburner.input.poll_controllers` | `0xC4D3` | `20 A4 C4 20 C6 C4 A4 F5` | `0xA634C9DC` | Passive controller polling telemetry (`F3`). |
| `skyburner.gameplay.enemy_collision` | `0xD9F0` | `A9 00 85 E7 8D 00 F0 8D` | `0x9C2FCDAC` | **Invulnerability (`F4` / `--cheat-invuln`)**: sets `$00CC \|= 0x40` during active play before `B0:$921F`. |
| `skyburner.gameplay.stage_init` | `0xDD12` | `E6 C0 A5 9A 30 27 A5 C0` | `0xBBDAF130` | **Stage Select (`[` / `]` / `--start-stage 1..24`)**: when `$9A == 0` and `$C0 == 0xFF`, writes `$C0 = start_stage - 2` immediately before `INC $C0`. |
| `skyburner.gameplay.life_lost` | `0xE1F1` | `C6 BE A5 C0 C9 08 F0 06` | `0xF1EC791E` | **Infinite Lives (`F8` / `--cheat-lives`)**: when `$9A == 0`, sets `$BE = clamp($BE, 1, 9) + 1` right before `DEC $BE`. |
| `skyburner.gameplay.canyon_collision` | `0xE14C` | `A5 BC 10 03 4C CF E1 A5` | `0x8EC4C82C` | **Canyon Invulnerability (`F4` / `--cheat-invuln`)**: clears bit 7 of `$00BC` (`$00BC &= 0x7F`) in canyon stages (`$E074`, e.g., Stages `9` & `18`) before `B7:$E14C: LDA $BC; BPL $E153`. |

- **Infinite Missiles (`F10` / `--cheat-missiles`)**: Applied in `cheats_apply_frame()` at end of frame when in active gameplay (`$9A == 0`, `$E7 == 6`, `$BE > 0`, `$C0 < 0x18`), backing up pre-cheat count and restoring it when toggled off while `$00BD == 70`.
- **Reversible RAM Freeze Codes (`--cheat-ram ADDR:VAL[:CMP]` / `--cheats-file`)**: Restricted to internal RAM `$0000-$07FF`, rejects duplicates/malformed entries, saves `original_value` on first write, and restores original memory when disabled.
- **2-Jet Simultaneous Co-op `[EXT]` ([`coop.h`](../SkyBurner/src/core/cartridge/coop.h), [`coop.c`](../SkyBurner/src/core/cartridge/coop.c))**:
  - Gated behind **Extended Mode** and `verified_japan_rev`. Disabled by default (`Pure` mode preserves stock hashes `0x7DD215DB` / `0x7BB9121747BBBD2D`).
  - Uses verified Bank-7 tables directly from ROM (`B7:$CF86` 17 metasprite pointers, `B7:$D276/$D287` center offsets, `B7:$D150/$D159` sign-magnitude reticle offsets, CHR-ROM 8×16 tiles) to composite Player 2's Blue/Cyan Wingman F-14, reticle, Vulcan tracers, and missiles deterministically without triggering 8-sprite-per-scanline flicker or guest OAM/Sprite-0 corruption.
  - Interacts directly with the real `$0400+` enemy slots (triggers `B2:$8029` explosions via bit 2 `0x04` and adds to shared `$0658..$065B` score) and supports `Shared` or `Independent` lives policy, respecting guest pause (`$00AE`), autopilot (`$0607`), HUD CHR-bank swaps (`$061B`), save states (`"SBST"` v3), rewind, and `cheats_config_hash()`.
- **Compatibility with Save States, Replays & Netplay**:
  - Save states (`"SBST"` v4) and replays (`"SBRP"` v2) store `cheats_hash = cheats_config_hash()` (incorporating Co-op and `21:9` Static Camera when enabled) and refuse mismatches against the active session.
  - **Rollback Netplay ([`netplay.h`](../SkyBurner/src/core/cartridge/netplay.h) / [`netplay.c`](../SkyBurner/src/core/cartridge/netplay.c))**: Online `"SBNP"` v1 sessions require exact `cheats_config_hash()` parity (alongside ROM, build hashes, `socd_neutral`, and `hooks_enabled`) during pre-match handshake and lock cheat/SOCD mutations, save states, and rewind while online.

---

## 4. In-Memory Rewind ([`rewind.h`](../SkyBurner/src/core/cartridge/rewind.h) / [`rewind.c`](../SkyBurner/src/core/cartridge/rewind.c))

- **Architecture**: Contiguous pre-allocated ring buffer (`capacity * savestate_serialized_size()`), wrapping `"SBST"` v4 snapshots dynamically.
  - SDL3 defaults: **`300` slots at `stride = 2`** (~**`9.98 s`** buffer at `60.0988 Hz`), configurable via `--rewind-capacity N`, `--rewind-stride K`, or `--no-rewind`.
- **Host Safety**:
  - Holding `Backspace` or **`L2`** (PlayStation controller) restores snapshots via `savestate_load_buffer()`, clears SDL3 audio (`sdl3_audio_clear`) to prevent echo/pops, and displays `[REWIND X.Xs]` in the title bar.
  - Holds safely at buffer start while button remains held and blocks automatically during live replay recording (`F7` / `[REC]`).

---

## 5. Persistent Control Remapping ([`input_config.h`](../SkyBurner/src/core/cartridge/input_config.h) / [`input_config.c`](../SkyBurner/src/core/cartridge/input_config.c))

- **Format (`skyburner_controls.cfg`)**: Versioned INI (`version=1`) loaded transactionally via `input_config_load_file()`.
- **Multi-Gamepad & Focus Handling**: Up to 4 simultaneous SDL3 gamepads mapped to P1 and P2 (`assigned_gamepad_slot = -1` auto or `0..3`), preventing same-device collisions across seats, supporting P2 keyboard fallback in 2-Jet Co-op `[EXT]` (`Keypad 8/5/4/6`/`TFGH`, `Keypad 1`/`R`, `Keypad 2`/`Y`, `Keypad Enter`/`U`, `Keypad 0`/`O`), and clearing held inputs immediately on disconnect or `SDL_EVENT_WINDOW_FOCUS_LOST`.
- **Left-Stick Radial Deadzone**: Circular vector deadzone (`0.30` default, `[0.05, 0.85]`) with uniform 8-way octagonal sectors.
- **Default Mapping (PlayStation Layout <-> Keyboard)**:

| NES / Host Action | Keyboard P1 (Default) | Keyboard P2 (`[EXT]` 2-Jet) | PlayStation (P1 & P2) | `arcade_triggers` Preset |
| :--- | :--- | :--- | :--- | :--- |
| `Up` / `Down` / `Left` / `Right` | `Up/Down/Left/Right` (`W/S/A/D`) | `Keypad 8/5/4/6` (`T/G/F/H`) | `D-Pad Up/Down/Left/Right` | Same |
| `A` (Vulcan) | `X` (alt `J`) | `Keypad 1` (alt `R`) | `Circle` (alt `R1`) | `R2` (alt `Circle`) |
| `B` (Missiles) | `Z` (alt `K`) | `Keypad 2` (alt `Y`) | `Cross` (alt `Square`) | `R1` (alt `Cross`) |
| `Start` | `Return` (alt `Space`) | `Keypad Enter` (alt `U`) | `Options` | Same |
| `Select` (Pause) | `Right Shift` (alt `Tab`) | `Keypad 0` (alt `O`) | `Share/Create` | Same |
| `Rewind` | `Backspace` | `None` | `L2` | `L2` |

- **Startup Mode Overlay & Complete Pure Lockout (`PURE (ORIGINAL)` vs. `ENHANCED`)**:
  - Opening the SDL3 host interactively presents the startup chooser (`PURE (ORIGINAL)` vs. `ENHANCED`, defaulting to **Enhanced**). Choosing **Pure** disables all enhancements, frees the rewind ring buffer, and completely locks out `F1` / `L1 + R1` and extra hotkeys so it behaves like original Famicom hardware.
  - Choosing **Enhanced** launches `21:9` Static-Camera Full Playfield (`560×240`, `--no-wide-static-camera` to revert) and unlocks the 4-tab SDL3 menu (`F1` or `L1 + R1`, `[ENHANCED]` badge): `GAME` (Mode `Pure`/`Enhanced`, `Slot 0..3` with live `64×60` thumbnails), `MODS` (`[ENH]` 2-Jet Co-op + lives policy, cheats/stage `1..24`, live HUD telemetry), `CTRL` (single-action keyboard or PlayStation button/`L2`/`R2` capture, presets, deadzone `0.05..0.85`, SOCD, auto-saved to `skyburner_controls.cfg`), and `DISP` (Integer Scale, `[ENH]` Aspect `1:1`/`4:3`/`16:9`/`21:9`/`32:9`, `[ENH]` Resolution `Auto`/`1080p`/`1440p`/`4K`/`21:9`/`32:9`, `[ENH]` `21:9 StaticCam`, `[ENH]` Wide Wings, *scanlines* `OFF`/`Light`/`Medium`, fullscreen, mute, Mini HUD, and `Reset Display Defaults`, optionally persisted in `skyburner_settings.cfg`).
  - Automatically swaps conflicting bindings inside the profile, blocks reserved host keys (`Escape`, `F1..F12`), supports `Esc` / `Circle` cancel during capture, and `F12` restores defaults on disk.

### Verified Test Matrix (`test_skyburner.c` — CTest `7/7`)

| Area | Verified Scenarios | Result |
| :--- | :--- | :--- |
| ROM Identity & Canonical Input | Japan vs USA `Unl`, missing ROM, SOCD OFF/ON, clean disconnect | Passed |
| Remapping & Persistence | PlayStation/keyboard defaults, `Escape`/`F6` rejection, conflict non-swap vs swap (`Z <-> X`, `R1 <-> L2`), `arcade_triggers`, INI round-trip, transactional rejection of `version=99` | Passed |
| In-Game Menu, Startup Mode & Display Prefs | Startup `PURE (ORIGINAL)` vs `ENHANCED` chooser + Pure lockout, 4-tab navigation/wraps (`GAME`/`MODS`/`CTRL`/`DISP` with `Mode`, `Co-op`, `Aspect`, `Resolution`, `21:9 StaticCam`, `Wide Wings`, `Reset Display Defaults`), transactional `host_config` (`21:9` Static Cam default / `1680×720` Auto / `4K` / `32:9`), `Circle`/`Esc` cancel, `Slot 0..3` inspection, opaque/non-uniform `64×60` thumbnail, `cheats_hash` mismatch, corrupt CRC32 slot rejection | Passed |
| 2-Jet Co-op & `21:9` Static Cam `[ENH]` | Default OFF (`hash=0`), P1/P2 wide `560×240` flight (`[-120..376]`), static `$D0/$E8/$FC/$FD` camera, Stage 9 canyon isolation, pause freeze, CHR-ROM compositing across all `560px`, deterministic digest, `"SBST"` v4 save-state round-trip & Pure rejection, Pure parity restored on disable | Passed |
| Rollback Netplay (`"SBNP"` v1) | Strict handshake (`cheats_config_hash()`, ROM, build, SOCD, hooks, seat collision), online policy locks, CRC32 packet codec, 2-peer virtual rollback convergence under latency+jitter+packet drops, and `SYNC_CHECK` desync detection | Passed |
| Rewind Ring Buffer | Contiguous allocation (`120 × slot_size`), wraparound at 180 frames (`count == 120`), deterministic rewind to frame 90 and re-simulation to 180, safe failure on empty buffer | Passed |
| Reverse Engineering & Cheats | Default OFF (`hash=0`), `$2000`/duplicate/syntax rejection, reversible RAM freeze (`0x12 -> 0x99 -> 0x12`), **Infinite Missiles** (`$BD=70`), **Invulnerability** (`$D9F0` + canyon `$E14C`), **Infinite Lives** (`$E1F1`), **Stage Select** (`$DD12`), `.sbs`/`.sbr` mismatch rejection, exact stock parity after disabling | Passed |
| SDL3 Smokes & Mesen 2.2.1 Fidelity | `skyburner_sdl3_smoke`, `skyburner_sdl3_overlay_smoke`, `skyburner_sdl3_startup_smoke`, `skyburner_sdl3_extended_smoke` (`2-Jet` + `21:9` + `4K`), `skyburner_sdl3_wide219_smoke` (`560×240` full playfield), and `skyburner_mesen_fidelity` (5 scenarios: **0 final byte diffs** in RAM/OAM/CIRAM/Palette, **0 final pixel diffs** in `fb.bin`, `100%` post-init framebuffer and 5-channel APU register parity) | Passed |
