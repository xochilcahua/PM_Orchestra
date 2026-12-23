# T5 evidence: Cables and Cable Amount

## What is implemented

T5 adds Cable routing, editing, highlighting and rendering to the TAD `PatchBay` over the real `Patch` graph and real `PatchEditor`; the old `Patchbay` and `shell/gui/plugin_gui.cpp` stay the default view until T6b.

- `shell/ui/patchbay/cables.{h,cpp}`: `resolve_cable_connection` consults `PatchEditor::check_cable`, the single rule source over the real Registry `ModuleInfo` and Patch Modules (Outlet, Inlet or non-Choice Parameter; self-connections and summing duplicates follow the core and are not banned). Feedback flags follow the core compilation order rule (`mark_feedback`). `route_cables` uses port centres from T4b `CanvasBox` geometry: the prototype grid router below 24 Modules (crossings and junctions) and the prototype fast 4/6-segment router at 24+ Modules. Routes are orthogonal world-space polylines with exact port-centre endpoints. `hit_test_cables` uses the prototype 7 world-px half-width target.
- `shell/ui/patchbay/cable_layer.{h,cpp}`: `CableRouter` cache updates only changed endpoint, feedback or topology signatures; unchanged updates route 0 Cables. Drawing uses TAD tokens only: all signal Cables share `cable_audio` and `stroke.cable`; feedback is dashed 6/4 in `cable_feedback`; selected/active are `cable_selected` and `stroke.cable_selected`; preview is `accent` dashed 4/3; crossings draw the 3.5 px half-gap in `bg_canvas`; junctions are 3 px `cable_audio` circles (active `cable_selected`); highlighted Inlet/Outlet stay circles and Parameters stay diamonds in `accent`. No per-kind signal colour is used.
- `shell/ui/patchbay/patchbay.{h,cpp}`: Cables draw behind Module boxes; highlighted pins draw above them. Dragging an Outlet or unconnected Inlet/Parameter shows the anchored preview; dropping on a valid port calls `PatchEditor::add_cable` and toasts `CONNECTED CABLE`, `SUMMED +N CABLES ON PORT` or `CONNECTED FEEDBACK LOOP`; invalid drops toast the uppercase core reason and leave the Patch unchanged. Dragging an Inlet/Parameter with one Cable detaches and re-patches it from its source Outlet; an empty release disconnects; two or more Cables do not detach. Empty release after a moved wire calls `set_on_add_module_and_connect(screen, anchor)`. Cable click selects, double-click removes through `PatchEditor::remove_cable`; selecting a Module clears Cable selection and vice versa. Dragging a Module updates only the moved Cables every frame and commits through `PatchEditor::move_module` without a route jump between drag and release.
- `shell/ui/patchbay/patch_editor.{h,cpp}`: `check_cable` is shared by `add_cable`; `set_cable_amount` now accepts finite amounts on Inlet and Parameter Cables. T7's Inspector Cable Amount tick slider (`-2..2`, step 0.05, default 1) therefore edits both through the real PatchEditor.

## Deviations and TAD gaps reported

- TAD provides no Cable primitive; the layer draws orthogonal segments, dashes, gaps, junctions and pins from `ImDrawList` and TAD tokens/fonts only. No prototype HTML/JS/CSS is compiled or copied.
- `trace_cable_highlight` follows selected Modules' Cables directly and continues downstream through saved bypassed Modules over signal Inlet Cables; it does not propagate upstream through a bypassed Module.
- T4a/T4b fixtures `small.json` and `multi_density.json` contain real Cables, so their committed goldens now include the Cable layer. Only those affected PNGs were regenerated and reviewed; T4a/T4b test assertions were not changed.
- T5's `crossing_feedback.json` fixture moves the Noise Module from x=340 to x=380 so the crossing Cable does not pass through the midpoint of the horizontal Cable used by the hit-target test.

## Reviewed goldens

Copies are in `golden/` and committed under `tests/ui/T5/golden/`:

- Light: `cables_crossings_light_{800x500,1344x756}_{1x,2x}.png` (4), `cables_cable_selected_light_800x500_1x.png`, `cables_module_active_light_800x500_1x.png`.
- Dark sample: `cables_crossings_dark_800x500_1x.png` (accent `#3B6EA5`).

Every image was read back before committing. All six Module boxes, all seven Cables, crossings with gaps, the junction dot, dashed feedback, selected Cable/endpoint pins and active Module Cables fit inside 800x500 and 1344x756 at 1x and 2x with nothing clipped, overlapping or cut off; colours and strokes come from the light/dark TAD tokens. Refreshed T4a/T4b small and multi-density images were also read back.

## Tests and measurements

`tests/ui/T5/` contains `test_cables.cpp` (27-Registry Module rule sweep, Choice/port messages, Inlet+Parameter Cable Amount, feedback order/self/duplicate, orthogonal port-centre routes, crossings/junctions, hit targets, preview, selection/bypass trace, cache only-moved), `test_interaction.cpp` (drag create, uniform dark/light signal look, invalid drop toast, detach/re-patch/disconnect, multi-cable no detach, empty-drop Add & Connect callback, self/duplicate, click/double-click/background selection, anchored preview, Module drag cable attachment with no jump, Cable Amount Inlet+Parameter through Inspector and PatchEditor) and `test_golden.cpp` (goldens, 100-Module/200-Cable frame check, 30-tick idle redraw).

Measured on Apple M4 Pro, macOS, arm64, Release, idle, median of 9 after 6 warm-ups, clean ImGui CPU frame (same method as T4a/T4b):

- 100 Modules + 200 Cables (`stress100_200.json`): 800x500 static **0.2537 ms**, moving a Module every frame **0.2783 ms**; 1344x756 static **0.2867 ms**, moving **0.3130 ms**; budget 4.0 ms. T4a pre-change baseline was 0.3704/0.3788 ms and T4b 100 Modules without Cables was 0.1815/0.2205 ms. Raw: `perf_100_modules_200_cables.txt`.
- Cache: first update routes 200 Cables; unchanged update routes 0; translating one Module re-routes exactly its 9 attached Cables; invalidate re-routes 200.
- Idle redraw: 0 changed draw hashes over 30 idle ticks with 200 Cables.
- Release `ctest -j 3`: **168/168 passed** (299.51 s), including `ui_T5`, `ui_T4a`, `ui_T4b`, `ui_T7`, `plugin_alloc` and `plugin_window` (`ctest.txt`).
- ASan+UBSan `-O1` (`build/t5-asan`): `test_ui_T5` 14/14 cases, 3703 assertions, no sanitizer reports; 100-Module/200-Cable medians 1.1605/1.3069 ms static and 1.4366/1.5733 ms moving against the 40 ms sanitizer budget (`asan.txt`).
- `clap-validator 0.4.1` on `build/t5-release/pm_orchestra_assets/PM Orchestra.clap`: 44 tests run, 36 passed, 0 failed, 0 warnings, 8 skipped (`clap-validator.txt`).
- `scripts/agents/pc-check t/ui-t5` on commit `1ba2bec`: **success**, 168/168 Linux tests passed (build 113 s, test 541 s); Linux 100-Module/200-Cable medians 0.4188/0.5033 ms static and 0.4615/0.5396 ms moving against the 4 ms budget (`pc-check.txt`).

## Not verified in T5

- Wiring Cables and Cable selection into the live plugin window, context menus and the old-view switch-over: T6b/T16 own `shell/gui/plugin_gui.cpp`.
- Cable dimming when a Module is bypassed (T17) is not drawn; saved bypass Modules do propagate selection highlighting downstream.
- Native gate/drag keyboard shortcuts for Cable deletion (`X`/`Delete`/`Backspace`), auto-arrange and undo snapshots: T6a/T6b.
- The actual OpenGL plugin-window frame time with 200 Cables is not the clean ImGui CPU frame harness used by the baseline; existing 60-Module window budget remains in full ctest.
