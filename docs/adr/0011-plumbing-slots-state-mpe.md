---
status: accepted
---

# Host plumbing: 64 fixed Control Slots, Patch JSON as state, Note In for MPE

- **Parameters:** hosts expect a fixed parameter list, but Patches change shape. We therefore expose a fixed pool of 64 host-visible Control Slots, and each Exposed Control is assigned to one. CLAP per-voice modulation targets these Slots. Rebuilding the host parameter list on every edit was rejected because it breaks automation.
- **State:** plugin state and presets are the same Patch JSON (graph, Parameters, Slot mapping, settings, format version).
- **MPE:** a `Note In` Module outputs per-Voice pitch, gate, velocity, pressure, slide, release velocity, pitch bend, mod wheel and expression (amended 2026-12-22: three controller Outlets and the `bend_to_pitch` Choice; CC 1, CC 11, CC 121 and on-screen moves share the channel controller path). It is fed by both MPE MIDI (default bend range: 48 semitones) and CLAP note expressions.
- **GUI:** Dear ImGui drawn via pugl + OpenGL 3 for v1; Metal is revisited only if macOS forces it.
