# Building blocks 1: exact behaviour

Ticket 11. Rules: ADR-0019, `docs/module-interface.md`. Tests and code are written from this page by different agents; where they disagree, this page decides.

## All six

- Each Module is one template over `float` and `f4`, with a scalar form `<Name>Scalar` for tests and the registered SIMD form `<Name>`, as in `modules/vca/`. Both give identical bits.
- Folder and type name are the same: `modules/<type>/<type>.h` and `.cpp`, namespace `pmo::<type>`. `math` would hide `pmo::math`, so that one uses the namespace `pmo::math_block` and the struct names `Math`, `MathScalar`.
- Shared code: `core/include/pmo/dsp/finite.h` with `template <class T> T finite(T x)` in `pmo::dsp`: a NaN or an infinity becomes 0, anything else is clamped to -1e6 .. 1e6. Every sample read from an Inlet and every sample written to an Outlet goes through it. One bad sample never stays in a Module's state.
- "B" below means `finite(finite(in b) + value)`: the Inlet plus the `value` knob, so a knob alone is enough.
- No added delay: an Outlet answers in the same frame.
- A Parameter is read at every frame, a Choice once per block.
- Group in the Module list: `Math` for Math and Range, `Logic` for Compare, `Modulation` for Hold and Slew, `Effects` for Comb.

## Math (`math`)

Inlets `a` "A", `b` "B". Outlet `out` "Out".

| Parameter | Range | Default | Curve |
| --- | --- | --- | --- |
| `model` "Model" Choice | Subtract, Multiply, Divide, Minimum, Maximum, Power, Remainder | 1 | |
| `value` "Value" | -100 .. 100 | 0 | two_sided(1) |

- Subtract `A - B`. Multiply `A * B`. Minimum, Maximum: the smaller, the larger.
- Divide `A / B`; 0 when B is 0.
- Power: B = 0 gives 1. Otherwise A = 0 gives 0. Otherwise the sign of A times `exp2(B * log2(|A|))` from `pmo::math`.
- Remainder `A - B * floor(A / B)`, so it has the sign of B and is smaller than B in size; 0 when B is 0. If rounding makes it equal to B, or gives it the wrong sign, it is 0.

## Range (`range`)

Inlet `in` "In". Outlet `out` "Out".

| Parameter | Range | Default | Curve |
| --- | --- | --- | --- |
| `model` "Outside" Choice | Pass, Clip, Wrap, Fold | 1 | |
| `in_low` "In Low" | -100 .. 100 | -1 | two_sided(1) |
| `in_high` "In High" | -100 .. 100 | 1 | two_sided(1) |
| `out_low` "Out Low" | -100 .. 100 | 0 | two_sided(1) |
| `out_high` "Out High" | -100 .. 100 | 1 | two_sided(1) |

- `t = (in - in_low) / (in_high - in_low)`; 0 when both ends are equal. The ends may be reversed.
- Pass keeps `t`. Clip limits it to 0 .. 1. Wrap takes `t - floor(t)`. Fold takes `u = t - 2 * floor(t / 2)`, then `2 - u` where `u` is above 1.
- `out = out_low + t * (out_high - out_low)`. Clip gives exactly `out_low` and `out_high` at its ends.

## Compare (`compare`)

Inlets `a` "A", `b` "B". Outlets `out` "Out", `not` "Not": 1 or 0, always opposite.

| Parameter | Range | Default | Curve |
| --- | --- | --- | --- |
| `model` "Model" Choice | Greater, Less, Inside | 0 | |
| `value` "Value" | -100 .. 100 | 0 | two_sided(1) |
| `width` "Width" | 0 .. 10 | 0 | middle(0.5) |

- Greater: goes high when A > B, stays high until A <= B - width.
- Less: goes high when A < B, stays high until A >= B + width.
- Inside: high while |A - B| <= width. With width 0 that means equal.
- After a reset the state is low. Greater and Less share one state, which every Model keeps up to date.

## Hold (`hold`)

Inlets `in` "In", `trigger` "Trigger". Outlet `out` "Out". Parameter `model` "Model" Choice: Sample, Track; default 0.

- Sample: at each Rise of Trigger the output becomes `in` of that frame and stays.
- Track: the output follows `in` while Trigger is high, and keeps the last value of that time while it is low.
- After a reset the held value is 0. Trigger is read with `GateReader`.

## Slew (`slew`)

Inlet `in` "In". Outlet `out` "Out".

| Parameter | Range | Default | Curve |
| --- | --- | --- | --- |
| `model` "Model" Choice | Linear, Smooth | 0 | |
| `rise` "Rise" | 0 .. 10 s | 0.1 | middle(0.3) |
| `fall` "Fall" | 0 .. 10 s | 0.1 | middle(0.3) |

- `rise` is used while the input is above the output, `fall` while it is below.
- Linear: moves by 1 per Time, whatever the distance, and lands exactly on the input.
- Smooth: covers 99 % of a step in Time: `c = 1 - exp2(-log2(100) / (time * rate))`, `y += c * (x - y)`.
- A Time below one frame means no delay: the output equals the input.
- The first frame after a reset jumps to the input: a new Voice does not glide from 0.
- It must not stall. At 192 kHz, 10 s and values near 100 a plain `float` sum stops moving, so the remainder of each addition is kept. Linear reaches a new input within 0.1 % of the expected time. Smooth ends within 0.001 of the input after three times Time.

## Comb (`comb`)

Inlet `in` "In". Outlet `out` "Out".

| Parameter | Range | Default | Curve |
| --- | --- | --- | --- |
| `model` "Model" Choice | Delay, Comb, Allpass | 1 | |
| `pitch` "Pitch" | 0 .. 127 semitones | 69 | linear |
| `feedback` "Feedback" | -0.995 .. 0.995 | 0.9 | two_sided(0.8) |

- Delay time in frames: `D = rate / note_to_freq(pitch)`, never below 2, read with `read_lagrange3` of `pmo::dsp::DelayLine`. `D` counts the whole way around the loop.
- Delay: `out[n] = in[n - D]`. Feedback does nothing.
- Comb: `y[n] = s * in[n] + g * y[n - D]` with `g` = feedback and `s = sqrt(1 - g * g)`, so that noise comes out as loud as it goes in.
- Allpass: `v[n] = in[n] + g * v[n - D]`, `out[n] = v[n - D] - g * v[n]`.
- Loudness is checked with noise below 4 kHz: a delay between two samples loses some treble, up to 0.6 dB on white noise, as in Delay.
- In tune within 3 cents from 55 to 1760 Hz at 48 kHz, measured on the ringing of Comb at feedback 0.98.
- The buffer fits pitch 0 at `Setup::sample_rate`. Only one Model runs at a time. At a change of Model the output fades to silence over 5 ms while the old Model goes on. Then the buffer is emptied, the new Model takes over, and its INPUT fades in over 5 ms; the output needs no second fade, because everything in the new Model grows from that input. So no edge is ever written into the buffer, where it would come round again, and no change is louder than the sound before or after it. The first block after a reset does not fade.
- `max_silent_frames()` is the largest current `D`, rounded up, plus 2.

## Bypass

`math` and `compare` output silence. `range`, `slew`, `hold` and `comb` pass `in` to `out`.
