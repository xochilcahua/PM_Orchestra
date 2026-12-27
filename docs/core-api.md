# Core API contracts

Contracts from the core and core/testing headers that names and types do not already say. The Module contract is in `docs/module-interface.md`; the Engine is in `docs/engine.md`.

## `<pmo/module_instance.h>`

`GroupSignals` is one Lane Group for one block. Arrays are indexed like the `ModuleInfo` arrays; every signal is `frames` interleaved `f4`. The caller keeps the guarantees of `<pmo/module.h>`: no null pointers, no Outlet overlapping an Inlet or Parameter, Parameters in range. A signal that is the same for every Lane can be one shared buffer. Inlets are zeros where nothing is cabled.

Per Parameter, a `steady` bit means every frame of that Lane equals its last value of the previous block. Set the bits of Lanes that are not sounding. Resets need no care: the instance reports not steady in a Lane's first block after a reset.

`ModuleInstance::prepare` is main thread: allocate everything, then reset every Lane; call once, before the rest. `reset` and `process` are audio thread; neither they nor what they call in this library allocates or locks.

In `process`, `active` has the sounding Lanes. A scalar instance ignores bits beyond its Lane count, is not called in other Lanes, and their Outlets come out zero. What a SIMD Module writes in a non-sounding Lane is meaningless and must be ignored.

Lane `l` is Lane `l % kLanes` of group `l / kLanes`. `deinterleave`/`interleave` need `frames` of 1, 2 or a multiple of 4 and a stride that is a multiple of 4; inactive Lanes are written as zeros on the way out.

`RegistryEntry::make` is main thread: a new instance for `lanes` Lanes; call `prepare` before using it. `load`, when present, throws what the Module's `load()` throws; `load_data()` turns that into a message.

## `<pmo/patch.h>`

Patch JSON, format 1. Plugin state and presets are both this document. Main thread only.

`format` is required and is 1. `settings.polyphony` is 1 to 128. `glide_time` is seconds and is 0 or more. `note_priority` is `last`, `low` or `high`. `rate_class` is `eco`, `normal` or `high`. `block_size` is 1, 2, 4, 8, 16, 32 or 64. `seed` is 0 to 2^64 - 1. A module `id` is 0 to 2^32 - 1 and unique in the Patch. An exposed Control Slot is 0 to 63. A module `type` is a `ModuleInfo::type`. `pos` is the position in the Patch Bay.

Every key is optional unless required. Absent Parameters get their `ModuleInfo` default. A Parameter outside its range is clamped on load, not rejected, so a Patch still loads after a Module's range has been narrowed. A Choice outside its options is rejected: the nearest index would be an unrelated option, and a Choice is stored as its index.

The optional saved fields are held in `std::optional` members so an absent field stays absent on save while an explicitly saved default stays present. A Patch has optional `name`, `author` and `notes` strings and `tags`, an array of strings; their absent defaults are `""` and `[]`. A Module has optional `label`, a string defaulting to its `ModuleInfo::label`; `bypass`, a boolean defaulting to false; and `density`, one of `exp`, `cmp` or `min` (`ModuleDensity::Expanded`, `Compact`, `Minimal`), defaulting to `exp`. An Exposed Control has optional `group`, a string defaulting to the Module's effective label (its saved `label`, else its `ModuleInfo::label`); `widget`, one of `knob`, `vslider`, `tick`, `dropdown` or `switcher` (`ControlWidget`), defaulting to `dropdown` for a Choice Parameter and `knob` otherwise; `curve`, one of `LINEAR`, `LOG` or `EXP` (`ControlCurve`), defaulting to `LINEAR`; and `visible`, a boolean defaulting to true. A `density`, `widget` or `curve` string this version does not know is kept in the matching `density_raw`, `widget_raw` or `curve_raw` member, the enum member stays empty so the default applies, and saving writes the original text unchanged; setting the enum makes saving write its canonical value instead. A non-string `name`, `author` or `notes`, or a `tags` value that is not an array of strings, is kept as unknown data under its original key in `Patch::unknown` and the field stays empty, so an old Patch with another JSON type there still loads and saves it back unchanged. Wrong JSON types for `density`, `widget`, `curve`, `label`, `bypass`, `group` or `visible` reject the document with an error naming the field. Setting `bypass` to true on a Module whose bypass rule forbids it (`audio_in`, `audio_out`, `note_in`, `voice_mix`) is also rejected.

Keys this version does not know are kept at every level and saved again, including `params` ids the Module does not have. The `unknown` members hold those keys: a JSON object, usually empty. After loading, `params` holds every Parameter of the Module, in range.

Cable array order is the drawing order. It decides where Feedback Cables fall. In a Cable target, exactly one of `inlet` and `param` is set. An exposed `label` defaults to the Parameter's own label.

`data` goes to the Module's `load()`; if that fails, the Patch fails. A Module without a `load()` ignores its `data`, which is kept. A document nested more than 100 levels deep is rejected.

`load_patch` replaces the Patch with the document, or returns an error and leaves the Patch as it was. It never throws. The error is for the user: it says where in the document and what is wrong. Each Module's `load()` is run with `{sample_rate, the Patch's block size}` to check its `data`; the result is discarded, and the Engine loads again with the Setup it runs at.

Saving is deterministic: known keys in a fixed order, then unknown keys sorted. The Patch key order is `format`, `name`, `author`, `tags`, `notes`, `settings`, `modules`, `cables`, `exposed`; a Module is `id`, `type`, `label`, `bypass`, `density`, `params`, `data`, `pos`; an Exposed Control is `module`, `param`, `label`, `slot`, `group`, `widget`, `curve`, `visible`. Absent optional keys are omitted, so old Patches without them save as before. `params` and the insides of `data` are sorted; whole numbers without a fraction; numbers reload to the same value; two-space indent and a final newline. Every number in the Patch must be finite. Invalid UTF-8 in strings is replaced. `load_patch` and `save_patch` are main-thread only; the optional fields add no audio-thread processing or allocation.

## `<pmo/registry.h>`

`PMO_MODULE` fills `Registry::global()` before `main()`; after that it only changes if `add()` is called, so it can be read from any thread. `find` returns null for an unknown type; the pointer is valid until the next `add()`. `entries()` is sorted by type string, so the order does not depend on how the program was linked. `ensure_builtin_modules()` keeps the Engine's `audio_in` and `audio_out` registrations linked in programs that otherwise do not call the Engine.

`check()` is the startup check: one message per problem, empty when all is well. It finds duplicate type strings, missing or duplicate ids, and Parameter ranges that make no sense.

`index_of` returns the index of the port or Parameter with an id, or -1, on any of the `ModuleInfo` arrays.

`load_data` requires `entry.load` to be non-null. It returns the Module's data, or null with the reason in `error` if `load()` threw or returned null. Main thread.

## `<pmo/engine.h>`

`compile` returns a schedule and an error string: on failure the schedule is null and the error is set; on success the error is empty. See `docs/engine.md` for compilation, ownership and the operation list. The overload taking a `NodeCache*` reuses unchanged Module instances on the main thread and writes the updated cache for later live edits.

`Event::Kind` is `Param`, `Slot`, `NoteOn`, `NoteOff`, `NoteExpression`, `ParamMod`, `NoteChoke`, `Sustain`, `PitchBend`, `ModWheel` or `Expression`. `ParamMod` uses `index` as the Control Slot and `value` as the modulation amount; `port`, `channel`, `key` and `note_id` are the CLAP address with -1 wildcards (all -1 is global). `NoteOn` and `NoteOff` use `channel`, `key`, `note_id`, `velocity`, `release_velocity`, `retune` and `port`; `NoteExpression` uses `index` as 1 Tuning, 2 Pressure, 3 Brightness and `value`; `Sustain` uses `channel` and `value > 0.5`; `NoteChoke` uses the wildcard address. `PitchBend` uses `value` as the normalized -1..1 bend and `bend_semitones` as the pitch bend in semitones; `ModWheel` and `Expression` use `value` as 0..1. Their address uses `port`, `channel`, `key` and `note_id` with -1 wildcards (channel messages use `key = note_id = -1`). `Engine::voice_guard_events()` counts Voice Guard silences since compile.

`<pmo/controllers.h>` is the on-screen performance entry point: `Controller` is `PitchBend = 0`, `ModWheel = 1`, `Expression = 2`; `LiveControllers` has `set(Controller, float)`, `release(Controller)` (Pitch Bend returns to 0, the others hold), `position(Controller)`, and the audio-side `take(Controller, float&)` and `publish(Controller, float)`. They are lock-free and allocate nothing. The shell owns one `LiveControllers` and passes it to the GUI; pending on-screen moves enter the audio thread as the same Engine events as MIDI before host events in the same process call, and positions are playing state outside the Patch.

`Engine::set_note_end_callback` receives one `NoteEnd` for each host note when its Voice ends, is stolen, is choked or is merged; `NoteEnd::frame` is its offset within the current `Engine::process` call. `Engine::post_schedule`, `Engine::post_param`, `Engine::post_slot` and `poll_replaced` connect the main and audio threads through single-producer, single-consumer queues: schedule swaps, Parameter edits and Control Slot edits share the edit queue and apply in posting order at a block boundary, the audio thread never frees memory, and the main thread drains returned schedules and must not drop a Node on the audio thread. `Engine::queued_edits` tells how many edits wait. `post_schedule` returns false if the queue is full, if 64 swaps already wait or if the schedule changes block size, rate class or host rate, which need a restart. `Engine::reset()` runs on the audio thread and clears Voices, Module state, delay tails, Feedback and Boundary state, Outlet buffers, converters, the Safety Limiter and host buffers without allocating or freeing memory. `CompiledSchedule::live_count()` counts live compiled schedules. `output_converter_delay(octaves)` is shared with the CLAP shell.

`PatchEditor` owns a Patch and Node cache for main-thread edits: `add_module`, `delete_module`, `add_cable`, `delete_cable`, `set_parameter`, `set_cable_amount`, `set_data`, `set_bypass`, and `set_settings`. Each edit marks the Patch dirty. `build()` compiles the current Patch with the editor's cache without posting. `flush(engine)` compiles the latest Patch and posts it, returning false and leaving the Patch dirty and `error()` set when the queue is full or when the Patch changes block size, rate class or host rate. `set_bypass(module, bypass)` sets the Module's optional saved `bypass` field, returns false for an unknown Module or a Module type that cannot be bypassed (`note_in`, `audio_in`, `audio_out`, `voice_mix`) with `error()` set; a live bypass change keeps unchanged Modules' state and crossfades the changed Module over 5 ms per Voice, preparing a fresh reset instance when it returns from bypass; it allocates nothing on the audio thread. `idle(engine)` flushes and then frees every schedule returned by `poll_replaced()`. `delete_module` removes the Module's Cables and Exposed Controls; `add_cable` appends in drawing order. Mono, legato and note priority settings update the running note list in one call without rebuilding instances: the winner is evaluated again under the target rules, its Voice is kept or moved, and other gated Voices end with the 2 ms click correction. The Engine owns a fixed-size note list of up to 2049 active notes (under 256 KB) with port, channel, key, id, velocity, Expression state and key-down, pedal-held, ending and Voice state: off, choke and Note Expression match strictly by id with -1 wildcards; mono and legato keep every held note; off or choke of the sounding note falls back by note priority to the next held or pedal-held note; legato moves and mono retriggers; the pedal holds released notes and lifting it never ends a note whose key is down; a new note beyond 2049 active notes ends the oldest released note, or the oldest active note if all are down, with `NOTE_END`. Every host note receives one `NOTE_END`. `sst-voicemanager` runs only in poly mode and decides Voice allocation and stealing at the Polyphony limit; switching to poly starts active notes in press order under that limit. A new mono or legato note always gets a Voice, stealing the oldest releasing Lane with the 2 ms correction and that note's `NOTE_END` if every Lane holds a tail; a failed Voice start is reported to Notes so no note stays marked sounding without a Voice. A note that holds no Voice when it ends, or whose Voice moves on to another note, sends its `NOTE_END` at the end of that same block whatever else sounds, and never before its key and pedal are up. In mono and legato, a sounding note change while a Voice is held glides the key pitch in a straight line in semitones over `glide_time` from the value reached at the event frame, with Tuning added on top; a new note during a glide starts from the pitch reached so far, a note after all keys are up starts at its own pitch, poly mode never glides, and a choke that falls back to another held note glides to it. Glide state resets on a fresh Voice start, steal or choke, and a live `glide_time` change applies from the next note; a live mode or priority change that moves a Voice starts its glide at frame 0 of the swap block. The pedal state is kept per port and channel and survives a Polyphony change with the new note list. Polyphony changes end all Voices with `NOTE_END` at the swap frame and the Audio Out click correction.

`has_structural_request()` may be called from any thread and says whether a structural Choice change is waiting. `take_structural_requests()` runs on the main thread and returns at most one latest `StructuralRequest {module, param, value}` per Module Parameter, clearing them. Audio-thread events for a structural Choice post a request and leave the running `ParamSource` at its prepared value; they do not change the sound directly. Requests arriving while one is pending coalesce to the latest value. Each compiled schedule owns a mailbox sized to its structural Parameters, so no pending request is dropped or misrouted; the mailbox is freed on the main thread with its retired schedule. `live_structural_mailboxes()` reports the live count and `full_structural_mailbox_posts()` counts posts that found no slot, which is 0 for a valid schedule. A request whose value already equals the prepared value needs no recompile.

`compile(..., &cache)` compares the Patch's structural Choice values with `NodeCacheEntry::structural` and compares Module type, per-Voice role, Lane shape, Polyphony, block size, host rate and internal rate. An unchanged entry reuses its instance; a changed structural value creates and prepares a fresh instance for the Module, per Lane or Lane Group as its form requires. A change of Module type, role or those settings also prepares a fresh instance; a `data` change swaps only the data pointer. On the swap the new instance starts from reset and the old one fades out while the new fades in at the Module's Outlets over 5 ms with equal-power gains. A second change during a fade chains from the old instance's running mix without a cut. The audio thread runs both instances without allocating or locking. The schedule holding the old instance is returned through `poll_replaced()` only after the fade, so the old instance is freed on the main thread.

## `<pmo/lanes.h>`

`f4` is four floats, one per Lane; `m4` is one true/false per Lane. Backed by SSE on x86-64 and NEON on arm64 through SIMDe. Every operation is bit-identical to the same operation per Lane on plain `float`, provided the build uses `-ffp-contract=off`.

`kLanes` is 4, Lanes per Lane Group. `kMaxFrames` is 64, the largest block the Engine hands to a Module. `f4(float)` broadcasts, implicit on purpose. Lane Group memory is interleaved: frame `i` of an `f4[frames]` buffer is 4 contiguous floats, Lane `l` at frame `i` being element `4*i + l`. `load`/`store` are unaligned.

`!=` is true on NaN; other comparisons follow IEEE. `select` is bitwise per Lane, so every bit of the chosen operand is preserved, NaN payloads included. `min`/`max` are `a < b ? a : b` and `a > b ? a : b` per Lane: a NaN operand or equal operands return `b`.

## `<pmo/math.h>`

`pmo::math` are deterministic replacements for libm. Modules use these, never libm. Every function exists for `float` and for `f4`, is built only from IEEE add, sub, mul, div, compare and exact integer bit moves, and gives bit-identical results per Lane on every CPU. The build uses `-ffp-contract=off` and no fast-math. Polynomials are written once on the Lane type, so scalar and `f4` cannot drift apart.

Accuracy, checked over 10^6 points per function:

- `exp2`: relative error at most 1e-6 on [-24, 24]; valid input [-126, 127], clamped outside.
- `log2`: absolute error at most 1e-6 on [2^-24, 2^24]; input below FLT_MIN is treated as FLT_MIN.
- `sin`, `cos`: absolute error at most 1e-6; any `|x|` up to about 1e4 radians by Cody-Waite reduction.
- `tan_pi`: `tan(pi x)`, odd in `x`; relative error at most 1e-5 on [0, 0.49]; `|x|` clamped to 0.4999.
- `tanh`: absolute error at most 1e-6; saturates to plus or minus 1 for large `|x|`.

`exp2`, `log2`, `tan_pi` and `tanh` treat NaN like the clamp bound and return finite values, as do `note_to_freq` and `db_to_gain`. `sin` and `cos` propagate NaN, so a NaN phase stays visible to the Voice Guard. Scalar `min`/`max` are `a < b ? a : b` and `a > b ? a : b`, so NaN or equal operands return `b`. `note_to_freq` takes a MIDI note number in semitones, 69 = 440 Hz. `db_to_gain` is 10^(db / 20).

## `<pmo/rng.h>`

Per-Lane generator, Engine-owned, seeded from Patch seed, Module id and Lane. The algorithm is fixed once recorded in the golden list in `tests/test_rng.cpp`; changing it breaks seeded-render reproducibility and needs a reviewed decision.

Seeding mixes a splitmix64 finalizer chain over (patch seed, module id, lane), each part added to a golden-ratio constant, so the three parts are not interchangeable. The 128-bit state is four 32-bit words from successive SplitMix64 outputs; a zero state is replaced by a fixed non-zero one. The generator is xoshiro128** with 32-bit output.

`uniform()` is `(next_u32() >> 8) * 2^-24`: exactly representable, in [0, 1). `uniform_signed()` is in [-1, 1).

## `<pmo/param_map.h>`

Slot values are clamped to [0, 1]; a NaN slot maps to 0, hence to `min`. Slot 0 gives exactly `min` and slot 1 exactly `max`. A Choice takes the nearest index, `int(slot * max + 0.5)`. Choice Parameters ignore the curve. The inverse returns 0 when `max` is not greater than `min`.

`CurveMap(min, max, curve)` holds the constants of one curve and maps both ways in double precision: `value(slot)` and `slot(value)`. A `middle(m)` curve is `min + (max - min) (2^(k s) - 1) / (2^k - 1)` with `r = (max - m) / (m - min)` and `k = 2 log2 r`; `logarithmic` is the same with `m = sqrt(min max)`; `two_sided` applies it to each side of zero. `Curve::scaled(f)` gives the same curve for a range in other display units. The Engine keeps one `CurveMap` per Parameter, so the audio thread only evaluates.

A slot is a 32-bit number, so a curved value can come back from it one rounding step away. `stored_or_from_slot` therefore returns the stored value when the slot is the one that value has, and the Engine plays the Patch's own value while its Control Slot rests there.

Patches store a Parameter's value in its own unit, never the slot value, so a changed curve changes no Patch. It does change what an old host automation lane means, because hosts record slot values. After 1.0 the knob curves of many Parameters changed; `docs/modules.md` names the present curve of each, and a lane recorded in 1.0 for a changed one must be drawn again. Among them, these went from the fourth-power curve of 1.0 to linear: Cutoff of Filter and Analog Filter, the four EQ frequencies, Pitch of Modal and Blown, and Hardness of Strike. A note `n` that was recorded at slot `(n / 127)^(1/4)` now sits at `n / 127`.

## `<pmo/denormals.h>`

`DenormalGuard` flushes subnormals to zero for the lifetime of the scope. x86-64: MXCSR FTZ and DAZ. arm64: FPCR FZ. The previous control word is restored on exit, so guards nest. Control state is per thread.

## `<pmo/dsp/adaa.h>`

First-order ADAA for hard clip and `tanh`. `process(x)` returns `(F(x) - F(x_prev)) / (x - x_prev)`, the shaper averaged over the straight line from the previous input; the output is the shaped signal delayed half a sample. When the inputs differ by less than 1e-2, the shaper at their midpoint is used. Inputs are limited to plus or minus 16 first. `clip_ad` is `x^2 / 2` for `|x| <= 1` and `|x| - 1/2` beyond; `tanh_ad` is `ln cosh x`. `reset(m4)` clears only the masked Lanes.

## `<pmo/dsp/dc_blocker.h>`

`y[n] = x[n] - x[n-1] + r y[n-1]`. The default pole `r` is 0.995. `reset(m4)` clears only the masked Lanes.

## `<pmo/dsp/delay_line.h>`

`prepare(max_delay)` is the only allocation: room for reads of up to `max_delay` samples back. It clears. `read(d)`: `d = 0` is the newest sample, `d = 1` the one before. `read_lagrange3(delay)` is valid for `1 <= delay <= max_delay - 2`; its four taps are at integer delays `floor(delay) - 1` to `floor(delay) + 2`. `reset` is constant time; `reset(m4)` clears only the masked Lanes. Reads return zero for cleared samples until they are overwritten. `clean()` is true once every sample a documented read can reach has been overwritten; the `_clean` and `_guarded` methods give the bit-identical unguarded and guarded forms.

## `<pmo/dsp/halfband.h>`

2x half-band up- and down-samplers: a polyphase pair of first-order all-pass cascades, order 12, steep coefficients, 104 dB rejection, transition band 0.01. Each stage is `y[n] = x[n-1] + a (x[n] - y[n-1])` at the lower rate. `HalfbandUp` takes one lower-rate input to two upper-rate outputs, earliest first. `HalfbandDown` takes two upper-rate inputs, earliest first, to one lower-rate output; the A branch takes the earlier sample and the B branch the later one of the previous pair, so the pair is causal: same filter and delay as `HalfbandUp`. Both have unity gain in the passband. `reset(m4)` clears only the masked Lanes.

## `<pmo/dsp/lane_mask.h>`

`LaneMask<T>` is `m4` for `f4` and `bool` for `float`. `all_mask`/`none_mask` and the `mask_*` operations map directly onto those types.

## `<pmo/dsp/one_pole.h>`

One-pole low-pass and high-pass in trapezoidal (TPT) form. The cutoff is pre-warped, so the gain at the cutoff is -3.01 dB at any sample rate. The cutoff is per Lane and cheap enough to set every sample; the cutoff ratio is clamped to [0, 0.499]. `reset(m4)` clears only the masked Lanes.

## `<pmo/dsp/pan.h>`

Equal-power pan: angle `(pan + 1) * pi / 4`, left is cos, right is sin. At or beyond the ends the result is forced: `pan <= -1` gives left 1, right 0; `pan >= 1` gives left 0, right 1.

## `<pmo/dsp/pink_noise4.h>`

Four-Lane pink noise. `seed_lane` seeds one Lane, with a zero seed replaced by a fixed non-zero one. The ported-source and licence notice stays in the header.

## `<pmo/dsp/rng4.h>`

Four-Lane xoshiro128** mirroring `Rng` per Lane. `load`/`store` convert between four `Rng` state-word sets and the Lane-wise state; `seed_lane` takes one Lane from an `Rng`. `uniform()` uses the same `2^-24` scaling as `Rng`; `uniform_signed()` the same signed scaling.

## `<pmo/dsp/safety_limiter.h>`

The MIT licence text and copyright notice in the header are licence, not API, and stay. `prepare(sample_rate)` rescales `attack_`/`release_` from their 48 kHz values and resets. `reset` sets the peak to 0.5. `process` treats a non-finite sample as 0, caps the peak detector at 100, soft-clips, and clamps the output to plus or minus the ceiling of 1.

## `<pmo/dsp/svf.h>`

Cytomic state-variable filter, trapezoidal integration. Modes: low-pass, high-pass, band-pass, notch, peak, all-pass, bell, low shelf and high shelf. `set` takes cutoff in Hz and Q per Lane; `gain_db` is used by Bell, LowShelf and HighShelf only, as `A = 10^(gain_db / 40)`. The cutoff ratio is clamped to [0, 0.499]; Q is clamped below at 0.05. `set` is cheap enough to call every sample; there is no block smoothing. Coefficients are computed in double and rounded once: in `float`, `1 + g (g + k)` loses the damping term at low cutoffs. `prepare` also resets; `reset` clears state and keeps coefficients. `reset(m4)` clears only the masked Lanes.

## `<pmo/dsp/u4.h>`

Four `uint32_t` Lanes. The four-argument constructor takes Lanes 0 to 3 in argument order. `load`/`store` are unaligned. Arithmetic and shifts are per Lane. `to_f4` converts each Lane to `float`.

## `<pmo/testing/module_rig.h>`

`ModuleRig` runs one Module, of either form, over any number of Lanes without an Engine, with the same adapter and the same guarantees as `<pmo/module.h>`. Signals are `[lane][frame]`; results are `[outlet][lane][frame]`.

```cpp
ModuleRig rig = ModuleRig::of<Gain>(RigConfig{.lanes = 5, .block = 16});
rig.set_inlet(Gain::kIn, in);
rig.set_param(Gain::kGain, gain);
RigResult r = rig.run(4800);
r.write_wav("gain.wav", Gain::kOut);
double ns = rig.bench(1.0);
```

Misuse throws `std::invalid_argument` with a message: a bad index, a Parameter outside its range, or a signal that is too short.

`RigConfig::block` is 1, 2, 4, 8, 16, 32 or 64. Lane `l` draws from `Rng(seed, module_id, l)`. `write_wav` writes one Outlet as 32-bit float WAV, one channel per Lane, and returns false if it cannot be written.

Signals are copied. Each needs every Lane and at least as many frames as are rendered. `set_inlet` puts a Cable on the Inlet, so `connected()` is true. A Parameter that is not set holds its default. `set_transport` takes a function of block index, counting from 0 in each run. `set_data` goes through the Module's `load()`.

`run` resets and reseeds every Lane, then renders; `frames` is a multiple of the block size. `bench` returns CPU nanoseconds per Lane per second of audio: the best of several measurements, each rendering `seconds` of audio from a reset, as often as the clock needs. The set signals must cover `seconds`. Use a multiple of four Lanes to compare the two forms fairly. `max_silent_frames()` is the largest of any Lane at this moment.
