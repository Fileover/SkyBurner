---
name: nes-reverse-engineering
description: Analyze NES/Famicom ROMs and static-recompilation output to understand 6502 code, memory, mapper behavior, game state, and safe modification points. Use before changing gameplay or adding title-specific features.
---

# NES Reverse Engineering

## Use this skill when
- A feature requires changing game logic, player state, camera behavior, collision, timing, or rendering.
- The location or meaning of a RAM address, routine, hook, or recompiled symbol is uncertain.
- A feature works in one level/state but fails elsewhere.

## Workflow
1. Read the repository's `AGENTS.md`, build instructions, recompiler documentation, game notes, and existing patches before exploring.
2. Identify the exact ROM revision using documented hashes and mapper information. Never assume US/EU/Japan revisions share addresses or behavior.
3. Trace the relevant 6502 routines and data flow. Use the project's existing disassembler, symbol map, tracing, debugger, emulator, or memory-dump tooling where available.
4. Record RAM addresses, bit fields, timing assumptions, call sites, and state transitions with evidence. Distinguish confirmed facts from hypotheses.
5. Find a stable modification point in generated/recompiled code. Confirm the routine is actually compiled to native code and that the hook can execute; a declared hook that is never reached is not useful.
6. Build a minimal experiment and compare behavior against a trusted reference emulator using the same ROM revision and inputs.

## Rules
- Do not guess RAM addresses, function names, cycle counts, or mapper behavior.
- Do not patch raw ROM bytes unless the task explicitly requires a ROM patch and the change is documented.
- Preserve original behavior when a feature is disabled.
- Treat timing-sensitive code, NMI/IRQ handlers, DMA, PPU/APU access, and mapper writes as high-risk areas.
- Keep a research note with address, purpose, evidence, test case, and revision/hash.

## Deliverables
Provide a short technical note describing the relevant routines/state, confirmed hook points, revision constraints, risks, and a reproducible test. Do not start a broad gameplay rewrite before the analysis is credible.
