# Knob curves: measurements and proposal

Survey for Part H of `v1.1-user-notes.md` and what was built from it. 144 continuous Parameters were measured; Choices and the Noise Seed are left out. "Before" is version 1.0 with the repairs up to 2026-12-24.

- 77 stay linear.
- 10 keep the logarithmic feel they had in the window; the host, the Control Slots and the MCP server now have it too.
- 57 have a new curve (bold in the table).

## Why so many knobs felt wrong

1. The old taper `Fine` was one fixed shape (slot to the fourth power) for every range, whatever the usual values were.
2. The window did not use it. `shell/ui/tad/format.cpp` had its own `Taper` with a log, a power and a two-sided form. The same Parameter sat at different places in window and host: Frequency Shifter 0 Hz was at .50 in the window and .84 in the host.
3. Several Parameters with wide ranges were plain linear: Noise Density, Blown Brightness, Max Tail, Wavetable Frame, Detune.

## Curves

`ParamInfo::curve` replaces `Taper`. The formulas are only in `core/include/pmo/param_map.h`, and the window, the Control Bay, the host, the MCP server and the Engine call them. In the table, `mid m` is `Curve::middle(m)`, `two-sided q` is `Curve::two_sided(q)`, `core` is `Curve::core(lo, hi)` and `logarithmic` is `mid sqrt(min max)`.

### `mid m`: the value at the middle of the knob

```
f = (m - min) / (max - min)      r = (1 - f) / f      k = 2 log2(r)
value(s) = min + (max - min) (2^(k s) - 1) / (2^k - 1)
s(value) = log2(1 + (value - min) / (max - min) (2^k - 1)) / k
```

- `r` near 1 is linear. `m = sqrt(min max)` is the pure logarithmic knob. `m` above the centre gives a fader.
- `min = 0` works: near zero it is linear, further up logarithmic, so there is no dead start.
- `s <= 0` returns `min` and `s >= 1` returns `max`, exactly.

### `two-sided q`: zero in the middle

`d = 2s - 1`. Each side uses `mid` from 0 to its own end over `|d|`, and `q` is the value half way along that side. Zero is exactly at `s = 0.5`, also with unequal sides. The inverse is the inverse of the side.

### `core lo..hi`: for semitones

Linear from `lo` to `hi`. Each end outside it gets 5 % of the travel, also linear. The inverse is linear in each piece. Coarse uses `-48..43.2`, so 0 is exactly in the middle and both sides have the same slope.

### Precision

The map runs in double precision and gives a 32-bit value. `tests/test_param_map.cpp` checks each kind; `tests/ui/test_knob_curves.cpp` checks every Parameter of every Module: ends exact, strictly rising, value to knob and back, zero in the middle, the share of travel of the usual values, and that window, Control Bay and host agree.

## Method and its limits

- Each Parameter was rendered with `pmo-render` at 21 even knob positions in a small Patch, for several Models where the Model matters. Neighbours are compared by loudness in 40 ERB bands (level, spectrum and time envelope).
- A step of 5 % is **dead** when it is below a fixed threshold and also at most a third of the knob's average step. **Busiest** is the share of all change that falls in the busiest tenth; an even knob has .10.
- Numbers in brackets are the busiest tenth in ratio steps, for times, rates and frequencies, where a ratio says more than one render does.
- The usual ranges are my judgement, helped by the gallery Patches. They are not measured.
- The measure is a model of hearing, not a listening test, and the thresholds were chosen here. The band measure was replaced once during the work, because the first one missed narrow changes; all numbers below use the last one.
- The `mid` values were picked by looking at these same renders. About 30 were tried with a second or third value, and 18 of those ended linear or logarithmic because the other curve measured no better or only marginally better. So "after" is a fit to these Patches and not an independent test. Play them before the curves are frozen by a release.
- 16 of the 57 new curves are worse than the window's old curve in at least one measure. They were built because the usual values get more travel, or zero moves to the middle. The Fine knobs were rendered with one oscillator alone, where a few cents cannot be heard.
  - additive.fine: dead .15 to .45, busiest .22 to .31
  - analog_osc.coarse: busiest in ratio steps .16 to .23
  - analog_osc.fine: dead .00 to .10, busiest .13 to .25
  - analog_osc.detune: dead .00 to .15
  - audio_out.gain: busiest .19 to .26, busiest in ratio steps .10 to .21
  - blown.breath_noise: dead .08 to .18, busiest .42 to .54
  - delay.time: busiest in ratio steps .12 to .17
  - envelope.attack: dead .05 to .25, busiest .15 to .23
  - modal.damping: busiest .14 to .20
  - noise.density: dead .00 to .45
  - operator.fine: dead .00 to .30, busiest .21 to .36
  - particles.density: busiest .38 to .49
  - reverb.predelay: busiest .16 to .25
  - wavetable.coarse: busiest in ratio steps .16 to .23
  - wavetable.fine: dead .00 to .30, busiest .21 to .36
  - wavetable.detune: dead .00 to .15

## Changes after the first proposal

- Envelope Sustain stays linear, because it is read against the ADSR drawing.
- Compressor Attack and Release and Operator Ratio keep the window's logarithmic curve: the proposal was not more even.
- Two reviewers without measurements asked for lower middles. Taken: Detune 15, Particles Density 300, Noise Density 100, Pre-delay 0.05, Modal Position 0.2, EQ Q 1.8. Not taken: Breath Noise 0.1, which was worse in all three Models (dead .40/.05/.10 to .55/.30/.30, busiest .54/.23/.12 to .64/.30/.21).
- New after a trial: Chorus Amount, Modal Width, Operator Warp Amount. Analog Osc Shape, Wavetable Warp Amount and Frequency Shifter Mix stay linear.
- Glide in the Patch settings uses the Envelope times' curve; it was not rendered.

## Wider ranges (after the table)

The table was measured with the old ranges. After it, the Cutoffs of Filter and Analog Filter and the four EQ frequencies were widened from 127 (12.5 kHz) to 135 (19.9 kHz); they stay linear and the same value sits up to 6 % lower on the knob. Transistor and Sallen-Key limit the new part inside the Module when Resonance is high (`docs/modules/analog_filter.md`). Chorus Delay keeps 8 ms: the Models clamp the modulated delay at 7 to 11.5 ms, so existing settings would sound different if the clamps moved. Pulse Width at 0 and 1 gives a constant level (0.78) with the square, so silence plus an offset; unchanged.

## Table

Positions are shares of the travel, 0 to 1. "Before" and "usual before" give the window, then the host where it differs. "Dead, busiest" is the mean dead share and the worst busiest tenth over the Models.

| Parameter | Range | Default | Before | Built | Usual | Usual before | Usual after | Default before | Default after | Dead, busiest before | Dead, busiest after | Reason |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| additive.centroid | 0..1  | 0.5 | linear | linear | 0.1..0.7 | .10-.70 | .10-.70 | .50 | .50 | .00 .13 | .00 .13 | even as it is |
| additive.slope | 0..1  | 0.5 | linear | linear | 0.2..0.8 | .20-.80 | .20-.80 | .50 | .50 | .30 .21 | .30 .21 | even; nothing changes above .75, see fault 7 |
| additive.bumps | 0..1  | 0 | linear | linear | 0..0.6 | .00-.60 | .00-.60 | .00 | .00 | .00 .16 | .00 .16 | even as it is |
| additive.harmonics | 1..24  | 24 | linear | linear | 4..24 | .13-1.00 | .13-1.00 | 1.00 | 1.00 | .05 .16 | .05 .16 | whole numbers: 24 steps |
| additive.coarse | -48..48 st | 0 | linear | linear | -24..24 | .25-.75 | .25-.75 | .50 | .50 | .00 .11 (.10) | .00 .11 (.10) | even as it is |
| additive.fine | -100..100  | 0 | linear | **two-sided 20** | -20..20 | .40-.60 | .25-.75 | .50 | .50 | .15 .22 (.41) | .45 .31 (.15) | more room round zero; alone the smallest steps are inaudible, they count against a second oscillator |
| analog_filter.cutoff | 0..127 st | 69 | linear | linear | 36..110 | .28-.87 | .28-.87 | .54 | .54 | .02 .19 | .02 .19 | even as it is |
| analog_filter.resonance | 0..1  | 0 | linear | linear | 0.1..0.8 | .10-.80 | .10-.80 | .00 | .00 | .05 .18 | .05 .18 | even as it is |
| analog_filter.drive | 0..1  | 0 | linear | linear | 0..0.7 | .00-.70 | .00-.70 | .00 | .00 | .18 .31 | .18 .31 | curve cannot help, see fault 8 |
| analog_osc.coarse | -48..127 st | 0 | linear | **core -48..43.2** | -24..24 | .14-.41 | .25-.75 | .27 | .50 | .25 .18 (.16) | .00 .17 (.23) | zero in the middle, unusable top squeezed |
| analog_osc.fine | -100..100  | 0 | linear | **two-sided 20** | -20..20 | .40-.60 | .25-.75 | .50 | .50 | .00 .13 (.41) | .10 .25 (.15) | more room round zero; alone the smallest steps are inaudible, they count against a second oscillator |
| analog_osc.shape | 0..1  | 0 | linear | linear | 0..1 | .00-1.00 | .00-1.00 | .00 | .00 | .00 .30 | .00 .30 | two curves tried, both less even |
| analog_osc.pulse_width | 0..1  | 0.5 | linear | linear | 0.1..0.9 | .10-.90 | .10-.90 | .50 | .50 | .00 .12 | .00 .12 | even as it is |
| analog_osc.fm_amount | 0..4  | 1 | linear | linear | 0.1..2 | .02-.50 | .02-.50 | .25 | .25 | .00 .21 | .00 .21 | even as it is |
| analog_osc.detune | 0..100  | 10 | linear | **mid 15** | 3..30 | .03-.30 | .19-.67 | .10 | .41 | .00 .45 (.46) | .15 .36 (.13) | small amounts were squeezed |
| audio_out.gain | -60..6 dB | 0 | linear | **mid -12** | -24..3 | .55-.95 | .32-.88 | .91 | .77 | .00 .19 (.10) | .00 .26 (.21) | fader: more room near 0 dB |
| blown.pitch | 0..127 st | 69 | linear | linear | 36..96 | .28-.76 | .28-.76 | .54 | .54 | .00 .13 (.12) | .00 .13 (.12) | even as it is |
| blown.breath | 0..1.2  | 0.8 | linear | linear | 0.4..1.1 | .33-.92 | .33-.92 | .67 | .67 | .20 .42 | .20 .42 | silent start and sudden onset, see fault 9 |
| blown.breath_noise | 0..1  | 0.02 | linear | **mid 0.25** | 0.01..0.3 | .01-.30 | .04-.56 | .02 | .07 | .08 .42 | .18 .54 | usual amounts were squeezed; Reed measures worse (busiest .42 to .54) |
| blown.tension | 0..1  | 0.5 | linear | linear | 0.2..0.8 | .20-.80 | .20-.80 | .50 | .50 | .00 .19 | .00 .19 | no effect with Reed, see fault 2 |
| blown.taper | 0..0.5  | 0.35 | linear | linear | 0.1..0.5 | .20-1.00 | .20-1.00 | .70 | .70 | .05 .22 | .05 .22 | even as it is |
| blown.brightness | 1..100  | 10 | linear | **mid 14** | 4..50 | .03-.49 | .22-.82 | .09 | .42 | .52 .74 | .12 .37 | top half did almost nothing |
| blown.level | 0..2  | 1 | linear | **mid 0.5** | 0.3..2 | .15-1.00 | .36-1.00 | .50 | .73 | .30 .47 | .00 .37 | gain: most change was in the lowest tenth |
| chorus.rate | 0..20  | 0.5 | power / host s^4 | **mid 0.8** | 0.1..5 | .16-.62 / .27-.71 | .21-.78 | .27 | .43 | .15 .32 (.20) | .15 .25 (.11) | usual values spread out; ratio steps more even |
| chorus.amount | 0..1  | 0.5 | linear | **mid 0.35** | 0.1..0.7 | .10-.70 | .18-.81 | .50 | .65 | .00 .25 | .00 .18 | most change was in the lowest tenth |
| chorus.delay | 0.0001..0.008 s | 0.0035 | log / host s^4 | logarithmic | 0.001..0.007 | .53-.97 / .58-.97 | .53-.97 | .81 | .81 | .00 .11 (.10) | .00 .11 (.10) | window already even; host and MCP get the same curve |
| chorus.feedback | -1..1  | 0 | linear | linear | -0.9..0.9 | .05-.95 | .05-.95 | .50 | .50 | .00 .19 | .00 .19 | even as it is |
| chorus.mix | 0..1  | 0.5 | linear | linear | 0.1..0.6 | .10-.60 | .10-.60 | .50 | .50 | .00 .17 | .00 .17 | even as it is |
| compressor.low_upper_threshold | -60..12 dB | -20 | linear | **mid -34** | -40..-10 | .28-.69 | .41-.80 | .56 | .68 | .40 .21 | .25 .22 | top 25 to 35 % rarely reached |
| compressor.low_upper_ratio | 1..20  | 4 | log / host s^4 | **mid 3** | 1.5..10 | .14-.77 / .40-.83 | .25-.83 | .46 | .59 | .35 .36 (.27) | .20 .19 (.15) | above 10 little changes |
| compressor.low_lower_threshold | -60..12 dB | -40 | linear | linear | -55..-20 | .07-.56 | .07-.56 | .28 | .28 | .40 .24 | .40 .24 | dead below about -45 dB, depends on the signal; a curve measured worse |
| compressor.low_lower_ratio | 1..20  | 1 | log / host s^4 | **mid 3** | 1..5 | .00-.54 / .00-.68 | .00-.65 | .00 | .00 | .35 .24 (.27) | .20 .19 (.15) | above 10 little changes |
| compressor.low_gain | -24..24 dB | 0 | linear | linear | -9..9 | .31-.69 | .31-.69 | .50 | .50 | .15 .17 | .15 .17 | even as it is |
| compressor.mid_upper_threshold | -60..12 dB | -20 | linear | **mid -34** | -40..-10 | .28-.69 | .41-.80 | .56 | .68 | .32 .23 | .23 .16 | top 25 to 35 % rarely reached |
| compressor.mid_upper_ratio | 1..20  | 4 | log / host s^4 | **mid 3** | 1.5..10 | .14-.77 / .40-.83 | .25-.83 | .46 | .59 | .35 .32 (.27) | .20 .17 (.15) | above 10 little changes |
| compressor.mid_lower_threshold | -60..12 dB | -40 | linear | linear | -55..-20 | .07-.56 | .07-.56 | .28 | .28 | .45 .28 | .45 .28 | dead below about -45 dB, depends on the signal; a curve measured worse |
| compressor.mid_lower_ratio | 1..20  | 1 | log / host s^4 | **mid 3** | 1..5 | .00-.54 / .00-.68 | .00-.65 | .00 | .00 | .25 .22 (.27) | .10 .15 (.15) | above 10 little changes |
| compressor.mid_gain | -24..24 dB | 0 | linear | linear | -9..9 | .31-.69 | .31-.69 | .50 | .50 | .00 .11 | .00 .11 | even as it is |
| compressor.high_upper_threshold | -60..12 dB | -20 | linear | **mid -34** | -45..-15 | .21-.62 | .32-.74 | .56 | .68 | .55 .25 | .40 .22 | top 25 to 35 % rarely reached |
| compressor.high_upper_ratio | 1..20  | 4 | log / host s^4 | **mid 3** | 1.5..10 | .14-.77 / .40-.83 | .25-.83 | .46 | .59 | .30 .30 (.27) | .15 .16 (.15) | above 10 little changes |
| compressor.high_lower_threshold | -60..12 dB | -40 | linear | linear | -55..-20 | .07-.56 | .07-.56 | .28 | .28 | .45 .29 | .45 .29 | dead below about -45 dB, depends on the signal; a curve measured worse |
| compressor.high_lower_ratio | 1..20  | 1 | log / host s^4 | **mid 3** | 1..5 | .00-.54 / .00-.68 | .00-.65 | .00 | .00 | .40 .31 (.27) | .25 .20 (.15) | above 10 little changes |
| compressor.high_gain | -24..24 dB | 0 | linear | linear | -9..9 | .31-.69 | .31-.69 | .50 | .50 | .00 .13 | .00 .13 | even as it is |
| compressor.attack | 0.0005..2 s | 0.01 | log / host s^4 | logarithmic | 0.001..0.1 | .08-.64 / .13-.47 | .08-.64 | .36 | .36 | .00 .13 (.11) | .00 .13 (.11) | window already even; host and MCP get the same curve |
| compressor.release | 0.001..5 s | 0.1 | log / host s^4 | logarithmic | 0.03..1 | .40-.81 / .28-.67 | .40-.81 | .54 | .54 | .00 .22 (.11) | .00 .22 (.11) | window already even; host and MCP get the same curve |
| compressor.input_gain | -24..24 dB | 0 | linear | linear | -12..12 | .25-.75 | .25-.75 | .50 | .50 | .00 .22 | .00 .22 | even as it is |
| compressor.output_gain | -24..24 dB | 0 | linear | linear | -6..12 | .37-.75 | .37-.75 | .50 | .50 | .00 .14 | .00 .14 | even as it is |
| compressor.mix | 0..1  | 1 | linear | linear | 0.3..1 | .30-1.00 | .30-1.00 | 1.00 | 1.00 | .00 .24 | .00 .24 | even as it is |
| delay.time | 0.001..2 s | 0.25 | log / host s^4 | **mid 0.12** | 0.03..1 | .45-.91 / .35-.84 | .28-.88 | .73 | .63 | .00 .14 (.12) | .00 .15 (.17) | moves the usual values towards the middle; not more even than the window before |
| delay.feedback | 0..1.1  | 0 | linear | linear | 0.2..0.75 | .18-.68 | .18-.68 | .00 | .00 | .00 .13 | .00 .13 | even as it is |
| delay.low_cut | -36..144 st | -36 | linear | **core 16..136** | 36..84 | .40-.67 | .20-.56 | .00 | .00 | .30 .37 (.15) | .05 .30 (.11) | inaudible ends squeezed |
| delay.high_cut | -36..144 st | 144 | linear | **core 16..136** | 72..127 | .60-.91 | .47-.88 | 1.00 | 1.00 | .25 .20 (.15) | .05 .22 (.11) | inaudible ends squeezed |
| delay.drive | 0..1  | 0 | linear | linear | 0..1 | .00-1.00 | .00-1.00 | .00 | .00 | .50 .32 | .50 .32 | curve cannot help, see fault 3 |
| delay.mix | 0..1  | 0.5 | linear | linear | 0.1..0.6 | .10-.60 | .10-.60 | .50 | .50 | .00 .28 | .00 .28 | a curve (mid .3) was more even (busiest .28 to .18), but half wet belongs in the middle |
| drive.drive | -30..30 dB | 0 | linear | linear | 0..24 | .50-.90 | .50-.90 | .50 | .50 | .02 .19 | .02 .19 | even as it is |
| drive.bias | -1..1  | 0 | linear | linear | -0.5..0.5 | .25-.75 | .25-.75 | .50 | .50 | .00 .30 | .00 .30 | jump at 0, see fault 11 |
| drive.crush | 1..24  | 8 | log / host s^4 | logarithmic | 2..12 | .22-.78 / .46-.83 | .22-.78 | .65 | .65 | .50 .32 | .50 .32 | window already even; host and MCP get the same curve |
| drive.level | 0..2  | 1 | linear | **mid 0.5** | 0.3..1.5 | .15-.75 | .36-.89 | .50 | .73 | .30 .49 | .00 .39 | gain: most change was in the lowest tenth |
| envelope.delay | 0..30 s | 0 | power / host s^4 | **mid 0.3** | 0.005..1 | .05-.30 / .11-.43 | .11-.63 | .00 | .00 | .70 .69 (.30) | .45 .59 (.10) | usual times were squeezed at the bottom |
| envelope.attack | 0..30 s | 0.01 | power / host s^4 | **mid 0.3** | 0.001..2 | .03-.39 / .08-.51 | .03-.71 | .06 | .16 | .05 .15 (.36) | .25 .23 (.17) | usual times were in the lowest .39; render alone is less even (.15 to .23), ratio steps far more even |
| envelope.decay | 0..30 s | 0.1 | power / host s^4 | **mid 0.3** | 0.03..3 | .09-.45 / .18-.56 | .26-.75 | .14 | .38 | .55 .67 (.30) | .25 .32 (.10) | usual times were squeezed at the bottom |
| envelope.release | 0..30 s | 0.2 | power / host s^4 | **mid 0.3** | 0.03..3 | .09-.45 / .18-.56 | .26-.75 | .17 | .46 | .50 .32 (.30) | .25 .24 (.10) | usual times were squeezed at the bottom |
| envelope.sustain | 0..1  | 0.5 | linear | linear | 0.1..1 | .10-1.00 | .10-1.00 | .50 | .50 | .05 .43 | .05 .43 | kept linear: read against the ADSR drawing |
| envelope.attack_curve | -1..1  | 0 | linear | linear | -0.7..0.7 | .15-.85 | .15-.85 | .50 | .50 | .00 .11 | .00 .11 | even as it is |
| envelope.decay_curve | -1..1  | 0 | linear | linear | -0.7..0.3 | .15-.65 | .15-.65 | .50 | .50 | .00 .13 | .00 .13 | even as it is |
| envelope.release_curve | -1..1  | 0 | linear | linear | -0.7..0.3 | .15-.65 | .15-.65 | .50 | .50 | .00 .12 | .00 .12 | even as it is |
| envelope.velocity_amount | 0..1  | 1 | linear | linear | 0..1 | .00-1.00 | .00-1.00 | 1.00 | 1.00 | .00 .15 | .00 .15 | even as it is |
| eq.low_freq | 0..127 st | 43.35 | linear | linear | 36..72 | .28-.57 | .28-.57 | .34 | .34 | .05 .13 | .05 .13 | even as it is |
| eq.bell1_freq | 0..127 st | 62.9 | linear | linear | 48..96 | .38-.76 | .38-.76 | .50 | .50 | .05 .15 | .05 .15 | even as it is |
| eq.bell2_freq | 0..127 st | 102.2 | linear | linear | 72..115 | .57-.91 | .57-.91 | .80 | .80 | .05 .15 | .05 .15 | even as it is |
| eq.high_freq | 0..127 st | 119.2 | linear | linear | 84..120 | .66-.94 | .66-.94 | .94 | .94 | .15 .17 | .15 .17 | even as it is |
| eq.low_gain | -12..12 dB | 0 | linear | linear | -6..6 | .25-.75 | .25-.75 | .50 | .50 | .00 .13 | .00 .13 | even as it is |
| eq.bell1_gain | -12..12 dB | 0 | linear | linear | -6..6 | .25-.75 | .25-.75 | .50 | .50 | .00 .11 | .00 .11 | even as it is |
| eq.bell2_gain | -12..12 dB | 0 | linear | linear | -6..6 | .25-.75 | .25-.75 | .50 | .50 | .00 .10 | .00 .10 | even as it is |
| eq.high_gain | -12..12 dB | 0 | linear | linear | -6..6 | .25-.75 | .25-.75 | .50 | .50 | .00 .13 | .00 .13 | even as it is |
| eq.bell1_q | 0.5..10  | 1 | log / host s^4 | **mid 1.8** | 0.7..5 | .11-.77 / .38-.83 | .16-.80 | .23 | .30 | .00 .13 | .00 .12 | moves the usual values towards the middle; not more even than the window before |
| eq.bell2_q | 0.5..10  | 1 | log / host s^4 | **mid 1.8** | 0.7..5 | .11-.77 / .38-.83 | .16-.80 | .23 | .30 | .00 .13 | .00 .11 | moves the usual values towards the middle; not more even than the window before |
| filter.cutoff | 0..127 st | 69 | linear | linear | 36..110 | .28-.87 | .28-.87 | .54 | .54 | .00 .15 | .00 .15 | even as it is |
| filter.resonance | 0..1  | 0 | linear | linear | 0.1..0.85 | .10-.85 | .10-.85 | .00 | .00 | .00 .13 | .00 .13 | even as it is |
| filter.gain | -12..12 dB | 0 | linear | linear | -9..9 | .12-.87 | .12-.87 | .50 | .50 | .00 .10 | .00 .10 | even as it is |
| freq_shifter.shift | -5000..5000  | 0 | two-sided power / host s^4 | **two-sided 60** | -500..500 | .32-.68 / .82-.86 | .13-.87 | .50 | .50 | .00 .12 (.40) | .00 .15 (.10) | zero in the middle in window and host, room for small shifts |
| freq_shifter.feedback | 0..0.95  | 0 | linear | linear | 0.1..0.8 | .11-.84 | .11-.84 | .00 | .00 | .00 .15 | .00 .15 | even as it is |
| freq_shifter.mix | 0..1  | 1 | linear | linear | 0.1..1 | .10-1.00 | .10-1.00 | 1.00 | 1.00 | .00 .32 | .00 .32 | half wet stays in the middle |
| lfo.rate | 0.01..100 Hz | 1 | log / host s^4 | logarithmic | 0.05..12 | .17-.77 / .14-.59 | .17-.77 | .50 | .50 | .00 .17 (.10) | .00 .17 (.10) | window already even; host and MCP get the same curve |
| lfo.phase_offset | 0..1  | 0 | linear | linear | 0..1 | .00-1.00 | .00-1.00 | .00 | .00 | .00 .11 (.10) | .00 .11 (.10) | even as it is |
| mixer.level1 | -60..6 dB | 0 | linear | **mid -12** | -24..3 | .55-.95 | .32-.88 | .91 | .77 | .20 .15 | .05 .15 | fader: more room near 0 dB |
| mixer.pan1 | -1..1  | 0 | linear | linear | -0.8..0.8 | .10-.90 | .10-.90 | .50 | .50 | .00 .24 | .00 .24 | even as it is |
| mixer.level2 | -60..6 dB | 0 | linear | **mid -12** | -24..3 | .55-.95 | .32-.88 | .91 | .77 | .20 .15 | .05 .15 | fader: more room near 0 dB |
| mixer.pan2 | -1..1  | 0 | linear | linear | -0.8..0.8 | .10-.90 | .10-.90 | .50 | .50 | .00 .24 | .00 .24 | even as it is |
| mixer.level3 | -60..6 dB | 0 | linear | **mid -12** | -24..3 | .55-.95 | .32-.88 | .91 | .77 | .20 .15 | .05 .15 | fader: more room near 0 dB |
| mixer.pan3 | -1..1  | 0 | linear | linear | -0.8..0.8 | .10-.90 | .10-.90 | .50 | .50 | .00 .24 | .00 .24 | even as it is |
| mixer.level4 | -60..6 dB | 0 | linear | **mid -12** | -24..3 | .55-.95 | .32-.88 | .91 | .77 | .20 .15 | .05 .15 | fader: more room near 0 dB |
| mixer.pan4 | -1..1  | 0 | linear | linear | -0.8..0.8 | .10-.90 | .10-.90 | .50 | .50 | .00 .24 | .00 .24 | even as it is |
| mixer.offset | -1..1  | 0 | linear | linear | -1..1 | .00-1.00 | .00-1.00 | .50 | .50 | .00 .13 (.10) | .00 .13 (.10) | even as it is |
| modal.pitch | 0..144 st | 69 | linear | **core 0..120** | 24..96 | .17-.67 | .19-.76 | .48 | .55 | .20 .21 (.13) | .05 .19 (.12) | inaudible top squeezed, linear below |
| modal.decay | 0.001..60 s | 1 | log / host s^4 | **mid 1** | 0.1..10 | .42-.84 / .20-.64 | .23-.78 | .63 | .50 | .25 .46 (.13) | .10 .47 (.13) | moves the usual values towards the middle; not more even than the window before |
| modal.damping | 0..3  | 0 | linear | **mid 0.8** | 0.1..1 | .03-.33 | .10-.57 | .00 | .00 | .00 .14 | .00 .20 | moves the usual values towards the middle; not more even than the window before |
| modal.tone | -1..1  | 0 | linear | linear | -0.5..1 | .25-1.00 | .25-1.00 | .50 | .50 | .00 .14 | .00 .14 | even as it is |
| modal.stretch | -0.5..0.5  | 0 | linear | **two-sided 0.05** | -0.05..0.05 | .45-.55 | .25-.75 | .50 | .50 | .00 .14 (.59) | .00 .17 (.18) | usual values were in the middle tenth |
| modal.position | 0..1  | 0.015 | linear | **mid 0.2** | 0.01..0.5 | .01-.50 | .05-.77 | .01 | .07 | .00 .14 | .00 .16 | moves the usual values towards the middle; not more even than the window before |
| modal.width | 0..1  | 0 | linear | **mid 0.75** | 0..1 | .00-1.00 | .00-1.00 | .00 | .00 | .00 .42 | .00 .30 | most change was in the last tenth |
| modal.b_ratio | 0.25..4  | 1 | log / host s^4 | logarithmic | 0.5..2 | .25-.75 / .51-.83 | .25-.75 | .50 | .50 | .00 .12 (.10) | .00 .12 (.10) | window already even; host and MCP get the same curve |
| modal.coupling | 0..10  | 0 | linear | **mid 2** | 0.05..3 | .01-.30 | .03-.61 | .00 | .00 | .00 .18 | .00 .18 | moves the usual values towards the middle; not more even than the window before |
| noise.color | 0..3  | 1 | linear | linear | 0..3 | .00-1.00 | .00-1.00 | .33 | .33 | .05 .24 | .05 .24 | even as it is |
| noise.density | 0..10000  | 0 | linear | **mid 100** | 5..2000 | .00-.20 | .19-.82 | .00 | .00 | .00 .35 (.73) | .45 .26 (.11) | usual densities were in the lowest fifth; the effect is weak, see fault 6 |
| noise.rate | 0..127 st | 0 | linear | linear | 12..120 | .09-.94 | .09-.94 | .00 | .00 | .00 .15 (.10) | .00 .15 (.10) | even as it is |
| operator.ratio | 0.0625..32  | 1 | log / host s^4 | logarithmic | 0.25..16 | .22-.89 / .28-.84 | .22-.89 | .44 | .44 | .00 .14 (.10) | .00 .14 (.10) | window already even; host and MCP get the same curve |
| operator.fine | -100..100  | 0 | linear | **two-sided 20** | -20..20 | .40-.60 | .25-.75 | .50 | .50 | .00 .21 (.41) | .30 .36 (.15) | more room round zero; alone the smallest steps are inaudible, they count against a second oscillator |
| operator.level | 0..1  | 1 | linear | **mid 0.35** | 0.05..1 | .05-1.00 | .09-1.00 | 1.00 | 1.00 | .15 .48 | .00 .41 | gain: most change was in the lowest tenth |
| operator.feedback | 0..1  | 0 | linear | linear | 0.1..0.8 | .10-.80 | .10-.80 | .00 | .00 | .00 .12 | .00 .12 | even as it is |
| operator.warp_amount | 0..1  | 0 | linear | **mid 0.3** | 0.1..0.9 | .10-.90 | .22-.95 | .00 | .00 | .10 .41 | .08 .28 | for two of five Warp Models most change was in the lowest tenth |
| particles.density | 1..40000  | 1000 | log / host s^4 | **mid 300** | 100..10000 | .43-.87 / .22-.71 | .39-.86 | .65 | .62 | .05 .38 (.12) | .00 .49 (.11) | usual values nearer the middle; about the same as the window before |
| particles.decay | 0.01..10 s | 0.2 | log / host s^4 | logarithmic | 0.03..2 | .16-.77 / .21-.67 | .16-.77 | .43 | .43 | .40 .27 (.11) | .40 .27 (.11) | window already even; host and MCP get the same curve |
| particles.grain | 0..1  | 0.5 | linear | linear | 0.2..1 | .20-1.00 | .20-1.00 | .50 | .50 | .00 .22 | .00 .22 | even as it is |
| particles.grain_decay | 0.001..0.05 s | 0.005 | log / host s^4 | logarithmic | 0.0015..0.02 | .10-.77 / .32-.79 | .10-.77 | .41 | .41 | .00 .12 (.11) | .00 .12 (.11) | window already even; host and MCP get the same curve |
| particles.level | 0..2  | 1 | linear | **mid 0.5** | 0.3..2 | .15-1.00 | .36-1.00 | .50 | .73 | .00 .50 | .00 .40 | gain: most change was in the lowest tenth |
| phaser.center | 0..127 st | 69 | linear | linear | 48..100 | .38-.79 | .38-.79 | .54 | .54 | .00 .13 | .00 .13 | even as it is |
| phaser.feedback | -1..1  | 0 | linear | linear | -0.9..0.9 | .05-.95 | .05-.95 | .50 | .50 | .00 .17 | .00 .17 | even as it is |
| phaser.blend | -1..1  | 0 | linear | linear | -1..1 | .00-1.00 | .00-1.00 | .50 | .50 | .00 .15 | .00 .15 | even as it is |
| phaser.rate | 0..20  | 0.5 | power / host s^4 | **mid 0.8** | 0.05..4 | .12-.57 / .22-.67 | .14-.75 | .27 | .43 | .05 .31 (.20) | .05 .17 (.11) | usual values spread out; ratio steps more even |
| phaser.sweep | 0..48 st | 12 | linear | linear | 4..36 | .08-.75 | .08-.75 | .25 | .25 | .20 .27 | .20 .27 | weak in the top half |
| phaser.stereo_phase | 0..1  | 0 | linear | linear | 0..1 | .00-1.00 | .00-1.00 | .00 | .00 | .00 .13 | .00 .13 | even as it is |
| phaser.mix | 0..1  | 0.5 | linear | linear | 0.1..0.6 | .10-.60 | .10-.60 | .50 | .50 | .00 .11 | .00 .11 | even as it is |
| reverb.size | 0..1  | 0.5 | linear | linear | 0.2..0.9 | .20-.90 | .20-.90 | .50 | .50 | .00 .12 | .00 .12 | even as it is |
| reverb.decay | 0.1..60 s | 2 | log / host s^4 | logarithmic | 0.5..10 | .25-.72 / .29-.64 | .25-.72 | .47 | .47 | .22 .21 (.11) | .22 .21 (.11) | window already even; host and MCP get the same curve |
| reverb.diffusion | 0..1  | 1 | linear | linear | 0.4..1 | .40-1.00 | .40-1.00 | 1.00 | 1.00 | .33 .29 | .33 .29 | steps, see fault 5 |
| reverb.buildup | 0..1  | 1 | linear | linear | 0.3..1 | .30-1.00 | .30-1.00 | 1.00 | 1.00 | .00 .13 | .00 .13 | even as it is |
| reverb.damping | 0..1  | 0.2 | linear | linear | 0.1..0.7 | .10-.70 | .10-.70 | .20 | .20 | .00 .24 | .00 .24 | even as it is |
| reverb.modulation | 0..1  | 0.5 | linear | linear | 0.1..0.7 | .10-.70 | .10-.70 | .50 | .50 | .10 .16 | .10 .16 | even as it is |
| reverb.width | 0..1  | 1 | linear | linear | 0.3..1 | .30-1.00 | .30-1.00 | 1.00 | 1.00 | .00 .11 | .00 .11 | even as it is |
| reverb.predelay | 0..2 s | 0 | power / host s^4 | **mid 0.05** | 0.005..0.15 | .12-.40 / .22-.52 | .21-.65 | .00 | .00 | .00 .16 (.20) | .00 .25 (.12) | usual values spread out; ratio steps more even |
| reverb.mix | 0..1  | 0.5 | linear | linear | 0.05..0.5 | .05-.50 | .05-.50 | .50 | .50 | .00 .24 | .00 .24 | a curve (mid .3) gave busiest .24 to .17, but half wet belongs in the middle |
| strike.hardness | 31.35..133.252 st | 69 | linear | linear | 55..115 | .23-.82 | .23-.82 | .37 | .37 | .02 .20 | .02 .20 | even as it is |
| strike.velocity_to_hardness | 0..4  | 0 | linear | linear | 0.5..3 | .12-.75 | .12-.75 | .00 | .00 | .00 .12 | .00 .12 | even as it is |
| strike.length | 0.0001..0.1 s | 0.01 | log / host s^4 | **mid 0.005** | 0.001..0.03 | .33-.83 / .31-.74 | .25-.80 | .67 | .61 | .07 .41 (.12) | .03 .33 (.10) | moves the usual values towards the middle; not more even than the window before |
| strike.level | 0..2  | 1 | linear | **mid 0.5** | 0.3..2 | .15-1.00 | .36-1.00 | .50 | .73 | .00 .51 | .00 .43 | gain: most change was in the lowest tenth |
| vca.gain | -1..1  | 0 | linear | **two-sided 0.3** | -1..1 | .00-1.00 | .00-1.00 | .50 | .50 | .00 .42 | .00 .34 | gain: more room round zero |
| voice_mix.max_tail | 0..60 s | 20 | linear | **mid 8** | 1..20 | .02-.33 | .14-.72 | .33 | .72 | .65 .66 (.60) | .25 .57 (.26) | usual tails were in the lowest third |
| wavetable.frame | 0..511  | 0 | linear | **mid 16** | 0..64 | .00-.13 | .00-.70 | .00 | .00 | .85 .89 | .30 .18 | factory tables end at 4 to 64 frames, see fault 4 |
| wavetable.warp_amount | 0..1  | 0 | linear | linear | 0.1..0.9 | .10-.90 | .10-.90 | .00 | .00 | .10 .34 | .10 .34 | three curves tried; what helps one Warp Model hurts another |
| wavetable.coarse | -48..127 st | 0 | linear | **core -48..43.2** | -24..24 | .14-.41 | .25-.75 | .27 | .50 | .05 .13 (.16) | .00 .15 (.23) | zero in the middle, unusable top squeezed |
| wavetable.fine | -1..1 st | 0 | linear | **two-sided 0.2** | -0.2..0.2 | .40-.60 | .25-.75 | .50 | .50 | .00 .21 (.41) | .30 .36 (.15) | more room round zero; alone the smallest steps are inaudible, they count against a second oscillator |
| wavetable.unison | 1..7  | 1 | linear | linear | 1..7 | .00-1.00 | .00-1.00 | .00 | .00 | .70 .30 | .70 .30 | whole numbers: 7 steps |
| wavetable.detune | 0..100  | 0 | linear | **mid 15** | 3..30 | .03-.30 | .19-.67 | .00 | .00 | .00 .50 (.46) | .15 .34 (.13) | small amounts were squeezed |

Whole numbers: Additive Harmonics (24 values) and Wavetable Unison (7 values) are dead between their steps by nature; they stay linear. Drive Crush moves in whole bits and whole rate factors, so it keeps dead steps with any curve.

## Faults in the DSP

No curve repairs these. Repairs change the sound of saved Patches, except number 1, and need their own decision.

1. **Loud click when a Voice is cut (bug, urgent).** At the end of Max Tail and when a Voice is stolen. With a saw at 0.70 peak: 4 of 400 Max Tail values gave a loud click, the worst 25.2 (+28 dBFS); 3 of 400 stealing times gave a peak above 1.6, the worst 23.4. `add_correction_for_lane` in `core/src/engine/schedule.cpp` takes the last sample difference as the slope; on a saw jump the fade overshoots. Repair: limit the slope so the correction never exceeds the last value.
2. **Blown Tension does nothing with Reed**: change 0.0 between 0 and 1 at three notes and three Breath values. With Jet, Tension 1 falls to -47 dB. Repair: let Tension act on the reed after the bore-pressure scaling.
3. **Delay Drive does nothing at normal levels**: change 0.0 for Feedback up to 1.0 and input up to 0.5 times. It only lowers a limit from 3 to 1. Repair: a real saturation that starts below the limit.
4. **Wavetable Frame** runs to 511, but factory tables have 4 to 64 frames, so 87 to 97 % is dead. `mid 16` helps only in part. Repair: scale the knob to the loaded table.
5. **Reverb Diffusion in Vast** moves in steps: nothing changes from .5 to 1 nor from .3 to .45. Vast Modulation is cubed, so its first fifth is nearly dead. Repair: a continuous mapping.
6. **Noise Density** is masked: the dust is always below the continuous noise. At Color 1 the change from 0 to 3000 is 0.04 on a scale where 0.5 is the threshold; at Color 0 and 3 it is 3.4 to 3.8. Repair: a balance between dust and noise.
7. **Additive Slope** changes nothing above .75.
8. **Analog Filter**: Diode Drive does nearly everything by .35. Resonance is uneven between the Models: Transistor reaches its peak at .75 and stays there, Sallen-Key rises mostly in the last tenth.
9. **Blown Breath**: Reed is silent below .70 and Jet below .80 to .85 at every note tested, then the full level arrives within a step or two. Lip speaks from .25. Reed is silent with Brightness below about 2.25, and Breath Noise above .75 stops its tone. Taper below .1 is silent. Reed collapses above about note 115, Jet by note 120, and Jet is weak below about 33.
10. **Limits**: Modal Pitch above about 115 is silent. Compressor lower Ratio and Threshold can push into the 4.0 ceiling (+12 dBFS). Drive Bias -1 is silent with Hard.
11. **Drive Bias jumps at zero**: 0 against 0.001 lowers the level by 2.6 to 3.1 dB in Models 0, 1, 6 and 7 (0.3 dB in Model 4), and the wave becomes lopsided. The default is 0, so the first touch of the knob is heard. `drive.h` switches to another path when Bias is not 0; which part of it causes the loss is not established.
