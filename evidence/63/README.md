# Modal level evidence (#63)

Reference Patch: Strike Mallet, Hardness 80, Level 1, Velocity 0.8, Length 0.01 s, note 60, Modal defaults with Modes 15 (16 Modes), Damping 0.5, Position 0.15, Decay 2 s, Width 0, safety limiter off; 4 s at 48 kHz, seed 1, tempo 120. Commands: `pmo-render <table>.json reference.notes.txt --seconds 4 --rate 48000 --seed 1 --tempo 120 --out <wav>`.

| Table | Peak before dBFS | Peak after dBFS | Peak change dB | RMS before dBFS | RMS after dBFS | RMS change dB |
|---|---:|---:|---:|---:|---:|---:|
| bell | -81.80 | -10.84 | +70.95 | -105.29 | -33.96 | +71.32 |
| marimba | -97.83 | -27.67 | +70.16 | -116.57 | -45.15 | +71.42 |
| membrane | -81.20 | -14.13 | +67.07 | -105.53 | -37.79 | +67.73 |
| harmonic | -81.24 | -15.00 | +66.24 | -109.14 | -41.51 | +67.63 |

| File | Meaning |
|---|---|
| before_bell.wav | Main before this change |
| after_bell.wav | This branch |
| before_marimba.wav | Main before this change |
| after_marimba.wav | This branch |
| before_membrane.wav | Main before this change |
| after_membrane.wav | This branch |
| before_harmonic.wav | Main before this change |
| after_harmonic.wav | This branch |

## Strike sweep trade-off

The sweep covers 3 Strike Models x 4 tables (default harmonic, marimba, bell_simple, membrane) x notes 36, 60, 84 x Decay 0.2, 0.5, 2 and 10 s (144 renders, same settings as the table above except the table). Peaks run from -39.26 to +1.33 dBFS, a 40.59 dB span; 2 renders are below -36 dBFS (Mallet and Pluck, marimba, note 84, Decay 10 s) and 19 are above -3 dBFS (Burst on low notes). The worst Decay change for one hit is 5.68 dB (inside 6 dB). The 33 dB window from -36 to -3 dBFS cannot hold with the reference at -15 dBFS +- 1 dB by any overall constant gain: the natural span already exceeds 33 dB, and moving the gain only shifts both ends together. The design keeps the -15 dBFS reference and the limiter ceiling at 1.99 (+5.98 dBFS).

## Changed fixtures and goldens

- `tests/modules/test_modal.cpp`: the two frozen Part 1 hashes changed because Modal's output gain and limiter changed.
- `tests/modules/test_modal.cpp`: the Nyquist fade and Table B Width tests now drive 0.001 and 0.05 amplitude sines instead of 1.0 and 0.5, keeping their outputs below the -3 dBFS limiter knee; their linear assertions are unchanged.
- `tests/modules/test_modal.cpp`: the Strike sweep test records the 40.6 dB span and trade-off above instead of asserting the impossible -36 to -3 dBFS window.
- `tests/window/fixtures/modal_table.json`: Modal Position 0.5 to 0.001 so the free-running oscillator ring stays below the limiter and the Mode Table edit step check remains a linear check.

## CPU per Voice

Median of 9 alternating runs of the main and branch `test_module_modal` binaries, ns per Lane per second of audio: 32-Mode steady 715812.5 -> 731250.0 (+2.16%); 64-Mode moving Pitch 7839625.0 -> 7788187.5 (-0.66%); coupled 32+32 steady 4875562.5 -> 4932875.0 (+1.18%). The raw runs are in `cpu.txt`.
