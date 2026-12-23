# String (#35), parked for v2

String is a scalar, one-string Resonator. It is not built, registered, shipped or tested from `parked/`. The original branch is `t/35-string` at tag `string-v2-start` (commit `dce1a7e`).

## What works

- One string with `In` and bit-identical `Left`/`Right`; Fixed and Open ends; Pitch, Decay, Brightness, Position, Ends, Dispersion and Tension Glide.
- Tuning: within **0.04 cent** (worst 0.038) where loss is at most 0.5 dB per period and Brightness is 8 or more, across 48/96 kHz, Decay 0.5/2/20 s and MIDI 28–107 (`evidence/35/tuning.txt`). Dark or heavily damped low notes go to 8.5 cents, inside the 12-cent limit.
- T60: 2.003 s for Decay 2 s at 55–220 Hz (0.15%); across Dispersion and both Ends within 0.9% to 880 Hz and 2.6% at 1760 Hz; 0.5 s at 1760/3520 Hz within 0.14%/1.1% (`evidence/35/*.json`, `evidence/35/sanitizer.txt`).
- Tension Glide is capped at **95 cents** (`60·L`, then `60 + 35u/(u + 35/60)`); measured onset 37.25 ± 10 cents at 440 Hz, release ratio 0.17 (`evidence/35/sanitizer.txt`).
- Clean Tension Glide buzz: within 3 dB of the legacy Lagrange string over 72 cases; e.g. 440 Hz Fixed references are −40.3 to −40.7 dB above 2 kHz and −112 to −127 dB above 5 kHz (`tests/modules/test_string_quality.cpp`).
- **12,800 random 30 s renders** (the 12,000+ search) with **0 non-finite**; 2,000 random silent renders keep stored energy non-increasing; 240-setting stored-energy rise at most 5.75e-7 per block (`evidence/35/modulation_search.txt`, `sanitizer.txt`).
- CPU: 0.0685% of one core per Voice plain (685 µs per Lane-second); 0.085% at 1 Lane and 0.074% at 64 Lanes steady; 0.30–0.32% worst with every Parameter moving plus Dispersion/Glide (`evidence/35/bench.txt`, `bench_voices.txt`). Delay storage 32 KiB per Lane at 48 kHz, 64 KiB at 96 kHz, 128 KiB at 192 kHz.
- Full Release suite 145/145, conformance, scaling, ASan+UBSan clean; mutations 48/49 killed (one survivor is a 2^-20 rounding margin below float output) (`evidence/35/`). WAV and PNG renders are omitted here; the text tables and JSON measurements are kept in `evidence/35/` and `evidence/51/`.

## What failed the last audit

Smooth Pitch or Position movement makes ticks. The energy account in `src/passive_delay.h` lines 86–90 cuts single samples, to as little as **0.003** of their value: **121 cuts in 1.1 s** at 110 Hz with ±1 semitone vibrato.

Worst peak above 4 kHz relative to RMS in 50 ms windows, note 40, Decay 8, Position 0.2, LFO ±0.5 semitone at 5.5 Hz:

| Brightness | Worst peak above 4 kHz | Still string |
|---|---:|---:|
| 8 | −58 dB | −94 dB |
| 30 | −43 dB | −94 dB |
| 100 | −36 dB | −94 dB |

`b3b3ea2` had −72 dB in a similar rig where this one has −40 dB, but it gained energy under audio-rate modulation and glided 140 cents. Removing the cap clears the ticks but lets stored energy rise by about **4e-6** and fails four tests; a decaying cap still ticks.

## What was tried

Energy-bounded loop (`PassiveDelay` slew, power-corrected moving read, sample energy account with cap), 6-point reads, Dispersion all-pass and Tension Glide, 5 ms/20 ms/1 ms step smoothing, loss energy bank, per-Parameter and block-size tests, reset/Lanes/absurd-input tests, tuning tables, conformance, scaling, sanitizers and mutation testing. Also removed Buzz (ticket #62) and deferred the Buzz bridge (sitar, tanpura), Strings 1 to 12, and bowing.

## Next step

Replace the hard per-sample cut in `passive_delay.h` lines 86–90. Two untried routes: spread the correction over many samples, or allow a tiny bounded energy rise that the loop's losses always exceed. Re-measure the >4 kHz tick metric (above) and the stored-energy tests, then re-audit.

## Put it back

From the repository root:

```sh
git apply --check parked/string/integration.patch
git apply parked/string/integration.patch
mkdir -p modules/string
cp -R parked/string/src/. modules/string/
cp -R parked/string/tests/modules/. tests/modules/
cp parked/string/tests/support/parallel.h tests/support/parallel.h
cp parked/string/docs/string.md docs/modules/string.md
cmake -S . -B build/oc -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/oc
ctest --test-dir build/oc --output-on-failure
```

`integration.patch` is `git diff main...t/35-string` for `THIRD_PARTY.md`, `docs/modules.md`, `modules/CMakeLists.txt`, `scripts/licence-notices.json`, `shell/ui/patchbay/palette_groups.cpp`, `tests/CMakeLists.txt` and `tests/modules/test_parameter_settle.cpp`.
