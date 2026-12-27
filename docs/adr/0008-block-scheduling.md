---
status: accepted
---

# Block-based scheduling; feedback loops cost one block

The Engine runs Modules in blocks of samples (user-set, 1–64, default 16) rather than one sample at a time. A Cable that closes a loop gets one block of delay. Coupling that must be sample-exact (e.g. two coupled resonators) is built *inside* a single Module. Per-sample scheduling of the whole graph was rejected because it multiplies per-Module overhead on every Voice. Whether a locked ("baked") Patch can lift this cost is still an open question.

_Amended by ADR-0015: block sizes are powers of two, with one block of constant latency._
