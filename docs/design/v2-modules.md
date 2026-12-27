# Version 2: building-block Modules 

Approved by the human on 2026-12-23. The rule behind it is ADR-0019. Names, Models and Parameters can still change in each ticket.

Tickets: issue 21 on GitHub lists them all. What is built: `docs/roadmap.md`.

"Reuse" names the code to start from. "New" means small code of our own.

## Math

| # | Module | What it does | Start from |
| --- | --- | --- | --- |
| 1 | Math | Two inputs: subtract, multiply, divide, minimum, maximum, power, remainder | New |
| 2 | Function | One input: absolute, square root, exponential, logarithm, sine, cosine, arctangent, tanh, round, sign | Reuse `pmo/math.h` |
| 3 | Range | Maps one range to another; outside it: pass, clip, wrap or fold | New |
| 4 | Convert | Semitones and Hz, decibels and gain, semitones and ratio | Reuse `pmo/math.h` |
| 5 | Curve | Bends a signal through a curve the user draws | New; needs an editor |
| 6 | Values | Four knobs, each with its own Outlet | New |
| 7 | Accumulate | Running sum with reset and limits; the reverse Model gives the rate of change | New |
| 8 | Statistics | Average, lowest or highest value over a time window | New |
| 9 | Expression | A formula the user types, such as `a * sin(b) + c` | New; first step towards Script |

## Logic

| # | Module | What it does | Start from |
| --- | --- | --- | --- |
| 10 | Compare | Greater, less, equal, inside a window | New |
| 11 | Logic | And, or, exclusive or, not, toggle, latch | New |
| 12 | Select | Picks one of eight inputs | New |
| 13 | Route | Sends one input to one of eight Outlets | New |

## Time

| # | Module | What it does | Start from |
| --- | --- | --- | --- |
| 14 | Clock | Free or tempo-synced pulses, with swing | Reuse LFO's tempo sync |
| 15 | Transport | The host's tempo and position in beats | Reuse `Transport` |
| 16 | Divider | Divides or multiplies a clock | New |
| 17 | Counter | Counts pulses up or down, with reset | New |
| 18 | Edge | A short pulse when a signal rises, falls or changes | Reuse `GateReader` |
| 19 | Gate Length | Sets how long a Gate stays high | New |
| 20 | Gate Delay | Moves a Gate later in time | New |
| 21 | Chance | Lets a pulse through with a set probability, otherwise sends it to a second Outlet | Reuse `pmo/rng.h` |
| 22 | Timer | Measures the time between two pulses | New |
| 23 | Rhythm | Euclidean patterns | New |
| 24 | Sequencer | 16 steps of value and Gate; direction and length | New; needs an editor |

## Control

| # | Module | What it does | Start from |
| --- | --- | --- | --- |
| 25 | Hold | Sample and hold, track and hold | Reuse LFO's sample and hold |
| 26 | Slew | Limits how fast a signal rises and falls; glide | New |
| 27 | Random | Stepped, smooth, random walk, repeating pattern | Reuse LFO and `pmo/rng.h` |
| 28 | Quantizer | Snaps pitch to a scale | New |
| 29 | Follower | Turns the loudness of a sound into a control signal | Reuse Compressor's detector |
| 30 | Segments | Envelope with up to eight points, one-shot or looping | Reuse Envelope; needs an editor |

## Sound

| # | Module | What it does | Start from |
| --- | --- | --- | --- |
| 31 | Comb | Very short tuned delay with feedback: plain delay, comb, allpass | Reuse `DelayLine` |
| 32 | One Pole | Gentle low-pass or high-pass, DC blocker | Reuse `OnePole` and `dc_blocker.h` |
| 33 | Crossfade | Blends two stereo signals | New |
| 34 | Pan | Places a mono signal in stereo | Reuse `pan.h` |
| 35 | Mid/Side | Converts left and right to mid and side, or back | New |
| 36 | Table | Records a signal into memory and reads it back at any position | New |

## MIDI and notes

| # | Module | What it does | Start from |
| --- | --- | --- | --- |
| 37 | CC In | Any MIDI controller as a signal | Reuse Note In's Mod Wheel |
| 38 | MIDI Out | Sends notes and controllers to the host (issue 9) | New |
| 39 | Note Filter | Passes notes by key range, velocity or channel | New |
| 40 | Note Transpose | Moves notes, or snaps them to a scale | New |
| 41 | Note Velocity | Reshapes velocity | New |
| 42 | Chord | Turns one note into several | New |
| 43 | Arpeggiator | Plays held notes in turn | New |
| 44 | Note Delay | Delays or repeats notes | New |

## Looking

| # | Module | What it does | Start from |
| --- | --- | --- | --- |
| 45 | Scope | Draws a signal over time | New; needs a path from Engine to window |
| 46 | Meter | Shows level and exact value | Same path as Scope |

## Already in version 1

| Function | Where |
| --- | --- |
| Add | Mixer. An Inlet takes one Cable (ADR-0014, amended 2026-12-24) |
| Multiply by a fixed amount | Cable Amount |
| Ring modulation, tremolo | VCA |
| Phasor | `Phase` Outlet of LFO, Analog Osc and Operator |
| Single oscillators | Operator, Analog Osc, LFO |
| Wavefolding, clipping, bit and rate crush | Drive |
| Random impulses | Noise (dust), Particles |
| Custom FM synths | Several Operators cabled through `PM` or `FM` |
| Sharper filters | Filter, Analog Filter, EQ |

## Later versions

- **Version 3 candidates:** Mutable Instruments Modules, ready-made FM synth Patches, sampler and SoundFont player, FFT.
- **Version 3 or 4: Script.** People write code that runs as a Module and processes audio, signals and, once notes can travel in a Patch, notes. Compiling to machine code while running may be blocked by some hosts on macOS, so compare it with an interpreter that works on whole blocks before choosing. A script must never crash or stall the host.
- **Not planned:** messages, lists, text, files and networking.

## To settle before tickets

1. **Notes inside a Patch.** Voices start from host notes only (ADR-0009, ADR-0016). Note Filter to Note Delay, and a Sequencer that plays notes by itself, need a way for notes to travel between Modules before Voices start. This needs its own ADR. CC In does not depend on it.
2. **CPU limit for a small block.** Set it from a measurement of the first three blocks, not by guessing. For scale, LFO measured 0.02 to 0.04 % of a core per Voice.
3. **Curve, Sequencer, Segments and Expression** need editors and a way to save drawn or typed data in the Patch. Their editors build on ticket T13.

## Order

1. Math, Range, Compare, Hold, Slew, Comb: they prove the pattern and set the CPU limit.
2. The other Modules without an editor, and CC In. The ADR for notes is written meanwhile.
3. The note Modules and MIDI Out.
4. Scope and Meter, together with the real meters of ticket T12.
5. Curve, Sequencer, Segments and Expression, after T13.

## Done when, for every Module

- It follows `docs/module-interface.md` and passes the shared Module tests.
- Its output is checked against exact expected values, including edges, extreme values and invalid numbers.
- arm64 and x86-64 give identical output.
- Any Module that gave code to it sounds bit-identical to before.
- Its cost per added Voice is measured and within the limit.
