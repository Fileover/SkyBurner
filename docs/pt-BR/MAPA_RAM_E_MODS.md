# Mapa de RAM, Hooks, Rewind e Controles — SkyBurner (*After Burner NES*)

> **Language / Idioma:** [English (en-US, Primary)](../RAM_MAP_AND_MODS.md) | **Português (pt-BR, Secundário)**

Documentação técnica em **pt-BR** da engenharia reversa da RAM de gameplay de **After Burner (Japan) (En)**, pontos de hook verificados no banco fixo 7, sistema reversível de cheats/mods, buffer circular de *rewind* em memória e remapeamento persistente de controles (**layout PlayStation <-> teclado**).

---

## 1. Identidade da ROM e Incompatibilidade de Revisão

- **ROM compatível (primária verificada)**: `rom/After Burner (Japan) (En).nes`
  - **Mapper**: `68` (Sunsoft-4), `128 KiB` PRG (`8 × 16 KiB`), `256 KiB` CHR (`32 × 8 KiB`), espelhamento horizontal inicial
  - **SHA-256**: `39ebf799007a0aee2c73c664026c711dc7f78c17f108962b9aef834dd69e0f50`
  - **CRC32**: arquivo `0xA4AC4A21` | corpo `0xF2CE3641` | PRG `0x88F202F0` | CHR `0xA75CB06D`
- **Revisão incompatível**: `rom/After Burner (USA) (Unl).nes` (`SHA-256 2924c8f70fa982d4027f7914096ef3a5584ef37c67ab1f8136afad216c2750b2`, `75.157` bytes diferentes na PRG). Todos os mods, hooks de gameplay e cheats de RAM do módulo [`cheats.h`](../../SkyBurner/src/core/cartridge/cheats.h) recusam ativação caso uma ROM não verificada seja carregada.

---

## 2. Mapa de RAM Verificado (*After Burner Japan*)

Endereços confirmados por disassembly 6502 (Bancos `0`, `4`, `6` e `7`) e validados ao vivo no **Mesen 2.2.1** + **SkyBurner**:

| Endereço | Tamanho | Nome Simbólico (`cheats.h`) | Função e Evidência 6502 / Mesen |
| :--- | :--- | :--- | :--- |
| `$009A` | 1 B | `AB_RAM_DEMO_FLAG` | `0x00` em jogo real; `0xFF` em attract/demo (`B7:$E68A`, `B7:$DD14`). |
| `$009F` | 1 B | `AB_RAM_CONTINUE_STAGE` | Último estágio salvo para *Continue* (`0..23`, restaurado em `B7:$DD26`). |
| `$00AA` | 1 B | `AB_RAM_ONEUP_STAGE` | Índice da tabela de pontuação para ganhar `1-UP` (`B6:$9950`). |
| `$00AE` | 1 B | `AB_RAM_PAUSE_HUD_FLAG` | Bit 7 (`0x80`) ligado enquanto a tela de pausa está ativa (`B7:$E573`). |
| `$00AF` / `$00D7` / `$00D8` | 1 B cada | `AB_RAM_SPEED_*` | Níveis de velocidade / divisor de rolagem (`$AF`: `6..7`; `$D7`: `3..7`). |
| `$00B0` | 1 B | `AB_RAM_POSE` *(coop.c)* | Pose de inclinação/arfagem do caça `0..8` (`0`=nivelado, `1`=subindo, `2`=descendo, `+3`=rolagem esquerda, `+6`=direita) e frames de explosão `9..16`. |
| `$00B4` / `$00B5` | 1 B cada | `AB_RAM_PLAYER_X` / `_Y` | **Nota sobre eixos na ROM**: `$00B4` guarda **Y** vertical na tela (`$7C` centro -> byte 0 da OAM), e `$00B5` guarda **X** horizontal na tela (`$80` centro -> byte 3 da OAM; verificado em `B7:$DC81..$DC87` e `B7:$D0DD..$D14D`). |
| `$00BC` | 1 B | `AB_RAM_HIT_STATE` | `0x00` ativo; `0x81`/`0x82`/`0xFF` durante explosão/queda (`B0:$925F`, `B7:$DED2`). |
| `$00BD` | 1 B | `AB_RAM_MISSILES` | Mísseis restantes (`70` / `0x46` no início em `B7:$DCBB`; decrementado em `B0:$8AF2` / `B0:$8C17`). |
| `$00BE` | 1 B | `AB_RAM_LIVES` | Vidas extras restantes (`3` no início em `B7:$DCB3`; decrementado em `B7:$E1F1`). **Manter `1..9`** pois `B6:$8FF4` renderiza 1 dígito na LUT `B6:$8F48,X`. |
| `$00C0` | 1 B | `AB_RAM_STAGE` | Índice do estágio (`0..24` = Estágios `1..25`; `0xFF` antes do `INC $C0` em `B7:$DD12`; `B7:$DD7F` possui tabela de 25 estágios). |
| `$00CC` | 1 B | `AB_RAM_COLLISION_FLAGS` | Bit 6 (`0x40`) desabilita detecção de impacto com inimigos em `B0:$921F` (`LDA $CC; AND #$40`); resetado a cada frame em `B7:$DDD9`. |
| `$00D0` | 1 B | `AB_RAM_ANGLE_STATE` | Estado de inclinação/rolagem da aeronave (`0..15`, `B7:$C86D`). |
| `$00D5` | 1 B | `AB_RAM_DIFFICULTY` | Dificuldade configurada (`0..3`, `B7:$DBC6`). |
| `$00E7` | 1 B | `AB_RAM_PRG_BANK` | Sombra do banco PRG ativo em `$8000-$BFFF` (`4`=título, `6`=lógica de HUD/fase). |
| `$00F5` / `$00F7` | 1 B cada | `AB_RAM_CONTROLLER_*` | Controle P1 lido em `B7:$C4A4` e trocado em `B7:$C4FC`: após troca, bit 7 (`0x80`) é `B` (Mísseis — `Cross`/`Square`), bit 6 (`0x40`) é `A` (Vulcan — `Circle`/`R1`), bit 5 (`0x20`) é `Select` (Pausa — `Share/Create`). |
| `$0400..$04BF` | 6 × 32 B | `AB_ENEMY_BASE` (`coop.c`) | 6 slots ativos de inimigos (`slot 0..5`, stride `0x20`): `+0x00` flags (bit 7 = ativo, bits `0x18` = explodindo, **bit 2 `0x04` = gatilho de explosão tratado em `B2:$8029`**), `+0x0D` profundidade (`0x30..0x4F`), `+0x1A/+0x1B` Y na tela, `+0x1C/+0x1D` X na tela. |
| `$04C0..$04DD` | 30 B | `AB_BOSS_PROJ_BASE` | Projétil inimigo/chefe verificado em `B0:$91F5`: `$04C0` bit 7 ativo, `$04CD` profundidade `0x81..0x87`, `$04DA/$04DB` Y, `$04DC/$04DD` X. |
| `$0607` | 1 B | `AB_RAM_AUTOPILOT` | Bit 7 (`0x80`) ativo durante sequências de piloto automático (decolagem, reabastecimento e saída de fase; `B7:$D162`, `B7:$D1F6`). |
| `$061B` / `$061C` | 1 B cada | `AB_RAM_HUD_TIMER` / `_OLD_CHRBANK` | Contador de exibição do banner/HUD de pausa/fase (alterna `$E1=$33` em `B6:$8DE0`, **não** congelar para invulnerabilidade). |
| `$0650..$0657` | 8 B | `AB_RAM_HUD_SCORE_DIGITS` | 8 dígitos decimais da pontuação para sprites de HUD (`B6:$9795`). |
| `$0658..$065B` | 4 B | `AB_RAM_SCORE_B0` | Pontuação binária *little-endian* de 32 bits (`uint32_t`, `B6:$96EF`). |
| `$0663..$0665` | 3 B | `AB_RAM_HUD_MISS_DIGITS` | 3 dígitos decimais de mísseis exibidos no HUD (`B6:$9879`). |
| `$066F` | 1 B | `AB_RAM_STAGE_KILLS` | Contagem/cota de alvos no estágio atual (`B6:$9728`). |

---

## 3. Pontos de Hook Verificados e Cheats/Mods Opcionais

Todos os hooks em [`game.toml`](../../SkyBurner/src/recomp/game.toml) operam em modo pré-instrução (**retornam `0`** para executar a instrução original após a intervenção) e permanecem **desligados por padrão** (`cyc_hooks_armed == 0`, `cheats_config_hash() == 0`):

| ID do Hook (`game.toml`) | Endereço (Banco 7) | Bytes Originais | CRC32 (`skyburner_cyc.c`) | Função quando ativado |
| :--- | :--- | :--- | :--- | :--- |
| `skyburner.nmi.frame_sync` | `0xE4B7` | `48 86 EE 84 EF A9 00 8D` | `0xD7087D45` | Telemetria passiva de NMI (`F3` / `--enable-hooks`). |
| `skyburner.input.poll_controllers` | `0xC4D3` | `20 A4 C4 20 C6 C4 A4 F5` | `0xA634C9DC` | Telemetria passiva da rotina de leitura de controle (`F3`). |
| `skyburner.gameplay.enemy_collision` | `0xD9F0` | `A9 00 85 E7 8D 00 F0 8D` | `0x9C2FCDAC` | **Invulnerabilidade (`F4` / `--cheat-invuln`)**: liga `$00CC \|= 0x40` em jogo real antes da checagem de colisão em `B0:$921F`. |
| `skyburner.gameplay.stage_init` | `0xDD12` | `E6 C0 A5 9A 30 27 A5 C0` | `0xBBDAF130` | **Seleção de Estágio (`[` / `]` / `--start-stage 1..24`)**: quando `$9A == 0` e `$C0 == 0xFF`, define `$C0 = start_stage - 2` imediatamente antes de `INC $C0`. |
| `skyburner.gameplay.life_lost` | `0xE1F1` | `C6 BE A5 C0 C9 08 F0 06` | `0xF1EC791E` | **Vidas Infinitas (`F8` / `--cheat-lives`)**: quando `$9A == 0`, ajusta `$BE = clamp($BE, 1, 9) + 1` imediatamente antes de `DEC $BE`. |
| `skyburner.gameplay.canyon_collision` | `0xE14C` | `A5 BC 10 03 4C CF E1 A5` | `0x8EC4C82C` | **Invulnerabilidade em Cânion (`F4` / `--cheat-invuln`)**: limpa o bit 7 de `$00BC` (`$00BC &= 0x7F`) em fases especiais de cânion (`$E074`, ex.: Estágios `9` e `18`) antes de `B7:$E14C: LDA $BC; BPL $E153`. |

- **Mísseis Infinitos (`F10` / `--cheat-missiles`)**: aplicado em `cheats_apply_frame()` ao final do frame quando `active_gameplay` (`$9A == 0`, `$E7 == 6`, `$BE > 0`, `$C0 < 0x18`), capturando o valor pré-congelamento e mantendo `$00BD = 70` (ao desligar, restaura o valor salvo caso `$00BD == 70`).
- **Códigos de RAM Reversíveis (`--cheat-ram ADDR:VAL[:CMP]` / `--cheats-file`)**: aceitam apenas endereços internos `$0000-$07FF`, rejeitam duplicatas e sintaxe inválida, salvam `original_value` na primeira gravação e restauram o valor original quando desativados.
- **Modo Co-op Simultâneo de 2 Caças `[EXT]` ([`coop.h`](../../SkyBurner/src/core/cartridge/coop.h), [`coop.c`](../../SkyBurner/src/core/cartridge/coop.c))**:
  - Restrito ao **Modo Extended** e `verified_japan_rev`. Desligado por padrão (`Pure` preserva `0x7DD215DB` / `0x7BB9121747BBBD2D`).
  - Lê diretamente tabelas verificadas do Banco 7 da ROM (`B7:$CF86` 17 metasprites, `B7:$D276/$D287` offsets centrais, `B7:$D150/$D159` mira, tiles 8×16 em CHR-ROM) para compor o F-14 Wingman Azul/Ciano do P2 sem causar flicker de 8 sprites ou corromper OAM/Sprite 0.
  - Interage com os slots reais `$0400+` (dispara explosões em `B2:$8029` via bit 2 `0x04` e soma ao score compartilhado `$0658..$065B`), suportando vidas `Shared`/`Independent` e respeitando pausa (`$00AE`), piloto automático (`$0607`), swap CHR do HUD (`$061B`), save states (`"SBST"` v3), *rewind* e `cheats_config_hash()`.
- **Compatibilidade com Save States, Replays e Netplay**:
  - Save states (`"SBST"` v4) e replays (`"SBRP"` v2) gravam `cheats_hash = cheats_config_hash()` (incorporando Co-op e `21:9` Static Camera quando ativos) e recusam carregamento/reprodução quando a configuração de cheats/mods diverge da sessão atual.
  - **Rollback Netplay ([`netplay.h`](../../SkyBurner/src/core/cartridge/netplay.h) / [`netplay.c`](../../SkyBurner/src/core/cartridge/netplay.c))**: sessões online (`"SBNP"` v1) exigem igualdade exata de `cheats_config_hash()` (e de ROM, hashes de recompilação, `socd_neutral` e `hooks_enabled`) no handshake inicial antes da partida, além de bloquear mutações de cheats, SOCD, save states e *rewind* enquanto online.

---

## 4. Sistema de Rewind em Memória ([`rewind.h`](../../SkyBurner/src/core/cartridge/rewind.h) / [`rewind.c`](../../SkyBurner/src/core/cartridge/rewind.c))

- **Arquitetura**: *ring buffer* contíguo alocado uma única vez (`capacity * savestate_serialized_size()`), usando snapshots `"SBST"` v4.
  - Configuração padrão SDL3: **`300` slots com `stride = 2`** (~**9,98 segundos** de histórico a `60,0988 Hz`). Configurável via `--rewind-capacity N`, `--rewind-stride K` ou `--no-rewind`.
- **Segurança no SDL3**:
  - Segurar `Backspace` (teclado) ou **`L2`** (controle PlayStation) restaura o snapshot mais recente via `savestate_load_buffer()`, limpa o buffer de áudio SDL3 (`sdl3_audio_clear`) para evitar ruídos/ecos e exibe `[REWIND X.Xs]` na barra de título.
  - Ao chegar no início do histórico sem soltar o botão, o frame atual é mantido sem avançar acidentalmente; durante gravação ativa de replay (`F7` / `[REC]`), o *rewind* é bloqueado automaticamente para preservar o determinismo do replay.

---

## 5. Remapeamento Persistente de Controles ([`input_config.h`](../../SkyBurner/src/core/cartridge/input_config.h) / [`input_config.c`](../../SkyBurner/src/core/cartridge/input_config.c))

- **Formato persistente (`skyburner_controls.cfg`)**: INI versionado (`version=1`) validado de forma transacional em `input_config_load_file()`.
- **Multi-Controle e Fallback P2**: até 4 gamepads SDL3 simultâneos mapeados para Jogador 1 e Jogador 2 (`assigned_gamepad_slot = -1` auto ou `0..3`), impedindo colisão do mesmo controle, com fallback de teclado P2 para 2-Jet `[EXT]` (`Keypad 8/5/4/6`/`TFGH`, `Keypad 1`/`R`, `Keypad 2`/`Y`, `Keypad Enter`/`U`, `Keypad 0`/`O`) e zeramento imediato em desconexão ou `SDL_EVENT_WINDOW_FOCUS_LOST`.
- **Zona morta radial no analógico esquerdo**: filtragem vetorial circular (`deadzone = 0.30` padrão, intervalo `[0.05, 0.85]`) com setores octogonais uniformes em 8 direções.
- **Mapeamento padrão (Layout PlayStation <-> Teclado)**:

| Ação NES / Host | Teclado P1 (Padrão) | Teclado P2 (`[EXT]` 2 Caças) | PlayStation (P1 e P2) | Preset `arcade_triggers` |
| :--- | :--- | :--- | :--- | :--- |
| `Up` / `Down` / `Left` / `Right` | `Up/Down/Left/Right` (`W/S/A/D`) | `Keypad 8/5/4/6` (`T/G/F/H`) | `D-Pad Up/Down/Left/Right` | Igual |
| `A` (Vulcan) | `X` (alt `J`) | `Keypad 1` (alt `R`) | `Circle` (alt `R1`) | `R2` (alt `Circle`) |
| `B` (Mísseis) | `Z` (alt `K`) | `Keypad 2` (alt `Y`) | `Cross` (alt `Square`) | `R1` (alt `Cross`) |
| `Start` | `Return` (alt `Space`) | `Keypad Enter` (alt `U`) | `Options` | Igual |
| `Select` (Pausa no jogo) | `Right Shift` (alt `Tab`) | `Keypad 0` (alt `O`) | `Share/Create` | Igual |
| `Rewind` | `Backspace` | `None` | `L2` | `L2` |

- **Overlay Inicial de Modo e Travamento Puro (`PURE (ORIGINAL)` vs. `ENHANCED`)**:
  - Ao abrir o aplicativo SDL3 interativamente, um modal inicial permite escolher **PURE (ORIGINAL)** (desliga todas as adições, libera o buffer de rewind e bloqueia completamente `F1`, `L1 + R1` e atalhos extras para jogar exatamente como no hardware original) ou **ENHANCED** (padrão neste ramo — inicia em campo `21:9` com câmera parada em `560×240`, use `--no-wide-static-camera` para reverter).
  - Em modo **Enhanced**, `F1` (ou `L1 + R1` no controle PlayStation) abre o menu visual sobre o vídeo SDL3 (selo `[ENHANCED]`) com 4 abas: `GAME` (Modo `Pure`/`Enhanced`, `Slot 0..3` com miniatura `64×60`), `MODS` (`[ENH]` 2 Caças + vidas, cheats/estágio `1..24`, HUD ao vivo), `CTRL` (remap PlayStation/teclado com swap, preset, zona morta `0.05..0.85`, SOCD e auto-save) e `DISP` (Integer Scale, `[ENH]` Aspect `1:1..32:9`, `[ENH]` Res `Auto/1080p/1440p/4K/21:9/32:9`, **`[ENH]` `21:9 StaticCam`**, `[ENH]` Wide Wings, *scanlines*, tela cheia, mudo, Mini HUD e `Reset Display Defaults`).
  - Troca automaticamente (`swap`) em caso de colisão dentro do perfil, bloqueia teclas reservadas do host (`Escape`, `F1..F12`), permite cancelar captura com `Esc` ou `Circle`, e `F12` restaura os padrões persistindo o arquivo.

### Matriz de Testes Verificada (`test_skyburner.c` — CTest `7/7`)

| Área Coberta | Cenários Verificados | Resultado |
| :--- | :--- | :--- |
| Identidade da ROM e Controles Canônicos | ROM Japan vs USA `Unl`, ausente, SOCD OFF/ON, desconexão sem botão preso | Passou |
| Remapeamento & Persistência | Padrões PlayStation/teclado, bloqueio de `Escape`/`F6`, conflito sem swap vs com swap (`Z <-> X`, `R1 <-> L2`), preset `arcade_triggers`, round-trip em disco e rejeição transacional de `version=99` | Passou |
| Menu In-Game, Startup Mode e Vídeo | Modal inicial `PURE`/`ENHANCED` + bloqueio total no Pure, navegação/wraps nas 4 abas (`Mode`, `Co-op`, `Aspect`, `Resolution`, `21:9 StaticCam`, `Wide Wings`, `Reset Display Defaults`), persistência transacional `host_config` (`21:9` Static Cam padrão / `1680×720` Auto / `4K` / `32:9`), cancelamento `Circle`/`Esc`, inspeção `Slot 0..3`, miniatura `64×60`, rejeição CRC32 | Passou |
| Co-op 2 Caças & `21:9` Câmera Parada `[ENH]` | Desligado por padrão (`hash=0`), voo amplo `560×240` (`[-120..376]`), invariantes de câmera estática (`$D0/$E8/$FC/$FD`), isolamento no Cânion 9, pausa + segurança HUD CHR, composição `560×240` por toda a largura útil, determinismo, round-trip `"SBST"` v4 + guarda Pure/Enhanced e retorno bit-a-bit ao Pure | Passou |
| Rollback Netplay (`"SBNP"` v1) | Handshake estrito (`cheats_config_hash()`, ROM, build, SOCD, hooks, colisão de assento), travas de política online, codec CRC32, convergência bit a bit de 2 pares sob latência+jitter+perda de pacotes e detecção de desync via `SYNC_CHECK` | Passou |
| Rewind Ring Buffer | Memória contígua (`120 × slot_size`), wraparound após 180 frames (`count == 120`), volta determinística para o frame 90 e re-simulação bit a bit até 180, recusa segura em buffer vazio | Passou |
| Reverse Engineering & Cheats | Cheats desligados por padrão (`hash=0`), rejeição de `$2000` / duplicata / código inválido, freeze reversível (`0x12 -> 0x99 -> 0x12`), **Mísseis Infinitos** (`$BD=70`), **Invulnerabilidade** (`$D9F0` + cânion `$E14C`), **Vidas Infinitas** (`$E1F1`), **Seleção de Estágio** (`$DD12`), rejeição de `.sbs`/`.sbr` com `cheats_hash` diferente e paridade stock exata após desligar | Passou |
| Smokes SDL3 & Mesen 2.2.1 | `skyburner_sdl3_smoke`, `skyburner_sdl3_overlay_smoke`, `skyburner_sdl3_startup_smoke`, `skyburner_sdl3_extended_smoke` (`2-Jet` + `21:9` + `4K`), `skyburner_sdl3_wide219_smoke` (`560×240` útil) e `skyburner_mesen_fidelity` (5 cenários: **0 diffs** finais em RAM/OAM/CIRAM/Paleta e `fb.bin`, `100%` framebuffer pós-init e registradores APU) | Passou |
