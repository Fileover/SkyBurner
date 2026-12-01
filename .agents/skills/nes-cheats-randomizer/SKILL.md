---
name: nes-cheats-randomizer
description: Add cheat-code support and configurable randomizers to NES recompilations with validation, reversible changes, seeded randomness, and clear compatibility rules.
---

# NES Cheats and Randomizer

## Use this skill when
- Adding Game Genie-style codes, memory freezes, unlocks, gameplay modifiers, or seeded randomizers.

## Workflow
1. Inspect existing cheat support and determine whether codes target ROM addresses, CPU address space, or host-side hooks.
2. Define supported formats and validate code length, address ranges, values, and game/revision compatibility.
3. Apply changes at a documented point in the frame/update lifecycle. Track original values so disabling a freeze restores the correct state.
4. For randomizers, use an explicit seed and deterministic generation order. Save the seed and configuration with the run/replay.
5. Add UI or command-line controls, import/export, per-code enable/disable, and clear error reporting.
6. Test invalid codes, duplicate/conflicting codes, toggling during play, reset, save/load, replay, and online restrictions.

## Rules
- Never write arbitrary addresses without validation and a known target/revision.
- Avoid silently carrying a cheat across games or ROM revisions.
- Randomizer output must be reproducible from the same seed and configuration.
- Make cheats and randomizers opt-in and visibly indicate when they alter the original game.
- Declare incompatibility with rollback netplay unless cheat state is synchronized and included in session agreement.

## Deliverables
Document formats, address semantics, compatibility, reversible behavior, seed handling, and tests for enabling/disabling features.
