# Joined b/ui-5 review

Commit `7105bb7` (source fix `9fa72a1`) joins C2, T4b, T5, T7, T9a, T10 and T6a.

## Notifications

`restore_state` now commits through `replace_patch_silently` and sends exactly one matching `on_edit` kind; the strict T6a non-Parameter test still checks `events.size() == 1`. All callers were checked:

- `history.cpp`: silent replace plus one own notification.
- `commands.cpp` add-label update: silent replace plus one `PatchOnly` notification (Module label is presentation only).
- `commands.cpp` clone append: silent replace plus one `Structure` notification.
- `commands.cpp` starter load: removed the second manual `Loaded`; `PatchBay` default starter uses loud `replace_patch`, which now sends the one `Loaded`.
- `patchbay.cpp` default starter: loud `replace_patch`, one `Loaded`, no extra.
- `shell/plugin.cpp` silent calls are the Shell syncing its own document (`load_patch_state`, slot sync, save, activate, timer, factory default) as documented in `docs/window.md`; they are not standalone edits and send no separate notification.

## Edit::Exposed and plugin undo

`tests/test_plugin_edits.cpp` adds a real CLAP plugin test (live probe `editor` handle, added to `pmo_live_probe_t`): a VCA on the audio path carries an Exposed Control, deleting it silences the output, and `PatchHistory::undo` restores the sound and advances `edit_revision` (host dirty state). It passes with the single `Edit::Exposed` notification because `Shell::apply_editor_edit` updates slots and compiles/posts the schedule for `Exposed`; no plugin code fix was needed. Red evidence before the notification fix: `red-joined.txt` (`test_commands.cpp` duplicate expected 1 event got 2, `test_history.cpp` non-Parameter restores expected 1 event got 2).

## T5 junction check

`build/prototype/app/graphEngine.js:334-345` builds junctions only from non-feedback Cables (`if (info.cable.feedback) return;`). Running `routeAllCables` on the `crossing_feedback.json` geometry returns no junction at the feedback branch (x=512 world = x=790 y=204 in the 1344x756 1x golden); the prototype has no dot there. Per the instruction to add the dot only if the prototype has it, T5 and its goldens were left unchanged.

## Refreshed goldens (reviewed before copy)

- `T4b`: 4 `boxes_multi_density_light_*` images. Only Drive/Noise control interiors changed (bbox x299..464, y151..443 at 800x500), from the joined T4b shared Parameter format/compact value entry updates; boxes, pins, headers and error state unchanged. All fit at both sizes/1x/2x without clipping or overlap.
- `T6a`: all 9 command goldens. T5 now draws Cables, junction dots and selected-Cable highlight over the Patch Bay (cables visible in arranged/pasted pages, selected cloned VCA/Voice Mix Cable in accent); boxes, selection brackets, toolbar and toast unchanged in layout, all inside the viewport and non-overlapping.
- `T9a`: 9 controlbay goldens (macro/grid/long/dark). Only the DADSR Envelope sustain segment changed: T10 draws the horizontal sustain bar solid between decay and sustain nodes instead of leaving a dashed gap (27-575 changed pixels depending on size); layouts, labels, knobs and toasts unchanged and clean.
- T4a, T5, T4b small/stress and T4b dark goldens unchanged and still pass.

## Gate (joined tree)

- `ctest.txt`: full Release `ctest -j 3`, 172/172 passed, 295.24 s.
- `asan.txt`: `test_ui_T6a` 19/19 (2417 assertions), `test_plugin_edits` 5/5 (3485), `test_ui_T4b` 19/19 (111728), `test_ui_T9a` 13/13 (45709), no sanitizer reports; 100-Module T6a medians 1.95 ms arrange and 0.177/0.259 ms frame under the 40 ms guard.
- `clap-validator.txt`: 44 run, 36 passed, 0 failed, 0 warnings, 8 skipped.
- `pc-check.txt`: `scripts/agents/pc-check t/ui-t6a` on `7105bb7`: success, build 111 s, test 533 s; Linux `t6a_arrange_100` 0.4669 ms, `t6a_frame_100` 0.0724 ms (800x500), 4 ms budget.
