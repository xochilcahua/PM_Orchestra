---
status: accepted
---

# Modules process Lanes in Lane Groups of four, against one small interface

Every Module is written against one interface (`docs/research/engine-voice-lanes-and-clap.md` §2). Each Voice is computed in a Lane. Lanes come in Lane Groups of four on every CPU, stored sample-major (`f4[frames]`), and the Lane count is padded to a multiple of four. A Module is a struct with a static `ModuleInfo` and `prepare`/`reset`/`process`. It takes one of two forms: a scalar form that renders one Lane with plain `float` buffers, so code ported from Mutable Instruments, STK and similar drops in unchanged, or a SIMD form that renders one Lane Group with our own `f4` type, built on SIMDe. Modules start scalar and move to SIMD only where a benchmark shows a gain. A Module never learns whether it runs per Voice or once per Patch.

The Engine hands a Module complete, valid, audio-rate buffers: every Parameter is already smoothed, modulated, cabled and clamped, and an Inlet with no Cable reads zeros. Modules hold all their state in members, take randomness only from the Engine's per-Lane generator, and use `pmo::math` rather than libm.

**Determinism:** build with `-ffp-contract=off` and never `-ffast-math`, flush denormals, and use no AVX2 or FMA paths (SSE4.2 baseline on x86-64). A SIMD port can then be tested bit for bit against its scalar version, and a seeded render is bit-identical on one machine. This was measured at about 25% extra cost on a worst-case filter, in exchange for exact tests.

## Considered options

Relying on compiler auto-vectorisation was rejected: it refused the plain Lane loop and was unstable across optimisation levels. Groups of eight were 17% faster in one test, but they double the smallest unit of work and give a different memory layout per CPU.

## Consequences

- In a monophonic Patch a SIMD Module still computes four Lanes. One Lane Group measured 50 ns against 43 ns for one scalar Lane, so ADR-0009's "a monophonic Patch pays for one lane only" holds approximately.
- A scalar Module pays a small interleaving cost at its boundary.
