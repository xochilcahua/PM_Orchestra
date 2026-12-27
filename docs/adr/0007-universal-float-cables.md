---
status: accepted
---

# Universal float Cables: anything connects to anything

Every Cable carries plain floating-point samples. Audio, modulation, gates and pitch are all the same kind of signal (as in VCV Rack, not Pure Data's split between signals and messages). We give up the type safety of separate audio/control/event cables so that any Outlet can drive any Inlet, which is the core creative promise. MIDI and MPE enter the Patch through a dedicated Module that turns notes into per-Voice signals.
