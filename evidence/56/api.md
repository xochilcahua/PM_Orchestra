# pmo-mcp API for the #56 tests

`pmo-mcp` is a newline-delimited JSON-RPC 2.0 server on stdin and stdout only, with no network socket. It answers `initialize`, `notifications/initialized` (no reply), `ping`, `tools/list` and `tools/call`. Other notifications produce no reply. Every `tools/call` result has one text content item holding a JSON object; `isError` marks an operational failure. Unknown methods are JSON-RPC error `-32601`; malformed JSON is `-32700`; invalid requests and unknown tools or bad tool arguments are `-32600` and `-32602`; `id` is preserved when present, else null. Lines end in `\n`.

`initialize` returns `protocolVersion`, `capabilities.tools` and `serverInfo.name` (`pmo-mcp`). `tools/list` returns each tool's `name`, `description` and object `inputSchema`.

Tools:

- `list_modules {}` -> `{"modules":[{"type","label","inlets":[{"id","label","copies"}],"outlets":[{"id","label"}],"parameters":[{"id","label","unit","min","max","default","taper","options"}]}]}`. Units are `Plain`, `Semitones`, `Decibels`, `Seconds`, `Choice`; tapers `Linear`, `Fine`; `options` is empty except for a Choice.
- `validate_patch {"patch" | "path"}` -> `{"ok":true}` or `{"ok":false,"error":"..."}` with the error text of `pmo::load_patch` at 48 kHz. A `patch` string whose first non-space character is `{` or `[` is JSON text, otherwise a file path; `path` is a file path.
- `render_patch {"patch","notes"?,"notes_path"?,"seconds"?,"rate"?,"seed"?,"tempo"?,"rate_class"?,"overwrite"?,"out"}` -> `{"path","sha256"}`. `patch` is JSON text or a file path. It renders with the default 512-frame host buffer and default 10 seconds, 48 kHz, 120 BPM and no notes, exactly as `pmo-render` with the same values, and writes a 32-bit float stereo WAV at `out`. Failure is `isError:true` with `{"ok":false,"error":"..."}`. Numeric arguments must be finite: `seconds` is above 0 and at most 600, `rate` is 1000 to 1000000, `tempo` is above 0 and at most 1000, and `seed` is a non-negative integer; out-of-range values are JSON-RPC `-32602` errors with a message naming the limit.
- `analyze_wav {"path","spectrogram"?,"overwrite"?}` -> the same JSON text as `pmo-analyze --json` (default options). If `spectrogram` is given, the same PNG as `pmo-analyze --spectrogram` is written there. Failure is `isError:true` with `{"ok":false,"error":"..."}`.
- `save_patch {"path","patch","overwrite"?}` -> writes the canonical `pmo::save_patch` text of the validated Patch to `path` and returns `{"ok":true,"path"}`. `patch` is a JSON string, a file path or a JSON object.
- `load_patch {"path"}` -> `{"ok":true,"patch":<canonical Patch object>}` or `{"ok":false,"error":"..."}` using `pmo::load_patch`'s error text.

Write targets are confined to a root that defaults to the server's working directory and can be overridden by `--root <dir>` or `PMO_MCP_ROOT` (`--root` wins). Relative write targets resolve against the root. After `weakly_canonical` and symlink resolution, targets outside the root are rejected; so are Patch targets without `.json`, render targets without `.wav`, spectrogram targets without `.png`, and existing targets unless the call passes `"overwrite": true`. These rejections are JSON-RPC `-32602` errors. Reads (`load_patch`, `analyze_wav` input and `render_patch` Patch/notes/input paths) may read anywhere the user can and report failures without crashing the server.

A line over 16 MiB is rejected without unbounded buffering.
