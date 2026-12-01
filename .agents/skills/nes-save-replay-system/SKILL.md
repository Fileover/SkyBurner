---
name: nes-save-replay-system
description: Implement save states, rewind, deterministic input recording, replay playback, thumbnails, and compatibility checks for NES recompilation projects.
---

# NES Save and Replay System

## Use this skill when
- Adding save/load states, rewind history, TAS-like input recording, or replay files.

## Workflow
1. Inventory all state required to resume exactly: CPU, PPU, APU, mapper, RAM, CIRAM, OAM, palettes, DMA, controller state, timing counters, and game-specific host-side state.
2. Define a versioned state format with build identity, ROM revision/hash, state schema version, enabled mod set, and relevant gameplay configuration.
3. Make loading transactional: validate the entire record before mutating the running game; reject incompatible/corrupt states safely.
4. Store replay inputs as frame-indexed logical controller states, with metadata and periodic checksums/digests.
5. Implement rewind using bounded snapshots or deterministic replay plus checkpoints; measure memory use and restore cost.
6. Test save/load at menus, active gameplay, transitions, pause, special modes, and with each supported mod configuration.

## Rules
- Do not claim savestates are complete until all state affecting future behavior is captured.
- Replays should identify the exact ROM/build/mod/settings combination used to record them.
- Never load a state from an incompatible online session or mismatched gameplay configuration.
- Corrupt or unsupported files must fail without damaging the current session.
- Avoid storing copyrighted ROM data in state/replay files unless the project has explicitly reviewed the legal and technical implications.

## Deliverables
Document the state inventory, file format/versioning, compatibility rules, recovery behavior, and determinism tests.
