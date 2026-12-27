# String

String is a scalar, one-string Resonator. `In` accepts any Exciter or other audio signal. `Left` and `Right` are identical bit for bit.

## Parameters

| Parameter | Range | Default | Meaning |
|---|---:|---:|---|
| `Pitch` | 0 to 127 semitones | 69 | MIDI note number; 69 is 440 Hz |
| `Decay` | 0.01 to 60 s | 2 s | Requested fundamental T60 |
| `Brightness` | 1 to 100 | 8 | Loss low-pass cutoff as a multiple of `f0`, capped at 0.48 times the sample rate |
| `Position` | 0.02 to 0.5 | 0.25 | Excitation Contact as a fraction of string length |
| `Ends` | Fixed, Open | Fixed | Fixed gives every Mode; Open gives odd Modes only |
| `Dispersion` | 0 to 1 | 0 | Rings' all-pass dispersion; the upper Modes become inharmonic |
| `Tension Glide` | 0 to 1 | 0 | Pitch rise with the string's level: 60 cents at level 1, never above 95 |
| `Buzz` | 0 to 1 | 0 | Sitar-like bridge buzz; brighter at higher values and fades smoothly as the string quiets |
| `Bow Speed` | -1 to 1 | 0 | Bow speed and direction; speaks from about 0.05; zero with Bow Force up damps the string like a finger |
| `Bow Force` | 0 to 1 | 0 | How hard the bow presses at Position; zero lifts the bow off |

Parameter changes settle without jumping. `PassiveDelay` accelerates its slew: the delay changes by at most 0.5 sample per sample and its slew by at most 1/96 sample per sample, so a step accelerates rather than jumps. A target moving smoothly by at most 1/50 sample per sample is followed directly. The read position and its target are double precision so the power correction stays smooth when a glide moves the delay by a small fraction of a sample. The loss filter's coefficient is `p/(1-p)`; when it changes, the filter state is rescaled by the ratio and the remainder is kept in an energy bank, so state plus bank keep their energy. The filter's memory falls no faster than a 1 ms decay and rises by the bank's share plus 0.04 per sample. Gain changes by at most 100 per second, the Dispersion coefficient by at most 200 per second, and the Contact edge width by at most about 0.1 % per sample (20 ms). The Tension Glide amount passes through the 5 ms attack `sharp_`. `In` is limited to ±2^20 and non-finite input becomes 0.

Delay storage is allocated only in `prepare`, sized for 20 Hz at the current sample rate. Each Lane uses 32768 bytes of loop storage at 48 kHz, 65536 at 96 kHz and 131072 at 192 kHz, plus a quarter of that for Dispersion. `reset` clears the part of the buffers that was written, and allocates nothing.

## Loop

Two fractional-delay segments surround the Contact. After segment `a` comes the Dispersion all-pass and one end; after segment `b` come the loss low-pass, the DC blocker, the loop gain and the other end. Fixed ends reflect with a sign change at both ends. Open flips one sign and halves the delay, which leaves odd Modes. The outlet is the wave that returns from the loss end, which gives the Position-dependent Mode weights.

## Why the loop is bounded

A loop gain of at most 1 at every frequency says nothing about a loop whose delays and coefficients move. Every part of this loop is therefore built so that, from one sample to the next, *what it stores plus the square of what it emits is at most what it stored plus the square of what it took in*, for any sequence of coefficients. The parts are in series, so the sum of what they store cannot rise when `In` is 0, whatever the Parameters do. The output is bounded by that sum.

- **Moving reads** (`passive_delay.h`). The read point only moves forward: the delay changes by at most 0.5 sample per sample and its slew by at most 1/96 sample per sample. A smoothly moving target within 1/50 sample per sample of the read is followed directly. The read position and target are double precision; the six fractional weights are single precision. A read that advances by `1 - dD` samples is scaled by `sqrt(1 - dD)`, which keeps the power of a smooth signal exactly. Interpolation of a signal near the Nyquist frequency can still emit more than the samples it passes hold. An energy account closes that gap: each sample is credited once, when the 6-point window first touches it, every output is debited, the balance never exceeds the energy in the window, and an output that costs more than the balance is reduced to it. The stored energy is the samples ahead of the window plus the balance. A still read cannot overdraw the account, because the response of the interpolator never exceeds 1; a smooth signal under vibrato to 30 Hz does not either. Bright, noisy signals under vibrato or Tension Glide do overdraw it now and then: over 20 s at Brightness 100, with vibrato of 6 semitones and full Tension Glide, it removed at most 0.4 % of the energy of the burst that started the string.
- **Loss low-pass**. State `q`, `t = sqrt(1-p) x + sqrt(p) q`, output `sqrt(1-p) t`, new state `sqrt(p) t`. This is a projection for every `p`, so output² + new state² is at most input² + state². The transfer function is the usual `(1-p)/(1 - p/z)`. The state energy plus the conversion bank is counted in `stored_energy()`; the bank keeps `1 - 2^-20` when it is carried.
- **DC blocker**. The mean of the input and an all-pass in rotation form with pole `R`; its storage is half the squared state. It never exceeds 1 at any frequency.
- **Dispersion**. The all-pass as a rotation by `c` and `sqrt(1-c²)` around a moving read.
- **Loop gain**. The product of the decay gain and the DC blocker's correction at `f0` is capped at `1 - 2^-18`. That margin is larger than the rounding of all parts together (each account credits `1 + 2^-21`, and the Dispersion ring keeps `1 - 2^-20`).

The bound is on stored energy, not on loudness. A glide up an octave raises the level by 3 dB and a glide down lowers it, as when a real string is tightened. Audio-rate modulation can gather the energy into a short pulse. At `Decay` below a trip, or at extreme Pitch, the outlet can be quieter than what is stored, and rise again when the Parameter returns.

Input and outlet DC blocking uses the same rotation form, with its pole at `f0/2` for Fixed ends and `f0` for Open, so a jump of Pitch cannot turn it into a source.

## Tuning

`N = fs/f0 - pd_loss - pd_dc - pd_dispersion`, with the formulas of `docs/research/physical-modeling-modules.md` §4.3. Open uses half the period. The two reads and their writes contribute two samples, so the segments share `N - 2`. When `Brightness * f0` exceeds `0.48 fs`, `p` keeps falling as `p(0.48 fs) * (0.48 fs / (Brightness f0))^2`. Coefficients are single precision and computed for four frames at a time; the scalar result does not depend on the block size.

The split gives Position its exact share; a segment that would fall below one sample takes one sample and the other gives up the difference. A segment shorter than two samples is read with 4 points instead of 6. A moved Parameter lands exactly on its new delay; at 0.5 sample per sample in each segment, an octave down from 220 Hz takes about 7 ms.

## Dispersion

`c = -0.618 d/(0.15+d)` and a ring of `0.475 d(2-d)` trips plus one sample. The ring is never longer than half a period or than the room the loop has left. The lag subtracted from `N` is that of the ring in use.

When that ring would be shorter than two samples it stays at two, the lag at `f0` shrinks in proportion, and `c` follows from the lag. At Dispersion 0, or without any room, `c` is -1: the all-pass is a plain wire and the ring is cut off. There the ring loses up to 0.2 % per pass, so that nothing old is left when Dispersion returns.

An all-pass delays the envelope by its group delay, which is longer than the phase delay that sets Pitch. The decay gain is `10^(-3 T/T60)` with `T = trip + group delay - phase delay` of the all-pass, so the T60 follows `Decay`.

## Tension Glide

The level is that of the loop's own signal, with a 50 ms release, and the glide amount passes through a 5 ms attack (`sharp_`). The rise is `60 L` cents to `L = 1` and `60 + 35 u/(u + 35/60)`, `u = L - 1`, above it. It shortens both segments.

## Buzz

`Buzz` adds a passive nonlinear all-pass (`buzz_allpass.h`) right after Dispersion at the far end, before the wave returns through Loss. Its soft sign (`k = 0.1`) bends upper harmonics like a wide bridge and eases off as the string quiets. To keep the pole away from half the sample rate, the mean delay stays at or above one sample: `depth = min(2 * fs / 48000 * buzz, buzz_cap)` and `tau0 = 1 + depth`, so `tau(s) = tau0 + depth * sigma(s)` stays between `1` and `1 + 2 * depth`. `buzz_cap` leaves room for the extra sample and at least two segment samples. The phase delay of `tau0` is subtracted from `total`, and `tau0` is included in `max_silent_frames()`. Turning Buzz on or off smoothly moves that one sample between the segments and the all-pass over 10 ms via a passive linear all-pass (`tau = fade^2`), then slews `depth` over 20 ms. The rotation keeps `1 - 2^-20`, so stored energy never rises; returning to 0 decays any residual state by `0.998` per sample until flushed below `1e-15`. At `Buzz = 0` with zero state it is skipped completely.

## Bow

The bow acts inside the string at `Position` using the stateless friction solver in `<pmo/dsp/bow.h>`, avoiding any Cable block delay. `Bow Speed` sets `v_bow = 0.2 * bow_speed`, and `Bow Force` sets `k = min(0.42, 0.65 * bow_force * (0.1 + 0.9 * sqrt(|bow_speed|)) * 0.127 / position)` so force scales with speed and distance from the bridge. At each sample with `Bow Force > 0`, it solves `u + k * phi(u) = v_bow - (v1 + v2)` in double precision with safeguarded Newton-bisection (at most 28 iterations, residual `1e-6` or bracket `< 1e-7`), then adds `dv = d - u` to both waves leaving the Contact. With `Bow Force = 0` it is skipped and stays bit-identical to an unbowed string. With `Bow Speed = 0` and `Bow Force > 0` it damps the string passively.

## Range ends

- **Top.** The loop needs four samples plus its filters. Open strings fit to 5.5 kHz at 44.1 kHz, 6.0 kHz at 48 kHz and 11.9 kHz at 96 kHz; above that an Open string dies at once. Fixed strings fit to 11.0 kHz at 44.1 kHz and 12.0 kHz at 48 kHz; above that they go flat. Within that range Dispersion takes only the room there is and Pitch holds.
- **Bottom.** The buffers hold 20 Hz. A string below `20 (1 - Position)` Hz sounds sharp.
- **Dark Open strings.** Loss acts twice per period. At Brightness 1, 1.25 and 1.5 the string sounds 38, 20 and 11 cents flat and T60 is 9, 13 and 18 periods, whatever `Decay` asks. At Brightness 2 it is 4 cents flat, at 3 one cent.
- **Longest T60.** The loop gain stops at 1, so at Brightness 8 the longest T60 is about 884/f0 seconds with Fixed ends and half that with Open.

`max_silent_frames` covers one period or the delay in use, whichever is longer.

## Moving Pitch and Position

`PassiveDelay` keeps its energy reserve in double precision without capping it at the current read window, so zero crossings no longer empty the balance and cut the next sample. Each read credits entering energy with `1 + 2^-21` and holds the reserve ceiling at `held_ = max(window, held_ * (1 - 2^-8))`, applied after paying for the sample, while idle Dispersion and Tension Glide are skipped until active. Measured at note 28 and Brightness 100, energy above 4 kHz is at most -69 dB under vibrato and -58 dB under Position sweeps, with no sample cut, at 0.063 % of a core per Voice.

## Tests and evidence

`tests/modules/test_string_quality.cpp`, part of `module.string`, checks Tension Glide buzz against the legacy Lagrange string, Brightness step jumps, tuning within 1 cent, T60 within 3 %, Tension Glide at most 100 cents and its onset, block sizes 1 to 64 bit-identical under modulation, and stored energy over 2,000 random silent renders. `tests/modules/test_string_energy.cpp`, part of `module.string`, holds the tests of this page: the stored energy under random movement of every Parameter, the moving read alone, T60, the glide limit, Dispersion through 0, and a still string against a direct solve of its loop in double precision (`tests/modules/string_solve.h`). `module.string_tuning` has the semitone tables. `t35_search_string <count> <seconds> <seed>` searches for the worst modulation, first at random and then around the worst cases found; `evidence/35/modulation_search.txt` is its full run.

`evidence/35/` has impulse plucks at 55, 220, 880 and 3520 Hz, four Open examples and a Position sweep, with JSON and spectrograms; `tuning.txt` is the semitone matrix at 48 and 96 kHz. `evidence/51/` has the Dispersion and Tension Glide sweeps. Loss per period above 0.5 dB moves the damped pole, so there the measured Pitch is checked against the pole of the direct solve (0.2 cent) and against 12 cents; below it the limits are 1 cent to 1760 Hz and 4 above.
