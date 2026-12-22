# Oscillator family: sources and the minimal Module set

Research for issue #2. Scope: virtual analog, wavetable, additive, FM/phase distortion, noise. Out of scope: filters, effects, Exciters, Resonators, sampling. Researched 2026-12-13/14; clones are read only (nothing built or run).

Terms follow `CONTEXT.md`. Terms I propose that are not in the glossary yet are marked (new) and listed at the end.

## 1. Decision: five Modules

Maximum sound, minimum Modules (ADR-0002). Five Modules cover the whole family. Every other Plaits-style engine is rejected in section 4, each with a reason.

| # | Module | What it adds that no other Module does | Inlets / Outlets | Main Parameters | Source (repo@commit, paths) | Licence | Anti-aliasing | Difficulty |
|---|---|---|---|---|---|---|---|---|
| 1 | **Analog Osc** | Classic subtractive sources: saw, ramp, triangle, pulse and PWM from two Parameters, hard sync, through-zero FM, unison/supersaw. | In: Pitch, FM, PM, Shape, PW, Sync, Reset. Out: Out, Phase (new). | Coarse, Fine, Shape (saw/ramp/tri to square), Pulse Width, FM Depth, Unison (1-7), Detune. | `pichenettes/eurorack@f4cfa7697095a28d292bff758beb51deb49b5a86`: `plaits/dsp/oscillator/variable_shape_oscillator.h` (285 lines, master/slave sync), `plaits/dsp/oscillator/oscillator.h` (253 lines, through-zero FM, impulse train). Needs `pichenettes/stmlib@e3bd7c9cc00e4364166f9905c0509b6ffd0535ec` (the eurorack submodule pin): `dsp/polyblep.h`. | MIT, Emilie Gillet header in every file (read in clone). | PolyBLEP/BLAMP on every discontinuity, so no oversampling by default. | 3 |
| 2 | **Wavetable** | Any single-cycle or multi-frame table: morphing digital timbres, formant sweeps, PWM tables, imported sounds. Also covers wave-terrain-style scanning. | In: Pitch, FM, PM, Phase, Frame, Warp, Reset. Out: Out, Phase. | Table (asset), Frame, Warp Mode (none/bend/squeeze/quantize/sync/pulse width), Warp Amount, Quality (Clean/Raw), Coarse, Fine, Unison. | Design is ours (a few hundred lines). References: `vital@636ca0ef517a4db087a6a08a6a8a5e704e21f836` `src/synthesis/lookups/wavetable.h` and `src/synthesis/producers/synth_oscillator.cpp` (phase-warp functions `bendPhase`, `squeezePhase`, `quantizePhase`, `syncPhase`, `pulseWidthPhase`); `surge@cd2962fefa93194be81684a3a281aeef0b29a390` `src/common/dsp/Wavetable.cpp` (`MipMapWT`) and `resources/data/wavetables/WT fileformat.txt`; `eurorack@f4cfa769...` `plaits/dsp/oscillator/wavetable_oscillator.h` (Hermite read, `InterpolateWaveHermite`). | Vital and Surge: GPL-3.0-or-later (headers read). Plaits: MIT. Tables: see section 3. | Mip-mapped band-limited tables, mip level chosen per sample from the instantaneous phase increment, with crossfade. Quality "Raw" skips it on purpose (lo-fi, PPG-like). | 4 |
| 3 | **Operator** | FM and phase-distortion building block: sine core with phase modulation, linear FM, self-feedback and phase warp. Several Operators cabled together make DX-style FM; one with Warp makes Casio-style PD. | In: Pitch, FM, PM, Feedback, Warp, Sync, Reset. Out: Out, Phase. | Ratio (or Coarse/Fine), Level, Feedback, Warp Mode and Amount, Quality (1x, 2x, 4x). | `eurorack@f4cfa769...`: `plaits/dsp/oscillator/sine_oscillator.h` (`SinePM`, 512-point sine table, PM up to index 32), `plaits/dsp/engine/fm_engine.cc` (feedback and 4x oversampling pattern), `plaits/dsp/fm/operator.h` (external-modulation operator), `plaits/dsp/downsampler/4x_downsampler.h` (FIR decimator), `plaits/dsp/engine2/phase_distortion_engine.cc` (master/slave phase plus `SinePM`). Warp functions: Vital `synth_oscillator.cpp` as above. | MIT (Plaits, headers read). Vital part is GPL-3.0-or-later and optional. | Oversampling inside the Module (1x/2x/4x, FIR decimation) plus a high-pitch limit on FM index (Plaits `hf_taming`). | 3 |
| 4 | **Additive** | Harmonic-series spectrum shaped live, per Voice, with no table rebuild: organ drawbars, spectral sweeps, bell-less "glassy" pads. | In: Pitch, FM, Centroid, Slope, Bumps. Out: Out, Aux (drawbar bank). | Mode (integer/organ), Centroid, Slope, Bumps, Harmonics (up to 24 plus 8). | `eurorack@f4cfa769...`: `plaits/dsp/oscillator/harmonic_oscillator.h` (120 lines, Chebyshev recurrence), `plaits/dsp/engine/additive_engine.cc` (151 lines, spectrum macros). Cross-check: `electro-smith/DaisySP@2c72eaf9eac5fc0dca1919d65d606da907832618` `Source/Synthesis/harmonic_osc.h` (per-sample port). | MIT (both, headers read). | Exact: each harmonic is faded to zero as it approaches Nyquist (`amplitude * (1 - 2 f k)`), no mips, no oversampling. | 2 |
| 5 | **Noise** | White, pink, brown/violet colours, dust/velvet crackle, and band-limited clocked (sample-and-hold) noise, all in one Module. | In: Rate, Clock, Density. Out: Out. | Color (violet to white to pink to brown), Density (dust, 0 = off), Rate (0 = every sample; else clocked, pitched noise), Seed. | Pink: `surge-synthesizer/sst-basic-blocks@50cedabd79b863e530e1906da2826946f1039c15` `include/sst/basic-blocks/dsp/PinkNoise.h` (Stenzel "A New Shade of Pink", public domain; header says usable outside GPL). Clocked: `eurorack@f4cfa769...` `plaits/dsp/noise/clocked_noise.h` (104 lines), `plaits/dsp/noise/dust.h` (48 lines). Brown, violet and white: a few lines of ours. | PinkNoise.h: public domain algorithm in a GPL-3.0-or-later repo, header allows use outside GPL. Plaits: MIT. | None needed for white/pink/brown. Clocked steps use PolyBLEP (as in Plaits). | 1 |

Cost summary: Analog Osc and Operator are cheap per sample. Wavetable is the heaviest (about 4 interpolated reads per sample per Voice when mips are crossfaded). Additive costs one multiply-add per harmonic. Noise is nearly free.

## 2. Reasoning, per Module

### 2.1 Why these sources

- **Plaits (MIT) is the base for 1, 3, 4, 5.** It is compact, battle-tested and already written for audio-rate modulation: `oscillator.h` takes per-sample external FM with through-zero support (file comment: "audio-rate linear FM, with through-zero capabilities"), `variable_shape_oscillator.h` takes a per-sample frequency and computes the sub-sample reset time for hard sync, and `sine_oscillator.h` has `SinePM`, a phase-modulation lookup valid for modulation indices up to 32. DaisySP re-packages the same algorithms with a per-sample `Process()` and a sample rate passed at `Init`, which makes it a good cross-check, but it loses the sync and phase-output features we need (its `VariableShapeOscillator` syncs only to an internal master set by `SetSyncFreq`). So the port starts from upstream Plaits.
- **Vital and Surge (GPL-3.0-or-later) are references, not code bases.** Vital rebuilds a band-limited waveform per voice at the start of each block (`computeSpectralWaveBufferPair`, `last_harmonic` derived from the block's phase increment) and crossfades the old and new buffers. That works for note pitch, but audio-rate FM changes the increment inside the block, so it breaks our "pitch may be audio-rate from any Module" rule. Surge picks the mip once per cycle (`WavetableOscillator.cpp`, the `state[voice] == 0` branch) and decimates levels with a 63-tap filter (`Wavetable.cpp` `MipMapWT`). Same problem. We take Vital's phase-warp formulas and Surge's file format, and write the oscillator core ourselves.
- **sst-basic-blocks PinkNoise.h** is the only pink-noise source found that is public domain, tiny and fast (multirate binary sources plus a 12-tap FIR). It is the one sst file I recommend taking verbatim.

### 2.2 Analog Osc (virtual analog)

- One Module replaces separate saw, square, triangle and PWM Modules: Shape morphs saw/ramp/triangle to square, Pulse Width bends it. This is what `VariableShapeOscillator` does, and DaisySP keeps the same two controls.
- **Unison** (supersaw) is a Parameter, not a Module, so the common "fat saw" needs one Module instead of seven plus a mixer. It costs N oscillators inside one instance (lanes already run all Voices side by side, ADR-0009). v1 is mono out; stereo spread waits for v1.x.
- **Audio-rate input:** Pitch is an exponential Inlet in note numbers (semitones) and needs one fast `exp2` per sample. FM is linear through-zero (`f * (1 + fm * depth)`, as in Plaits `oscillator.h`). PM adds to the phase. All three accept any Cable at audio rate.
- **Sync through Cables (new idea, needed by ADR-0007):** a float Cable cannot carry a sub-sample event, so the master oscillator's `Phase` Outlet (a 0 to 1 ramp) is the sync signal. The slave sees the ramp wrap between two samples, recovers the exact reset time as `phase_now / (phase_now - phase_prev + 1)`, and applies the BLEP at that time, exactly as Plaits does with its internal master phase. Any other Cable (a gate, an LFO) is treated as a rising edge at sample resolution, which is correct but aliases.
- **Adaptation cost (difficulty 3):**
  - Replace `ParameterInterpolator` (block-linear parameter ramps) with per-sample input arrays. Easy.
  - The `while (transition_during_reset || !reset)` edge loops are branchy; across SIMD lanes they become masked blends. This is the main work.
  - Frequencies are already in cycles per sample, so no 48 kHz assumption lives in the oscillator. The fixed 48 kHz sits only in `NoteToFrequency` and the `a0` constant (`dsp.h`: `kSampleRate = 48000`, `kCorrectedSampleRate = 47872.34`). Replace with `exp2` of the note and the Patch's internal rate.
  - Plaits clamps frequency to `kMaxFrequency = 0.25` (a quarter of the sample rate). Keep it, and note that at a 48 kHz internal rate this is 12 kHz.
- **Alias quality is unverified.** PolyBLEP at second order is the cheapest method; the headless render CLI should measure alias level at 2, 5 and 10 kHz before the Module is accepted. If it falls short, the upgrade path is `sst-basic-blocks` `EllipticBlepOscillators.h` (722 lines, MIT/GPL dual-licensed in its header, built on Signalsmith's MIT elliptic-blep). It looks stronger but has an internal-only sync ratio, runs its pole filters every sample, clamps corrections at very high frequencies (comment in `csip`) and I could not confirm audio-rate FM behaviour. Treated as a v1.x option, unverified.

### 2.3 Wavetable

**Decisions asked by the ticket:**

1. **Anti-aliasing / mip-mapping: per-sample mip selection, built at load, FFT band-limited.**
   - At load, resample every Frame to 2048 samples, take an FFT, and for each octave level keep only the harmonics that cannot alias at the highest increment that level serves (level k keeps at most 1024 >> k harmonics, valid while increment is at most 2^(k-11) cycles per sample). Inverse FFT gives the level's table. Frames never need re-processing at run time.
   - One level per octave, matching the practice described by Earlevel (2048-sample tables, one table per octave, each with fewer harmonics: [earlevel.com part 3](https://www.earlevel.com/main/2012/05/09/a-wavetable-oscillator%E2%80%94part-3/)) and the KVR thread summaries I found (2 to 4 tables per octave, 2048 or 4096 as the minimum length: [KVR](https://www.kvraudio.com/forum/viewtopic.php?p=7834404)).
   - **The level is chosen per sample** from the instantaneous `|phase[n] - phase[n-1]|`, not from the Pitch Inlet. This is what makes FM, PM, Phase-input and Warp all safe: whatever the effective phase slope is, the right level is read. The two nearest levels are crossfaded linearly to avoid a timbre jump at the switch.
   - Storage: levels with at least 256 harmonics stay at 2048 samples; higher levels are decimated so each holds at least 8 samples per cycle of its top harmonic. That is about 5 x 2048 floats per Frame (about 40 KiB), so a 256-Frame table is about 10 MiB as float32 (half as int16). **These numbers are my proposal and unverified**; the ticket that builds it should confirm interpolation noise stays below the alias target with Hermite reads.
   - Frame position is a morph between two Frames, done by crossfading their samples in the time domain (same as Surge and Plaits). Vital-style spectral morphing is rejected: it needs an FFT per voice per block.
   - **Quality "Raw"** turns mips and Hermite off (nearest or linear read of level 0). It gives the grainy digital sound of PPG-style and Plaits/Braids tables on purpose, and makes a separate "Alias" oscillator (Surge has one) unnecessary.
   - Rejected alternative: the Plaits method (store the integral of each wave, differentiate and low-pass at read time, `wavetable_oscillator.h`). It is cheap and needs no mips, but only suppresses aliasing to first order and is built around 128-sample tables; it would sound dull or dirty with 2048-sample tables.
2. **Table file format:**
   - **Import `.wav`** (mono, 16/24-bit int or 32-bit float; frame length from a Parameter, default 2048, or from a Serum-style `clm ` chunk, which I recall but did not verify). This is what AKWF, Vital exports, Serum exports and WaveEdit all produce.
   - **Import Surge `.wt`**, because Surge's format is documented in its repo (`resources/data/wavetables/WT fileformat.txt`: header `vawt`, wave size 2 to 4096, up to 512 waves, float32 or int16, optional XML metadata) and there is a large community library in it. About 50 lines.
   - Internal representation: float32 Frames of 2048 samples; mips are rebuilt at load, never stored on disk.
   - Vital's `.vitaltable` is not imported in v1 (not examined beyond the headers; unverified).
   - Open point for the spec (ADR-0011 says Patch JSON is the saved state): a Patch must either embed the table (a 256-Frame table is 2 MiB as 16-bit PCM) or reference it by name plus hash. I suggest embed-by-default for tables under a size limit, reference above it. Not decided here.
3. **Free factory tables:**
   - **Adventure Kid Waveforms (AKWF), CC0.** `KristofferKarlAxelEkstrand/AKWF-FREE@8de90bf94376670947369e69de0af6b9fbd19286`: `LICENSE.md` is CC0 1.0 Universal (read in clone), 4358 single-cycle `.wav` files under `AKWF/` (600 samples, 16-bit, 44.1 kHz per its README). The author's own page also states CC0: [adventurekid.se](https://www.adventurekid.se/akrt/waveforms/adventure-kid-waveforms/). Ship a curated subset (a few hundred files) assembled by a build-time tool into multi-Frame tables per category, resampled to 2048.
   - **Generated tables of our own** (sine to saw, sine to square, PWM, harmonic ladders, formant sets, "NES triangle", sync sweeps), made by a build-time tool in GPL-3.0-or-later. These cost no licence risk and need no downloads.
   - **Not used:**
     - Vital's factory wavetables and presets: not in the repo, and its README forbids redistributing "the presets that come with the free version" (separate licence).
     - Surge's `resources/data/wavetables` (202 files, including a `Waldorf` folder and `wavetables_3rdparty` authors such as Emu, Layzer, A.Liv): no per-file licence statement found in the repo, its `doc/Wavetables.md` or its FAQ ([FAQ](https://surge-synth-team.org/surge-xt/faq/) says output is yours but is silent on the bundled tables). Unverified, so excluded. Many "Generated" ones can be reproduced by our own tool.
     - Plaits `waves.bin` (128-sample Braids-style waves): inside an MIT repository, but I did not verify the provenance of each wave. Optional, low priority.
- **Warp (phase distortion on a wavetable):** copy the five formulas from Vital `synth_oscillator.cpp` (`bendPhase`, `squeezePhase`, `quantizePhase`, `syncPhase`, `pulseWidthPhase`, about 60 lines, GPL-3.0-or-later) as phase-in, phase-out functions. Because the mip level follows the warped phase's slope, they stay band-limited.
- **Wave-terrain-style scanning** needs no extra Module: Phase and Frame are two coordinates, and both Inlets accept audio-rate Cables, so cabling two oscillators into them traces a path through the terrain.
- **Difficulty 4:** FFT-based mip builder and asset loaders, per-lane gathers (lanes can sit on different levels and Frames, so reads are scalar gathers, not SIMD loads), a shared read-only table across lanes, and an off-audio-thread table swap into the Compiled Schedule.

### 2.4 Operator (FM and phase distortion)

- **Why a dedicated sine Module:** an operator is a sine with phase modulation, almost free; running it through the Wavetable's mip and Frame machinery would cost five to ten times more per operator, and FM wants several operators. One Operator Module cabled to others covers 2-operator FM, 3 and 4-operator stacks, parallel carriers, ring-like effects and sine/sub oscillators.
- **Forward FM works at audio rate through Cables:** modulator Out into carrier PM (or FM) is a forward connection, so it is sample-accurate. Plaits itself offers an "external modulation" operator (`fm/operator.h`, `MODULATION_SOURCE_EXTERNAL`).
- **ADR-0008 consequence:** any feedback through a Cable costs one block of delay. Therefore:
  - **Self-feedback is a Parameter inside the Module** (Plaits `fm_engine.cc` does this with `previous_sample_`, and DX7-style `fb_state` in `fm/operator.h`).
  - Two Operators modulating each other through Cables (cross-feedback) will sound wrong and block-size dependent. Document it in the Module's help text.
- **Phase distortion:** Warp Mode/Amount applies the same Vital-derived phase functions before the sine lookup, which gives Casio CZ-style resonant and sync-like timbres from a single Operator. Plaits' PD engine is a different thing (a master/slave phase generator feeding `SinePM`); the same sound results from cabling Analog Osc's `Phase` Outlet into an Operator's PM Inlet. I found no compact open source of the actual CZ algorithm, so the Warp set is ours; this part is unverified as a CZ match.
- **Anti-aliasing cost:** FM with a large index generates partials far above Nyquist. Plaits oversamples 4x with a short FIR decimator (`4x_downsampler.h`, 4 coefficients used in two phases, so 8 taps) and shrinks the maximum index at high pitch (`hf_taming`). The Operator does likewise, with Quality 1x/2x/4x: the incoming PM and FM Cables are upsampled by linear interpolation, the sine and Warp run at the higher rate, and the output is decimated. Cost scales with the factor. The Patch's internal sample rate (ADR-0005) is an alternative lever that raises quality for every Module at once. Each Operator is band-limited at its own output, so a cabled chain is safe stage by stage, but a stage's own fold-over is only controlled by its own oversampling.
- **Adaptation cost (difficulty 3):** `SinePM` uses a global 512-entry `lut_sine` with linear interpolation. That is a read-only constant, fine for lanes, but check its error against the alias target (linear on 512 points is limited to roughly 80 dB; unverified). `SinePM` hard-codes a modulation range of plus or minus 32 cycles. The oversampling FIR and `hf_taming` constants assume a 48 kHz tuning and need re-derivation at other rates (`hf_taming` is expressed in note numbers around 72, not Hz).

### 2.5 Additive

- **Why separate from Wavetable:** a table is fixed at load time and rebuilding mips costs milliseconds, so it cannot follow a per-Voice, per-block spectrum. Additive can: Centroid, Slope and Bumps move a spectral envelope over 24 harmonics (plus 8 organ drawbar harmonics on Aux) and each harmonic's gain is smoothed. The ticket and the handoff both list additive as a required family, and it is the cheapest Module here (about 250 lines MIT in total).
- **Not covered by Resonators:** inharmonic partials belong to the modal Resonator (Mode Tables), so Additive is harmonic only. This avoids a near-duplicate (ADR-0002).
- **Audio-rate input:** the oscillator already advances `phase_ += fm.Next()` per sample, so a per-sample Pitch/FM array drops in. Adaptations: wrap negative phase (through-zero FM), compute the per-harmonic Nyquist fade from the block's maximum frequency, and keep amplitudes smoothed per block.
- **Difficulty 2:** the harmonic loop is the SIMD axis (harmonics across lanes within a Voice, or Voices across lanes, whichever the Engine prefers). The code calls `SineNoWrap` (global table) and `ONE_POLE` macros. Needs the `lut_sine` table or a polynomial sine.

### 2.6 Noise

- **One Module, not four.** White, pink, brown, violet, dust and clocked noise are cheap and share state handling. Dust (`Dust()` in Plaits) is velvet-like impulses at a random density; clocked noise (`ClockedNoise`) is band-limited sample-and-hold with PolyBLEP steps, which doubles as "pitched noise" (Plaits' noise engine uses it with a filter; the filters belong to the filter ticket).
- **Not an Exciter:** noise bursts and PhISEM particles are Exciters (out of scope). Smooth or fractal random sources for modulation (`fractal_random_generator.h`, `smooth_random_generator.h` in Plaits, `fractal_noise.h` in DaisySP) belong to the modulation research, not here.
- **Adaptation cost (difficulty 1):** Plaits' `stmlib::Random` is a global `static` generator, which cannot be used with lanes. Use per-lane xorshift/LCG state, seeded per Voice so Voices decorrelate (a Seed Parameter makes renders reproducible for the test tools). The `Rate` clock is a phase accumulator in cycles per sample (rate independent).

## 3. Wavetable decisions in one place

| Question | Decision | Verified in |
|---|---|---|
| Anti-aliasing | Per-sample mip level from the instantaneous phase increment, one level per octave, FFT band-limited at load, two-level crossfade, cubic Hermite read; "Raw" mode off. | Design is mine; building blocks read in Vital `wavetable.h`, Surge `Wavetable.cpp`, Plaits `wavetable_oscillator.h`. Numbers unverified. |
| Frame size | 2048 samples. | Earlevel part 3 (fetched). |
| File formats | Import `.wav` and Surge `.wt`; no stored mips. | Surge `WT fileformat.txt` read. `clm ` chunk unverified. |
| Factory tables | AKWF (CC0) curated subset plus our own generated tables. | AKWF-FREE `LICENSE.md` read at pinned commit; author page fetched. |
| Excluded content | Vital presets and tables, Surge bundled tables, Plaits `waves.bin` (optional later). | Vital README read; others unverified. |

## 4. Rejects (and one "later")

Each row answers "does it make a sound the five Modules cannot make cheaply enough to belong in v1?". Answer is no unless stated.

| Candidate | Source | Verdict | Reason |
|---|---|---|---|
| Waveshaping engine | Plaits `engine/waveshaping_engine.cc` ("Slope -> Waveshaper -> Wavefolder", 110 lines); `surge-synthesizer/sst-waveshapers@dd12f31a5a9016c9895e52d1a00eee0e1eebe6ce` | No (as an oscillator) | A waveshaper or wavefolder fed by Analog Osc through a Cable gives the same sound. It belongs to the effects shortlist (ADAA there). Keep a cabled Analog Osc into a shaper as the recipe. |
| Wave terrain | Plaits `engine2/wave_terrain_engine.cc` | No | Covered by Wavetable with audio-rate Phase and Frame Inlets (section 2.3). |
| Speech (SAM/LPC) | Plaits `engine/speech_engine.cc` | No | Data-heavy tables of uncertain provenance (unverified), novelty sound. Vowel sounds come from Wavetable formant Frames plus a formant filter (filter ticket). A vocal-tract Resonator is a separate Tier decision (report section 4, Pink Trombone). |
| Formant/FOF, VOSIM, Z, grainlet oscillators | Plaits `oscillator/formant_oscillator.h`, `vosim_oscillator.h`, `z_oscillator.h`, `grainlet_oscillator.h`; DaisySP equivalents | No | Near-duplicates of wavetable formant Frames. "Grain" engine (windowed sine) is better as the v2 granular Exciter. |
| Swarm | Plaits `engine/swarm_engine.cc` (229 lines) | No | Unison on Analog Osc covers the main use. |
| Chords | Plaits `engine/chord_engine.cc` | No | Chords come from Note In and Polyphony or several cabled oscillators; a v2 preset. |
| String machine | Plaits `engine2/string_machine_engine.cc` | No | Analog Osc plus an ensemble effect; a v2 preset. |
| Chiptune | Plaits `engine2/chiptune_engine.cc`, `oscillator/nes_triangle_oscillator.h` | No | Pulse widths from Analog Osc, "NES triangle" as a generated table, a bit-crusher from effects. |
| Analog drum voices (bass drum, snare, hi-hat) | Plaits `dsp/drums/*.h`, DaisySP | No (v2 percussion presets) | They are patches of Operator, Analog Osc, Noise, envelopes and filters. The one thing a patch makes expensive is the 808 metallic hi-hat (six detuned squares, Plaits `hi_hat.h` `SquareNoise`): six Analog Osc instances. Revisit as a Noise "Metal" mode only if the v2 presets need it. |
| 6-operator FM | Plaits `engine2/six_op_engine.cc`, `fm/*` (about 1k lines plus DX7 `.syx` banks) | No for v1, candidate for v1.x | Operators cabled together make every DX7 algorithm except the ones with feedback loops spanning several operators (those cost a block per ADR-0008 and would have to live inside one Module). DX7 patch import is not v1. The `.syx` banks are Yamaha factory voices; their redistribution status is unverified, so do not ship them. |
| Plaits VA-with-filter engine | `engine2/virtual_analog_vcf_engine.cc` | No | A filter ticket matter. |
| Vital oscillator code | `vital@636ca0ef...` `synth_oscillator.cpp` (1514 lines) | No (reference only) | Per-block, per-voice FFT band-limiting and its own SIMD types; wrong for audio-rate pitch and too large. Only the phase-warp formulas are reused. Note the repo's last commit is 2022-04-20 (README: "updated on a delay after binary releases"). |
| Surge Classic/Modern/Window/S&H/Alias/FM2/FM3/Sine/Twist/String oscillators | `surge@cd2962fe...` `src/common/dsp/oscillators/` | No | GPL-3.0-or-later and tied to Surge's storage and parameter plumbing. `FM2Oscillator.cpp` (217 lines) and `FM3Oscillator.cpp` (300) are fixed 2/3-operator structures that Operators cover; Twist is a Plaits port; String is a physical-model oscillator for the resonator tickets. |
| sst-basic-blocks `DPWSawPulseOscillator.h` | `sst-basic-blocks@50cedabd...` | No | A DPW saw and pulse is a weaker anti-aliaser than PolyBLEP once audio-rate FM is involved, and offers nothing Analog Osc lacks. |
| sst-basic-blocks `EllipticBlepOscillators.h` | same repo | Later (v1.x option) | See section 2.2. |
| STK oscillators | `thestk/stk@6aacd357d76250bb7da2b1ddf675651828784bbc`: `src/BlitSaw.cpp`, `BlitSquare.cpp`, `SineWave.cpp`, `FM.cpp`, `rawwaves/` | No | License is MIT-style (`LICENSE` read; it asks, non-bindingly, that modifications be sent back). But BLIT saw/square keep a fixed harmonic count and the file itself warns "this setting may produce aliasing in the signal when the frequency is changing", which is the opposite of what we need. STK's FM classes are fixed four-operator algorithms that load waves from the `rawwaves/` directory (45 files). STK stays the reference for the Resonator and wind tickets. |
| DaisySP `Oscillator`, `Fm2`, `HarmonicOscillator`, noise | `DaisySP@2c72eaf9...` `Source/Synthesis/*`, `Source/Noise/*` (MIT) | Cross-check, not the base | Equivalent to the Plaits sources we use but with weaker polyBLEP triangle (leaky integrator) and no phase-ramp sync. `Fm2.Process()` (65 lines) shows how little an FM pair needs. |
| Faust `oscillators.lib`, `noises.lib` | Faust libraries | No | ADR-0012 (no Faust in the build). |
| Vital-style per-voice spectral morph modes | Vital | No | FFT per voice per block; Additive and Frame morph cover the use. |

## 5. Integration notes for the spec

- **Pitch unit:** I assume every Pitch Inlet takes a note number in semitones (float, Note In's output) and converts with a fast `exp2`. If the Engine chooses another unit (volts per octave, Hz), only the conversion changes. This needs a decision in the spec; none of the ADRs fixes it.
- **Sample-rate independence:** none of the five Modules needs a fixed rate. Everything is in cycles per sample. Concrete 48 kHz leaks to re-check: `NoteToFrequency` and `a0` (`dsp.h`), `hf_taming` and `kMaxFrequency`, the lookup `lut_fm_frequency_quantizer` (ratios only, safe), and the Noise filters (not part of our Noise).
- **Global lookup tables:** sine (`lut_sine`, 512 entries), `lut_4x_downsampler_fir`, `lut_midi_to_f_high`. All read-only constants, safe to share across lanes; we will replace the pitch table with `exp2` and keep or regenerate the others.
- **Lanes:** Analog Osc, Operator and Noise are lane-friendly with masks for events. Wavetable needs scalar gathers per lane. Additive vectorises over harmonics.
- **Block size 1 to 64:** no Module here depends on a fixed block size; Plaits' `kMaxBlockSize = 24` scratch buffers must be resized to 64, and its parameter ramps replaced by per-sample input arrays or per-block ramps.
- **THIRD_PARTY.md entries needed (ADR-0003):** eurorack/Plaits and stmlib (MIT, Emilie Gillet), sst-basic-blocks `PinkNoise.h` (public domain algorithm, Stefan Stenzel; file by Surge Synth Team), Vital phase-warp functions (GPL-3.0-or-later, Matt Tytel), Surge `.wt` format spec (format only), AKWF (CC0, Kristoffer Ekstrand; CC0 needs no notice but record it).

## 6. Conflicts with ADRs

None blocking. Items that touch an ADR and need the spec to say something:

- **ADR-0007 (universal float Cables):** hard sync and "reset" need a stated convention. I propose the `Phase` Outlet (a 0 to 1 ramp) as the sync signal and rising-edge detection for everything else.
- **ADR-0008 (feedback costs a block):** operator self-feedback is a Module Parameter (implemented); cross-feedback between Operators via Cables is allowed but block-delayed.
- **ADR-0009 (lanes):** Wavetable reads are per-lane gathers; table data is shared, per-Voice state is per lane.
- **ADR-0011 (Patch JSON as state):** wavetable data needs an embed-or-reference rule (section 2.3).
- **ADR-0012 (no Faust):** respected; no Faust code used.

## 7. Suggested new glossary terms

- **Wavetable**: a set of Frames read by a Wavetable Module; **Frame**: one single-cycle waveform within a Wavetable.
- **Phase** (as a Cable convention): a 0 to 1 ramp that an oscillator's `Phase` Outlet publishes; usable as a sync source or as an input that drives another oscillator's table read.
- **Unison**: several detuned copies of one oscillator summed inside a single Module (not the same as a Voice).
- **Operator**: the sine-with-phase-modulation Module used for FM and phase distortion.
- **Warp**: a phase-distortion function applied to an oscillator's phase before its table or sine read.
- **Mip Level**: one band-limited copy of a Wavetable used for a given pitch range.

## 8. Unverified or open

- Alias level of PolyBLEP (Analog Osc) and of the 512-point linear `lut_sine` (Operator) against the project's target: needs measurement with the headless tools.
- Exact mip layout numbers, table memory, and Hermite versus linear read quality (section 2.3).
- Serum-style `clm ` chunk in `.wav` files; `.vitaltable` format.
- Whether Surge's bundled wavetables, or Vital's factory tables, may be redistributed (no licence statement found); provenance of Plaits `waves.bin`; redistribution of the DX7 `.syx` banks in Plaits.
- Whether the EllipticBlep oscillators behave well under audio-rate FM and PM.
- Whether Operator Warp reproduces Casio CZ phase distortion (no CZ reference code found).
- Community consensus on mip density rests on forum threads fetched through search summaries and one article (Earlevel); I did not read the KVR threads in full.

## 9. Sources

Shallow, read-only clones were made at the pinned commits below:

| Repo | Pinned commit | Licence (file read) |
|---|---|---|
| [pichenettes/eurorack](https://github.com/pichenettes/eurorack) | `f4cfa7697095a28d292bff758beb51deb49b5a86` | `README.md`: STM32 code MIT; file headers MIT |
| [pichenettes/stmlib](https://github.com/pichenettes/stmlib) (submodule pin) | `e3bd7c9cc00e4364166f9905c0509b6ffd0535ec` | file headers MIT |
| [surge-synthesizer/surge](https://github.com/surge-synthesizer/surge) | `cd2962fefa93194be81684a3a281aeef0b29a390` | `LICENSE` and file headers GPL-3.0-or-later |
| [surge-synthesizer/sst-basic-blocks](https://github.com/surge-synthesizer/sst-basic-blocks) | `50cedabd79b863e530e1906da2826946f1039c15` | `LICENSE.md` GPL-3.0; `PinkNoise.h` and `EllipticBlepOscillators.h` marked as usable outside GPL; `libs/elliptic-blep` MIT |
| [surge-synthesizer/sst-waveshapers](https://github.com/surge-synthesizer/sst-waveshapers) | `dd12f31a5a9016c9895e52d1a00eee0e1eebe6ce` | cloned for the reject list only; licence not inspected |
| [mtytel/vital](https://github.com/mtytel/vital) | `636ca0ef517a4db087a6a08a6a8a5e704e21f836` | `LICENSE` GPL-3.0, headers GPL-3.0-or-later; README excludes the free-version presets |
| [electro-smith/DaisySP](https://github.com/electro-smith/DaisySP) | `2c72eaf9eac5fc0dca1919d65d606da907832618` | `LICENSE` MIT; file headers MIT-style |
| [thestk/stk](https://github.com/thestk/stk) | `6aacd357d76250bb7da2b1ddf675651828784bbc` | `LICENSE` MIT-style |
| [KristofferKarlAxelEkstrand/AKWF-FREE](https://github.com/KristofferKarlAxelEkstrand/AKWF-FREE) (sparse: licence and README only) | `8de90bf94376670947369e69de0af6b9fbd19286` | `LICENSE.md` CC0 1.0 |

Web pages used:

- [Earlevel, A wavetable oscillator, part 3](https://www.earlevel.com/main/2012/05/09/a-wavetable-oscillator%E2%80%94part-3/) (2048-sample tables, one band-limited table per octave).
- [KVR: Wavetable oscillator implementation](https://www.kvraudio.com/forum/viewtopic.php?p=7834404) (search summary only).
- [Adventure Kid Waveforms page](https://www.adventurekid.se/akrt/waveforms/adventure-kid-waveforms/) (CC0 statement).
- [Surge XT FAQ](https://surge-synth-team.org/surge-xt/faq/) (no statement on bundled wavetable licences).
