# Handoff: design phase → v1 delivery (2026-12-13)

From a claude.ai session (research and grilling) to the Claude Code orchestrator. Everything decided lives in the repo; this file only says where things stand and what to do next.

## State

- **Done:** PM research survey (`PM_Orchestra_Research_Report.md`), agent-skills setup (`AGENTS.md`, `docs/agents/`), glossary (`CONTEXT.md`), ADRs 0001–0012, and the delivery workflow (`docs/agents/workflow.md`).
- **Not started:** any code, the v1 spec, and the tickets. The GitHub Issues tracker is empty.
- **Repo:** https://github.com/xochilcahua/PM_Orchestra (`main`).

## What the human wants (beyond the ADRs)

- **Every kind of sound generation that is cheap to include.** v1 must cover physical modeling (KS/waveguide strings, modal Resonators with Mode Tables, particles/PhISEM, bowed and blown models), virtual analog, **wavetable**, **additive**, FM/phase distortion and noise, plus filters, EQ, effects and reverbs.
- **"Maximum sound, minimum Modules"** (ADR-0002): no near-duplicates in any category.
- **Instrument presets** (e-piano, plucked, mallets, percussion) and the sampler/SFZ player come in v2. Keep v1 to Modules, the Engine, the plugin shell, the Patch Bay and the Control Bay.
- **Full MPE and CLAP polyphonic modulation** are first-class (ADR-0011).
- The human **defers all filter/effect/reverb choices** to a researcher: pick the community's gold standards, and only those worth adding.
- High-trust pipeline: test-first, an independent auditor, empirical evidence per ticket (see workflow.md). The human wants to approve the ticket breakdown once and otherwise be left alone unless blocked.

## Next steps for the orchestrator

1. Orient (workflow.md, phase 1).
2. Open and run **research tickets** in parallel (sub-agents, `/research`), each writing to `docs/research/`:
   - **Filters, EQ, effects and reverbs shortlist.** Compare community opinion and technical merit across Surge `sst-filters`/`sst-effects` (GPL3), Vital (GPL3), Airwindows (MIT, 400+ plugins: curate hard), Mutable Instruments (MIT), CloudSeed (MIT), DaisySP, and others found. Decide on a convolution/IR Module. Output: a ranked keep list with a one-line justification each, source file paths and licences.
   - **Oscillator family references.** Choose the best compact sources for VA, wavetable (incl. mip-mapping), additive, FM/PD and noise Modules (Plaits and Vital are the likely leads).
   - **Engine design spikes**, if useful before the spec: CLAP note expressions/polyphonic modulation mapped to voice lanes; ImGui hosting in CLAP via pugl (prior art: clap-imgui, DPF).
3. Derive the **v1 Module catalog** from ADR-0002, report §6–7 (Tier S and Tier A) and the research results. This becomes part of the spec.
4. `/to-spec`, then `/to-tickets` (following the ticket contract), with **wave 1 = the bootstrap**: CMake skeleton, `core/` library, headless render CLI + audio analysis checks, test framework, CI, and a minimal CLAP shell passing clap-validator. Every later ticket depends on this evidence toolkit.
5. Get the human's approval of the breakdown, then run the waves.

## Suggested skills

- `/to-spec` and `/to-tickets` for planning. `/wayfinder` is optional: the remaining fog is small enough for the research tickets above.
- `/research` for the research tickets.
- `/tdd` (test authors), `/implement` (implementers), `/code-review` (auditors).
- `/domain-modeling` whenever a new term or hard-to-reverse decision appears.
- `/diagnosing-bugs` for failing audits.
