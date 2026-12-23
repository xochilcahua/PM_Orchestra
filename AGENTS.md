# PM Orchestra

A lightweight, open-source (GPL-3.0-or-later) modular synthesis plugin. It compiles existing physical-modeling, classic synthesis, filter and effect algorithms into one CLAP-first plugin, where any Module can be cabled to any other.

## Priorities

The human's order, for the Engine, every Module, the UI, tickets, tests and audits (2026-12-16). When two conflict, the higher one wins.

0. **It works.** No bugs, crashes, invalid numbers or lost work. This is a precondition, not something to trade.
1. **Sound quality.** Always more important than performance.
2. **Scaling.** What each added Voice costs matters more than what the first one costs. A Module may cost 2% for one Voice if 64 Voices cost hardly more.
3. **Cost of a single instance.** Good, but last. It matters least for what runs once per Patch, such as Reverb or Compressor: there, spend the CPU if it makes the sound better.

How they are measured: "Quality, scaling, cost" in `docs/agents/workflow.md`.

## Start here

1. `CONTEXT.md`: the glossary. Use its terms exactly.
2. `docs/adr/`: every decision so far (0001–0018). Do not contradict an ADR silently.
3. `docs/agents/workflow.md`: how work is planned, tested, implemented and audited. OpenCode workers: `docs/agents/opencode.md`.
4. The newest file in `docs/handoff/`: where the project stands right now.
5. `PM_Orchestra_Research_Report.md`: the background survey of PM techniques, codebases and licences.
6. `docs/module-interface.md`, `docs/core-api.md`, `docs/tools.md`, `docs/test-numbers.md`: contracts moved out of code comments.

## Stack and layout

C++20, bare CLAP + clap-wrapper, Dear ImGui + imgui-node-editor, pugl + OpenGL 3, CMake (ADR-0006). Planned repo layout:

- `core/`: the Engine (graph, Compiled Schedule, voice lanes). No CLAP or GUI dependencies.
- `modules/`: one folder per Module, self-registering.
- `third_party/`: vendored sources with their original licence headers.
- `shell/`: the CLAP plugin and UI.
- `tools/`: the headless render CLI and analysis tools.
- `tests/`
- `evidence/`
- `parked/`: work postponed out of the build, one folder per parked Module. Nothing under it is built, registered, shipped or tested.

## Code style

No comments in first-party code, tests, build files or scripts. Names, types and small functions explain the code; contracts and reasons go in `docs/`, the ADRs or the commit message. The only exceptions are lines that a licence or a tool needs: the SPDX line, original copyright and licence headers, a one-line source and commit for ported code, shebangs, and compiler or linter directives. Vendored code in `third_party/` stays as it is.

## Two-way and one-way doors

Do what can be undone without asking. Never do what can't be undone without tests, two blind audits and the human's yes to that one action. Definitions and steps: `docs/agents/workflow.md`.

## Agent skills

### Issue tracker

Issues live in GitHub Issues (`xochilcahua/PM_Orchestra`), managed with the `gh` CLI. See `docs/agents/issue-tracker.md`.

### Triage labels

Default vocabulary: `needs-triage`, `needs-info`, `ready-for-agent`, `ready-for-human`, `wontfix`. See `docs/agents/triage-labels.md`.

### Domain docs

Single-context: one `CONTEXT.md` plus `docs/adr/` at the repo root. See `docs/agents/domain.md`.
