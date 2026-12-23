# T2b evidence: popups, tables and dialogs

Implementation: `shell/ui/tad/popups.{h,cpp}`, `tables.{h,cpp}`, `dialogs.{h,cpp}`, `color_picker.{h,cpp}`, and the SVG parser/result extension in `glyph.{h,cpp}`. T1's `shell/ui/tad/CMakeLists.txt` globs `*.cpp` into `pmo_tad` and `tests/CMakeLists.txt` auto-registers `tests/ui/T2b/*.cpp` as `test_ui_T2b`, so no shared CMake file needed editing. Colours, fonts, spacing tokens, shadows, strokes and icons come only from `tad/tokens.h`, `tad/theme.h`, `tad/font.h` and `tad/icons.h`. Value widgets were not used; numeric table entry uses the small `TableEditCallback` instead of waiting for T2a.

## Reviewed gallery

Three full-window pages are drawn into a host window and committed as goldens under `tests/ui/T2b/golden/`, with copies here:

- `gallery_popups_*`: buttons (primary focused, secondary, accent, disabled, compact icon buttons), checkboxes (unchecked, checked, disabled), switchers (active, disabled, compact), steppers (number, choices, disabled, invalid typed value), dropdowns (closed, disabled, open, 20-entry scroll, option icons), context menu (shortcut, separator, danger), tooltips (multiline, edge-clamped) and the accent colour picker (SV/hue vertex-colour gradients, 12 swatches, hex input).
- `gallery_dialogs_*`: danger dialog, long wrapped-message dialog, folder dialog with path/quick folders, folder dialog empty-path error, Add-Module modal with groups/active item and the no-matching-modules state.
- `gallery_tables_*`: editable table with focus ring and typed input, invalid-input error border, read-only scrolled table, built-in/default/parsed SVG glyph previews and the stripped-feature warning.

Light goldens exist at 800x500 and 1344x756, 1x and 2x (12 images). One dark sample (`gallery_popups_dark_800x500_1x.png`, dark accent `#3B6EA5`) is kept. Every widget/state caption is a registered `gallery/caption/<key>` block and every registry rectangle is checked inside the window; captions wrap rather than clip, and the labels were read from the rendered images (including the 2x crops) before the goldens were committed.

## Gate evidence

- `ctest.txt`: full Release `ctest -j 3`, 157/157 passed.
- `asan.txt`: `test_ui_T2b` rebuilt with `-O1 -g -fsanitize=address,undefined`; passed (0 sanitizer reports).
- `clap-validator-macos.txt`: `clap-validator 0.4.1` on `PM Orchestra.clap`, 36 passed, 0 failed, 0 warnings (8 skipped).
- `linux-ci.txt`: `scripts/agents/pc-check t/ui-t2b` result.
- `perf_200_widgets.txt`: 200 widgets on screen (1344x756 light), median of 9 Release runs on this Mac: 0.0366 ms against the 4 ms budget (Linux PC median 0.0626 ms in `linux-ci.txt`, also held the 4 ms budget). The frame is measured as `ImGui::NewFrame` + draw + `ImGui::Render`, the same seam as T2a's frame benchmark. The earlier 8.0/20.4 ms numbers came from timing `Ui::step`, which also runs the software rasterizer over the full window; profiling separated widget-frame cost (0.037 ms) from rasterization (~8 ms).
- `red.txt`: failing test-first build before implementation (missing T2b headers).
- `api.md`: T2b API and contracts.

## Layout and prototype notes

Dialog and modal frames, buttons, checkbox boxes, switchers, steppers, dropdown rows, context menu items, tooltips, tables, folder list, accent popover geometry and glyph previews follow `build/prototype/styles/tad.css` and `app/widgets.js` (widths 380/92%, 252/400, 224, 112/14, 26x22, 215, 74 preview, paddings, 1 px borders, flat 2,2 and 3,3 shadows, zero radius). The danger context-menu item keeps the prototype `status.error` label and adds a 2 px `status.error` bar so the destructive state also reads without relying on colour alone (D12). Focus rings are drawn for keyboard focus on every focusable item. Partially clipped table rows in a scrolled table are drawn but not made interactive until fully visible. Stepper typed input fills the full field between minus and plus with centred text; overflowing dropdowns draw an 8 px scrollbar with a moving thumb; the folder dialog uses the shortened message and displays quick folder paths as written.
