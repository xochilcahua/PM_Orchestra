# TAD Patch Bay canvas interface (T4a)

This is the contract that T4b (Module boxes), T5 (Cables), T6a (commands and history) and T6b (menus, shortcuts and switch-over) build on. T4a adds the canvas, navigation, marquee selection, placeholder boxes and the empty state. The old `Patchbay` class and `plugin_gui.cpp` are unchanged and remain the default view until T6b switches over.

Files: `shell/ui/patchbay/canvas.h`, `canvas.cpp`, `patchbay.h`, `patchbay.cpp` (new `PatchBay` class alongside the old `Patchbay`), `tests/ui/T4a/`.

## Coordinates and zoom levels

World coordinates are the Patch's Module positions and box sizes in CSS logical pixels before zoom, matching the prototype's world space. Screen coordinates are logical ImGui pixels inside the current ImGui window. For a viewport `Rect`, `ui_scale = Theme::scale()`, and `CanvasView { pan_x, pan_y, zoom }`:

- screen = viewport origin + pan + world * zoom * ui_scale
- world = (screen - viewport origin - pan) / (zoom * ui_scale)

`pan_x` and `pan_y` are display logical pixels. `canvas_to_screen`, `canvas_to_world`, `canvas_rect_to_screen` and `canvas_rect_to_world` implement both directions; `PatchBay::client_to_world`, `world_to_client`, `box_rect_screen`, `port_rect_screen` and `port_center_screen` expose the same on the view.

- `kCanvasZoomMin = 0.32`, `kCanvasZoomMax = 1.85`.
- `fit_canvas_view` follows the prototype: bounding box of all boxes, 48 px padding, zoom clamped to `[0.32, 1.25]`; an empty Patch resets to `{0, 0, 1}`.
- LOD thresholds: `ZoomLevel::Near` for `zoom >= 0.65`, `Mid` for `0.36 <= zoom < 0.65`, `Far` for `zoom < 0.36`. The prototype hides the Parameters below 0.48; a gallery Patch fitted into a 1280x800 window is at 0.38 to 0.47 and showed empty boxes. `zoom_level(zoom)` and `PatchBay::zoom_level()` expose this.

Navigation gestures implemented in `PatchBay::draw`:

- Space + left drag, or middle-button drag, pans the view by the pointer delta; Modules do not move.
- Plain wheel pans: `pan_x += MouseWheelH`, `pan_y += MouseWheel`.
- Ctrl+wheel and Cmd/Super+wheel zoom about the pointer: `zoom *= exp(clamp(MouseWheel, -40, 40) * (0.0075 for Ctrl, 0.0035 for Cmd))`, then the world point under the pointer stays fixed. This is the prototype's pinch/Cmd-swipe path; native trackpad pinch delivery is a shell/pugl concern outside T4a.
- Clicking `1:1` in the zoom pill resets pan to `(0, 0)` and zoom to `1`.
- Home fits all boxes into the viewport, hovered or focused, unless a text field wants text input.
- Wheel and Home are ignored while the pointer is over the zoom pill or the empty card.

## Boxes and ports

`layout_canvas_boxes(const Patch&, const Registry&)` turns every known Module in the Patch into a `CanvasBox`:

- `module`: `PatchModule::id`; `type`: its real type id.
- `title`: `PatchModule::label` when present, otherwise the real `ModuleInfo::label`, uppercased for the TAD header. No hidden Module is synthesized: Layout skips unknown types, and only Modules present in the Registry appear.
- `density`: `PatchModule::density`, default `ModuleDensity::Expanded`.
- `world`: rounded Patch position `pos` as top-left, plus `placeholder_box_size(info, density)`.
- `header_height`: 26 logical px.

`placeholder_box_size` is the T4a placeholder rule derived from real `ModuleInfo`:

- `rows = max(inlets.size() + cableable_parameters, outlets.size(), 1)`, where cableable parameters are all Parameters whose `Unit != Choice`.
- `width = 156` at Minimal density; otherwise `clamp(140 + 24 * params.size(), 176, 268)`.
- `height = 28 + 15 * rows + 18`, plus 0 / 24 / 48 for Minimal / Compact / Expanded.
- Built since: an Expanded box is taller by its Module graphic, 64 plus an 8 gap (Audio Out: 42 plus 8). The graphic sits between the ports and the Parameters. Every curve is computed by the Module's own code (`shell/ui/graphics/`), drawn by one function at any size, and recomputed only when that Module changes, is expanded and is in view, for at most about 3 ms per frame.
- Size of every expanded box in world px, width x height, graphic included. A test keeps the table true; `PMO_PRINT_BOXES=1 build/rel/tests/test_ui_T12 -tc="*documented size*"` prints it.

| Module | Expanded box |
| --- | --- |
| `accumulate` | 236 x 235.5 |
| `additive` | 268 x 340.5 |
| `analog_filter` | 236 x 294 |
| `analog_osc` | 268 x 388.5 |
| `audio_in` | 176 x 70 |
| `audio_out` | 176 x 207.5 |
| `blown` | 268 x 340.5 |
| `cc_in` | 236 x 203.5 |
| `chance` | 176 x 141.5 |
| `chorus` | 268 x 252.5 |
| `clock` | 236 x 219.5 |
| `comb` | 212 x 206 |
| `compare` | 212 x 222 |
| `compressor` | 268 x 580.5 |
| `convert` | 176 x 112.5 |
| `counter` | 212 x 220.5 |
| `crossfade` | 188 x 238 |
| `curve` | 188 x 161 |
| `delay` | 268 x 340.5 |
| `divider` | 212 x 204.5 |
| `drive` | 260 x 292.5 |
| `edge` | 188 x 157.5 |
| `envelope` | 268 x 422 |
| `eq` | 268 x 438 |
| `expression` | 188 x 205.5 |
| `filter` | 260 x 307.5 |
| `follower` | 236 x 204.5 |
| `freq_shifter` | 212 x 173.5 |
| `function` | 176 x 112.5 |
| `gate_delay` | 176 x 141.5 |
| `gate_length` | 188 x 190 |
| `hold` | 176 x 111 |
| `lfo` | 260 x 322.5 |
| `logic` | 176 x 128.5 |
| `math` | 188 x 188.5 |
| `meter` | 212 x 203.5 |
| `meter` | 212 x 275.5 |
| `mid_side` | 188 x 206 |
| `mixer` | 268 x 416.5 |
| `modal` | 268 x 341.5 |
| `noise` | 236 x 189.5 |
| `note_in` | 176 x 182 |
| `one_pole` | 188 x 190 |
| `operator` | 268 x 372.5 |
| `pan` | 188 x 190 |
| `particles` | 260 x 277.5 |
| `phaser` | 268 x 253.5 |
| `quantizer` | 212 x 219.5 |
| `random` | 260 x 236.5 |
| `range` | 260 x 220.5 |
| `reverb` | 268 x 388.5 |
| `rhythm` | 212 x 189.5 |
| `route` | 188 x 268.5 |
| `scope` | 268 x 266.5 |
| `scope` | 268 x 338.5 |
| `segments` | 212 x 222 |
| `select` | 188 x 284.5 |
| `sequencer` | 236 x 220.5 |
| `slew` | 212 x 188.5 |
| `statistics` | 188 x 190 |
| `strike` | 260 x 308.5 |
| `string` | 268 x 334 |
| `table` | 236 x 251.5 |
| `timer` | 176 x 86 |
| `transport` | 176 x 102 |
| `values` | 236 x 173.5 |
| `vca` | 176 x 141.5 |
| `voice_mix` | 176 x 173.5 |
| `wavetable` | 268 x 431.5 |
- T4b replaces the placeholder drawing inside these rectangles (or updates this geometry rule together with its Module box layout); the placeholder title and `W x H` text in the centre are T4a only.

Port geometry is in the same `CanvasBox`:

- `inlets`: real inlet order, `PortKind::Inlet`, on the left edge, `center.x = world.x0`.
- `parameters`: real non-Choice Parameters in Module order, `PortKind::Parameter`, after the inlets on the left edge. These are the cable targets accepted by `PatchEditor::add_cable`; Choice Parameters are never ports.
- `outlets`: real outlet order, `PortKind::Outlet`, on the right edge, `center.x = world.x1`.
- Horizontal pin centres: `world.x0` for inlets/parameters, `world.x1` for outlets.
- Vertical pin centres: first row `world.y0 + 1 (border) + 26 (header) + 8 (body top padding) + 5 (half row) = world.y0 + 40`; row pitch `16`.
- Each port has a 9 x 9 world-space `pin` rectangle centred on `center`; `CanvasPort::id` and `label` are the real port ids and labels.

T4b draws headers, icons, Parameters and pin shapes from these entries. T5 routes Cables from `outlets[i].center` to `inlets[i].center` / `parameters[i].center` and uses the same `port_*` helpers for hit targets and preview endpoints.

## Hit testing

`hit_test_canvas(boxes, view, viewport, ui_scale, screen, port_radius)` and `PatchBay::hit_test(screen)` return a `CanvasHit`:

- `None` when the screen point is outside the viewport or no box is hit.
- `Port` when within `port_radius * ui_scale` screen pixels of a pin centre (default `kCanvasPortRadius = 8` logical px); pins are checked before the box interior, boxes are tested topmost first (reverse Patch order).
- `Box` when the world point is inside a box's world rectangle.
- `Background` otherwise.
- `module`, `port_kind`, `port` and the `world` point are filled in. This is the single hit-test entry point for T4b controls, T5 cable drags and T6b context menus.

## View API (`patchbay.h`)

`class PatchBay` is constructed with `PatchEditor&`, `const Theme&` and `const FontSet&`. `draw(const char* id, const Rect& viewport)` draws into the current ImGui window at the given viewport rectangle (the caller owns the host/stage window; the canvas does not create a top-level window). The old `Patchbay` class stays intact.

Public navigation, selection and geometry methods:

- `view()`, `set_view()`, `zoom_level()`, `viewport()`, `fit_view()`, `reset_view()`.
- `boxes()`, `find_box(id)`, `box_rect_screen(id)`, `port_rect_screen(id, kind, port)`, `port_center_screen(id, kind, port)`.
- `hit_test(screen)`, `client_to_world(screen)`, `world_to_client(world)`.
- `selected_modules()`, `set_selected_modules()`, `select_all()`, `clear_selection()`.
- `start_grab_selected(screen)` starts the prototype's G-style grab of the current selection: movement follows the pointer, Enter/left-click commits, Escape/right-click cancels.
- `load_starter(kind)`, `set_on_load_starter(callback)`, `set_on_toast(callback)`. Without a starter callback, `Synthesizer`, `AudioEffect` and `MidiTool` load real Patches built from Registry Module types only, with real Parameters and cables (no String or MIDI Out), then fit the view. The callback lets T6a/T15 add undo/toast handling.

Selection gestures: marquee drag on the canvas background selects intersecting boxes (clear first unless Shift is held, then add); click selects one box (Shift toggles); click on empty canvas clears; dragging a selected box header moves all selected Modules with the pointer and commits through `PatchEditor::move_module` on release; Escape cancels a drag.

## Landing: snap to grid and no overlaps

- While Modules are dragged or grabbed, `patchbay/landing/<module id>` outlines the place where each will land. On release they go exactly there, as one undo step. A selection moves as one block and keeps its shape.
- With `set_snap_to_grid(true)`, the default, the first carried Module lands on the 24 px grid. If the block would come within 12 px of another Module, `nearest_free_offset` gives the closest free place on the grid.
- With snap off, a block that overlaps nothing stays exactly where it is dropped. A block that overlaps goes to the closest free place.
- New, pasted, duplicated and arranged Modules and the starters stand on the grid too while snap is on. Loading a Patch never moves its Modules.
- `V14PatchBay` sets snap from the app settings (SNAP TO GRID) in every frame.

## Cable routes

`cable_routing.h` routes all Cables together, on lines 4 px apart at least:

- shortest way with few bends, round every Module;
- Cables from different Outlets never share a line. Only when Modules stand so close that no free line is left does the search allow it, as the last step before crossing a Module;
- a junction dot stands only where one Outlet's Cables leave in three or four directions. A corner never has one;
- a crossing gap never touches a pin or a corner.

While Modules move, `CableRouter` routes only the Cables that hang on them again, and prefers the shape each one already has, so routes do not flicker. After the release, `settle` routes all Cables once more.

## Ports while a Cable is dragged

Ports on the Module under the pointer that can take the Cable show dot and label in the accent; the others fade to 30 %. The port that would connect also shows its label at a readable size at any zoom (`patchbay/cable_target`). With several ports in reach, the nearest wins. Escape cancels the drag; a Cable that was taken off a port goes back.

## Drawing contract and registered names

`draw_canvas_grid` fills `bg_canvas` and draws 24 px minor lines in `grid_line` plus 96 px crossing arms (+/-4 px in world scaled by zoom) in `grid_crosshair`. `draw_placeholder_box` draws the flat -2,2 `shadow_offset`, `panel` fill, `border`, a 26 px `module_header_bg` header with `module_header_text` title, and (Near LOD only) a centred `ink_muted` `W x H` text. `draw_selection_brackets` draws accent corner brackets with `selection_bracket_offset + 1` offset, `selection_bracket_arm` arm and `selection_bracket` stroke. `draw_canvas_marquee` draws a translucent `shadow_offset` fill and dashed accent border.

Registered rectangles (via `pmo::gui::name_rect`):

- `patchbay/canvas`, `patchbay/grid`
- `patchbay/box/<module id>` and, at Near LOD, `patchbay/box/<module id>/size`
- `patchbay/marquee` while a marquee is active
- `patchbay/zoom_pill`, `patchbay/zoom_text`, `patchbay/zoom_reset`, `patchbay/zoom_tooltip` (while hovered)
- `patchbay/empty/card`, `patchbay/empty/title`, `patchbay/empty/desc`, `patchbay/empty/starters`
- `patchbay/starter/synth`, `patchbay/starter/effect`, `patchbay/starter/midi` (registered by T2b `draw_button`)

Empty state layout follows `styles/tad.css`: card width min(460 logical px, 92% of overlay content width), border 1, padding 18 x 20, gap 12, shadow -3,3 popover flat; title 13 px IBM Plex Sans SemiBold uppercase; description 12 px IBM Plex Sans regular `ink_muted` with bold `TAB` and "27 Modules" (D3); starters in a three-column grid with 8 px gap, compact buttons (23.5 px high) with `keyboard`, `audio`, `midi` icons and primary/secondary variants. The zoom pill is bottom 12, left 14, padding 3 x 8, border 1, shadow -2,2 element flat, 8 px gap, micro 10 px text `N%` and `1:1` reset; its tooltip text matches the prototype's pan/zoom/Home/Tab/editor/Inspector hint and is drawn with the T2b `TooltipState` API.

One light stands at the top right, so every shadow falls to the bottom left. `draw_shadow` in `shell/ui/tad/shadow.h` draws them all from the `shadow` tokens.

All colours, fonts, shadows, strokes, radii, icon atlases and control drawing come from `shell/ui/tad` (`Theme`, `tokens.h`, `FontSet`, `IconAtlas`, `popups.h`, `TooltipState`); no prototype source is compiled or copied.

## T4a verification map

- Geometry and hit testing: `tests/ui/T4a/test_canvas.cpp` ("T4a geometry...").
- Zoom, LOD, fit: `test_canvas.cpp` ("T4a view...", "T4a LOD...").
- Layout, token pixels, empty state, starters, idle redraw: `test_canvas.cpp` ("T4a empty state...", "T4a idle redraw...").
- Pan, wheel/zoom, 1:1, Home, tooltip, marquee, click selection, header drag: `test_navigation.cpp`.
- Goldens (empty/small/stress light at 800x500 and 1344x756, 1x/2x; one dark small 800x500 1x) and the 100-Module frame check: `test_golden.cpp`, goldens in `tests/ui/T4a/golden/`.
- Baseline: `tests/ui/T4a/test_baseline.cpp`, `evidence/ui-v14/T4a/baseline.md`.
