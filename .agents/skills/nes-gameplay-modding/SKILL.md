---
name: nes-gameplay-modding
description: Implement title-specific gameplay modifications in NES recompilations, such as characters, physics, enemies, levels, difficulty, camera rules, and game modes.
---

# NES Gameplay Modding

## Use this skill when
- Changing game rules, character abilities, movement, collision, enemy behavior, difficulty, or game modes.
- Adding optional gameplay patches through the project's mod system.

## Workflow
1. Use `nes-reverse-engineering` to identify the game state, routines, and safe hook points before implementation.
2. Define the feature as a small specification: intended behavior, affected game states, controls, edge cases, compatibility, and how to turn it off.
3. Identify whether the feature can be implemented in host-side recompilation hooks or requires changes to guest/game logic. Keep the distinction explicit.
4. Implement the smallest isolated change. Avoid changing unrelated timing, memory layout, or original game rules.
5. Test title screen, menus, normal play, transitions, death/respawn, pause, game over, and any relevant two-player or special modes.
6. Compare the feature-off path with the original baseline and document intentional deviations when enabled.

## Rules
- Do not assume that adding a second input device creates a second player. Player entities, state, collision, camera, AI targeting, scoring, and UI may all require game-specific changes.
- Preserve original mode behavior and control mappings.
- Keep feature state out of guest memory unless necessary and documented.
- Make gameplay changes configurable and disabled by default unless the user specifies otherwise.
- Never claim broad game compatibility from a test of only one level or state.

## Deliverables
Provide a feature spec, implementation notes, known limitations, a toggle/configuration path, and regression tests for both enabled and disabled behavior.
