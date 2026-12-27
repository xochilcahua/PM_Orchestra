---
status: proposed
---

# ADR-0020: Note Cables and pre-Voice note processing

## In plain words

Right now, notes go straight from your keyboard or DAW into Note In, so you cannot filter, transpose, delay, arpeggiate, or turn one key into a chord inside a Patch. This change adds a second kind of Cable, a **Note Cable**, shown with a different shape and colour in the Patch Bay so you can never confuse it with an audio or modulation Cable. You patch Note Modules between a new MIDI In and Note In—like pedals on a MIDI cable—so one key can play a chord or shift pitch before the synth voices even start. You keep the freedom to turn signals into notes or notes into signals: Note In turns notes into signals, and a new **CV to Note** Module turns Clock, LFO, or pitch/gate signals into notes. If you drag a Signal Cable onto a Note port (or the other way around), the Patch Bay clearly shows why it does not fit and offers to insert the right converter for you. Every note you hold is tracked cleanly so changing knobs, switching Polyphony, stopping your DAW, or swapping a Patch cannot leave a stuck note hanging. All of your existing version 1 Patches load and sound exactly the same without any changes.

## Context and verified sources

Version 2 adds Note Filter, Note Transpose, Note Velocity, Chord, Arpeggiator, Note Delay, and later Sequencer (`docs/design/v2-modules.md`). Verified in source: `CONTEXT.md`, `docs/adr/0007-universal-float-cables.md`, `0009-voice-lanes-and-voice-mix.md`, `0013-module-interface-lanes.md`, `0014-signal-conventions.md`, `0016-voice-lifetime.md`, `0019-building-block-modules.md`, `docs/module-interface.md`, `docs/engine.md`, `modules/note_in/note_in.h`, `core/include/pmo/module.h`, `core/include/pmo/module_instance.h`, `core/include/pmo/patch.h`, `core/include/pmo/engine.h`, `core/src/patch.cpp`, `core/src/engine/notes.h` & `notes.cpp`, `core/src/engine/compile.cpp`, `core/src/engine/engine.cpp`, `core/src/engine/schedule.h` & `schedule.cpp`, `core/src/engine/bypass.h`, `shell/plugin.cpp`, `shell/ui/patchbay/patch_editor.cpp`, `shell/ui/patchbay/cables.cpp`, `shell/ui/patchbay/cable_drop.cpp`. *(Assumption: `clap-wrapper` internals live outside this folder and are deferred to the separate MIDI Out ADR.)*

## Options considered

| Criterion | (a) Two strict Cable kinds (`Signal`, `Note`) | (b) Universal float signals only | (c) Ordered note list (no Cable) | (d) Universal Cables with auto-conversion |
|---|---|---|---|---|
| **ADR-0007** | Amends it: two Port kinds, matching Cables only. | Kept literally. | Kept literally on canvas. | Kept literally via hidden adapters. |
| **Graph & Schedule** | One `CompiledSchedule`; once-per-Patch `NoteRun` before `NoteIn`. | Breaks static `infer_roles()` and `VoiceMix`. | Separate `note_chain` outside `cables`; no branching. | Hidden adapters in `compile()`. |
| **Voices, mono/legato, sustain, MPE** | All unchanged and lossless inside `Notes` + `sst-voicemanager`. | Broken: floats lose note ids, chords, pedal, and MPE. | Unchanged for one linear chain. | Signal→Note cannot carry pitch+gate on one wire; Note→Signal drops polyphony, gate, vel, MPE. |
| **Freeze & Patch format** | Normal `ParamInfo`; `format: 1`. Old apps refuse unknown types cleanly. | `format: 1`, heavy rework. | Old apps ignore `note_chain` as `unknown` and play wrong notes. | `format: 1`, silent +60 DC hazards on non-semitone inlets. |
| **Patch Bay & future** | One canvas; supports Chord, Arp, Sequencer, `Script`. | Cluttered parallel bundles. | Hides flow; blocks `Script` and CV+Note Modules. | Surprising edge/DC conversions when mis-patched. |
| **CPU scaling** | ~0 per added Voice; O(events) per block. | Poor: runs per Lane every block. | ~0 per added Voice. | Same as (a) plus hidden conversion cost. |

## Decision

Choose **(a): two strict Cable kinds (`Signal` and `Note`)** with two explicit converter Modules: **`Note In`** (`Note` → `Signal`) and **`CV to Note`** (`Signal` → `Note`). This keeps `Notes`, `sst-voicemanager`, mono/legato, sustain, MPE, Freeze, and Patch `format: 1` intact, avoids silent DC/polyphony hazards of auto-conversion, and gives one canvas for every v2 Note Module and future `Script`.

**Deferred from this ADR (first version scope):**
- **Multiple `Note In` per Patch:** cap at **1 `Note In`** in v2.0 (compile error if >1). If lifted later, key `Notes` on `(target, tag)` so branched Note Cables cannot collide in `Notes::table_insert` (`notes.cpp:41-59`), and give each `NoteIn` its own `token`, `note_out` slice, and `emit_inlets` routing.
- **Sleep hooks (`keeps_awake` / `CLAP_PROCESS_SLEEP`):** cut; `pl_process` (`shell/plugin.cpp:1816`) always returns `CLAP_PROCESS_CONTINUE`.
- **MIDI Out, CLAP note output port, VST3/AUv2 (`aumu`/`aumi`) types:** deferred to their own ADR after this internal Note Cable prototype works.

## Specification

### 1. Data types, quantum buffering, and worst-case sizes

No `ResetControllers` or `AllNotesOff` kinds are added: `plugin.cpp:1007-1015` expands CC 121 into controller events and `plugin.cpp:1040-1044` maps CC 123 to wildcard `NoteOff` (`key = -1`). `PortInfo` gains `PortKind kind = PortKind::Signal;`.

```cpp
enum class PortKind : uint8_t { Signal = 0, Note = 1 };

struct NoteEvent {
  enum Kind : uint8_t {
    NoteOn, NoteOff, NoteChoke, Expression, Sustain, PitchBend, ModWheel, ExpressionPedal
  };
  Kind kind = NoteOn;      // 1 B (0)
  int8_t port = 0;         // 1 B (1)  0..15, -1 wildcard (host input is port 0)
  int8_t channel = 0;      // 1 B (2)  0..15, -1 wildcard
  uint8_t index = 0;       // 1 B (3)  Expression: 1 Tuning, 2 Pressure, 3 Brightness
  int16_t key = -1;        // 2 B (4)  0..127, -1 wildcard
  uint16_t frame = 0;      // 2 B (6)  0..block-1 (internal sample rate)
  int32_t note_id = -1;    // 4 B (8)  host CLAP note_id, -1 wildcard/none
  uint32_t tag = 0;        // 4 B (12) monotonic non-zero internal instance id
  float value = 0.0f;      // 4 B (16) vel, rel_vel, expr, sustain (>0.5), bend norm, CC
  float aux = 0.0f;        // 4 B (20) retune (NoteOn) or bend_semitones (PitchBend)
};
static_assert(sizeof(NoteEvent) == 24);

struct QuantumNoteEvent {
  uint32_t frame = 0;      // 4 B (0)  0..quantum.blocks * block - 1
  NoteEvent event{};       // 24 B (4)
};
static_assert(sizeof(QuantumNoteEvent) == 28);

inline constexpr std::size_t kMaxOpenNotes = 256;
inline constexpr std::size_t kMaxNoteEventsPerBlock = 512;
inline constexpr std::size_t kMaxHostNoteEvents = 4096;

struct NoteBuffer {
  static constexpr uint32_t kPanicAll = 1u;
  uint16_t count = 0;      // 2 B (0)
  uint16_t dropped = 0;    // 2 B (2)
  uint32_t flags = 0;      // 4 B (4)
  std::array<NoteEvent, kMaxNoteEventsPerBlock> events{}; // 12,288 B (8)
};
static_assert(sizeof(NoteBuffer) == 12296);

struct OpenNote {
  uint32_t tag = 0;        // 4 B (0)
  uint32_t parent_tag = 0; // 4 B (4)
  int32_t note_id = -1;    // 4 B (8)
  int16_t key = -1;        // 2 B (12)
  int8_t port = 0;         // 1 B (14)
  int8_t channel = 0;      // 1 B (15)
  uint8_t flags = 0;       // 1 B (16) bit 0: key_down, bit 1: pedal_held
  uint8_t pad[3]{};        // 3 B (17)
};
static_assert(sizeof(OpenNote) == 20);
```

- **Quantum buffering (`frames == 0` fix):** In `shell/plugin.cpp:1787-1806`, `pl_process` splits buffers at every event and calls `Engine::process(..., count=0, events)`. When `has_note_graph` is true, `Engine::apply()` (`engine.cpp:314-354`) **always** appends note/expression/sustain/controller events into `schedule->host_note_in` using `frame = uint32_t(inner_frame(e.collected))` (range `0..quantum.blocks*block-1`, `engine.cpp:166-168`), **regardless of `frames == 0`**. When `render_one(block_index)` runs, it slices events in `[block_start, block_start + block)`, subtracts `block_start` so every `NoteRun` sees `frame` in `0..block-1`, runs Note Modules in topological order, then feeds `note_in`'s `NoteBuffer` into `Notes` before `Op::Kind::NoteIn`. Parameter/Slot/ParamMod stay on their existing path. Add an explicit `Engine::flush_events(std::span<const Event>)` for `pr_flush` so normal `frames == 0` slices are never treated as host flushes; on `flush_events`, pass-through `NoteOff`/`NoteChoke`/controller updates run with `io.frames = 0` (clocks untouched).
- **Ordering:** Stable sort by `(frame, arrival_order)`. Same-frame events keep arrival order.
- **No-hang overflow proof (exact sum):** Every Note Module enforces at most `kMaxOpenNotes = 256` simultaneously open outgoing notes (e.g. `Chord` holds 32×8 or 64×4). When full, it **refuses** new `NoteOn`s and **never records a dropped `NoteOn`**; if a host-originated `NoteOn` is dropped before reaching `NoteIn`, the Engine emits its `NOTE_END` at block end. Because host input is port 0 (`plugin.cpp:1084-1090`), the worst-case non-NoteOn ending/state events in one block after deduplicating same-`(port, ch, key, tag)` endings and same-channel Sustain/CC changes are:
  `256` (`NoteOff`/`NoteChoke`, 100% of open notes) `+ 16` (`Sustain`, 1 per channel) `+ 48` (`PitchBend`/`ModWheel`/`Expression`, 3×16 channels) `= 320` **≤ `512`**, leaving `192` slots for same-block `NoteOn`/Expression.
  If a host dumps >`4096` events in one quantum into `host_note_in`, new `NoteOn`/Expression are dropped and `kPanicAll` is set, emitting wildcard `NoteChoke(-1, -1, -1, -1)` + `Sustain(off)` on all channels. **No note can hang.**
- **Zero audio-thread allocation & memory sum:** All buffers are allocated once in `compile()`. For an 8-Module Note chain: `host_note_in` (`4096×28+8 = 114,696 B`) + 8 `NoteBuffer`s (`8×12,296 = 98,368 B`) + 8 `OpenNote` tables (`8×256×20 = 40,960 B`) = **~248 KB** per `CompiledSchedule` (comparable to `Notes` at ~226 KB).
- **Cycles & Patch JSON:** Note Cables forming a cycle (including `Note In` → Signal → `CV to Note` → Note) fail `compile()`. `write_cable` (`patch.cpp:427`) omits `"amount"` on Note Cables; `load_patch` ignores `"amount"` on Note Cables.

### 2. Single note owner vs Module `OpenNote` maps

**The Engine (`Notes`) stays the single owner** of Voice-facing note lifecycle: active/pedal/ending state, mono/legato, note priority, glide, Voice allocation/stealing (`sst-voicemanager`), expressions/controllers, and host `NOTE_END`.

**Why stateful Note Modules keep a bounded `OpenNote` map (256 entries, 5 KB):** After a live edit (e.g. changing `Note Transpose` from +7 to +12 while C4 is held), `Notes` knows only the *emitted* note (G4, `child_tag`), not the upstream *input* note (C4, `parent_tag`). Each transforming Module therefore stores only its own input→output `tag` map—never Voice state, mono rules, or `NOTE_END`. Stateless pass-throughs (e.g. `Note Velocity`) store nothing.

### 3. No-hang rules: pedal, duplicates, mono, swaps, and transport

- **Sustain pedal + `Chord`:** A chord slot stays allocated while `key_down || pedal_held` (mirroring `Notes`). Releasing C4 with Sustain down emits child `NoteOff`s and marks the slot `pedal_held = 1`. A later host `NoteChoke` on C4 finds the slot and fans out `NoteChoke` to every child. `Sustain(off)` frees every `pedal_held && !key_down` slot on that `(port, ch)`.
- **Duplicate `key` with `note_id == -1`:** Follow `Notes::note_off` (`notes.cpp:11-17, 286-307`) exactly: wildcard `-1` matches **all** open notes matching `(port, ch, key)` (not FIFO). CC 123 (`key == -1`) closes all open slots on that channel.
- **Mono + `Chord`:** `notes.cpp` runs `reconcile_mono` on each `note_off`. Batch all same-frame `NoteOff`/`NoteChoke` events from the Note graph using deferred reconciliation and call `reconcile_mono()` **once** at the end of each same-frame group, preventing phantom retriggers/glides when releasing a chord in mono/legato mode.
- **Parameter edits while held:** Match `NoteOff`/`NoteChoke` by saved `tag` and emit the **saved emitted `key`**, never recomputing from the new knob value.
- **Swaps & `replace_all`:** Add `uint32_t producer_id = 0;` to `Notes::Note` (0 = host/`midi_in`, else synthesizing Module `id`). In `take_graph_from` (`schedule.cpp:1519-1652`), any live `Notes::Note` whose `producer_id` was removed or rewired receives **`NoteChoke`** (not `NoteOff`, so pedal-held notes end too) at frame 0. On `replace_all` (`engine.cpp:269-294`, Polyphony change), `end_all_voices()` ends all Voices and `compile()`/`take_graph_from` **resets all cached Note Modules** so no cached Arp/Delay emits orphan notes.
- **Host stop & loop:** `Transport` carries `{playing, tempo, beat}` (`plugin.cpp:1716-1727`), and hosts need not send `reset()` or `NoteOff` on stop or loop. Beat-synced Note Modules (`Arpeggiator`, `Sequencer`, `Note Delay`) must detect `playing: true -> false` and backward/non-contiguous `beat` jumps and emit `NoteOff` for all open generated notes.
- **Host `NOTE_END` refcount:** Maintain a fixed parent refcount table in `CompiledSchedule::Impl`. Each child of a host note reaching `Notes` increments the parent's count; emit exactly **one** `CLAP_EVENT_NOTE_END` when the last child ends (or at block end if filtered out or dropped due to `kMaxOpenNotes`). Synthetic notes (`Sequencer`, `CV to Note`) have no host parent and never emit `CLAP_EVENT_NOTE_END`.
- **Bypass (v2.0 vs later):** In v2.0, **all Note Modules are `BypassKind::Forbidden`** (`core/src/engine/bypass.h`). *Later:* allow `Pass` bypass once tested by emitting `NoteChoke` (not `NoteOff`) at frame 0 for every open non-verbatim `tag` before handing `in -> out` directly (no 5 ms crossfade, separate from Signal bypass in `docs/module-interface.md:208`).

### 4. `CV to Note` Module (`cv_to_note`)

Explicit **Signal → Note** Building Block complementing `Note In` (ADR-0019). Group: `MIDI and notes`.
- **Inlets (`PortKind::Signal`):** `pitch` (Pitch in semitones, ADR-0014; sampled on Gate Rise, rounded to `key` 0..127 with fractional residual in `aux`/`retune`), `gate` (Gate, read sample-accurately with `GateReader`, high > 0.5), `velocity` (Velocity 0..1, sampled on Gate Rise; reads `1.0` when uncabled).
- **Outlet (`PortKind::Note`):** `notes` (Notes).
- **Parameters:** `channel` (`Choice`, 0..15 shown as 1..16, default 0), `retrigger` (`Choice`: `Off`/`On`, default `Off` — if `On`, a rounded-semitone change while Gate is high ends the old `tag` and starts a new one).
- **Lifecycle:** Runs once per Patch (auto-Boundary if fed by a per-Voice signal, unless cyclic). Emits `note_id = -1` and a unique `tag`. On `reset()`, removal, or channel change, emits `NoteChoke` for its open `tag`. Bypass: `Forbidden` in v2.0.

### 5. Patch Bay presentation and incompatible Cable drops

- **Visuals:** `Signal` Ports stay circles with current Cables. `Note` Ports use a distinct **diamond pin** and distinct Cable stroke/colour (shape-differentiated for colour-blind accessibility).
- **Incompatible drop handling (`check_cable`, `plan_cable_drop` in `shell/ui/patchbay/`):**
  - *Signal Outlet → Note Inlet:* Refuse with muted-red target and tooltip **"Signal cannot connect to Note — insert CV to Note"**, offering a one-click pill that places `cv_to_note` between the two (connecting to `pitch` or `gate` by name heuristic, else `gate`) in one undo step.
  - *Note Outlet → Signal Inlet / Parameter:* Refuse with **"Note cannot connect to Signal — insert Note In"** (when no `Note In` exists) or **"Use Note In to turn notes into signals"** (since v2.0 allows one `Note In`).

### 6. Version 1 Patch compatibility

- Patch `format` stays `1`; absent optional fields stay omitted on save, so gallery Patches remain byte-identical.
- `PortInfo::kind` defaults to `PortKind::Signal`. No existing Module `type`, Port/Parameter `id`, range, unit, or curve changes.
- `Note In`'s new `notes` Inlet (`PortKind::Note`) is optional. When uncabled (every v1 Patch), `has_note_graph` is `false`: `compile()` skips `Op::Kind::NoteRun`, `Engine::process` takes the exact v1 code path, `output_signature` is unchanged, and output is bit-identical.

### 7. Smallest prototype: one key plays a chord (files in order)

1. `core/include/pmo/module.h`: add `PortKind`, `PortInfo::kind`, `NoteEvent`, `QuantumNoteEvent`, `NoteBuffer`, `OpenNote`, `NoteIo`.
2. `core/include/pmo/module_instance.h`: add default no-op `note_reset()` / `note_process()`.
3. `core/include/pmo/patch.h`, `core/src/patch.cpp`: validate `PortKind` match in `read_cable`; omit `"amount"` on Note Cables.
4. `core/src/engine/notes.h` & `notes.cpp`: add `tag` matching, `producer_id`, and deferred `reconcile_mono()` for same-frame ending batches.
5. `core/src/engine/schedule.h`, `compile.cpp`: add `has_note_graph`, `Op::Kind::NoteRun`, single-`NoteIn` check, Note cycle check, `NoteBuffer`/`host_note_in` allocation, wire `note_in.notes` in `emit_node` (`compile.cpp:748-751`).
6. `core/src/engine/engine.cpp`, `schedule.cpp`: buffer all note events in `host_note_in` (including `frames == 0`), add `Engine::flush_events()`, slice per block, run `NoteRun` before `NoteIn`, `NOTE_END` refcount, `NoteChoke` stale `producer_id` on swap, reset cached Note Modules on `replace_all`.
7. `modules/note_in/note_in.h`: add optional `notes` Inlet (`PortKind::Note`).
8. `modules/midi_in/`, `modules/chord/`, `modules/cv_to_note/`, `modules/CMakeLists.txt`: minimal Modules (`midi_in`, 3-note `chord` with pedal-held slots, `cv_to_note`).
9. `core/src/engine/bypass.h`, `docs/module-interface.md`, `docs/modules.md`: mark all Note Modules `Forbidden` for bypass.
10. `shell/ui/patchbay/patch_editor.cpp`, `cables.cpp`, `cable_drop.cpp`: enforce `PortKind`, diamond/styled Note Ports & Cables, converter offer on mismatch.
11. `tests/engine/test_note_hang.cpp`, `tests/modules/test_chord.cpp`, `tests/modules/test_cv_to_note.cpp`: chord playback, Sustain+Choke, duplicate `note_id == -1`, mono+Chord release, >256 overflow, live edit/remove/Polyphony swap, transport stop/loop, and v1 gallery bit-identity.

## Amends

- **ADR-0007** (`0007-universal-float-cables.md:7`): *"Every Cable carries plain floating-point samples. ... so that any Outlet can drive any Inlet"* → *"A Cable carries either `Signal` floats or sample-accurate `Note` events; any Outlet connects to any Inlet of the same kind. `Note In` converts `Note`→`Signal`; `CV to Note` converts `Signal`→`Note`."*
- **ADR-0009** (`0009-voice-lanes-and-voice-mix.md:7`): *"Everything upstream of a `Voice Mix` Module runs per Voice and everything downstream runs once."* → *"Signal Modules driven by `Note In` and upstream of `Voice Mix` run per Voice; Note Modules upstream of `Note In` and Modules downstream of `Voice Mix` run once per Patch."*
- **ADR-0013** (`0013-module-interface-lanes.md:7`): *"It takes one of two forms: a scalar form... or a SIMD form..."* → *"Signal Modules take scalar or SIMD form; Note Modules take a third once-per-Patch form: `note_reset()` and `note_process(const NoteIo&)` on `NoteBuffer`s."*
- **ADR-0014** (`0014-signal-conventions.md:7,12,14`): *"every Cable a mono float signal"* → *"every `Signal` Cable a mono float signal"*; *"Every Parameter except a Choice accepts Cables"* → *"accepts `Signal` Cables (never `Note` Cables)"*; *"One Cable per Inlet"* → *"One Cable per Inlet for `Signal` and `Note` (legacy multi-Cable `Signal` sums still load)."*
- **ADR-0016** (`0016-voice-lifetime.md:9-10`): *"keeps one list of every note... decides mono, legato, note priority, the pedal and which note an off, choke or Note Expression addresses"* → add *"Note Modules hold only a bounded input→output `tag` map for live edits"*; *"those reached from Note In without passing a Voice Mix"* → add *"via `Signal` Cables only, never `Note` Cables."*
- **ADR-0019** (`0019-building-block-modules.md:28-29`): *"Cables carry signals only (ADR-0007). Note Modules need notes to travel inside a Patch..."* → *"Cables carry `Signal` or `Note` events only (ADR-0007, ADR-0020)."*
- **`docs/module-interface.md:208`:** Note that the 5 ms crossfade bypass rule applies to `Signal` Modules only; Note Modules are `Forbidden` in v2.0.

## One-way doors and human decisions

**Hard to undo (one-way doors):**
- **Amending ADR-0007 (two Port kinds):** Once Patches use Note Cables, removing `PortKind::Note` breaks them. *Recommendation:* Accept the two-kind split now with `Note In` and `CV to Note` as the only converters.
- **Published IDs (`midi_in`, `chord`, `cv_to_note`, `note_in.notes`):** Frozen after release. *Recommendation:* Freeze these IDs only after the chord prototype passes all hang tests.
- **Staying on Patch `format: 1`:** Relies on v1 rejecting unknown Module types. *Recommendation:* Keep `format: 1` because no existing key changes meaning and v1 Patches stay byte-identical.

**Decisions for the human:**
- **Single `Note In` in v2.0?** *Recommendation:* Ship with 1 `Note In` per Patch now; lift only if split-keyboard Patches prove necessary.
- **Note bypass deferred?** *Recommendation:* Keep Note Modules `Forbidden` for bypass in v2.0 until pedal/choke flush rules pass tests.
- **Note Cable cycles forbidden?** *Recommendation:* Reject Note cycles in `compile()` in v2; revisit only with a bounded loop design.
- **Separate ADR for `MIDI Out`?** *Recommendation:* Write the `MIDI Out` / `clap-wrapper` ADR only after the chord prototype works.
