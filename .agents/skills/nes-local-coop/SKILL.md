---
name: nes-local-coop
description: Plan and implement local simultaneous co-op or expanded player support in a NES recompilation, including player logic, controller seats, camera, collisions, and shared rules.
---

# NES Local Co-op

## Use this skill when
- Adding simultaneous 2–4 player co-op to a game designed for one or two players.
- Separating controller ports from logical player/character slots.

## Workflow
1. Audit the game's existing player model: entity count, player state, controller polling, camera, enemy targeting, collision, lives, scoring, checkpoints, and pause logic.
2. Decide and document player count, characters, per-player controls, join/leave rules, lives, deaths, respawns, camera policy, and shared-world rules.
3. Separate physical devices, NES controller ports, and logical player seats. Do not assume they are interchangeable.
4. Implement the player state and input routing in isolated steps. Add secondary players only after the original player's path remains stable.
5. Update camera bounds, enemy targeting, collision filtering, object limits, HUD, menus, and all relevant game-state transitions.
6. Test simultaneous movement, overlapping players, deaths, respawns, transformations, camera edges, pause, level transitions, disconnected devices, and maximum player count.

## Rules
- Co-op is a game-specific gameplay modification, not a generic emulator toggle.
- Never silently reinterpret the original 1P/2P modes; provide a distinct mode or explicit setting.
- Establish deterministic update order and stable player-seat identity.
- Avoid requiring more sprites than the NES/recompiler pipeline can safely represent without a documented rendering strategy.
- Keep co-op off by default and preserve stock mode behavior.

## Deliverables
Document player slots, controls, gameplay rules, known edge cases, performance limits, and test coverage for each supported player count.
