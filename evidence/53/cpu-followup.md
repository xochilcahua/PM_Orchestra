# Gallery CPU split and sounding-Module checks

## Reed at 16 Voices

Removing/bypassing one Module at a time from `gallery/reed/patch.json` at 16 Voices (median of five, Release, 48 kHz, block 16):

| Component | Cost (% of one core) | Share |
|---|---:|---:|
| Blown with moving Pitch (Reed) | 14.21 | 81.6% |
| Reverb (Vast, once per Patch) | 1.75 | 10.0% |
| LFO | 0.66 | 3.8% |
| Envelope | 0.64 | 3.7% |
| Voice Mix | 0.15 | 0.9% |
| Note In/Audio Out/engine remainder | 0.01 | 0.1% |
| Total | 17.41 | 100% |

The full patch with reverb removed is 15.67%; removing the LFO as well drops it to 2.30%; removing Envelope next lowers it to 1.66%; bypassing Voice Mix lowers it to 1.51%. Isolated minimal patches give Blown steady 1.48%, LFO level path 2.14%, LFO->Pitch 16.08%.

## Wavetable at 16 Voices

| Component | Cost (% of one core) | Share |
|---|---:|---:|
| Wavetable with moving Frame | 15.69 | 87.4% |
| Reverb (Vast, once per Patch) | 1.47 | 8.2% |
| Filter | ~0.4 | ~2% |
| Chorus | 0.29 | 1.6% |
| Total | 17.96 | 100% |

Minimal patches give Wavetable steady (Warp on, fixed Frame) 14.55%, moving Frame 16.01% (including LFO), what remains is the note/boundary floor 0.24%; Wavetable plus Reverb already accounts for 95.6% of the full patch. The old scaling benchmark selected `all_whole_max,warp_model=1` with Coarse 127, which makes `inc_base` rise above 0.06 and disables the 16x Warp path; at Unison 1 Warp on costs 0.910% per Voice against 0.165% at Warp Off, while Frame motion itself adds only 0.002%.

## Silent versus gallery-sounding cost (ModuleRig, 16 Lanes, % of one core per Voice)

| Module | Silent input | Gallery-sounding input | Budget |
|---|---:|---:|---:|
| Blown Reed / Jet / Lip | 0.039 / 0.045 / 0.036 | 1.012 / 0.964 / 0.926 (audio-rate Pitch) | 0.5% |
| Wavetable (Warp off / Warp on) | 0.165 (Warp off) | 0.912 (Unison 1, Squeeze, Warp Amount 0.55) | 0.5% |
| Modal (Pluck 20 Modes) | 0.054 (steady) / 0.260 (moving Pitch) | 0.058 / 0.260 | 1% (32 steady) / 3% (64 moving) |
| Particles (shaker setting) | 0.042 / 0.043 moving Density | 0.043 / 0.042 moving Density | 0.5% |
| Strike (Pluck, gate every 50 ms) | 0.018 | 0.019 | 0.5% |

No Module has a runtime early exit for silent input: silent and sounding costs match except where Parameters move. Modal's 32-Mode steady test is 0.072% and 64-Mode audio-rate Pitch is 0.765% (both pass); its all-Parameters-moving stress is 1.464% in `cpu.md` and is not the steady-Pitch spec budget. Delay and Reverb also have no silent early exit and remain within their once-per-Patch budgets.

## Misses and cheapest bit-identical fixes

- **Blown** breaks 0.5% for all three Models when Pitch moves at audio rate: `compute_coeffs` runs every frame and contains three 24-step Newton `sqrt` loops (one direct, two inside `atan_ratio`), two custom `sincos` calls and the atan polynomials. The cheapest bit-identical fix is to stop the Newton `sqrt` loop when the double iterate is bitwise unchanged (fixed point reached in 3-21 steps, mean ~6, identical bits to 24 steps) and cache the Tension-only terms (`s_`, `pM_`, `out_scale_`).
- **Wavetable** breaks 0.5% (and the 0.45% added-slope target) when Warp is active at Unison 1: the 16x smoothed Warp path runs 16 sub-samples and four half-band stages per output per Voice, and Unison 1 uses only one of the four f4 slots. The cheapest bit-identical fix is to process four Lanes together through the same per-lane f4 arithmetic (or extend the existing vector Warp path to Unison 1); the golden Unison/Warp hashes stay unchanged.

The strengthened checks are committed failing: `test_module_blown` reports Reed 0.952%, Jet 0.887%, Lip 0.894% against 0.5%; `test_module_wavetable` scaling reports 1.667% added per Voice against 0.45%. Modules were not changed.
