# SkyBurner — Recompilação Estática de After Burner (NES / Famicom)

> **Language / Idioma:** [English (en-US, Primary)](../../README.md) | **Português (pt-BR, Secundário)**

**SkyBurner** é a recompilação estática *cycle-accurate* de **After Burner (Japan) (En)** (Mapper 68 / Sunsoft-4) construída com **NESRecomp v0.5.0** e **SDL3 3.4.20** em [`SkyBurner/`](./SKYBURNER_README.md).

---

## Principais Recursos

- **Recompilação Multi-Banco Verificada**: `6.630` seeds de execução real colhidos pelos 24 estágios e final (`11.621` instruções C compiladas em 15 arquivos de banco), preservando paridade stock exata por padrão.
- **Seletor Inicial Estrito Pure (Original) vs. Enhanced (`[ENH]`)**: Ao abrir o host SDL3, um overlay inicial permite escolher entre **PURE (ORIGINAL)** (desliga todas as opções e bloqueia completamente qualquer menu ou atalho extra — `F1`, `L1 + R1`, rewind, cheats — para jogar como no console original `256×240`) e **ENHANCED** (selecionado por padrão — abre em **Campo de Jogo Completo `21:9` com Câmera Parada** em `560×240` sem bordas e libera co-op 2 caças, cheats, rewind, save slots e menu via `F1` / `L1 + R1`). Flags `--pure` / `--enhanced` (alias `--extended`) iniciam diretamente.
- **Campo de Jogo Completo `21:9` com Câmera Parada (`[ENH]`, Padrão na branch `feat/21-9-static-camera`)**: Desbloqueia e repete horizontalmente o horizonte da PPU sem emendas em **`560×240`** ([`wide_playfield.h`](../../SkyBurner/src/core/cartridge/wide_playfield.h) / [`wide_playfield.c`](../../SkyBurner/src/core/cartridge/wide_playfield.c)), trava rolagem/scroll de câmera (`$D0=0`, `$E8=$FC=$68`, `$FD=0`) durante combate ativo via `0xD9F0`, espalha ondas inimigas por `[-112..368]` e executa voo em 16 bits, trava de mira, canhão Vulcan, mísseis e colisão do Banco 0 por toda a largura útil de `560px` (com `--wide-static-camera` / `--no-wide-static-camera`).
- **Modo Co-op Simultâneo de 2 Caças (`[ENH]`, Somente Revisão Japan)**: Caça Wingman P2 independente ([`coop.h`](../../SkyBurner/src/core/cartridge/coop.h) / [`coop.c`](../../SkyBurner/src/core/cartridge/coop.c)) controlado via controle PlayStation P2 ou teclado P2 (tanto em `256×240` quanto no campo completo `560×240`), disparando canhões Vulcan e mísseis teleguiados contra os inimigos reais de `$0400+`, renderizado com os sprites autênticos do F-14 da ROM (Banco 7 `$CF86` + CHR-ROM) e política configurável de vidas `Shared` / `Independent`.
- **Suporte High-DPI a 4K, `21:9` e `32:9` (`[ENH]`)**: Presets de janela (`Auto` = `1680×720` em `21:9` escala 3, `1080p`, `1440p`, `4K UHD 3840×2160`, `21:9 2560×1080 / 3440×1440`, `32:9 3840×1080 / 5120×1440`) e proporções (`1:1`, `4:3`, `16:9`, `21:9`, `32:9`), com modo `21:9` em tela cheia útil ou asas opcionais de horizonte estendido.
- **Validação Cruzada contra o `Mesen 2.2.1`**: verificação automatizada em 5 cenários cobrindo RAM interna, OAM, CIRAM, Paleta, framebuffer `256×240` pixel a pixel e os 5 canais da APU 2A03.
- **Save States Transacionais (`"SBST"` v4), Rewind e Replays (`"SBRP"` v2)**: 4 slots (`Slot 0..3`) com miniaturas `64×60` ao vivo, *rewind* em memória (`Backspace` / `L2`) e verificação determinística de replays.
- **Controles PlayStation <-> Teclado e Menu Visual In-Game (`F1` / `L1 + R1`)**: overlay SDL3 de 4 abas (`GAME`, `MODS`, `CTRL`, `DISP`), remapeamento visual por ação com troca de conflitos, zona morta radial (`0.30`), *scanlines*, Mini HUD e persistência opcional em `skyburner_settings.cfg` / `skyburner_controls.cfg`.
- **Mods Reversíveis e Seleção de Estágio (`[ENH]`, Somente Revisão Japan)**: Invulnerabilidade (colisões comuns + cânion `$E14C`), Vidas Infinitas, Mísseis Infinitos e Seleção de Estágio (`1..24`), todos desligados por padrão e protegidos por SHA-256 da ROM e `cheats_config_hash()`.
- **Núcleo Determinístico de Rollback Netplay (`"SBNP"` v1)**: codec de pacotes, handshake estrito (`cheats_config_hash()`, validações de ROM/build/SOCD/hooks), motor de rollback/re-simulação, travas de política online e auto-teste virtual de 2 pares (`--headless --netplay-selftest`).

---

## Início Rápido (Build, Execução e Testes)

```powershell
cmake -S .\SkyBurner -B .\SkyBurner\build -DCMAKE_BUILD_TYPE=Release
cmake --build .\SkyBurner\build --parallel
ctest --test-dir .\SkyBurner\build --output-on-failure -V
```

Executar o host SDL3 jogável (mostra o seletor Pure vs. Enhanced ao abrir, ou escolha direta via CLI):
```powershell
.\SkyBurner\build\skyburner.exe --rom ".\rom\After Burner (Japan) (En).nes"
.\SkyBurner\build\skyburner.exe --rom ".\rom\After Burner (Japan) (En).nes" --pure
.\SkyBurner\build\skyburner.exe --rom ".\rom\After Burner (Japan) (En).nes" --enhanced --coop-2jets --aspect 21:9 --resolution 4k
```

Verificar paridade stock em 180 frames ou rodar o auto-teste de rollback netplay:
```powershell
.\SkyBurner\build\skyburner.exe --rom ".\rom\After Burner (Japan) (En).nes" --headless --frames 180
.\SkyBurner\build\skyburner.exe --rom ".\rom\After Burner (Japan) (En).nes" --headless --netplay-selftest --frames 240
```

---

## Controles Padrão (Layout PlayStation <-> Teclado)

| Ação NES / Host | Teclado P1 | Teclado P2 (`[EXT]` 2 Caças) | Layout PlayStation (P1 e P2) | Preset `arcade_triggers` |
| :--- | :--- | :--- | :--- | :--- |
| `Up` / `Down` / `Left` / `Right` | Setas / `WASD` | `Keypad 8/5/4/6` / `T/G/F/H` | `D-Pad` / Analógico esquerdo (zona morta radial) | Igual |
| `A` (Vulcan) | `X` / `J` | `Keypad 1` / `R` | `Circle` (alt `R1`) | `R2` (alt `Circle`) |
| `B` (Mísseis) | `Z` / `K` | `Keypad 2` / `Y` | `Cross` (alt `Square`) | `R1` (alt `Cross`) |
| `Start` | `Enter` / `Space` | `Keypad Enter` / `U` | `Options` | Igual |
| `Select` (Pausa no jogo) | `Right Shift` / `Tab` | `Keypad 0` / `O` | `Share/Create` | Igual |
| `Rewind` (segurar) | `Backspace` | `None` | `L2` | `L2` |
| Abrir Menu In-Game | `F1` | — | `L1 + R1` | `L1 + R1` |

---

## Status do Modo Online

O jogo online ao vivo por LAN ou Internet **ainda não está disponível** no `skyburner.exe`:

- **Já implementado e testado**: modo local **2 Caças Co-op `[EXT]`** ([`coop.h`](../../SkyBurner/src/core/cartridge/coop.h) / [`coop.c`](../../SkyBurner/src/core/cartridge/coop.c)) e núcleo determinístico de rollback ([`netplay.h`](../../SkyBurner/src/core/cartridge/netplay.h) / [`netplay.c`](../../SkyBurner/src/core/cartridge/netplay.c)), com protocolo binário `"SBNP"` v1 + CRC32, handshake estrito validando ROM/build/`cheats_config_hash()`, travas de política online, rollback/re-simulação, detecção de desync (`SYNC_CHECK`) e auto-teste virtual offline de 2 pares (`--headless --netplay-selftest`).
- **Ainda não implementado**: transporte real por sockets UDP (LAN / IP direto / WAN), flags interativas `--host` / `--connect` no loop SDL3 e HUD de latência/sincronização de relógio entre pares (`NetplayHandshake.gameplay_mode` e `cheats_config_hash()` já garantem verificação em lockstep para sessões Pure e Extended 2-Jet quando o transporte UDP for integrado).

---

## Índice de Documentação (`pt-BR`)

- [`docs/pt-BR/SKYBURNER_README.md`](./SKYBURNER_README.md) — Build, opções CLI, controles e atalhos de `SkyBurner/`
- [`docs/pt-BR/AGENTS.md`](./AGENTS.md) — Estrutura do repositório, identidade da ROM, comandos e regras obrigatórias
- [`docs/pt-BR/ARQUITETURA_E_STATUS.md`](./ARQUITETURA_E_STATUS.md) — Arquitetura modular, cobertura de seeds, saves/rewind/replays, `host_config`, validação Mesen 2.2.1 e núcleo Rollback Netplay
- [`docs/pt-BR/ENGENHARIA_REVERSA.md`](./ENGENHARIA_REVERSA.md) — Diferenças entre revisões da ROM, Sunsoft-4 e rotinas 6502 verificadas
- [`docs/pt-BR/MAPA_RAM_E_MODS.md`](./MAPA_RAM_E_MODS.md) — Mapa de RAM de gameplay, hooks em Banco 7, cheats reversíveis, rewind e configuração de controles
- [`docs/pt-BR/PROMPT.md`](./PROMPT.md) · [`REFERENCES.md`](../../REFERENCES.md) · [`manifest.json`](../../manifest.json) — Pacote de skills em `.agents/skills/`
