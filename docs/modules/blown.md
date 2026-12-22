# Blown

Blown has one scalar bore per Lane and three Models: Reed, Jet and Lip. `In` is added to the forward wave at the valve. The bore one-pole loss and DC blocker (`f0 / 100`) track Pitch, and their phase delays at `f0` are subtracted from the bore delay as in String. Below Breath 0.1 a closure loss `1 - 0.9 * clamp(1 - 10 * Breath, 0, 1)` fades in so that with Breath 0 and In 0 the tail falls below -90 dBFS within 1 s at 110 Hz. `dmath` provides the double-precision cos, sincos, sqrt and atan used in coefficient updates; the cos and sincos test checks all quadrants against `std::` in double over `[-4 * 2 pi, 4 * 2 pi]` with a max error of 3.81e-13 (asserted bound 1e-9).

Reed uses the Saxofony split-bore layout: the bore is one period, split into `(1 - Taper)` and `Taper` segments around the reed, with both segments read through the DSP kit `DelayLine<float>::read_lagrange3` fractional delay. Each segment's read delay subtracts the loop's one-sample read and both segments share the total whose filter phase delays are subtracted; there is no octave-halving step below 0.3. The reed opening is `A = 1 - clamp(0.7 + s * Delta, -1, 1)`, `s = 0.44 - 0.26 * Tension`, closing pressure `p_M = 0.3 / s`, and mouth pressure `min(0.85 * Breath, 1) * p_M`. Out is the reed pressure `temp - delay_b`; `kReedRawGain = 0.8760` scales it to the research raw-RMS calibration (0.65 * `p_M`). At Taper 0.5 Modes 2 and 4 are at least 30 dB below Mode 1; at Taper 0.35 Mode 2 measures about -7 dB relative to Mode 1 across 32, 48 and 96 kHz.

Jet uses the bore length `1.5 + 0.0122` periods and both reflections 0.5; Tension moves the jet delay from 0.16 to 0.48 of the bore, centred at 0.32, and the jet table output is clamped to +/-1.

Lip uses the 0.85 bore loss, a two-pole lip resonance at `0.875 * f0` with constant Q (`r = 1 - 0.003 * u`, input gain `0.012 * u^2`, `u = (f0 / 440) * (44100 / fs)`), opening `A = min(1, y^2)`, and a `(2 + 0.03) * 1.004` period bore. Tension maps the lip resonance around the 0.875 centre from 0.5 to 2 times Pitch. Lip filter arithmetic and coefficient updates use double precision. `kLipRawGain = 0.95550` scales the raw output to the research 0.16 RMS calibration; the tight Breath 1 level test holds Out RMS at 0.25 +/- 0.0008 at 220 Hz and 48 kHz, catching a 1% error in the `(1 - A)` bore reflection factor (the planted 1.01 mutation raises the level by 0.00134).

Measured Lip pitch in cents from `estimate_f0`, Breath 0.2 to 1.0, 55 to 880 Hz, at 48 and 96 kHz (all cells valid; Tension 0.5, Taper 0.35):

| Rate | Breath | 55 Hz | 110 Hz | 220 Hz | 440 Hz | 880 Hz |
|---|---|---|---|---|---|---|
| 48000 | 0.2 | -17.5 | -18.0 | -17.5 | -16.5 | -14.5 |
| 48000 | 0.4 | -9.2 | -8.7 | -7.8 | -5.8 | -1.9 |
| 48000 | 0.7 | -6.2 | -5.5 | -4.2 | -1.5 | +3.8 |
| 48000 | 0.9 | -6.4 | -5.8 | -4.2 | -1.2 | +4.5 |
| 48000 | 1.0 | -5.8 | -5.5 | -4.0 | -1.0 | +4.9 |
| 96000 | 0.2 | -17.6 | -18.2 | -18.0 | -17.5 | -16.5 |
| 96000 | 0.4 | -9.4 | -9.2 | -8.7 | -7.8 | -5.8 |
| 96000 | 0.7 | -6.5 | -6.2 | -5.5 | -4.2 | -1.5 |
| 96000 | 0.9 | -6.7 | -6.6 | -5.8 | -4.2 | -1.2 |
| 96000 | 1.0 | -6.5 | -6.4 | -5.1 | -3.8 | -0.9 |

Raw output is calibrated so its RMS at Breath 1 and 220 Hz is normalised to 0.25 and scaled linearly by Level. Breath Noise multiplies mouth pressure with `io.rng().uniform_signed()`. `max_silent_frames` returns one period plus four samples.
