---
status: accepted
---

# Voices run as lanes inside one Module instance; a Voice Mix Module marks the boundary

The user designs a single voice and sets Polyphony in the Patch settings, as in Vital or Pigments. Internally, each Module exists once and processes all active Voices side by side as SIMD lanes; it is not cloned per Voice. This is much cheaper, and a monophonic Patch pays for one lane only. Everything upstream of a `Voice Mix` Module runs per Voice and everything downstream runs once. A global signal feeding a per-Voice Inlet is broadcast to every Voice. A per-Voice signal entering a global Module without a `Voice Mix` is summed automatically.

## Considered options

Whole-Patch cloning per Voice (Max `poly~`/Pd `clone`), and fixed voice/global zones in the UI (Vital). Both were rejected: cloning costs more CPU, and fixed zones restrict the free graph.

_Amended by ADR-0013 (Lane Groups) and ADR-0016 (which Modules run per Voice)._
