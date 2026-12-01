---
name: nes-mod-framework
description: Design or extend a safe, maintainable mod/package system for NES static-recompilation projects, including manifests, profiles, dependencies, conflicts, settings, and launcher integration.
---

# NES Mod Framework

## Use this skill when
- Adding a mod manager, package format, mod profiles, per-mod settings, or runtime feature toggles.
- Converting one-off game patches into maintainable optional mods.

## Workflow
1. Inspect the project's existing launcher, configuration system, plugin hooks, patch mechanism, and packaging conventions. Extend them instead of creating a parallel system.
2. Define a versioned manifest with a stable mod ID, name, version, description, target game/revision, feature category, dependencies, conflicts, settings schema, and compatibility requirements.
3. Separate presentation-only changes from simulation/gameplay changes. Declare which mods affect determinism, save states, replays, or online compatibility.
4. Implement deterministic load order, dependency validation, conflict reporting, enable/disable behavior, and safe defaults. Keep all optional mods disabled unless the project already has an established default policy.
5. Add launcher controls and clear errors for missing dependencies, unsupported game revisions, invalid settings, or incompatible combinations.
6. Test clean install, update, removal, profile switching, missing files, conflicting mods, and a no-mod baseline.

## Rules
- Do not modify the user's source ROM as the default mod installation mechanism.
- Do not execute arbitrary downloaded code or scripts without an explicit, documented trust model.
- Prefer declarative manifests and narrow, documented hooks over unrestricted memory writes.
- A disabled mod must leave the original game behavior unchanged.
- Include mod IDs, versions, and relevant settings in diagnostic output and deterministic session metadata.

## Deliverables
Document the package format, compatibility rules, load order, UI behavior, and an example minimal mod. Include tests proving that no mods enabled preserves the baseline.
