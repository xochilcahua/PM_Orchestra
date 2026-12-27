# Building blocks 4, 5 and 6: exact behaviour

Tickets 14, 15 (without CC In) and 16. The section "All six" of `docs/design/v2-blocks-1.md` holds for every Module here: one template with a scalar and a SIMD form, `finite()` on every Inlet and Outlet, no added delay, Parameters read at every frame, a Choice once per block. "Pulse" and "Rise" mean what they mean in `docs/design/v2-blocks-2.md`; a pulse is `pmo/dsp/pulse.h`. Rounding is to the nearest whole number, halves upwards, exactly.

Groups: new group `Clock` (after `Logic`) for Clock, Transport, Divider, Counter, Timer, Rhythm, Gate Length, Gate Delay. `Modulation` for Random, Quantizer, Follower, Table. `Filters` for One Pole. `Voices and I/O` for Crossfade, Pan, Mid/Side.

## Clock (`clock`)

Inlet `reset` "Reset". Outlets `out` "Pulse", `phase` "Phase".

| Parameter | Range | Default | Curve |
| --- | --- | --- | --- |
| `sync` "Sync" Choice | Free, Tempo | 1 | |
| `rate` "Rate" | 0.01 .. 200 Hz | 2 | logarithmic |
| `division` "Division" Choice | the twenty of LFO | 1/8 | |
| `swing` "Swing" | 0 .. 0.75 | 0 | linear |

- A step is one period. `phase` rises from 0 to 1 within each step and is never 1. `out` pulses at the start of each step.
- Swing makes every second step start later by `swing` steps: the first of a pair lasts `1 + swing`, the second `1 - swing`. Phase runs evenly within each of them. A third is triplet swing.
- Free: starts with a pulse in the first frame. A Rise on Reset starts the pair again with a pulse in that frame. The phase is kept in double precision or with its remainder: over 10 minutes no pulse is off by more than one frame.
- Tempo, host playing: position = `beat / division` at that frame, in double precision, counted in pairs from beat 0. A pulse falls in the first frame at or after its place: compare the step number of this frame with that of the position one frame earlier, both computed from this frame's beat, after adding 1e-6. So jumps and loops neither lose nor invent a pulse. Reset does nothing.
- Tempo, host stopped: runs on freely at the last known tempo from the last position, like LFO. When the host starts, the position is the host's again.
- LFO's table of divisions moves to `core/include/pmo/dsp/divisions.h`; LFO stays bit-identical.

## Transport (`transport`)

No Inlets. Outlets `tempo` "Tempo", `beat` "Beat", `phase` "Beat Phase", `playing` "Playing". No Parameters.

- Tempo in beats per minute. Beat is the position in beats at that frame; while the host stands it does not move. Beat is limited to 1e6. Phase is its fraction from 0 to 1, computed in double precision. Playing is 1 or 0.
- Same in every Lane.

## Divider (`divider`)

Inlets `clock` "Clock", `reset` "Reset". Outlet `out` "Out", pulses.

| Parameter | Range | Default |
| --- | --- | --- |
| `model` "Model" Choice | Divide, Multiply | 0 |
| `amount` "By" | 1 .. 64 | 2 |
| `offset` "Offset" | 0 .. 63 | 0 |

- Both numbers are rounded. Divide passes the Rise number n (from 0 after a reset) when `(n - offset) mod amount == 0`, for negative differences too.
- Multiply: a pulse at each Rise, and `amount - 1` more spread evenly over the length of the last period between two Rises. Before a second Rise only the Rises themselves pass. No pulse is made up after the period is over: a slower clock leaves a gap, a faster one starts anew. Offset does nothing. The k-th pulse falls at round(k * period / amount) frames after the Rise.
- A Rise on Reset sets the count back before a Rise of Clock in the same frame counts.

## Counter (`counter`)

Inlets `up` "Up", `down` "Down", `reset` "Reset". Outlets `out` "Count", `wrap` "Wrap" (pulse).

| Parameter | Range | Default |
| --- | --- | --- |
| `length` "Length" | 1 .. 128 | 8 |
| `step` "Step" | -24 .. 24 | 1 |
| `limit` "At the End" Choice | Wrap, Stop | 0 |

- The count goes from 0 to Length - 1. `out = count * step` (Length rounded, Step as it is). A Rise adds or takes 1; both in one frame cancel.
- Wrap goes round and pulses at `wrap` in both directions. Stop stays at the end, and `wrap` pulses at each Rise that would leave the range.
- Reset gives 0 and wins in its frame. If Length shrinks below the count, the count becomes `count mod length`.

## Timer (`timer`)

Inlets `start` "Start", `stop` "Stop". Outlets `out` "Time", `rate` "Rate", `running` "Elapsed".

- With no Cable at Stop, `out` holds the seconds between the last two Rises of Start. With one, it holds the seconds from a Rise of Start to the next Rise of Stop. Rises of Stop without a Start before them do nothing.
- `rate` is `1 / out`, 0 while nothing has been measured. `running` is the time since the last Rise of Start, 0 before the first and at that Rise, and stops growing at 1000 s.
- Counted in whole frames, so exact.

## Rhythm (`rhythm`)

Inlets `clock` "Clock", `reset` "Reset". Outlets `out` "Hit", `rest` "Rest", both pulses, and `phase` "Position" from 0 to below 1.

Parameters, all rounded: `steps` "Steps" 1 .. 32, default 16; `hits` "Hits" 0 .. 32, default 5; `rotate` "Rotate" 0 .. 31, default 0.

- At each Rise of Clock the position goes to the next step; the first Rise after a reset is step 0. Step s is a hit when `((s + rotate) * hits) mod steps < hits`. Hits above Steps count as Steps. Every other step pulses at `rest`.
- `phase = step / steps`; 0 before the first Rise. A Rise on Reset makes a Rise of Clock in the same frame step 0.
- If Steps shrinks to the position or below, the position becomes `position mod steps` first; the next Rise goes one further.

## Gate Length (`gate_length`)

Inlet `in` "In". Outlets `out` "Out", `end` "End" (pulse).

`model` "Model" Choice: Fixed, Extend, Limit; default 0. `length` "Length", 0.001 .. 10 s, default 0.1, logarithmic.

- Fixed: a Rise starts a Gate of round(length * rate) frames. A new Rise starts the time again without a gap.
- Extend: high while In is high and for Length after it falls. Limit: high while In is high, at most for Length.
- Length is read at every frame against the time already passed. `end` pulses in the frame in which `out` falls.

## Gate Delay (`gate_delay`)

Inlet `in` "In". Outlet `out` "Out". `time` "Time", 0 .. 2 s, default 0.1, `middle(0.2)`. 

- Every Rise and every fall appears round(time * rate) frames later. Time is read at the edge that it delays and is kept for the fall that belongs to the Rise, so a Gate keeps its length. Edges never overtake each other: an edge due before the one in front of it appears together with that one.
- Up to 256 edges wait per Lane. When the store is full, a new Gate is dropped as a whole.
- 0 passes the Gate in the same frame. Outputs are 1 and 0.

## Random (`random`)

Inlets `clock` "Clock", `reset` "Reset". Outlet `out` "Out".

| Parameter | Range | Default |
| --- | --- | --- |
| `model` "Model" Choice | Stepped, Smooth, Walk, Pattern | 0 |
| `rate` "Rate" | 0.01 .. 200 Hz, logarithmic | 2 |
| `amount` "Amount" | 0 .. 1 | 1 |
| `length` "Length" | 1 .. 32 | 8 |
| `change` "Change" | 0 .. 1 | 0 |

- With a Cable at Clock its Rises set the pace and Rate does nothing; otherwise the Module's own clock at Rate, starting with a step in the first frame.
- Values lie from -1 to 1, evenly spread, times Amount at every frame. Stepped: a new one at every step.
- Smooth: glides from one to the next in the shape of LFO's Smooth. With a Cable at Clock the length of the glide is the last period; without one yet, 0.1 s. It arrives and waits, it never jumps.
- Walk: at every step moves by a random distance of up to 0.25, reflected at -1 and 1.
- Pattern: Length values repeat. At each step the value at that place is replaced by a new one with probability Change. A Rise on Reset goes back to the first place and keeps the values. Before the first step the store holds 32 random values.
- Reset does nothing in the other Models. Random numbers are drawn at every frame in every Lane, as in Chance.

## Quantizer (`quantizer`)

Inlets `in` "In", `trigger` "Trigger". Outlets `out` "Out", `change` "Change" (pulse).

Parameters: `scale` "Scale" Choice: Chromatic, Major, Minor, Harmonic Minor, Dorian, Phrygian, Lydian, Mixolydian, Major Pentatonic, Minor Pentatonic, Blues, Whole Tone; default 1. `root` "Root" Choice C .. B, default 0. `transpose` "Transpose", -48 .. 48, default 0, linear.

- `in` is a note number. The output is the nearest note of the scale, the lower one when two are equally near, plus the rounded Transpose. 60 is C.
- So that a wavering input does not flicker, the output moves only when the input is more than 0.1 semitones nearer to another note of the scale than to the present one. The first frame after a reset, and a change of Scale or Root, choose freely.
- With a Cable at Trigger the output changes only at its Rises, without that margin. Before the first Rise it is the quantized input of the first frame.
- `change` pulses when the output note changes, not in the first frame.

## Follower (`follower`)

Inlet `in` "In". Outlet `out` "Out".

`model` "Model" Choice: Peak, RMS; default 0. `attack` "Attack", 0.0001 .. 1 s, default 0.005, logarithmic. `release` "Release", 0.001 .. 5 s, default 0.1, logarithmic. `gain` "Gain", 0 .. 10, default 1, `middle(1)`.

- Peak follows `|in|`, RMS the root of the smoothed `in * in`. One pole each: `y += (x - y) * k` with `k = 1 - exp(-1 / (time * rate))`, Attack while x > y, otherwise Release. RMS smooths the square. Output times Gain, never negative.
- A steady sine of amplitude 1 with Attack = Release = 0.5 s gives 0.7071 within 1 % in RMS after 5 s.

## Table (`table`)

Inlets `in` "In", `write` "Write", `position` "Position". Outlet `out` "Out".

`model` "Record" Choice: Loop, One Shot; default 0. `length` "Length", 0.01 .. 10 s, default 1, logarithmic. `position_offset` "Position", 0 .. 1, default 0, linear. `read` "Read" Choice: Smooth, Step; default 0.

- Memory: 10 s at `Setup::sample_rate` in every Lane, allocated in `prepare`: 2 MB per Voice at 48 kHz. The store is not cleared or touched in `prepare`, so that unused memory costs nothing. The help text says so.
- While Write is above 0.5, `in` is recorded, from the start of the table at each Rise. Length is taken at the Rise in whole frames, at least 4. Loop goes on from the start at the end, One Shot stops there until the next Rise.
- Reading place: `x = position + position_offset`, wrapped to 0 .. 1 by its fraction, times the length. Smooth reads four points with the project's cubic (`pmo/dsp/delay_line.h` kernel) and wraps at the end. Step takes the sample at `floor`.
- Reading happens before writing in a frame. What was never written since the last reset is 0; a reset must not clear 10 s of memory in the audio thread: remember how far has been written.

## One Pole (`one_pole`)

Inlet `in` "In". Outlet `out` "Out". `model` "Model" Choice: Low-Pass, High-Pass, DC Blocker; default 0. `cutoff` "Cutoff", note 0 .. 135 in semitones like Filter's Cutoff, default 100.

- `pmo::dsp::OnePole`, 6 dB per octave, at audio rate. DC Blocker is the high-pass at 5 Hz, whatever Cutoff says. All Models share the state: a change of Model does not start from nothing.
- At the cutoff -3.01 dB within 0.05 dB, up to 0.4 times the sample rate and the top of the knob.

## Crossfade (`crossfade`)

Inlets `left_a` "Left A", `right_a` "Right A", `left_b` "Left B", `right_b` "Right B". Outlets `left` "Left", `right` "Right". `mix` "Mix", 0 .. 1, default 0.5, linear. `model` "Curve" Choice: Equal Power, Linear; default 0.

- Linear: `a * (1 - mix) + b * mix`. Equal Power: cosine and sine through `equal_power_pan`. 0 is exactly A, 1 exactly B, in both.

## Pan (`pan`)

Inlets `in` "In". Outlets `left` "Left", `right` "Right". `pan` "Pan", -1 .. 1, default 0, linear, two-sided display. `model` "Law" Choice: Equal Power, Linear; default 0.

- Equal Power as in Voice Mix: the centre is -3.01 dB. Linear: `left = in * (1 - pan) / 2`, `right = in * (1 + pan) / 2`.

## Mid/Side (`mid_side`)

Inlets `a` "Left / Mid", `b` "Right / Side". Outlets `out_a` "Mid / Left", `out_b` "Side / Right". `model` "Model" Choice: To Mid/Side, To Left/Right; default 0. `width` "Width", 0 .. 2, default 1, linear.

- To Mid/Side: `mid = (l + r) / 2`, `side = (l - r) / 2 * width`. To Left/Right: `l = m + s * width`, `r = m - s * width`. There and back is the input again.

## Bypass

One Pole: `in` to `out`. Crossfade: A to the Outlets. Pan: `in` to both Outlets. Mid/Side: `a` to `out_a`, `b` to `out_b`. All others are silent.
