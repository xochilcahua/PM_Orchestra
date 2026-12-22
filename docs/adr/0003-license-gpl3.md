---
status: accepted
---

# License the project GPL-3.0-or-later to maximise code reuse

The project will be open source, and the priority is borrowing from as many existing engines as possible. GPL-3.0-or-later lets us combine permissive code (Mutable Instruments MIT, STK, DaisySP, Faust-generated code, Airwindows, CloudSeed) **and** GPL-3 code (Surge XT, RipplerX, Sapphire, SDT). A permissive license would bar the GPL sources. Each borrowed file keeps its original copyright header, and `THIRD_PARTY.md` must list every source.

## Consequences

- The framework/SDK licenses must be GPL-3 compatible (VST3 SDK ≥3.8 MIT and CLAP MIT are; JUCE would be used under AGPLv3 or a JUCE licence: to resolve in the framework decision).
