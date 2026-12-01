#pragma once

#include "apu.h"
#include "controller_input.h"
#include "cyc_recomp.h"
#include "hw.h"
#include "mapper_sunsoft4.h"
#include "ppu.h"
#include "rom_identity.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint64_t total_cycles;
    uint64_t native_dispatches;
    uint64_t interp_steps;
    uint64_t oam_dma_count;
    uint32_t frames_executed;
    bool timed_out;
} SkyburnerExecStats;

typedef struct {
    SkyburnerRom rom;
    uint8_t ram[2048];
    uint8_t wram[8192];
    uint8_t cpu_data_bus;
    Sunsoft4State mapper;
    NesPpu ppu;
    NesApu apu;
    ControllerSystem input;
    SkyburnerExecStats stats;
} SkyburnerMachine;

extern SkyburnerMachine g_sb;

bool machine_init(const SkyburnerRom *rom, bool socd_neutral, bool trace_enabled);
void machine_reset(bool socd_neutral, bool trace_enabled);
void machine_shutdown(void);

bool machine_step_frame(uint32_t max_cycles_per_frame);
bool machine_step_frame_observed(int observe_line, void (*on_observe)(void *ctx),
                                 void *ctx, uint32_t max_cycles_per_frame);
bool machine_run_frames(uint32_t frames, const SkyburnerInputEvent *events, size_t event_count,
                        uint32_t max_cycles_per_frame);

void machine_miss_log_enable(bool enabled);
size_t machine_miss_log_count(void);
bool machine_miss_log_write(const char *path, size_t *out_count);

const uint32_t *machine_framebuffer(void);
uint32_t machine_framebuffer_crc32(void);
size_t machine_audio_drain(float *dst, size_t max_samples);

uint64_t machine_current_mem_hash(void);
uint64_t machine_state_digest(void);
uint8_t  machine_peek_cpu(uint16_t addr);

#ifdef __cplusplus
}
#endif
