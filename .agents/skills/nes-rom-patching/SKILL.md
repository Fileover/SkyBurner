---
name: nes-rom-patching
description: Safely import, validate, apply, and document NES ROM patches and regional revisions, including IPS, BPS, and UPS where appropriate.
---

# NES ROM Patching

## Use this skill when
- Supporting ROM patch files, translations, regional variants, hack patches, or reproducible ROM preparation.

## Workflow
1. Inspect existing ROM loading and revision detection. Record supported mapper, file format, expected size, and known hashes.
2. Choose the patch formats actually needed and use maintained, tested implementations rather than hand-rolling a binary patch parser.
3. Validate source size/hash and patch preconditions before applying. Apply to a user-supplied ROM copy or in memory; never overwrite the original by default.
4. Verify output size/hash when known and report whether the resulting ROM is recognized by the recompilation project.
5. Ensure symbols, hook addresses, cycle seeds, and game-specific metadata match the patched revision. A patched ROM may invalidate all of them.
6. Add tests for malformed patches, wrong source ROM, truncated files, patch ordering, and unchanged originals.

## Rules
- Do not distribute copyrighted ROM images or include them in the repository or generated package.
- Treat each regional/revision/patch combination as a distinct build identity unless proven equivalent.
- Never silently apply a patch to a ROM with an unexpected hash.
- Clearly separate ROM patching from runtime mod packages; they have different compatibility and distribution consequences.

## Deliverables
Document supported patch formats, source ROM requirements, resulting identity/hash, patch order, and recovery/error behavior.
