---
status: accepted
---

# Modular any-to-any patch graph, not a fixed instrument topology

PM Orchestra is a modular environment: every Module (physical-modeling engine, oscillator, filter, effect) exposes Inlets/Outlets and any Outlet can be cabled to any compatible Inlet (e.g. ten detuned Karplus-Strong strings modulating an FM oscillator, feeding a modal Resonator). We chose this over the fixed "Exciter → Resonator A/B → Body → FX" chain used by Chromaphone/Collision because the goal is a creative compilation of engines, not a set of fixed instruments. Instrument recipes (e-piano, plucked, mallets, percussion) become Patches/presets built from the same Modules, which also keeps the code base small.

## Consequences

- The engine needs a general graph scheduler (ordering, feedback handling, block vs per-sample processing): an open design question.
- UI cost is contained by ADR-0004.
