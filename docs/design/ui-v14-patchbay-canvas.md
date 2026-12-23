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
- LOD thresholds: `ZoomLevel::Near` for `zoom >= 0.65`, `Mid` for `0.48 <= zoom < 0.65`, `Far` for `zoom < 0.48`. `zoom_level(zoom)` and `PatchBay::zoom_level()` expose this.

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

Selection gestures: marquee drag on the canvas background selects intersecting boxes (clear first unless Shift is held, then add); click selects one box (Shift toggles); click on empty canvas clears; dragging a selected box header moves all selected Modules with integer rounding and commits through `PatchEditor::move_module` on release; Escape cancels a drag.

## Drawing contract and registered names

`draw_canvas_grid` fills `bg_canvas` and draws 24 px minor lines in `grid_line` plus 96 px crossing arms (+/-4 px in world scaled by zoom) in `grid_crosshair`. `draw_placeholder_box` draws the flat 2,2 `shadow_offset`, `panel` fill, `border`, a 26 px `module_header_bg` header with `module_header_text` title, and (Near LOD only) a centred `ink_muted` `W x H` text. `draw_selection_brackets` draws accent corner brackets with `selection_bracket_offset + 1` offset, `selection_bracket_arm` arm and `selection_bracket` stroke. `draw_canvas_marquee` draws a translucent `shadow_offset` fill and dashed accent border.

Registered rectangles (via `pmo::gui::name_rect`):

- `patchbay/canvas`, `patchbay/grid`
- `patchbay/box/<module id>` and, at Near LOD, `patchbay/box/<module id>/size`
- `patchbay/marquee` while a marquee is active
- `patchbay/zoom_pill`, `patchbay/zoom_text`, `patchbay/zoom_reset`, `patchbay/zoom_tooltip` (while hovered)
- `patchbay/empty/card`, `patchbay/empty/title`, `patchbay/empty/desc`, `patchbay/empty/starters`
- `patchbay/starter/synth`, `patchbay/starter/effect`, `patchbay/starter/midi` (registered by T2b `draw_button`)

Empty state layout follows `styles/tad.css`: card width min(460 logical px, 92% of overlay content width), border 1, padding 18 x 20, gap 12, shadow 3,3 popover flat; title 13 px IBM Plex Sans SemiBold uppercase; description 12 px IBM Plex Sans regular `ink_muted` with bold `TAB` and "27 Modules" (D3); starters in a three-column grid with 8 px gap, compact buttons (23.5 px high) with `keyboard`, `audio`, `midi` icons and primary/secondary variants. The zoom pill is bottom 12, left 14, padding 3 x 8, border 1, shadow 2,2 element flat, 8 px gap, micro 10 px text `N%` and `1:1` reset; its tooltip text matches the prototype's pan/zoom/Home/Tab/editor/Inspector hint and is drawn with the T2b `TooltipState` API.

All colours, fonts, shadows, strokes, radii, icon atlases and control drawing come from `shell/ui/tad` (`Theme`, `tokens.h`, `FontSet`, `IconAtlas`, `popups.h`, `TooltipState`); no prototype source is compiled or copied.

## T4a verification map

- Geometry and hit testing: `tests/ui/T4a/test_canvas.cpp` ("T4a geometry...").
- Zoom, LOD, fit: `test_canvas.cpp` ("T4a view...", "T4a LOD...").
- Layout, token pixels, empty state, starters, idle redraw: `test_canvas.cpp` ("T4a empty state...", "T4a idle redraw...").
- Pan, wheel/zoom, 1:1, Home, tooltip, marquee, click selection, header drag: `test_navigation.cpp`.
- Goldens (empty/small/stress light at 800x500 and 1344x756, 1x/2x; one dark small 800x500 1x) and the 100-Module frame check: `test_golden.cpp`, goldens in `tests/ui/T4a/golden/`.
- Baseline: `tests/ui/T4a/test_baseline.cpp`, `evidence/ui-v14/T4a/baseline.md`.
