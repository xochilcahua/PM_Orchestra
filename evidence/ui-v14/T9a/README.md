# T9a evidence: Control Bay layouts

Implementation: `shell/ui/controlbay/{controlbay.cpp,controlbay.h,layouts.cpp,layouts.h}` plus `tests/ui/T9a/*`. The old `ControlBay` class and `shell/gui/plugin_gui.cpp` are untouched; the old view remains the default. The new view is `ControlBayView`, placed by `chrome::App` in tests through the app stage rect. No CMake file was changed (T1's globs already register the new sources and `tests/ui/T9a`).

## What is implemented

- Automatic layouts for real Patches and Registry data: empty (default glyph 168 and the two-line empty message), minimal (one or two groups, no Envelope/LFO, centred glyph and caption, minimal knob/fader sizes), 3–4 macro + glyph + DADSR (four columns, explicit prototype placement: macro, glyph span 2, macro / macro, Envelope span 2, macro), default grid (group spans, LFO boxes, Envelope span depending on LFO count, T10 controls) and dense (>20, one compact card per Exposed Control, auto-fill `minmax(152px, 1fr)` grid, group + slot in the header).
- Real Exposed Controls only: Module/Parameter existence and values come from the Patch and Registry; C1 `group`, `widget`, `curve`, `visible` fields are resolved with T7 defaults (Dropdown for Choice, Knob otherwise, Switcher only for Choice with <=4 options, VerticalSlider/TickSlider for non-Choice), real ranges/defaults/choices/tapers, Wavetable Fine cents display conversion, and T7 disabled rules. Slot numbers `00..63` are shown in every layout (header/heading right, individual `controlbay/slot/<NN>` rectangles). No Layout Spacing control or state exists.
- Controls bind real Parameters through `PatchEditor::set_param`: TAD `draw_knob`, `draw_vslider`, `draw_tick_slider`, `draw_dropdown`, `draw_switcher` (Choice indices); selection updates `ControlBayViewState::selected_slot` and `on_select` so the T7 Control Inspector follows it; slot/group/widget/visible edits through PatchEditor/T7 update the layout.
- T10 `draw_envelope` and `draw_lfo` are used for Envelope and LFO boxes with real sizes (`base_knob` logical). T7's C1 exposed-control fields drive grouping, Choice widget choice, visibility and labels.
- Layouts and colour use TAD tokens/fonts/glyphs only. Wheel scrolling is custom and clamped; the scrollbar is drawn only when content height exceeds the content viewport. Layout names are listed in `api.md`.
- TAD gaps reported rather than copied: TAD value widgets have no label clipping/ellipsis option, so Control Bay measures and pre-ellipsizes labels before passing them to TAD widgets (full labels stay in the Patch); TAD has no wrapping helper (empty copy/glyph captions wrap locally from font metrics); T9a adds no performance deck and does not reserve deck height (T9b owns the deck and switch-over). `Macro` stays four columns at 800x500 because the prototype 2-column media rule plus fixed `grid-column: 2 / 4` creates implicit columns and horizontal overflow; this is the smallest change that preserves prototype placements without cut-off.

## Tests and measurements

`tests/ui/T9a/`:

- `test_layout.cpp`: real Registry/Patches with 0, 1, 3, 4, 5, 12, 20 and 64 controls at 800x500 and 1344x756, plus long Patch name/group/control labels for every layout; invariants check every slot text `00..63`, no overlapping cells/boxes/slots, all controls inside their boxes/content width, text fits measured bounds, scroll only when needed (`content_height` vs content height, `max_scroll`), prototype CSS rectangle checks for content/padding, Macro (both sizes), default grid (5 controls at both sizes), Minimal columns (both sizes), Dense columns/card widths/rows (both sizes), and 128 controls refused by the real loader because Control Slots stop at 64 (`128_controls.txt`: error at `exposed[64].slot`, "Control Slot 0 is already used").
- `test_interaction.cpp`: knob drag, Choice dropdown option, Choice switcher segment, VerticalSlider and TickSlider edits write real Parameters and emit `Edit::Parameter`; clicking selects the real slot and updates a T7 `InspectorPanel`; T7 `set_exposed_widget`, `set_exposed_group`, `set_exposed_visible` and PatchEditor `set_slot` change the rendered layout/widget/slot; slot `00..63` names in every layout; no spacing names; Inspector open at 800x500 covers no control (content ends 20 px before the Inspector) and collapse expands content to 776 px; scroll only for overflowing content, clamped, wheel up/down; long names inside cells with no overlap; idle draw hash unchanged over 30 ticks.
- `test_golden.cpp`: 23 reviewed goldens committed under `tests/ui/T9a/golden/` and copied here: empty, one, four-group macro, twelve-control default grid and 64-control dense in light at 800x500 and 1344x756, 1x and 2x (20 images), two long-name macro light 1x images (800/1344), and one dark 800x500 1x sample. Also light/dark token pixels (bg, panel, border, header, header text, accent) and the 100-Module background + 64-control frame check (`perf_100_modules.txt`: median of 9 Release runs with 6 warm-ups, 800x500 0.0588 ms, 1344x756 0.1136 ms, budget 4 ms; sanitizer budget 40 ms).

## Reviewed goldens

Every image was opened and compared with the prototype CSS/JS before commit. The review found and fixed two visual defects before freezing: dense compact knobs drew at the 62 px default size and clipped their readouts because `size_logical` was not set (now 48 px, readouts inside cards with padding), and box titles were shifted 12 px extra so long group names lost their ellipsis at the clip edge (now the ellipsis is visible, e.g. `AN EXTREMELY LONG GROUP NAME THAT MUS...`). Minimal headings are centred in their remaining heading rect; no control, label, readout, slot number or glyph caption is clipped, overlapping or cut off in the 800x500 or 1344x756 goldens. Dense goldens show the top of the scrollable grid with the scrollbar; partial rows at the viewport edge are the scroll clip, and scrolling reaches `slot 63` (tested).

## Gate logs

- `red.txt`: test-first build before implementation failed on missing `<controlbay/layouts.h>`.
- `ctest.txt`: full Release `ctest -j 3`, **168/168 passed**, total 296.11 s, including `plugin_alloc`, `plugin_window`, `controlbay_ui`, `tad_theme`, `ui_T9a`.
- `clap-validator.txt`: `clap-validator 0.4.1` on `build/t9a-release/pm_orchestra_assets/PM Orchestra.clap`: 44 tests run, 36 passed, 0 failed, 0 warnings, 8 skipped.
- `asan.txt`: `test_ui_T9a` built Debug `-O1 -g -fsanitize=address,undefined` (Ninja): 13/13 cases, 45,709 assertions, exit 0, no sanitizer reports; 100-Module frame medians 0.3728 ms (800x500) and 0.5649 ms (1344x756) under the 40 ms sanitizer budget.
- `pc-check.txt`: `scripts/agents/pc-check t/ui-t9a` on commit `69b863d` (code/test commit; later commits are evidence text only): **success**, 167/167 Linux tests passed on GCC 14 Release, build 98 s, test 541 s; Linux 100-Module + 64-control frame medians 0.1122 ms (800x500) and 0.2168 ms (1344x756), budget 4 ms; Linux goldens match.

## Not verified in T9a

- Performance Deck, deck height reservation, plugin-window integration and old/new Control Bay switch-over are T9b; the old view stays the default.
- 128 Exposed Controls cannot be represented in a real Patch: Control Slots are 0..63 and unique; the loader refusal is tested and measured instead of a 128-control layout.
- Non-100% UI scale and live host MIDI/audio are T16/T9b; all T9a tests use 1x/2x framebuffer density at 100% UI scale.
- TAD value widgets still lack label ellipsis/clipping and full-label tooltips inside Control Bay; long labels are ellipsized by the layout.
