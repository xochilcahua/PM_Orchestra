# T1 evidence

Owner decision applied: the light theme is the main one. Light is checked at 800x500 and 1344x756, 1x and 2x; dark colours are loaded and checked by the token/theme tests, and one dark 800x500 1x sample screenshot is kept.

- `contrast.md`: WCAG 2.x report for default light/dark pairs and the 12 prototype custom accents, written by `tad_theme`.
- `specimen_light_800x500_1x.png`, `specimen_light_800x500_2x.png`, `specimen_light_1344x756_1x.png`, `specimen_light_1344x756_2x.png`: specimen goldens (also in `tests/ui/T1/golden/`).
- `specimen_dark_800x500_1x.png`: dark sample golden.
- `specimen_scale_075.png`, `specimen_scale_100.png`, `specimen_scale_150.png`, `specimen_scale_200.png`: scale 75-200% evidence.
- `specimen_custom_accent_light.png`, `specimen_2x_light.png`: custom accent and 2x crispness evidence.
- `api.md`: T1 API, token, specimen layout/colour and build-registration contract.
- `ctest.txt`, `asan.txt`, `clap-validator-macos.txt`, `linux-ci.txt`: gate logs.

Fonts are unmodified IBM Plex release v6.4.0 files, pinned with SHA-256 hashes in `THIRD_PARTY.md` and checked by `tad_theme`. Icon atlas data and glyph paths are exported from `build/prototype/app/icons.js` and `app/modules.js` (first-party design data) into SPDX-tagged `shell/ui/tad/icons.cpp` and `glyph.cpp`.
