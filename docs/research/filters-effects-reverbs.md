# Filters, EQ, effects and reverbs: the shortlist

Research for issue #1. Date: 2026-12-14. Sources were read in clones at the pinned commits. Nothing was built, run or listened to, so statements about sound come from the algorithm or from the linked opinions.

## Decision

**Twelve Modules for v1**: ten that shape sound, plus VCA and Mixer. Two safety stages are built into Voice Mix and the final output, and are not Modules. Convolution is **v2**.

Ranked, most valuable first. Difficulty: 1 = an afternoon of copying, 5 = a rewrite. "Either" means the Module can run per Voice or once per Patch, decided by ADR-0009. Commits are in the table below this one.

| # | Module | What it adds that nothing else here does | Where | Source and paths | Licence | Diff. |
|---|---|---|---|---|---|---|
| 1 | **Filter** | Clean, stable multimode filtering under audio-rate modulation; several responses at once | Either, mostly per Voice | sst-filters: `include/sst/filters/CytomicSVF.h`, `include/sst/filters/CytomicSVFQuadForm.h` | GPL-3.0-or-later; `CytomicSVF.h` may also be copied as MIT | 2 |
| 2 | **Analog Filter** (`Model`: Transistor, Diode, MS-20 style) | Filters that saturate inside their own resonance loop | Either, mostly per Voice | DaisySP: `Source/Filters/ladder.h`, `.cpp`. vital: `src/synthesis/filters/diode_filter.h`, `.cpp`. sst-filters: `include/sst/filters/K35Filter.h` | MIT; GPL-3.0-or-later; GPL-3.0-or-later | 3 |
| 3 | **Drive** (`Shape`) | New harmonics: saturation, folding, rectifying, bit and rate crushing | Either | sst-waveshapers: `include/sst/waveshapers/ADAA.h`, `Wavefolders.h`, `Rectifiers.h`, `Saturators.h`, `DCBlocker.h`. vital: `src/synthesis/effects/distortion.h`, `.cpp`. sst-filters: `include/sst/filters/HalfRateFilter.h` | GPL-3.0-or-later (all) | 3 |
| 4 | **Reverb** (`Model`: Space, Vast) | Space around the whole Patch, from room to endless wash | Once per Patch | sst-effects: `include/sst/effects/Reverb2.h`. airwindows: `plugins/LinuxVST/src/Galactic3/Galactic3.h`, `Galactic3Proc.cpp` | GPL-3.0-or-later; MIT | 3 |
| 5 | **Delay** | Discrete, tempo-synced echoes with a coloured feedback loop | Once per Patch | vital: `src/synthesis/effects/delay.h`, `.cpp`, `src/synthesis/lookups/memory.h` | GPL-3.0-or-later | 3 |
| 6 | **Compressor** | Level control: evens out, ducks, and lifts quiet detail (upward, 1 or 3 bands) | Once per Patch | vital: `src/synthesis/effects/compressor.h`, `.cpp`, `src/synthesis/filters/linkwitz_riley_filter.h`, `.cpp` | GPL-3.0-or-later | 3 |
| 7 | **VCA** | One signal multiplying another: envelopes, tremolo, AM, ring modulation | Either | Own code. Reference: Fundamental `src/VCA-1.cpp` | Own code; reference GPL-3.0-or-later | 1 |
| 8 | **Mixer** | Balance and stereo placement of several signals | Either | Own code. References: sst-basic-blocks `include/sst/basic-blocks/dsp/PanLaws.h`, Fundamental `src/VCMixer.cpp` | Own code; references GPL-3.0-or-later | 1 |
| 9 | **Chorus** (`Type`: chorus, ensemble, flanger, vibrato) | Width and movement from modulated short delays | Once per Patch | DaisySP: `Source/Effects/chorus.h`, `.cpp`, `flanger.h`, `.cpp`. eurorack: `plaits/dsp/fx/ensemble.h` | MIT (both) | 2 |
| 10 | **EQ** | Final tone balance: low shelf, two bells, high shelf in one Module | Once per Patch | Filter's `CytomicSVF.h` core. Layout reference: sst-effects `include/sst/voice-effects/eq/EqNBandParametric.h` | as Filter | 1 |
| 11 | **Phaser** | Moving notches with resonant feedback | Either | vital: `src/synthesis/filters/phaser_filter.h`, `.cpp`, `src/synthesis/effects/phaser.h`, `.cpp` | GPL-3.0-or-later | 3 |
| 12 | **Frequency Shifter** | Moves every partial by the same number of Hz, so harmonic sounds turn inharmonic | Either | sst-basic-blocks: `include/sst/basic-blocks/dsp/HilbertTransform.h`, `QuadratureOscillators.h`. sst-effects: `include/sst/voice-effects/modulation/FreqShiftMod.h` | Hilbert: MIT or GPL-3; others GPL-3.0-or-later | 2 |

**Built in, not Modules**

| Part | What it does | Source | Licence | Diff. |
|---|---|---|---|---|
| **Safety limiter** on the final output, on by default | Stops resonant Patches from reaching the speakers at dangerous level | stmlib: `dsp/limiter.h`, `dsp/dsp.h` | MIT | 1 |
| **Voice guard** in Voice Mix | Silences and resets one Voice that has blown up, before it ruins the sum | Own code | Own code | 1 |

### Pinned commits

| Repo | Commit | Where the licence was read |
|---|---|---|
| [surge-synthesizer/sst-filters](https://github.com/surge-synthesizer/sst-filters) | `67fcbae3888aabbd0dd52d4a6794d0d7faaa4038` | File headers, LICENSE.md |
| [surge-synthesizer/sst-effects](https://github.com/surge-synthesizer/sst-effects) | `00ac1da5b18238f51a86dbbf4fe4a633510de0af` | File headers |
| [surge-synthesizer/sst-waveshapers](https://github.com/surge-synthesizer/sst-waveshapers) | `dd12f31a5a9016c9895e52d1a00eee0e1eebe6ce` | File headers, LICENSE.md. The header names a sister library (`sst-jucegui`) by mistake, but says GPL 3 or later |
| [surge-synthesizer/sst-basic-blocks](https://github.com/surge-synthesizer/sst-basic-blocks) | `50cedabd79b863e530e1906da2826946f1039c15` | File headers. Only headers that say so are also MIT |
| [mtytel/vital](https://github.com/mtytel/vital) | `636ca0ef517a4db087a6a08a6a8a5e704e21f836` | File headers. The README forbids using the Vital and Tytel names for products |
| [airwindows/airwindows](https://github.com/airwindows/airwindows) | `6d87013e5091dbc907af7d62ab9451c0afb44b6e` | File headers, LICENSE |
| [electro-smith/DaisySP](https://github.com/electro-smith/DaisySP) | `2c72eaf9eac5fc0dca1919d65d606da907832618` | File headers, LICENSE |
| [pichenettes/eurorack](https://github.com/pichenettes/eurorack) | `f4cfa7697095a28d292bff758beb51deb49b5a86` | File header of each file used. Other parts of this repo are GPL-3 |
| [pichenettes/stmlib](https://github.com/pichenettes/stmlib) | `d18def816c51d1da0c108236928b2bbd25c17481` | File headers |
| [VCVRack/Fundamental](https://github.com/VCVRack/Fundamental) | `ce3326407eb49ba188509b07912d58772b22e284` | LICENSE.md |
| [HiFi-LoFi/FFTConvolver](https://github.com/HiFi-LoFi/FFTConvolver) (v2) | `f2cdeb04c42141d2caec19ca4f137398b2a76b85` | File headers, COPYING.txt |

All of these can go into a GPL-3.0-or-later project (ADR-0003).

## Why these

The algorithm selector is called `Model`, `Shape` or `Type` throughout, because *Mode* already means a resonant partial in the glossary.

### 1. Filter: the one SVF core

Andrew Simper's trapezoidal SVF is the only clean core we need. It stays stable while cutoff is modulated at audio rate, where biquads misbehave; a [Cycling '74 thread](https://cycling74.com/forums/audio-rate-modulation-of-filters-at-high-resonance-how-can-i-do-it-without-things-getting-out-of-control) recommends it for exactly this.

- Responses: low-pass, high-pass, band-pass, notch, peak, all-pass, bell, low and high shelf. 12 or 24 dB per octave by running two in series.
- Give it separate low-pass, band-pass and high-pass Outlets, since the core computes all three anyway.
- `CytomicSVFQuadForm.h` already runs four independent filters side by side, with smoothed coefficients. That maps directly onto Voice lanes.
- Accepted limit: bells and shelves narrow near the top of the spectrum.

### 2. Analog Filter: one Module, three Models

This earns its own place because its saturation sits *inside* the loop. Filter followed by Drive cannot do that, and a Cable loop would add a block of delay (ADR-0008). It also costs more CPU, so it should not slow down the clean Filter.

| Model | Character | Why this source |
|---|---|---|
| Transistor | Creamy and full, the classic ladder sound | Small scalar code with no tables, pass-band compensation, 4x oversampled, low-pass and band-pass and high-pass |
| Diode | The squelchy "acid" peak | Saturates in its stages and has a high-pass in the feedback. sst-filters' `DiodeLadder.h` was rejected because it is linear |
| MS-20 style | Aggressive and noisy, as low-pass or high-pass | tanh in the loop, already four lanes |

The three are treated as distinct characters in this [Attack Magazine filter guide](https://www.attackmagazine.com/technique/tutorials/whats-up-with-filters-a-practical-guide-to-synthesizer-tone-control/). Name the third Model something other than the trademark in the UI. `K35Filter.h` is adapted from Odin 2, whose [own file](https://github.com/TheWaveWarden/odin2/blob/265e9e227581357efb87ed7217381f8a40c5e2bf/Source/audio/Filters/Korg35Filter.cpp) is also GPL-3.0-or-later, so credit both in `THIRD_PARTY.md`.

### 3. Drive: one waveshaper

Shapes: soft, hard, asymmetric, west-coast fold, sine fold, rectifier, bit crush, rate crush.

**Anti-aliasing decision: first-order ADAA plus 2x oversampling.** ADAA (antiderivative anti-aliasing) smooths the harmonics that oversampling alone handles badly. [Vicanek](https://www.vicanek.de/articles/AADistortion.pdf) shows that 2x oversampling alone removes only 6 dB of aliasing from a hard-driven saturator, and that the two methods work best together. [Chowdhury's measurements](https://ccrma.stanford.edu/~jatin/Notebooks/adaa.html) support the same pairing.

- The sst wavefolders and rectifiers already have ADAA. The soft, hard and sine shapes do not; their antiderivatives are simple and we write them.
- Bit and rate crush skip anti-aliasing on purpose: the aliasing is the sound.
- Asymmetric and rectifier shapes need a DC blocker after them.

### 4. Reverb: one Module, two Models

Two Models are enough. Two separate Modules would duplicate every Parameter.

- **Space** (Surge Reverb2) is the everyday reverb: size, decay, diffusion, buildup, damping, modulation, pre-delay, width. Build it first.
- **Vast** (Airwindows Galactic3) is the ambient wash. About 200 active lines.

In the [VCV community thread on favourite free reverbs](https://community.vcvrack.com/t/what-are-your-favorite-free-reverbs-in-vcv-rack/25714), both families get strong support. LarsBjerregaard mostly uses Reverb2 or Galaxy, Saturata praises Reverb2's diffusion and buildup, and cubistguitar reaches for Galaxy first. Galaxy is the Sapphire adaptation of Galactic, as its [source](https://github.com/cosinekitty/sapphire/blob/2035563363f52270c6c35a13c2ce8988211fe124/src/galaxy_engine.hpp) says. Plateau also has real fans there (see rejects). Airwindows' own [Airwindopedia](https://github.com/airwindows/airwindows/blob/6d87013e5091dbc907af7d62ab9451c0afb44b6e/Airwindopedia.txt) calls Galactic3 a plain improvement on Galactic.

### 5. Delay

Stereo and ping-pong, tempo sync, filter and saturation in the loop, gliding delay time with smooth interpolation. The feedback path must live inside the Module, because a feedback Cable adds one block. It runs once per Patch for memory reasons: 2 s of mono delay at 48 kHz for 127 Voices is about 49 MB.

### 6. Compressor

Vital's design compresses downward and upward, in one band or three. That covers both ordinary levelling and the "OTT" sound, which [EDMProd](https://www.edmprod.com/ott-tutorial/) treats as a defining tool of modern electronic music. Upward compression also suits physical models: it lifts quiet decay and body detail.

We add two things the source lacks: a **sidechain Inlet** for ducking, and an **envelope Outlet**, which removes the need for a separate envelope follower.

### 7-8. VCA and Mixer

- **VCA** must accept negative gain values. That single choice makes it a ring modulator. Fundamental's `VCA-1.cpp` clamps its control to 0-1 and computes each channel one at a time, so use it only as a behaviour reference.
- **Mixer**: four channels, each with level and pan Inlets, and a stereo output. An LFO into pan gives auto-pan.

### 9. Chorus

In DaisySP the chorus and flanger are the same engine: a modulated delay of up to about 8 ms versus 0.1-7 ms. That is the case for one Module. `ensemble.h` adds the three-phase string-machine Type, which matters for this project's string sounds. The Juno-60 style remains a common reference point for chorus; the [TAL-Chorus-LX page](https://www.kvraudio.com/product/tal-chorus-lx-by-tal-software) has a 4.67 rating, though from only three reviews.

### 10. EQ

It adds no new sound: four Filters in series do the same. It is kept because nearly every Patch wants it, it costs almost nothing to build, and it saves three Modules of clutter. **If the list must shrink, cut this first.**

### 11. Phaser

Twelve all-pass stages with a filtered, saturated feedback path. It cannot be patched from Filters, because the feedback would be a block late. Vital's version already runs in lanes. Surge's `Phaser.h` was rejected because it allocates memory when the stage count changes, which ADR-0010 forbids on the audio thread.

### 12. Frequency Shifter

The only Module here that breaks harmonic ratios, which is a natural partner for bells, bars and plates. Small shifts with feedback give endlessly rising or falling sweeps. Ableton's [frequency shifter article](https://www.ableton.com/en/blog/tutorial-sound-design-tips-for-lives-frequency-shifter/) shows its range, from gentle tremolo to risers. It ranks last because it is the least often needed.

### Safety: limiter and Voice guard

Resonant models do blow up. In the [RipplerX thread on KVR](https://www.kvraudio.com/forum/viewtopic.php?p=9042179), the developer traced excess loudness to an internal limiter that was not working, one user reported crazy spikes, and another called spikes normal for physical modelling synths.

1. **Voice guard, in Voice Mix.** If a Voice produces NaN or infinity, silence it and reset its state. Also apply a soft ceiling well above normal level.
2. **Safety limiter, at the final output.** On by default, no added latency, followed by a hard clamp.
3. **Feedback Cables.** The Engine should replace non-finite values with zero as it copies the block.

Two traps found in the source:

- stmlib's `SoftLimit` is **not** a limiter. It keeps growing beyond ±3. Use `SoftClip`, which stops at ±1.
- Neither function catches NaN, and one NaN would stay in the limiter's peak follower forever. Check for non-finite values **first**.

The limiter's attack and release are fixed per sample, so they must be rescaled to the Patch's internal sample rate. A look-ahead limiter was rejected for this job because it adds latency.

## Convolution: v2

**Not v1.** It ships with the v2 sampler.

- It needs the same asset work as the sampler: load audio files, store or reference them in the Patch, resample to the internal rate, and swap them off the audio thread. Building that once is cheaper.
- Our modal Resonators already cover bodies in v1, and those can be modulated. An impulse response is frozen.
- It is still worth having. Convolving a synthetic guitar with a recorded body makes it more convincing, according to [Sound On Sound](https://www.soundonsound.com/techniques/vive-la-convolution), which also stresses that the result depends entirely on the quality of the recording. So a small curated library is part of the job.

What it will add: real rooms, speaker cabinets and measured instrument bodies. Once per Patch only.

**Source for v2:** FFTConvolver (MIT): `FFTConvolver.h/.cpp`, `TwoStageFFTConvolver.h/.cpp`, `AudioFFT.h/.cpp`, `Utilities.h/.cpp`. It splits head and tail so the long tail can run in the background. DSP difficulty 3, plus the asset work.

## Porting cost per Module

**Rule: port the algorithms, do not link the libraries.** The sst effects fix their block size at compile time (a power of two, at least 4), while ours varies from 1 to 64 (ADR-0008). Vital's code lives inside its own framework. One small project-owned lane type, used by every port, removes most of the coupling below.

| Module | What makes the source expensive | Fits Voice lanes? | Diff. |
|---|---|---|---|
| Filter | SSE macros (simde on ARM); `FastMath.h` tangent; quad form needs the sst filter-state struct and a tuning-table provider | Yes, already 4 lanes | 2 |
| Analog Filter: Transistor | None. Scalar, 4x oversampled | Yes, simple maths | 2 |
| Analog Filter: Diode | Vital `poly_float`, `Processor` base class, `futils.h`, `one_pole_filter.h`, coefficient lookup table | Yes; only `tick` is needed | 3 |
| Analog Filter: MS-20 style | Same sst coupling as Filter | Yes, already 4 lanes | 2 |
| Drive | sst SSE macros and waveshaper state; asymmetric shape uses a global table; half-band filter packs left/right and even/odd samples into one register | Shapes yes; half-band filter must be rearranged | 3 |
| Reverb: Space | Compile-time block size, sst smoothers, very large fixed buffers (pre-delay alone 1.5 M floats); sums input to mono | No, once per Patch | 3 |
| Reverb: Vast | VST2 wrapper, duplicate float and double code, dither; fixed arrays. The author warns that changing size makes noise, so crossfade it | No, once per Patch | 3 |
| Delay | Vital framework, `poly_float`, lookup-based interpolation, `memory.h` heap buffers | Possible, but memory is the limit | 3 |
| Compressor | Vital framework; crossovers fixed at 120 Hz and 2.5 kHz; three-band path is stereo-packed | Yes, after porting | 3 |
| VCA, Mixer | None | Yes | 1 |
| Chorus | DaisySP: none. Ensemble: small-buffer `fx_engine.h`, sine table in `resources.h`, constants tuned to 48 kHz, so they must be rescaled | Yes, small delays | 2 |
| EQ | Same as Filter | Yes | 1 |
| Phaser | Vital framework, `poly_float`, coefficient table | Yes, already in lanes | 3 |
| Frequency Shifter | sst block-size template and smoothers; Hilbert filter is stereo-packed | Yes, after rearranging | 2 |
| Safety limiter | `dsp.h` contains ARM-only assembly, so copy the few functions needed, not the header | Not needed | 1 |

Vital's `poly_float` is four wide but holds **two Voices in stereo**, not four Voices. Every Vital port needs its lanes rearranged.

## Rejected

### Reverbs

| Candidate | Reason |
|---|---|
| Plateau ([ValleyRackFree](https://github.com/ValleyAudio/ValleyRackFree) `src/Plateau/Dattorro.cpp`, GPL-3.0-or-later) | **The runner-up**, with clean framework-free code. In the VCV thread above, Ohmer and VirtualModular favour it, but LarsBjerregaard finds it can run out of control and that its sound grows tiring, and GPaudio left it over metallic resonances. Use it if Space disappoints |
| Vital reverb | Dense, but tied to its framework, with little support. One [KVR user](https://www.kvraudio.com/forum/viewtopic.php?p=8717963) rates Vital's built-in effects below Massive X's |
| [CloudSeedCore](https://github.com/GhostNoteAudio/CloudSeedCore) (MIT) | About 45 Parameters, and it allocates memory when they change. Its maker says it is [not a general-purpose reverb](https://www.kvraudio.com/news/ghost-note-audio-releases-cloud-seed-algorithmic-reverb-v2-0-60893). Vast fills this role in far less code |
| Clouds, Rings and Elements reverb (MIT) | Small and good, but tuned to a fixed rate and narrower in range than Space |
| ReverbSC, MVerb, Surge Reverb1, other Airwindows reverbs | Near-duplicates of the two kept |
| Spring reverb | A dispersive string Resonator gets close; impulse responses cover it in v2 |

### Filters

| Candidate | Reason |
|---|---|
| OB-Xd / SEM style | Filter at 12 dB plus Drive comes close. Counter-evidence: a [KVR user](https://www.kvraudio.com/forum/viewtopic.php?p=9100828) ranks Surge's version among their all-time favourites. **First candidate for a fourth Model** |
| Vital ladder, Sallen-Key and dirty filters; sst vintage ladders | Duplicates of the Transistor and MS-20 style Models. The sst Runge-Kutta ladder is also costly |
| Surge warp and tri-pole filters | Interesting but obscure |
| Formant filter | A modal Resonator with a vowel Mode Table, or three Filters |
| Comb filter | A string Resonator, or Chorus at a short delay |

### Effects and utilities

| Candidate | Reason |
|---|---|
| Ring modulator, tremolo | VCA |
| Auto-pan, standalone Pan | Mixer, plus a per-Voice pan Inlet on Voice Mix |
| Separate flanger, vibrato, ensemble | Types of Chorus |
| Rotary speaker | Approximated by Filter, Chorus, VCA and an LFO. Revisit in v2 if organs matter |
| Tape | Drive plus a modulated Delay. The [AnalogTapeModel](https://github.com/jatinchowdhury18/AnalogTapeModel) hysteresis is costly for the difference |
| Amp and cabinet | Drive now; convolution in v2 |
| Bit crusher | A Shape in Drive |
| Envelope follower | An Outlet on Compressor |
| Limiter, gate, transient shaper | Safety limiter and Compressor cover the main uses |
| Pitch shifter, vocoder, spectral effects | Large, and away from the physical modelling focus |
| Granular (Clouds, Nimbus) | Already the first v2 stretch item (ADR-0002) |
| Mid/side and width tools | Too small a gain for a Module |
| The rest of Airwindows (540 plugins) | Mostly mixing tools. Users favour [channel, tape and monitoring plugins](https://www.kvraudio.com/forum/viewtopic.php?p=7528353), which suit a DAW better than a synthesis Patch |

## Gaps to settle

Nothing here contradicts an ADR. Four things are undecided and affect these Modules:

1. **Stereo.** ADR-0007 Cables carry one signal and no ADR mentions stereo. Recommendation: effects have left and right Inlets and Outlets, the right Inlet copies the left when uncabled, and Voice Mix outputs stereo with a per-Voice pan Inlet.
2. **Several Cables into one Inlet.** Not defined. Recommendation: sum them, so Mixer is for balance, not plain addition.
3. **The final output.** The safety limiter needs a home, and the glossary has no term for the last Module in a Patch. Recommendation: **Output**.
4. **Latency.** Recommendation: no v1 Module adds look-ahead. Oversampling filters still add a small phase delay.

Suggested glossary terms: **Output**, **Safety Limiter**, **Voice Guard**, **Model** (a Module's algorithm selector, distinct from *Mode*), **Lane**, **Sidechain**.

## Not verified

- **Sound and CPU cost.** Nothing was built or heard. Check Analog Filter and Drive first at high Polyphony, since both oversample per Voice.
- **The difficulty scores** are estimates from reading.
- **Reverb choice.** The evidence is mainly one forum thread. Render Space against Plateau on dry physical models before finalising.
- **Vital's delay, phaser and compressor.** Chosen on code and features; I found no independent praise of them specifically.
- **Frequency Shifter demand.** The sources describe uses, not popularity.
- **Layout references.** `EqNBandParametric.h` was confirmed to exist but not studied.

## Sources

**Code:** the pinned repos above, plus these rejected candidates, read at: ValleyRackFree `86f02e431136a7f5c96a872b99b7115b7e133e05` (licence in LICENSE.md), CloudSeedCore `deb21ded9eb7dad9b3ff94ce1ba96a963716594e`, AnalogTapeModel `604372e4ffd9690c3e283362e4598cb43edbb475`, sapphire `2035563363f52270c6c35a13c2ce8988211fe124`.

**Technical:** [Vicanek on ADAA](https://www.vicanek.de/articles/AADistortion.pdf), [Chowdhury on ADAA](https://ccrma.stanford.edu/~jatin/Notebooks/adaa.html), [Cycling '74 on audio-rate filter modulation](https://cycling74.com/forums/audio-rate-modulation-of-filters-at-high-resonance-how-can-i-do-it-without-things-getting-out-of-control), [Sound On Sound on convolution](https://www.soundonsound.com/techniques/vive-la-convolution).

**Community and press:** [VCV reverbs](https://community.vcvrack.com/t/what-are-your-favorite-free-reverbs-in-vcv-rack/25714), [RipplerX on KVR](https://www.kvraudio.com/forum/viewtopic.php?p=9042179), [Surge's OB-Xd filter on KVR](https://www.kvraudio.com/forum/viewtopic.php?p=9100828), [built-in synth reverbs on KVR](https://www.kvraudio.com/forum/viewtopic.php?p=8717963), [Airwindows picks on KVR](https://www.kvraudio.com/forum/viewtopic.php?p=7528353), [Cloud Seed on KVR](https://www.kvraudio.com/news/ghost-note-audio-releases-cloud-seed-algorithmic-reverb-v2-0-60893), [TAL-Chorus-LX](https://www.kvraudio.com/product/tal-chorus-lx-by-tal-software), [Attack Magazine on filters](https://www.attackmagazine.com/technique/tutorials/whats-up-with-filters-a-practical-guide-to-synthesizer-tone-control/), [EDMProd on OTT](https://www.edmprod.com/ott-tutorial/), [Ableton on frequency shifting](https://www.ableton.com/en/blog/tutorial-sound-design-tips-for-lives-frequency-shifter/).
