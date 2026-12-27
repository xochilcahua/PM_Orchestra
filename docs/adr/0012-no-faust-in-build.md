---
status: accepted
---

# Faust is not part of the build

All DSP ships as C++ (ported or vendored from Mutable Instruments, STK, DaisySP, sst-*, Airwindows, Vital). Faust may be used to prototype or as a reference, but no Faust compiler or generated code is required to build. Once GPL-3 sources were allowed (ADR-0003), its library advantage shrank, and one language and toolchain keeps the project lean.
