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

`clap.gui`: `is_api_supported` accepts only the platform API (`cocoa`, `win32` or `x11`) and not floating windows; `get_preferred_api` reports it. `create` constructs the per-instance state. On Windows and X11 it registers a 16 ms timer through the host's `clap.timer-support` if present; on macOS it never does (see "The Mac view"). `set_parent` calls `puglSetParent` and then `puglRealize`. `show` calls `puglShow(..., PUGL_SHOW_RAISE)`. `destroy` shuts down ImGui/OpenGL and unregisters the host timer if there is one. `get_resize_hints` allows both axes; `adjust_size` floors at 900x600.

### The Mac view

`pmo_mac_view.mm` puts one NSView of ours (`PMO_pmorchestra_HostView`) between the host's view and pugl's. pugl itself stays unmodified.

- **Timer.** The view owns a 16 ms NSTimer in the common run loop modes, started by `set_parent`. The standalone and AUv2 refuse host timers, VST3 runs them only while the component is active, and AUv2 never calls `show`, so neither may be needed for drawing. Each tick drains returned schedules, syncs the Control Slots, draws if something changed, and asks the host for `on_main_thread` only when work waits for it.
- **Size.** The view fills its parent and follows the parent's frame. pugl's view gets autoresizing instead of Auto Layout, whose intrinsic size would pull it back to its first size. `set_size` gives the exact size at the top left when the parent has another size. pugl's hover area is refreshed on every change of size or window.
- **Scale.** Read from the view, again when the view enters a window, when the backing changes and on every tick.
- **Keys the DAW would take.** While the focus is in our view, on the window itself or on a host view around ours, we claim Control with Z, Shift+Z, Y, X, C, V, D, A, S, Shift+S and O. Each acts once, in the plugin only. Every Command chord goes on to the host, and so does every other key; the one exception is Command with A, C, V, X and Z while one of our text fields is edited, which act on the text, as does Shift+Command+Z. A Command chord that no menu took reaches our view as a plain key event, and we hand it up to the host's view around ours before pugl sees it, because the host may close our window meanwhile. The standalone claims the same chords with Control and with Command. `shell/ui/tad/shortcut_keys.h` holds the same rule for the interface, whichever way ImGui names the two keys, and the menus show Command only in the standalone on a Mac. The bays switch with plain 1, 2 and 3 only, because macOS may use Control and a digit for its Spaces. A host that takes a key in `sendEvent:` gives it to nobody else: REAPER does so with every key while its own main window has the keys, and with Space unless a view from the first responder upwards is an `NSTextField` or `NSTextView`. So while one of our text fields is edited, our host view answers `isKindOfClass:` for `NSTextView` with yes, but only to REAPER's own function `Mac_IsWindowTextField`, found by the return address. That function only passes the answer on. AppKit, other plugins and the rest of REAPER get no, because they might send text view messages that our view does not have. If a later REAPER asks in another way, Space starts its transport again and nothing else changes.
- **Laptop Keys.** In the standalone only, `laptop_keys.cpp` turns keys into notes by their place on the keyboard, not their letter: the A row plays white keys from C4, the row above black keys, Z and X change the octave, C and V the velocity. LAPTOP KEYS in Settings, under AUDIO & MIDI, and Control+K turn them on and off, and Escape turns them off once nothing else is open. While they are on, the header shows the lowest note as a small mark, such as KEYS C4; while they are off it shows nothing. While they are on, letters do nothing else; digits, Tab, arrows, Delete and every chord still work, and a text field always takes its keys. The notes go through `LiveNotes` (`core/include/pmo/live_notes.h`), a queue without locks or allocation, and enter the audio block where MIDI notes do. Each key ends the note it began, also after an octave change. All held notes end when the keys are turned off, Command is pressed (macOS then sends no key up), the window loses the keys, a menu or a window resize takes the events, the window hides or the app quits. If the queue is ever full, a lost note end becomes one end for all notes. Notes played while no audio runs are dropped.
- **Host undo.** Every edit marks the host's state dirty, once per drag. REAPER makes an undo point from that in CLAP and VST3, but not in AUv2, so there (`au_host_undo.mm`, bundle id `com.cockos.reaper` only) an empty gesture on the first Parameter follows each edit. While REAPER loads a state we send no Parameter value changes, because it would record them as a new edit and lose its redo.
- **Standalone menu.** While the window is open, Open and Save As in the File menu call us instead of clap-wrapper's `.cwstream` dialogs, and a Save item is added. They arrive in the interface as Command+O, Command+Shift+S and Command+S; the interface decides what they do.
- **Standalone Edit and View menus.** Edit has Undo, Redo, Cut, Copy, Paste, Duplicate and Select All; View has Enter Full Screen (Ctrl+Cmd+F). The Edit items drive the same shortcuts, so they also work in a text field.

### Window size

`window_size.h`: default 1280x800, never larger than the screen when it opens, minimum 900x600. If a host still makes the window smaller, the shell asks it once for the minimum through `request_resize`. A size that has held for 0.4 s is written to `window.json` beside the settings file, one entry for the standalone and one for the plugin. It is also written at once on hide, destroy, entering full screen and quitting the app. Only sizes the user gave are kept, never:

- a full screen size;
- a size below the minimum, or one where our view is larger than the host's frame;
- a size we chose ourselves: the opening size, or the minimum we asked a host for, until the window has had another size.

### Audio changes with an open window

Deactivating, activating, and sample-rate or block-size changes leave the window open and working in every format. clap-wrapper's AUv2 `Cleanup()` destroys the editor when it runs on the main thread; `shell/CMakeLists.txt` compiles a copy of `wrapasauv2.cpp` with that condition changed, and stops the configure step if a line it changes is not found exactly once. The view or the instance still closes the editor, whichever ends first.

pugl registers its drawing view for screen changes of every window in the process and never removes it. macOS may keep that view alive after the editor closed, and the next screen change then reached freed memory. `PluginGui::shutdown` therefore calls `mac_stop_notifications` before `puglFreeView`.

An AUv2 host may do this on another thread. The SDK holds the instance's recursive lock across every such call, but not across rendering, and `activate`/`deactivate` replace the Engine, the node cache and the editor's Patch, which our tick and drawing use. So the patched copy also hands that lock to the plugin (`shell/host_lock.h`), and every tick and every drawing tries it without waiting. When the host has it, the tick is skipped and the last frame is drawn again. There is no second lock, so no order in which two could deadlock. Render, SetParameter, ScheduleParameters and MIDI take no lock. REAPER also reads the latency on its render threads at every start and seek, so off the main thread an active instance answers that from an atomic (`shell/au_unlocked_latency.h`). The other calls that take the lock (Reset, GetParameter, Start, Stop and other properties) were only seen on REAPER's main thread. Answers of the file panels are kept until the next tick, so they run under the lock too. Input events only fill ImGui's queue and need no lock. Other formats give no lock: CLAP and VST3 make these calls on the main thread.

`clap.timer-support` (Windows and X11): `on_timer` calls `puglUpdate(world, 0)` and `puglObscureView(view)`, then drains returned schedules and retries a pending live compile. Drawing only happens in the pugl `EXPOSE` event; the host's main run loop presents it.

## Input and text focus

`pmo_imgui_pugl.cpp` maps pugl pointer, button, scroll, focus, key and UTF-8 text events to ImGui's event queue (`AddMousePosEvent`, `AddMouseButtonEvent`, `AddMouseWheelEvent`, `AddKeyEvent`, `AddInputCharactersUTF8`, `AddFocusEvent`). `ImGuiPuglInput` holds the state this needs:

- Modifiers come from every event, not only from modifier keys.
- macOS sends no key up while Cmd is held, so a key pressed with Cmd is released at once, and pressing Cmd releases the keys already held. A release is matched to its press by key code.
- On macOS a key repeat counts only if we saw its first press since the focus last came to us. A key held while a file panel closes therefore does nothing until it is pressed again.
- The pointer position is cleared when it leaves the view, or at the end of a drag that ended outside.
- `MouseWheel` and `MouseWheelH` are lines, 20 px of trackpad travel each, in the natural direction; positive H moves the content right.
- A click takes the keyboard focus. Changes of focus are also polled on every tick.
- macOS uses ImGui's Mac text behaviour, where Cmd reads as `KeyCtrl`, and the system clipboard.
- A pinch calls `V14PatchBay::pinch(x, y, factor)` in logical coordinates.

`PatchbayCanvas::draw` calls `ed::EnableShortcuts(!io.WantTextInput)`, so Delete and Ctrl shortcuts are disabled while a text field has focus.

## Live edits

`PatchEditor` emits an `Edit` after every mutation:

- `Parameter` edits go to the running Engine through `Engine::post_param` and `Engine::post_slot`, the same lock-free edit queue that carries Compiled Schedules, so the audio thread applies knob turns and schedules in the order they were made: a value from before an undo, redo, Open or host state load never applies after it, and one from after it always does. UI Parameter changes cost no allocation on the audio thread and take effect at the next Engine block. When the queue (1,024 entries, at most 64 schedules) is full, the shell keeps the newest value of each Parameter and Control Slot on the main thread; the audio thread requests a main-thread callback once it has made room, and the timer retries too. A restore discards those waiting values. The same edit updates the shell Patch document and the matching Exposed Control's slot value. Structure edits compile with Control Slot automation that has not reached the document yet.
- `Structure`, `Data` and `Exposed` edits copy the document, compile on the main thread with the Engine's `NodeCache` (unchanged Modules keep state), and post the new Compiled Schedule through `Engine::post_schedule`. The audio thread swaps it at a quantum boundary without freeing the old schedule; the main thread drains returned schedules. A data edit therefore swaps a Modal Mode Table or Wavetable pointer with the Module instance intact; Modal's 64-sample table ramp keeps the change below -40 dB of the present level.
- `PatchOnly` edits (position, Module label, Exposed Control label, group, widget, curve and visible) update the saved Patch without recompiling. The Exposed Control fields are set through `PatchEditor::set_exposed_group`, `set_exposed_widget`, `set_exposed_curve` and `set_exposed_visible`; setting widget or curve clears the matching raw unknown value.
- `set_cable_amount` edits every real Cable, Inlet or Parameter, emits `Structure`, and reaches the running Engine at the next block through the compiled schedule; the changed output signature gets the 2 ms swap correction so the Amount change has no click.
- `PatchEditor::replace_patch` emits `Loaded` and is the whole-Patch edit used by starter Patches; `PatchEditor::replace_patch_silently` is only for the shell syncing its own document (Control Slot sync, state save) and never notifies.
- GUI edits made while the plugin is inactive update the document only; `activate` compiles it.

`load_patch_state` replaces both the shell Patch and the editor document through `replace_patch_from_host`. Host Control Slot changes (CLAP `PARAM_VALUE`) remain in the slot atomics; the timer/tick and state save sync them into the document through `replace_patch_silently` and thus back into the views without overwriting notifying edits.

## Views

`PluginGui` draws a top bar with `view/patchbay` and `view/controlbay` buttons, a small read-only stereo output meter (`meter`, `meter/left`, `meter/right`) next to the view switch, the Patch Bay (`patchbay_.draw`), the Control Bay (`controlbay_.draw`) and overlay panels for Modal and Wavetable boxes. The meter is drawn by `shell/ui/output_meter/` from a `MeterFeed`: `shell/plugin_audio_ports_process.cpp` publishes each processed block's stereo peak and RMS into lock-free atomics, and `PluginGui::tick` requests a redraw only when the values change, so idle redraw still stops. A Modal box has a `data/open/<title>` button that opens the Mode Table editor; a Wavetable box has one that opens the Wavetable picker. The buttons are part of the box's parameter rows and only appear for those two Module types.

Inline Scope and Meter boxes (`shell/ui/graphics/scope_view.h`, `meter_view.h`, `tap_views.*`) read live data from `Shell::taps` (`TapHub`), bypassing `GraphicCache`. Each visible, expanded, non-bypassed box sets `TapSlot::watched` to `1`; scrolling away, hiding behind the Inspector, collapsing, bypassing, switching bays, loading another Patch, deleting the Module or closing/hiding the window sets it back to `0`. `PluginGui::tick` polls `PatchBay::take_graphics_pending`, which requests a frame only while a watched slot has new samples (or a Meter hold timer is counting down). A null `TapHub` draws the empty grid.

The Mode Table editor (Part 2, `docs/modetable_editor.md`) edits Table A or Table B of a Modal box through `PatchEditor::set_data`. It opens with the graph of the Modes and the tables by name; ALL NUMBERS shows the number table. All validation comes from `pmo::modetable::parse`, and wrapper documents `{table_a, table_b}` preserve the sibling table and other keys.

The curve editor (`shell/ui/editors/curve_editor.*`) serves EQ (`CURVE`) and Compressor (`BANDS`) in the same frame. It edits only Parameters, through `PatchEditor::set_param`. EQ: the four points move pitch and gain, the wheel over a bell changes its Q. Compressor: `curve/bands/1|3`, `curve/band/low|mid|high`, and two points on the band's curve that move the threshold sideways and the band gain up and down, the wheel changes the ratio. Every value also has a field `curve/field/<param>`; a text that is not a number is dropped. Tests: `tests/ui/T14b/`. All three editors stay beside the Inspector, close with Escape, U or their button, close when their Module is gone or another Patch is loaded, and only one is open at a time.

The Wavetable picker (`shell/ui/wavetable/`, Part 3, contract details in `docs/modules/wavetable.md`) lists all 37 shipped factory Wavetables from `factory_tables()` filtered by category: `wavetable/category/all|classic|keys|bass|winds|strings|synth|textures|generated`, with items named `wavetable/item/<name>`. Rows show a readable name (`table_name`) and a preview of the middle Frame; arrow keys move on and choose. The large wave and the strip `wavetable/frames` scrub the Frame Parameter, one undo step per drag. Picking one writes `{"factory":"<name>"}` through `PatchEditor::set_data`; generated names (`sine_to_saw`, `sine_to_square`, `pwm`, `harmonic_ladder`, `formants`, `stepped_triangle`, `sync_sweep`) and `akwf_*` names stay stable. The import field `wavetable/import_path` and `wavetable/import` parse a `.wav` or Surge `.wt` with `parse_wav`/`parse_wt` and write embedded `{"pcm16": base64, "frame_count": N, "frame_length": L}` data, never a file path and never Mip Levels (ADR-0018). A broken file shows the importer's message in `wavetable/message` and leaves the previous Wavetable in the Patch; files larger than 40 MiB are rejected before the file is read. `Wavetable::load` rejects an unknown factory name in a Patch at load with `wavetable: unknown factory Wavetable "<name>"`, and decodes embedded 16-bit PCM into Frames that rebuild Mip Levels at load. The offscreen test `tests/wavetable/test_wavetable_picker.cpp` (ctest `wavetable_picker`) drives category filtering, picking, saving, import round trips for `.wav` and `.wt`, broken-file handling, the 256-Frame size bound and golden screenshots `picker.png` and `import.png`.

## Patch files

The Preset Bay has `file/path`, `file/open`, `file/save` and `file/save_as`. Open reads the file, runs `PatchEditor::load` (`load_patch`), shows `load_patch`'s error in `file/message` and leaves the current Patch and Engine untouched when the document is invalid. A valid open replaces the Patch and, when active with the same block size, rate class and Polyphony, compiles with the NodeCache and swaps live; a settings change requests a host restart. Save writes `save_patch`'s canonical JSON, so save then open gives an identical document.

The file path and the saved text belong to the plugin instance (`shell/ui/file_state.h`), not to the window. A Patch counts as saved only if it equals what was last read from or written to its file. When the host loads another Patch, also one that differs only in Parameter values, the path is forgotten and the Patch counts as unsaved, unless this instance gave the host that very state before, as in a host undo: then its file and unsaved mark come back with it. If two different files gave the host the same text, the state cannot tell which one is meant, so no file is named and Save asks for a place. An empty Patch always counts as saved. The standalone also writes `session.json` beside the settings when it saves its state, and finds the path and the unsaved mark again at the next start. clap-wrapper saves the default Patch at every start before it loads the last state, so nothing is written before the first load or edit. If the file is missing or was changed by something else, it says so and counts the Patch as unsaved.

A host load keeps pan and zoom if the state is one this instance gave to the host while the same Patch was open (`shell/patch_identity.h`), as in a host undo or redo. Any other host load, an opened file, a starter Patch and a new window fit the view.

Nothing ever asks to save. A click, Enter or an arrow key on a card of the Preset Bay loads it at once; so do Open and a new Patch. Each load is one undo step (`PatchHistory::load`) that brings back the earlier Patch, its file and its unsaved mark. Loading the same unchanged file again adds no step. When the list of steps is full, presets that were only looked at go first, so changed work stays the longest. A load never writes a file, and Save writes only to the file that is shown; with an emptied path field it asks for a place. Files are read by `read_patch_file` only, which refuses folders, files over 64 MB and files that are still in iCloud.

A factory preset cannot be changed, and its information says FACTORY. A Patch of your own can be locked in its information. The lock is the file's write permission, so the Finder and other programs see it too. A locked Patch cannot be overwritten or deleted from the app, and Save on it becomes Save As.

When the host sets a state, `PatchIdentity` finds the file that belongs to it. A text that Patches of different files gave names none of them, unless it is the latest state of the current Patch, so Save then asks for a place.

## Whole screen pixels

`shell/ui/tad/fill.h` is the one place that puts boxes, outlines, lines and shadows on whole screen pixels. An edge goes to the nearest pixel. A line gets its width in whole pixels, at least one, wherever it falls, so all four sides of an outline are equal at every UI Scale and Spacing. Every view draws through it; ImGui's own frame borders are off, because they are blurred. `tests/ui/T15/test_even_lines.cpp` checks every scale from 75 to 200 at 1x and 2x.

## Cables in the Patch Bay

One Cable per Inlet and per Parameter (ADR-0014). `plan_cable_drop` (`shell/ui/patchbay/cable_drop.h`) decides what a drop would do; the drawing, the label at the port and the drop itself all use its answer.

- On a used port the new Cable replaces every Cable there, in one edit (`PatchEditor::replace_cables`) and one undo step. While dragging, those Cables are faded and dashed and the label says what goes.
- On a Module, not on a port: first a free Inlet with the Outlet's name, then the first free Inlet that does not copy another one, then any free Inlet. Never a Parameter, and never a used Inlet. Without a free one nothing changes and a message says so.
- A Cable carried back to its own port or Module, or drawn again between the same ports, changes nothing and makes no undo step.
- Patches saved with several Cables on one port load, sound and save as they are, with the count beside the port. `PatchEditor::add_cable` still adds, and the live MCP tools load a Patch as given.

## Control Bay at large UI Scale

All of the Control Bay's layouts and its Performance Deck keep every control in reach from 75 to 200 percent. Two groups that do not fit beside the glyph lose it, then stand below each other and scroll. Where even the deck does not fit, the Control Bay alone is drawn at the largest scale that does.

## Knobs

A press that moves at most 2 px is a click and changes nothing, so a double click resets in one undo step.

A click on a knob, slider or value never changes it. A drag moves it from where it is: 200 logical pixels for the whole range, five times finer with Shift. A drag along a horizontal slider follows the pointer.

## Idle redraw

`tick()` calls `puglObscureView` only when something changed: input or a pugl configure event arrived, an editor revision changed, a text field has focus, or the post-input settle window (12 ticks) is finishing. With no input the window stops redrawing; the test checks zero extra frames over 30 idle ticks and measures the 60-Module frame budget (`60_modules best_us < 2000` in Release; ASan+UBSan builds use a 20 ms instrumentation guard).

## Test host hooks

`shell/gui/pmo_window_probe.h` defines `org.pmorchestra.window-probe/1`, a CLAP plugin extension used only by the test host: it exposes the last frame's named widget rectangles, direct ImGui event-queue injection, live ImGui context and GL object counters, rendered frame count, framebuffer read-back, display/framebuffer scale, swap interval, pugl class name, editor revisions, Parameter lookup, the editor message, last render nanoseconds and redraw request count. It exists so `tests/test_plugin_window.cpp` can drive the real window and assert on both model state and GL pixels; hosts do not call it.

`shell/gui/pmo_live_probe.h` defines `org.pmorchestra.live-probe/1`, a test-only extension with `edit_param`, `read_param` and `edit_revision` that routes edits through `PatchEditor::set_param` exactly as the Patch Bay does, plus `set_exposed_group/widget/curve/visible`, `set_cable_amount` and `load_starter` that route through the same PatchEditor setters and starter Patch path, and an `editor` handle used only by the history/undo integration test. The headless live MCP host (`tests/mcp/test_live_host.cpp`, ctest `mcp_live`) and `tests/test_plugin_edits.cpp` (ctest `plugin_edits`) use it; hosts do not call it.

The test host creates an NSWindow and NSView, calls the CLAP gui extension `create`, `set_size`, `set_parent`, `show`, loads a fixture Patch, fires the Mac view's timer method by hand (the cases in `window_input_cases.cpp` let the real run loop do it), and reads the front GL framebuffer to PNG. Test output goes under `build/oc/tests/evidence/50/`; the tracked `evidence/50/` files are copied from there explicitly, so ctest never writes source-tree evidence. `window.png` is the GL read-back and `window-offscreen.png` is the same Patch through the offscreen harness. `patch-bay.png` is the plugin-window capture of `tests/window/fixtures/patch-bay.json`, a Patch of production Modules only, with all nine typed boxes checked for ink, window bounds and pairwise non-overlap; its tracked README copy is `docs/images/patch-bay.png`. The output-meter test writes `meter_window.png` under `evidence/59/` and checks that the meter bars change pixels when the running Engine produces sound, while the offscreen `tests/ui/test_meter.cpp` checks placement, stereo channel layout and feed clearing. The injected-edit test plays the note before the drag, so the bit-identical prefix contains sound, and compares with a separate render without the edit: the first difference is within two blocks of the edit and the saved state equals `tests/window/expected_edit_patch.json`. The live Parameter test compares the edited render bit for bit against the Engine Slot render with the same event block and value; removing `push_live_param` fails it.

The test fixture's String is the test-only `t_string` Module registered by `tests/window/window_test_modules.cpp`: it keeps the window tests independent of the production String Module. Part 1 proves the Strike Outlet to String Inlet drag with the same Inlet/Outlet shape and label.

## Validators and third party

`pugl` is listed in `THIRD_PARTY.md` with its pinned commit; `third_party/imgui/VENDORED.txt` records the added OpenGL3 backend. `evidence/50/` holds the validator logs (`clap-validator`, VST3 `validator`, `auval -strict`), the ctest log, the test-host log and the WAV/PNG evidence.
