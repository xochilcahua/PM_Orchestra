# Modal Part 1 evidence

`t15_evidence_modal` renders Strike-like four-sample impulses into seven formula variants and all 14 shipped tables, plus Position, Stretch and Damping sweeps. `pmo-analyze` writes matching peak-frequency/T60 JSON and spectrogram PNG files. `ctest.txt` is the focused CTest log for the Mode Table and Modal; `bench.txt` records the two Release CPU budgets.

T60 is measured when `T60 ≥ 20 ms` and `T60·f ≥ 3`; below three cycles per T60 the test compares SVF coefficients to the exact formulas within 1e-6 relative. Position nulls are checked on Modes 2 and 6 of a six-Mode `series` table. `docs/modules/modal.md` records the contracts and the analyser Track frame boundary.
