#include "cyc_trace.h"
#include <stdio.h>

bool cyc_trace_enabled = false;
uint64_t cyc_trace_hash = 0xCBF29CE484222325ULL;
void *cyc_trace_file = NULL;
uint32_t cyc_trace_cycle = 0;
void (*cyc_trace_cycle_hook)(const CycTraceCycle *cycle) = NULL;

static CycTraceCycle g_pending_cycle;
static bool g_has_access = false;

uint64_t cyc_trace_mix(uint64_t h, uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        h ^= (v & 0xFFu);
        h *= 0x100000001B3ULL;
        v >>= 8;
    }
    return h;
}

static uint64_t mix_bytes(uint64_t h, const uint8_t *buf, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        h ^= buf[i];
        h *= 0x100000001B3ULL;
    }
    return h;
}

void cyc_trace_instruction(uint16_t pc, uint8_t a, uint8_t x, uint8_t y, uint8_t s, uint8_t p) {
    if (!cyc_trace_enabled) return;
    uint64_t packed = ((uint64_t)pc) | ((uint64_t)a << 16) | ((uint64_t)x << 24) |
                      ((uint64_t)y << 32) | ((uint64_t)s << 40) | ((uint64_t)p << 48);
    cyc_trace_hash = cyc_trace_mix(cyc_trace_hash, packed ^ 0xA100000000000001ULL);
}

void cyc_trace_access(uint16_t addr, uint8_t value, bool write) {
    if (!cyc_trace_enabled) return;
    if (!g_has_access) {
        g_pending_cycle.addr = addr;
        g_pending_cycle.value = value;
        g_pending_cycle.kind = write ? 'W' : 'R';
        g_has_access = true;
    }
}

void cyc_trace_dma(bool halt) {
    if (!cyc_trace_enabled) return;
    g_pending_cycle.dma = true;
    g_pending_cycle.halt = halt;
}

void cyc_trace_cycle_end(bool instruction_done, uint8_t data_bus) {
    if (!cyc_trace_enabled) return;
    if (!g_has_access) {
        g_pending_cycle.kind = '-';
    }
    g_pending_cycle.index = cyc_trace_cycle;
    g_pending_cycle.data_bus = data_bus;
    g_pending_cycle.done = instruction_done;

    uint64_t rec = ((uint64_t)g_pending_cycle.addr) |
                   ((uint64_t)g_pending_cycle.value << 16) |
                   ((uint64_t)g_pending_cycle.data_bus << 24) |
                   ((uint64_t)(uint8_t)g_pending_cycle.kind << 32) |
                   ((uint64_t)(g_pending_cycle.dma ? 1u : 0u) << 40) |
                   ((uint64_t)(g_pending_cycle.halt ? 1u : 0u) << 41) |
                   ((uint64_t)(g_pending_cycle.done ? 1u : 0u) << 42);
    cyc_trace_hash = cyc_trace_mix(cyc_trace_hash, rec);

    if (cyc_trace_cycle_hook) {
        cyc_trace_cycle_hook(&g_pending_cycle);
    }
    cyc_trace_cycle++;
    g_pending_cycle = (CycTraceCycle){0};
    g_has_access = false;
}

uint64_t cyc_mem_hash(uint64_t cycles, const uint8_t *ram, const uint8_t *ciram, size_t ciram_len,
                      const uint8_t *oam, const uint8_t *palette, const uint8_t *chr_ram,
                      size_t chr_ram_len, const uint8_t *wram, size_t wram_len,
                      const uint16_t *frame_index) {
    uint64_t h = 0xCBF29CE484222325ULL;
    h = cyc_trace_mix(h, cycles);
    if (frame_index) h = cyc_trace_mix(h, *frame_index);
    if (ram) h = mix_bytes(h, ram, 2048);
    if (ciram && ciram_len) h = mix_bytes(h, ciram, ciram_len);
    if (oam) h = mix_bytes(h, oam, 256);
    if (palette) {
        for (int i = 0; i < 32; ++i) {
            uint8_t p6 = (uint8_t)(palette[i] & 0x3Fu);
            h = mix_bytes(h, &p6, 1);
        }
    }
    if (chr_ram && chr_ram_len) h = mix_bytes(h, chr_ram, chr_ram_len);
    if (wram && wram_len) h = mix_bytes(h, wram, wram_len);
    return h;
}

void cyc_mem_dump(void *file, uint64_t cycles, const uint8_t *ram, const uint8_t *ciram, size_t ciram_len,
                  const uint8_t *oam, const uint8_t *palette, const uint8_t *chr_ram, size_t chr_ram_len,
                  const uint8_t *wram, size_t wram_len, const uint16_t *frame_index) {
    FILE *fp = (FILE *)file;
    if (!fp) return;
    uint64_t mh = cyc_mem_hash(cycles, ram, ciram, ciram_len, oam, palette, chr_ram, chr_ram_len, wram, wram_len, frame_index);
    fprintf(fp, "cycles=%llu frame=%u mem_hash=0x%016llx\n",
            (unsigned long long)cycles, frame_index ? *frame_index : 0u, (unsigned long long)mh);
}
