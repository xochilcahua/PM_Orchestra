---
status: accepted
---

# Polyphony and internal sample rate are per-Patch user settings

Instead of a fixed voice count, each Patch sets its own Polyphony (1 for a monosynth, up to 127 or more), so CPU cost scales with what the user actually needs. A Patch may also choose an internal processing rate or quality preset (e.g. eco / normal / high) independent of the host rate. The engine must therefore allocate Voices and resample per Patch rather than assume a constant budget.

Polyphony 1 is a monosynth, with legato, glide and note priority (default: last note) as Patch settings.

_Amended by ADR-0015 (rate classes) and ADR-0016 (Polyphony 1-128)._
