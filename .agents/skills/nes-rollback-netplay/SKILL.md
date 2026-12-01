---
name: nes-rollback-netplay
description: Design and implement deterministic online play for NES recompilations using input exchange, state snapshots, rollback, lobby/session agreement, and desync diagnostics.
---

# NES Rollback Netplay

## Use this skill when
- Adding online multiplayer, rollback, matchmaking/lobbies, or network session validation.

## Prerequisites
Do not begin rollback implementation until the simulation can be advanced deterministically and the project can capture/restore all state that affects future output.

## Workflow
1. Audit determinism: CPU, PPU, APU, mapper, DMA, input, host-side gameplay state, timing, random seeds, and any asynchronous work.
2. Define a complete snapshot containing every value needed to resume exactly. Include game-specific host enhancements and logical player seats.
3. Implement deterministic input frames, input delay/prediction, rollback/resimulation, confirmed-frame handling, and bounded snapshot storage.
4. Establish a session handshake covering executable/build identity, ROM revision/hash, gameplay mode, player count, mod set and versions, relevant settings, and protocol version.
5. Add lobby lifecycle, player-seat assignment, disconnect handling, latency display, error states, and a clear online/offline boundary.
6. Test two peers first, then more peers. Inject latency, jitter, packet loss, delayed inputs, and forced rollback. Compare complete state digests after convergence.

## Rules
- Never assume frame rate matching alone guarantees determinism.
- Reject incompatible peers before the match begins; do not silently disable or alter mods to force compatibility.
- Lock or reject save/load, rewind, cheats, and settings that can invalidate a network session unless explicitly designed for synchronization.
- Keep network I/O out of the deterministic simulation step.
- Use bounded queues/buffers and validate all network input.
- Do not advertise internet-ready multiplayer based only on localhost tests; distinguish LAN, WAN, and real-user validation.

## Deliverables
Provide the state inventory, protocol/session compatibility fields, rollback design, test harness, desync diagnostics, and a clear list of unverified network conditions.
