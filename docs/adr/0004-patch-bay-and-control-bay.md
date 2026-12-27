---
status: accepted
---

# Two minimalist views: Patch Bay and Control Bay with Exposed Controls

The UI is deliberately plain: a plugdata/Pure Data-style Patch Bay (slightly larger, clearer boxes) for building Patches, and a Control Bay that shows only the Parameters the user promoted as Exposed Controls, as simple sliders. This follows Blender Geometry Nodes' Group Inputs. We rejected custom per-instrument panels and visualizers (deferred, ADR-0002) because a modular graph would otherwise multiply UI code.

## Amended 2026-12-21: the TAD prototype

The owner approved this direction for the TAD v2.0 prototype (`design/DESIGN_CHECKLIST.md`). It replaces the "simple sliders" and "no custom panels or visualizers" above:

- **Module boxes** have three densities. `EXP` shows the Main Parameters and, where it helps, an interactive graphic such as the envelope editor. `CMP` shows the Main Parameters as small controls. `MIN` shows the title and the ports. Every Parameter is always in the Inspector.
- **Large editors** (the Mode Table, the wavetable picker, the Compressor's bands, a future multi-operator FM editor) open by double-clicking the Module, which replaces the Patch Bay canvas with the editor, like entering a sub-patch, with a path bar back to the Patch. No separate windows. Patch Settings are an Inspector tab.
- **Visualizers** (level meters, scopes, spectrograms) are allowed later. Layouts leave room for them; output meters come first.
- **The Control Bay** places Exposed Controls itself; the user chooses the group and the widget, not positions.
- One-click timbre switches such as `WOODEN` or `METALLIC` are dropped for now.

## Amended 2026-12-24: three bays, with a Preset Bay

The owner asked for presets after the first test of the app, and for the file controls to leave the header. There are now three bays: Control Bay, Patch Bay and Preset Bay.

- **The Preset Bay** lists Factory Presets and the Patches of the Patch folder, with search, filters by category and tag, information, and loading by one click, an arrow key or Enter. The path field, Open, Save and Save As live there. The header keeps the Patch name, the unsaved dot, messages and the bay switcher.
- **Factory Presets are the project's gallery Patches** (`gallery/*/patch.json`), embedded at build time in every format, so none needs a file on disk. They are read-only: Save on one asks for a file. Categories come from the Patch's first tag; no author or category is made up.
- **The Patch folder is only read.** It is scanned in the background, four folders deep and up to 5,000 files. A file that is not a valid Patch is listed with the reason and cannot be loaded. Deleting asks first and moves the file to the Trash.
- **Loading a preset replaces the Patch**, so one undo brings the earlier Patch back with its file and its unsaved changes. Nobody is asked to save, neither here nor at Open, a new Patch or quitting (changed 2026-12-24 after the human's second test; before, a question stood in the way).
