# Blown

Blown has one scalar bore per Lane and three Models: Reed, Jet and Lip. `In` is added to the forward wave at the valve. The bore one-pole loss and DC blocker (`f0 / 100`, `f0 / 10` for Lip) track Pitch, and their phase delays at `f0` are subtracted from the bore delay as in String. For Reed and Jet the blocker's lead at `f0` is its small-angle value, 0.01 radian. Below Breath 0.1 a closure loss `1 - 0.9 * clamp(1 - 10 * Breath, 0, 1)` fades in so that with Breath 0 and In 0 the tail falls below -90 dBFS within 1 s at 110 Hz. `dmath` provides the double-precision cos, sincos, sqrt and atan used in coefficient updates; the cos and sincos test checks all quadrants against `std::` in double over `[-4 * 2 pi, 4 * 2 pi]` with a max error of 3.81e-13 (asserted bound 1e-9).

Reed uses the Saxofony split-bore layout: the bore is one period, split into `(1 - t)` and `t` segments around the reed, both read through the DSP kit `DelayLine<float>::read_lagrange3`. `t` is Taper from 0.35 up; below, it runs evenly from 0.16 to 0.35, because a reed nearer the end of the bore gets too little pressure to sing. The reed is STK's `ReedTable`: reflection `r = rest + (1 - rest) * Delta / p_c`, limited to 0..1. STK's lower limit is -1; at 0 the junction only ever mixes the two returning waves, so together with the loop gain a loud In cannot make it run away. A mouth pressure alone gives such a reed a silent range and then its full level, so the closing pressure follows the breath, as a player's lips do: mouth `0.82 * Breath`, `p_c = (0.82 / 0.75) * (Breath + 0.06)`. The ratio `mouth / p_c` passes the speaking threshold near Breath 0.12 and stays below the range where a small Taper jumps to the octave, while the level keeps rising with the mouth pressure. `rest` is 0.45 at the default; Tension moves it from 0.15 (soft reed, wide opening, rich) to 0.6 (firm reed, narrow opening, round), Breath lowers it a little, and Taper below 0.35 lowers it further.

Jet keeps STK's cubic `x * (x^2 - 1)`, limited to +/-1, and both reflections of 0.5. The jet blows at a fixed point of the curve, `x = bias - drive * p / (1.28 * (Breath + 0.19) * (3 * bias^2 - 1))`, and its flow is scaled by the breath, so the small-signal gain passes 1 near Breath 0.12 and the level then follows Breath. Tension moves the bias from 0.87 to 1.05 and the drive with it: loose lips give a round tone with even harmonics, tight lips a bright, nearly square one. It no longer moves the jet delay, which detuned the note by up to 90 cents and then threw it onto other registers. The jet delay is 0.484 periods and the bore 0.5135. STK's bore of 1.5 periods sounds the same once the note stands, but it also carries resonances at 1/3 and 5/3 of the note and builds up three times more slowly. Notes with a period under 28 samples keep one more period of bore, which holds their pitch better. From 32 to 28 samples the two bore lengths are blended; they lie exactly one period apart, so they add in phase and Pitch crosses over without a step.

Reed and Jet share four more parts:

- Loss at the note is made up by at most 1.05 (`1 + 0.5 * (f0 / fc)^2`), which keeps the loop gain below 1,, and the loss cutoff is `Brightness + 4 / (Brightness + 2)` times Pitch, so the lowest Brightness still sings.
- Breath Noise is added to the flow through the valve instead of multiplying the mouth pressure, so it does not push the valve out of its working range.
- An attack term (the breath above its own average over six periods) opens the reed for the first periods, so low notes start promptly.
- The output is `p + a * (tilt of the part above 2 * f0)`, where `a` rises with Breath around 0.8 and with softer reed or tighter jet. It is 0 at the defaults. It stands for the bell, which radiates what the bore does not reflect, and makes harder blowing brighter.

At Taper 0.5 Modes 2 and 4 are at least 30 dB below Mode 1.

Measured at 48 kHz, note 57, other Parameters at their defaults (level in dB RMS / spectral centroid in harmonics):

| Breath | Reed before | Reed | Jet before | Jet |
|---|---|---|---|---|
| 0.1 | silent | silent | silent | silent |
| 0.2 | silent | -26.9 / 1.23 | silent | -24.8 / 1.10 |
| 0.3 | silent | -23.3 / 1.24 | silent | -21.7 / 1.14 |
| 0.5 | silent | -18.6 / 1.29 | silent | -17.6 / 1.21 |
| 0.8 | -13.5 / 1.30 | -14.1 / 1.39 | -13.1 / 1.17 | -13.7 / 1.32 |
| 1.0 | -12.0 / 1.23 | -12.1 / 1.52 | -12.0 / 1.33 | -12.0 / 1.45 |
| 1.2 | -13.4 / 1.06 | -10.2 / 1.66 | -12.2 / 1.23 | -10.5 / 1.60 |

Lip is a one-way valve on a bore of one period (length trim 1.0046), with bore loss 0.95 and its DC blocker at `f0 / 10` so that a new note brings no thump. The lips are a two-pole resonance at `0.8 * f0` with constant Q (`r = 1 - 0.003 * u`, input gain `0.05 * u^2`, `u = (f0 / 440) * (44100 / fs)`) moved by the bore pressure alone: a player holds the resting opening steady while blowing harder. The opening is `A = q^2 / (1 + q^2)` with `q = max(0, y + 0.5)`, so lips close but never open through each other. STK's `y^2` opens in both directions; above Breath 0.5 it sang the lip pitch (0.875 f0) beside the note, with 10 to 20 percent of the energy off the harmonics, which was heard as abrasive. Now everything off the harmonics stays below -30 dB from 110 to 440 Hz at Breath 0.4 to 1. Tension maps the lip resonance around the 0.8 centre from 0.5 to 2 times Pitch, capped at `0.499 * fs` so high Pitch and Tension never fold above Nyquist: around 0.4 to 0.6 the note stays in tune, below it the bore drops about an octave and a half, above it the note is lipped up and reaches the octave at 1. Level rises about 14 dB from Breath 0.2 to 1 and the harmonics rise with it. Lip filter arithmetic and coefficient updates use double precision. `kLipRawRms = 0.285593` is the measured raw RMS at Breath 1; the tight Breath 1 level test holds Out RMS at 0.25 +/- 0.0008 at 220 Hz and 48 kHz.

Measured Lip pitch in cents at 48 kHz (Tension 0.5, Taper 0.35, Breath Noise 0):

| Breath | 55 Hz | 110 Hz | 220 Hz | 440 Hz | 880 Hz |
|---|---|---|---|---|---|
| 0.2 | +0.6 | +1.0 | +1.9 | +3.7 | +7.7 |
| 0.4 | +0.4 | +0.8 | +1.7 | +3.6 | +7.9 |
| 0.7 | +0.2 | +0.7 | +1.6 | +3.5 | +8.0 |
| 1.0 | +0.1 | +0.6 | +1.5 | +3.5 | +8.1 |
| 1.2 | +0.1 | +0.5 | +1.5 | +3.5 | +8.1 |

Output RMS at Breath 1 and 220 Hz is 0.25 at the default Tension and Taper, and scales linearly with Level. Breath Noise uses `io.rng().uniform_signed()`; for Lip it multiplies the mouth pressure. Coefficients are kept while Pitch, Brightness and the Parameters they depend on stand still. `max_silent_frames` returns one period, or Jet's bore delay where that is longer, plus four samples.
