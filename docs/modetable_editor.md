# Mode Table editor

Contracts of `shell/ui/modetable/` (ticket #50 Part 2). Modal and the Mode Table data model are in `docs/modules/modal.md`; the plugin window integration is in `docs/window.md`.

## Opening and tables

`ModeTableEditor::open(module, table)` takes a Modal Module id; `table` is 0 for Table A and 1 for Table B, and `modetable/table_a` / `modetable/table_b` switch. When Modal data is the `{table_a, table_b}` wrapper, every commit replaces only the selected key and keeps the other table and all unknown keys. When data is a bare table, Table A is the document itself and Table B lives in its sibling `table_b` key; choosing or importing another Table A keeps that `table_b`. A Modal without data shows the Harmonic table (32 Modes) that it plays. An empty Table B is shown as empty (`modetable/empty`), and `modetable/none` empties it.

The editor follows the Patch: undo, redo and outside changes reload the table, and the editor closes when its Module is gone or is no longer a Modal. Opening one editor closes the others. Escape, U and `modetable/close` leave it. Nothing asks about saving.

## Views and named widgets

The window opens in the graph view. `modetable/tab/tables` (GRAPH) and `modetable/tab/list` (ALL NUMBERS) switch.

- **Graph**: `modetable/graph` draws one bar per Mode with `mode_table_graphic` (`shell/ui/graphics/mode_table.h`): x is the pitch on an octave scale, height the level over a 60 dB span. A Fixed Mode stands at hz / 261.63, its place when Modal plays middle C. Modes beyond the Modes Parameter are muted, because they do not sound. `modetable/mode/<i>` names each bar and `modetable/readout` tells the values of the one under the pointer.
- **Dragging** a bar changes its level (up and down) or its ratio or hz (sideways); the first movement decides which, Shift is ten times finer. One drag is one undo step. Dragging a Mode of a Formula table turns the table into a list with `pmo::modetable::to_list`. Ratio stays within 0.01 to 1000, hz within 10 to 20000, and the sign of a gain is kept.
- **Tables**: `modetable/shipped/harmonic` and `modetable/shipped/<id>` for the 14 shipped tables, stored by value (ADR-0018), then `modetable/formula/series|bar|membrane|rect|chladni`. One click chooses, arrow keys move on and choose. Choosing the table in use changes nothing and records no undo step.
- **Below the graph**: `modetable/shape/sin|cos|none` for a list, or the settings of the Formula: `modetable/formula/count`, `step`, `power`, `B` (series), `ends/free` and `ends/clamped` (bar), `aspect` and `power` (rect), `power` and `b` (chladni). Defaults are count 32, bar ends free, series step 1, power 1, B 0, rect aspect 1, power 0.5, chladni power 2, b 2.1.
- **Files**: `modetable/import` reads and validates a Mode Table JSON document of at most 4 MiB, `modetable/export` writes `table_source_` as two-space JSON plus newline. `modetable/file_path` is there only when the system has no file panel. Unknown top-level and per-Mode fields are kept.
- **All numbers**: each Mode row has `modetable/ratio/<i>`, `modetable/hz/<i>`, `modetable/gain/<i>`, `modetable/t60/<i>`, `modetable/k/<i>` and `modetable/delete/<i>`. `modetable/add_mode` appends a Mode with ratio 1, gain 1, t60 1 and k = current count + 1; `modetable/add_fixed` appends a Fixed Mode with hz 440. Ratio and hz are separate fields, so typing the other key onto a Mode reaches the validator and shows its rejection. A Formula table shows its Modes as `modetable/preview/<i>` and `modetable/to_list` turns it into a list.
- `modetable/message` shows the validator's message from `pmo::modetable::parse` (prefixed by core) after any rejected edit. Every edit builds a candidate JSON document from the editor's source, calls `pmo::modetable::parse`, and commits only when it succeeds; the commit re-reads `PatchEditor::data_of` and merges the edited table into that live document, so sibling tables and unknown keys changed outside the editor survive. Typed values get no limits or repairs beyond that. On failure the stored table in the Patch and the editor's current table stay unchanged.

## Shipped data

`pmo::modetable::shipped_tables()` in `<pmo/modetable.h>` returns the ids and JSON of the shipped tables. Its source is generated at CMake configure time from `core/modetable/tables/*.json`, so the shipped data has one source and stays in `core/modetable/` as required by the ticket. `Json::parse` + `parse()` validate each entry in the editor.

## Patch integration and tests

Commits call `PatchEditor::set_data`, so every edit reaches the running Engine through the plugin window's live-edit path. `tests/modetable/test_modetable_editor.cpp` (ctest `modetable_editor`) drives the offscreen GUI harness by named widget rectangles and asserts on Patch JSON: the scripted session matches `tests/modetable/expected_session_patch.json` byte for byte and reloads to the same bytes; every formula matches `pmo::modetable::parse` and converts to an identical listed table; invalid input cases match the core error strings and leave the Patch unchanged; every shipped table loads by value; import/export preserves unknown fields; Table A/B wrapper edits stay separate; and screenshots `formula.png`, `list.png` and `error.png` compare with goldens at 2/255 tolerance. `tests/ui/T13/` tests the graph, dragging, undo, arrow keys, following the Patch, text that fits and the pictures in light and dark. Tests write under `build/oc/tests/evidence/42/`; the tracked `evidence/42/` files are copied explicitly.
