#include "apu.h"
#include <string.h>

#define NTSC_CPU_HZ 1789773ULL

static const uint8_t LENGTH_TABLE[32] = {
    10, 254, 20,  2, 40,  4, 80,  6, 160,  8, 60, 10, 14, 12, 26, 14,
    12,  16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30
};

static const uint8_t DUTY_TABLE[4][8] = {
    {0, 1, 0, 0, 0, 0, 0, 0},
    {0, 1, 1, 0, 0, 0, 0, 0},
    {0, 1, 1, 1, 1, 0, 0, 0},
    {1, 0, 0, 1, 1, 1, 1, 1}
};

static const uint8_t TRI_TABLE[32] = {
    15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0,
     0,  1,  2,  3,  4,  5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15
};

static const uint16_t NOISE_PERIODS[16] = {
    4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068
};

static const uint16_t DMC_PERIODS[16] = {
    428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54
};

static void clock_envelope(ApuEnvelope *e) {
    if (!e->start_flag) {
        if (e->divider == 0) {
            e->divider = e->volume_period;
            if (e->decay > 0) {
                e->decay--;
            } else if (e->loop) {
                e->decay = 15;
            }
        } else {
            e->divider--;
        }
    } else {
        e->start_flag = false;
        e->decay = 15;
        e->divider = e->volume_period;
    }
}

static uint16_t pulse_sweep_target(const ApuPulse *p) {
    uint16_t delta = (uint16_t)(p->timer_reload >> p->sweep.shift);
    if (p->sweep.negate) {
        int32_t target = (int32_t)p->timer_reload - (int32_t)delta - (p->is_pulse2 ? 0 : 1);
        return target < 0 ? 0 : (uint16_t)target;
    }
    return (uint16_t)(p->timer_reload + delta);
}

static bool pulse_sweep_muted(const ApuPulse *p) {
    if (p->timer_reload < 8u) return true;
    if (!p->sweep.negate && pulse_sweep_target(p) > 0x7FFu) return true;
    return false;
}

static void clock_sweep(ApuPulse *p) {
    uint16_t target = pulse_sweep_target(p);
    if (p->sweep.divider == 0 && p->sweep.enabled && p->sweep.shift > 0 && !pulse_sweep_muted(p)) {
        p->timer_reload = target;
    }
    if (p->sweep.divider == 0 || p->sweep.reload) {
        p->sweep.divider = p->sweep.period;
        p->sweep.reload = false;
    } else {
        p->sweep.divider--;
    }
}

static void clock_quarter_frame(NesApu *apu) {
    clock_envelope(&apu->pulse[0].env);
    clock_envelope(&apu->pulse[1].env);
    clock_envelope(&apu->noise.env);

    ApuTriangle *t = &apu->triangle;
    if (t->linear_reload_flag) {
        t->linear_counter = t->linear_reload_val;
    } else if (t->linear_counter > 0) {
        t->linear_counter--;
    }
    if (!t->control) {
        t->linear_reload_flag = false;
    }
}

static void clock_half_frame(NesApu *apu) {
    for (int i = 0; i < 2; ++i) {
        ApuPulse *p = &apu->pulse[i];
        if (!p->env.loop && p->length_counter > 0) {
            p->length_counter--;
        }
        clock_sweep(p);
    }
    if (!apu->triangle.control && apu->triangle.length_counter > 0) {
        apu->triangle.length_counter--;
    }
    if (!apu->noise.env.loop && apu->noise.length_counter > 0) {
        apu->noise.length_counter--;
    }
}

static void dmc_step(NesApu *apu, ApuDmcReadFn dmc_read) {
    ApuDmc *d = &apu->dmc;
    if (!d->buf_filled && d->bytes_rem > 0 && dmc_read) {
        d->sample_buf = dmc_read(d->cur_addr);
        d->buf_filled = true;
        d->cur_addr = (d->cur_addr == 0xFFFFu) ? 0x8000u : (uint16_t)(d->cur_addr + 1u);
        d->bytes_rem--;
        if (d->bytes_rem == 0) {
            if (d->loop) {
                d->cur_addr = d->sample_addr;
                d->bytes_rem = d->sample_len;
            } else if (d->irq_enabled) {
                d->irq_flag = true;
            }
        }
    }

    if (d->timer == 0) {
        d->timer = d->timer_reload;
        if (!d->silence) {
            if (d->shift_reg & 1u) {
                if (d->output_level <= 125u) d->output_level += 2u;
            } else {
                if (d->output_level >= 2u) d->output_level -= 2u;
            }
            d->shift_reg >>= 1;
        }
        if (d->bits_rem == 0) {
            d->bits_rem = 8;
            if (!d->buf_filled) {
                d->silence = true;
            } else {
                d->silence = false;
                d->shift_reg = d->sample_buf;
                d->buf_filled = false;
            }
        } else {
            d->bits_rem--;
        }
    } else {
        d->timer--;
    }
}

static void push_audio_sample(NesApu *apu) {
    uint8_t p_out[2] = {0, 0};
    for (int i = 0; i < 2; ++i) {
        const ApuPulse *p = &apu->pulse[i];
        if (p->enabled && p->length_counter > 0 && !pulse_sweep_muted(p) &&
            DUTY_TABLE[p->duty & 3u][p->duty_pos & 7u]) {
            p_out[i] = p->env.constant_vol ? p->env.volume_period : p->env.decay;
        }
    }

    uint8_t t_out = 0;
    if (apu->triangle.enabled && apu->triangle.length_counter > 0 &&
        apu->triangle.linear_counter > 0 && apu->triangle.timer_reload >= 2u) {
        t_out = TRI_TABLE[apu->triangle.seq_pos & 31u];
    }

    uint8_t n_out = 0;
    if (apu->noise.enabled && apu->noise.length_counter > 0 && (apu->noise.shift_reg & 1u) == 0) {
        n_out = apu->noise.env.constant_vol ? apu->noise.env.volume_period : apu->noise.env.decay;
    }

    uint8_t d_out = apu->dmc.output_level;

    float pulse_sum = (float)(p_out[0] + p_out[1]);
    float pulse_mix = (pulse_sum > 0.0f) ? (95.88f / ((8128.0f / pulse_sum) + 100.0f)) : 0.0f;

    float tnd_sum = (t_out ? (float)t_out / 8227.0f : 0.0f) +
                    (n_out ? (float)n_out / 12241.0f : 0.0f) +
                    (d_out ? (float)d_out / 22638.0f : 0.0f);
    float tnd_mix = (tnd_sum > 0.0f) ? (159.79f / ((1.0f / tnd_sum) + 100.0f)) : 0.0f;

    float raw = pulse_mix + tnd_mix;
    /* Simple DC blocker high-pass filter centered at 0.0f */
    float hp = 0.996f * (apu->hp_prev_out + raw - apu->hp_prev_in);
    apu->hp_prev_in = raw;
    apu->hp_prev_out = hp;
    if (hp > 0.95f) hp = 0.95f;
    if (hp < -0.95f) hp = -0.95f;

    if (apu->ring_count == NES_APU_RING_CAP) {
        apu->ring_read = (apu->ring_read + 1u) % NES_APU_RING_CAP;
        apu->ring_count--;
    }
    apu->ring[apu->ring_write] = hp;
    apu->ring_write = (apu->ring_write + 1u) % NES_APU_RING_CAP;
    apu->ring_count++;
    apu->total_samples++;
    if (hp > 1e-6f || hp < -1e-6f) {
        apu->nonzero_samples++;
    }
}

void apu_reset(NesApu *apu) {
    if (!apu) return;
    memset(apu, 0, sizeof(*apu));
    apu->pulse[1].is_pulse2 = true;
    apu->noise.shift_reg = 1u;
    apu->noise.timer_reload = NOISE_PERIODS[0];
    apu->dmc.timer_reload = DMC_PERIODS[0];
    apu->dmc.sample_addr = 0xC000u;
    apu->dmc.cur_addr = 0xC000u;
    apu->dmc.sample_len = 1u;
    apu->dmc.silence = true;
}

void apu_write(NesApu *apu, uint16_t addr, uint8_t val) {
    if (!apu) return;
    if (addr >= 0x4000u && addr <= 0x4007u) {
        ApuPulse *p = &apu->pulse[(addr >> 2) & 1u];
        switch (addr & 3u) {
        case 0:
            p->duty = (uint8_t)((val >> 6) & 3u);
            p->env.loop = (val & 0x20u) != 0;
            p->env.constant_vol = (val & 0x10u) != 0;
            p->env.volume_period = (uint8_t)(val & 0x0Fu);
            break;
        case 1:
            p->sweep.enabled = (val & 0x80u) != 0;
            p->sweep.period = (uint8_t)((val >> 4) & 7u);
            p->sweep.negate = (val & 0x08u) != 0;
            p->sweep.shift = (uint8_t)(val & 7u);
            p->sweep.reload = true;
            break;
        case 2:
            p->timer_reload = (uint16_t)((p->timer_reload & 0x0700u) | val);
            break;
        case 3:
            p->timer_reload = (uint16_t)((p->timer_reload & 0x00FFu) | (((uint16_t)(val & 7u)) << 8));
            if (p->enabled) p->length_counter = LENGTH_TABLE[val >> 3];
            p->duty_pos = 0;
            p->env.start_flag = true;
            break;
        }
        return;
    }

    switch (addr) {
    case 0x4008u:
        apu->triangle.control = (val & 0x80u) != 0;
        apu->triangle.linear_reload_val = (uint8_t)(val & 0x7Fu);
        break;
    case 0x400Au:
        apu->triangle.timer_reload = (uint16_t)((apu->triangle.timer_reload & 0x0700u) | val);
        break;
    case 0x400Bu:
        apu->triangle.timer_reload = (uint16_t)((apu->triangle.timer_reload & 0x00FFu) | (((uint16_t)(val & 7u)) << 8));
        if (apu->triangle.enabled) apu->triangle.length_counter = LENGTH_TABLE[val >> 3];
        apu->triangle.linear_reload_flag = true;
        break;
    case 0x400Cu:
        apu->noise.env.loop = (val & 0x20u) != 0;
        apu->noise.env.constant_vol = (val & 0x10u) != 0;
        apu->noise.env.volume_period = (uint8_t)(val & 0x0Fu);
        break;
    case 0x400Eu:
        apu->noise.mode = (val & 0x80u) != 0;
        apu->noise.timer_reload = NOISE_PERIODS[val & 0x0Fu];
        break;
    case 0x400Fu:
        if (apu->noise.enabled) apu->noise.length_counter = LENGTH_TABLE[val >> 3];
        apu->noise.env.start_flag = true;
        break;
    case 0x4010u:
        apu->dmc.irq_enabled = (val & 0x80u) != 0;
        if (!apu->dmc.irq_enabled) apu->dmc.irq_flag = false;
        apu->dmc.loop = (val & 0x40u) != 0;
        apu->dmc.timer_reload = DMC_PERIODS[val & 0x0Fu];
        break;
    case 0x4011u:
        apu->dmc.output_level = (uint8_t)(val & 0x7Fu);
        break;
    case 0x4012u:
        apu->dmc.sample_addr = (uint16_t)(0xC000u | ((uint16_t)val << 6));
        break;
    case 0x4013u:
        apu->dmc.sample_len = (uint16_t)(((uint16_t)val << 4) + 1u);
        break;
    case 0x4015u:
        apu->pulse[0].enabled = (val & 0x01u) != 0;
        if (!apu->pulse[0].enabled) apu->pulse[0].length_counter = 0;
        apu->pulse[1].enabled = (val & 0x02u) != 0;
        if (!apu->pulse[1].enabled) apu->pulse[1].length_counter = 0;
        apu->triangle.enabled = (val & 0x04u) != 0;
        if (!apu->triangle.enabled) apu->triangle.length_counter = 0;
        apu->noise.enabled = (val & 0x08u) != 0;
        if (!apu->noise.enabled) apu->noise.length_counter = 0;
        apu->dmc.enabled = (val & 0x10u) != 0;
        apu->dmc.irq_flag = false;
        if (!apu->dmc.enabled) {
            apu->dmc.bytes_rem = 0;
        } else if (apu->dmc.bytes_rem == 0) {
            apu->dmc.cur_addr = apu->dmc.sample_addr;
            apu->dmc.bytes_rem = apu->dmc.sample_len;
        }
        break;
    case 0x4017u:
        apu->frame_mode_5step = (val & 0x80u) ? 1u : 0u;
        apu->frame_irq_inhibit = (val & 0x40u) != 0;
        if (apu->frame_irq_inhibit) apu->frame_irq_flag = false;
        apu->frame_cycle = 0;
        if (apu->frame_mode_5step) {
            clock_quarter_frame(apu);
            clock_half_frame(apu);
        }
        break;
    default:
        break;
    }
}

uint8_t apu_read_status(NesApu *apu) {
    if (!apu) return 0;
    uint8_t st = 0;
    if (apu->pulse[0].length_counter > 0) st |= 0x01u;
    if (apu->pulse[1].length_counter > 0) st |= 0x02u;
    if (apu->triangle.length_counter > 0) st |= 0x04u;
    if (apu->noise.length_counter > 0) st |= 0x08u;
    if (apu->dmc.bytes_rem > 0) st |= 0x10u;
    if (apu->frame_irq_flag) st |= 0x40u;
    if (apu->dmc.irq_flag) st |= 0x80u;
    apu->frame_irq_flag = false;
    return st;
}

void apu_step_cpu_cycle(NesApu *apu, ApuDmcReadFn dmc_read) {
    if (!apu) return;

    /* Triangle timer runs every CPU cycle; Pulse and Noise run every APU cycle (every 2 CPU cycles). */
    if (apu->triangle.timer == 0) {
        apu->triangle.timer = apu->triangle.timer_reload;
        if (apu->triangle.length_counter > 0 && apu->triangle.linear_counter > 0 &&
            apu->triangle.timer_reload >= 2u) {
            apu->triangle.seq_pos = (uint8_t)((apu->triangle.seq_pos + 1u) & 31u);
        }
    } else {
        apu->triangle.timer--;
    }

    if ((apu->cpu_cycles & 1u) == 0) {
        for (int i = 0; i < 2; ++i) {
            ApuPulse *p = &apu->pulse[i];
            if (p->timer == 0) {
                p->timer = p->timer_reload;
                p->duty_pos = (uint8_t)((p->duty_pos + 1u) & 7u);
            } else {
                p->timer--;
            }
        }

        ApuNoise *n = &apu->noise;
        if (n->timer == 0) {
            n->timer = n->timer_reload;
            uint8_t tap = n->mode ? 6u : 1u;
            uint16_t fb = (uint16_t)((n->shift_reg ^ (n->shift_reg >> tap)) & 1u);
            n->shift_reg = (uint16_t)((n->shift_reg >> 1) | (fb << 14));
        } else {
            n->timer--;
        }
    }

    dmc_step(apu, dmc_read);

    apu->frame_cycle++;
    if (!apu->frame_mode_5step) {
        if (apu->frame_cycle == 7457u) {
            clock_quarter_frame(apu);
        } else if (apu->frame_cycle == 14913u) {
            clock_quarter_frame(apu);
            clock_half_frame(apu);
        } else if (apu->frame_cycle == 22371u) {
            clock_quarter_frame(apu);
        } else if (apu->frame_cycle >= 29830u) {
            clock_quarter_frame(apu);
            clock_half_frame(apu);
            if (!apu->frame_irq_inhibit) {
                apu->frame_irq_flag = true;
            }
            apu->frame_cycle = 0;
        }
    } else {
        if (apu->frame_cycle == 7457u) {
            clock_quarter_frame(apu);
        } else if (apu->frame_cycle == 14913u) {
            clock_quarter_frame(apu);
            clock_half_frame(apu);
        } else if (apu->frame_cycle == 22371u) {
            clock_quarter_frame(apu);
        } else if (apu->frame_cycle >= 37282u) {
            clock_quarter_frame(apu);
            clock_half_frame(apu);
            apu->frame_cycle = 0;
        }
    }

    apu->cpu_cycles++;
    apu->sample_accum += NES_APU_SAMPLE_RATE;
    if (apu->sample_accum >= NTSC_CPU_HZ) {
        apu->sample_accum -= NTSC_CPU_HZ;
        push_audio_sample(apu);
    }
}

bool apu_irq_pending(const NesApu *apu) {
    if (!apu) return false;
    return apu->frame_irq_flag || apu->dmc.irq_flag;
}

size_t apu_drain_samples(NesApu *apu, float *dst, size_t max_samples) {
    if (!apu || !dst || max_samples == 0) return 0;
    size_t n = apu->ring_count < max_samples ? apu->ring_count : max_samples;
    for (size_t i = 0; i < n; ++i) {
        dst[i] = apu->ring[apu->ring_read];
        apu->ring_read = (apu->ring_read + 1u) % NES_APU_RING_CAP;
    }
    apu->ring_count -= n;
    return n;
}
