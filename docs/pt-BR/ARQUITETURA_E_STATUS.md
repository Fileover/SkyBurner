# Arquitetura e Status do Projeto — SkyBurner (`SkyBurner/`)

> **Language / Idioma:** [English (en-US, Primary)](../ARCHITECTURE_AND_STATUS.md) | **Português (pt-BR, Secundário)**

Documentação técnica da arquitetura modular em `SkyBurner/`, cobertura nativa multi-banco via `skyburner_seeds.txt`, sistema de save states transacionais, replays determinísticos, integração com **SDL3 3.4.20**, validação cruzada contra o **Mesen 2.2.1**, núcleo de rollback netplay e limitações conhecidas.

---

## 1. Estrutura do Projeto (`SkyBurner/`)

```
SkyBurner/
├── src/
│   ├── recomp/
│   │   ├── game.c / game.h          # Registro/telemetria dos hooks de After Burner
│   │   ├── game.toml                # Config NESRecomp (cycle_accurate = true, cycle_seed_file, 6 hooks)
│   │   ├── skyburner_seeds.txt      # 6.630 seeds reais capturados via harvest_seeds.py (4k:<bank4>:<pc>)
│   │   ├── framework/include/       # Headers do runtime gerados pelo NESRecomp 0.5.0
│   │   └── generated/               # skyburner_cyc*.c (15 bancos de 4 KiB, 11.621 instruções)
│   ├── core/
│   │   ├── cpu/                     # cpu6502_core.c, cpu6502_interp.c, cyc_hooks_rt.c/.h, cyc_trace_rt.c
│   │   ├── ppu/                     # ppu.c/.h (framebuffer 256×240 + captura ampla 560×240 opcional, Sprite 0 Hit, CHR-ROM NT, mirror $3F10/$14/$18/$1C)
│   │   ├── apu/                     # apu.c/.h (2A03 5 canais + mixer não-linear + 48 kHz F32)
│   │   └── cartridge/               # rom_identity, mapper_sunsoft4, controller_input, input_config, host_config, menu_state, machine, cheats, coop, wide_playfield, savestate, rewind, replay, netplay
│   └── platform/sdl3/
│       ├── platform_sdl3.h          # Contratos da camada SDL3
│       ├── window.c                 # Janela HiDPI redimensionável, Auto 21:9 (1680×720) e presets 1080p/1440p/4K/21:9/32:9, fullscreen (F11), status + HUD no título
│       ├── video.c                  # Renderer SDL3, 256×240 Pure, 560×240 Câmera Parada 21:9 em tela útil, composição 2-Jet e Extended 4:3/16:9/21:9/32:9 + scanlines
│       ├── overlay.c/.h             # Modal inicial Pure/Enhanced + overlay in-game (F1 / L1+R1), selos [PURE]/[ENHANCED], 4 abas, miniaturas 64×60, painéis táticos e Mini HUD
│       ├── audio.c                  # SDL3 AudioStream F32 48 kHz, controle de fila, clear (rewind) e mute (M)
│       ├── input.c                  # Teclado (P1 + P2) + até 4 gamepads SDL3 (PlayStation <-> teclado, zona morta, bloqueio Pure/startup + bind visual)
│       └── main.c                   # App jogável (~60.0988 Hz), `--pure`/`--enhanced`/`--extended`, `--wide-static-camera`, `--startup-smoke`, `--headless`, `--sdl-check`, `--menu-smoke`, `--netplay-selftest`, `skyburner_settings.cfg`
├── assets/
├── external/SDL/                    # SDK oficial SDL3 3.4.20 para MinGW-w64
├── scripts/
│   ├── regen_recomp.ps1             # Regeneração limpa do NESRecomp + interpretador
│   ├── harvest_seeds.py             # Colheita multi-estágio (demo, game over, fases 1..24 e final)
│   ├── mesen_dump.lua               # Script headless (--testRunner --enableStdout) para Mesen 2.2.1 (memória + framebuffer + APU)
│   └── compare_mesen.py             # Comparador automático SkyBurner × Mesen 2.2.1 em 5 cenários (`--verify` / `--strict`)
├── tests/test_skyburner.c           # Suíte CTest determinística
├── CMakeLists.txt
└── README.md
```

---

## 2. Recompilação Multi-Banco com `skyburner_seeds.txt`

Com a varredura automatizada em [`harvest_seeds.py`](../../SkyBurner/scripts/harvest_seeds.py) cobrindo rotas ociosas/attract (`2.600` frames), partida completa até Game Over (`3.500` frames), todos os 24 estágios (`1.200` frames cada, com invulnerabilidade em colisões comuns e de cânion `$E14C` + mísseis infinitos) e o encerramento/créditos (Estágio 25, `$E401`), `skyburner_seeds.txt` passou para **`6.630` seeds únicas** em 14 bancos de 4 KiB (`0, 1, 3, 4, 8, 10, 11, 14, 18, 19, 1a, 1c, 1d, 1e`):

| Métrica | Sem seeds (`game.toml` bare) | Fase 1 (`3.300` seeds) | Atual (`6.630` seeds, todos os 24 estágios) |
| :--- | :--- | :--- | :--- |
| Instruções C compiladas | `2.655` (4 bancos fixos) | `7.871` (`12` arquivos) | **`11.621`** (`15` arquivos de banco; apenas `2` cruzando limite de banco) |
| `interp_steps` (Estágio 4 Refuel, 1.200f) | — | `86.822` (`316` misses) | **`1.013`** (-98,83%; `1` miss de fronteira) |
| `interp_steps` (Estágio 6 Especial, 1.200f) | — | `224.497` (`539` misses) | **`999`** (-99,55%; `0` misses) |
| `interp_steps` (Estágio 9 Cânion, 1.200f) | — | `1.055.296` (`979` misses) | **`1.134`** (-99,89%; `1` miss de fronteira) |
| `interp_steps` (Estágio 18 Cânion 2, 1.200f) | — | `962.780` (`1.036` misses) | **`1.088`** (-99,89%; `1` miss de fronteira) |
| `interp_steps` (Estágio 24 -> Final, 2.200f) | — | `571.302` (`669` misses) | **`1.842`** (-99,68%; `0` misses) |
| `interp_steps` (Attract/Demo, 2.600f) | — | `274.644` (`601` misses) | **`2.121`** (-99,23%; `0` misses) |
| `cyc_trace_hash` (180 frames stock) | `0x1532E946F441C85C` | `0x1532E946F441C85C` | **`0x1532E946F441C85C`** *(idêntico)* |
| `cyc_mem_hash` (180 frames stock)* | `0x5234438277E8677B` | `0x5F871E66F745FE3F` | **`0x5F871E66F745FE3F`** *(idêntico)* |
| `fb_crc32` (180 frames stock) | `0x7DD215DB` | `0x7DD215DB` | **`0x7DD215DB`** *(idêntico)* |
| `state_digest` (180 frames stock)* | `0x464731A4032D58C1` | `0x7BB9121747BBBD2D` | **`0x7BB9121747BBBD2D`** *(idêntico)* |

> *Nota*: As 2 instruções restantes no interpretador cruzam fronteira de banco de 4 KiB (`pc & 0x0FFF == 0x0FFF`), sendo intencionalmente mantidas fora do código compilado pelo *NESRecomp*; por isso os hashes stock permanecem 100% bit a bit idênticos.

---

## 3. Save States (`.sbs`), Rewind, Replays (`.sbr`), Preferências e Netplay

- **Save State (`"SBST"` v4 — [`savestate.h`](../../SkyBurner/src/core/cartridge/savestate.h), [`savestate.c`](../../SkyBurner/src/core/cartridge/savestate.c))**:
  - Serializa todo o estado que afeta a simulação futura sem incluir bytes da ROM, incluindo `SkyburnerCoopState` e `SkyburnerWidePlayfieldState`.
  - **Carregamento transacional**: valida tamanho, magic, versão (`4`), CRC32 do payload, SHA-256/CRC32 da ROM, hashes de recompilação (`cyc_native_prg_hash` / `cyc_native_cart_hash`), política `socd_neutral` e `cheats_config_hash()` (que mistura `coop_config_hash()` e `wide_playfield_config_hash()` quando ativos) antes de modificar a máquina ativa.
  - **Multi-slot + Inspeção (`Slot 0..3`)**: `savestate_inspect_file()` extrai metadados e gera miniatura **`64×60` ARGB8888** diretamente do `ppu.framebuffer` salvo — **sem gravar bytes da ROM**.
  - Atalhos diretos SDL3: `F6` salva o slot selecionado e `F9` carrega o slot selecionado (`skyburner_slot0..3.sbs`), além da aba `GAME` no menu `F1`/`L1+R1`. CLI: `--save-state` / `--load-state`.
- **Rewind em Memória ([`rewind.h`](../../SkyBurner/src/core/cartridge/rewind.h), [`rewind.c`](../../SkyBurner/src/core/cartridge/rewind.c))**:
  - Ring buffer contíguo reutilizando snapshots `"SBST"` v4 (padrão SDL3: `300` slots, `stride = 2`), com atalho segurado `Backspace` / `L2` e bloqueio automático durante gravação de replay.
- **Replay Determinístico (`"SBRP"` v2 — [`replay.h`](../../SkyBurner/src/core/cartridge/replay.h), [`replay.c`](../../SkyBurner/src/core/cartridge/replay.c))**:
  - Grava `(p1, p2)` indexados por frame + checkpoints periódicos (`frame`, `state_digest`, `fb_crc32`), validando identidade de ROM/build/SOCD/`cheats_hash` e CRC32 do payload.
  - Atalho SDL3: `F7` inicia/finaliza gravação em `skyburner_replay.sbr`. CLI: `--record-replay` / `--play-replay`.
- **Seletor Inicial Pure vs. Enhanced, Campo `21:9` Câmera Parada, 2 Caças Co-op e Suporte 4K / Ultrawide**:
  - **Modal Inicial e Bloqueio Pure**: Ao abrir o aplicativo interativo, o overlay exibe **PURE (ORIGINAL)** (desliga todas as opções, libera o buffer de rewind e bloqueia `F1`/`L1+R1` e atalhos extras para jogar como no console original com paridade `0x7DD215DB` / `0x7BB9121747BBBD2D`) e **ENHANCED** (cursor padrão — inicia em campo `21:9` com câmera parada em `560×240` e libera recursos `[ENH]`, slots, rewind e menu `F1`/`L1+R1`). As flags `--pure` e `--enhanced` (alias `--extended`) iniciam diretamente.
  - **Campo de Jogo Completo `21:9` com Câmera Parada `[EXT]` ([`wide_playfield.h`](../../SkyBurner/src/core/cartridge/wide_playfield.h), [`wide_playfield.c`](../../SkyBurner/src/core/cartridge/wide_playfield.c))**: Remove o recorte esquerdo de 8px na renderização ampla (`render_wide_scanline` em `ppu.c`) preenchendo `560×240` contínuos, trava rolagem/scroll da câmera (`$D0=0`, `$E8=$DF=$FC=$68`, `$FD=0`) via hook `0xD9F0` durante combate (`$DDB1`), distribui ondas `$0400+` em `[-112..368]` e simula voo em 16 bits (`[-120..376]`), mira/lock-on, canhões Vulcan, mísseis teleguiados, colisão no Banco 0 (`$92D8`) e composição direta dos metasprites (Bancos 0/6/7) por todos os `560` pixels úteis (preservando decolagem, reabastecimento, pista e cânion `512px`).
  - **Co-op de 2 Caças `[EXT]` ([`coop.h`](../../SkyBurner/src/core/cartridge/coop.h), [`coop.c`](../../SkyBurner/src/core/cartridge/coop.c))**: caça Wingman P2 independente lido determinísticamente de `$4017` / teclado P2, disparando canhões Vulcan e mísseis teleguiados contra os slots reais `$0400+` e renderizando sprites F-14 autênticos do Banco 7 (`$CF86`) + CHR-ROM em paleta Wingman Azul/Ciano tanto em `256×240` quanto em `560×240` (vidas `Shared`/`Independent`).
  - **Apresentação Estendida 4K, `21:9` e `32:9` (`window.c`, `video.c`, `overlay.c`)**: presets HiDPI (`Auto` = `1680×720` em `21:9` escala 3, `1080p`, `1440p`, `4K UHD 3840×2160`, `21:9 2560×1080 / 3440×1440`, `32:9 3840×1080 / 5120×1440`) e proporções lógicas (`1:1`, `4:3`, `16:9`, `21:9`, `32:9`).
  - **Preferências Persistentes (`host_config`)**: salva/carrega opcionalmente (`skyburner_settings.cfg`) `extended_mode`, `coop_2jets`, `coop_lives`, `integer_scale`, `aspect_mode` (padrão `21:9`), `resolution`, `ultrawide_wings` (padrão `false`), `wide_static_camera` (padrão `true`), `scanlines`, `hud_banner`, `audio_muted`, `fullscreen` e `window_scale`, com botão `Reset Display Defaults` na aba `DISP`.
- **Núcleo Determinístico de Rollback Netplay ([`netplay.h`](../../SkyBurner/src/core/cartridge/netplay.h), [`netplay.c`](../../SkyBurner/src/core/cartridge/netplay.c))**:
  - Protocolo binário `"SBNP"` v1 (`HELLO`, `HELLO_ACK`, `INPUT` com redundância de até `8` frames, `SYNC_CHECK` periódico com `state_digest` + `fb_crc32` + `cheats_hash`, e `DISCONNECT`), validado por CRC32 e limites estritos de tamanho.
  - **Handshake estrito antes da partida**: valida versão de protocolo, `recomp_prg_hash` / `recomp_cart_hash`, SHA-256 e CRCs de PRG/CHR da ROM, `cheats_config_hash()`, política `socd_neutral`, `hooks_enabled`, modo de jogo, contagem de jogadores (`2`), assentos sem colisão (`0 != 1`), `input_delay` (`0..8`) e `max_rollback` (`1..16`).
  - **Travas de política online**: enquanto em sessão online (`HANDSHAKE` ou `RUNNING`), bloqueia save states, *rewind* e mutações locais de cheats ou SOCD (`netplay_allows_*`).
  - **Auto-teste virtual de 2 pares (`netplay_run_selftest` / `--headless --netplay-selftest`)**: simula latência assimétrica (`2..5` ticks), *jitter* e perda de pacotes (`~14%`), forçando rollbacks e re-simulações em ambos os pares até convergência bit a bit com a referência offline e validando detecção imediata de desync (`SB_NET_STATE_DESYNCED`) após corrupção injetada.
- **Engenharia Reversa, Cheats/Mods e Remapeamento Persistente**: detalhados em [`docs/pt-BR/MAPA_RAM_E_MODS.md`](./MAPA_RAM_E_MODS.md).

---

## 4. Validação de Fidelidade Cruzada contra Mesen 2.2.1

- **Emulador de referência**: **Mesen 2.2.1** (`2.2.1+20ba206cef5ba207c21203176d02cb9f43dda9fb` em `Mesen/Mesen.exe`), executado em modo headless via `Mesen.exe --testRunner --enableStdout --doNotSaveSettings` sem alterar `Mesen/settings.json` nem qualquer ROM em `rom/`.
- **ROM verificada**: `rom/After Burner (Japan) (En).nes` (SHA-256 `39ebf799007a0aee2c73c664026c711dc7f78c17f108962b9aef834dd69e0f50`, Mapper 68 / Sunsoft-4 confirmado no banco `Mesen/MesenNesDB.txt` pelo corpo CRC `F2CE3641`).
- **Correção de hardware detectada pela comparação cruzada**:
  - Em `SkyBurner/src/core/ppu/ppu.c` (`ppu_bus_write`) e `SkyBurner/src/platform/sdl3/main.c` (`compute_pal_crc32`), os endereços espelhados de paleta universal `$3F10/$3F14/$3F18/$3F1C` agora mantêm os dois índices sincronizados (`pal` e `pal ^ 0x10` quando `(pal & 3) == 0`), eliminando todas as 4 diferenças em `palette.bin`.
- **Métricas verificadas nos 5 cenários (`observe_line=240`, alinhado ao `endFrame` do Mesen na scanline 240 dot 0)**:

| Cenário | OAM / CIRAM | Paleta & Framebuffer 256×240 (frames 7..N) | APU 5 Canais (`Core` / `Full+Sweep` excl. 9–14) | `ZP[$F9]` / RAM | Diff final (`ram`, `oam`, `ciram`, `palette`, `fb.bin`) |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **`idle_180`** (180f, stock) | `180/180` | `174/174` | `180/180` / `174/174` (`174/180`) | `180/180` / `89/180` | **`0` byte diffs e `0` pixel diffs** |
| **`gameplay_480`** (480f, `Options`/`D-Pad`/`Cross`/`Square`) | `480/480` | `474/474` | `480/480` / `474/474` (`474/480`) | `480/480` / `424/480` | **`0` byte diffs e `0` pixel diffs** |
| **`stock_takeoff_and_flight_900`** (900f, decolagem + Estágio 2 + Vulcan/Míssil/Pausa) | `900/900` | `894/894` | `900/900` / `894/894` (`894/900`) | `900/900` / `746/900` | **`0` byte diffs e `0` pixel diffs** |
| **`stage4_refuel_480`** (480f, Estágio 4 Reabastecimento) | `480/480` | `474/474` | `480/480` / `474/474` (`474/480`) | `480/480` / `373/480` | **`0` byte diffs e `0` pixel diffs** |
| **`stage9_canyon_480`** (480f, Estágio 9 Cânion) | `480/480` | `474/474` | `480/480` / `474/474` (`474/480`) | `480/480` / `373/480` | **`0` byte diffs e `0` pixel diffs** |

- **Explicação técnica das diferenças de fase inicial no power-on (sem divergência de jogo)**:
  1. **Paleta e Framebuffer nos frames 1–6**: no power-on, o Mesen pré-carrega `nesPaletteRam` com valores típicos não nulos de RAM quente (`09 01 00 01 ...`), enquanto o SkyBurner zera a paleta no reset. A partir do frame 7, há paridade de **100%** pixel a pixel (`0` diffs em `fb.bin` e `palette.bin`) até o fim dos 5 cenários.
  2. **CRC por frame de RAM interna**: a partir do frame 9, o byte de pilha `RAM[$01F8]` difere pontualmente (`0x86` vs `0x84`) devido à diferença de fase de 2 ciclos no power-on no loop de espera de VBlank `$C484`. Zero-page (`$E0-$E7`, `$F5-$F9`, `$FC-$FF`), OAM, CIRAM e os 2.048 bytes finais de `ram.bin` coincidem **100%** (`0` diffs).
  3. **Sweep de Pulse 1/2 nos frames 9–14**: antes da primeira escrita do jogo em `$4001/$4005` (frame 8, ciclo ~241.060), o divisor interno de sweep do Mesen 2.2.1 (`_sweepDivider` `uint8_t`) sofre *underflow* em power-on (`0 -> 255 -> ... -> 243`) enquanto `apu.c` segue a especificação direta do divisor da 2A03 (`divider = 0`). Isso desloca o passo do primeiro sweep apenas nos frames `9..14`; a partir do frame 15 até o frame 900 há paridade de **100%** em todos os 5 canais da APU nos 5 cenários.

---

## 5. Resultados Verificados e Limitações Conhecidas

- **CTest (`ctest --test-dir .\SkyBurner\build --output-on-failure -V`)**: **`7/7` (`100% tests passed`)**: `skyburner_core_suite` (incl. `test_wide_static_camera_21_9` e `"SBST"` v4), `skyburner_sdl3_smoke`, `skyburner_sdl3_overlay_smoke`, `skyburner_sdl3_startup_smoke`, `skyburner_sdl3_extended_smoke` (`2-Jet` + `21:9` + `4K`), `skyburner_sdl3_wide219_smoke` (`560×240` tela cheia útil `21:9`) e `skyburner_mesen_fidelity`.
- **Integridade das ROMs**: ambas as ROMs em `rom/` mantiveram os SHA-256 originais inalterados (`39EBF799...` e `2924C8F7...`).
- **Pendências transparentes**:
  - A validação contra o `Mesen 2.2.1` ainda não automatiza comparação direta da forma de onda PCM mixada pós-filtro DC.
  - O núcleo de Rollback Netplay (`netplay.h/.c`, `"SBNP"` v1) ainda não possui transporte de rede UDP real (LAN/WAN/matchmaking) conectado ao loop SDL3.
  - Restam `2` instruções que cruzam fronteira de 4 KiB no interpretador por design do `NESRecomp`; gamepad físico real e apresentação em monitor ao vivo dependem de teste interativo manual.
