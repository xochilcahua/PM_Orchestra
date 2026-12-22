# Modal Part 2 evidence

`t15_evidence_modal evidence/46 coupling` renders `coupled_bars.wav` (free bar A with free bar B at B Ratio 1.5), `bar_membrane.wav` (free bar A with membrane B at B Ratio 1.25) and `sweep_coupling.wav` (one 220 Hz Mode in each table with Coupling swept linearly from 0 to 1). `pmo-analyze` writes the matching JSON and spectrogram PNG files. `ctest.txt` is the focused `module.modal` log and `bench.txt` records the coupled 32+32 Mode Release CPU budget.

The empty-Table-B path is the Part 1 single-bank path; the tests freeze Part 1 output hashes for the harmonic and marimba tables. Coupled split, energy, one-sample solve, B Ratio, culling, Width, audio-rate stability and scalar-versus-`f4` checks live in `tests/modules/test_modal.cpp`. `docs/modules/modal.md` records the data schema and coupling contract.
