# The Engine

How `core/src/engine/` works. The rules come from ADR-0008, 0010, 0013 to 0017; the API is `<pmo/engine.h>`.

## Compiling

`compile()` runs on the main thread and does all the allocation:

1. Drop Modules without a Cable. Sort the rest by id.
2. Add Cables in drawing order. One that would close a loop becomes a Feedback Cable.
3. Infer which Modules run per Voice and which once per Patch.
4. Create and prepare each Module instance: Polyphony Lanes for a per-Voice signal, one Lane for a once-per-Patch signal, and the Lane Groups of four. Allocate Outlet buffers of `groups * block` `f4` frames.
5. Sort topologically; ties go to the lowest id. The order depends only on the Patch.
6. Resolve every Inlet and Parameter, insert Broadcast and Boundary operations where the boundary is crossed, and write the operation list.

An Inlet costs an operation only with two or more Cables. With one Cable it points at the Outlet, with none at zeros, and an uncabled `Right` points where `Left` does.

## Operation list

A flat list, run once per block by one `switch`:

| Operation | Work |
|---|---|
| Feedback | Copy an Outlet's previous block, non-finite values replaced by 0 per Lane. First in the list, one per source Outlet. Other readers of the Outlet see the raw signal. |
| Broadcast | Copy lane 0 of a once-per-Patch signal to all four Lanes of each active Lane Group for a per-Voice consumer. |
| Params | Finish the ramps of one Module's Parameters. |
| Sum | Add the Cables of one Inlet in drawing order, each times its Cable Amount, per active Lane Group for a per-Voice signal. |
| Modulate | clamp(ramp + Cable Amount × signal + ...) |
| Boundary | Add the active Lanes of a per-Voice signal into a once-per-Patch signal, check each Lane for non-finite values, and record its minimum and maximum for Voice lifetime. Voice Mix also applies its equal-power Pan per Lane. Click corrections add here. |
| NoteIn | Write the nine Note In Outlets from the Voice table. |
| Bypass | Copy a bypassed Module's routable Inlets to its Outlets per Voice, or write zero to every Outlet; finish the crossfade from or to the bypassed output. |
| Run | Process one Module: once with lane 0, or for each active Lane Group. |
| Out | Add one Audio Out to the mix, in order of id. |

`steady` is settled per Parameter per block and Lane: from the ramp when uncabled, or by comparing with the previous block's last value when modulated. A fresh Lane is never steady in its first block after reset. In the first block after a schedule swap the ramps and Cable buffers are new, so `steady` instead compares every frame with the value each Module last received before the swap; a Module without such a value is not steady.

## Voices

Polyphony 1 to 128 selects the Lane count and the Voice limit of the `sst-voicemanager` group (128 physical Voices, default stealing order: oldest released, then oldest held). The `sst-voicemanager` runs only in poly mode, on port 0, with one unique internal id per Voice, and decides only Voice allocation and stealing; it never receives mono modes, the Sustain pedal, -1 ids or mono notes. The Engine's own `Notes` list holds every active note and decides mono, legato, note priority, the pedal, note matching, chokes, Note Expression and `NOTE_END`. A new Voice takes the lowest free Lane and reseeds that Lane's random generators. Sounding Lanes never move. A Voice uses one Lane in a per-Voice out-of-place rendering of every per-Voice Module; scalar Modules are called per active Lane and SIMD Modules once per active Lane Group of four. Inactive Lane Groups are not processed. A SIMD Module still computes all four Lanes of an active Group and its inactive Lanes are ignored.

Per-Voice inference (engine research §4.4):

1. Without Note In, every Module runs once.
2. A signal from Note In that reaches a Module without passing Voice Mix runs it per Voice.
3. Another Module runs per Voice when all its outgoing Cables lead only to per-Voice Modules or Voice Mix, and it is not fed by Voice Mix or Audio In.
4. Everything else runs once. A once-per-Patch signal is broadcast from lane 0 to every Voice.

A per-Voice signal entering a once-per-Patch Module without Voice Mix is summed over active Lanes in ascending Lane order by a Boundary operation.

## Voice lifetime

After each block, a Voice with Gate low ends when its Boundary signal at every boundary has stayed at or below a -90 dBFS peak-to-peak spread (-90 dB relative to full scale, checked over a block-quantised 50 ms window) for longer than the largest `max_silent_frames()` among its Modules. Otherwise, after note-off plus Max Tail it is stopped; Max Tail comes from the largest Voice Mix `max_tail` in the Patch, or 20 s when there is no Voice Mix. Stopping a Voice with Max Tail, stealing or choke adds the 2 ms click correction

    y(t) = (d + (v + d / T) t) e^(-t / T),  T = 2 ms

at every Boundary output side, where `d` is that Voice's last contribution and `v` its last per-sample difference; corrections add and advance by two states per side. A Boundary also runs the Voice Guard: a Voice with a non-finite sample in its Lane is silenced and its Lane reset in the same block, the offending Lane is omitted from that block's sum, and the event is counted (`Engine::voice_guard_events()`). `pmo-render` reports the count on standard error.

`Voice::end_voice` resets the Lane's Module state, random generators, feedback and boundary windows, and clears its Outlet Lane so a reused Lane starts clean.

## Quantum and events

The Engine collects one quantum: the host frames that make whole blocks. That is one block, except where a block is shorter than a host frame (high class, block 1: one host frame, two blocks). A full quantum is converted, rendered and converted back, and is played while the next is collected. The latency is one quantum plus the output converter. Audio In passes one more converter, whose lag (about 2 samples per stage, at the stage's lower rate) is not reported.

Events are not queued. Each writes its Parameter's ramp up to its own frame and sets the new target, so no number of events can overflow anything. A Choice never ramps: it waits for the next block start, per Voice as well, and a Voice that starts before then takes its own value instead. Note events apply to the block that contains their frame; Note In writes Pitch and Velocity for that block and Gate steps on the selected sample. Note Expression ids are 1 Tuning, 2 Pressure and 3 Brightness: Tuning adds to Pitch at the event frame, while Pressure and Brightness ramp linearly over 5 ms (`round(0.005 × internal rate)` frames) from the event frame separately in each Voice. A new note starts at its own first Pressure and Brightness values without a ramp from the last note; values sent in the same block before or at its frame count as first values. A Note In Pressure, Brightness, Pitch Bend, Mod Wheel or Expression ramp keeps a downstream Parameter out of `steady` until the ramp ends.

`Event::Kind` also has `PitchBend`, `ModWheel` and `Expression`, the channel controllers. `PitchBend` carries the normalized bend in `value` and the semitone bend in `bend_semitones`; the others carry 0..1 in `value`. They address a port and channel (key and id -1 wildcards) or a note. `Notes` keeps the last controller value, pitch bend semitones included, for every port and channel, broadcasts an event with a note address to matching notes, and a new note starts at the channel's present values. Each Voice ramps Pitch Bend, Mod Wheel and Expression over 5 ms; Pitch Bend adds to Pitch only when Note In's `bend_to_pitch` Choice is On. With MPE off, on-screen controllers enter every channel (1 to 16), and each channel uses its own bend range; with MPE on, the manager channel reaches every Member of its zone and channels outside the zone take the value as ordinary channels. A pending on-screen value that does not fit in the next block's shared live-event buffer is kept in the channel state and sent with the following block, so later MIDI moves, resets and zone changes act on it as if it had been sent.

Cable Amount applies to every Cable into an Inlet as well as to a Parameter; before this ticket the main branch ignored it on Inlets, and now each Cable into an Inlet is scaled by its Cable Amount. An Inlet with one Cable whose Cable Amount is 1 uses the source buffer directly; otherwise it runs a Sum operation, and an auto Boundary applies its input's Cable Amount. On-screen motion and MIDI share one path, so the last one to move a controller wins; the shown position is the value in use, the on-screen bend returns to 0 on release, and positions are playing state outside the Patch.

Output order: sum Audio Out inputs with each Audio Out's ramped Master gain (exact silence at -60 dB), Safety Limiter (or only the scrub when it is off), converter, clamp at the host rate (limiter on).

## Who owns what

- A **Node** belongs to one Module: its instance, data, Outlet buffers, Parameter ramps, Lane random generators and its inferred role. All that must survive an edit is here.
- The **Compiled Schedule** holds Nodes by `shared_ptr`. It owns the operation list, the pointer tables, the sum, modulation, feedback and boundary buffers, the Voice table, the `Notes` list and the `sst-voicemanager`.
- The **Engine** owns the schedule, the host-side buffers, the converters and the Safety Limiter.

## Live swaps

`PatchEditor` owns a Patch and its Node cache and exposes the main-thread edit operations: add and delete Module, add and delete Cable, set Parameter, Cable Amount and `data`, and change Patch Settings. Each edit marks the Patch dirty; `flush()` compiles the latest Patch and posts its Compiled Schedule through the Engine's edit queue. If the queue is full the Patch stays dirty and a fresh schedule is sent when space returns. `idle()` flushes and frees returned schedules through `poll_replaced()`.

The edit queue and the return queue are single-producer, single-consumer `moodycamel::ReaderWriterQueue` rings. Schedule swaps, `post_param` and `post_slot` edits use the same edit queue, so the audio thread applies them in posting order at a block boundary. A Control Slot event that arrives inside a block while edits are queued applies at once and again after those edits, so a queued schedule or older edit never overwrites it. At most 64 swaps wait in the queue, whatever its capacity. The audio thread only moves pointers: old schedules and replaced Module instances go to the return queue and are freed on the main thread. `CompiledSchedule::live_count()` counts live schedules; the running schedule plus any queued or returned one returns to one after an idle call.

`compile()` takes the running schedule's Node cache and reuses unchanged Module instances by id on the main thread. Instances are rebuilt only when a Module's type changes, it moves between per-Voice and once-per-Patch, or Polyphony, block size, sample rate or internal rate changes. A `data` change loads a new data pointer and keeps the instance. On the swap, unchanged Modules keep their ParamSource live state, random generator state and Outlet buffers, while Note In Outlets are refreshed from the Voice table in the first block. Slots that already existed keep their live value; new slots take the compiled initial value.

`Notes` is the Engine's note list and rule set, with no knowledge of Modules or Lanes. It stores up to 2049 active notes in fixed storage under 256 KB (about 226 KB) with port, channel, key, id, velocity, retune, Tuning, Pressure, Brightness, Pitch Bend, bend semitones, Mod Wheel, Expression, press order, key-down, pedal-held, ending and Voice state. A note is `(port, channel, key, id)`; a non-wildcard off, choke or Expression matches only notes with that address, -1 is a wildcard in any field, and unknown or already ended notes change nothing. The Sustain pedal is kept per note port and channel. A note stays addressable by its id until its `NOTE_END`. Several notes may be down on one key, each with its own id; ending one never ends or hides another. Mono and legato keep every held note: off or choke of the sounding note picks the winner among notes still down by note priority with its own pitch and original velocity; legato moves the Voice without retriggering and mono retriggers it. With the pedal down, a released note keeps sounding or stays available as a fallback after notes still down until the pedal lifts; lifting the pedal never ends a note whose key is down. A note released without the pedal keeps its releasing Voice until Max Tail or silence ends it. A stolen note is ended for good with its `NOTE_END`, and every host note receives exactly one `NOTE_END`. When 2049 notes are already active, a new note-on first ends and removes the oldest released active note, or the oldest active note when all are down, with its `NOTE_END`. The list never allocates on the audio thread.

A new note always gets a Voice: in mono and legato, if every Lane holds a releasing tail, the Engine steals the oldest releasing Lane, adds the 2 ms correction and sends that note's `NOTE_END` once, then starts the new note; a note started after all keys are up is a new attack, in legato too, so its Gate rises again. In mono and legato, a sounding note change while a Voice is held (legato move, mono retrigger or fallback) ramps Pitch over `glide_time` in a straight line in semitones from the key-plus-retune value reached at the event frame to the new note's, reaching the target before `round(glide_time * rate)` frames; Tuning and bend are added on top unchanged. A new note during a glide starts from the pitch reached so far, a note after all keys are up starts at its own pitch, and poly mode never glides. Glide state resets when a Voice starts fresh, is stolen or is choked; a live `glide_time` change applies to the next note and leaves an ongoing glide's duration unchanged. A live mode or priority change that moves a Voice starts its glide at frame 0 of the block where the swap applies. Note In writes Pitch for every active sample while gliding, and a gliding Voice keeps its next block prepared until it settles. If a Voice start ever fails, the Engine tells `Notes`, which ends the note and sends its `NOTE_END` rather than leaving it marked sounding without a Voice. A note that holds no Voice when it ends (its key and the pedal are up, or its Voice moved on to another note in legato or mono) has no tail, so its `NOTE_END` and removal happen at the end of that same block whatever else is sounding; a note is never ended before its key and the pedal are up. Changes to mono, legato or note priority apply to the running `Notes` list in one call without rebuilding Module instances: the Engine evaluates the winner again under the target rules, keeps or moves that Voice, and ends other gated Voices without replaying stored input. Switching from poly to mono or legato keeps the target winner's Voice and ends the other gated Voices with the 2 ms click correction; held notes remain in the list. Switching from mono or legato to poly ends existing Voices, starts every active sounding note in press order under the Polyphony limit, and gives stolen excess notes their `NOTE_END`. Choke ends matching Voices at once; a choke that falls back to another held note glides to it. Poly note on, off, choke and Expression output stays bit-identical to the Voice Manager's normal poly allocation and stealing. Polyphony changes replace the whole schedule, keep the pedal state of every port and channel for the new note list, and end every Voice with one `NOTE_END` each, stamped with the swap frame; Audio Out keeps the 2 ms click correction for the ended output. `PatchEditor::flush` reports a schedule with a different block size, rate class or host rate than the running Engine as an error and leaves the Patch dirty, because those settings need a restart. Audio Out applies the 2 ms click correction (value and slope) only on sides whose output path signature changed, so unrelated edits leave every unchanged sample bit-identical. A swap that removes the only sounding path changes the signature and gets the correction. On a graph swap, `take_graph_from` keeps the existing Boundary state when both output signatures match, because ending a Voice adds its 2 ms click correction to the previous Boundary last sample and slope and resetting that state would leave an uncorrected click; when output wiring changes a signature, the Boundary state is replaced and the Engine swap correction crossfades the old output to the new one.

A structural Choice change prepares a fresh instance in `compile()` and marks its Node for a 5 ms equal-power crossfade at that Module's Outlets. The audio thread runs the old and new instances together for the crossfade, then the old schedule is returned through the same queue and freed on the main thread. Pending structural requests coalesce on the main thread before one recompile.

A Module `bypass` change follows the same 5 ms equal-power crossfade path per Voice. A bypassed Node has no prepared `ModuleInstance`; its `Bypass` operation copies the documented routing or writes zero, and finishes its Parameter ramps without generating Parameter frames. Returning from bypass prepares a fresh instance from reset and fades its Inlets in over the same crossfade. Unfinished fades carry over unchanged through any schedule swap, including edits queued in the same buffer; old Nodes stay alive until their fade ends, bounded by the deferred return capacity. The schedule without bypass has the same operations as before.

`Engine::reset()` runs on the audio thread without allocating or freeing memory. It clears all Voices and the `Notes` list, Module state, delay tails, Feedback buffers, Boundary windows, Outlet buffers, converters, the Safety Limiter and the host buffers. `NoteEnd::frame` is the sample offset within the current `Engine::process` call. The CLAP shell adds its process-range offset so `NOTE_END` carries the real host sample time.
