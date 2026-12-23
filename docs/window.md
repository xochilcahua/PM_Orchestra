# Plugin window and live edits

Contracts of the plugin GUI in `shell/gui/` (ticket #50 Part 1). The Engine is in `docs/engine.md`; the offscreen views in `shell/ui/` and their harness are in `shell/README.md`.

## pugl and OpenGL

`third_party/pugl/` vendors pugl 0.7.1 at `a008cb5a53f9d89af02f8899ad76cb9d4635869d` (ISC, `VENDORED.txt`). `pmo_pugl` builds `common.c`, `internal.c` and the current platform files: `mac.m`/`mac_gl.m` on macOS, `win.c`/`win_gl.c` on Windows, `x11.c`/`x11_gl.c` on X11. The recipe is the research §1.4:

- `PUGL_CONTEXT_VERSION_MAJOR=3`, `MINOR=2`, `PUGL_OPENGL_CORE_PROFILE`, `PUGL_DOUBLE_BUFFER=1`, `PUGL_RESIZABLE=1`, `PUGL_SWAP_INTERVAL=0`; macOS maps this to a 3.2 core NSOpenGLView that reports OpenGL 4.1.
- Hidden visibility on pugl, Dear ImGui, imgui-node-editor, the OpenGL3 backend, the GUI libraries and the shell implementation. `clap_entry` is the only shell entry point exported from the CLAP bundle.
- The five Objective-C classes pugl defines are compiled with the prefix `PMO_pmorchestra_`: `PuglWrapperView`, `PuglWindow`, `PuglOpenGLView`, `PuglApplicationDelegate`, `PuglWindowDelegate`. The world string `PUGL_CLASS_NAME` is `PMO_pmorchestra`. Two plugins in one process therefore cannot collide with another pugl user.

Each plugin instance owns one `PuglWorld` (`PUGL_MODULE`), one `PuglView`, one `ImGuiContext` and one node editor context. `ImGui::SetCurrentContext` is called on every entry from the host or pugl callback. `imgui_impl_opengl3` is initialized in the `PUGL_REALIZE` event while pugl has the GL context current, and shut down in `gui destroy` inside `puglEnterContext`. The vendored OpenGL3 backend uses a process-global loader; `shell/gui/pmo_gl_tracker.cpp` reloads and re-wraps it before a NewFrame or shutdown so a second instance closing cannot strand the first. The same wrapper counts live GL textures, buffers, programs, shaders, vertex arrays and samplers for the leak test.

HiDPI uses the pugl scale factor: `CONFIGURE` gives framebuffer pixels and `scale`; `io.DisplaySize` is logical size (`pixel / scale`) and `io.DisplayFramebufferScale` is `scale`. Pugl event coordinates are pixels and are divided by `scale` before entering ImGui. CLAP `get_size`/`set_size` use logical pixels for the `cocoa` API. `set_scale` is ignored on `cocoa`; on `win32`/`x11` it replaces the scale.

## CLAP extensions

`clap.gui`: `is_api_supported` accepts only the platform API (`cocoa`, `win32` or `x11`) and not floating windows; `get_preferred_api` reports it. `create` constructs the per-instance state and registers a 16 ms timer through the host's `clap.timer-support` if present. `set_parent` calls `puglSetParent` and then `puglRealize`. `show` calls `puglShow(..., PUGL_SHOW_RAISE)`. `destroy` shuts down ImGui/OpenGL and unregisters the timer. `get_resize_hints` allows both axes; `adjust_size` floors at 320x200.

`clap.timer-support`: `on_timer` calls `puglUpdate(world, 0)` and `puglObscureView(view)`, then drains returned schedules and retries a pending live compile. Drawing only happens in the pugl `EXPOSE` event; the host's main run loop presents it.

## Input and text focus

`pmo_imgui_pugl.cpp` maps pugl pointer, button, scroll, focus, key and UTF-8 text events to ImGui's event queue (`AddMousePosEvent`, `AddMouseButtonEvent`, `AddMouseWheelEvent`, `AddKeyEvent`, `AddInputCharactersUTF8`, `AddFocusEvent`). `PatchbayCanvas::draw` calls `ed::EnableShortcuts(!io.WantTextInput)`, so Delete and Ctrl shortcuts are disabled while a text field has focus.

## Live edits

`PatchEditor` emits an `Edit` after every mutation:

- `Parameter` edits go to the running Engine through `Engine::post_param` and `Engine::post_slot`, the same lock-free edit queue that carries Compiled Schedules, so the audio thread applies knob turns and schedules in the order they were made: a value from before an undo, redo, Open or host state load never applies after it, and one from after it always does. UI Parameter changes cost no allocation on the audio thread and take effect at the next Engine block. When the queue (1,024 entries, at most 64 schedules) is full, the shell keeps the newest value of each Parameter and Control Slot on the main thread; the audio thread requests a main-thread callback once it has made room, and the timer retries too. A restore discards those waiting values. The same edit updates the shell Patch document and the matching Exposed Control's slot value. Structure edits compile with Control Slot automation that has not reached the document yet.
- `Structure`, `Data` and `Exposed` edits copy the document, compile on the main thread with the Engine's `NodeCache` (unchanged Modules keep state), and post the new Compiled Schedule through `Engine::post_schedule`. The audio thread swaps it at a quantum boundary without freeing the old schedule; the main thread drains returned schedules. A data edit therefore swaps a Modal Mode Table or Wavetable pointer with the Module instance intact; Modal's 64-sample table ramp keeps the change below -40 dB of the present level.
- `PatchOnly` edits (position, Module label, Exposed Control label, group, widget, curve and visible) update the saved Patch without recompiling. The Exposed Control fields are set through `PatchEditor::set_exposed_group`, `set_exposed_widget`, `set_exposed_curve` and `set_exposed_visible`; setting widget or curve clears the matching raw unknown value.
- `set_cable_amount` edits every real Cable, Inlet or Parameter, emits `Structure`, and reaches the running Engine at the next block through the compiled schedule; the changed output signature gets the 2 ms swap correction so the Amount change has no click.
- `PatchEditor::replace_patch` emits `Loaded` and is the whole-Patch edit used by starter Patches; `PatchEditor::replace_patch_silently` is only for the shell syncing its own document (`load_patch_state`, Control Slot sync, state save) and never notifies.
- GUI edits made while the plugin is inactive update the document only; `activate` compiles it.

`load_patch_state` replaces both the shell Patch and the editor document through `replace_patch_silently`. Host Control Slot changes (CLAP `PARAM_VALUE`) remain in the slot atomics; the timer/tick and state save sync them into the document through `replace_patch_silently` and thus back into the views without overwriting notifying edits.

## Views

`PluginGui` draws a top bar with `view/patchbay` and `view/controlbay` buttons, a small read-only stereo output meter (`meter`, `meter/left`, `meter/right`) next to the view switch, the Patch Bay (`patchbay_.draw`), the Control Bay (`controlbay_.draw`) and overlay panels for Modal and Wavetable boxes. The meter is drawn by `shell/ui/meter/` from a `MeterFeed`: `shell/plugin.cpp` publishes each processed block's stereo peak and RMS into lock-free atomics, and `PluginGui::tick` requests a redraw only when the values change, so idle redraw still stops. A Modal box has a `data/open/<title>` button that opens the Mode Table editor; a Wavetable box has one that opens the Wavetable picker. The buttons are part of the box's parameter rows and only appear for those two Module types.

The Mode Table editor (Part 2, `docs/modetable_editor.md`) edits Table A or Table B of a Modal box through `PatchEditor::set_data`. It has Formula, List, Tables and File tabs, all validation comes from `pmo::modetable::parse`, and wrapper documents `{table_a, table_b}` preserve the sibling table and other keys.

The Wavetable picker (`shell/ui/wavetable/`, Part 3, contract details in `docs/modules/wavetable.md`) lists all 37 shipped factory Wavetables from `factory_tables()` filtered by category: `wavetable/category/all|classic|keys|bass|winds|strings|synth|textures|generated`, with items named `wavetable/item/<name>`. Picking one writes `{"factory":"<name>"}` through `PatchEditor::set_data`; generated names (`sine_to_saw`, `sine_to_square`, `pwm`, `harmonic_ladder`, `formants`, `stepped_triangle`, `sync_sweep`) and `akwf_*` names stay stable. The import field `wavetable/import_path` and `wavetable/import` parse a `.wav` or Surge `.wt` with `parse_wav`/`parse_wt` and write embedded `{"pcm16": base64, "frame_count": N, "frame_length": L}` data, never a file path and never Mip Levels (ADR-0018). A broken file shows the importer's message in `wavetable/message` and leaves the previous Wavetable in the Patch; files larger than 40 MiB are rejected before the file is read. `Wavetable::load` rejects an unknown factory name in a Patch at load with `wavetable: unknown factory Wavetable "<name>"`, and decodes embedded 16-bit PCM into Frames that rebuild Mip Levels at load. The offscreen test `tests/wavetable/test_wavetable_picker.cpp` (ctest `wavetable_picker`) drives category filtering, picking, saving, import round trips for `.wav` and `.wt`, broken-file handling, the 256-Frame size bound and golden screenshots `picker.png` and `import.png`.

## Patch files

The top file bar has `file/path`, `file/open` and `file/save`. Open reads the file, runs `PatchEditor::load` (`load_patch`), shows `load_patch`'s error in `file/message` and leaves the current Patch and Engine untouched when the document is invalid. A valid open replaces the Patch and, when active with the same block size, rate class and Polyphony, compiles with the NodeCache and swaps live; a settings change requests a host restart. Save writes `save_patch`'s canonical JSON, so save then open gives an identical document.

## Idle redraw

`tick()` calls `puglObscureView` only when something changed: input or a pugl configure event arrived, an editor revision changed, a text field has focus, or the post-input settle window (12 ticks) is finishing. With no input the window stops redrawing; the test checks zero extra frames over 30 idle ticks and measures the 60-Module frame budget (`60_modules best_us < 2000` in Release; ASan+UBSan builds use a 20 ms instrumentation guard).

## Test host hooks

`shell/gui/pmo_window_probe.h` defines `org.pmorchestra.window-probe/1`, a CLAP plugin extension used only by the test host: it exposes the last frame's named widget rectangles, direct ImGui event-queue injection, live ImGui context and GL object counters, rendered frame count, framebuffer read-back, display/framebuffer scale, swap interval, pugl class name, editor revisions, Parameter lookup, the editor message, last render nanoseconds and redraw request count. It exists so `tests/test_plugin_window.cpp` can drive the real window and assert on both model state and GL pixels; hosts do not call it.

`shell/gui/pmo_live_probe.h` defines `org.pmorchestra.live-probe/1`, a test-only extension with `edit_param`, `read_param` and `edit_revision` that routes edits through `PatchEditor::set_param` exactly as the Patch Bay does, plus `set_exposed_group/widget/curve/visible`, `set_cable_amount` and `load_starter` that route through the same PatchEditor setters and starter Patch path, and an `editor` handle used only by the history/undo integration test. The headless live MCP host (`tests/mcp/test_live_host.cpp`, ctest `mcp_live`) and `tests/test_plugin_edits.cpp` (ctest `plugin_edits`) use it; hosts do not call it.

The test host creates an NSWindow and NSView, calls the CLAP gui extension `create`, `set_size`, `set_parent`, `show`, loads a fixture Patch, fires the plugin's timer through the host `timer-support` callback, and reads the front GL framebuffer to PNG. Test output goes under `build/oc/tests/evidence/50/`; the tracked `evidence/50/` files are copied from there explicitly, so ctest never writes source-tree evidence. `window.png` is the GL read-back and `window-offscreen.png` is the same Patch through the offscreen harness. `patch-bay.png` is the plugin-window capture of `tests/window/fixtures/patch-bay.json`, a Patch of production Modules only, with all nine typed boxes checked for ink, window bounds and pairwise non-overlap; its tracked README copy is `docs/images/patch-bay.png`. The output-meter test writes `meter_window.png` under `evidence/59/` and checks that the meter bars change pixels when the running Engine produces sound, while the offscreen `tests/ui/test_meter.cpp` checks placement, stereo channel layout and feed clearing. The injected-edit test plays the note before the drag, so the bit-identical prefix contains sound, and compares with a separate render without the edit: the first difference is within two blocks of the edit and the saved state equals `tests/window/expected_edit_patch.json`. The live Parameter test compares the edited render bit for bit against the Engine Slot render with the same event block and value; removing `push_live_param` fails it.

The test fixture's String is the test-only `t_string` Module registered by `tests/window/window_test_modules.cpp`: the production String Module from ticket #35 is postponed to v2 and parked in `parked/string/`, so Part 1 proves the Strike Outlet to String Inlet drag with the same Inlet/Outlet shape and label.

## Validators and third party

`pugl` is listed in `THIRD_PARTY.md` with its pinned commit; `third_party/imgui/VENDORED.txt` records the added OpenGL3 backend. `evidence/50/` holds the validator logs (`clap-validator`, VST3 `validator`, `auval -strict`), the ctest log, the test-host log and the WAV/PNG evidence.
