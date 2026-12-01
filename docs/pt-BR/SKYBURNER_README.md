# SkyBurner (After Burner NES)

> **Language / Idioma:** [English (en-US, Primary)](../../SkyBurner/README.md) | **Português (pt-BR, Secundário)**

Recompilação estática de **After Burner (Japan) (En)** (Mapper 68 / Sunsoft-4) construída com **NESRecomp v0.5.0** (*cycle-accurate* multi-banco via `skyburner_seeds.txt`) e plataforma **SDL3 3.4.20** (vídeo 256×240, áudio 2A03 48 kHz, controles teclado/gamepad, save states transacionais, replays determinísticos e núcleo de rollback netplay).

## Estrutura (`SkyBurner/`)

- `src/recomp/` — configuração (`game.toml` com 6 sites de hook em Banco 7), seeds capturados (`skyburner_seeds.txt` — `6.630` seeds em 14 bancos de 4 KiB), integração de hooks (`game.c`) e código C gerado (`generated/` — 15 arquivos de banco, `11.621` instruções compiladas).
- `src/core/cpu/` — núcleo 6502, interpretador *cycle-accurate*, gerenciador de hooks e trace por ciclo.
- `src/core/ppu/` — renderizador NTSC 256×240 ARGB8888 (mais renderização auxiliar em `560×240` sem recorte esquerdo para `21:9`), Sprite 0 Hit, mirror de paleta `$3F10/$14/$18/$1C` e nametables em CHR-ROM.
- `src/core/apu/` — síntese dos 5 canais da 2A03 (Pulse 1/2, Triangle, Noise, DMC) a 48 kHz.
- `src/core/cartridge/` — validação SHA-256/CRC32 da ROM, mapper Sunsoft-4, input canônico, remapeamento persistente (`input_config`), preferências persistentes Pure/Extended (`host_config`, padrão `21:9` + `wide_static_camera=true` no Enhanced), máquina de estados do menu (`menu_state`), cheats/mods de *After Burner* (`cheats`), campo completo `21:9` com câmera parada `[EXT]` (`wide_playfield`), co-op `[EXT]` de 2 caças (`coop`), save states (`"SBST"` v4 + inspeção e miniatura `64×60`), *rewind* em ring buffer (`rewind`), replays (`"SBRP"` v2) e núcleo determinístico de rollback netplay (`netplay`, protocolo `"SBNP"` v1).
- `src/platform/sdl3/` — janela HiDPI com `Auto` adaptativo (`1680×720` em `21:9` escala 3) e presets `1080p`/`1440p`/`4K`/`21:9`/`32:9` (`window.c`), render (`video.c` com `1:1` Pure, campo completo `560×240` em `21:9` e `[ENH]` `4:3`/`16:9`/`21:9`/`32:9` + *scanlines*), menu visual in-game (`overlay.c` com modal inicial Pure vs. Enhanced, selos `[PURE]`/`[ENHANCED]`, 4 abas, painéis táticos laterais e miniaturas), áudio (`audio.c`), input (`input.c`) e loop principal (`main.c` com `--pure`/`--enhanced`/`--extended`, `--wide-static-camera`/`--no-wide-static-camera`, `--startup-smoke`, `skyburner_settings.cfg` opcional e `--netplay-selftest`).
- `external/SDL/` — SDK oficial **SDL3 3.4.20** para MinGW-w64.
- `scripts/` — regeneração (`regen_recomp.ps1`), colheita multi-estágio de seeds (`harvest_seeds.py`) e validação cruzada de RAM, OAM, CIRAM, Paleta, Framebuffer `256×240` e registradores dos 5 canais da APU em 5 cenários contra o `Mesen 2.2.1` (`mesen_dump.lua`, `compare_mesen.py`).
- `tests/` — suíte de regressão determinística e fidelidade via CTest (`skyburner_core_suite`, `skyburner_sdl3_smoke`, `skyburner_sdl3_overlay_smoke`, `skyburner_sdl3_startup_smoke`, `skyburner_sdl3_extended_smoke`, `skyburner_sdl3_wide219_smoke`, `skyburner_mesen_fidelity`).

## Build e Execução

```powershell
cmake -S .\SkyBurner -B .\SkyBurner\build -DCMAKE_BUILD_TYPE=Release
cmake --build .\SkyBurner\build --parallel
ctest --test-dir .\SkyBurner\build --output-on-failure -V
```

Executar o jogo com janela e áudio SDL3:
```powershell
.\SkyBurner\build\skyburner.exe --rom ".\rom\After Burner (Japan) (En).nes"
```

Executar gravação/verificação de replay ou save state em modo headless:
```powershell
.\SkyBurner\build\skyburner.exe --rom ".\rom\After Burner (Japan) (En).nes" --headless --frames 180 --record-replay run.sbr --save-state slot0.sbs
.\SkyBurner\build\skyburner.exe --rom ".\rom\After Burner (Japan) (En).nes" --headless --play-replay run.sbr
```

## Controles Padrão e Atalhos

- **D-Pad / Analógico Esquerdo (zona morta radial) / Setas / WASD**: movimento do caça P1 (fallback P2 `[EXT]`: `Keypad 8/5/4/6` ou `T/G/F/H`)
- **NES `A` (Vulcan)**: `X` / `J` / botão `Circle` ou `R1` (P2 `[EXT]`: `Keypad 1` / `R`)
- **NES `B` (Mísseis)**: `Z` / `K` / botões `Cross` ou `Square` (P2 `[EXT]`: `Keypad 2` / `Y`)
- **NES `Start`**: `Enter` / `Space` / botão `Options` (P2 `[EXT]`: `Keypad Enter` / `U`)
- **NES `Select` (Pausa no jogo)**: `Right Shift` / `Tab` / botão `Share/Create` (P2 `[EXT]`: `Keypad 0` / `O`)
- **Rewind (segurar)**: `Backspace` / gatilho **`L2`** (layout PlayStation)
- **Overlay Inicial de Modo (`PURE (ORIGINAL)` vs. `ENHANCED`)**: Ao abrir o host SDL3 interativamente, um modal pergunta se deseja jogar em **Pure** (desliga todas as opções extras e bloqueia qualquer acesso a menus e atalhos extras para jogar exatamente como no console original `256×240`) ou **Enhanced** (seleção padrão — abre o jogo no campo completo `21:9` com câmera parada em `560×240`, além de Co-op 2 caças, cheats, rewind, save slots e o overlay `F1` / `L1 + R1`).
- **Menu Visual In-Game (Overlay SDL3 — `F1` ou `L1 + R1`, Somente Modo Enhanced)**:
  - Navegação com `D-Pad` / Setas / `WASD`, confirmar com `Cross` / `Enter` / `Z`, voltar/fechar com `Circle` / `Backspace` / `Esc`, trocar abas com `L1` / `R1` ou `PgUp` / `PgDn` / `Tab`.
  - **4 Abas**: `GAME` (Retomar, **Modo: `Pure` / `Enhanced`**, Reset, **`Slot 0..3`** com miniatura `64×60` ao vivo e status `READY`/`MISMATCH`, Pausa, Replay), `MODS` (**`[ENH]` 2-Jet Co-op**, **`[ENH]` Co-op Lives `Shared`/`Indep`**, Invulnerabilidade, Vidas/Mísseis Infinitos, Estágio `1..24`, Telemetria ao vivo), `CTRL` (remapeamento visual por ação PlayStation <-> teclado, presets `default`/`arcade_triggers`, zona morta `0.05..0.85`, SOCD) e `DISP` (Integer Scale, `[ENH]` Aspect `1:1`/`4:3`/`16:9`/`21:9`/`32:9`, `[ENH]` Resolution `Auto`/`1080p`/`1440p`/`4K`/`21:9`/`32:9`, **`[ENH]` `21:9 StaticCam`**, `[ENH]` Wide Wings, *scanlines* `OFF`/`Light`/`Medium`, tela cheia, mudo, Mini HUD e `Reset Display Defaults`, persistidos opcionalmente em `skyburner_settings.cfg`).
- **Atalhos Diretos SDL3 (menu fechado, Modo Enhanced; Pure bloqueia extras mantendo `F5`/`F11`/`M`/`Esc`)**: `F1` abrir menu | `F2` escala inteira/letterbox | `F3` hooks de telemetria | `F4` invulnerabilidade | `F5` reset | `F6` salvar slot ativo (`.sbs`) | `F7` gravar/salvar replay (`.sbr`) | `F8` vidas infinitas | `F9` carregar slot ativo | `F10` mísseis infinitos | `[` / `]` selecionar estágio inicial (`1..24`) | `F11` tela cheia | `F12` restaurar controles padrão | `P` pausa | `M` mudo | `Esc` sair
- **Opções CLI extras**: `--pure`, `--enhanced`, `--extended`, `--wide-static-camera`, `--no-wide-static-camera`, `--startup-smoke`, `--coop-2jets`, `--coop-lives <shared|independent>`, `--aspect <1:1|4:3|16:9|21:9|32:9>`, `--aspect-4-3`, `--resolution <auto|1080p|1440p|4k|21:9-1080p|21:9-1440p|32:9-1080p|32:9-1440p>`, `--no-wide-wings`, `--integer-scale`, `--scanlines <off|light|medium>`, `--hud-overlay`, `--settings-config <cfg>`, `--no-settings`, `--netplay-selftest` (com `--headless`), `--print-controls`, `--controls-config <cfg>`, `--input-preset <default|arcade_triggers>`, `--rewind-capacity <N>`, `--rewind-stride <K>`, `--no-rewind`, `--cheat-lives`, `--cheat-missiles`, `--cheat-invuln`, `--start-stage <1..24>`, `--cheat-ram <ADDR:VAL[:CMP]>`, `--cheats-file <cfg>` (consulte [`docs/pt-BR/MAPA_RAM_E_MODS.md`](./MAPA_RAM_E_MODS.md)).
