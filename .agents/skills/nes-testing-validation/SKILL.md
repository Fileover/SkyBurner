---
name: nes-testing-validation
description: Build regression and fidelity tests for NES static recompilation projects and their mods, using reference emulators, input vectors, deterministic state comparisons, and reproducible diagnostics.
---

# NES Testing and Validation

## Use this skill when
- Adding or changing core behavior, mods, controls, rendering, save states, co-op, or netplay.
- Diagnosing a regression or claiming compatibility/fidelity.

## Workflow
1. Read existing test scripts and identify the project's trusted reference emulator/version and exact ROM revision.
2. Establish a baseline with deterministic input vectors and capture the strongest available state: CPU/RAM, PPU registers, CIRAM, OAM, palettes, mapper state, audio state, and frame output.
3. Add focused tests before or alongside implementation. Cover normal play and edge states relevant to the change.
4. For fidelity-sensitive changes, compare per-frame state, not screenshots alone. For presentation-only changes, compare native guest output separately from enhanced presentation output.
5. For co-op/netplay, test every supported player count, deterministic seat ordering, complete snapshot equality, rollback injection, and peer convergence.
6. Run the full existing test suite after focused tests. Preserve logs, input vectors, ROM/build identity, and exact command lines for failures.

## Rules
- Never claim byte-exact or cycle-accurate behavior without evidence from the project's actual test harness.
- Distinguish a visual match from a machine-state match.
- Keep reference emulator version and ROM hash explicit.
- Do not hide or delete failing tests to make a feature pass.
- State clearly what is verified, partially verified, and still untested.

## Deliverables
Provide commands run, test results, key logs/artifacts, regression coverage, known failures, and a concise verification statement with exact ROM/build identity.
