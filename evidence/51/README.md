# String Part 4 evidence

`string_dispersion_<amount>.wav` sweeps the dispersion all-pass from 0 to 1 at 220 Hz. `string_tension_glide_<amount>.wav` compares Tension Glide 0, 0.5 and 1 with a full-scale pluck. Every WAV has a same-named JSON measurement and a small spectrogram PNG; every JSON also carries `alias_db` measured on a zero-padded middle segment. `bench.txt` records one string with Dispersion and Tension Glide on and Open Ends; `ctest.txt`, `conformance.txt`, `scaling.txt`, `sanitizer.txt` and `sanitizer_conformance.txt` record the final checks.

`f0_cents` of the Tension Glide files fits one frequency to a tone that glides, so it depends on where the fit settles: at Tension Glide 1 the Pitch starts 19 cents sharp and is 0.2 cents sharp after 0.8 s. `alias_db` reads inharmonic Modes as alias, so it says nothing about the Dispersion files.
