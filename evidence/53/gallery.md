# Gallery measurements

All Patches render 4 s, 48 kHz stereo with `pmo-render patch.json notes.txt --seconds 4 --rate 48000 --tempo 120` and the Patch's own Polyphony 16 and Safety Limiter off. `RMS` is measured over the note span (note-on to last note-off). Sustained Patches sit at **-22.00 dBFS**; struck Patches are lower where the chord limit requires it. `Peak` is the peak of the same 4 s render. `CPU 8` is the median of three `pmo-render --bench` runs with Polyphony 8 and eight simultaneous Voices (one instance for Audio In), on an Apple M4 Pro Release build; the heaviest is flute at 10.30 % of one core.

| Patch | Note | RMS (dBFS) | Peak (dBFS) | CPU 8 (%) | f0 vs note (cents) | Decay / tail | Centroid (Hz) |
|---|---|---|---|---|---|---|---|
| additive_organ | C4 (60) | -22.00 | -11.77 | 2.54 | +0.28 | sustained (release 0.15 s) | 421.2 |
| bell | C4 (60) | -30.20 | -12.73 | 1.93 | -0.00 | T60 3.40 s prime; inharmonic partials 3.48/2.63/2.19/1.79/1.46 s | 269.6 |
| brass | C4 (60) | -22.00 | -10.54 | 9.77 | -4.11 | sustained (release 0.25 s) | 544.8 |
| drum_kit | percussion | -26.70 | -11.41 | 3.18 | n/a | hit ~0.22 s; kick mode 0.30 s | 661.0 |
| effects_on_audio_in | input A3 (220 Hz) | -22.00 | -6.86 | 1.94 | +3.09 (left; right stereo chorus null) | input ~3.4 s + delay/reverb tail | 437.5 |
| expressive_lead | C4 (60) | -22.00 | -10.05 | 2.92 | 0.00 dry (wet chorus null) | sustained (release 0.35 s) | 361.1 |
| flute | C5 (72) | -22.00 | -17.69 | 10.30 | -2.62 | sustained (release 0.30 s) | 661.3 |
| fm_keys | C4 (60) | -22.00 | -13.41 | 5.45 | +0.16 | sustained (release 0.40 s) | 418.6 |
| mallet | C4 (60) | -30.00 | -14.44 | 1.80 | -0.00 | T60 3.60 s; bar fixed mode 0.16 s | 261.7 |
| plucked | A3 (57) | -29.89 | -13.55 | 3.71 | +0.09 | T60 4.00 s; harmonic 2 T60 2.83 s | 224.3 |
| reed | C4 (60) | -22.00 | -15.32 | 10.16 | -2.04 | sustained (release 0.25 s) | 469.3 |
| shaker | noise | -22.00 | -5.32 | 2.09 | n/a | roll (release 0.25 s, particle 0.20 s) | 5117.9 |
| subtractive_pad | C3 (48) | -22.00 | -10.48 | 4.88 | n/a (detuned unison) | sustained (release 1.00 s) | 220.1 |
| wavetable | C4 (60) | -22.00 | -12.87 | 9.75 | -0.98 | sustained (release 0.50 s) | 480.9 |

## What makes each sound like its name

- **plucked:** Modal string table excited by Strike Pluck; harmonic series at A3 with 220.011 Hz (+0.09 cents), T60 4.00 s and faster second harmonic (2.83 s).
- **mallet:** Marimba Mode Table and Strike Mallet; 261.625 Hz fundamental (T60 3.60 s), inharmonic bar partial at 1043.9 Hz (ratio 3.99, 1.39 s) and fixed 2443 Hz mode (0.16 s).
- **bell:** Inharmonic Modal table: 261.6, 309.5, 721.0, 1111.9, 1734.6, 2454.0 and 3322.6 Hz (ratios 1, 1.18, 2.76, 4.25, 6.63, 9.38, 12.70) with T60s 3.40, 3.48, 2.63, 2.19, 1.79, 1.46 and ~1 s.
- **shaker:** Particles collision bursts through a high-pass filter and small room; no f0, centroid 5117.9 Hz, broadband noise.
- **reed:** Blown Reed; 261.317 Hz (-2.04 cents), strong even harmonic at 522.7 Hz, breath envelope and vibrato.
- **flute:** Blown Jet with breath noise; 522.460 Hz (-2.62 cents), 2nd harmonic 1044.8 Hz is 33.8 dB below the 522.5 Hz fundamental and the 3rd harmonic is 13.9 dB below; high-frequency breath noise raises the centroid to 661 Hz.
- **brass:** Blown Lip; 261.005 Hz (-4.11 cents) with rich upper partials and pressure-opened brightness.
- **subtractive_pad:** Two detuned Analog Osc voices through a resonant low-pass with slow filter LFO, Chorus and Vast reverb.
- **wavetable:** Factory `sine_to_saw` table morphed by a Frame LFO and Bend warp; 261.477 Hz (-0.98 cents) with moving harmonics.
- **fm_keys:** Carrier and two modulating Operators with feedback and LFO vibrato; 261.650 Hz (+0.16 cents), FM sidebands at 786, 1047 and 1310 Hz.
- **additive_organ:** Additive Organ drawbar spectrum with light vibrato and stereo chorus; 261.668 Hz (+0.28 cents).
- **drum_kit:** Modal membrane kick plus Particles noise, mixed and sent to a small room; no f0, centroid 661 Hz.
- **effects_on_audio_in:** Input 220 Hz harmonic tone through Drive, swept resonant low-pass, Ensemble chorus, ping-pong Delay and Vast Reverb; left channel 220.393 Hz (+3.09 cents), right f0 null under stereo chorus/delay.
- **expressive_lead:** Analog oscillator through a resonant low-pass and envelope; Mod Wheel raises centroid 327.8 to 384.9 Hz and adds vibrato, Expression lowers RMS from -16.1 to -28.1 dBFS from 127 to 32, Pitch Bend moves pitch +-1 semitone and normalized centroid 1.25 -> 1.39 (up) / 1.13 (down). Details are in `evidence/53/behaviour.md` and `evidence/53/expressive.md`.

The old Strike-into-Modal quietness finding is resolved by main's new Modal level rules: `evidence/53/repro/strike_modal.json` now peaks at 0.356 (-8.98 dBFS) with Strike Level 2.

## Chord and limiter rule

`test_gallery` now renders a four-note C3-G3-C4-E4 chord at velocity 100 and 120 and a single C4 at velocity 120 for every Patch with Note In, with the Safety Limiter off. All Patches pass: every velocity-100 chord peaks at or below -1 dBFS and every velocity-120 chord at or below +1 dBFS; the single velocity-120 note stays below -1 dBFS. With the limiter on, the velocity-120 chord peaks are all at or below -2.52 dBFS; the worst gain reduction is **1.95 dB peak** (mallet) and **0.76 dB RMS** (drum_kit). Full per-Patch on/off renders are in `evidence/53/limiter.md`.

Only Audio Out gain changed from the previous level set; Drive and Compressor stages were untouched, so lowering did not change their character.

## Faults found in the repeat/chord/velocity/release checks

- **Struck Patches are much lower in RMS than sustained ones.** Bell (-30.20), mallet (-30.00), plucked (-29.89) and drum_kit (-26.70 dBFS) sit below the sustained -22.00 dBFS because their four-note chord peaks must stay under the rule; the user's rule allows struck Patches to be lower, but they will sound quieter in a mixed Patch.
- **Plucked release rings on.** Note-off does not damp the Modal plucked string; the tail at 3.75-4.0 s is still -78.1 dBFS (no click, no stuck Voice; Max Tail is 4 s).
- **Minor modulation-driven repeated-note level variation.** Repeating one note gives 1.71 dB spread on subtractive_pad and 1.06 dB on fm_keys; all other Patches are within 0.69 dB. No dropped notes, clicks or Voice Guard events.
- No NaN, Inf, denormal or Voice Guard events; release step ratios are 0.72-1.21 (no click); whole-file DC means are at or below -54.9 dBFS (highest fm_keys, then effects -66.3); tuning is within +/-4.2 cents where measurable.
