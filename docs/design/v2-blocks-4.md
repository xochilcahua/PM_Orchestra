# Building blocks 4: CC In, Scope, Meter

Tickets 15 (CC In) and 45–46 (Scope, Meter). The section "All six" of `docs/design/v2-blocks-1.md` holds unless overridden below: `modules/<type>/<type>.h` and `.cpp`, namespace `pmo::<type>`, scalar `<Name>Scalar` and SIMD `<Name>` giving identical bits, no added delay, Parameters read every frame, Choices once per block. Groups: `MIDI` (after `Voices and I/O`, or existing MIDI group) for `cc_in`, `Looking` for `scope` and `meter`.

## Shared Engine-to-window tap (`core/include/pmo/tap.h`)

A single `TapHub` (owned via `std::shared_ptr<TapHub>` by both `Engine` and `PluginGui`) carries display data from the audio thread to the window without locks, CAS loops or audio-thread allocation.

- **Slots.** Up to 64 `TapSlot` entries per Compiled Schedule, keyed by `(module_id, type)`. `TapHub` retains live weak references across swaps and re-activation (pruning expired entries on registration), and the most recently registered slot takes precedence in `find()` and `slot()`. `compile()` assigns one slot per `scope` or `meter` Node and reuses it across swaps via `NodeCache` when `module_id`, `type` and `internal_rate` match. A rate change allocates a new slot and increments `TapSlot::generation` (`atomic<uint64_t>`); on a new `generation`, the UI clears its trace cursor, trigger state, peak hold and `bad_count`. Deleting a Module releases its slot; bypassing skips publishing so the window shows `BYPASSED`.
- **Zero idle cost.** Each slot holds `std::atomic<uint8_t> watched{0}`, updated by `PluginGui::tick()` on the main thread (`1` only while the window is open and the Module box or its editor is visible, `0` when hidden, closed or out of view). On the audio thread, the `Run` operation checks `watched.load(relaxed)` once per block and returns immediately when `0`.
- **Voice selection.** Choice `voice` is handled inside `core/src/engine/schedule.cpp` after `process`, keeping Modules unaware of Voices (ADR-0013): `Newest` (0) taps the active Lane with highest `Voice::serial`; `Sum` (1) sums all active Lanes in ascending order; `Voice 1`–`Voice 4` (2–5) tap Lane `k` if active, else `0`. When running once per Patch, every choice taps Lane `0`. With no active Voice, the tap writes `0`.
- **Scope ring.** Power-of-two `float` array sized `next_pow2(ceil(internal_rate * 1.0))` (32 768 at 22–24 kHz, 65 536 at 44.1–48 kHz, 131 072 at 88.2–96 kHz; max 512 KiB per Scope). Single writer (audio thread) copies raw block samples and advances `std::atomic<uint64_t> write_pos` (release). Single reader (UI thread) reads `w1 = write_pos (acquire)`, clamps start to `max(last_read, w1 - (capacity - 256))` (**drops oldest** when slow so live audio is always shown), copies samples, and reads `w2 = write_pos (acquire)`; if `w2 - start >= capacity`, the torn read is discarded for that tick.
- **Meter accumulator.** 64-byte seqlock record (`std::atomic<uint64_t> seq`, `float peak`, `double sum_sq`, `float last`, `uint32_t frames`, `uint32_t bad_count`, `std::atomic<uint32_t> ack_seq`). On each watched block, the audio thread checks `ack_seq (relaxed)`; if changed, it zeroes its private accumulators. It folds finite samples into `peak`, `sum_sq`, `last`, `frames` and increments `bad_count` for non-finite samples. It increments `seq` to odd (release), writes fields, increments `seq` to even (release). UI reads with matching even `seq` (at most 2 retries, keeping previous reading on contention) and increments `ack_seq` to start the next display window. Peaks are never lost during a UI stall.
- **NaN and infinity.** `scope` and `meter` pass `in` to `out` bit-identically (no `finite()` on the signal). Taps preserve raw floats for Scope (flagged non-finite on draw) and count non-finite samples in `bad_count` for Meter (excluded from peak/RMS).

## CC In (`cc_in`)

Group: `MIDI`. Turns any MIDI Control Change into a smoothed 0..1 signal.

No Inlets. Outlet `out` "Out" (0..1).

| Parameter | Label | Range | Default | Unit | Curve |
| --- | --- | --- | --- | --- | --- |
| `cc` | CC | 0 .. 127 | 1 | Plain | linear (`jump = true`) |
| `channel` | Channel | All, 1 .. 16 (17 options) | 0 (`All`) | Choice | |
| `resolution` | Resolution | 7-bit, 14-bit | 0 (`7-bit`) | Choice | |
| `smooth` | Smooth | 0 .. 1 | 0.005 | Seconds | middle(0.02) |

- **Engine path.** Reuses `core/include/pmo/controllers.h`: `Event::Kind::ControlChange` (`index` = CC 0..127, `channel` = 0..15, `value` = raw 0..127 stored in a fixed 16-channel × 128-CC table inside `Notes`, 8 KiB). CC 1 and CC 11 still drive `LiveControllers` and Note In's `mod_wheel` / `expression` paths; on-screen moves update both tables. `cc_in` runs as an Engine `CcIn` op (like `NoteIn`); its standalone `process()` writes the rest value.
- **Models (`resolution`).** `7-bit`: value is `msb / 127.0f` for every CC 0..127. `14-bit`: for CC 0..31, receiving MSB sets `msb = val` and clears paired LSB (`cc + 32`) to `0` (MIDI RP-019) unless LSB follows; receiving LSB (`cc + 32`) updates `lsb = val`; value is `(msb * 128 + lsb) / 16383.0f`. For CC 32..127 in `14-bit` mode, value falls back to `7-bit` (`val / 127.0f`).
- **Channels and MPE.** `All` (0) tracks the most recently received channel across 0..15. `1`–`16` track MIDI channel `choice - 1`. With MPE enabled (`MidiMpeState`), Manager channel (channel 1) writes every Member channel (`2..1+members`) in the zone, matching `controller_targets` in `shell/plugin.cpp`. CC 64 and CC 74 are stored here while still feeding Sustain and Brightness.
- **Before first message & CC 121.** Rest value is `1.0f` for CC 11 (matching `controller_rest(Controller::Expression)`) and `0.0f` for all other CCs. CC 121 (Reset All Controllers) resets all CCs 0..119 on target channel(s) to their rest values; CC 120–127 are never latched as values.
- **Smoothing & first sample.** Uses `NoteRamp` linear ramp over `round(smooth * internal_rate)` frames (min 1 when `smooth > 0`; instant jump when `smooth < 1 / internal_rate`). First sample after reset or before first message sits at the rest value with no ramp.
- **Lane reset.** Resets ramp to the target channel's present stored CC value without ramping from 0.
- **Audio-rate Parameters.** `cc` is rounded per frame (`floor(cc + 0.5)`), clamped to 0..127; switching `cc` re-targets the ramp to the new CC's stored value over `smooth`. Changing `smooth` applies on the next ramp restart.
- **NaN and infinity.** `Event::ControlChange` ignores non-finite values. Output is clamped to `[0, 1]` through `finite()`.
- **Bypass.** Silence (`0`).
- **Expected cost.** ~15–25 ns per Lane-second (one ramp step per frame; once per Patch unless all outputs feed per-Voice).

| # | Setup (48 kHz) | Input / Event | Expected `out` |
| --- | --- | --- | --- |
| 1 | cc=1, ch=All, 7-bit, smooth=0 | Before any message | `0.0` |
| 2 | cc=11, ch=All, 7-bit, smooth=0 | Before any message | `1.0` |
| 3 | cc=1, ch=All, 7-bit, smooth=0 | CC1=127 on ch 1 | `1.0` |
| 4 | cc=1, ch=All, 7-bit, smooth=0 | CC1=64 on ch 1 | `0.503937008` (`64/127`) |
| 5 | cc=1, ch=2, 7-bit, smooth=0 | CC1=127 on ch 1 | `0.0` (wrong channel) |
| 6 | cc=1, ch=All, 14-bit, smooth=0 | CC1=64 then CC33=0 | `0.500030519` (`8192/16383`) |
| 7 | cc=1, ch=All, 14-bit, smooth=0 | CC1=127 then CC33=127 | `1.0` (`16383/16383`) |
| 8 | cc=74, ch=3, MPE on, smooth=0 | CC74=127 on Manager ch 1 | `1.0` |
| 9 | cc=11, ch=1, 7-bit, smooth=0 | CC11=0 then CC121=0 | `1.0` (rest) |
| 10 | cc=1, ch=1, 7-bit, smooth=0.005 | CC1=127 at frame 0 | frame 0: `1/240`, frame 119: `0.5`, frame 239: `1.0` |

## Scope (`scope`)

Group: `Looking`. Passes a signal through unchanged and draws it over time.

Inlet `in` "In". Outlet `out` "Out" (bit-identical to `in`).

| Parameter | Label | Range | Default | Unit | Curve |
| --- | --- | --- | --- | --- | --- |
| `voice` | Show | Newest, Sum, Voice 1 .. Voice 4 | 0 (`Newest`) | Choice | |
| `time` | Time | 0.001 .. 1.0 | 0.02 | Seconds | logarithmic |
| `trigger` | Trigger | Free, Rise, Fall, Auto | 3 (`Auto`) | Choice | |
| `level` | Level | -10 .. 10 | 0 | Plain | two_sided(0.5) |
| `scale` | Scale | 0.01 .. 100 | 1 | Plain | logarithmic |
| `hold` | Hold | Off, On | 0 (`Off`) | Choice | |

- **First sample & reset.** Passes frame 0 unchanged. Lane reset leaves the shared `TapSlot` buffer intact; if no Voice remains active, the tap records `0`.
- **Trigger models.** Window width `W = clamp(round(time * internal_rate), 1, capacity - 256)`. Pre-trigger is `P = floor(W * 0.1)`. `Free`: shows newest `W` samples right-aligned. `Rise`: searches backwards from `newest - (W - P)` to `oldest + P` for the latest `x[n-1] <= level && x[n] > level` (finite samples only); places `n` at pixel `P / W` (10% from left). `Fall`: same for `x[n-1] >= level && x[n] < level`. `Auto`: uses `Rise`; if no crossing exists in the last `max(2 * W, round(0.1 * internal_rate))` samples, falls back to `Free`.
- **Scale & picture.** Vertical range `[-scale, +scale]`, clamped at plot edges. Grid lines at `-scale`, `-scale/2`, `0`, `+scale/2`, `+scale`; vertical line at trigger `x = 10%` (except `Free`). Trace is min/max vertical envelope per pixel column when `W > plot_width` so narrow peaks never vanish; straight polyline otherwise. Header prints `time` (`time_caption`), `±scale`, trigger mode, and `HELD` / `BYPASSED` / `NaN` badge when active. Non-finite samples draw a red tick bar spanning top to bottom.
- **Hold.** When `hold` is `On`, UI freezes its last displayed snapshot; audio continues passing unchanged and ring writing continues so turning `Off` snaps to live signal.
- **Window UI & named widgets.** Inline graph in the Patch Bay box (`module_has_graphic("scope")`, height `kTokens.component.graphic_height`); clicking `data/open/<title>` or `scope/expand` opens a larger `EditorFrame` (`scope/window`, `scope/header`, `scope/title`, `scope/close`, default 720×420). Named widgets: `patchbay/box/<id>/scope/graph`, `patchbay/box/<id>/scope/badge`.
  No larger window yet: `scope/expand` and `scope/window` are left out for now.
- **Audio-rate Parameters.** All Scope Parameters affect only UI rendering; the UI reads the block's last value (`value(p)`). No audio glitch is possible.
- **NaN and infinity.** Outlet copies raw bits unchanged. Plot replaces non-finite points with red edge ticks and increments display warning count.
- **Bypass.** Pass (`in` to `out`); tap pauses and badge shows `BYPASSED`.
- **Expected cost.** Closed/out of view: < 1 ns/Lane-second (one relaxed load per block). Visible: one `memcpy` of the block (≤ 64 floats) per block (~5–10 ns/block).

| # | Case (48 kHz, W = 960 = 20 ms) | Input | Expected result |
| --- | --- | --- | --- |
| 1 | Pass-through | `[0.25, -0.5, NaN, inf]` | `out` bit-identical `[0.25, -0.5, NaN, inf]` |
| 2 | Bypass | `in = 0.7`, bypassed | `out = 0.7`; tap receives 0 writes; badge `BYPASSED` |
| 3 | Window closed | `watched == 0`, 1000 blocks | `write_pos` stays `0`; 0 bytes copied |
| 4 | Slow UI (drop oldest) | Audio writes 80 000 samples (cap 65 536) | UI reads newest 65 280 samples; no block |
| 5 | Trigger `Rise`, level 0 | `-0.1` at idx 400, `+0.1` at idx 401 | Crossing idx `401` placed at 10% (`P = 96`) |
| 6 | Trigger `Fall`, level 0.2 | `0.3` at idx 500, `0.1` at idx 501 | Crossing idx `501` placed at 10% (`P = 96`) |
| 7 | Trigger `Auto`, DC `0.5` | No crossing for 200 ms | Falls back to `Free`, shows newest 960 samples |
| 8 | Scale = 2.0 | Sample `+1.0` | Normalized plot `y = 0.75` (`0.5 + 0.5 * 1.0/2.0`) |
| 9 | Hold = On | Input switches `0.2 -> 0.9` | Display stays at `0.2`; `out` is `0.9` |
| 10 | Non-finite tap | Sample `NaN` at idx 10 | Red tick at `x = 10/960`; badge shows `NaN` |

## Meter (`meter`)

Group: `Looking`. Passes a signal through unchanged and displays its level and exact numeric value.

Inlet `in` "In". Outlet `out` "Out" (bit-identical to `in`).

| Parameter | Label | Range | Default | Unit | Curve |
| --- | --- | --- | --- | --- | --- |
| `voice` | Show | Newest, Sum, Voice 1 .. Voice 4 | 0 (`Newest`) | Choice | |
| `scale` | Scale | dB, Plain | 0 (`dB`) | Choice | |
| `hold` | Peak Hold | 0 .. 10 | 1.0 | Seconds | middle(0.5) |

- **Measurements.** Computed over the frames accumulated since the UI's last `ack_seq` bump (finite samples only):
  - `peak`: `max(|x|)`.
  - `rms`: `sqrt(sum_sq / frames)` (`0` if `frames == 0`).
  - `value`: last finite sample written (`0` if none).
  - `hold_peak`: tracks `peak`; refreshes timer to `hold` seconds whenever `peak >= hold_peak`; when timer expires, drops to current `peak`. `hold == 0` disables hold line.
  - `bad_count`: count of NaN/±Inf samples since last read.
- **Display & formatting.** Reuses `meter_fraction()` (`shell/ui/meter/meter.h`) for `dB`: `clamp((20*log10(max(|x|, 1e-9)) + 60) / 66, 0, 1)` mapping `-60 .. +6 dBFS` to `0 .. 1`. For `Plain`: bar maps `clamp(|x|, 0, 1)`. Numeric readouts use mono font: `dB` prints `peak` and `rms` as `XX.X dB` (or `-INF` below `-120 dB`) and `value` to 4 decimals; `Plain` prints all three to 4 decimals. Shows `CLIP` when `peak > 1.0` and `NaN` / `INF` when `bad_count > 0`.
- **Named widgets.** Inline in the Patch Bay box: `patchbay/box/<id>/meter/bar`, `patchbay/box/<id>/meter/peak`, `patchbay/box/<id>/meter/rms`, `patchbay/box/<id>/meter/value`, `patchbay/box/<id>/meter/hold`, `patchbay/box/<id>/meter/reset`, `patchbay/box/<id>/meter/clip`, `patchbay/box/<id>/meter/bad`. Clicking `patchbay/box/<id>/meter/reset` clears `hold_peak` and `bad_count`.
- **First sample & reset.** Passes frame 0 unchanged. Lane reset leaves the slot intact; no active Voice yields `0` / `-INF`.
- **Audio-rate Parameters.** Read once per UI tick; no audio effect.
- **NaN and infinity.** Outlet passes raw bits unchanged. Accumulator skips non-finite values and increments `bad_count`.
- **Bypass.** Pass (`in` to `out`); tap pauses and readout dims with `BYPASSED`.
- **Expected cost.** Closed/out of view: < 1 ns/Lane-second. Visible: one branch + `fabs`/`madd` per sample (~20 ns/block at block 16).

| # | Case | Input | Expected result |
| --- | --- | --- | --- |
| 1 | Pass-through | `[-0.3, NaN, 2.0]` | `out` bit-identical `[-0.3, NaN, 2.0]` |
| 2 | Silence | 480 samples of `0.0` | `peak=0`, `rms=0`, `value=0.0000`, dB `-INF` |
| 3 | Full-scale DC | 480 samples of `1.0` | `peak=1.0`, `rms=1.0`, `0.0 dB`, `meter_fraction=0.90909` |
| 4 | Sine amp 1 (100 Hz) | 4800 samples of `sin(w*n)` | `peak=1.0000`, `rms=0.7071` (`-3.0 dB`) |
| 5 | Half-scale neg | 480 samples of `-0.5` | `peak=0.5` (`-6.0 dB`), `rms=0.5`, `value=-0.5000` |
| 6 | Clipping | 1 sample of `2.0` (`+6.02 dB`) | `peak=2.0`, `meter_fraction=1.0`, `CLIP` shown |
| 7 | Non-finite | `[0.5, NaN, inf, -0.25]` | `peak=0.5`, `value=-0.25`, `bad_count=2`, `frames=2` |
| 8 | Peak hold | `peak=0.8` then `0.1` for 0.5 s (`hold=1.0`) | `hold_peak=0.8` |
| 9 | Hold expiry | `peak=0.8` then `0.1` for 1.1 s (`hold=1.0`) | `hold_peak=0.1` |
| 10 | Reset click | `hold_peak=0.8`, `bad_count=3`, click reset | `hold_peak=current peak`, `bad_count=0` |

## Decisions

1. **One `TapHub` shared by Engine and GUI with `watched` atomic:** keeps closed/off-screen cost to one relaxed load per block and lets both Scope and Meter share schedule-swap reuse.
2. **Overwrite-oldest ring for Scope, seqlock accumulator for Meter:** live waveforms never lag behind old audio, and Meter peaks are never dropped during a slow UI frame.
3. **Voice selection runs in `schedule.cpp`, not inside the Module:** preserves ADR-0013's rule that Modules never learn about Voices.
4. **Scope and Meter pass `in` to `out` bit-identically without `finite()`:** a diagnostic Module must never alter the signal it inspects or hide NaNs from Voice Guard.
5. **14-bit CC In requires explicit `Resolution` Choice:** avoids guessing whether a 7-bit CC 1..31 controller expects `127/127 = 1.0` or `16256/16383`.
6. **CC 11 rests at `1.0`, all others at `0.0`, CC 121 resets 0..119:** matches `controller_rest()` in `core/include/pmo/controllers.h` so CC In and Note In agree out of the box.
7. **`CC In` smooths with `NoteRamp` linear 5 ms default:** matches Note In's Mod Wheel and Expression ramp law directly.
8. **`Scope` Hold is a Choice Parameter, not UI-only:** makes freezing patchable, automatable and directly testable without GUI input.
