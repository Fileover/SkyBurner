#include "machine.h"
#include "cheats.h"
#include "coop.h"
#include "wide_playfield.h"
#include "cpu6502.h"
#include "cyc_hooks_rt.h"
#include "cyc_trace.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

SkyburnerMachine g_sb;

/* Required by hw.h / libnesrecomp_game.a */
int hw_dma_stalls = 0;
HwNativeInterval hw_native_interval = {0};
uint8_t hw_code_watch[2048] = {0};
uint64_t hw_native_interval_cycles = 0;
uint64_t hw_native_interval_spans = 0;
uint64_t ppu_native_sprite_spans = 0;
uint64_t ppu_native_sprite_dots = 0;
uint64_t ppu_native_raster_tiles = 0;
uint64_t apu_native_event_spans = 0;
uint64_t apu_native_event_cycles = 0;
bool hw_frame_done = false;
int hw_observe_line = -1;
bool hw_observe_hit = false;
bool hw_frame_end_hit = false;
bool hw_prg_modified = false;
bool hw_prg_data_modified = false;
uint8_t cyc_ram_code_dirty = 0;

void hw_native_begin(void) {}
void hw_native_end(void) {}
void hw_native_flush(void) {}
bool hw_native_prepare(void) { return false; }

static bool g_in_oam_dma = false;

/* 32 x 4 KiB banks = 131,072 possible PRG byte offsets -> 16,384-byte bitset. */
#define MISS_MAX_BANKS4 32u
static bool g_miss_log_enabled = false;
static uint8_t g_miss_bits[MISS_MAX_BANKS4 * 4096u / 8u];
static size_t g_miss_unique_count = 0;

static void record_miss(unsigned bank4, uint16_t pc) {
    if (bank4 >= MISS_MAX_BANKS4 || pc < 0x8000u) return;
    uint32_t idx = (bank4 << 12) | (pc & 0x0FFFu);
    uint8_t mask = (uint8_t)(1u << (idx & 7u));
    if ((g_miss_bits[idx >> 3] & mask) == 0) {
        g_miss_bits[idx >> 3] |= mask;
        g_miss_unique_count++;
    }
}

void machine_miss_log_enable(bool enabled) {
    g_miss_log_enabled = enabled;
    if (enabled) {
        memset(g_miss_bits, 0, sizeof(g_miss_bits));
        g_miss_unique_count = 0;
    }
}

size_t machine_miss_log_count(void) {
    return g_miss_unique_count;
}

bool machine_miss_log_write(const char *path, size_t *out_count) {
    if (!path) return false;
    FILE *fp = fopen(path, "w");
    if (!fp) return false;

    size_t written = 0;
    uint32_t banks4 = (uint32_t)(g_sb.rom.prg_size ? (g_sb.rom.prg_size / 4096u) : MISS_MAX_BANKS4);
    if (banks4 > MISS_MAX_BANKS4) banks4 = MISS_MAX_BANKS4;
    uint32_t fixed_start_bank4 = banks4 >= 4u ? (banks4 - 4u) : 0u;

    for (uint32_t b4 = 0; b4 < banks4; ++b4) {
        uint16_t base = (b4 >= fixed_start_bank4)
            ? (uint16_t)(0xC000u + ((b4 - fixed_start_bank4) << 12))
            : (uint16_t)(0x8000u + ((b4 & 3u) << 12));
        for (uint32_t off = 0; off < 4096u; ++off) {
            uint32_t idx = (b4 << 12) | off;
            if ((g_miss_bits[idx >> 3] >> (idx & 7u)) & 1u) {
                fprintf(fp, "4k:%x:%x\n", b4, (unsigned)(base + off));
                written++;
            }
        }
    }
    fclose(fp);
    if (out_count) *out_count = written;
    return true;
}

static void on_ppu_nmi(bool asserted) {
    bool prev = cpu.nmi_input != 0;
    cpu_nmi_input(asserted);
    if (asserted && !prev) {
        g_sb.ppu.nmi_count++;
    }
}

static uint8_t dmc_read_cb(uint16_t addr) {
    return machine_peek_cpu(addr);
}

static void advance_devices_cpu_cycle(void) {
    for (int d = 0; d < 3; ++d) {
        ppu_step_dot(&g_sb.ppu, &g_sb.mapper, &g_sb.rom,
                     &hw_frame_done, &hw_frame_end_hit,
                     hw_observe_line, &hw_observe_hit,
                     on_ppu_nmi);
    }
    apu_step_cpu_cycle(&g_sb.apu, dmc_read_cb);
}

static uint8_t read_cpu_no_trace(uint16_t addr) {
    if (addr < 0x2000u) {
        return g_sb.ram[addr & 0x07FFu];
    }
    if (addr < 0x4000u) {
        return ppu_reg_read(&g_sb.ppu, &g_sb.mapper, &g_sb.rom, addr, on_ppu_nmi);
    }
    if (addr == 0x4015u) {
        return apu_read_status(&g_sb.apu);
    }
    if (addr == 0x4016u) {
        return controller_read_port(&g_sb.input, 0, g_sb.cpu_data_bus);
    }
    if (addr == 0x4017u) {
        return controller_read_port(&g_sb.input, 1, g_sb.cpu_data_bus);
    }
    if (addr < 0x6000u) {
        return g_sb.cpu_data_bus;
    }
    if (addr < 0x8000u) {
        return g_sb.mapper.wram_enabled ? g_sb.wram[addr & 0x1FFFu] : g_sb.cpu_data_bus;
    }
    return sunsoft4_read_prg(&g_sb.mapper, &g_sb.rom, addr);
}

static void run_oam_dma(uint8_t page) {
    g_in_oam_dma = true;
    uint16_t base = (uint16_t)page << 8;
    int extra_align = (g_sb.stats.total_cycles & 1u) ? 1 : 0;
    hw_dma_stalls = 1 + extra_align + 512;

    for (int i = 0; i < 1 + extra_align; ++i) {
        advance_devices_cpu_cycle();
        g_sb.stats.total_cycles++;
        if (cyc_trace_enabled) {
            cyc_trace_dma(true);
            cyc_trace_cycle_end(false, g_sb.cpu_data_bus);
        }
    }
    for (int i = 0; i < 256; ++i) {
        uint16_t src = (uint16_t)(base | (uint16_t)i);
        advance_devices_cpu_cycle();
        g_sb.stats.total_cycles++;
        uint8_t val = read_cpu_no_trace(src);
        g_sb.cpu_data_bus = val;
        if (cyc_trace_enabled) {
            cyc_trace_dma(false);
            cyc_trace_access(src, val, false);
            cyc_trace_cycle_end(false, val);
        }

        advance_devices_cpu_cycle();
        g_sb.stats.total_cycles++;
        g_sb.ppu.oam[g_sb.ppu.oamaddr++] = val;
        g_sb.ppu.io_bus = val;
        if (cyc_trace_enabled) {
            cyc_trace_dma(false);
            cyc_trace_access(0x2004u, val, true);
            cyc_trace_cycle_end(false, val);
        }
    }
    g_sb.stats.oam_dma_count++;
    g_in_oam_dma = false;
}

void hw_cycle_start(uint16_t addr, HwCycleKind kind) {
    (void)addr;
    (void)kind;
    hw_dma_stalls = 0;
    advance_devices_cpu_cycle();
    g_sb.stats.total_cycles++;
}

uint8_t hw_read(uint16_t addr) {
    uint8_t val = read_cpu_no_trace(addr);
    g_sb.cpu_data_bus = val;
    if (cyc_trace_enabled) {
        cyc_trace_access(addr, val, false);
    }
    return val;
}

uint8_t hw_read_rom(uint16_t addr, uint8_t value) {
    (void)value;
    uint8_t actual = sunsoft4_read_prg(&g_sb.mapper, &g_sb.rom, addr);
    g_sb.cpu_data_bus = actual;
    if (cyc_trace_enabled) {
        cyc_trace_access(addr, actual, false);
    }
    return actual;
}

uint8_t hw_read_code_ram(uint16_t addr, uint8_t value) {
    (void)value;
    uint8_t actual = read_cpu_no_trace(addr);
    g_sb.cpu_data_bus = actual;
    if (cyc_trace_enabled) {
        cyc_trace_access(addr, actual, false);
    }
    return actual;
}

void hw_write(uint16_t addr, uint8_t value) {
    g_sb.cpu_data_bus = value;
    if (cyc_trace_enabled) {
        cyc_trace_access(addr, value, true);
    }
    if (addr < 0x2000u) {
        g_sb.ram[addr & 0x07FFu] = value;
        return;
    }
    if (addr < 0x4000u) {
        ppu_reg_write(&g_sb.ppu, &g_sb.mapper, addr, value, on_ppu_nmi);
        return;
    }
    if (addr == 0x4014u) {
        if (!g_in_oam_dma) {
            run_oam_dma(value);
        }
        return;
    }
    if (addr == 0x4016u) {
        controller_write_4016(&g_sb.input, value);
        return;
    }
    if (addr >= 0x4000u && addr <= 0x4017u) {
        apu_write(&g_sb.apu, addr, value);
        return;
    }
    if (addr < 0x6000u) {
        return;
    }
    if (addr < 0x8000u) {
        if (g_sb.mapper.wram_enabled) {
            g_sb.wram[addr & 0x1FFFu] = value;
        }
        return;
    }
    sunsoft4_write(&g_sb.mapper, &g_sb.rom, addr, value);
}

void hw_cycle_finish(bool instruction_done) {
    if (cyc_trace_enabled) {
        cyc_trace_cycle_end(instruction_done, g_sb.cpu_data_bus);
    }
}

bool hw_irq_line(void) {
    return apu_irq_pending(&g_sb.apu);
}

unsigned hw_prg_bank(uint16_t addr) {
    return sunsoft4_prg_bank8(&g_sb.mapper, &g_sb.rom, addr);
}

unsigned hw_prg_bank4(uint16_t addr) {
    return sunsoft4_prg_bank4(&g_sb.mapper, &g_sb.rom, addr);
}

bool hw_prg_is_stable(void) {
    return true;
}

bool hw_prg_is_rom(uint16_t addr) {
    return addr >= 0x8000u;
}

uint8_t machine_peek_cpu(uint16_t addr) {
    if (addr < 0x2000u) return g_sb.ram[addr & 0x07FFu];
    if (addr >= 0x6000u && addr < 0x8000u) {
        return g_sb.mapper.wram_enabled ? g_sb.wram[addr & 0x1FFFu] : 0;
    }
    if (addr >= 0x8000u) return sunsoft4_read_prg(&g_sb.mapper, &g_sb.rom, addr);
    return 0;
}

bool machine_init(const SkyburnerRom *rom, bool socd_neutral, bool trace_enabled) {
    if (!rom || !rom->prg || rom->prg_size == 0) return false;
    machine_shutdown();
    g_sb.rom = *rom;
    g_sb.rom.prg = (uint8_t *)malloc(rom->prg_size);
    if (!g_sb.rom.prg) return false;
    memcpy(g_sb.rom.prg, rom->prg, rom->prg_size);
    if (rom->chr && rom->chr_size > 0) {
        g_sb.rom.chr = (uint8_t *)malloc(rom->chr_size);
        if (!g_sb.rom.chr) {
            machine_shutdown();
            return false;
        }
        memcpy(g_sb.rom.chr, rom->chr, rom->chr_size);
    } else {
        g_sb.rom.chr = NULL;
    }
    machine_reset(socd_neutral, trace_enabled);
    return true;
}

void machine_reset(bool socd_neutral, bool trace_enabled) {
    SkyburnerRom saved_rom = g_sb.rom;
    memset(&g_sb, 0, sizeof(g_sb));
    g_sb.rom = saved_rom;

    sunsoft4_reset(&g_sb.mapper);
    ppu_reset(&g_sb.ppu);
    apu_reset(&g_sb.apu);
    controller_init(&g_sb.input, socd_neutral);

    hw_frame_done = false;
    hw_observe_line = -1;
    hw_observe_hit = false;
    hw_frame_end_hit = false;
    hw_dma_stalls = 0;
    hw_native_interval.enabled = false;

    cyc_hook_passed = -1;
    cyc_hook_hit = false;

    cyc_trace_enabled = trace_enabled;
    cyc_trace_hash = 0xCBF29CE484222325ULL;
    cyc_trace_cycle = 0;

    cheats_reset_runtime_backups();
    coop_reset_runtime();
    wide_playfield_reset_runtime();
    cpu_power_on();
}

void machine_shutdown(void) {
    free(g_sb.rom.prg);
    free(g_sb.rom.chr);
    memset(&g_sb, 0, sizeof(g_sb));
}

bool machine_step_frame_observed(int observe_line, void (*on_observe)(void *ctx),
                                 void *ctx, uint32_t max_cycles_per_frame) {
    if (max_cycles_per_frame == 0) max_cycles_per_frame = 250000u;
    hw_frame_done = false;
    hw_frame_end_hit = false;
    hw_observe_hit = false;
    hw_observe_line = observe_line;
    bool observed_called = false;

    uint64_t frame_start_cycles = g_sb.stats.total_cycles;

    while (!cpu.jammed) {
        if ((g_sb.stats.total_cycles - frame_start_cycles) >= max_cycles_per_frame) {
            g_sb.stats.timed_out = true;
            hw_observe_line = -1;
            return false;
        }

        if (hw_frame_done) {
            if (hw_observe_hit && !observed_called) {
                observed_called = true;
                if (on_observe) on_observe(ctx);
            }
            if (hw_frame_end_hit) {
                break;
            }
            hw_frame_done = false;
            hw_observe_hit = false;
            hw_observe_line = -1;
        }

        if (cpu.power_on) {
            cpu_power_on_sequence();
            continue;
        }

        if (cyc_hooks_armed && !(cpu.do_nmi | cpu.do_irq | cpu.do_reset) &&
            cyc_hook_passed != (int32_t)cpu.pc && cyc_hooks_due(cpu.pc)) {
            cyc_hooks_fire(cpu.pc);
            continue;
        }

        if (!(cpu.do_nmi | cpu.do_irq | cpu.do_reset) && cyc_native_has(cpu.pc)) {
            g_sb.stats.native_dispatches++;
            cyc_native_run();
            if (cyc_hook_hit) {
                cyc_hook_hit = false;
                /* If compiled code stopped at a site whose plugin is currently disabled,
                 * let it execute through once without hanging the scheduler loop. */
                if (!cyc_hooks_due(cpu.pc)) {
                    cyc_hook_passed = (int32_t)cpu.pc;
                }
                continue;
            }
        } else {
            uint16_t prev_pc = cpu.pc;
            if (g_miss_log_enabled && !(cpu.do_nmi | cpu.do_irq | cpu.do_reset) &&
                hw_prg_is_rom(prev_pc) && !cyc_native_has(prev_pc)) {
                record_miss(hw_prg_bank4(prev_pc), prev_pc);
            }
            g_sb.stats.interp_steps++;
            cpu_interp_step();
            if (cyc_hook_passed == (int32_t)prev_pc) {
                cyc_hook_passed = -1;
            }
        }
    }

    hw_observe_line = -1;
    cyc_hooks_frame_end();
    if (cpu.jammed) return false;
    cheats_apply_frame();
    wide_playfield_step_frame();
    coop_step_frame();
    g_sb.stats.frames_executed++;
    return true;
}

bool machine_step_frame(uint32_t max_cycles_per_frame) {
    return machine_step_frame_observed(-1, NULL, NULL, max_cycles_per_frame);
}

bool machine_run_frames(uint32_t frames, const SkyburnerInputEvent *events, size_t event_count,
                        uint32_t max_cycles_per_frame) {
    for (uint32_t f = 0; f < frames; ++f) {
        skyburner_input_apply_frame(&g_sb.input, events, event_count, f);
        if (!machine_step_frame(max_cycles_per_frame)) {
            return false;
        }
    }
    return true;
}

const uint32_t *machine_framebuffer(void) {
    return g_sb.ppu.framebuffer;
}

uint32_t machine_framebuffer_crc32(void) {
    return skyburner_crc32((const uint8_t *)g_sb.ppu.framebuffer,
                           sizeof(g_sb.ppu.framebuffer));
}

size_t machine_audio_drain(float *dst, size_t max_samples) {
    return apu_drain_samples(&g_sb.apu, dst, max_samples);
}

uint64_t machine_current_mem_hash(void) {
    uint16_t f = (uint16_t)g_sb.stats.frames_executed;
    return cyc_mem_hash(g_sb.stats.total_cycles, g_sb.ram, g_sb.ppu.ciram, sizeof(g_sb.ppu.ciram),
                        g_sb.ppu.oam, g_sb.ppu.palette, NULL, 0,
                        g_sb.wram, sizeof(g_sb.wram), &f);
}

static uint64_t mix_buf(uint64_t h, const void *buf, size_t len) {
    const uint8_t *p = (const uint8_t *)buf;
    for (size_t i = 0; i < len; ++i) {
        h ^= p[i];
        h *= 0x100000001B3ULL;
    }
    return h;
}

uint64_t machine_state_digest(void) {
    uint64_t h = machine_current_mem_hash();
    h = cyc_trace_mix(h, cyc_trace_hash);
    h = mix_buf(h, &cpu, sizeof(cpu));
    h = mix_buf(h, &g_sb.mapper.prg_bank, sizeof(g_sb.mapper.prg_bank));
    h = mix_buf(h, &g_sb.mapper.wram_enabled, sizeof(g_sb.mapper.wram_enabled));
    h = mix_buf(h, g_sb.mapper.chr_bank, sizeof(g_sb.mapper.chr_bank));
    h = mix_buf(h, g_sb.mapper.nt_rom_bank, sizeof(g_sb.mapper.nt_rom_bank));
    h = mix_buf(h, &g_sb.mapper.nt_ctrl, sizeof(g_sb.mapper.nt_ctrl));
    h = cyc_trace_mix(h, g_sb.ppu.ppuctrl);
    h = cyc_trace_mix(h, g_sb.ppu.ppumask);
    h = cyc_trace_mix(h, g_sb.ppu.ppustatus);
    h = cyc_trace_mix(h, g_sb.ppu.v);
    h = cyc_trace_mix(h, g_sb.ppu.t);
    h = cyc_trace_mix(h, (uint64_t)g_sb.ppu.scanline);
    h = cyc_trace_mix(h, (uint64_t)g_sb.ppu.dot);
    h = cyc_trace_mix(h, g_sb.apu.total_samples);
    h = cyc_trace_mix(h, g_sb.apu.nonzero_samples);
    h = cyc_trace_mix(h, g_sb.input.seats[0].effective_buttons);
    h = cyc_trace_mix(h, g_sb.input.seats[1].effective_buttons);
    if (coop_is_enabled()) {
        h = mix_buf(h, coop_get_state(), sizeof(SkyburnerCoopState));
    }
    if (wide_playfield_is_enabled()) {
        h = mix_buf(h, wide_playfield_get_state(), sizeof(SkyburnerWidePlayfieldState));
    }
    return h;
}
