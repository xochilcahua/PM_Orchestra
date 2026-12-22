# Live standalone MCP evidence (#56 Part 2)

## Interface

`PM Orchestra --mcp` (standalone only) serves newline-delimited JSON-RPC 2.0 on stdin/stdout with the six Part 1 tools and five live tools:

- `load_patch_live {"patch" | "path"}` -> `{"ok":true}` or normal-content `{"ok":false,"error":"<load_patch error>"}`; a broken Patch leaves the old Patch and Engine playing.
- `get_patch {}` -> `{"ok":true,"patch":<canonical Patch object>}`, with Control Slot values synced into the document.
- `set_parameter {"module", "param", "value"}` -> `{"ok":true,"value":<effective value>}`; unknown Module/Parameter, non-finite and out-of-range values are `-32602`; edits go through `PatchEditor::set_param` and the same lock-free live Parameter queue and 5 ms ramp as Control Bay.
- `play_notes {"notes" | "notes_path"}` -> `{"ok":true,"start_frame":N}`; parses the `pmo-render` note script format (parse errors `-32602`), schedules events on the audio clock at a host-buffer/quantum-aligned start frame at least two host buffers ahead and after earlier scripts, and returns the start frame.
- `read_meters {}` -> `{"ok":true,"peak":[left,right],"rms":[left,right],"voice_guard_events":N}` since the previous call.

Server lifecycle: started in `fac_create` only when `clap-wrapper.host-information/0` flavor is `standalone` and the real process argv contains `--mcp`; stopped and joined in `pl_destroy`; stdin polling uses a stop flag so shutdown is bounded. No network listener or socket.

All live edits are queued from the MCP thread to the main thread and executed in `on_main_thread` through the shell's existing `PatchEditor`/`load_patch_state` paths. Audio-thread work (Parameter/note event application, meters, audio clock, Voice Guard snapshot) is lock-free and allocation-free: fixed SPSC note ring, stack Parameter drain, atomics.

## Proof mapping

`tests/mcp/test_live_mcp.cpp` (`ctest -R mcp_live`) uses `tests/mcp/test_live_host.cpp`, a headless standalone host with a fixed-clock 512-frame 48 kHz fake audio device, continuous float32 WAV capture, real `--mcp` argv and `clap-wrapper.host-information/0` flavor, and the test-only `org.pmorchestra.live-probe/1` extension for window-path `PatchEditor` edits/reads.

- Tools and gating: first test lists all 11 tools, checks Part 1 `list_modules`/`validate_patch` and `get_patch`, checks no socket, and proves no server starts without `--mcp` or with flavor `vst3` even with `--mcp`.
- Live flow: second test loads by text and path, rejects invalid/unknown/out-of-range/non-finite `set_parameter` with `-32602`, sets `analog_osc.shape` to 0.25 and verifies the edit through the window-path probe, performs a window-path edit to 0.75 and verifies `get_patch`, restores via MCP and verifies the probe, reads meters at silence (0 peak/RMS), plays the note script, refuses a broken Patch while preserving the old canonical Patch, waits for the audio clock, reads meters with nonzero peak/RMS and zero Voice Guard events, waits for the signal to end and reads meters again to prove read_meters resets to silence, checks the host's audio-thread allocation counter is 0, and compares the captured WAV slice from `start_frame` bit-for-bit with `pmo-render --host-buffer 512` of the resulting Patch and script.
- Host Control Slots: `mcp_live` sets an exposed Parameter through a CLAP `PARAM_VALUE` Control Slot event, then calls `set_parameter` for another Parameter and reads the exposed Parameter through the window-path probe; dropping the slot sync leaves the old value and fails the test.
- Live write-root: `mcp_live` repeats Part 1's root rules against the live server: `..` escape, symlinked directory, symlinked target, wrong `.json`/`.wav` extension, outside render target, overwrite refusal and overwrite true.
- Voice Guard across swaps: `mcp_live` triggers Voice Guard events on a test `t37_nan` Patch before and after `load_patch_live` replaces the schedule, expecting cumulative `voice_guard_events == 2`, and also checks `Engine::voice_guard_events()` directly across `post_schedule`.
- Mutants: `evidence/56/mutants.txt` records each new test failing on its mutant (read_meters load, dropped slot sync, disabled root check, non-cumulative Engine guard, reset guard on load).
- Protocol: third test drives malformed JSON, invalid request, unknown method, unknown tool, bad arguments, notifications and a >16 MiB line while audio runs, with Part 1 error codes and no hang.
- Existing allocation test `ctest -R plugin_alloc` still passes; full `ctest` is 112/112 green.

## Artifacts

- `evidence/56/ctest.txt`: full Release ctest log (`100% tests passed out of 112`).
- `evidence/56/asan.txt`: ASan+UBSan (`-O1`) run of `mcp`, `mcp_live`, `plugin`, `plugin_alloc`, `plugin_window`, `shell_entry`, `voices_script`, `testhost`, `engine_alloc`, `engine_structural`, `safety_patch` and `engine_real_modules` (12/12 passed).
- `evidence/56/live_session.jsonl`: transcript from `test_live_host --mcp` showing initialize, `tools/list` with 11 tools, `get_patch`, `load_patch_live`, `set_parameter`, silence/signal `read_meters`, `play_notes` start frame 3584, and broken-Patch refusal keeping shape 0.25.
- `docs/tools.md` documents the live MCP contract and Claude Code/OpenCode config; `docs/window.md` documents the live probe.
