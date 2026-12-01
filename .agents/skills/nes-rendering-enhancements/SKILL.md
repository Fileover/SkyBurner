---
name: nes-rendering-enhancements
description: Add optional presentation improvements to NES recompilations, including widescreen, HD texture packs, shaders, filters, scaling, and sprite/rendering enhancements.
---

# NES Rendering Enhancements

## Use this skill when
- Adding widescreen/ultrawide, HD assets, CRT filters, scaling, presentation options, or expanded sprite rendering.

## Workflow
1. Map the rendering pipeline and determine which data is available: PPU registers, nametables, palettes, OAM, scroll, game-side world coordinates, and host presentation buffers.
2. Separate presentation-only changes from changes that alter guest emulation or timing.
3. For widescreen, determine whether off-screen world data and sprite positions are actually available. Do not merely stretch a 256-pixel frame and call it native widescreen.
4. For HD packs, define stable asset identifiers, fallback behavior, pack versioning, and resolution/quality controls.
5. Add shaders/filters as optional presentation stages with sensible defaults and no changes to guest state.
6. Test edge scrolling, sprite clipping, palette changes, transparency, flicker, split-screen/status bars, all aspect ratios, and window resizing.

## Rules
- Preserve the original 256×240 output path and provide a way to compare against it.
- Do not introduce gameplay advantage or expose hidden information without explicitly labeling it as a gameplay-affecting option.
- Do not modify CPU/PPU timing for a visual feature unless the feature explicitly requires it and the trade-off is documented.
- Use graceful fallback when an HD asset is missing or incompatible.
- Validate performance on supported render backends.

## Deliverables
Document the rendering stages, source data used, limitations, asset-pack format, performance impact, and visual regression cases.
