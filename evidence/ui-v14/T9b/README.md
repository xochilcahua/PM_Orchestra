# T9b evidence: Control Bay deck and switch-over

Implementation: `shell/ui/controlbay/{deck.h,deck.cpp,controlbay.h,controlbay.cpp,layouts.h,layouts.cpp}`, `shell/ui/patchbay/patch_editor.{h,cpp}`, `shell/ui/CMakeLists.txt`, `shell/gui/plugin_gui.cpp`, plus `tests/ui/T9b/*`. The branch is based on `b/ui-5` with `t/ui-t6a` merged (its history fix and T4b/T6a goldens) so the full Release gate passes; the T9a goldens are the T9b deck-refreshed images, not the pre-deck joined refresh.

## What is implemented

- **Deck controls**: one Performance Deck section with Pitch Bend, Mod Wheel (CC 1) and Expression (CC 11) side by side, bound to `LiveControllers::position` and sending drags through `LiveControllers::set`. Pitch Bend springs to 0 on release, focus loss, `cancel_drag()` and window close/hide/shutdown; Mod Wheel and Expression hold. Controller moves never touch Patch state. A null controller pointer uses rest values.
- **Layout reservation**: the deck is boxed for Grid, Macro and Dense and slim for Empty and Minimal. `compute_control_bay_layout` reserves its measured height (boxed 142.5 px at 800x500 Inspector open, 92 px at 1344x756; slim 101.5 px at 800x500, 51 px at 1344x756) below `layout.content` with the root 20 px gap. Deck geometry, row packing, compact Master width/label, three stacks, 14-segment meters, clip badge, limiter LED and checkbox follow `api.md`; Inspector open/closed are both checked.
- **Meters and edits**: stereo meters read real `MeterFeed` peaks per channel; clip latches above +0.5 dBFS with the limiter off, the clip badge clears on click and re-latches only while still clipping; the limiter LED uses the Patch `safety_limiter` setting; Master edits the first Audio Out `gain` via `PatchEditor::set_param`; Limiter calls the new `PatchEditor::set_safety_limiter` (Structure edit, never silent replace). Without Audio Out the Master slider is disabled with the rest 0 dB value and Limiter/meters/controls still work.
- **Switch-over**: the v14 chrome Control Bay branch draws `ControlBayView` with the real `MeterFeed`/`LiveControllers`, chrome stage and Inspector state; controller-position polling redraws only on changes; `PUGL_CLOSE`, `hide()` and shutdown cancel a live drag. The old `ControlBay`, old non-v14 plugin window path and Patch Bay remain compiled and usable. The `PMO_UI_V14_CHROME` flag still defaults OFF (the old view remains until review/T16); the flag-ON build compiles.

## Tests and what they prove

`tests/ui/T9b/`:

- `test_layout.cpp`: deck reservation and non-overlap for empty, 1, 3, 4, 5, 12, 20 and 64 controls at 800x500 and 1344x756 with Inspector open and closed; box/slim insets, row packing, adaptive Master width, stack/bar/head, meter/label/segment/clip, LED/limiter and 160 px label threshold geometry.
- `test_controls.cpp`: incoming `publish` moves all three controls without Patch edits; drags send through `LiveControllers` and fill geometry follows immediately; Pitch Bend returns to 0 on release and clamps; Mod/Expression hold; focus loss, cancel and drag cancellation preserve held controls; all edits stay out of Patch state.
- `test_meter_deck.cpp`: real `MeterFeed` channel peaks and 14-segment thresholds, silent meter idle draw hash unchanged over 30 ticks, latched clip and clear, limiter LED threshold, clipboard/patch-setting toggle via `PatchEditor::set_safety_limiter` Structure-only notification, saved JSON, Master edits only the first of two Audio Outs, no-Audio-Out sensible disabled state and edits, light/dark token pixels.
- `test_golden.cpp`: 9 reviewed T9b goldens, layout containment, and 101-module/64-control frame check (`perf_100_modules.txt`: medians 0.0558 ms at 800x500 and 0.1025 ms at 1344x756, budget 4 ms; ASan budget 40 ms).

Refreshed existing tests: `tests/ui/T9a/test_layout.cpp` and `test_interaction.cpp` account for the reserved deck (content bottom, deck gap, scrollable macro/grid/minimal cases, long-name check at 1344x756); all 23 T9a goldens were regenerated, opened and reviewed (light 800x500 and 1344x756 at 1x/2x, long-name and dark samples) and copied to `evidence/ui-v14/T9a/`.

## Reviewed goldens / light images to show the owner

Suggested light images for the owner:

- `tests/ui/T9b/golden/deck_light_800x500_1x.png`
- `tests/ui/T9b/golden/deck_light_1344x756_1x.png`
- `tests/ui/T9b/golden/deck_active_light_800x500_1x.png`
- `tests/ui/T9b/golden/deck_active_light_1344x756_1x.png`
- `tests/ui/T9b/golden/deck_clip_light_800x500_1x.png`
- `tests/ui/T9b/golden/deck_no_audio_out_light_800x500_1x.png`

Also committed: `deck_light_800x500_2x.png`, `deck_light_1344x756_2x.png`, and one dark sample `deck_dark_800x500_1x.png` (not for the light-only owner review). All were opened and checked: the three controls are side by side, deck rows stay inside the box, meter/clip/LED colours are tokenized, the disabled Master without Audio Out is legible, no focus ring is drawn around LIMITER at rest, and nothing overlaps or clips. Refreshed T9a goldens are in `tests/ui/T9a/golden/` (23 images).

## Gate logs

- `red.txt`: test-first build before implementation failed on missing `<controlbay/deck.h>`.
- `ctest.txt`: clean Release build `build/t9b-final`, full `ctest -j 3`, **174/174 passed**, total 290.88 s, including `ui_T9b`, `ui_T9a`, `ui_T4b`, `ui_T6a`, `plugin_alloc`, `plugin_window`.
- `asan.txt`: `test_ui_T9b` (14 cases, 20,225 assertions) and `test_ui_T9a` (13 cases, 49,530 assertions) built Debug `-O1 -g -fsanitize=address,undefined` (Ninja): both exit 0, no sanitizer reports; T9b 101-Module/64-control medians 0.3769 ms (800x500) and 0.5389 ms (1344x756) under the 40 ms sanitizer budget.
- `clap-validator.txt`: `clap-validator 0.4.1` on `build/t9b-release/pm_orchestra_assets/PM Orchestra.clap`: 44 tests run, 36 passed, 0 failed, 0 warnings, 8 skipped.
- `flags.txt`: `PMO_UI_V14_CHROME` OFF (default clean build) and ON (`pmo_plugin_gui` build) both compile.
- `pc-check.txt`: `scripts/agents/pc-check t/ui-t9b` on commit `ed22c3f`: **success**, 173/173 Linux GCC 14 Release tests passed, build 132 s, test 540 s.
- `perf_100_modules.txt`: Release medians 0.055834 ms (800x500) and 0.102459 ms (1344x756), budget 4 ms.

## Not verified in T9b

- Live host MIDI and audio inside the v14 chrome plugin window (deck interaction is proven through `ControlBayView` with real `LiveControllers`/`MeterFeed`; the existing `plugin_window` test passes on the old default path, and the flag-ON build compiles). Full window walkthrough is T16.
- UI scale other than 100% and non-2x HiDPI on the new Control Bay; dark theme has one 800x500 sample.
- Unwired T7 Inspector content in the plugin window (T6b/T16 own that); `on_select` is exercised in T9a.
- Old `ControlBay` removal: intentionally still compiled as fallback until T16; old `controlbay_ui` test passes.
