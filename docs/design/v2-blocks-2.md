# Building blocks 2 and 3: exact behaviour

Tickets 12 and 13. The section "All six" of `docs/design/v2-blocks-1.md` holds for every Module here: one template with a scalar and a SIMD form, `finite()` on every Inlet and Outlet, no added delay, Parameters read at every frame, a Choice once per block. "B" means `finite(finite(in b) + value)`. A pulse is 1 for exactly 1 ms, at least one frame, and starts in the frame of its cause; a new cause during a pulse starts its time again.

Groups: `Math` for Function, Convert, Accumulate, Statistics. `Logic` for Logic, Select, Route, Edge, Chance. `Modulation` for Values.

## Function (`function`)

Inlet `in` "In". Outlet `out` "Out". Parameter `model` "Model" Choice, default 0: Absolute, Square Root, Exponential, Logarithm, Sine, Cosine, Arctangent, Tanh, Round, Sign.

- Square Root keeps the sign: `sign(x) * sqrt(|x|)`.
- Exponential `2^x`, stopping at 1e6 for large x. Logarithm `log2(x)`; 0 for x <= 0. Both undo each other.
- Sine and Cosine take turns, not radians: `sin(2 pi x)`; so a Phase Outlet drives them. The turn is reduced to -0.5 .. 0.5 before the multiplication.
- Arctangent `atan(x) * 2 / pi`, from -1 to 1, within 2e-6. `pmo::math` has none: add `atan` for `float` and `f4`.
- Round goes to the nearest whole number, halves upwards, exactly: 0.49999997 gives 0; numbers of 2^23 and more stay as they are.
- Sign gives -1, 0 or 1.

## Convert (`convert`)

Inlet `in` "In". Outlet `out` "Out". Parameter `model` "Model" Choice, default 0: Note to Hz, Hz to Note, dB to Gain, Gain to dB, Semitones to Ratio, Ratio to Semitones.

- Notes are MIDI note numbers, 69 = 440 Hz. The three logarithms never go below -120: note -120 (0.008 Hz), -120 dB, -120 semitones. Everything at or below 0 gives -120, so nothing jumps on the way to 0.
- There and back again returns the start within 0.01 semitone or 0.001 dB in the ranges 0 .. 127, -100 .. 40 dB and -60 .. 60 semitones.

## Values (`values`)

No Inlets. Outlets `out1` .. `out4` "1" .. "4". Parameters `value1` .. `value4` "Value 1" .. "Value 4", -100 .. 100, default 0, two_sided(1). Each Outlet is its Parameter.

## Accumulate (`accumulate`)

Inlets `in` "In", `reset` "Reset". Outlet `out` "Out".

| Parameter | Range | Default | Curve |
| --- | --- | --- | --- |
| `model` "Model" Choice | Sum, Rate | 0 | |
| `limit` "At the Limit" Choice | Stop, Wrap | 0 | |
| `low` "Low" | -100 .. 100 | 0 | two_sided(1) |
| `high` "High" | -100 .. 100 | 1 | two_sided(1) |

- Sum adds `in / sample_rate` at every frame, so an input of 1 rises by 1 per second. It starts at `low`; a Rise on Reset sets it to `low` in that frame, before that frame's input is added.
- Stop keeps it inside `low` .. `high`. Wrap moves it by whole ranges until it is in `low` <= x < `high`. If `high` <= `low`, the output is `low`.
- It must not drift: after 10 minutes at 48 kHz with an input of 0.01 the error is below 0.1 % of the sum. Keep the remainder of each addition.
- Rate gives the change per second, `(in[n] - in[n-1]) * sample_rate`; 0 in the first frame after a reset. `low`, `high`, `limit` and Reset do nothing.

## Statistics (`statistics`)

Inlet `in` "In". Outlet `out` "Out".

| Parameter | Range | Default | Curve |
| --- | --- | --- | --- |
| `model` "Model" Choice | Average, Lowest, Highest | 0 | |
| `window` "Window" | 0.001 .. 1 s | 0.1 | logarithmic |

- The window is the last N frames with N = round(window * rate), at least 1. Until N frames have passed since a reset, only the frames since then count. A change of Model counts as a reset.
- A moving Window takes effect at once and exactly: the result is always that of the last N frames.
- Exact for Lowest and Highest. Average within 1e-5 of the largest sample in the window or 1e-7, whichever is more, also after an hour: a running sum must not drift.
- The cost must not grow with N: about the same for 1 ms and 1 s.
- At most 12 bytes per frame of the longest window and Lane, rounded up to a power of two: about 0.5 MB per Voice at 48 kHz. Memory for 1 s at `Setup::sample_rate` is allocated in `prepare`.

## Logic (`logic`)

Inlets `a` "A", `b` "B". Outlets `out` "Out", `not` "Not": 1 or 0, always opposite. Parameter `model` "Model" Choice, default 0: And, Or, Exclusive Or, Toggle, Latch.

- High means above 0.5.
- Toggle: each Rise of A changes the state; a Rise of B sets it low, also when both rise in one frame.
- Latch: a Rise of A sets it high, a Rise of B sets it low; B wins in one frame.
- After a reset the state is low. Toggle and Latch share the state. The other Models leave it alone. Rises are followed in every Model.

## Select (`select`)

Inlets `in1` .. `in8` "1" .. "8". Outlet `out` "Out". Parameters: `select` "Select", 1 .. 8, default 1, linear; `model` "Between" Choice: Step, Blend; default 0.

- Step takes the Inlet with number `floor(select + 0.5)`. Blend mixes the two nearest linearly: 2.25 is 75 % of 2 and 25 % of 3.
- Step changes at once. It is made for control signals; the help text says that Blend is the one for sound.

## Route (`route`)

Inlet `in` "In". Outlets `out1` .. `out8` "1" .. "8". The same two Parameters as Select, with `select` labelled "Route". Every Outlet that is not chosen is 0. Blend shares the input between the two nearest Outlets linearly, so their sum is the input.

## Edge (`edge`)

Inlet `in` "In". Outlets `rise` "Rise", `fall` "Fall", `change` "Change", each a pulse.

Parameter `threshold` "Threshold", -100 .. 100, default 0.5, two_sided(1). Parameter `amount` "Change By", 0 .. 10, default 0.01, middle(0.5).

- Rise: the input goes from at or below Threshold to above it. Fall: the opposite. Before the first frame the input counts as at or below Threshold.
- Change: the input differs from the value at the last change by more than `amount`. The first frame after a reset sets that value and gives no pulse.

## Chance (`chance`)

Inlet `in` "In". Outlets `out` "Pass", `other` "Other". Parameter `chance` "Chance", 0 .. 1, default 0.5, linear.

- At each Rise of In one random number `u` from `io.rng()` is drawn; `u < chance` sends this Gate to `out`, otherwise to `other`. It stays there until it is low again: the Gate keeps its length, and its height is passed on as it is.
- While In is low both Outlets are 0. Chance 0 never passes, Chance 1 always.
- Lanes draw as `docs/module-interface.md` says, so that scalar and SIMD form agree: draw one number at every frame in every Lane and use it only at a Rise.

## Bypass

Silence for all but Route: `in` to `out1`. Function, Convert, Accumulate and Statistics are silent, because passing the raw input on would send Hz where notes are expected.
