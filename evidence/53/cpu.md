# CPU report

Release build on the development Mac (Apple M4 Pro), 48 kHz, block 16. Timings ran alone; each row is the median of nine complete runs, with outliers repeated. The Module table now uses the corrected `module.scaling` benchmark: every continuous Parameter moves on every frame except held-still Parameters, `steady` is cleared for moving Lanes, and the more expensive data variant is measured, so Modules are timed while sounding rather than on their constant-Parameter cache. Nine moving runs plus one repeat replaced an outlier run (+11% total) for the medians. The gallery table remains nine `pmo-render --bench` runs per Patch with 16 simultaneous Voices, Polyphony 16 and block size 16; no gallery run was more than 15% from its Patch median. Raw medians are in `evidence/53/cpu.json`.

## Every Module against its spec budget

Totals are percent of one core for 1, 4, 16, 64 and 128 active Lanes. `Fixed` is the 1-Lane total minus `per_voice`, where `per_voice` is the slope from 16 to 128 Lanes and is the quantity the spec per-Voice budget limits (workflow "Quality, scaling, cost"). For once-per-Patch effects the budget applies to the single-instance cost (the 1-Voice total `one`), as their tests measure it. `Growth` is the 128-Lane per-Lane cost over the 16-Lane per-Lane cost. Where candidate settings tie within noise the benchmark picks a different most-expensive setting name across runs; values are the median of each run's most-expensive setting. `Note In` and `Voice Mix` are Engine I/O Modules with no assigned spec budget; Audio In and Audio Out are Engine I/O boundaries, not registered Module objects in `module.scaling`, and have no spec budget. String is parked under `parked/string` and is not built.

The corrected moving-Parameter measurements expose two misses: **Blown 1.016% per Voice against 0.5%** (it was 0.084% with constant Pitch; every frame now calls `compute_coeffs`), and **Wavetable 0.976% per Voice against 0.5% (and 0.45% scaling)** (it was 0.416% because the old worst-setting search disabled Warp; Warp on with Unison 1 costs 0.91% per Voice while Warp off costs 0.17%). Modal spec checks still pass at their stated conditions (32 Modes steady Pitch 0.072% against 1%, 64 Modes audio-rate Pitch 0.765% against 3%); its 1.464% row is the all-Parameters-moving stress, not the steady-Pitch budget. Analog Osc Unison 1 default passes 0.090% against 0.5%; its Unison 7 worst setting 0.572% is reported without a limit, as its ticket states. Noise holds `seed` still (the held-still exception) and passes 0.033% against 0.1%.

| Module | Spec budget | Most expensive setting | 1 | 4 | 16 | 64 | 128 | Fixed | Per added Voice | Growth | Budget check | Verdict |
|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| Additive | 0.5% per Voice | bumps=1 (+ tied picks) | 0.988 | 0.977 | 3.948 | 15.836 | 31.832 | 0.739 | 0.24879 | 1.001 | 0.24879% | PASS |
| Analog Filter | 0.5% per Voice | all_whole_max (+ tied picks) | 0.390 | 0.395 | 1.581 | 6.212 | 12.394 | 0.294 | 0.09690 | 0.996 | 0.09690% | PASS |
| Analog Osc | 0.5% per Voice (Unison 1) | all_whole_max,unison=6 | 1.417 | 2.172 | 8.982 | 36.410 | 72.710 | 0.856 | 0.56854 | 1.008 | 0.09000% | PASS |
| Blown | 0.5% per Voice | brightness=100 (+ tied picks) | 1.028 | 4.032 | 15.634 | 63.954 | 129.142 | 0.022 | 1.01571 | 1.006 | 1.01571% | MISS |
| Chorus | 2% once per Patch | all_whole_max,model=1 (+ tied picks) | 0.271 | 0.273 | 1.092 | 4.384 | 8.784 | 0.203 | 0.06871 | 1.008 | 0.271% | PASS |
| Compressor | 2% once per Patch | bands=1 (+ tied picks) | 0.708 | 0.703 | 2.840 | 11.304 | 22.746 | 0.530 | 0.17793 | 1.006 | 0.708% | PASS |
| Delay | 2% once per Patch | all_whole_max (+ tied picks) | 0.313 | 0.314 | 1.242 | 5.027 | 10.100 | 0.233 | 0.07890 | 1.010 | 0.313% | PASS |
| Drive | 0.5% per Voice | model=3 | 0.732 | 0.633 | 2.551 | 10.232 | 20.510 | 0.571 | 0.16051 | 1.011 | 0.16051% | PASS |
| Envelope | 0.1% per Voice | all_whole_max (+ tied picks) | 0.054 | 0.102 | 0.421 | 1.804 | 3.718 | 0.025 | 0.02944 | 1.098 | 0.02944% | PASS |
| EQ | 0.5% per Voice | all_whole_max (+ tied picks) | 0.542 | 0.532 | 2.141 | 8.678 | 17.402 | 0.408 | 0.13614 | 1.009 | 0.13614% | PASS |
| Filter | 0.5% per Voice | all_whole_max,slope=1 (+ tied picks) | 0.322 | 0.322 | 1.276 | 5.134 | 10.300 | 0.241 | 0.08049 | 1.007 | 0.08049% | PASS |
| Frequency Shifter | 0.5% per Voice | shift=5000 | 0.198 | 0.200 | 0.771 | 3.070 | 6.156 | 0.149 | 0.04824 | 0.994 | 0.04824% | PASS |
| LFO | 0.1% per Voice | all_whole_max,division=0 (+ tied picks) | 0.076 | 0.076 | 0.307 | 1.247 | 2.470 | 0.057 | 0.01933 | 1.012 | 0.01933% | PASS |
| Mixer | 0.1% per Voice | level1=6 (+ tied picks) | 0.150 | 0.150 | 0.598 | 2.408 | 4.862 | 0.112 | 0.03807 | 1.017 | 0.03807% | PASS |
| Modal | 1% per Voice (32 Modes steady Pitch); 3% (64 Modes moving Pitch) | coupling=10 (+ tied picks) | 1.490 | 5.755 | 23.286 | 93.260 | 187.272 | 0.029 | 1.46443 | 1.006 | 0.072 / 0.765 dedicated | PASS (spec conditions) |
| Noise | 0.1% per Voice | all_whole_max | 0.096 | 0.099 | 0.422 | 1.966 | 4.097 | 0.062 | 0.03281 | 1.224 | 0.03281% | PASS |
| Note In | no spec budget (I/O) | bend_to_pitch=0 | 0.013 | 0.017 | 0.069 | 0.272 | 0.539 | 0.009 | 0.00420 | 0.985 | — | N/A |
| Operator | 0.5% per Voice (1x) | all_whole_max,quality=2 (+ tied picks) | 0.476 | 0.490 | 1.942 | 7.707 | 15.520 | 0.357 | 0.12123 | 1.000 | 0.12123% | PASS |
| Particles | 0.5% per Voice | all_whole_max (+ tied picks) | 0.056 | 0.179 | 0.708 | 2.816 | 5.660 | 0.012 | 0.04421 | 1.002 | 0.04421% | PASS |
| Phaser | 0.5% per Voice | all_whole_max (+ tied picks) | 0.368 | 0.411 | 1.667 | 6.982 | 14.336 | 0.255 | 0.11305 | 1.070 | 0.11305% | PASS |
| Reverb | 3% once per Patch | all_whole_max,model=1 (+ tied picks) | 0.844 | 3.394 | 13.632 | 64.972 | 169.512 | -0.548 | 1.39179 | 1.554 | 0.844% | PASS |
| Strike | 0.5% per Voice | all_whole_max,model=2 (+ tied picks) | 0.076 | 0.232 | 0.925 | 3.755 | 7.564 | 0.016 | 0.05936 | 1.022 | 0.05936% | PASS |
| VCA | 0.1% per Voice | gain=1 | 0.002 | 0.002 | 0.008 | 0.040 | 0.074 | 0.001 | 0.00059 | 1.171 | 0.00059% | PASS |
| Voice Mix | no spec budget (I/O) | max_tail=60 | 0.015 | 0.033 | 0.142 | 0.546 | 1.096 | 0.007 | 0.00850 | 0.951 | — | N/A |
| Wavetable | 0.5% per Voice Clean Unison 1 (0.45% added slope) | warp_model=2 | 0.967 | 3.840 | 15.158 | 61.728 | 124.576 | -0.002 | 0.97554 | 1.009 | 0.97554% | MISS |

Misses: Blown 1.016% > 0.5%, Wavetable 0.976% > 0.5%

## Gallery at 16 Voices

Budget: the heaviest gallery Patch with 16 Voices stays under 25% of one core. `pmo-render --bench` measures the whole Patch per second of audio at 48 kHz, block 16, 4 s, Polyphony 16; scripted Patches play 16 simultaneous notes with Pressure 0.5, and `effects_on_audio_in` uses its stored input WAV and stored notes. Each cell is the median of nine runs; all verdicts PASS.

| Patch | 16-Voice CPU (% one core) | 9-run range | Verdict |
|---|---:|---:|---|
| reed | 20.41 | 20.18–20.59 | PASS |
| flute | 19.98 | 19.91–20.71 | PASS |
| brass | 19.26 | 18.93–19.52 | PASS |
| wavetable | 19.25 | 19.07–19.65 | PASS |
| fm_keys | 10.17 | 10.10–10.27 | PASS |
| subtractive_pad | 9.38 | 9.27–9.83 | PASS |
| plucked | 7.37 | 7.33–7.56 | PASS |
| drum_kit | 5.88 | 5.84–5.90 | PASS |
| expressive_lead | 5.09 | 5.05–5.21 | PASS |
| additive_organ | 4.31 | 4.29–4.36 | PASS |
| shaker | 3.84 | 3.79–3.91 | PASS |
| bell | 3.64 | 3.61–3.71 | PASS |
| mallet | 3.35 | 3.29–3.43 | PASS |
| effects_on_audio_in | 1.95 | 1.94–1.96 | PASS |

Heaviest gallery Patch: **reed at 20.41% of one core** (median of 9), budget 25%; PASS. Next are flute 19.98%, brass 19.26% and wavetable 19.25%.
