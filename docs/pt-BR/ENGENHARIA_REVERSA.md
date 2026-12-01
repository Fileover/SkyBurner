# Engenharia Reversa — After Burner (SkyBurner)

> **Language / Idioma:** [English (en-US, Primary)](../REVERSE_ENGINEERING.md) | **Português (pt-BR, Secundário)**

Registro técnico das evidências obtidas por inspeção binária, disassembly estático do banco fixo/bancos comutáveis e execução determinística no harness *cycle-accurate*. Para o mapa de RAM de gameplay, hooks do Banco 7, rewind e mapeamento de controles, consulte [`docs/pt-BR/MAPA_RAM_E_MODS.md`](./MAPA_RAM_E_MODS.md).

---

## 1. Comparação das Revisões de ROM

| Propriedade | `After Burner (Japan) (En).nes` *(Alvo suportado)* | `After Burner (USA) (Unl).nes` *(Rejeitada pelo build JP)* |
| :--- | :--- | :--- |
| Formato | NES 2.0 (`4e 45 53 1a 08 20 40 48 ... 01`) | NES 2.0 (`4e 45 53 1a 08 20 40 48 ... 01`) |
| Tamanho total | 393.232 bytes (16 B + 128 KiB PRG + 256 KiB CHR) | 393.232 bytes (16 B + 128 KiB PRG + 256 KiB CHR) |
| Mapper / Submapper | 68 (Sunsoft-4) / 0 | 68 (Sunsoft-4) / 0 |
| Espelhamento / Bateria | Horizontal / Não | Horizontal / Não |
| SHA-256 (arquivo) | `39ebf799007a0aee2c73c664026c711dc7f78c17f108962b9aef834dd69e0f50` | `2924c8f70fa982d4027f7914096ef3a5584ef37c67ab1f8136afad216c2750b2` |
| CRC32 (arquivo / corpo) | `a4ac4a21` / `f2ce3641` | `a0fb921e` / `f699ee7e` |
| CRC32 (PRG / CHR) | `88f202f0` / `a75cb06d` | `b938b7e9` / `725a53dc` |
| Vetor `NMI` | `$E4B7` | `$E596` |
| Vetor `RESET` | `$DABB` | `$DB25` |
| Vetor `IRQ` | `$DABB` | `$DB25` |
| Diferenças vs. JP | — | 75.157 / 131.072 bytes em PRG (bancos 0,1,2,4,5,6,7); 60.828 / 262.144 em CHR |

**Conclusão de compatibilidade**: embora ambas compartilhem o cabeçalho NES 2.0 e o banco PRG 3 idêntico, a revisão USA (não licenciada pela Tengen) move todos os vetores e altera mais de 57% do PRG. Qualquer endereço de RAM, função ou hook da versão japonesa **não** se aplica à versão USA sem engenharia reversa separada.

---

## 2. Arquitetura de Hardware e Mapper (Sunsoft-4 / iNES 68)

- **Espaço PRG**:
  - `$8000-$BFFF`: banco comutável de 16 KiB selecionado via escrita em `$F000-$FFFF` (bits 0–3; bit 4 habilita WRAM em `$6000-$7FFF`).
  - `$C000-$FFFF`: banco fixo de 16 KiB (banco 7 na escala de 16 KiB; bancos `0x1C..0x1F` na escala de 4 KiB do NESRecomp).
- **Espaço CHR e Nametables em ROM**:
  - `$8000-$8FFF`, `$9000-$9FFF`, `$A000-$AFFF`, `$B000-$BFFF`: 4 bancos de 2 KiB de CHR-ROM para `$0000-$1FFF`.
  - `$C000-$CFFF`, `$D000-$DFFF`: bancos de 1 KiB de CHR-ROM (`0x80 | (val & 0x7F)`) mapeáveis diretamente nas nametables da PPU.
  - `$E000-$EFFF`: controle de espelhamento (bits 0–1: `0=Vertical, 1=Horizontal, 2=1-tela A, 3=1-tela B`) e seleção de CHR-ROM nametable (bit 4 = `1`).
- **Impacto arquitetural no NESRecomp (`skyburner_seeds.txt`)**:
  - Sem seeds externos, o NESRecomp `0.5.0` recompilava apenas **2.655 instruções** no banco fixo (`$C000-$FFFF`).
  - Com a captura multi-estágio em [`SkyBurner/src/recomp/skyburner_seeds.txt`](../../SkyBurner/src/recomp/skyburner_seeds.txt) (**`6.630` seeds únicas** em 14 bancos de 4 KiB), o NESRecomp compila **`11.621` instruções** em **15 arquivos de banco** (`b00, b01, b03, b04, b08, b10, b11, b14, b18, b19, b1A, b1C..b1F`), reduzindo os fallbacks para o interpretador em mais de **99%** mantendo paridade bit a bit.

---

## 3. Rotinas e Endereços Confirmados (Revisão Japan `39ebf799...`)

### Rotinas verificadas por disassembly

| Endereço | Banco | Primeiros 8 bytes | Função confirmada |
| :--- | :--- | :--- | :--- |
| `$DABB` | Fixo 7 | `78 D8 A2 FF 9A A9 30 8D` | `RESET`: inicializa PPU (`$2000/$2001/$2005`), APU (`$4010=0`, `$4015=$0F`, `$4017=$C0`), aguarda 2 VBlanks, valida assinatura de warm-reset `$0680/$0681 == $77/$33`, limpa ZP `$00-$EF`, inicializa mapper e habilita NMI (`$2000 |= $80`). |
| `$E4B7` | Fixo 7 | `48 86 EE 84 EF A9 00 8D` | `NMI`: salva A/X/Y (`$EE/$EF`), executa OAM DMA de `$0200` (`$4014=$02`), `JSR $C200`, aplica scroll (`$FD/$FC`), `$2000=$FF`, `$2001=$FE`, atualiza registradores Sunsoft-4 via shadows `$E0-$E7`, lê controles (`$C4D3`) se `$9A` bit 7 = 0, troca para banco 5 e chama motor de som (`$8000`), restaura banco `$E7`, zera `$F0`, incrementa `$F9` e chama `$DAA2`. |
| `$C4A4` | Fixo 7 | `A6 FB E8 8E 16 40 CA 8E` | Leitura serial bruta de `$4016` (P1 bit 0 -> `$F5`, bit 1 exp -> `$20`) e `$4017` (P2 bit 0 -> `$F6`, bit 1 exp -> `$21`); `$C4C6` combina bits de expansão. |
| `$C4D3` | Fixo 7 | `20 A4 C4 20 C6 C4 A4 F5` | Polling anti-DPCM (lê duas vezes até estabilizar), remapeia A/B em `$C4FC`, opcionalmente inverte Cima/Baixo em `$C512` quando `$98 != 0`, e gera bordas de subida em `$C495`. |
| `$E6B4` | Fixo 7 | `A6 FB E8 8E 16 40 CA 8E` | Modo demo/attract: lê `Start` (`$10`) em `$4016` e alimenta entradas roteirizadas do banco 3 via ponteiro `($9C),Y`. |
| `$935D` | Banco 4 | `AD 02 20 29 40 F0 F9 20` | Espera ativa por **Sprite 0 Hit** (`LDA $2002; AND #$40; BEQ $935D`) antes de rotinas de divisão de tela/scroll. |

### Mapa parcial de ZP / sistema confirmado

| Endereço | Tipo / Uso confirmado | Evidência |
| :--- | :--- | :--- |
| `$20`, `$21`, `$28` | Temporários de leitura de controle e manipulação de bits | `$C4B7`, `$C4C0`, `$C500` |
| `$98` | Flag de inversão vertical de controle (Cima/Baixo) | `$C4F0-$C4F4` (`LDA $98; BEQ; JSR $C512`) |
| `$9A` | Bit 7 desabilita leitura normal de controles na NMI (`0xFF` = demo) | `$E506-$E51A` |
| `$9C-$9D` | Ponteiro 16-bit de script de demo no banco 3 | `$E6DE` (`LDA ($9C),Y`) |
| `$D6` | Flag de estado que mascara botões fora `Start` (`$10`) | `$E50D-$E515`, `$E547` |
| `$E0-$E3` | Shadows dos bancos CHR 2 KiB (`$8000`, `$9000`, `$A000`, `$B000`) | `$E4F2-$E503` |
| `$E4-$E5` | Shadows das nametables CHR-ROM 1 KiB (`$C000`, `$D000`) | `$E4E0-$E4E7` |
| `$E6` | Shadow do registrador `$E000` (espelhamento / ROM NT) | `$E4EA-$E4EF` |
| `$E7` | Shadow do banco PRG 16 KiB ativo em `$F000` | `$E52F`, `$E6ED` |
| `$EE`, `$EF` | Backup de `X` e `Y` durante o handler `NMI` | `$E4B8-$E4BA`, `$E540-$E542` |
| `$F0` | Flag de sincronização/pendência de NMI (zerada ao fim da NMI) | `$E539` |
| `$F5`, `$F6` | Botões recém-pressionados (borda de subida) P1 / P2 | `$C495-$C4A1` |
| `$F7`, `$F8` | Botões mantidos (estado atual) P1 / P2 | `$C495-$C4A1` |
| `$F9` | Contador de frames/NMIs executados | `$E53B` (`INC $F9`) |
| `$FB` | Shadow da escrita em `$4016` (strobe) | `$DAE7`, `$C4A4` |
| `$FC`, `$FD` | Shadows de scroll Y / scroll X (`$2005`) | `$E4CC-$E4D3` |
| `$FE`, `$FF` | Shadows de `PPUMASK` (`$2001`) e `PPUCTRL` (`$2000`) | `$E4D6-$E4DD` |
| `$0200-$02FF` | Buffer OAM transferido via `$4014` (`$02`) | `$E4C1-$E4C3` |
| `$0680-$0681` | Assinatura mágica de warm-reset (`$77`, `$33`) | `$DAF6-$DB02` |

### Mapeamento canônico de controles (NES `$4016/$4017` <-> Layout PlayStation)

| Bit `$4016/$4017` | Sinal NES | Equivalente PlayStation |
| :--- | :--- | :--- |
| Bit 0 (`0x01`) | `A` | `Circle` / `R1` (mapeamento padrão do host; NES `A` = Vulcan) |
| Bit 1 (`0x02`) | `B` | `Cross` / `Square` (mapeamento padrão do host; NES `B` = Mísseis) |
| Bit 2 (`0x04`) | `Select` | `Share/Create` (Pausa no jogo em *After Burner*) |
| Bit 3 (`0x08`) | `Start` | `Options` |
| Bit 4 (`0x10`) | `Up` | `D-Pad Up` |
| Bit 5 (`0x20`) | `Down` | `D-Pad Down` |
| Bit 6 (`0x40`) | `Left` | `D-Pad Left` |
| Bit 7 (`0x80`) | `Right` | `D-Pad Right` |

*(Obs.: a rotina `$C4FC` do próprio jogo troca internamente os bits de `A` e `B` em `$F5`; o mapa de RAM de gameplay e todos os 6 hooks verificados no Banco 7 em [`SkyBurner/src/recomp/game.toml`](../../SkyBurner/src/recomp/game.toml) estão detalhados em [`docs/pt-BR/MAPA_RAM_E_MODS.md`](./MAPA_RAM_E_MODS.md).)*

- **Horizonte Sunsoft-4 & Constatações para Ultrawide (`$C000/$D000` e Scroll X `$FD`)**:
  - Durante o voo ativo, *After Burner* programa `$E000 = $11` (nametable em CHR-ROM + espelhamento horizontal) e alterna `$C000/$D000` entre quadros pré-renderizados de inclinação, mantendo o Scroll X de PPU (`$FD`) em `0`. Por usar apenas uma faixa horizontal de `256px` espelhada, **não existem tiles ocultos além de `256×240`**.
  - No modo **Campo Completo `21:9` com Câmera Parada (`[EXT]`, [`wide_playfield.c`](../../SkyBurner/src/core/cartridge/wide_playfield.c))**, travar a câmera em horizonte plano via `0xD9F0` (`$D0=0`, `$E8=$DF=$FC=$68`, `$FD=0`) faz as faixas horizontais de `CHR NT 0x80..0x84` repetirem perfeitamente em **`560×240`** sem o recorte esquerdo de 8px do registrador `PPUMASK` (`render_wide_scanline` em `ppu.c`), enquanto as fases de cânion (`Estágio 9`/`18`, `$E074`) ativam espelhamento vertical (`$E6=$10`) revelando `512px` completos (`PPU_WIDE_BG_CANYON_512`).
- **Tabelas Verificadas nos Bancos 0 / 6 / 7 (usadas no 2-Jet Co-op e `21:9` Static Camera `[EXT]`)**:
  - `B7:$CF86`: 17 ponteiros LE (`poses 0..8` inclinação/rolagem, `poses 9..16` explosão); `B7:$D276[17]` (`dy_sub`) e `B7:$D287[17]` (`dx_sub`) obtêm `(base_y, base_x)` a partir de `($B4, $B5)`.
  - `B6:$9639..$968E`: tabelas das chamas de pós-combustão guiadas por `$0613` e `$F9` bit 1 (`$9639`, `$964A`, `$965B`, `$966C`, `$967D`, `$968E`).
  - `B7:$D150[9]` e `B7:$D159[9]`: deslocamentos sinal-magnitude da mira (tile `0x24`, 8×16); `B7:$D0CC..$D14F` confirma que `$00B4` é coordenada Y na OAM e `$00B5` é X na OAM.
  - `B0:$92D8/$92E1/$92EA/$92F3`: tabelas `ymin/ymax/xmin/xmax` por pose `0..8` para colisão do jogador em delta `±0x80`.
  - `B0:$80F6` (`[$95C4]=$95C6`, explosões `$8173`/`$817A`, projétil chefe `$8950` + `$B104`) e slots inimigos `$0400..$04BF` (stride `0x20`, 6 slots) checados em `B0:$89DE`, `B0:$91C9..$92A6` e detonados via bit 2 (`0x04`) em `B2:$8029` (incrementando `$066F` e disparando SFX 2A03 em `B7:$FF80`).

---

## 4. Áreas Ainda Não Exploradas

- Semântica exata dos acessos em WRAM (`$6000-$7FFF`) nos bancos 5, 6 e 7.
- Rotinas de descompressão/troca de nametables em CHR-ROM e tabelas de perspectiva do horizonte nos bancos 0–6 (necessárias apenas caso se deseje widescreen ou co-op simultâneo de 2 caças).
