# Ticket C2: the API the tests need

Tests: `tests/module/test_bypass.cpp` (ctest `module_bypass`) and `tests/engine/test_engine_bypass.cpp` (ctest `engine_bypass`).

## `<pmo/engine.h>`

```cpp
class PatchEditor {
 public:
  bool set_bypass(uint32_t module, bool bypass);
};
```

`set_bypass` returns false and sets `error()` when the Module does not exist or its type cannot be bypassed. It otherwise sets the Module's optional `bypass` field, marks the Patch dirty, and the next `flush(engine)` swaps the schedule without cutting the sound: the changed Module crossfades over 5 ms per Voice, with equal-power gains, between its processed output and its bypass output. Returning from bypass prepares and resets the Module so no old tail remains.

## Compile rules

`PatchModule::bypass` absent or false compiles exactly as before. A true `bypass` on `note_in`, `audio_in`, `audio_out` or `voice_mix` fails `compile` with an error containing `cannot be bypassed`. A true `bypass` on a type with no documented bypass rule fails with an error containing `bypass`.

Bypassed Modules are not processed after the fade and have no `ModuleInstance`. Their Outlets carry the documented bypass table in `docs/module-interface.md`: stereo pass-through, mono to both stereo Outlets, or zero for signal sources and control sources.

## Test hooks

`PatchEditor::set_bypass` is detected through a C++20 concept in the tests, so the engine tests compile and fail at run time until the API exists. The per-Module table test requires a bypass row for every entry in `pmo::Registry::global()` and checks every Outlet of every registered Module.
