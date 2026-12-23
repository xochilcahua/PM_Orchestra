# Note script

`pmo-render patch.json notes.txt` reads a plain-text note script. One event is on each line, timed to the host sample rate's sample index:

```
<sample> <command> <arguments> [field=value ...]
```

`<sample>` is a non-negative whole number. Blank lines and text after `#` are ignored. Events are applied in sample order; events at the same sample keep file order. Parse errors name the line number and fail the render.

## Commands

| Command | Arguments | Result |
|---|---|---|
| `note_on` | `<key> <velocity>` | Starts a note. Key is 0..127 as a MIDI note number; velocity is 0..1. |
| `note_off` | `<key> <release_velocity>` | Releases a note. Release velocity is 0..1. |
| `expr` | `<key> <name> <value>` | A Note Expression on a sounding note. `tuning` is in semitones; `pressure` and `brightness` are 0..1. |
| `slot` | `<slot> <value>` | Sets Control Slot 0..63 to 0..1. |
| `mod` | `<slot> <amount> [port=.. channel=.. key=.. id=..]` | Sets global or per-Note modulation on a Control Slot. Unspecified address fields are -1 wildcards. |
| `midi` | `<status> <data1> <data2>` | Sends one raw MIDI message. Status is 128..255 and data bytes are 0..127. |
| `mpe` | `<status> <data1> <data2>` | Sends one raw MIDI message with the MPE Lower Zone enabled: channel 1 is the Manager with a 2-semitone bend, channels 2 to 16 are Members with 48 semitones. |

Note On steps Pitch (key plus retune plus Tuning) and Velocity for the block, and Gate steps high on the exact sample. Note Off lowers Gate and sets Release Velocity on the exact sample. `tuning` adds semitones to Pitch at the event frame, `pressure` drives the Pressure Outlet and `brightness` drives Slide. Pressure and Slide ramp linearly over 5 ms from the event frame in each Voice; values in the same block before or at the note-on count as first values, and a new note starts at its own first values without a ramp. Control Slot values ramp over 5 ms, and a `mod` with a note address replaces global modulation for that Voice.

Optional fields may follow any command, in any order:

- `channel=<0..15>` (default 0)
- `id=<note id>` (default -1)
- `retune=<semitones>` on `note_on` / `note_off` (default 0; the `note_on` value sets the Voice's retune)

Examples:

```
0 note_on 60 0.8
4800 note_off 60 0.5
12000 expr 60 tuning 0.5
12100 expr 60 pressure 0.4
```

## MIDI and MPE

`midi` and `mpe` take a raw MIDI message as three bytes, written as decimal numbers:
status (128 to 255), data1 and data2 (0 to 127). Note on and off, sustain (CC 64), pressure
(channel pressure and polyphonic aftertouch), pitch bend (14-bit, centred at 8192, divided by
8192 on both sides), CC 1 (Mod Wheel), CC 11 (Expression), CC 121 (Reset All Controllers:
Pitch Bend 0, Mod Wheel 0, Expression 1), CC 74 (Slide), RPN 0 (Pitch Bend Sensitivity) and
RPN 6 (MPE member channel count) are applied. Bend, pressure, CC 74 and RPN ranges are kept per
channel before a note starts and applied on the note's first sample. Note on writes channel
velocity as the Note In Velocity; note off writes the release velocity byte as Release
Velocity. Mod Wheel and Expression follow the note's channel, and in MPE a manager channel
message reaches every Member channel of the zone. Pitch Bend, Mod Wheel and Expression ramp over
5 ms in each Voice and a new note starts at the present values. A pitch bend event also carries
the semitone bend for Note In's `bend_to_pitch` Choice (On by default); Off leaves Pitch to CLAP
Tuning and sends the normalized bend only to the Pitch Bend Outlet.

```
0 midi 144 60 100
0 mpe 225 127 127
100 mpe 145 60 100
```

The first line is a channel 1 note on. The second sets a channel 2 Member bend to its maximum.
The third starts channel 2 at that bend. MIDI lines are applied in sample order, not file order.
The first `mpe` line enables the Lower Zone and resets its ranges at that line's sample time.
RPN 0 and RPN 6 follow the shell's MPE range state: RPN 0 on a Member applies to all Members,
RPN 6 is accepted only on the Manager, and data entry is kept per RPN.

## Render options

`pmo-render` also takes `--host-buffer <N|random>` to exercise host buffer patterns (output is independent of the pattern) and `--dump-schedule` to print the Compiled Schedule and its per-Voice and once-per-Patch sets without rendering. A test build reports Voice Guard events on standard error as `voice guard: <count> event(s)`.
