---
status: accepted
---

# Scope: a creative compilation of existing lightweight engines, not realism

We recreate engines that already exist and are open or well documented (Karplus-Strong, waveguides, modal banks, PhISEM, STK-style winds/bowed models, Mutable-style engines, classic oscillators, filters, effects). We explicitly do **not** target Pianoteq/SWAM/Yamaha-VL-level realism, run-time FEM, waveguide meshes, large FDTD or neural models (see `PM_Orchestra_Research_Report.md` §7).

## Curation rule: maximum sound, minimum Modules

_Amended by ADR-0019 (2026-12-23): modularity comes first, and building-block Modules are allowed._

Add the fewest Modules that open the most sounds. A Module is added only if it produces something the existing set cannot (a new synthesis method, a distinctly different character), at low implementation cost. Near-duplicates are rejected unless the difference is truly justified; this applies to every category (reverbs, filters, effects, oscillators), and it is why we curate Airwindows, sst-* and Vital code rather than importing them wholesale.

## Synthesis coverage

Within that rule, aim to cover every cheap-to-implement kind of sound generation: physical modeling (strings, modal, particles, winds/bowed), virtual analog, wavetable, additive, FM/phase distortion, noise, and (v2) sampling.

## Deferred to v2

- A simple sampler (Ableton Simpler-like) and a lightweight SFZ/SoundFont player Module.
- Visualizer Modules.
- An impulse-response (convolution) Module is a candidate, decided during the effects research.
- Instrument presets (e-piano, plucked, mallets, percussion) built on the v1 Modules.
- Stretch goals: granular Exciter (first candidate), small mass-spring networks, a finite-difference stiff string, Foley interactions (rolling, crumpling, liquids).
