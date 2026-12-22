# pmo-analyze

Measures rendered audio so later tickets can prove their sound with numbers. `pmo_analyze` is a static
library (`<pmo/analyze/wav.h>`, `<pmo/analyze/measure.h>`); `pmo-analyze` is the CLI wrapping it
(built to `<build>/tools/pmo-analyze`).

```
pmo-analyze in.wav [--json out.json] [--spectrogram out.png] [--width N] [--height N]
                   [--min-level-db X] [--max-peaks N] [--silence-db X]
                   [--f0 Hz] [--t60-range FROM,TO]
```

Without `--json` the JSON goes to standard output. Exit status is non-zero on a missing or unreadable file,
bad options or a write failure. WAV input: 16/24-bit PCM and 32-bit float, any channel count. Output is
deterministic: the same input gives byte-identical JSON and PNG. Levels are dB relative to full scale 1.0.

## JSON keys

A value that cannot be measured reliably is `null` (NaN in the library), never a guess.

- `sample_rate`: sample rate in Hz.
- `num_channels`, `num_frames`: channel count and frames per channel.
- `channels`: one object per channel, with
  - `index`: channel number from 0.
  - `rms`, `peak`: RMS and absolute peak of the finite samples.
  - `dc_mean`: mean of the finite samples.
  - `nan_count`, `pos_inf_count`, `neg_inf_count`, `denormal_count`: counts of NaN, +Inf, -Inf and subnormal samples.
  - `first_nan`, `first_pos_inf`, `first_neg_inf`, `first_denormal`: sample index of the first of each, or `null`.
  - `silent`: true if no sample exceeds the silence threshold (default -90 dBFS, `--silence-db`).
  - `onset_sample`: index of the first sample above the threshold, `null` if silent.
  - `f0_hz`: fundamental frequency, or the value given with `--f0 <Hz>`. `null` if silent or none found.
  - `alias_db`: alias level in dB (see below).
  - `peaks`: spectral peaks sorted by ascending frequency, each with
    - `freq_hz`: frequency in Hz.
    - `level_db`: level of the steady sine that has the same energy from the onset to the end of the file. A steady
      sine of amplitude A reads 20 log10 A; a partial that dies quickly reads far lower than it started.
    - `onset_db`: level where the partial starts, traced back along its own decay, on the same scale.
    - `t60_s`: seconds for the partial to decay 60 dB.

`--min-level-db` (default -80) and `--max-peaks` (default 64) go by `onset_db`, or by the loudest reading of the
line when that is `null`. A low note can have more than 64 harmonics: raise `--max-peaks` to see the weak ones.

## What the readings mean, and when they are null

The tool expects one sound per file and measures it from its onset. Input with any NaN or Inf gives no peaks and
`null` for `f0_hz` and `alias_db`.

- **Peaks.** Two partials need a distance of about 5 / (time both sound) Hz to be told apart well; equal steady
  sines 1 Hz apart need 10 s. Closer than that, frequencies are only good to a fraction of the distance, and the levels
  and T60 are normally `null`. A partial that dies within 5 / (distance to a louder neighbour) seconds may not be
  listed. Lines less than 16.5 dB above the local noise, or 100 dB below the loudest, are not listed. Vibrato and
  tremolo show as sidebands, which is what they are.
- **`onset_db`** is `null` when the partial neither decays in a straight line nor holds its level at its loudest, or when a close partial within the resolution distorts its level or decay.
- **`t60_s`** is `null` when the level falls by less than 1 dB over the file, is not one straight line (dB against
  time) over the fit range, beats with something too close to separate, or when too little of it is above the noise.
  `--t60-range <from dB>,<to dB>` sets the fit range below the partial's loudest point (default `0,-50`), so
  `0,-15` and then `-60,-80` read the two stages of a two-stage decay. Use a range such as `-3,-50` for a
  tone that holds before its release.
- **`f0_hz`** is `null` when no harmonic series explains most of the sound (noise, chords, detuned pairs, many
  inharmonic sounds, very stiff strings) and when the pitch moves by more than about 5 cents rms. A detuned pair closer
  than the resolution is also `null`: one merged line does not track a coherent single partial. It needs no
  fundamental. For a stiff string it is the frequency of the first partial. Two or more notes whose partials all fit
  one series (an octave, a fifth) read as that series.
- **`alias_db`** is the energy outside the bands around the multiples k of f0, relative to the total. A band is
  ±min(1% of k·f0, 5% of f0), or the analysis window's main lobe if that is wider. It is `null` when the main lobe is
  wider than 5% of f0, i.e. below about 130 / f0 seconds of sound (2.4 s at 55 Hz), and when the sound falls by more
  than about 19 dB in that time. On a decaying sound it describes the middle of the window, so an alias tone
  that dies faster than the note reads too low. Use a steady tone to prove an alias level. Everything off the
  harmonics counts: noise, inharmonic partials, sidebands.

## Methods

- **Peaks.** Kaiser windows (beta 14) from the onset, from the whole sound down to 10 ms in steps of √2. Long windows
  separate close partials, short ones show fast ones. A line must stand clear of the local median on both sides, and
  the dip that separates it from a stronger neighbour must be deeper than noise makes. Frequency comes from the window that
  measures it best (log-parabolic interpolation).
- **Levels and T60.** Each partial is shifted to 0 Hz and followed in frames just long enough to keep its neighbours
  out, with the noise power taken off. T60 is -60 / slope of a weighted least-squares line of dB against time.
- **f0.** The strong lines and their subharmonics (down to 20 Hz) compete by the share of the sound they explain, less
  for gaps and for series that only start at a high harmonic. The winner is refined on all its harmonics, then
  its strongest harmonic is followed through time to check that the pitch holds still.
- **Alias level.** One Kaiser window (beta 20), DC removed, as long as the sound allows.
- **Spectrogram.** Hann STFT (4096 points, 8192 above 64 kHz), log-frequency rows from 20 Hz to Nyquist, colour scale
  -100 to 0 dBFS, tick marks at 100 Hz, 1 kHz, 10 kHz. PNG written with stb_image_write.

Vendored: pocketfft (BSD-3-Clause) and stb_image_write (MIT or public domain), see `THIRD_PARTY.md`.
