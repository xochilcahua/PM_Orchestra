# Design: String — Buzz, Bow, and Several Strings

Exact specification for the remaining String features (`modules/string/string.h`), extending the current one-string passive waveguide (`docs/modules/string.md`). Derivation labels: **[T]** theory, **[S]** source/codebase, **[sim]** research simulation, **[E]** estimate.

## 1. Old tickets vs. today's code

Check of `.scratch/issue-2.md` (Parts 2–4) and `.scratch/issue-3.md` against `modules/string/string.h` and `passive_delay.h`:

- **Already shipped (drop from scope):** Part 4's `Dispersion` and `Tension Glide` are implemented and verified. Existing Parameters are `pitch`, `decay`, `brightness`, `position`, `ends`, `dispersion`, `tension_glide` (indices 0–6). New Parameters append after index 6.
- **Passivity invariant is stricter:** `String` now uses 6-point power-corrected `PassiveDelay` (4-point below 2 samples) and energy-preserving filter forms; `test_string_energy.cpp` enforces non-increasing `stored_energy()` when `In == 0`. Buzz and Bridge Coupling must therefore be strictly passive sample-by-sample and report exact stored energy.
- **Structural Choice exists:** `docs/module-interface.md` defines `ParamInfo::structural` with `Setup::structural` and a 5 ms equal-power crossfade on main-thread rebuild. `Strings` uses this mechanism directly.
- **Knob curves replaced linear/fine tapers (ADR-0014):** Every new Parameter declares a `Curve` and adds a row to `tests/ui/test_knob_curves.cpp`.
- **Drop STK `BowTable` fallback:** `issue-2.md` Part 3 asked for an unused `BowTable` fallback. Our bracketed solver is provably convergent; no dead fallback code is added.
- **Modal bow is out of scope here:** The shared friction solver lives in `core/include/pmo/dsp/bow.h` (ADR-0019) so `Modal` can adopt it in its own ticket.
- **Drop Rings `part.cc` attribution:** `Layout` intervals and bridge coupling are our own formulas plus CCRMA eigenanalysis; no `part.cc` code is ported.
- **Memory estimate updated:** With power-of-2 `PassiveDelay` sizing at 20 Hz, 12 strings × 128 Voices at 96 kHz uses ~123 MB, not the old 30–60 MB estimate.
- **CPU headroom:** One-string `String` currently runs at 0.063% of one core per Voice (`docs/modules/string.md`), well under the 0.5% ceiling.

## 2. Build order

Each stage is built, heard, and audited independently before the next starts:

1. **Part A — Buzz:** Adds one passive nonlinear element and one Parameter (`buzz`) to the 1-string loop.
2. **Part B — Bow:** Adds `core/include/pmo/dsp/bow.h` and two Parameters (`bow_speed`, `bow_force`) at the existing Contact of the 1-string loop.
3. **Part C — Several Strings:** Extracts per-string state, adds `strings` (structural Choice), `layout`, `spread`, `bridge_coupling`, and `width`. One-string mode stays bit-identical to Parts A+B.

---

## Corrections after the first build (they win over the text below)

Found by playing the built String over 540 combinations (5 pitches 55 to 880 Hz, 6 Forces, 6 Speeds, 3 Positions) and by measuring level and brightness of a buzzing string.

**Buzz.** An all-pass with a delay below one sample has its pole near half the sample rate: its state changes sign every sample, so it does not follow the string and drains it by 20 dB and more. The delay therefore never goes below one sample:

```
depth  = min(2 * (fs / 48000) * buzz, buzz_cap)
tau0   = 1 + depth
tau(s) = tau0 + depth * sigma(s)          between 1 and 1 + 2 * depth
sigma(s) = s / sqrt(s * s + k * k),       k = 0.1
```

At `depth = 0` this is exactly one sample of delay (`a = 0`, `b = 1`), which the segments give back; `buzz_cap` leaves room for it. At `buzz == 0` the block is skipped as before. Measured: at 110 Hz the level stays within 5 dB of the string without Buzz over 1.2 s, at 330 Hz it falls up to 22 dB faster at the highest Brightness, because energy moves up to where the Loss takes it.

**Bow.** With the first constants the string jumped to the octave in 15% and stayed silent in 13% of the combinations. On a real string the right force grows with the speed and falls with the distance from the bridge; the Module does that itself, so that `Bow Force` means the same everywhere:

```
v_bow  = 0.2 * bow_speed
k      = min(0.42, 0.65 * bow_force * (0.1 + 0.9 * sqrt(|bow_speed|)) * 0.127 / position)
phi(u) = u / sqrt(u * u + e * e) * (0.5 + 0.5 / (1 + |u| / 0.15)),    e = 0.0015
```

The steepest fall of `phi` is -2.334, so `k <= 0.42` keeps `g'(u) >= 0.0197 > 0`: one root for every input. The bracket and the bisection stay; the start value for sticking is `d / (1 + k / e)`; iterations end at a residual of 1e-6 or when the bracket is narrower than 1e-7, at most 28. The unit of all velocities in the solver is the travelling wave's. Measured: 94% of the combinations play the fundamental, from `bow_force` 0.4 on nearly all; a light fast bow far from the bridge gives the octave, as a real one does; half of the final level is reached within 0.6 s from a sudden start; peak 1.5.

Measured limits, kept on purpose (720 settings, 55 to 880 Hz, Position 0.04 to 0.25, Bow Force 0.15 to 1):
- The bow speaks from a Bow Speed of about 0.05; below that the string only follows it.
- With a slow bow (about 0.15 and below) and much force the string slips several times per period. Pitch and tone stay right. Four other force laws were tried; they chatter a little less but start later and sound weaker.
- Buzz moves a little energy below 20 Hz, about 50 dB under the note, which outlasts Decay. Decay is therefore measured above 20 Hz.
- Buzz brightens less at 96 and 192 kHz than at 48 kHz.

## 3. Part A — Buzz (Passive Nonlinear All-Pass at the Bridge)

### Placement and equations

Buzz sits at `far_end`, immediately after the Dispersion all-pass and before the reflection into `segment_b_`. Thus Buzz-generated upper harmonics pass through `Loss` (`Brightness`), which shapes timbre and attenuates aliasing above `fc`, while keeping `near_end` linear for Bridge Coupling.

Use a first-order all-pass in normalized Givens-rotation form (Pierce & Van Duyne 1997) with state `s` (`buzz_state_`), input `x` (output of Dispersion), and instantaneous low-frequency delay `tau(s) >= 0`:

```
sigma(s) = s / sqrt(s * s + k * k),          k = 0.05 [E]
tau(s)   = tau0 * (1 + sigma(s))
a        = (1 - tau) / (1 + tau)             in (-1, 1]
b        = sqrt(max(0, (1 - a) * (1 + a)))
y        = kBuzzKeep * (a * x + b * s)       kBuzzKeep = 1 - 2^-20
s_new    = kBuzzKeep * (b * x - a * s)
```

- **Target mean delay `tau0`:** `tau0 = min(2.0 * (fs / 48000) * buzz, 0.25 * room, 0.12 * trip)` [E], where `room = loop.loop_delay - 2 - ring.phase_delay` (capped so the loop always retains at least 2 samples for segments). Scaling by `fs / 48000` makes the physical bridge wrap time (~41.7 us at `buzz = 1`) sample-rate invariant.
- **Exact bypass at `buzz == 0`:** When settled `buzz_ == 0` and `buzz_state_ == 0`, skip the Buzz block completely (`y = x`, 0 delay). When `buzz_` returns to 0 while `buzz_state_ != 0`, multiply `buzz_state_` by `0.998f` per sample and flush to 0 below `1e-15f` so stored energy decays cleanly and never replays if `Buzz` rises again.
- **Smoothing:** Slew `buzz_` in `settle()` at `50.0f / fs` (20 ms full-scale) [E]. Compute `tau0` from settled `buzz_` per sample so block sizes 1 and 64 are bit-identical. Soft sign `k = 0.05` removes zero-crossing steps (lowering aliasing) and lets the buzz lift off naturally as amplitude drops below -26 dBFS.
- **Tuning compensation:** Because `tau(s)` is linear in the odd function `sigma(s)`, its cycle-averaged delay is `tau0` at any amplitude. Subtract the small-signal phase delay at `a0 = (1 - tau0) / (1 + tau0)`:
  `pd_buzz = 1 - (2 / theta) * atan2(a0 * sin(theta), 1 + a0 * cos(theta))` (0 when `tau0 == 0`) from `N` (specifically from `now_.total`, after Dispersion). Include `pd_buzz` in `max_silent_frames()` (adds at most 2 samples at 48 kHz).

### Parameter

| id | label | range | default | unit | curve |
|---|---|---:|---:|---|---|
| `buzz` | Buzz | `0.0` to `1.0` | `0.0` | `Plain` | `Curve::middle(0.25f)` [E] |

### Stability and energy

Because `a` depends only on the previous state `s`, `(y, s_new)` is a scaled orthogonal rotation of `(x, s)` on every sample: `y^2 + s_new^2 = kBuzzKeep^2 * (x^2 + s^2) <= x^2 + s^2` strictly in IEEE-754 float32 for any sequence of `tau0` and `s` [T]. `stored_energy()` adds `double(buzz_state_) * double(buzz_state_)`. Together with `PassiveDelay`, `stored_energy()` is strictly non-increasing when `In == 0`.

### Tests, cost, and compatibility

- **Bit-exact off:** `buzz = 0` is bit-identical to pre-Buzz `String` across all existing `module.string` tests [T].
- **Brightness (`issue-3.md`):** Noise burst at 110, 220, 440 Hz (`Decay` 2 s, `Brightness` 8, `Position` 0.25); in 0.2–1.0 s window, share of energy > 4 kHz relative to total window energy rises strictly at `buzz` = 0, 0.25, 0.5, 0.75, 1.0, and by >= 10 dB from 0 to 1 [E]. Total window RMS stays within +/- 3 dB of `buzz = 0` [E].
- **Passivity & T60:** `stored_energy()` rise per block <= `1e-6` over 240 random moving-Parameter renders including audio-rate `Buzz` [T]. T60 to -80 dB never > 5% longer than asked `Decay` across 110–1760 Hz, both `Ends`, `Brightness` 3–100, 60 s renders [T/E].
- **Tuning, clicks, block invariance:** `f0` within +/- 5 cents at 110–1760 Hz for `buzz` 0 to 1 [T/E]; ramping `buzz` 0 -> 1 over 50 ms produces third-difference edge <= 0.05 of pre-ramp peak [E]; block 1 and block 64 bit-identical under stepped `buzz` [T].
- **Aliasing report:** Measure and log in-band aliasing at 440 and 1760 Hz (`buzz = 1`) against a 4x oversampled reference (diagnostic evidence, no hard gate in v1).
- **Cost:** <= 0.10% of one core per Voice at 48 kHz, block 16, 16 Lanes (`buzz = 1`) [E]; hard ceiling 0.5% [S].
- **Old Patches:** Missing `buzz` loads as `0.0` (bit-identical).

---

## 4. Part B — Bow (Built-In Contact with Shared Solver)

### Decision: Part of String, not a separate Module

ADR-0019 prefers separate Modules only when nothing is lost across a Cable. A Feedback Cable incurs at least one block of delay (ADR-0008); `docs/research/physical-modeling-modules.md` §2 proved that even a 1-sample delay in the bow-string friction loop shifts pitch +12 to +24 cents at half level, 4 samples destabilizes pitch, and 16 samples (default block) plays 3x–11x the pitch. Therefore the bow **must** live inside `String` (matching `CONTEXT.md`). To avoid duplicating the solver for `Modal`, place the stateless friction solver in `core/include/pmo/dsp/bow.h` (ADR-0019).

### Friction curve and non-failing contact solver

In `String::tick`, the waves arriving at `Position` are `v1 = -near_end` (from bridge) and `v2 = open ? far_end : -far_end` (from far end). Free contact velocity is `w = v1 + v2`. With string admittance `G = 0.5` and normalized bow force `N = 0.5 * bow_force`, let `k = clamp(G * N, 0.0, 0.5)` (in `String`, `k <= 0.25`). Let slip velocity be `u = v_bow - v` and free slip be `d = v_bow - w`, with `v_bow = bow_speed`. Solve:

```
g(u)   = u + k * phi(u) = d
phi(u) = (u / sqrt(u^2 + e^2)) * (0.2 + 0.8 / (1 + |u| / 0.2)),    e = 0.02
```

Analytic derivative (using `s = sqrt(u^2 + e^2)`, `q = 1 + |u| / 0.2`):

```
phi'(u) = (e^2 / s^3) * (0.2 + 0.8 / q) - (|u| / s) * (4.0 / q^2)
g'(u)   = 1 + k * phi'(u)
```

Because `min_u phi'(u) = -1.475` [T], for all `k <= 0.5` we have `g'(u) >= 1 - 0.5 * 1.475 = 0.2625 > 0` everywhere. Thus `g` is strictly increasing with a unique root provably bracketed in `[lo, hi] = [d - k, d + k]` (since `|phi(u)| <= 1`).

**Solver (`pmo::dsp::solve_bow_slip(double d, double k)` in `double`):**
1. Clamp `k` to `[0.0, 0.5]`. If `k == 0.0`, return `d`.
2. Bracket `lo = d - k`, `hi = d + k`. Initial guess `u = clamp(d / (1.0 + 50.0 * k), lo, hi)` (exact linear tangent at sticking `u = 0`, where `phi'(0) = 50`).
3. Loop at most 20 iterations:
   - `r = u + k * phi(u) - d`. If `|r| <= 1e-6`, break.
   - If `r < 0`, `lo = u`; else `hi = u`.
   - `u_new = u - r / (1.0 + k * phi'(u))`.
   - If `u_new > lo && u_new < hi`, `u = u_new`; else `u = 0.5 * (lo + hi)`.
4. Return `u`. Velocity injection is `dv = v - w = (v_bow - u) - w = d - u`. Push `excitation + v1 + dv` into `segment_a_` and `excitation + v2 + dv` into `segment_b_`.

This safeguarded Newton-Bisection **cannot fail or divide by zero**: bisection alone guarantees `|u - u*| < 2^-20` in 20 steps, and Newton converges in 3–6 steps in practice [T].

### Start, release, Position, and Note In / Pressure

- **Position:** Reuses `String`'s `position` Parameter (0.02–0.5; violin sweet spot ~0.127).
- **Note start:** With `w = 0`, `bow_force > 0`, `bow_speed != 0`, sample 1 injects `dv = d - u != 0` directly; no noise kick is needed. Slew `bow_force_` and `bow_speed_` only via the Engine's standard Parameter smoothing (already audio-rate, block-independent).
- **Release:** Dropping `Bow Force` to 0 lifts the bow (`dv = 0`) so the string rings out at `Decay`. Dropping `Bow Speed` to 0 while `Bow Force > 0` stops the bow on the string, damping it passively.
- **Note In / Pressure:** Both Parameters accept audio-rate Cables (ADR-0014). Keyboard patches cable `Note In.Gate -> Envelope -> Bow Force` (or `Bow Speed`); MPE patches cable `Note In.Pressure -> Bow Force`, `Note In.Slide -> Position`, `Note In.Velocity` or an envelope to `Bow Speed`.

### Parameters

| id | label | range | default | unit | curve |
|---|---|---:|---:|---|---|
| `bow_speed` | Bow Speed | `-1.0` to `1.0` | `0.0` | `Plain` | `Curve::two_sided(0.25f)` [E] |
| `bow_force` | Bow Force | `0.0` to `1.0` | `0.0` | `Plain` | `Curve::middle(0.25f)` [E] |

### Stability

- `bow_force == 0`: skipped, bit-identical and strictly passive.
- `bow_speed == 0`, `bow_force > 0`: outgoing minus incoming wave energy is `2 * dv * v = -2 * k * phi(v) * v <= 0` [T]; strictly passive nonlinear damper (`stored_energy()` never rises).
- `bow_speed != 0`: active source, strictly self-limiting because whenever `v` overshoots `v_bow` in sign and magnitude, `phi(v_bow - v)` opposes `v` and extracts energy [T]. Peak remains bounded for all audio-rate `Bow Speed`, `Bow Force`, and `Position`.

### Tests, cost, and compatibility

- **Solver stress test (`core/include/pmo/dsp/bow.h`):** 10^6 random `(d, k)` cases (`d` in `[-10, 10]`, `k` in `[0, 0.5]`, plus adversarial corners around `|u| = 0.13`): every solve finishes in <= 20 iterations with `|g(u) - d| <= 1e-6` [T].
- **Bowed pitch & onset:** One string, 55–880 Hz (octave + fifth steps), `bow_force` 0.4–0.8 (`N` 0.2–0.4), `bow_speed` 0.1–0.4, `position` 0.127, `Ends` Fixed: steady `f0` within +/- 10 cents [sim: +/- 4.2]; RMS reaches 50% of steady RMS within 1.0 s [E].
- **Bow off & finger damping:** `bow_force = 0` is bit-identical to unbowed `String` [T]. `bow_speed = 0, bow_force = 0.5` after an impulse has non-increasing `stored_energy()` and decays faster than `bow_force = 0` [T].
- **Stability corners:** 60 s renders at corners and audio-rate modulation of `bow_speed`, `bow_force`, `position`, `pitch`: finite, no denormals, peak <= 4.0 [E]; block 1 == block 64 [T].
- **Cost:** Bowed 1-string `String` <= 0.20% of one core per Voice at 48 kHz, block 16, 16 Lanes [E]; hard ceiling 0.5% [S].
- **Old Patches:** Missing `bow_speed`, `bow_force` load as `0.0` (bit-identical).

---

## 5. Part C — Several Strings per Voice

### Structure, Lanes, and tuning

`String` remains a **scalar Module** (`LaneIo`, one `String` per Voice/Lane). Each Voice has independent pitch, delay slew, reserve branches, and bow iterations, so 4-Lane SIMD (`GroupIo`) would diverge and penalize mono patches. Within each Lane, `f4` SIMD continues to serve 4-frame coefficient tuning and 6-tap `PassiveDelay` reads.

`strings` is a `structural` `Choice` (0..11 -> `M = 1..12` strings). `prepare(setup)` reads `M = clamp(int(setup.structural[kStrings]) + 1, 1, 12)` and allocates `M` per-string states (`std::vector<VoiceString>` of size `M`, never allocated in `reset` or `process`). Each `VoiceString` holds its own `segment_a_`, `segment_b_`, `dispersion_`, `buzz_state_`, `loss_state_`, `loss_bank_`, `dc_state_`, `level_`, `sharp_`, and settled filter coefficients. `in_state_` is shared (one input high-pass); `out_state_` is per-channel (`Left`, `Right`) so `M == 1` matches today's single-string path bit for bit.

**Tuning offset of string `m` (`0 <= m < M`)** added to `Pitch` (in semitones):
- `Layout::Detune` (0): `base_m = 0`
- `Layout::Harmonics` (1): `base_m = 12 * log2(m + 1)`
- `Layout::FifthsAndOctaves` (2): `base_m = 12 * (m / 2) + 7 * (m % 2)` (`0, 7, 12, 19, 24, 31, ...`)
- `Spread`: `s_m = (M == 1) ? 0.0 : (2.0 * m / (M - 1) - 1.0)`; `offset_m = base_m + (spread / 100.0) * s_m`.

### Bridge coupling, Bow, and Stereo Width

- **Bridge coupling (`M >= 2`):** After each string computes its `near_end[m]` (post-Loss, DC, and `gain_`), compute `mean = (1 / M) * sum(near_end[m])` and replace `near_end[m] -= c_ * mean`, where `c_` is `bridge_coupling` slewed at `100.0f / fs` (10 ms full-scale). Matrix `C = I - (c / M) * J` has eigenvalues `1 - c` (in-phase) and `1` (differential).
- **Bow with `M > 1`:** Each string runs its own contact solve at `Position` using the shared `bow_speed` and `bow_force`.
- **Stereo Width:** With `norm = 1 / sqrt(M)` and `s_m` above, accumulate `left_sum += norm * (1 + w * s_m) * (-near_end[m])` and `right_sum += norm * (1 - w * s_m) * (-near_end[m])`, then apply the rotation output DC blocker per channel. `left_sum + right_sum = 2 * norm * sum(-near_end[m])` is independent of `Width`.
- **One-string fast path (`M == 1`):** Skips coupling and pan math (`norm = 1, s_0 = 0`), running the single string directly so `Left == Right` and output is **bit-identical** to Parts A+B.

### Parameters

| id | label | range | default | unit | curve / flags |
|---|---|---:|---:|---|---|
| `strings` | Strings | `0` to `11` | `0` (`"1"`) | `Choice` | `structural = true`; options `"1"`..`"12"` |
| `layout` | Layout | `0` to `2` | `0` (`"Detune"`) | `Choice` | options `"Detune"`, `"Harmonics"`, `"Fifths and Octaves"` |
| `spread` | Spread | `0.0` to `100.0` | `0.0` | `Plain` (cents) | `Curve::middle(12.0f)` [E] |
| `bridge_coupling` | Bridge Coupling | `0.0` to `1.0` | `0.0` | `Plain` | `Curve::middle(0.05f)` [E] |
| `width` | Width | `0.0` to `1.0` | `0.0` | `Plain` | `Curve::linear()` |

### Memory, stability, tests, cost, and compatibility

- **Memory:** Per string: `2 * pow2(ceil(fs/20) + 15) + pow2(ceil(0.475*fs/20) + 15)` floats = **40 KB** at 48 kHz, **80 KB** at 96 kHz. Allocated for `M` strings only: 12 strings = 480 KB/Voice at 48 kHz, 960 KB/Voice at 96 kHz (~123 MB at 128 Voices × 96 kHz) [T].
- **Stability:** `||C y||_2^2 = ||y||_2^2 - c(2 - c) * M * mean^2 <= ||y||_2^2` for all `c` in `[0, 2]` [T]. `C` is memoryless, so `stored_energy() = sum_m voice_string[m].stored_energy()` never rises when `In == 0` and `bow_force == 0`, even under audio-rate `Bridge Coupling`, `Spread`, and `Pitch`.
- **Tests:**
  - *Detune & Layouts:* `Strings = 10, Spread = 12, Detune` offsets match `-12, -9.33, ..., +12` cents within 0.01 cent (unit) and +/- 0.5 cent (20 s render at 220 Hz) [T/E]. `Harmonics` and `Fifths and Octaves` peaks match within +/- 1 cent [T].
  - *Two-stage decay:* 220 Hz, `Decay` 4 s, `Strings` 2 and 3, in-phase impulse: in-phase T60 at `c = 0.01, 0.02, 0.05` is `1.75, 1.12, 0.53` s (+/- 10%) [T]; differential mode rings at 4.0 s +/- 5% [T]. Unit test with `c = 2.0` for 60 s stays non-growing [T].
  - *Width:* `Left + Right` invariant to `Width` within `1e-6` relative [T]; `Width = 0` gives `Left == Right` bit-exact [T].
  - *Memory & 1-string invariance:* `delay_buffer_bytes()` at `Strings = 12` is `12x` one-string exact [T]; `Strings = 1` is bit-identical to Parts A+B [T].
  - *Bow + several strings & stability:* `Strings` 3 and 12 with bow on and all corners / audio-rate modulation for 60 s: finite, no denormals, peak <= 4.0 [E]; `stored_energy()` non-increasing when unbowed and `In == 0` [T]; block 1 == block 64 [T].
- **Cost (48 kHz, block 16, Release, 16 Lanes):** 1 string <= 0.10% unbowed / 0.20% bowed [E]; 12 strings <= 1.0% unbowed / 2.0% bowed [E]; report 1, 3, 6, 12 strings in `evidence/45/bench.txt`.
- **Old Patches:** Missing Parameters default to `Strings = 1`, `Layout = Detune`, `Spread = 0`, `Bridge Coupling = 0`, `Width = 0` — **bit-identical** to current `String`.
