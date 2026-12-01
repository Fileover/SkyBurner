#include "cpu6502.h"
#include <string.h>

Cpu6502 cpu;
void (*cyc_cpu_rts_observer)(void) = NULL;
uint8_t (*cyc_cpu_ram_read_policy)(uint16_t pc, uint16_t addr, uint8_t value) = NULL;

void cpu_power_on(void) {
    memset(&cpu, 0, sizeof(cpu));
    cpu.i = 1;
    cpu.power_on = 1;
    cpu.do_reset = 1;
}

void cpu_nmi_input(bool asserted) {
    uint8_t level = asserted ? 1u : 0u;
    if (level && !cpu.nmi_input) {
        cpu.nmi_edge = 1;
    }
    cpu.nmi_input = level;
}

void cpu_power_on_sequence(void) {
    hw_cycle_start(0, HW_IDLE);
    hw_cycle_finish(false);

    /* Reset sequence: two dummy PC reads, three stack reads, then $FFFC/$FFFD. */
    cpu_read(cpu.pc, 0);
    cpu_read(cpu.pc, 0);
    cpu_read((uint16_t)(0x0100u | cpu.s--), 0);
    cpu_read((uint16_t)(0x0100u | cpu.s--), 0);
    cpu_read((uint16_t)(0x0100u | cpu.s--), 0);
    cpu.i = 1;
    uint8_t lo = cpu_read(0xFFFCu, 0);
    uint8_t hi = cpu_read(0xFFFDu, CYC_DONE);
    cpu.pc = (uint16_t)(lo | ((uint16_t)hi << 8));
    cpu.power_on = 0;
    cpu.do_reset = 0;
    cpu.do_nmi = 0;
    cpu.do_irq = 0;
    cpu.nmi_edge = 0;
}

void cpu_interrupt(bool brk) {
    if (brk) {
        cpu_read((uint16_t)(cpu.pc + 1u), 0);
        cpu.pc = (uint16_t)(cpu.pc + 2u);
    } else {
        cpu_read(cpu.pc, 0);
    }

    if (cpu.do_reset) {
        cpu_read((uint16_t)(0x0100u | cpu.s--), 0);
        cpu_read((uint16_t)(0x0100u | cpu.s--), 0);
        cpu_read((uint16_t)(0x0100u | cpu.s--), 0);
    } else {
        cpu_write((uint16_t)(0x0100u | cpu.s--), (uint8_t)(cpu.pc >> 8), 0);
        cpu_write((uint16_t)(0x0100u | cpu.s--), (uint8_t)(cpu.pc & 0xFFu), 0);
        cpu_write((uint16_t)(0x0100u | cpu.s--), cpu_get_p(brk ? 1u : 0u), 0);
    }

    uint16_t vec;
    if (cpu.do_reset) {
        vec = 0xFFFCu;
        cpu.do_reset = 0;
    } else if (cpu.do_nmi || cpu.nmi_edge) {
        vec = 0xFFFAu;
        cpu.do_nmi = 0;
        cpu.nmi_edge = 0;
    } else {
        vec = 0xFFFEu;
        cpu.do_irq = 0;
    }

    cpu.i = 1;
    uint8_t lo = cpu_read(vec, 0);
    uint8_t hi = cpu_read((uint16_t)(vec + 1u), CYC_DONE);
    cpu.pc = (uint16_t)(lo | ((uint16_t)hi << 8));
}

void cpu_jam(void) {
    cpu.jammed = 1;
    cpu_jam_cycle();
}

void cpu_jam_cycle(void) {
    cpu_read(0xFFFFu, 0);
}
