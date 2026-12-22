# core/

The Engine: graph, Compiled Schedule, voice Lanes. No CLAP or GUI dependencies.
`core/include/pmo/` holds the Lane types (`lanes.h`), the per-Lane `Rng` and `DenormalGuard`.

- `pmo/module.h`: the Module interface. Start here to write a Module; it states what the Engine guarantees.
- `pmo/module_instance.h`: the Engine's side of it (adapters that run either form over every Lane).
- `pmo/registry.h`: the Modules registered with `PMO_MODULE`.
- `pmo/patch.h`: Patch JSON format 1: the data model, load, validation and save.
- `testing/`: `ModuleRig` (`pmo/testing/module_rig.h`, CMake target `pmo_testing`), the seam for Module tests.
