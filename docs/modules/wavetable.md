# Wavetable

Pitch Inlet adds semitones to Coarse and Fine. FM Inlet is linear through zero: the increment is multiplied by `1 + FM`. PM Inlet adds cycles to the read phase. A connected Phase Inlet replaces the internal phase as the read phase, plus any per-Unison-voice offset from the main voice. At Voice start, Unison copies 2 to 7 draw independent start phases from `io.rng()` while copy 1 keeps phase zero; the same seed gives bit-identical output. Reset is a rising gate edge to phase zero. The Phase Outlet is the main voice phase before PM, Phase Inlet and Warp.

Clean reads Mip Levels with the Plaits Hermite formula and crossfades two safe levels continuously across octave boundaries. The level for a slope `d` comes from `log2(d) + 11`: the first safe level is pure for the first half of its octave and crossfades to the next level over the second half. Level selection uses a peak-hold of the read-phase slope, because FM and Warp sidebands of harmonic k reach about k times the peak instantaneous frequency, not the trough frequency. A new peak is held for 2 ms and then released with a 0.25 ms time constant; the hold refreshes while the slope stays within 5% of the peak. This keeps the level steady within an audio cycle, so it does not modulate the waveform, and returns brightness within 5 ms after a fast sweep down. The per-sample selection function `mip_selection` itself follows the slope sample by sample. Level sizes are 2048 for levels 0-4, then 1024, 512, 256, 128, 64, 32: every level has at least 32 samples per cycle of its top harmonic. The Catmull-Rom Hermite read of a sine at 32 samples per cycle has images at N±1 of -85.6 and -83.1 dB relative to the fundamental, and -102 dB at 64 samples per cycle. Raw reads level 0 with linear interpolation and no Mip Levels.

Unison voices are processed four at a time in `pmo::f4` groups; the double-precision phase step remains per voice and the output sums voices in order, so golden renders stay bit-identical to the previous scalar path. `mip_selection4` reproduces the level contract of `mip_selection` with an exponent-based log2 approximation whose selection mix error is below 4e-5, keeping the scalar function as the documented reference. Per-sample floors use hardware round instructions instead of libm calls, `sin_two_pi_unit` matches `math::sin(2*pi*r)` bit for bit for every float `r` in [0,1), and the hot helpers are forced inline on GCC so x86 builds get the same vectorised code as Clang.

On x86_64 with runtime AVX2 support, the steady Unison 7 Squeeze path processes eight Unison voices in one AVX2 vector for the double-precision phase steps, Squeeze sine and Hermite reads, and keeps the four half-band stages and lowpass in voice-major vectors. It batches up to 16 samples across each half-band level while holding all filter state in `Squeeze7AvxState`, so a shorter block produces bit-identical audio; MIP level 0 and the last level have padding so Hermite reads need no gather, and the block phase offsets and sine range reduction are shared across the 16 oversampled substeps without changing rounding order. The AVX2 path falls back to the `f4` path when the runtime check fails or when Pitch, FM, PM, Phase, Reset, Raw, non-steady Parameters, frame blending or a path fade is present; state is copied between the two layouts on a path change, so golden hashes and sound stay identical. Other x86 builds use the `f4` SSE path.

Warp Amount 0 is the identity for every Warp Model. Bend is Vital's bend curve at full strength mixed by the amount. Squeeze is `p - a*sin(2*pi*p)/(2*pi)` with `a` at most 0.5 in effect through the amount, derivative between 0.5 and 1.5 at Amount 1. Quantize steps the phase in eighths. Sync repeats the first third of the Frame three times. Pulse Width reads only the first `1 - Amount/2` of the Frame. Unison voices are scaled by `1/sqrt(count)` so long-term RMS matches one voice. In Clean, the phase steps of Quantize and Sync and the Bend derivative jump at the cycle boundary are smoothed over a transition whose half-width is proportional to the sample increment, capped at 3%, 3.5% and 2% of a cycle for Bend, Quantize and Sync; that makes the warped wave continuous enough to keep aliases below -40 dB at 1 kHz. When Clean is at a Warp Model above None with Warp Amount above 0, the base sample increment before FM chooses the path: below 0.06 cycles per sample (about 2.9 kHz at 48 kHz) it reads level 0 at 16 times the sample rate and decimates through four half-band stages and an eighth-order 20 kHz lowpass, with the Unison sum limited to ±1.5 per Unison copy (so N copies stay within ±1.5 N) before the `1/sqrt(count)` gain, so the full source brightness stays within 1 dB of the band-limited hard warp below 12 kHz at 110 and 440 Hz; above 0.06 cycles per sample it reads the Mip path with the current Warp phase and slope-selected level, so the 16x path is not latched once the note rises past it. A path change renders both paths for 256 frames and crossfades linearly from the old output to the new one; the old path uses the Warp Amount from before the switch, and Warp filter state is kept with the voice so a switch is click-free. A gate Reset edge clears Warp filter state lazily on the next Warp render, leaving Mip-only voices without the clear cost; module reset clears filter state immediately. Raw uses the unsmoothed formulas.

Module data is JSON: `{"frames": [[...], ...]}` with equal-length Frames, `{"factory": "<name>"}` for a factory Wavetable, `{"pcm16": "<base64>", "frame_count": N, "frame_length": L}` for imported Frames, `{"wt_hex": "..."}`, or `{"wav_hex": "...", "frame_length": N}`. Factory Wavetables are stored by name, never as float Frames (ADR-0018); `load()` resolves `factory_tables()` and rejects an unknown name with `wavetable: unknown factory Wavetable "<name>"`.

The factory list has 37 tables: 30 adventure-kid categories and the 7 generated tables.

| Category | Factory name | Source folder in AKWF--Akai-MPC | Frames |
|---|---|---|---|
| classic | `akwf_perfectwaves` | `AKWF_bw_perfectwaves` | 4 |
| classic | `akwf_saw` | `AKWF_bw_saw` | 16 |
| classic | `akwf_sawbright` | `AKWF_bw_sawbright` | 10 |
| classic | `akwf_sawgap` | `AKWF_bw_sawgap` | 16 |
| classic | `akwf_sawrounded` | `AKWF_bw_sawrounded` | 16 |
| classic | `akwf_sin` | `AKWF_bw_sin` | 12 |
| classic | `akwf_squ` | `AKWF_bw_squ` | 16 |
| classic | `akwf_squrounded` | `AKWF_bw_squrounded` | 16 |
| classic | `akwf_tri` | `AKWF_bw_tri` | 16 |
| keys | `akwf_clavinet` | `AKWF_clavinet` | 16 |
| keys | `akwf_eorgan` | `AKWF_eorgan` | 16 |
| keys | `akwf_epiano` | `AKWF_epiano` | 16 |
| keys | `akwf_piano` | `AKWF_piano` | 16 |
| bass | `akwf_dbass` | `AKWF_dbass` | 16 |
| bass | `akwf_ebass` | `AKWF_ebass` | 16 |
| winds | `akwf_altosax` | `AKWF_altosax` | 16 |
| winds | `akwf_clarinett` | `AKWF_clarinett` | 16 |
| winds | `akwf_flute` | `AKWF_flute` | 16 |
| winds | `akwf_oboe` | `AKWF_oboe` | 13 |
| strings | `akwf_aguitar` | `AKWF_aguitar` | 16 |
| strings | `akwf_cello` | `AKWF_cello` | 16 |
| strings | `akwf_violin` | `AKWF_violin` | 14 |
| synth | `akwf_bitreduced` | `AKWF_bitreduced` | 16 |
| synth | `akwf_blended` | `AKWF_bw_blended` | 16 |
| synth | `akwf_distorted` | `AKWF_distorted` | 16 |
| synth | `akwf_fmsynth` | `AKWF_fmsynth` | 16 |
| synth | `akwf_oscchip` | `AKWF_oscchip` | 16 |
| synth | `akwf_vgame` | `AKWF_vgame` | 16 |
| textures | `akwf_birds` | `AKWF_birds` | 14 |
| textures | `akwf_theremin` | `AKWF_theremin` | 16 |
| generated | `sine_to_saw` | `generated_frames(kSineToSaw)` | 64 |
| generated | `sine_to_square` | `generated_frames(kSineToSquare)` | 64 |
| generated | `pwm` | `generated_frames(kPwm)` | 64 |
| generated | `harmonic_ladder` | `generated_frames(kHarmonicLadder)` | 64 |
| generated | `formants` | `generated_frames(kFormants)` | 64 |
| generated | `stepped_triangle` | `generated_frames(kSteppedTriangle)` | 16 |
| generated | `sync_sweep` | `generated_frames(kSyncSweep)` | 64 |

The Adventure Kid source is `https://github.com/KristofferKarlAxelEkstrand/AKWF-FREE` at pinned commit `8de90bf94376670947369e69de0af6b9fbd19286` (CC0 1.0, Kristoffer Ekstrand). The exact vendored files are under `third_party/akwf/<category>/<name>/` with the licence text and `VENDORED.txt`. Generated Wavetables are our own GPL-3.0-or-later output from `generated_frames()` in `modules/wavetable/wavetable.cpp`. The build-time tool `tools/wavetables/` (`pmo-build-wavetables`) reads the vendored AKWF folders, resamples each 600-sample Frame to 2048 with the Wavetable importer, scales each AKWF table to peak 0.8, quantizes to 16-bit PCM, includes the 7 generated Wavetables under their stable names, and writes `wavetable_factory.cpp` which CMake compiles into `pmo_modules_wavetable`.

Imported Wavetables are embedded as `{"pcm16": base64, "frame_count": N, "frame_length": L}` where `pcm16` is the base64 of little-endian signed 16-bit samples in Frame order. Quantization is `round(clamp(value, -1, 1) * 32768)` clamped to `-32768..32767` and decoding is `sample / 32768.0`, so an imported 16-bit sample round-trips bit for bit. Mip Levels are rebuilt at load and never stored. The picker's import field parses a `.wav` or Surge `.wt` with `parse_wav`/`parse_wt`, then stores `encode_pcm16()` output by value; `Wavetable::load` decodes `pcm16` via `make_wavetable`. A 256-Frame import adds about `256 * 2048 * 2 * 4/3` bytes (1.33 MiB) of base64 plus a small header to Patch JSON, at most 1.4 MiB.

Imported float `frames` and hex data remain accepted for regression compatibility. Imported Frames are resampled to 2048 samples by FFT band-limited interpolation for any length 2 to 16384; a `.wav` is cut into Frames of the `frame_length` data field (default 2048) because `load()` receives data and Setup, not Parameters, and a trailing partial Frame is dropped. `frame_length` must be a finite whole number from 2 to 16384; other numbers are rejected before conversion to int. A `clm ` chunk, when present, sets the Frame Length: its first little-endian uint32 is the length in samples. No real Serum-exported file was available to check that layout against; the test fixture is built to the documented form above.

`pmo-make-wavetables <dir>` writes generated `.wt` files: sine to saw, sine to square, PWM, harmonic ladders, formants, a stepped triangle and sync sweeps.
