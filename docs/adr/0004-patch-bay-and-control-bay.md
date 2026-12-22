# Two minimalist views: Patch Bay and Control Bay with Exposed Controls

The UI is deliberately plain: a plugdata/Pure Data-style Patch Bay (slightly larger, clearer boxes) for building Patches, and a Control Bay that shows only the Parameters the user promoted as Exposed Controls, as simple sliders. This follows Blender Geometry Nodes' Group Inputs. We rejected custom per-instrument panels and visualizers (deferred, ADR-0002) because a modular graph would otherwise multiply UI code.

## Amended 2026-12-21: the TAD prototype

The owner approved this direction for the TAD v2.0 prototype (`design/DESIGN_CHECKLIST.md`). It replaces the "simple sliders" and "no custom panels or visualizers" above:

- **Module boxes** have three densities. `EXP` shows the Main Parameters and, where it helps, an interactive graphic such as the envelope editor. `CMP` shows the Main Parameters as small controls. `MIN` shows the title and the ports. Every Parameter is always in the Inspector.
- **Large editors** (the Mode Table, the wavetable picker, the Compressor's bands, a future multi-operator FM editor) open by double-clicking the Module, which replaces the Patch Bay canvas with the editor, like entering a sub-patch, with a path bar back to the Patch. No separate windows. Patch Settings are an Inspector tab.
- **Visualizers** (level meters, scopes, spectrograms) are allowed later. Layouts leave room for them; output meters come first.
- **The Control Bay** places Exposed Controls itself; the user chooses the group and the widget, not positions.
- One-click timbre switches such as `WOODEN` or `METALLIC` are dropped for now.
