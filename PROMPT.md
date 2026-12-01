# Implementation Prompt — NES Recomp Enhancement Pack

> **Language / Idioma:** **English (en-US, Primary)** | [Português (pt-BR, Secundário)](./docs/pt-BR/PROMPT.md)

Analyze this repository and read [`AGENTS.md`](./AGENTS.md) before modifying any file. Use the relevant skills in [`.agents/skills/`](./.agents/skills/). First identify the game, ROM revision/hash, recompiler architecture, existing hooks, input/rendering/save systems, and build/test commands. Do not assume features such as co-op, mods, widescreen, or rollback are generic: they may require reverse engineering and title-specific changes to recompiled logic.

Present a short, prioritized plan and implement the highest-value feature the current architecture genuinely supports. Preserve stock behavior when optional features are disabled. Prefer small, isolated, configurable changes. Do not invent memory addresses or hooks, never silently alter original ROMs, and never claim compatibility without running tests. Add tests, run the relevant build/test commands, and document what works, limitations, and pending gaps. If research or infrastructure is missing for a feature, explain the blocker and implement a safe prerequisite rather than faking support. Maintain primary documentation in `en-US` and secondary documentation in `docs/pt-BR/`, and answer the user in the language they used.
