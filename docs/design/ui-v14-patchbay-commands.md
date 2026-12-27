# T6a Patch Bay commands and undo

Headers: `shell/ui/patchbay/history.h` and `shell/ui/patchbay/commands.h` (namespace `pmo::ui`). Both are part of `pmo_patchbay`; no existing view, `PatchEditor`, `Patchbay` or `plugin_gui.cpp` was changed. The old Patch Bay remains the default until T6b switches the view.

## `PatchHistory`

```cpp
explicit PatchHistory(PatchEditor& editor, std::size_t limit = 60);

void record(std::string_view label);
bool group(std::string_view label, const std::function<void()>& body);
bool undo();
bool redo();

bool can_undo() const;
bool can_redo() const;
std::size_t undo_depth() const;
std::size_t redo_depth() const;
std::size_t limit() const;
std::string_view last_label() const;
void clear();
```

`record(label)` snapshots the current Patch before a top-level edit. Call it once before a user edit or gesture, then make the edit through `PatchEditor`. A drag that emits many `set_param` or `move_module` calls is one step because `record` is called once at gesture start. Recording again before any change relabels the pending step instead of adding a duplicate. A new record clears redo.

`group(label, body)` runs `body` and records one step only when the Patch changes. It is the convenience wrapper for code that edits through `PatchEditor` or `replace_patch` and wants no-op failures to leave no history entry and keep redo. Nested groups fold into the outer group; `record` inside a group is ignored. Calls that fail or produce no Patch change return `false` and leave history and redo untouched.

`undo()` restores the previous snapshot and pushes the current state onto the redo stack; `redo()` reverses that. Entries whose snapshot equals the current bytes (a cancelled gesture or a record before a failed edit) are skipped. `last_label()` names the step just undone or redone, for `UNDO: <LABEL>` / `REDO: <LABEL>` status messages. The default limit is 60 steps (61 edits drops the oldest); `clear()` empties both stacks.

Snapshots are full `Patch` objects plus the deterministic `save_patch()` text, so every editable field is covered: Modules and their `label`, `bypass`, `density`, Parameters, Choices, Mode `data`, positions, Cables and Cable Amounts, Exposed Controls and their optional fields, Patch `name`/`author`/`tags`/`notes`/unknown keys, Patch Settings, and unknown keys at every level. Undo all followed by redo all is byte-identical to the starting and final Patches. Legacy Patches load and save unchanged through the round trip.

### Restore path and audio behaviour

Restore compares the current and target Patches and applies the smallest sufficient path through `PatchEditor`:

- Parameters, Choices, positions, density, Mode `data` and Cable Amounts that can be expressed through `PatchEditor` setters are applied with those setters. A Parameter-only step calls only `PatchEditor::set_param` (including Choice Parameters): no structure revision changes and only `Edit::Parameter` notifications fire, so the Shell's live path updates values without restarting or rebuilding the sound. Position and density steps notify `Edit::PatchOnly` and do not change the structure revision. Mode Table edits notify `Edit::Data`.
- Everything else (Modules added/removed, Cables added/removed or reordered, Exposed Control list/fields, bypass, names, Patch Settings, unknown fields, or a mixed change that cannot be expressed minimally) commits the target Patch through `PatchEditor::replace_patch_silently` and then notifies `PatchEditor::on_edit` once with the matching kind: `Exposed` when Exposed Controls changed (so Control Slots refresh), otherwise `Structure` when engine-relevant fields changed, otherwise `PatchOnly`. The Shell compiles and posts the schedule for `Edit::Exposed` as well as `Structure`/`Data`, so an Exposed Control change that accompanies a structural change (for example undoing deletion of a Module that carried an Exposed Control) still rebuilds the Engine; `tests/test_plugin_edits.cpp` verifies the sound returns and the host sees a dirty edit revision through the real CLAP plugin. This keeps the Shell's copy and Control Slots in sync on undo/redo of Inspector, Cables and Control Bay edits. Callers that need a whole-Patch replace use `replace_patch` only when they want its one `Edit::Loaded`; a silent replace is followed by the caller's own single matching notification.

Callers wrap edits with `record` or `group`; they do not need to know which restore path will be used. Inspector Parameter/expose/Control edits, Cable add/remove/amount edits and Control Bay slot edits are all covered by the same four operations.

### Restores, loads, host automation and live values

Undo and redo restore the full snapshot, including the value of any Parameter the host was automating when the snapshot was taken; the host's next automation event reasserts the live value. Every state load (Open, Starter, host state load) and every undo/redo restore resynchronises the host Control Slots and the Engine with the restored Patch, so Engine Parameters, Patch, saved state and host Slots agree. Bound slots take their value from the Exposed Control Parameter; `clap_slots` only supplies unmapped slots. When the restored Patch changes Parameters, the Engine copies the live state for continuity and ramps to the restored value with the existing Parameter ramp; per-note and global `PARAM_MOD` modulation and normal graph crossfades stay intact, so loading adds no click. Ordinary edits (Parameter edits, Structure/Exposed/Data edits, and Patch Settings edits even though they notify `Loaded`) keep live values. Parameter-only restores still send only `Edit::Parameter` and push the restored value plus the exposed slot; restored `PatchOnly` edits update exposed live values and slots without compiling; restored `Structure`, `Exposed`, `Data` and `Loaded` edits compile and post the schedule with live reset.

`Ctrl+Z` and `Ctrl+Y` are ignored while a drag is in progress, including a held Patch Bay move, Cable or knob drag, Inspector or Control Bay drag and a Grab move that is armed but not yet committed. The drag finishes normally as one undo step.

`V14PatchBay` attaches its `PatchHistory` to the Patch Bay, Patch menus, Inspector, Control Bay, Chrome App, Patch Settings binding, Mode Table editor and Wavetable picker.

## `PatchCommands`

```cpp
explicit PatchCommands(PatchEditor& editor, PatchHistory& history, PatchBay* bay = nullptr);

void set_bay(PatchBay* bay);
void set_on_toast(std::function<void(std::string_view)> handler);
const std::string& message() const;

uint32_t add_module(std::string_view type, double x, double y);
CloneResult duplicate(const std::vector<uint32_t>& ids, double dx = 32, double dy = 32);
CloneResult duplicate_selected();
CloneResult alt_clone(const std::vector<uint32_t>& ids);
CloneResult alt_clone_selected();
bool copy(const std::vector<uint32_t>& ids);
bool copy_selected();
CloneResult paste();
bool has_clipboard() const;
bool delete_modules(const std::vector<uint32_t>& ids);
bool delete_selected();
bool auto_arrange_all(double spacing = 50.0);
bool auto_arrange(const std::vector<uint32_t>& ids, double spacing = 50.0);
bool auto_arrange_selected(double spacing = 50.0);
bool grab_selected(CanvasPoint screen);
void load_starter(StarterPatch kind);
bool undo();
bool redo();
```

`CloneResult` has `clones` and `originals` in Patch order. All commands work on the real Registry and real `PatchEditor` data; types are real `ModuleInfo::type` ids (`string` and `midi_out` are absent, so they cannot be added), labels come from `ModuleInfo::label` plus the same-type count, and parameters/data/density/bypass are copied from the source Module. Clones receive fresh ids (max existing id + 1 onwards) and their positions are offset; `duplicate` and `paste` go to a free place close to the originals, on the 24 px grid while snap is on (`placement.h`); `alt_clone` uses `0,0` so the following drag moves only the clones and the whole Alt-drag is one undo step.

`copy` captures the selected Modules and every Cable whose both endpoints are in that group (external Cables are excluded). `paste` creates new ids for the Modules, rewires only those internal Cables to the new ids (amounts, order and any unknown fields preserved), updates the clipboard to the new group so repeated paste goes on from there, and leaves Cables to outside Modules untouched. `delete` removes selected Modules plus their Cables and Exposed Controls from `PatchEditor`.

`auto_arrange_all` follows the prototype's tier layout over real `module_box_size` geometry: feedback Cables are found from the real graph order, Voice Mix downstream Modules plus every Audio Out form the lower tier, layers become columns, and positions are rounded to the 24 px grid (4 px with snap off) using spacing 50 (the prototype default; v14 has no Layout Spacing control). `auto_arrange_selected` lays out two or more selected Modules inside their existing origin and leaves other Modules untouched. `grab_selected` records `GRAB MOVE` and starts `PatchBay::start_grab_selected`; Enter/left click commits through the canvas, Escape/right click cancels without a history entry. `load_starter` installs itself as the `PatchBay` starter callback, records `LOAD STARTER SYNTH|EFFECT|MIDI`, loads T4a's real starter Patch, and reports `LOADED <NAME>`.

When a `PatchBay` is attached, commands update its selection (new/clone ids selected, deleted ids removed) and route starter button clicks through `load_starter`. Status messages are uppercase and delivered through `set_on_toast`; `message()` holds the latest one. `undo`/`redo` report `UNDO: <LABEL>` / `REDO: <LABEL>` and do nothing when no step is available.

## Tests and evidence

`tests/ui/T6a/` holds the test-first command/history tests, fixtures generated by `make_fixtures.py` from the project's real Module directories and real Patch JSON, and reviewed goldens under `tests/ui/T6a/golden/`. Evidence lives in `evidence/ui-v14/T6a/` (API copy, reviewed goldens, red/gate logs, 100-Module arrange and frame numbers).
