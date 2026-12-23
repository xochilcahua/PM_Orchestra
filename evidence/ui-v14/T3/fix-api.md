# Audit fix: shared atomic file write

`shell/ui/file_write.h` (`pmo_file_write`, public through `pmo_patchbay`):

```cpp
bool write_file_atomic(const std::filesystem::path& path, std::string_view text, std::string& error);
```

Writes a uniquely named temporary file in the destination folder (`O_CREAT|O_EXCL`), checks every write, `fsync`, `fchmod` (when the target exists, preserving its permission bits) and `close`, then renames over the target. A final symbolic link is resolved to its target path before the temporary file is created, so the link stays intact. Any error removes the temporary file, leaves the old target byte-identical, clears the error on success and returns `false` with an error including the target path and OS reason. Windows uses `CreateFileW`/`WriteFile`/`FlushFileBuffers`/`CloseHandle`/`MoveFileExW(REPLACE_EXISTING)`.

Used by Chrome `App::save_file`, the old `PluginGui` save bar, `ModeTableEditor::export_file`, and `save_app_settings` (T8's remove-then-rename fallback was removed). Tests: `tests/ui/T3/test_file_write.cpp` covers file-size limit (64 bytes), read-only folder, missing folder, permissions, symbolic links, Chrome save with held unsaved dot, and settings save; existing tests are unchanged.

## Audio & MIDI standalone host

`StandaloneAudioMidiHost` now adds a `NONE` option to audio API, output/input device and MIDI input rows; `NONE` is selected whenever no endpoint is `CLAP_WRAPPER_STANDALONE_IS_BOUND` (default flags never select). Selecting `NONE` passes `nullptr`/zero bindings. Audio API, device and MIDI rows only read the bound flag. Several bound MIDI inputs show a synthetic selected option labelled `ALL` when every port is bound, otherwise `<N> BOUND`, and selecting that option re-requests the bound set (or `bind_all` when all ports are bound) instead of dropping ports. `DropdownState::activated` is set when an option is clicked or activated with Enter even if it is already selected; `draw_app_settings` calls `AudioMidiHost::select` for it, so any shown entry can be picked.
