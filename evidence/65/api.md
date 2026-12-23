# Issue #65 API used by the tests

## Note In

Outlets, in order: `pitch`, `gate`, `velocity`, `pressure`, `slide`, `release_velocity`,
`pitch_bend` (Pitch Bend, -1..1, rest 0), `mod_wheel` (Mod Wheel, 0..1, rest 0),
`expression` (Expression, 0..1, rest 1).

One Choice Parameter: `bend_to_pitch` (Bend to Pitch, Off = 0, On = 1, default 1).

## Engine events

`pmo::Event::Kind` adds `PitchBend`, `ModWheel`, `Expression`.
`pmo::Event` adds `float bend_semitones = 0.0f`.

- `PitchBend`: `value` is the normalized bend in -1..1; `bend_semitones` is the pitch bend in
  semitones added to Pitch when Bend to Pitch is On. Addresses use `port`, `channel`, `key` and
  `note_id` with -1 wildcards; channel messages use `port = 0`, `key = -1`, `note_id = -1`.
- `ModWheel` and `Expression`: `value` is 0..1; same address.
- MIDI, MPE and the note script route a manager channel event to every member channel of the zone
  in the shell and `pmo::render::parse_notes`.

## On-screen entry point

Header `<pmo/controllers.h>`: `pmo::Controller` is `PitchBend = 0`, `ModWheel = 1`,
`Expression = 2`. `pmo::LiveControllers` has `set(Controller, float)`, `release(Controller)`
(Pitch Bend returns to 0; the other two hold), `position(Controller)`, and the audio-side
`take(Controller, float&)` and `publish(Controller, float)`. All methods are lock-free and allocate
nothing.

The test-only extension `PMO_LIVE_PROBE_EXT` appends `set_controller(plugin, which, value)`,
`release_controller(plugin, which)` and `controller_position(plugin, which)` to
`pmo_live_probe_t`.

## Note script and test host

`pmo::render::parse_notes` reads raw `midi`/`mpe` lines for CC 1 (Mod Wheel), CC 11 (Expression),
CC 121 (Reset All Controllers) and 14-bit pitch bend. `pmo-testhost` sends the raw `midi`/`mpe`
lines as CLAP MIDI events and enables the MPE Lower Zone when the script has an `mpe` line.
