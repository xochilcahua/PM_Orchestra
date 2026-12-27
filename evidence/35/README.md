# String Part 1 evidence

`string_<pitch>_b<brightness>.wav` contains a Fixed-end impulse pluck. `string_open_<pitch>_b10.wav` contains the corresponding Open-end pluck. `string_position_sweep.wav` moves Position linearly from 0.02 to 0.5 over two seconds. Each WAV has a same-named JSON measurement and a small spectrogram PNG.

`tuning.txt` records sample rate, MIDI note, target frequency, Decay, Brightness, loss per period in dB, measured frequency and error in cents. `bench.txt` records Release CPU per Lane and delay bytes per Lane at 48, 96 and 192 kHz. `ctest.txt` records the Release acceptance run. `conformance.txt` and `scaling.txt` record registry-wide checks. `sanitizer.txt` and `sanitizer_conformance.txt` record the ASan+UBSan -O1 results.

`modulation_search.txt` is the full run of `t35_search_string 2000 30 35`: one impulse, then silence, under random movement of the Parameters, followed by a local search around the worst cases. `bench_voices.txt` gives CPU per Voice at 1, 16 and 64 Lanes. `mutations.txt` lists the hand-made mutations of `modules/string` and the first test that killed each. `ctest.txt` is the full Release suite.
