# AGENTS.md — SkyBurner (After Burner NES Recomp)

> **Language / Idioma:** [English (en-US, Primary)](../../AGENTS.md) | **Português (pt-BR, Secundário)**

Este repositório contém a recompilação estática de **After Burner (NES / Famicom)** usando o **NESRecomp v0.5.0** (backend *cycle-accurate*) e a plataforma **SDL3 3.4.20** em [`SkyBurner/`](./SKYBURNER_README.md), além das skills de apoio em [`.agents/skills/`](../../.agents/skills/).

> **Regra das skills**: Antes de planejar ou modificar código, consulte as skills relevantes em `.agents/skills/` (ex.: `nes-reverse-engineering`, `nes-testing-validation`, `nes-controller-system`, `nes-save-replay-system`, `nes-mod-framework`, `nes-rollback-netplay`). Se já existir conteúdo no `AGENTS.md`, não o sobrescreva destrutivamente; apenas estenda.

---

## Alvo do Projeto e Identidade da ROM

- **Projeto**: `SkyBurner/` (`output_prefix = "skyburner"`, `console = "famicom"`, `cycle_accurate = true`, `cycle_seed_file = "skyburner_seeds.txt"`)
- **ROM primária verificada** (`NESRecomp.bat` e `SkyBurner/src/recomp/game.toml`):
  - Arquivo: `rom/After Burner (Japan) (En).nes`
  - Formato: NES 2.0 (393.232 bytes = 16 B cabeçalho + 128 KiB PRG [8×16 KiB] + 256 KiB CHR [32×8 KiB])
  - Mapper: **68 (Sunsoft-4)**, submapper 0, espelhamento horizontal inicial, sem bateria, sem trainer
  - SHA-256: `39ebf799007a0aee2c73c664026c711dc7f78c17f108962b9aef834dd69e0f50`
  - CRC32: arquivo `a4ac4a21` | corpo `f2ce3641` | PRG `88f202f0` | CHR `a75cb06d`
  - Vetores (banco fixo `$C000-$FFFF`): `NMI=$E4B7`, `RESET=$DABB`, `IRQ=$DABB`
- **Revisão presente na pasta `rom/` NÃO compatível com este build**:
  - `rom/After Burner (USA) (Unl).nes` — SHA-256 `2924c8f70fa982d4027f7914096ef3a5584ef37c67ab1f8136afad216c2750b2`, vetores `NMI=$E596`, `RESET=$DB25`, `IRQ=$DB25`, com 75.157 bytes diferentes em PRG. Nunca declare compatibilidade nem compartilhe endereços/hooks entre as duas revisões.

---

## Estrutura de Diretórios (`SkyBurner/`)

- `SkyBurner/src/recomp/` — `game.c/.h`, `game.toml`, `skyburner_seeds.txt` (`6.630` seeds em 14 bancos de 4 KiB), `framework/include/` e `generated/skyburner_cyc*.c` (15 arquivos de banco compilados, `11.621` instruções)
- `SkyBurner/src/core/cpu/` — núcleo 6502, `cpu6502_interp.c`, runtime de hooks e trace por ciclo
- `SkyBurner/src/core/ppu/` — renderizador NTSC 256×240 (`ppu.c/.h` + captura ampla opcional `560×240`), Sprite 0 Hit e nametables CHR-ROM
- `SkyBurner/src/core/apu/` — síntese 2A03 5 canais a 48 kHz (`apu.c/.h`)
- `SkyBurner/src/core/cartridge/` — `rom_identity`, `mapper_sunsoft4`, `controller_input`, `input_config`, `host_config`, `menu_state`, `machine`, `cheats`, `coop` (co-op `[EXT]` de 2 caças), `wide_playfield` (campo completo `[EXT]` `21:9` câmera parada `560×240`), `savestate` (`"SBST"` v4 + inspeção/miniatura `64×60`), `rewind`, `replay` (`"SBRP"` v2), `netplay` (`"SBNP"` v1)
- `SkyBurner/src/platform/sdl3/` — `window.c` (HiDPI + `Auto` adaptativo + presets `1080p`/`1440p`/`4K`/`21:9`/`32:9`), `video.c` (`1:1` Pure / padrão `21:9` Câmera Parada `560×240` / `[ENH]` `4:3`/`16:9`/`21:9`/`32:9` + asas opcionais + *scanlines*), `overlay.c` (modal inicial `PURE (ORIGINAL)` vs `ENHANCED` + menu `F1`/`L1+R1` com selos `[PURE]`/`[ENHANCED]`, slots `0..3` com miniatura, `Reset Display Defaults`, mini-HUD e painéis táticos laterais), `audio.c`, `input.c` (PlayStation <-> teclado + fallback teclado P2 + zona morta radial + remap visual por ação), `main.c` (`--pure`/`--enhanced`/`--extended`, `--wide-static-camera`/`--no-wide-static-camera`, `--startup-smoke`, `skyburner_controls.cfg`, `skyburner_settings.cfg` opcional e ring buffer de rewind)
- `SkyBurner/external/SDL/` — SDL3 `3.4.20` (MinGW-w64)
- `SkyBurner/scripts/` — `regen_recomp.ps1`, `harvest_seeds.py`, `mesen_dump.lua` e `compare_mesen.py` (validação cruzada de memória, framebuffer e APU em 5 cenários contra `Mesen 2.2.1`)
- `SkyBurner/assets/` — assets opcionais
- `SkyBurner/tests/` — suíte CTest (`skyburner_core_suite`, `skyburner_sdl3_smoke`, `skyburner_sdl3_overlay_smoke`, `skyburner_sdl3_startup_smoke`, `skyburner_sdl3_extended_smoke`, `skyburner_sdl3_wide219_smoke` e `skyburner_mesen_fidelity`)

---

## Comandos de Regeneração, Build e Testes

### 1. Regenerar fontes C e interpretador a partir da ROM (NESRecomp 0.5.0)
```powershell
powershell -ExecutionPolicy Bypass -File .\SkyBurner\scripts\regen_recomp.ps1
```

### 2. Capturar seeds adicionais / varredura completa dos 24 estágios
```powershell
python .\SkyBurner\scripts\harvest_seeds.py
.\SkyBurner\build\skyburner.exe --rom ".\rom\After Burner (Japan) (En).nes" --headless --no-trace --frames 1200 --miss-log ".\SkyBurner\src\recomp\skyburner_seeds.txt"
```

### 3. Compilar o projeto completo (SDL3 + Core + Recomp) e executar CTest
```powershell
cmake -S .\SkyBurner -B .\SkyBurner\build -DCMAKE_BUILD_TYPE=Release
cmake --build .\SkyBurner\build --parallel
ctest --test-dir .\SkyBurner\build --output-on-failure -V
```

### 4. Validação cruzada contra o emulador de referência (Mesen 2.2.1)
```powershell
python .\SkyBurner\scripts\compare_mesen.py --verify
```

### 5. Executar em modo jogável (SDL3), headless determinístico, cheats ou netplay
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

## Regras Obrigatórias do Repositório

1. **Nunca altere as ROMs em `rom/`** e **nunca grave dados da ROM em save states (`.sbs`) ou replays (`.sbr`)**.
2. **Não edite arquivos gerados automaticamente** em `SkyBurner/src/recomp/generated/`, `SkyBurner/src/recomp/CMakeLists.txt` ou `SkyBurner/src/recomp/framework/` — uma nova execução de `nesrecomp build --force` os sobrescreve. Mantenha a integração customizada em `SkyBurner/src/recomp/game.c/.h`, `SkyBurner/src/core/`, `SkyBurner/src/platform/sdl3/`, `SkyBurner/src/recomp/game.toml` e `skyburner_seeds.txt`.
3. **Não invente endereços de memória, seeds ou hooks**. Todo `[[mod_function_hook]]` exige endereço e `bytes` exatos confirmados por disassembly; seeds devem vir de captura real (`--miss-log`).
4. **Preserve o comportamento original por padrão**. Recursos opcionais (hooks, filtros SOCD, melhorias visuais, cheats/mods) devem iniciar desativados e manter paridade exata quando desligados.
5. **Política de idioma**: mantenha código, comentários de código, identificadores, strings de CLI/testes e a documentação principal em **inglês (`en-US`)**; mantenha a documentação secundária espelhada em **português brasileiro (`pt-BR`)** em `docs/pt-BR/`. Ao tratar de controles, utilize sempre o layout PlayStation (`Cross`, `Square`, `Triangle`, `Circle`, `L1`, `R1`, `L2`, `R2`, `L3`, `R3`, `D-Pad`, `Options`, `Share/Create`).
