# Old Patch Bay functions and their new places

The old `pmo::ui::Patchbay` (node-editor canvas) remains compiled and is the default under `PMO_UI_V14_CHROME=OFF`. Under `PMO_UI_V14_CHROME=ON`, `V14PatchBay` draws the TAD Patch Bay from T4a/T4b/T5/T6a/T6b and the T7 Inspector replaces the old inline Parameter rows. This is the function-by-function mapping.

| Old Patch Bay function (legacy `shell/ui/patchbay/patchbay.cpp`) | New place |
| --- | --- |
| Toolbar `Palette` button and grouped list of Registry Modules | `Tab` or canvas right-click `ADD MODULE...` opens the T2b searchable Add-Module modal over the real Registry and palette groups; the same modal filters to compatible Modules on an empty wire drop (`ADD & CONNECT`). |
| Toolbar `Save` writes canonical Patch JSON | Top bar `SAVE` (`file/save`) in the T3 Chrome `App::save_file`, atomic write through `file_write.h`; its label/button remains in the legacy fallback. |
| Module box title, inlets/outlets and Parameter rows drawn by node editor | T4a/T4b TAD Module boxes and Parameter controls on the T5 routed Cable canvas; stale/hidden Modules never appear. |
| Parameter sliders, Choice combos, Fine tapers and Ctrl+click typed entry | T4b EXP/CMP box controls (knob, slider, dropdown, switcher, stepper, compact typed readout) and the T7 Inspector Parameter table with drag, reset, keyboard and typed entry. |
| Parameter right-click `Expose` / `Unexpose` menu | T7 Inspector `CONTROL: EXPOSE TO CONTROL` checkbox and Control Inspector remove/visible controls; expose/unexpose now undo through `PatchHistory`. |
| Module header `x` delete button | Module context menu `DELETE` and Backspace/Delete/X shortcuts through `PatchCommands::delete_modules` (removes Cables and Exposed Controls, one undo step). |
| Module moving/re-patching via node editor | T4a canvas header drag + T6b `G` grab; T5 Cable drag/detach/re-patch/release on empty for Add & Connect; all undoable through `PatchHistory`. |
| Modal `Table A...` button | T4b editor mark, Module context menu `OPEN MODES EDITOR`, Inspector `OPEN MODES EDITOR (I)`, header double-click or `I` open the real `ModeTableEditor` (Table A); `U` closes it. |
| Modal `Table B...` button | The same `ModeTableEditor` window opened from the new view; its `Table B` button switches to Table B. T13 later replaces the floating window with the in-bay frame while keeping both tables. |
| Wavetable `Wavetable...` button | T4b editor mark, context menu `OPEN TABLE EDITOR`, Inspector open-editor, header double-click or `I` open the real `WavetablePicker`; category/pick/import remain in the picker (T14a later replaces the frame). |
| Cable right-click popup with Cable Amount input and `Delete Cable` | T7 Inspector Cable state (`CABLE AMOUNT` tick slider and `DISCONNECT CABLE`), T6b Cable context menu (`INSPECT CABLE (×AMOUNT)`, `DISCONNECT CABLE`), double-click Cable or Backspace/Delete/X; undo through history. |
| Cable create/delete via node editor links | T5 drag create/detach/re-patch, double-click disconnect, Cable context menu, port context menus (`DISCONNECT ...`, `DISCONNECT ALL`), Delete/X; one undo step per gesture. |
| Bottom message line showing PatchEditor message | T3 alert banner and top bar toast (`App::show_alert`, `App::show_toast`) receive lengths/errors and status messages (`ADDED`, `PASTED`, `DELETE`, `UNDO:`, etc.). |
| Old file bar Open/Save and view buttons | T3 top bar Open/Save/unsaved dot (with `App::set_history` making a successful Open one undo step and failed Open history-free); legacy file bar stays under the OFF flag until T16. Old Control Bay remains until T9b. |
| Empty canvas and start working | T4a empty card with three real starter Patches (`SYNTHESIZER`, `AUDIO EFFECT`, `MIDI TOOL`) loaded through `PatchCommands::load_starter`, one undo step. |
| Session Module error display | T4b error state (`set_module_error`/`clear_module_error`); the Module context menu offers `SIMULATE MODULE ERROR` / `CLEAR ERROR STATE` without saving it. |

Bypass menu entry and the `D` shortcut are intentionally absent in T6b; `PatchBay::set_module_menu_extension` lets T17 append Bypass to the Module menu without changing the builder.
