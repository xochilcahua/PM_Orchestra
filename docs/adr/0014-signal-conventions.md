---
status: accepted
---

# Signal conventions: pitch in semitones, Cables add to Parameters, stereo as pairs

ADR-0007 makes every Cable a mono float signal. These rules give that signal a meaning, so that Modules built by different people work together without adapters:

- **Pitch** is a MIDI note number in semitones (60 = middle C, 69 = 440 Hz). Frequency Parameters are declared in semitones and displayed in Hz, so a pitch Cable tracks the keyboard with no conversion.
- **Gates** are high above 0.5. Modules find edges to the sample (`GateReader`), never once per block.
- **Velocity, pressure, slide and release velocity** run from 0 to 1. Audio and LFOs are nominally -1 to 1.
- **Every Parameter except a Choice accepts Cables.** A Cable's value, times its **Cable Amount** (default 1), is added to the Parameter in the Parameter's own unit, and the result is clamped to the Parameter's range. Choices take no Cables and are not smoothed.
- **A Parameter has a taper** (linear, or fine for times and rates) that shapes its slider and its Control Slot through `param_from_slot` in `pmo/param_map.h`; Cables always add linearly in the Parameter's unit.
- **Several Cables into one Inlet are summed.** The Mixer is for balance, not for plain addition.
- **Stereo** is a pair of Inlets or Outlets (`Left`, `Right`). An uncabled `Right` Inlet copies `Left`.
- **Sync:** an oscillator's `Phase` Outlet is a 0-1 ramp. A `Sync` Inlet recovers the sub-sample reset time from the ramp's wrap, and treats any other signal as a rising edge.
- **A Module's algorithm selector is a Choice named `Model`**, never "Mode", which means a resonant partial (CONTEXT.md).

## Considered options

Volts per octave and Hz for pitch were rejected: a note number is what Note In produces, and modulation in semitones is musical. "No Cable Amount, use a VCA for depth", as in Pure Data, was rejected because nearly every modulation Cable would then need an extra Module.
