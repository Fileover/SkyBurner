---
name: nes-controller-system
description: Implement robust keyboard and gamepad input for NES recompilation projects, including multiple devices, remapping, player seats, hot-plugging, and per-profile bindings.
---

# NES Controller System

## Use this skill when
- Adding multi-controller support, remapping, gamepad selection, hot-plugging, or player-specific bindings.

## Workflow
1. Inspect the project's input backend and distinguish host devices, NES controller ports, and game-specific player seats.
2. Define a canonical NES input state (A, B, Select, Start, Up, Down, Left, Right) and a clear mapping from each device/profile to that state.
3. Add device enumeration, explicit device selection, duplicate-device prevention, disconnected-device handling, and safe neutral input on disconnect.
4. Implement remapping with conflict detection, reset-to-default, per-player profiles, and persistent configuration using existing project conventions.
5. Test keyboard, common gamepads, multiple identical gamepads, hot-plugging, focus loss, simultaneous button presses, and controller disconnect during play.

## Rules
- Do not assume the first connected device is always Player 1.
- Prevent impossible opposing directions if the game or project requires it; document the chosen policy.
- Keep bindings stable across restarts and device enumeration changes where possible.
- Never let a disconnected controller leave a button stuck.
- Do not change stock NES input semantics unintentionally.

## Deliverables
Document mappings, device-selection behavior, configuration format, hot-plug policy, and a test matrix for the supported number of players.
