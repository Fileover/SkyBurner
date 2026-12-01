#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NES_APU_SAMPLE_RATE 48000u
#define NES_APU_RING_CAP    8192u

typedef uint8_t (*ApuDmcReadFn)(uint16_t addr);

typedef struct {
    bool start_flag;
    bool loop;
    bool constant_vol;
    uint8_t volume_period;
    uint8_t divider;
    uint8_t decay;
} ApuEnvelope;

typedef struct {
    bool enabled;
    bool negate;
    bool reload;
    uint8_t period;
    uint8_t shift;
    uint8_t divider;
} ApuSweep;

typedef struct {
    bool enabled;
    uint8_t duty;
    uint8_t duty_pos;
    uint16_t timer;
    uint16_t timer_reload;
    uint8_t length_counter;
    ApuEnvelope env;
    ApuSweep sweep;
    bool is_pulse2;
} ApuPulse;

typedef struct {
    bool enabled;
    bool control;
    bool linear_reload_flag;
    uint8_t linear_reload_val;
    uint8_t linear_counter;
    uint8_t length_counter;
    uint16_t timer;
    uint16_t timer_reload;
    uint8_t seq_pos;
} ApuTriangle;

typedef struct {
    bool enabled;
    bool mode;
    uint8_t length_counter;
    uint16_t timer;
    uint16_t timer_reload;
    uint16_t shift_reg;
    ApuEnvelope env;
} ApuNoise;

typedef struct {
    bool enabled;
    bool irq_enabled;
    bool loop;
    bool irq_flag;
    uint8_t output_level;
    uint16_t sample_addr;
    uint16_t sample_len;
    uint16_t cur_addr;
    uint16_t bytes_rem;
    uint16_t timer;
    uint16_t timer_reload;
    uint8_t sample_buf;
    bool buf_filled;
    uint8_t shift_reg;
    uint8_t bits_rem;
    bool silence;
} ApuDmc;

typedef struct {
    ApuPulse pulse[2];
    ApuTriangle triangle;
    ApuNoise noise;
    ApuDmc dmc;

    uint8_t frame_mode_5step;
    bool frame_irq_inhibit;
    bool frame_irq_flag;
    uint32_t frame_cycle;
    uint64_t cpu_cycles;

    uint64_t sample_accum;
    float hp_prev_in;
    float hp_prev_out;

    float ring[NES_APU_RING_CAP];
    size_t ring_write;
    size_t ring_read;
    size_t ring_count;
    uint64_t total_samples;
    uint64_t nonzero_samples;
} NesApu;

void apu_reset(NesApu *apu);
void apu_write(NesApu *apu, uint16_t addr, uint8_t val);
uint8_t apu_read_status(NesApu *apu);
void apu_step_cpu_cycle(NesApu *apu, ApuDmcReadFn dmc_read);
bool apu_irq_pending(const NesApu *apu);
size_t apu_drain_samples(NesApu *apu, float *dst, size_t max_samples);

#ifdef __cplusplus
}
#endif
