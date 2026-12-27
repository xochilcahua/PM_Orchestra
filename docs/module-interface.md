# The Module interface

This is the contract in `<pmo/module.h>` that a Module author must follow. The Engine side is in `<pmo/module_instance.h>`; see `docs/core-api.md`.

## Forms

A Module is a struct with a static `info`, a default constructor, `prepare`, `reset` and `process`, in one of two forms.

- Scalar: one object per Lane, `reset()` and `process(const LaneIo&)`.
- SIMD: one object per Lane Group, `reset(m4 lanes)` and `process(const GroupIo&)`.

Start with the scalar form. Use the SIMD form only where a benchmark shows a gain. A Module has one form, not both.

```cpp
struct Gain {
  enum In { kIn };
  enum Param { kGain };
  enum Out { kOut };
  static constexpr pmo::PortInfo inlets[] = {{"in", "In"}};
  static constexpr pmo::PortInfo outlets[] = {{"out", "Out"}};
  static constexpr pmo::ParamInfo params[] = {{"gain", "Gain", 0.0f, 2.0f, 1.0f}};
  static constexpr pmo::ModuleInfo info = {"gain", "Gain", inlets, outlets, params};

  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) {
    for (int i = 0; i < io.frames; ++i)
      io.out(kOut)[i] = io.in(kIn)[i] * io.param(kGain)[i];
  }
};
PMO_MODULE(Gain);
```

The enum values are indexes into the `info` arrays. SIMD `reset` takes the Lanes to reset; SIMD `process` takes `const GroupIo&`.

## Describing a Module

`ModuleInfo::type`, every Inlet, Outlet and Parameter `id` is stored in Patches. Never rename one that was released. `type` is unique among all Modules. An Inlet `id` is unique among the Module's Inlets, an Outlet `id` among its Outlets, and a Parameter `id` among its Parameters. Labels are shown to the user and are free to change. `ModuleInfo::group` is the Module's group in `docs/modules.md`; `ModuleInfo::help` is its short description there.

`Setup::sample_rate` is the internal rate in Hz. `Setup::max_frames` is the block size. Do not store a global sample rate; keep state in members.

## Units, Parameters and Curves

A Parameter's `Unit` is also the unit a Cable into it adds in.

- `Plain`: no unit.
- `Semitones`: a pitch or frequency as a MIDI note number. 69 is 440 Hz. Shown in Hz.
- `Decibels`, `Seconds` and `Hertz`: as named.
- `Choice`: an index from 0 to `max`. `min` is 0. It takes no Cables.

Parameters arrive complete: smoothed, modulated, cabled, and inside [`min`, `max`]. A Choice is a whole number and is constant within a block. Read it with `int(io.value(p))`.

A Choice value is stored in Patches as an index. Its options are append-only. Never reorder or remove one. Add new ones at the end: raise `max` and append its label to `ParamInfo::options`. `options` holds exactly `max + 1` labels for a Choice and is empty otherwise.

`ParamInfo::curve` says how the knob, the Control Slot and the host lane travel through the range. The formulas are only in `<pmo/param_map.h>`; the window, the Control Bay, the host, the MCP server and the Engine all call them. Choices ignore the curve.

| Curve | Use |
| --- | --- |
| `Curve::linear()` | the default: pitch and cutoff in semitones, mixes, amounts that sound even |
| `Curve::logarithmic()` | ranges above 0 where the ear hears ratios and the middle falls well by itself |
| `Curve::middle(v)` | `v` sits at the middle of the knob. `v` below the centre opens the low end and works with `min` 0; `v` above it is a fader |
| `Curve::two_sided(v)` | zero exactly at the middle, `v` half way to each end |
| `Curve::core(low, high)` | semitones: linear from `low` to `high`; an end outside them gets 5 % of the travel |

A pitch or cutoff in semitones is linear or `core`, never another curve: a note number is already a logarithm. Fine tuning is a detune and is two-sided. Ranges may be widened, never narrowed; ids, units and defaults stay. `tests/ui/test_knob_curves.cpp` checks every Parameter of every Module, and a new Parameter needs a row with its usual values there. `docs/design/knob-curves.md` has the measurements.

`ParamInfo::jump` is for a non-continuous Parameter such as Noise Seed. A change writes the new value from its own frame on, without the 5 ms ramp.

## Structural Choices

`ParamInfo::structural` may be true only on a `Choice`. A structural Choice decides how much state a Module allocates in `prepare`, such as the number of strings, Modes or delay buffers. It takes no Cables and is not smoothed.

`Setup::structural` is indexed like `ModuleInfo::params`: each structural Parameter holds the prepared Choice index, and every other entry is 0. Read the structural values in `prepare`. A structural Choice value is fixed for the prepared instance.

A change of a structural Choice, from a Patch edit, Patch load, Control Slot or host automation, never takes effect on the audio thread. The running instance keeps its prepared value while the audio thread posts a request. The main thread builds and prepares a fresh instance, per Lane or Lane Group as the Module's form requires, and hands it over with the next schedule swap at a quantum boundary. Requests that arrive while one is pending coalesce to the latest value. On the swap the new instance starts from reset: sounding Voices are not cut. The old instance fades out and the new one fades in over 5 ms at the Module's Outlets with equal-power gains, then the old instance is freed on the main thread. A second change during a fade chains from the running mix without cutting it. The audio thread never allocates or locks.

Host automation of a structural Control Slot is allowed. Each value change costs a fresh `prepare` and a short equal-power crossfade at the Module's Outlets.

## prepare

`prepare(setup)` runs on the main thread. It may allocate. It is called once per object, before anything else. A scalar Module has one object per Lane; a SIMD Module has one per Lane Group. `setup.structural` carries the prepared structural Choice values for this object.

## reset

`reset` runs on the audio thread and must not allocate. A new Voice starts here. Clear the sounding state. For the SIMD form, clear only the Lanes set in `lanes`.

Every Lane is reset between `prepare` and its first `process`.

## process and frames

`process(io)` runs on the audio thread. Render `io.frames` frames. No allocation, locks, I/O or exceptions.

`frames` is the Patch block size: 1, 2, 4, 8, 16, 32 or 64. It equals `Setup::max_frames` and never changes while the object lives.

Every pointer from the Io types is valid and 16-byte aligned. No output overlaps an input.

Write every frame of every Outlet in every block.

A scalar Module is called only for sounding Lanes. A SIMD Module always computes all four; what it writes in a Lane that is not sounding is ignored.

A Module is never told whether it runs per Voice or once per Patch.

Subnormal numbers are flushed to zero.

## Io types

`LaneIo` is what a scalar Module sees: one Lane, `frames` contiguous samples per signal. Signal `i` of each kind is at base plus `i * stride`. It is made by the Engine's adapter, not by Modules.

`GroupIo` is what a SIMD Module sees: one Lane Group, with the same calls on `f4`. It is made by the Engine's adapter, not by Modules.

`in(i)` returns zeros when nothing is cabled. `param(p)` returns one value per frame. `value(p)` returns the block's last frame. `out(o)` is writable.

`transport()` returns the host transport for tempo sync. It is the same for every Lane and constant within a block. `tempo` is in beats per minute. `beat` is the position in beats at the first frame of the block.

Keep all state in members. No mutable `static`, no `rand()`, no global sample rate.

## Parameters and steady

`steady(p)` is true when every frame of this block equals the last value of the previous block. A result computed from `value(p)` stays right while `steady(p)` is true. `steady(p)` is false in a Lane's first block after a reset, so a cache filled under `if (!io.steady(p))` needs no first-time flag. `data` can change while `steady` stays true, so a cache of it must compare the pointer, and also a revision if a new object could reuse the address of a freed one. This also holds across a schedule swap: the first block after one compares with the last value the Module saw before it. A cache filled from moving values must compare the values it was built from; `steady` alone does not say that the cache is up to date.

For `GroupIo`, `steady(p)` is true only when it is true for all four Lanes.

## Inlets and connected

`connected(i)` is true when a Cable is on that Inlet.

`PortInfo::copies` is for Inlets only. It names the Inlet whose signal this Inlet takes while it has no Cable. `connected()` stays false for an Inlet without its own Cable, even when it copies.

## Rng

`io.rng()` is the only source of randomness. It is this Lane's own generator, seeded by the Engine. For `GroupIo`, each Lane draws from its own generator, as the scalar form would. Every draw advances all four generators of the Lane Group.

## Gates

Read gates with `GateReader`, to the sample. One comparison per block misses retriggers.

High means above 0.5. Call `step()` once for every frame, in order. Call `reset()` from the Module's `reset`. After a reset the gate counts as low, so a gate that is already high is a Rise at once. `GateReader4` does the same per Lane of a Lane Group.

## Bypass

A Module marked `bypass` in the Patch is not processed after its 5 ms equal-power crossfade. Its Outlets carry the bypass routes in this table. `Pass` routes copy the named Inlet to the named Outlet per Voice (the Engine's normal Inlet copy applies first, so an unconnected Right Inlet copies Left); Outlets not named in a row output 0. `Silence` outputs 0 on every Outlet, which is also the rest value for control sources. `Cannot be bypassed` rejects compilation when `bypass` is true.

| Module | Type | Bypass result | Inlet to Outlet routes |
| --- | --- | --- | --- |
| Note In | `note_in` | Cannot be bypassed | |
| Voice Mix | `voice_mix` | Cannot be bypassed | |
| Audio In | `audio_in` | Cannot be bypassed | |
| Audio Out | `audio_out` | Cannot be bypassed | |
| Envelope | `envelope` | Silence (rest 0) | |
| LFO | `lfo` | Silence (rest 0) | |
| Analog Osc | `analog_osc` | Silence | |
| Wavetable | `wavetable` | Silence | |
| Operator | `operator` | Silence | |
| Additive | `additive` | Silence | |
| Noise | `noise` | Silence | |
| Strike | `strike` | Silence | |
| Particles | `particles` | Silence | |
| Filter | `filter` | Pass | `in` to `out`; `lp`, `bp`, `hp` output 0 |
| Analog Filter | `analog_filter` | Pass | `in` to `out` |
| EQ | `eq` | Pass | `left` to `left`, `right` to `right` |
| Drive | `drive` | Pass | `in` to `out` |
| Chorus | `chorus` | Pass | `left` to `left`, `right` to `right` |
| Phaser | `phaser` | Pass | `left` to `left`, `right` to `right` |
| Frequency Shifter | `freq_shifter` | Pass | `in` to `up`, `in` to `down` |
| Delay | `delay` | Pass | `left` to `left`, `right` to `right` |
| Reverb | `reverb` | Pass | `left` to `left`, `right` to `right` |
| Compressor | `compressor` | Pass | `left` to `left`, `right` to `right`; `sidechain` ignored, `envelope` outputs 0 |
| Blown | `blown` | Pass | `in` to `out` |
| Modal | `modal` | Pass | `in` to `left`, `in` to `right` |
| String | `string` | Pass | `in` to `left`, `in` to `right` |
| VCA | `vca` | Pass | `in` to `out` |
| Mixer | `mixer` | Pass | `in1_l` to `left`, `in1_r` to `right`; In 2-4 ignored |
| Math | `math` | Silence | |
| Range | `range` | Pass | `in` to `out` |
| Compare | `compare` | Silence | |
| Hold | `hold` | Pass | `in` to `out` |
| Slew | `slew` | Pass | `in` to `out` |
| Comb | `comb` | Pass | `in` to `out` |
| Function | `function` | Silence | |
| Convert | `convert` | Silence | |
| Values | `values` | Silence | |
| Accumulate | `accumulate` | Silence | |
| Statistics | `statistics` | Silence | |
| Logic | `logic` | Silence | |
| Select | `select` | Silence | |
| Route | `route` | Pass | `in` to `out1`; Out 2-8 output 0 |
| Edge | `edge` | Silence | |
| Chance | `chance` | Silence | |
| Clock | `clock` | Silence | |
| Transport | `transport` | Silence | |
| Divider | `divider` | Silence | |
| Counter | `counter` | Silence | |
| Timer | `timer` | Silence | |
| Rhythm | `rhythm` | Silence | |
| Gate Length | `gate_length` | Silence | |
| Gate Delay | `gate_delay` | Silence | |
| Random | `random` | Silence | |
| Quantizer | `quantizer` | Silence | |
| Follower | `follower` | Silence | |
| Table | `table` | Silence | |
| One Pole | `one_pole` | Pass | `in` to `out` |
| Crossfade | `crossfade` | Pass | `left_a` to `left`, `right_a` to `right`; `left_b`, `right_b` ignored |
| Pan | `pan` | Pass | `in` to `left`, `in` to `right` |
| Mid/Side | `mid_side` | Pass | `a` to `out_a`, `b` to `out_b` |
| CC In | `cc_in` | Silence | |
| Curve | `curve` | Pass | `in` to `out` |
| Expression | `expression` | Silence | |
| Meter | `meter` | Pass | `in` to `out` |
| Scope | `scope` | Pass | `in` to `out` |
| Segments | `segments` | Silence | |
| Sequencer | `sequencer` | Silence | |

Changing a Module's `bypass` live crossfades over 5 ms per Voice from the old output to the new output with equal-power gains. On return the fresh instance's Inlets fade in over the same 5 ms, and the zero-input response fades with the output so offsets and bias do not step. Unfinished fades carry over through any later schedule swap, and old Nodes stay alive until their fades finish, bounded by the Engine's deferred-return capacity. A Module returning from bypass starts from reset with no old tail. The bypassed Module has no prepared instance, allocates nothing on the audio thread, and is not processed after the fade. A Module type outside this table has no bypass rule and fails compilation if marked bypassed; the per-Module test checks every registered Module has a row.

## Optional members

`int max_silent_frames() const` runs on the audio thread. It is the longest silence, in frames, that can still be followed by sound without new input. A delay line returns its current delay time. A Voice is not ended sooner than this. The default is 0. A Module that holds an event for later, such as a delayed Gate, returns `kEventWaiting` until the event has happened; the Engine then starts its silence check anew, so the Voice has time to sound. In the SIMD form the function may take `int lane` (0 to 3) and answer for that Lane alone. A waiting event keeps a Voice only when a signal from Note In reaches the Module, and no Module whose `ModuleInfo` says `runs_by_itself` (Clock, LFO, Random, Noise and the oscillators) drives it through its Inlets, directly or through others. Inlets whose `PortInfo` says `only_scales` (Velocity) do not count, because they start no event. So a Clock cannot hold silent Voices, also when the note resets it or a Module behind it, and never beyond Max Tail.

`static std::shared_ptr<const Data> load(const pmo::Json& data, const pmo::Setup&)` runs on the main thread. It turns the Module's `data` from the Patch, such as a Mode Table or a Wavetable, into an immutable object. Read it in `process` with `io.data<Data>()`. `data()` returns null when the Module has no `data`; an edit can change the pointer between two blocks, without a reset.

To reject the data, throw a `std::exception` whose `what()` tells the user what is wrong, or return null. The whole Patch is then refused. `load` may be called more than once for the same data. It is not called for a Module without `data`. Include `<nlohmann/json.hpp>` in the file that defines `load()`; `<pmo/module.h>` only declares `Json`.

## Rules for authors

- Use `pmo::math` for `exp2`, `tan`, `sin` and similar, not libm.
- Keep all state in members.
- Write every frame of every Outlet in every block.

## Registration

`PMO_MODULE(M)` registers a Module under its `ModuleInfo::type`. Write it once, in a `.cpp` file, at namespace scope in the Module's own namespace.

Link that file as a CMake `OBJECT` library. The linker drops an unreferenced file of a static library, and the Module with it. An `OBJECT` library linked into a `STATIC` library is not linked into programs that use that static library, so its self-registered Modules are dropped too; link the `OBJECT` library directly into the program or shared library.

Registering never fails. `Registry::check()` reports duplicate types and other mistakes at startup.
