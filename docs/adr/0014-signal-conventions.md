---
status: accepted
---

# Signal conventions: pitch in semitones, Cables add to Parameters, stereo as pairs

ADR-0007 makes every Cable a mono float signal. These rules give that signal a meaning, so that Modules built by different people work together without adapters:

- **Pitch** is a MIDI note number in semitones (60 = middle C, 69 = 440 Hz). Frequency Parameters are declared in semitones and displayed in Hz, so a pitch Cable tracks the keyboard with no conversion.
- **Gates** are high above 0.5. Modules find edges to the sample (`GateReader`), never once per block.
- **Velocity, pressure, slide and release velocity** run from 0 to 1. Audio and LFOs are nominally -1 to 1.
- **Every Parameter except a Choice accepts Cables.** A Cable's value, times its **Cable Amount** (default 1), is added to the Parameter in the Parameter's own unit, and the result is clamped to the Parameter's range. Choices take no Cables and are not smoothed.
- **A Parameter has a knob curve** (`Curve` in `pmo/module.h`: linear, logarithmic, a named middle value, two-sided, or linear with squeezed ends) that shapes its knob in every view, its Control Slot and its host lane through `pmo/param_map.h`; Cables always add linearly in the Parameter's unit. (2026-12-25: replaces the two tapers, linear and fine.)
- **One Cable per Inlet.** A Cable dropped on a used Inlet or Parameter replaces the one that is there, as in most modular systems. Signals are combined with a Mixer, where it can be seen. A Patch saved with several Cables on one Inlet still loads, and they are summed, so it sounds the same.
- (Until 2026-12-24 several Cables could be dropped on one Inlet and were summed. The human found that unclear when playing.)
- **Stereo** is a pair of Inlets or Outlets (`Left`, `Right`). An uncabled `Right` Inlet copies `Left`.
- **Sync:** an oscillator's `Phase` Outlet is a 0-1 ramp. A `Sync` Inlet recovers the sub-sample reset time from the ramp's wrap, and treats any other signal as a rising edge.
- **A Module's algorithm selector is a Choice named `Model`**, never "Mode", which means a resonant partial (CONTEXT.md).

## Considered options

Volts per octave and Hz for pitch were rejected: a note number is what Note In produces, and modulation in semitones is musical. "No Cable Amount, use a VCA for depth", as in Pure Data, was rejected because nearly every modulation Cable would then need an extra Module.
