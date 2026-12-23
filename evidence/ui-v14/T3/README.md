# T3 evidence: app chrome

Implementation: `shell/ui/chrome/{app,topbar,alert,switcher,inspector_shell}.{h,cpp}`, switch-over wiring in `shell/gui/plugin_gui.cpp`, CMake option `PMO_UI_V14_CHROME` (default OFF) and the `pmo_chrome` link line in `shell/gui/CMakeLists.txt`. Tests live in `tests/ui/T3/`; `tests/ui/T3/test_fixture_modules.cpp` registers the existing `t_osc`, `t_filter` and `t_amp` test modules from `tests/ui/ui_test_modules.h` so the committed `tests/ui/fixtures/three.json` and `tests/patch/fixtures/broken/module_type_unknown.json` are loaded as real Patches.

## What the tests cover

- `test_chrome.cpp`: top bar geometry against the prototype CSS-derived rectangles (brand 5 by 10 padding, 44 height, 16 padding, 12 gaps, 24.85/25 badge, natural-width bay segments), colour sample points in light and dark, file path/Open/Save controls, PRESET disabled segment, bay switching, alert error/warning borders and dismiss, Inspector shell overlay/reflow rects, shadow, handle triangle and handle toggle, 800x500 clipping with long Patch name/file path/toast/alert and ellipsis, Inspector N and ] shortcuts (ignored while the file field has text focus), and 30 idle draw steps unchanged.
- `test_files.cpp`: real Open/Save of `three.json` through the top bar file controls writes canonical `save_patch` JSON, edits produce the unsaved dot, Save/Open clear it, missing files, invalid Patch JSON, and unwritable save paths show the exact error in the alert banner and toast and leave the real Patch untouched; alert dismiss and toast expiry are exercised.
- `test_golden.cpp`: reviewed light goldens at 800x500 and 1344x756, 1x and 2x for the main chrome (real fixture loaded, real edit -> unsaved dot, Open toast) and alert/collapsed state (real broken fixture loaded, error alert, Inspector collapsed), plus one dark 800x500 1x sample.
- `test_chrome.cpp` also checks the old default path is unaffected by the flag: `ctest` runs `plugin_window`, `plugin_alloc`, `tad_theme` and `ui_T3` and all 159 tests pass; `flags.txt` records both flag compile checks.

## Reviewed goldens

Light: `chrome_main_light_{800x500,1344x756}_{1x,2x}.png`, `chrome_alert_light_{800x500,1344x756}_{1x,2x}.png`. Dark sample: `chrome_main_dark_800x500_1x.png`. Every image was opened and checked: nothing clipped, overlapping or cut off at 800x500; the PRESET segment is visibly disabled; the Inspector shadow, border, handle and collapsed strip are visible; the alert message and toast are inside their boxes.

## Gate evidence

- `red.txt`: failing test-first build before implementation (missing `<chrome/*.h>` headers).
- `ctest.txt`: full Release `ctest -j 3`, 159/159 passed (including `plugin_alloc`, `plugin_window`, `tad_theme`, `ui_T3`).
- `asan.txt`: `test_ui_T3` built `-O1 -g -fsanitize=address,undefined`, 8 cases / 561 assertions passed with no sanitizer report.
- `clap-validator.txt`: `clap-validator 0.4.1` on `PM Orchestra.clap`, 36 passed, 0 failed, 0 warnings, 8 skipped.
- `flags.txt`: `pmo_plugin_gui` builds with `PMO_UI_V14_CHROME=OFF` (default old view) and `ON` (new chrome path).
- `pc-check.txt`: `scripts/agents/pc-check t/ui-t3` success on commit `8976c26` (Linux PC Release build 82 s, full test 499 s).
- `api.md`: T3 API and contracts.

## Notes

`tad/popups.h::draw_switcher` has only whole-switcher disabled state and equal segment widths; the ticket's `chrome/switcher.*` therefore draws the bay navigation with the prototype's natural segment widths and a disabled PRESET segment using TAD tokens/fonts, while Open/Save use TAD `draw_button` and the rest are chrome composition components from the ticket file list. The old `Patchbay` and `ControlBay` are still mounted unchanged under the flag-on chrome; the T3 golden stage shows the new chrome surface because the TAD Patch Bay arrives in T4a/T4b.
