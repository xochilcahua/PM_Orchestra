# Physical-modeling Modules: sources, seams and Mode Tables

Research for issue #3. Date: 2026-12-14. Scope: Tier S and Tier A of `PM_Orchestra_Research_Report.md`. Out of scope: Tier B/C, oscillators, effects, instrument presets (v2), code.

Sources were read in clones at the pinned commits. Nothing from them was built or run. Numbers marked **sim** come from my own short Python re-implementations (double precision, 48 kHz unless stated), not from the borrowed code and not from listening.

## 1. Decision: five Modules

| # | Module | Role | What it adds that nothing else here does | Source and paths (commits below) | Licence | Diff. |
|---|---|---|---|---|---|---|
| 1 | **Strike** (`Mode`: Mallet, Pluck, Burst) | Exciter | One short, velocity-shaped hit for any Resonator | eurorack: `elements/dsp/exciter.h`, `exciter.cc`, `rings/dsp/plucker.h`. stk: `src/ModalBar.cpp` (stick hardness law) | MIT; MIT; MIT-style | 2 |
| 2 | **Particles** | Exciter | Random collisions: shakers, rain, gravel, rattles, scrapes | stk: `include/Shakers.h`, `src/Shakers.cpp` | MIT-style | 2 |
| 3 | **String** | Resonator, with a bow contact built in | Waveguide strings and tubes: plucked, bowed, driven by any signal; 1 to 12 strings per Voice | eurorack: `rings/dsp/string.h`, `string.cc`, `rings/dsp/part.cc` (string chords), `plaits/dsp/physical_modelling/string.h`, `string.cc`. stmlib: `dsp/delay_line.h`, `dsp/filter.h`. stk: `include/Bowed.h`, `src/Bowed.cpp`, `include/BowTable.h` | MIT; MIT; MIT-style | 4 |
| 4 | **Modal** | Resonator and Body, with a bow contact built in | Anything described by a Mode Table: bars, plates, skins, bells, vowels, bodies; two coupled tables | eurorack: `plaits/dsp/physical_modelling/resonator.h`, `resonator.cc`, `rings/dsp/resonator.h`, `resonator.cc`, `elements/dsp/resonator.h`, `resonator.cc`. ripplerx: `src/dsp/Partial.cpp`, `Resonator.cpp`, `Voice.cpp`, `Models.cpp` (and `.h`) | MIT; GPL-3.0 | 4 |
| 5 | **Blown** (`Mode`: Reed, Jet, Lip) | Self-contained Exciter and bore | Sustained, self-oscillating winds that react to breath | stk: `src/Clarinet.cpp`, `Saxofony.cpp`, `Flute.cpp`, `Brass.cpp`, and `include/Clarinet.h`, `ReedTable.h`, `Saxofony.h`, `Flute.h`, `JetTable.h`, `Brass.h` | MIT-style | 3 |

Difficulty: 1 = an afternoon of copying, 5 = a rewrite. No separate Body, Bowed, Banded Waveguide, Electric Piano, Vocal Tract or Drum Module. Section 6 says why.

**The merge rule used throughout:** two models share one Module when they have the same Inlets, Outlets and shape of state. Otherwise they are separate.

### Pinned commits

| Repo | Commit | Where the licence was read |
|---|---|---|
| [pichenettes/eurorack](https://github.com/pichenettes/eurorack) | `f4cfa7697095a28d292bff758beb51deb49b5a86` | MIT header in the files used. Other parts of this repo are GPL-3 |
| [pichenettes/stmlib](https://github.com/pichenettes/stmlib) | `d18def816c51d1da0c108236928b2bbd25c17481` | MIT file headers. eurorack pins `e3bd7c9cc00e4364166f9905c0509b6ffd0535ec`; the files used here are identical in both |
| [thestk/stk](https://github.com/thestk/stk) | `6aacd357d76250bb7da2b1ddf675651828784bbc` | `LICENSE` (MIT-style, plus a non-binding request to send changes back). Source files credit authors but do not repeat the licence |
| [tiagolr/ripplerx](https://github.com/tiagolr/ripplerx) | `8f526807917ce4818aa789cc762cc8b3f22dc370` | `LICENSE` (GPL-3). No per-file headers, so "or later" is not stated |
| [grame-cncm/faustlibraries](https://github.com/grame-cncm/faustlibraries), reference only (ADR-0012) | `c0af057525166fea01a83c8b86e2079a450edee2` | `physmodels.lib`: LGPL-2.1-or-later with an exception |
| [SkAT-VG/SDT](https://github.com/SkAT-VG/SDT), reference only | `0509de418e7bebc8b37866b3b4458e0acc8cf1f4` | GPL-3.0-or-later |
| [surge-synthesizer/surge](https://github.com/surge-synthesizer/surge), reference only | `cd2962fefa93194be81684a3a281aeef0b29a390` | GPL-3.0-or-later |
| [electro-smith/DaisySP](https://github.com/electro-smith/DaisySP), rejected | `2c72eaf9eac5fc0dca1919d65d606da907832618` | MIT |
| [cosinekitty/sapphire](https://github.com/cosinekitty/sapphire), rejected | `2035563363f52270c6c35a13c2ce8988211fe124` | GPL-3.0 |

Each borrowed repo needs an entry in `THIRD_PARTY.md` (ADR-0003). STK files need the text of its `LICENSE` added beside them. STK's class comments warn of possible Stanford/Yamaha waveguide patents; the research report says these have expired, which I did not check independently.

ripplerx is GPL-3 without "or later" wording. It can be combined with this project, but files copied from it would stay GPL-3.0-only unless the author says otherwise. **Recommendation: take its Parameter laws as a reference and write our own code.** Its tables need regenerating anyway (section 5.6).

## 2. Where the seams fall

**Rule.** If the force at a contact depends on the present motion of the thing it drives, the two sides live inside one Module. If the signal flows one way, it is a Cable.

| Coupling | Side of the line | Evidence |
|---|---|---|
| Bow and string | Inside **String** | **sim**: with the friction loop delayed by 1 sample, pitch is 12 to 24 cents sharp at about half the level; 4 samples gives an unstable pitch; 16 samples plays 3 to 11 times the pitch |
| Bow and Modes (bowed bar, bowl) | Inside **Modal** | Same loop, same failure. Elements also keeps the bow inside its Resonator |
| Reed, jet or lip and bore | Inside **Blown** | The valve solves for the pressure difference on every sample |
| Two Resonators that push on each other | Inside **Modal** (Tables A and B) | **sim**: solved without delay, stable at every coupling tried. Through a delay of 1, 8, 16 or 64 samples it grows without bound (16 samples: 10^11 times in 1 s at 220 Hz) |
| Strings sharing a moving bridge | Inside **String** | It is a closed loop between the strings |
| Strike or Particles into any Resonator | Cable | One-way. No real felt-to-string feedback; that is a realism feature (ADR-0002) |
| Oscillator, noise or audio into a Resonator | Cable | One-way |
| Resonator into Resonator, in parallel or in series | Cable | One-way. This covers two of RipplerX's three routings |
| String into a Body | Cable | One-way. Linear stages can be reordered, so "commuted synthesis" needs no Module |
| String into a sympathetic String | Cable | One-way approximation, as in Rings |
| Envelope, Note In, LFO into anything | Cable | Control only |

A feedback Cable around these Modules is still allowed, and useful for creative patches. It is not a physical coupling. With a 16-sample block, such a loop also cannot sound above fs/16 (3 kHz at 48 kHz), because its delay is at least one block.

**One-sentence version for CONTEXT.md readers:** hits are Cables, rubbing and blowing are built in.

### Ten detuned strings into a Resonator

`Note In → Strike → String (Strings 10, Spread 12 cents) → Modal → Voice Mix`. Pitch is also cabled to String, and Gate and Velocity to Strike. No Patch needs ten copies of a Module.

The ten strings sit at -12, -9.33, -6.67, -4, -1.33, +1.33, +4, +6.67, +9.33 and +12 cents.

## 3. Rules shared by all five

- **Signals.** Every signal Inlet below accepts any Cable. As proposed in `docs/research/engine-voice-lanes-and-clap.md`, every Parameter except a Choice also accepts Cables at audio rate. I assume that, so Parameters are not listed twice as Inlets. Pitch is a note number in semitones.
- **Choices.** `Mode`, `Ends`, `Layout`, `Strings`, `Modes` and the Mode Tables are Choices. They may change state size, so they are not cabled.
- **Stereo.** String and Modal have `Left` and `Right` Outlets. `Width` spreads strings or Modes with gains `1 + w·s` and `1 - w·s` (`s` from -1 to 1), so Left + Right does not depend on Width. At Width 0 both Outlets are equal. This needs the stereo convention proposed by the other research files to be accepted.
- **Sample rate.** All times in seconds, all frequencies in Hz or as ratios of Pitch. Borrowed code holds constants for 44.1, 48 or 32 kHz; convert them, never copy them.
- **Denormals.** The Engine must flush denormals on the audio thread. Modules must not add noise or DC offsets as a workaround. In addition, `reset()` clears all state.
- **DC.** Every loop that can hold DC has a blocker inside it (String, Blown). Modal uses band-pass Modes, which have zero gain at DC. Strike and Particles may output DC; that is harmless into these Resonators.
- **Aliasing.** The bow, reed, jet and lip nonlinearities run at the internal sample rate in v1. My estimate is that loop losses hide most of it. **Unverified**; a "high" internal rate is the fallback.
- **SIMD.** String, Blown and Particles start as scalar, one lane at a time, since their delays and branches differ per Voice. Modal runs groups of 4 Modes inside one lane, as Plaits does (`ResonatorSvf<kModeBatchSize>`).
- **Silence.** Modules that may be silent and then sound again report it: String and Blown one period, Strike its Pluck gap, Particles the mean gap between collisions times 5 (estimate).

## 4. The Modules

Derivation labels in the acceptance tables: **T** theory, **S** behaviour or constant of the source, **sim** my simulation plus a margin, **E** my estimate. "T60" is the time to fall by 60 dB.

### 4.1 Strike

*Justification: every Resonator needs a hit, and the shape of that hit is half the timbre.*

| | |
|---|---|
| Inlets | `Gate` (rising edge through 0.5 strikes), `Velocity` |
| Outlets | `Out` |
| Parameters | `Mode` (Mallet, Pluck, Burst), `Hardness` (low-pass cutoff, 50 Hz to 18 kHz), `Velocity to Hardness` (octaves), `Length` (0.1 to 100 ms), `Level` |

- **Mallet:** one impulse into a critically damped low-pass (Elements `ProcessMallet`). Length has no effect.
- **Pluck:** a small negative impulse, then a positive one after `Length`: the string is pulled, then released (Elements `ProcessPlectrum`).
- **Burst:** noise lasting `Length` through the same low-pass. This is the classic Karplus-Strong excitation (Rings `plucker.h`).
- Position is not here. It belongs to the Resonator.
- STK raises stick speed by 4^hardness, which supports an exponential Hardness scale.
- A one-sample impulse carries less energy at a higher rate. Scale it by `fs / 48000` before the low-pass.

**Seam:** Cables on both sides.

| Acceptance | Value | From |
|---|---|---|
| Mallet response at `Hardness` | -6.02 dB ± 0.5 dB relative to low frequencies, for cutoffs up to fs/10 | T (two equal poles) |
| Level across 44.1, 48 and 96 kHz | same peak within 1 dB, for Hardness ≤ 2 kHz | E |
| Strike time | output starts in the sample of the Gate edge, plus `Length` for the second Pluck impulse, ± 1 sample | T |
| Repeatability | same seed gives an identical Burst | E |
| Energy with Velocity | increases monotonically | E |
| Stability | finite for audio-rate Gate and Hardness over their full range, 60 s | E |

### 4.2 Particles

*Justification: the only Exciter whose sound is many small random events instead of one.*

| | |
|---|---|
| Inlets | `Shake` (adds energy; gate, envelope or audio, its absolute value is used) |
| Outlets | `Out`, `Random` (a new value from -1 to 1 at each collision, then held) |
| Parameters | `Density` (1 to 20 000 collisions/s), `Decay` (T60 of the energy, 10 ms to 10 s), `Grain` (impulse to noise), `Grain Decay` (T60, 1 to 50 ms), `Level` |

The model is PhISEM ([description](https://caml.music.mcgill.ca/~gary/618/week12/phism.html)). Energy decays; in each sample a collision may occur; a collision adds the present energy to a short noise burst. STK then filters this through fixed resonances. **Those resonances become Mode Tables with fixed frequencies in Modal**, so one small Module replaces 23 built-in instruments.

- STK tests a probability of `N/1024` per sample, so its density changes with the sample rate. Use `1 - exp(-Density / fs)`.
- STK adds energy per control message. Ours is `E = max(E·decay, |Shake|)`. This is simpler and cannot accumulate (my change).
- `Random` cabled to Modal's Pitch gives STK's per-collision detuning (about 5% for tambourine, 3% for sleigh bells, 20% for bamboo). STK moves each resonance separately; here they move together.
- Useful starting values, converted from STK at 44.1 kHz: maraca 1077/s with 157 ms; cabasa 22 050/s with 52 ms; tambourine 1378/s with 104 ms; sleigh bells 1378/s with 261 ms; bamboo 52/s with 1.57 s. Grain Decay is 1.5 to 5 ms.

**Seam:** Cables on both sides.

| Acceptance | Value | From |
|---|---|---|
| Collision count | `fs·(1 - exp(-Density/fs))` per second, ± 4·√n for a count of n. At Density 1000 and 48 kHz: 9897 ± 398 in 10 s | T (binomial); sim gave 9820 |
| Energy T60 | ± 2% of `Decay` | T (exact exponential) |
| Same Density at 44.1 and 96 kHz | within the statistical margin above | T |
| `Random` | in [-1, 1], mean 0 ± 0.05 over 5000 collisions, constant between collisions | T |
| Stability | peak bounded for Shake = 1 at maximum Density for 60 s. Normalise by √(1 + Density·grain time) | E |

### 4.3 String

*Justification: the Karplus-Strong family. Everything from nylon to bowed steel to a closed pipe is one delay loop with different settings.*

| | |
|---|---|
| Inlets | `In` (any excitation, injected at `Position`) |
| Outlets | `Left`, `Right` |
| Pitch and decay | `Pitch`, `Decay` (T60 of the fundamental, 10 ms to 60 s), `Brightness` (loop low-pass cutoff, 1 to 100 times the fundamental) |
| Shape | `Position` (0.02 to 0.5 of the length), `Dispersion`, `Buzz` (curved bridge), `Tension Glide` (pitch rise with level), `Ends` (Fixed, Open) |
| Strings | `Strings` (1 to 12), `Spread` (cents), `Layout` (Detune, Harmonics, Fifths and Octaves), `Bridge Coupling`, `Width` |
| Bow | `Bow Speed`, `Bow Force` |

**Structure.** Two delay segments around the contact point, as in STK `Bowed`. One end has the loss low-pass, DC blocker and gain; the other has the dispersion all-pass and the buzz. With `Bow Force` at 0 the bow calculation is skipped.

**`Ends`.** Fixed reflects with a sign change at both ends and gives all Modes. Open flips one sign and halves the delay, which leaves only odd Modes, like a closed pipe.

**Tuning (required).** Every filter in the loop adds delay. Total delay of both segments:

```
N = fs/f0 - pd_loss(f0) - pd_dc(f0) - pd_dispersion(f0)       (phase delay in samples)

loss:        H(z) = (1-p) / (1 - p z^-1),  x = 2 - cos(2π fc/fs),  p = x - √(x² - 1)
             fc = min(Brightness·f0, 0.48 fs)
gain:        g = min(1, 10^(-3/(f0·T60)) / |H(f0)|)
DC blocker:  pole R = 1 - 2π (f0/200)/fs. Its delay is negative (it leads)
dispersion:  all-pass of length D, coefficient c:
             phase lag = θ + 2·atan2(c·sin θ, 1 - c·cos θ),  θ = 2π f0 D/fs
```

Worked example for a unit test: fs 48 000, f0 440, T60 2 s, Brightness 10, no dispersion. `p` 0.5708330, `|H|` 0.9949002, `pd_loss` 1.3238629, `R` 0.9997120, `pd_dc` -0.0867996, `g` 0.9972669, `N` 107.8538458.

- Without this correction strings are 19 to 34 cents flat (sim, Brightness 8).
- Read the delay with third-order Lagrange interpolation. The Hermite read in Rings is up to 0.75 cents off at 4.2 kHz, against 0.05 for Lagrange (calculation).
- The limit `g ≤ 1` keeps the linear loop stable for any setting. The price is that dark strings cannot ring long: at Brightness 8 the longest T60 is about 884/f0 seconds.
- The formulas match the approach in [Extended Karplus-Strong](https://ccrma.stanford.edu/~jos//pasp//Extended_Karplus_Strong_Algorithm.html). Surge instead corrects pitch with measured tables; do not copy that.

**Dispersion** uses Rings' single long all-pass (`rings/dsp/string.cc`). Its coefficients are `c = -0.618·d/(0.15+d)` and `D = 0.475·d(2-d)·period`. It sounds metallic but is not true stiffness. For accurate stiff strings use Modal with the `series` formula. Cascading real stiffness filters is deferred.

**Bridge coupling** for N strings mixes their waves at the bridge with `S = g·(I - (c/N)·J)`, where J is all ones and `c` runs from 0 to 1. Vibration the strings share decays faster; their differences ring on. This gives the two-stage decay of piano strings ([theory](https://ccrma.stanford.edu/~jos/pasp/Coupled_Strings_Eigenanalysis.html)). It is stable for 0 ≤ c ≤ 2.

**Bow.** The same friction solver serves String and Modal:

```
solve for v:   v = w + G·N·φ(v_bow - v)          w = velocity without the bow, G = admittance
φ(x) = x/√(x² + 0.02²) · (0.2 + 0.8/(1 + |x|/0.2))
```

- For String, `G` is 1/2 and N is 0.05 to 0.4 over the Bow Force range. N = 0 switches the bow off.
- The solution is unique while `G·N < 0.678`, because the steepest fall of φ is -1.475 (calculation). **Clamp G·N to 0.5.**
- Use Newton steps inside a bracket, with bisection as fallback. Plain Newton with 6 steps failed in one corner.
- This replaces STK's `BowTable`, which works on strings but failed on inharmonic Modes. `BowTable` remains the fallback for String.
- The contact itself is the standard [bow-string junction](https://ccrma.stanford.edu/~jos/pasp/Bow_String_Scattering_Junction.html).
- Bow Speed 0 with some force should act as a finger damping the string. Untested.

**Memory.** Delay buffers scale with `Strings` × Polyphony. At 20 Hz and 96 kHz, 12 strings and 128 Voices need about 30 to 60 MB. Allocate for the chosen `Strings`, not always for 12.

**Seam:** bow, bridge coupling, buzz and dispersion inside. Everything that excites or follows the string is a Cable.

| Acceptance (one string, no dispersion, buzz or glide) | Value | From |
|---|---|---|
| Tuning, 41 Hz to 1760 Hz | ± 1 cent | sim: ± 0.1 at 48 and 96 kHz |
| Tuning, 1760 Hz to 4 kHz | ± 4 cents | sim: up to 2.9 at 48 kHz, 0.02 at 96 kHz |
| Tuning with Dispersion | fundamental ± 3 cents up to 880 Hz | T (the formula is exact at f0), margin E |
| T60, f0 ≤ 880 Hz, Brightness ≥ 10, where `g < 1` | ± 5% | sim: within 2% |
| T60 at 1760 Hz, 0.5 s asked, Brightness ≥ 30 | ± 10% | sim: within 2% (Brightness 10: 10% short) |
| T60 elsewhere | never more than 5% longer than asked. At 3.5 kHz it may be 50% short | sim |
| Bowed pitch, 55 to 880 Hz, N 0.2 to 0.4, Bow Speed 0.1 to 0.4, Position 0.127 | within ± 10 cents of the fundamental | sim: ± 4.2 |
| Bowed starting | sounding within 1 s in the same range | E |
| Two-stage decay, 220 Hz, T60 4 s, in-phase vibration | c = 0.01: 1.75 s; c = 0.02: 1.12 s; c = 0.05: 0.53 s, each ± 10% | T |
| DC | mean below -80 dBFS 2 s after a DC step of 1 at `In`, f0 ≥ 110 Hz | E |
| Stability | finite, and not growing with `In` at 0 and the bow off, for every corner of the Parameter space, 60 s, including audio-rate Pitch and Position | linear loop: T. Moving delays: E |

### 4.4 Modal

*Justification: one Module covers every object that can be written as a Mode Table, including all Bodies.*

| | |
|---|---|
| Inlets | `In` |
| Outlets | `Left`, `Right` |
| Tables | `Table A`, `Table B` (may be empty), `B Ratio` (pitch of B relative to A), `Coupling`, `Modes` (1 to 64 per table) |
| Sound | `Pitch`, `Decay` (T60 of a Mode at ratio 1), `Damping` (0 to 3), `Tone` (gain tilt), `Stretch` (-0.5 to 0.5), `Position` (0 to 1), `Width` |
| Bow | `Bow Speed`, `Bow Force` |

**From table to Modes.** For a Mode with ratio `r`, gain `a` and decay multiplier `t`:

```
frequency  f = f0 · r^(1 + Stretch)             fixed Modes (given in Hz) ignore Pitch and Stretch
decay      T60 = Decay · t · r^(-Damping)       fixed Modes use their own T60
gain       a · r^(-Tone) · position weight      (section 5.2)
```

Example: Decay 3 s and Damping 1 on a free bar gives 3.000, 1.088, 0.555 and 0.336 s.

**One Mode** is a trapezoidal state-variable band-pass, as in Plaits. Its decay must be set exactly:

```
g = tan(π f/fs),   q = 10^(-6/(fs·T60)),   r = (1+g²)(1-q) / (g(1+q)),   h = 1/(1 + r·g + g²)
```

Worked example: fs 48 000, f 440, T60 1 s. `g` 0.028805896, `q` 0.999712218, `r` 0.005000052, `h` 0.999027137. The common shortcut `r = 1/Q` makes high Modes ring too long: +7.5% at 5 kHz, +57% at 12 kHz, +233% at 18 kHz.

**Culling.** Fade a Mode out linearly from 0.42·fs to 0.46·fs and skip it above 0.46·fs or 20 kHz. Also skip Modes more than 80 dB below the loudest (E). Do not fold high Modes down an octave, as STK `Modal` does. Recheck when Pitch moves.

**Pitch modulation.** Recalculating `tan` for 64 Modes on every sample is costly. Proposal: new coefficients every 4 samples, interpolated between. Audio-rate Pitch then still works, with some error. **Unverified**, and the main performance risk here.

**Bow.** Same solver as String. `G = Σ a_i²·g_i·h_i` over all Modes, with contact weights `a_i` proportional to `r^(-1/2)`. Bow Force maps to N from 0.01 to 0.2, default 0.05. This replaces STK's and Elements' banded waveguides. Of the methods I tried, only this one stayed near pitch on inharmonic tables:

| Method (sim) | Result on inharmonic tables |
|---|---|
| STK friction table on Modes | Locks to wrong Modes |
| Elements banded waveguides | Silent at low strength; free bar -67 to +56 cents; bowl up to +156 cents |
| Chosen curve, N 0.05, speed 0.1 to 0.8 | Free bar -9 to 0; marimba -2 to 0; bowl 0 to +18; harmonic ± 1 cents |

At N = 0.2 the free bar falls by up to 51 cents and the bowl jumps to its second Mode. That is musically useful, but outside the tuning guarantee.

**Coupling A and B.** A spring joins the two banks at their contact points, solved in the same sample. With `K = κ·πf0/fs`, `w` the free velocities, `x` the spring's stretch and `d'` the previous `d`:

```
F0 = K·(x + d'/2)
d  = (w_A - w_B - (G_A + G_B)·F0) / (1 + (G_A + G_B)·K/2)
F  = F0 + K·d/2            push A with -F and B with +F
x  = x + (d + d')/2
```

Two equal Modes at f0 split into f0 and `f0·√(1+κ)`: for 220 Hz and κ = 0.1 the upper one is 230.7 Hz. RipplerX's "serial coupling" is only a one-way feed plus a fixed frequency shift, so our version adds something new. `SDTInteractors.c` is the precedent for solving a force between two modal objects in one sample.

**Other routings** use Cables: two Modals in parallel or in series. **Body** is a Modal with a fixed table. Placed after Voice Mix it runs once per Patch.

**Seam:** bow and A-B coupling inside. All else is a Cable.

| Acceptance | Value | From |
|---|---|---|
| Mode frequency | ± 1 cent of the table, 20 Hz to 0.4·fs | T (trapezoidal pre-warping is exact), margin E |
| Mode T60 | ± 3% for T60 ≥ 20 ms, up to 0.4·fs | T (error below 0.001% in sim), margin for measurement |
| Coupled split, κ 0.02, 0.1, 0.5, 1 at 220 Hz | upper peak 222.2, 230.7, 269.4, 311.1 Hz, ± 0.5% | T; sim agreed |
| Coupled energy | does not grow with `In` at 0, κ from 0 to 10, 60 s | sim |
| Bowed pitch, N 0.05, speed 0.1 to 0.8, 110 to 880 Hz | harmonic and marimba ± 10 cents; free bar ± 20 cents | sim plus margin |
| Culling | no output above 0.46·fs; moving Pitch through the limit makes no step above -60 dB of the peak | E |
| Position | on `series`, Position 0.5 puts even Modes ≥ 60 dB below Position 0.25 | T, margin E |
| Stability | finite for all Parameters at audio rate, 60 s | fixed coefficients: T. Interpolated: E |

### 4.5 Blown

*Justification: sustained tones that start, crack and overblow by themselves. No Exciter and Cable can do that.*

**One generic Module is better than three.** Reed and lip are the same equation, `p+ = A·p_mouth + (1-A)·p-`, with a different opening `A`: for the reed a static line, for the lip a resonance squared. The jet swaps this for a delayed `x³ - x`. All three use the same bore, the same Inlets and the same Parameters. Three Modules would repeat about 80% of the work.

| | |
|---|---|
| Inlets | `In` (any signal, added into the bore) |
| Outlets | `Out` |
| Parameters | `Mode` (Reed, Jet, Lip), `Pitch`, `Breath` (0 to 1.2), `Breath Noise` (default 0.02, so that it starts), `Tension` (0 to 1), `Taper`, `Brightness`, `Level` |

`Tension` means reed stiffness (Reed), jet length (Jet) or lip frequency from 0.5 to 2 times the pitch (Lip). Its centre is the normal setting.
`Taper` applies to Reed. It runs from 0.5, a cylinder with odd Modes only, towards a cone with all Modes; default 0.35. Below about 0.3 it overblows to the octave or higher.

**Normalised breath.** STK's useful pressure range differs for each instrument. Mapped so that Breath 1 is a solid tone in every Mode:

| Mode | Mapping | Sounds for Breath (sim) |
|---|---|---|
| Reed | Opening `A = 1 - clamp(0.7 + s·Δ, -1, 1)`, `s = 0.44 - 0.26·Tension`. Closing pressure `p_M = 0.3/s`. Mouth pressure = `min(0.85·Breath, 1)·p_M` | 0.7 to 1.15 |
| Jet | Mouth pressure = `min(1.1·Breath, 1.28)`. Jet delay 0.32 of the bore. Both reflections 0.5 | 0.8 to 1.3 (at 55 Hz: up to 1.0) |
| Lip | Mouth pressure = `0.3·Breath`. Bore loss 0.85. Opening `A = min(1, y²)`, `y` = Δ through the lip resonance | 0.2 to 1.2 |

Here `Δ` is mouth pressure minus bore pressure. Theory agrees for the reed: oscillation needs a pressure above 0.552·p_M, which is Breath 0.65 (bore loss 0.95). Because low Breath is silent for Reed and Jet, patches should set Breath near 0.7 and add Velocity or an envelope on top; Cables add to the Parameter.

**Tuning.**

- Bore length before correction, in periods: Reed 1, split into `1 - Taper` and `Taper` around the reed; Jet 1.5; Lip 2. The last two follow STK, which plays the second or a higher resonance of a longer bore.
- The bore's one-pole loss and DC blocker (at f0/100) track Pitch, and their delay is subtracted as in String. STK's fixed filters are the reason its flute and brass need "fudge" offsets.
- Jet: add 0.0122 periods to the bore.
- Lip: set the lip resonance to 0.965·f0 and add 0.03 periods to the bore. Keep constant Q. With `u = (f0/440)·(44100/fs)`: pole radius `1 - 0.003·u`, input gain `0.012·u²`. With STK's own constants the lip is silent at 110 and 220 Hz (sim). Faust's `brassLipsTable` uses constant Q and the lower gain, and notes the same silence.
- The numbers 0.0122, 0.965 and 0.03 are my calibrations, fitted by simulation.
- Scale outputs to equal loudness. Raw RMS at Breath 1 is 0.65·p_M (Reed), 1.28 (Jet) and 0.16 (Lip).

**Seam:** valve and bore inside. Vocal, brass-body or bell resonance after it is a Cable into Modal. With Breath 0 the bore is a poor passive tube; use String with Open ends for that.

| Acceptance (32, 48 and 96 kHz) | Value | From |
|---|---|---|
| Reed pitch, Taper 0.5 and 0.35, Breath 0.8 to 1.0, 55 to 1760 Hz | ± 8 cents | sim: -4.7 to +1.5 |
| Jet pitch, Breath 0.8 to 1.0, 55 to 1760 Hz | ± 10 cents | sim: +2.2 to +5.3 |
| Jet pitch, Breath 1.15, 110 to 1760 Hz | ± 10 cents | sim: +1.3 to +3.5 |
| Lip pitch, Breath 0.7 to 1.2, 55 to 880 Hz | ± 15 cents | sim: -5.8 to +10.6 |
| Lip pitch, Breath 0.2 to 0.7 | ± 45 cents; the bend is wanted | sim: up to +35.7 |
| Reed, silence | no sustained tone at Breath ≤ 0.5 | T (threshold 0.65) |
| Onset to 90% level at Breath 1, f0 ≥ 220 Hz | Reed and Jet < 0.6 s; Lip < 0.2 s | sim, without Breath Noise: at most 0.41, 0.15, 0.03 s |
| Reed at Taper 0.5 | Modes 2 and 4 at least 30 dB below Mode 1 | sim: 35 dB |
| Passive decay | Breath 0 and `In` 0: falls below -90 dB within 1 s at 110 Hz | E |
| Stability | finite and bounded for every Breath, Tension and Taper, 60 s, including audio-rate Breath | static Breath: sim. Audio rate: E |

T60 does not apply to Blown.

## 5. Mode Tables

### 5.1 Format (version 1)

JSON. A Patch stores its tables by value (ADR-0011), so a Patch never depends on an outside file. The same object can be saved and imported alone. A table has either `modes` or `formula`.

```json
{ "format": 1, "name": "Marimba bar", "shape": "cos",
  "modes": [ { "ratio": 1,     "gain": 1.0,  "t60": 1.0, "k": 2 },
             { "ratio": 3.99,  "gain": 0.25, "t60": 0.67, "k": 3 },
             { "ratio": 10.65, "gain": 0.25, "t60": 0.67, "k": 4 },
             { "hz": 2443,     "gain": 0.2,  "t60": 0.157 } ] }

{ "format": 1, "name": "Stiff string", "formula": { "name": "series", "count": 32, "B": 0.0004 } }
```

| Field | Meaning | Default |
|---|---|---|
| `ratio` | Frequency relative to the played pitch. Ratio 1 is the played pitch, not always the lowest Mode (bells) | one of `ratio` or `hz` is required |
| `hz` | Fixed frequency. Ignores Pitch, Stretch and Decay | |
| `gain` | Linear, may be negative | 1 |
| `t60` | With `ratio`: multiplier on Decay. With `hz`: seconds | 1; required with `hz` |
| `k` | Order used for the position weight | place in the list |
| `shape` | `sin`, `cos` or `none` | `sin` |

- 1 to 64 Modes per table. `ratio` from 0.01 to 1000, `hz` from 10 to 20 000, `t60` above 0. Reject a table that breaks this; do not repair it silently.
- Unknown fields are kept and ignored, so later versions can add to the format.
- **Any formula can be turned into a list** in the Patch Bay and then edited Mode by Mode. The reverse is not possible.
- The example's numbers are STK `ModalBar`'s marimba. Its fourth Mode is fixed at 2443 Hz, the precedent for `hz`. The `k` values are mine.

### 5.2 Position weight

`sin` gives `sin(π·k·x)`, for things held at both ends. `cos` gives `cos(π·k·x)`, for things with free ends, with `k = n + 1` for Mode n. `none` gives 1. Here x is `Position`.

At x = 0.5 a `sin` table loses its even Modes. A free bar loses Modes 2, 4 and so on, which is correct for a hit in the centre. For two-dimensional shapes the rules below are **my approximations**, chosen so that centre and edge hits differ in the right direction.

### 5.3 The five named formulas

All are normalised to ratio 1 for the first Mode, sorted upwards, and cut at `count` (default 32). Gains and T60 multipliers are 1; Tone and Damping shape them.

**1. `series(step, power, B)`**: strings, tubes and squared series.

```
r_n = (1 + step·(n-1))^power · √((1 + B·n²)/(1 + B))            k = n, shape sin
```

| Settings | Meaning | First ratios |
|---|---|---|
| 1, 1, 0 | Harmonic string or open tube | 1, 2, 3, 4, 5 |
| 2, 1, 0 | Closed tube | 1, 3, 5, 7, 9 |
| 1, 2, 0 | Squared, glassy | 1, 4, 9, 16, 25 |
| 1, 1, 0.0004 | Stiff string | 1, 2.0012, 3.0048; n = 10: 10.1960 (+33.6 cents); n = 20: 21.5364 |

**2. `bar(ends)`**: `free` (xylophone, glockenspiel) or `clamped` (tine, kalimba, ruler).

```
r_n = (β_n/β_1)²   with cos β·cosh β = 1 (free)  or  cos β·cosh β = -1 (clamped at one end)
```

- `free`: β = 4.730041, 7.853205, 10.995608, 14.137165 gives 1, 2.7565, 5.4039, 8.9330, 13.3443, 18.6379. A [university acoustics page](https://www.phys.uconn.edu/~gibson/Notes/Section4_1/Sec4_1.htm) lists the same values rounded (2.76, 5.40, 8.93). `k = n + 1`, shape cos.
- `clamped`: β = 1.875104, 4.694091, 7.854757, 10.995541 gives 1, 6.2669, 17.5475, 34.3861, 56.8426. `k = n - 0.5`, shape sin, so Position 1 is the free tip.

**3. `membrane()`**: ideal round drumhead, from zeros of Bessel functions ([background](https://en.wikipedia.org/wiki/Vibration_of_a_circular_membrane)).

```
r = j(m,n)/j(0,1),   j(0,1) = 2.404826
k = 2n - 1 if m = 0,  otherwise 2(m + n - 1),   shape sin
```

| (m,n) | 0,1 | 1,1 | 2,1 | 0,2 | 3,1 | 1,2 | 4,1 | 2,2 | 0,3 | 5,1 |
|---|---|---|---|---|---|---|---|---|---|---|
| ratio | 1 | 1.5933 | 2.1355 | 2.2954 | 2.6531 | 2.9173 | 3.1555 | 3.5001 | 3.5985 | 3.6475 |

The k rule makes a centre hit (x = 0.5) excite only Modes with m = 0, as on a real drum. Ship zeros as a precomputed table of 64.

**4. `rect(aspect, power)`**: rectangular sheet. Power 0.5 is a stretched skin, 1 is a stiff plate with supported edges.

```
r = ((m² + (n/aspect)²) / (1 + 1/aspect²))^power,   m, n ≥ 1       k = m + n - 1, shape sin
```

- Skin, aspect 1.28: 1, 1.4619, 1.6920, 2, 2.0080, 2.4280.
- Plate, aspect 1.28: 1, 2.1371, 2.8629, 4, 4.0321, 5.8951.
- Plate, aspect 1.5, Mode (2,1) by hand: (4 + 0.4444)/(1 + 0.4444) = 3.0769.

**5. `chladni(power, b)`**: round plates, cymbals, gongs and bells, from [Chladni's law](https://en.wikipedia.org/wiki/Chladni%27s_law).

```
r = ((m + b·n)/2)^power,   m ≥ 2 (nodal diameters), n ≥ 0 (nodal circles)      k = n, shape cos
```

- Flat plate, power 2, b 2: 1, 2.25, 4, 4, 6.25, 6.25, 9, 9, 9, 12.25.
- Cymbal-like, power 1.6, b 2: 1, 1.9131, 3.0314, 3.0314, 4.3322, 4.3322, 5.7995.
- Real cymbals and bells have powers from about 1.4 to 2.4, according to the linked page.
- With b = 2 many Modes coincide. The default is b = 2.1, so they beat against each other (E).

### 5.4 Data tables to ship

| Table | Ratios or frequencies | Source |
|---|---|---|
| Marimba | 1, 3.99, 10.65, fixed 2443 Hz | STK `ModalBar.cpp` |
| Vibraphone | 1, 2.01, 3.9, 14.37 | STK `ModalBar.cpp` |
| Agogo | 1, 4.08, 6.669, fixed 3725 Hz | STK `ModalBar.cpp` |
| Glass | 1, 2.32, 4.25, 6.63, 9.38 | STK `BandedWG.cpp` |
| Singing bowl | 0.9961, 1.0039, 2.9792, 2.9933, 5.7045, 5.7045, 8.9982, 9.0155, 12.8330, 12.8074, 17.2808, 21.9760 | STK `BandedWG.cpp` |
| Bell, simple | 0.5, 1, 1.2, 1.5, 2 (hum, prime, tierce, quint, nominal) | Ideal minor-third tuning; see [strike tone](https://en.wikipedia.org/wiki/Strike_tone) |
| Vowels a, e, i, o, u | Five fixed Modes each. Bass "a": 600, 1040, 2250, 2450, 2750 Hz; gains 1, 0.4467, 0.3548, 0.3548, 0.1; first bandwidths 60 and 70 Hz | Faust `formantValues`, which credits the Csound manual |
| Violin body | 525.7 Hz (40.5 ms), 1080.7 (7.5), 2270.5 (6.3), 2327.3 (2.3), 3518.2 (2.2) | Calculated from STK `Bowed.cpp` at 44.1 kHz. STK runs these in series, so this is only similar |
| Tambourine | 2300, 5600, 8100 Hz; gains 0.1, 0.8, 1; T60 3.8, 15.6, 15.6 ms | STK `Shakers.cpp`, converted |
| Sleigh bells | 2500, 5300, 6500, 8300, 9800 Hz; gains 1, 1, 1, 0.5, 0.3; T60 15.6 ms | STK `Shakers.cpp`, converted |

- Bandwidth to T60: `T60 = ln(1000)/(π·BW) = 2.2/BW`. 60 Hz is 36.6 ms.
- Faust also holds finite-element bell data and measured guitar-like bodies with 40 Modes (`churchBellModel`, `modeInterpRes`). They are good later additions. They come under the LGPL with credit, and need an entry in `THIRD_PARTY.md`; so do the vowels.
- The marimba's tuned 1 : 4 : 10 agrees with a [marimba bar patent](https://patentimages.storage.googleapis.com/12/4b/73/67f24c40ad69ae/US5686679.pdf). For the vibraphone, the sources I found give conflicting third Modes, none near STK's 3.9, so treat that table as a sound, not a measurement.

### 5.5 Acceptance for Mode Tables

| Test | Value | From |
|---|---|---|
| Every formula against the ratios in 5.3 | ± 0.0001 | T |
| Save and load | identical ratios, gains and T60 | E |
| Formula turned into a list | output identical to the formula's | E |
| Wrong input (no Modes, 65 Modes, ratio 0, NaN, both `ratio` and `hz`) | rejected with a message; the old table stays | E |
| Table change while sounding | no step above -40 dB of the present level | E |

### 5.6 Do not copy RipplerX's tables

Its free-beam row uses 2.7421 where theory gives 2.7565, and the recalculation code indexes the wrong array entry. Its drumhead row lacks the (8,1) Mode at 5.0836. Generate tables from the formulas above.

## 6. Tier S and Tier A: every idea, decided

| Idea | Decision | Reason |
|---|---|---|
| Karplus-Strong and waveguide strings (S) | **v1, String** | |
| Modal Resonators, Mode Tables (S) | **v1, Modal** | |
| Two coupled Resonators (S) | **v1, inside Modal** | Must be sample-exact |
| Bodies (S) | **v1, Modal** with fixed Modes | Same signal shape; convolution is v2 in the effects research |
| Particles, PhISEM (S) | **v1, Particles** | |
| Analog drum voices (S) | Reject as Modules | Strike, Modal, Noise, VCA and envelopes build them. Ship as presets in v2 |
| Bowed string (A) | **v1, inside String** | Adds two Parameters instead of a Module |
| Reed, jet, lip (A) | **v1, Blown** | |
| Banded waveguides, bowed bars and bowls (A) | **v1 as a sound, not a Module** | Modal's bow did better in simulation |
| Comb banks, sympathetic strings, resonator banks (A) | **v1, String** with several strings | Or a second String through a Cable |
| Dispersion, pitch glide, curved bridge (A) | **v1, inside String** | Few lines each; large change of character |
| Formant voice (A) | **v1 as a table** | Oscillator into Modal with a vowel table |
| Electric piano (A) | No Module | Modal (clamped bar), then Drive. Needs an offset before Drive for pickup asymmetry |
| Commuted synthesis (A) | No Module | Linear stages can be reordered with Cables |
| Vocal tract (Kelly-Lochbaum) (A) | **Defer, first candidate after v1** | New sound, but needs its own tract controls and glottal source |
| Several movable contacts and pickups, Sculpture-style (A) | Defer | One contact and Position give most of it |
| Table morphing from A to B | Defer to v1.x | Needs a rule for matching Modes |
| Tone holes and register vent (STK `BlowHole`) | Defer | Realism more than new range |
| Blown bottle (STK `BlowBotl`) | Reject | Close to Jet |
| Sapphire TubeUnit | Reject | Close to Blown, and off pitch by design |
| Hammer felt with feedback | Defer | Realism; would need to sit inside String |
| True stiffness filters for strings | Defer | Modal `series` covers it |
| Guiro, ratchet, water drops (STK `Shakers`) | Defer | Particles and an envelope come close |
| 2D and 3D meshes | Reject for v1 | High cost; Modal covers membranes and plates |
| Sample and granular Exciters | v2 | ADR-0002 |
| DaisySP physical models | Reject as a source | Ports of the same Mutable code; use the originals |
| Audio In as an Exciter | Not decided here | Belongs to the shell. Any signal can already excite String and Modal |

## 7. Building order

String and Modal are each too large for one ticket. Suggested split, each part testable alone:

1. Modal: Modes, culling, table format and formulas.
2. Strike.
3. String: one string, tuned loop, `Ends`.
4. Particles.
5. String: several strings, `Layout`, `Bridge Coupling`, `Width`.
6. Shared bow solver, then the bow in String, then in Modal.
7. Modal: Table B and `Coupling`.
8. Blown: Reed, then Jet, then Lip.
9. String: Dispersion, Buzz, Tension Glide.

## 8. ADR check

No ADR is contradicted.

- **ADR-0008** is confirmed. Both of its examples, friction and coupled Resonators, failed in simulation when delayed by a block or less.
- **ADR-0002** lists dual-Resonator coupling; here it lives inside Modal.
- **ADR-0012** holds: Faust is used as reference and data only.
- **CONTEXT.md** lists bow and breath as examples of an Exciter, "a Module that injects energy". In v1 they are parts of String, Modal and Blown. Suggested addition: "Bow and breath are built into the Resonator they drive."

This file relies on three things the ADRs do not state: stereo as two Outlets, every Parameter accepting Cables, and pitch in semitones.

**Suggested glossary terms**

- **Contact**: the point where a bow or a coupled Resonator acts on a Resonator, solved within one sample.
- **Bore**: the air column inside a Blown Module.
- **Fixed Mode**: a Mode given in Hz that ignores Pitch.
- **Strings**: the number of strings one String Module runs per Voice. Not Polyphony.
- **Position**: where a Resonator is excited, as a fraction of its length.

## 9. Not verified

- **CPU cost** of every Module. Highest risks: 64 Modes with moving Pitch, 12 strings with a bow, two coupled tables.
- **How anything sounds.** No audio was judged by ear.
- **Single precision.** All simulations used doubles. Low strings and long T60 are the likely trouble spots.
- **Sample rates.** String plucks ran at 48 and 96 kHz and Blown at 32, 48 and 96 kHz. Bow and coupling ran only at 48 kHz. Nothing ran at 44.1 kHz.
- **Audio-rate modulation** of Pitch, Position and bow Parameters.
- **Not simulated:** Strike, Particles apart from its collision count, `Ends` Open, Buzz, Tension Glide, several strings (only the theory), the bow with several strings, Bow Speed 0 as a damper, Breath Noise levels.
- **Blown Tension** was checked for the reed at 0, 0.5 and 1, and for the lip at one pitch. The jet setting moves pitch strongly (about -70 cents at a ratio of 0.4).
- **Position rules** for `membrane`, `rect` and `chladni`, and the default b of 2.1.
- **Violin body** and **vibraphone** tables, as noted above.
- **Patent status** of digital waveguides.

## 10. Sources

Repositories: see the table in section 1.

Strings: [Extended Karplus-Strong](https://ccrma.stanford.edu/~jos//pasp//Extended_Karplus_Strong_Algorithm.html), [coupled strings](https://ccrma.stanford.edu/~jos/pasp/Coupled_Strings_Eigenanalysis.html) and [bow-string junction](https://ccrma.stanford.edu/~jos/pasp/Bow_String_Scattering_Junction.html), all by J. O. Smith, CCRMA.

Modes: [bar ratios](https://www.phys.uconn.edu/~gibson/Notes/Section4_1/Sec4_1.htm), [circular membrane](https://en.wikipedia.org/wiki/Vibration_of_a_circular_membrane), [Chladni's law](https://en.wikipedia.org/wiki/Chladni%27s_law), [bell partials](https://en.wikipedia.org/wiki/Strike_tone), [tuned bars, US patent 5686679](https://patentimages.storage.googleapis.com/12/4b/73/67f24c40ad69ae/US5686679.pdf).

Particles: [PhISEM notes, McGill](https://caml.music.mcgill.ca/~gary/618/week12/phism.html).

Not taken from a source: the friction curve constants, the Blown calibrations, the Lagrange choice, and every value marked E or sim.
