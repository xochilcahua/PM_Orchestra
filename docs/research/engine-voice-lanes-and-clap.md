# Engine: Voice lanes, the Module interface and CLAP events

Research for issue #4, 2026-12-14. Line references are to the pinned commits in [Sources](#sources). "Measured" means measured for this report on one Apple M4 Pro with Apple clang 21; "unverified" means exactly that.

## 1. Decisions on one page

| Question | Decision |
|---|---|
| Lane memory | Lanes come in **Lane Groups of 4**, on every CPU. A signal is `f4[frames]` per group, i.e. sample-major with the 4 lanes side by side. Lane count is padded up to a multiple of 4. |
| SIMD | A small `f4` type of our own, backed by SSE on x86-64 and NEON on arm64 through SIMDe. Do not rely on auto-vectorising lane loops. |
| Writing a Module | Two forms of the same struct: `process(const LaneIo&)` handles **one lane with plain `float*` buffers**; `process(const GroupIo&)` handles one Lane Group with `f4*`. Start scalar; move to SIMD only where a benchmark pays for it. |
| Inlets, Parameters, modulation | A Module always reads a full, valid, audio-rate buffer. The Engine has already applied the Parameter value, Control Slot, per-Voice modulation, smoothing, Cables and clamping. Every Parameter except a Choice also accepts Cables. Cables **add**, in the Parameter's own unit. |
| Broadcast and summing | A once-per-Patch signal is one Lane Group with 4 equal lanes, so broadcast is a shared pointer. Voice Mix and automatic summing are the same schedule operation: add the active lanes. |
| Voices | Vendor `sst-voicemanager` (MIT) for allocation, stealing, mono, legato, note priority and sustain. Lanes are our own. |
| End of a Voice | Gate low, and peak-to-peak output at every Voice boundary below -90 dBFS for 50 ms (longer if a Module asks). A `Max Tail` Parameter on Voice Mix (default 20 s) stops Voices that never fall silent. |
| Stealing and choke | The lane is reset and reused at once. A decaying correction that continues the old value and slope is added at the boundary, so no spare lanes are needed. |
| Feedback Cable | The consumer runs before the producer and reads the producer's Outlet buffer from the previous block. No copy. The Cable drawn last in a loop is the delayed one. |
| Patch edits | Compile on the main thread; send the new Compiled Schedule through the same lock-free queue as Parameter edits; return the old one through a second queue to be freed. Module instances are shared between schedules, so they keep state. |
| Host buffers | Fixed blocks with a constant latency of **one block** (16 samples, 0.33 ms, by default). Output is then bit-identical whatever buffer sizes the host uses. |
| Internal sample rate | Host rate times a power of two, chosen by class: eco 22-24 kHz, normal 44-48 kHz (default), high 88-96 kHz. 2:1 half-band stages from `sst-filters`. |
| Determinism | `-ffp-contract=off`, no fast-math, flush denormals, Engine-owned random generators, no static mutable state in Modules. |
| CLAP | 64 Control Slots, range 0..1, modulatable per note. Prefer the CLAP note dialect natively and in VST3, and the **MPE dialect when wrapped as AU**. |
| VST3 and AU | Polyphonic modulation is lost in both. VST3 keeps note expressions if we opt in. AU keeps MPE only if we ask for raw MIDI. |

**Libraries:** nlohmann/json (MIT), SIMDe (MIT), sst-voicemanager and the part of sst-cpputils it needs (MIT), `HalfRateFilter` from sst-filters (GPL-3.0-or-later), moodycamel `ReaderWriterQueue` (Simplified BSD, with a zlib semaphore), doctest (MIT). All fit ADR-0003.

**ADR points that need a ruling:** see [section 9](#9-adr-check).

## 2. The Module interface

This is what a Module author sees; everything else belongs to the Engine. A prototype of it was compiled and run with both examples below. Not in that prototype: `GroupIo::rng`, `m4::all`, `PMO_MODULE`, `load`, `max_silent_frames`, and the `f4` helpers beyond arithmetic and `select`.

```cpp
namespace pmo {
inline constexpr int kLanes = 4;        // lanes in a Lane Group, on every CPU
inline constexpr int kMaxFrames = 64;   // largest block (ADR-0008)

struct f4;   // four floats, one per lane: + - * /, select, min, max, abs, floor
struct m4;   // one true/false per lane

enum class Unit : uint8_t { Plain, Semitones, Decibels, Seconds, Choice };
struct PortInfo  { const char* id; const char* label; };
struct ParamInfo { const char* id; const char* label; float min, max, def; Unit unit = Unit::Plain; };
struct ModuleInfo {
  const char* type;                     // stable: stored in the Patch JSON
  const char* label;
  std::span<const PortInfo> inlets, outlets;
  std::span<const ParamInfo> params;
};
struct Setup { float sample_rate; int max_frames; };

// What a scalar Module sees: one lane, `frames` contiguous samples per signal.
struct LaneIo {
  int frames;
  const float* in(int inlet) const;     // never null; zeros when there is no Cable
  bool  connected(int inlet) const;     // is there a Cable on this Inlet?
  const float* param(int p) const;      // audio-rate: smoothed, modulated, clamped
  float value(int p) const;             // the same at the last frame, for once-per-block code
  bool  steady(int p) const;            // unchanged since the last block: skip the recompute
  float* out(int outlet) const;         // write every frame
  Rng&  rng() const;                    // the only permitted source of randomness
};
// What a SIMD Module sees: one Lane Group. Same calls, f4 for float.
struct GroupIo { /* frames, in, connected, param, value, steady, out, rng as above, on f4 */ };

// Finds note starts and ends in a gate signal, to the sample.
struct GateReader {
  struct Edges { int on = -1, off = -1; };
  Edges scan(const float* gate, int frames);       // high means > 0.5
};
}
```

A Module is a struct with a static `info` and three functions:

| Function | Thread | Contract |
|---|---|---|
| `void prepare(const Setup&)` | main | May allocate. Called once per lane (scalar) or per Lane Group (SIMD) before first use. |
| `void reset()` / `void reset(m4 lanes)` | audio | A new Voice starts here. Clear the sounding state. No allocation. |
| `void process(const LaneIo&)` / `void process(const GroupIo&)` | audio | Render `io.frames` frames. No allocation, locks, I/O or exceptions. |

Two optional members, each with a default:

```cpp
int max_silent_frames() const;          // default 0. Longest silence that can still be followed by sound
                                        // (a delay line returns its delay time).
static std::shared_ptr<const Data> load(const Json&, const Setup&);  // main thread. Immutable data such as
                                        // a Mode Table or wavetable, read with io.data<Data>().
```

`PMO_MODULE(MyModule);` registers it. The macro detects which form `process` takes.

### Guarantees the Engine gives

1. All pointers are valid, aligned, and do not overlap between inputs and outputs.
2. `frames` is the Patch's block size: 1, 2, 4, 8, 16, 32 or 64, and constant while the Module lives.
3. Values from `param` and `value` are inside `[min, max]`.
4. `steady` is false in the first block after `prepare` or `reset`. A Module therefore needs no "first time" flag. For a SIMD Module it is false if any lane of the group changed.
5. A scalar Module is only called for active lanes; its other lanes are written as zeros.
6. The Module is never told whether it runs per Voice or once per Patch. In the once case it has one lane (scalar) or one group (SIMD).

### Rules for authors

1. Keep all state in members. No `static` mutable data, `rand()` or global sample rate.
2. Read gates with `GateReader`. Comparing one value per block misses retriggers.
3. If borrowed code has a smaller maximum block (Plaits and Rings 24, Elements 16: [plaits/dsp/dsp.h:50](https://github.com/pichenettes/eurorack/blob/f4cfa7697095a28d292bff758beb51deb49b5a86/plaits/dsp/dsp.h#L50), [rings/dsp/dsp.h:41](https://github.com/pichenettes/eurorack/blob/f4cfa7697095a28d292bff758beb51deb49b5a86/rings/dsp/dsp.h#L41), [elements/dsp/dsp.h:39](https://github.com/pichenettes/eurorack/blob/f4cfa7697095a28d292bff758beb51deb49b5a86/elements/dsp/dsp.h#L39)), loop over chunks inside `process`.
4. Replace hard-coded rates with `Setup::sample_rate`. Plaits and Rings assume 48 kHz, Elements 32 kHz (same files, lines 36, 39 and 38).
5. Use `pmo::math` helpers for `exp2`, `tan`, `sin` and similar, not libm, so results do not depend on the platform.

### Signal conventions

Every Cable is one mono float signal (ADR-0007). Stereo Modules have two Inlets and two Outlets.

| Signal | Range |
|---|---|
| Audio, LFO | nominally -1..1 |
| Gate | 0 or 1 |
| Velocity, pressure, slide, release velocity | 0..1 |
| Pitch | semitones as a MIDI note number; 60 is middle C |

A frequency Parameter is declared in semitones and shown in Hz, so a pitch Cable tracks the keyboard with no conversion.

## 3. Worked examples

### 3.1 A scalar port

`legacy::Pluck` stands for borrowed code with an STK-style `tick()`. It is left as it came.

```cpp
struct PluckedString {
  enum In { kExcite }; enum Param { kPitch, kDamping }; enum Out { kOut };
  static constexpr PortInfo inlets[]  = {{"excite", "Excite"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ParamInfo params[] = {{"pitch", "Pitch", 0, 127, 60, Unit::Semitones},
                                         {"damping", "Damping", 0, 1, 0.3f}};
  static constexpr ModuleInfo info = {"plucked_string", "Plucked String", inlets, outlets, params};

  void prepare(const Setup& s) { rate_ = s.sample_rate; string_.setup(int(rate_ / 8.f) + 4); }
  void reset() { string_.clear(); }

  void process(const LaneIo& io) {
    const float* excite  = io.in(kExcite);
    const float* damping = io.param(kDamping);
    float* out = io.out(kOut);
    if (!io.steady(kPitch)) delay_ = rate_ / (440.f * std::exp2((io.value(kPitch) - 69.f) / 12.f));
    for (int i = 0; i < io.frames; ++i) out[i] = string_.tick(excite[i], delay_, damping[i]);
  }

 private:
  legacy::Pluck string_;
  float rate_ = 0, delay_ = 0;
};
PMO_MODULE(PluckedString);
```

There is one `PluckedString` object per lane, held in an array by the Module instance. A class that was written for one voice drops in as a member.

For Mutable's block-style classes the last line becomes one call, for example `string_.Process(f0, nonlinearity, brightness, damping, excite, out, io.frames)`, which is the signature in [plaits/dsp/physical_modelling/string.h:57](https://github.com/pichenettes/eurorack/blob/f4cfa7697095a28d292bff758beb51deb49b5a86/plaits/dsp/physical_modelling/string.h#L57). This variant was not compiled.

### 3.2 A SIMD Module

Same shape, with `f4` for `float` and a lane mask in `reset`. One object serves four lanes.

```cpp
struct LowPass {
  enum In { kIn }; enum Param { kCutoff, kResonance }; enum Out { kOut };
  static constexpr PortInfo inlets[]  = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ParamInfo params[] = {{"cutoff", "Cutoff", 0, 135, 100, Unit::Semitones},
                                         {"resonance", "Resonance", 0, 1, 0}};
  static constexpr ModuleInfo info = {"low_pass", "Low Pass", inlets, outlets, params};

  void prepare(const Setup& s) { k_hz_ = 3.14159265f / s.sample_rate; reset(m4::all()); }
  void reset(m4 lanes) { z1_ = select(lanes, 0.f, z1_); z2_ = select(lanes, 0.f, z2_); }

  void process(const GroupIo& io) {
    const f4* in = io.in(kIn);
    f4* out = io.out(kOut);
    if (!io.steady(kCutoff)) g_ = warp(io.value(kCutoff));
    const f4 k = f4(2.f) - f4(1.9f) * io.value(kResonance);
    const f4 a1 = f4(1.f) / (f4(1.f) + g_ * (g_ + k)), a2 = g_ * a1, a3 = g_ * a2;
    f4 z1 = z1_, z2 = z2_;
    for (int i = 0; i < io.frames; ++i) {
      f4 v3 = in[i] - z2, v1 = a1 * z1 + a2 * v3, v2 = z2 + a2 * z1 + a3 * v3;
      z1 = f4(2.f) * v1 - z1;
      z2 = f4(2.f) * v2 - z2;
      out[i] = v2;
    }
    z1_ = z1; z2_ = z2;
  }

 private:
  f4 warp(f4 note) const;               // note number to tan(pi * f / rate), per lane
  f4 z1_{0.f}, z2_{0.f}, g_{0.f};
  float k_hz_ = 0;
};
PMO_MODULE(LowPass);
```

**When to write SIMD.** Filters, envelopes, one-poles, mixers and simple oscillators: yes, because lanes do the same arithmetic. Code with per-lane branches, different delay lengths or table jumps (most Plaits, Rings and STK ports): stay scalar. A modal Resonator is better vectorised across its Modes inside one lane.

**Test for a SIMD port.** Write the kernel as `template <class T>` and compare every lane with the `T = float` version. With the build flags in section 7 they must match bit for bit.

## 4. Lanes, buffers and the Compiled Schedule

### 4.1 Why groups of 4, interleaved

Cost of one state-variable filter with audio-rate cutoff, 16 lanes x 16 frames, best of 15 runs, `-O2`, default contraction:

| Version | ns per block |
|---|---|
| Scalar, one lane after another, contiguous buffers | 257 |
| Scalar, same buffers interleaved by 4 | 255 |
| Scalar, with conversion to and from contiguous buffers | 287 |
| Plain lane loop left to the auto-vectoriser, 4 lanes | 288 (not vectorised) |
| The same loop with `restrict`, local state and a forcing pragma, 4 lanes | 234 |
| As above, 8 lanes | 121 at `-O2`, 239 at `-O3` |
| Explicit 4-wide vector type | 87 |
| Explicit 8-wide vector type | 72 |

- **Explicit vectors are three times faster than scalar, and auto-vectorisation is not dependable.** The compiler refused the plain loop, and a forced one doubled in cost between `-O2` and `-O3`. Stateless loops are fine: `a*b + c*a` auto-vectorised to 11 ns against 64 ns scalar.
- **Width 4 is enough.** Width 8 gains 17% here but doubles the smallest unit of work, which hurts small Polyphony. A fixed width also gives one memory layout and one set of test results everywhere. VCV Rack processes polyphony in steps of 4 ([VCF.cpp:329](https://github.com/VCVRack/Fundamental/blob/ce3326407eb49ba188509b07912d58772b22e284/src/VCF.cpp#L329)), and Vital uses 4 on SSE and NEON ([poly_values.h:439-447](https://github.com/mtytel/vital/blob/636ca0ef517a4db087a6a08a6a8a5e704e21f836/src/synthesis/framework/poly_values.h#L439)).
- **Interleaving favours the Modules that are cheap.** A SIMD filter reads it directly. A scalar Module pays for conversion, which is small next to its own work: in the prototype, three signals in and one out cost 43 ns per group on top of 102 ns for a trivial string. A simple NEON transpose measured 2 ns per signal, so this can shrink.
- **One Voice stays cheap.** One group cost 50 ns against 43 ns for a single scalar lane.

x86-64 speed was not measured; only an Apple machine was available.

### 4.2 Buffers

- Each Outlet owns a permanent buffer of `groups x block size`, held by the Module instance. At 16 Voices and 16 frames that is 1 KB.
- A signal handed to a Module is a base pointer and a stride per group. Per-Voice signals have stride one group. Once-per-Patch signals have stride 0: every group reads the same buffer, whose 4 lanes are equal. Broadcast costs nothing.
- A scalar Module running once computes lane 0 and the adapter copies it to the other three. A SIMD Module computes four identical lanes.

### 4.3 How an Inlet or Parameter gets its values

The compiler picks one case per Inlet, so a Module never has to:

| Case | What the Module reads |
|---|---|
| Inlet, no Cable | a shared buffer of zeros |
| Inlet, one Cable, same side of the boundary | the source Outlet's buffer directly |
| Inlet, several Cables | a sum buffer |
| Parameter, no Cable, not moving | a constant buffer, filled only when the value changes; `steady` is true |
| Parameter, moving | a ramp |
| Parameter with Cables | clamp(ramp + sum of Cables) |

The full order for a Parameter is: base value or Control Slot value, plus CLAP modulation (per Voice if present), mapped to the Parameter range, smoothed, plus Cables, clamped.

- **Smoothing** is a linear ramp over 5 ms. A linear ramp ends exactly, so the Parameter becomes `steady` again. It applies to Parameters, Control Slots and expressions, not to Cables. A value that arrives in the same block as a Voice start is applied at once. The 5 ms figure is a starting point to tune by ear (unverified).
- **Choice Parameters** are not smoothed and take no Cables.
- **No hidden scaling.** An LFO of ±1 into a cutoff moves it ±1 semitone; a multiply Module sets the depth, as in Pure Data. The sum operation can carry a gain per Cable at no real cost if the spec wants a depth on each Cable.

VCV Rack sums stacked cables the same way and spreads a mono cable over all channels ([Engine.cpp:385-418](https://github.com/VCVRack/Rack/blob/061ccf63c1758599396ac1bb10d47345d9d34076/src/engine/Engine.cpp#L385)). It also replaces non-finite values. We do that at Voice boundaries, Feedback Cables and Audio Out: the offending lane is reset and test builds report it.

### 4.4 Which Modules run per Voice

ADR-0009 says everything upstream of a Voice Mix runs per Voice. Loops and shared LFOs make "upstream" ambiguous, so the compiler uses these steps:

1. If the Patch has no Note In, everything runs once.
2. Every Module a signal from Note In reaches without passing a Voice Mix runs per Voice.
3. A remaining Module also runs per Voice if all its Cables lead only to per-Voice Modules or a Voice Mix, and it is not itself fed by a Voice Mix or Audio In. This covers a noise source or LFO that belongs to the voice.
4. Everything else runs once.

So an LFO that drives both a per-Voice filter and the global reverb runs once and is broadcast. Without that exception it would reach the reverb as a sum over Voices and stop when no Voice sounds.

### 4.5 Order, boundaries and feedback

The Compiled Schedule is a flat list of operations: render Note In, ramp, sum Cables, run a Module, cross a boundary, write Audio Out. Each operation loops over the active Lane Groups.

- **Boundary operation.** Voice Mix and automatic summing both add the active lanes into a once-per-Patch signal. The same loop records each lane's minimum, maximum and any non-finite value for section 5.
- **Finding loops.** Add Cables to an acyclic graph in the order the user drew them. A Cable that would close a loop becomes a Feedback Cable. The rule is stable: editing elsewhere never moves the delay.
- **Feedback Cable.** Its consumer is scheduled before its producer, so it reads what the producer wrote last block. Because Outlet buffers are permanent this needs no extra buffer, and it survives a schedule swap. Resetting a lane clears that lane.
- **Blocks are never split at events,** since that would change the feedback delay and with it the pitch of a loop. Sample accuracy comes from the signals instead (section 5.1).

### 4.6 Swapping a Patch edit

Two single-producer, single-consumer queues connect the main and audio threads:

1. The main thread builds a new Compiled Schedule. Unchanged Modules are referenced by pointer, matched by their id in the Patch. New ones are constructed and prepared here.
2. It pushes `Swap{schedule}` on the **edit queue**, the same queue that carries Parameter edits. One queue gives one order, so an edit can never overtake the schedule it belongs to.
3. At a block boundary the audio thread drains the queue, takes the new pointer, and pushes the old one on the **return queue**.
4. The main thread frees returned schedules, and any Module instance no longer used, from its idle callback.

The audio thread only moves pointers. If the edit queue is full (a host that stopped calling `process`), the main thread keeps the Patch marked dirty and sends a fresh schedule later. While the plugin is not active, the main thread may drain the queue itself; CLAP forbids activation and deactivation from overlapping with audio-thread calls ([plugin.h:70](https://github.com/free-audio/clap/blob/e0657772aac32bb40ab383d9bc2e342ee77aab6a/include/clap/plugin.h#L70)).

**State is kept** unless the Module's type changes, it moves between per-Voice and once-per-Patch, or Polyphony, block size or sample rate changes. Those Patch Settings size every buffer, so changing them builds a new set of instances and ends all Voices. A `Data` change swaps only the data pointer.

The click correction in section 5.3 also runs at Audio Out when a swap causes a jump.

## 5. Voices

### 5.1 From CLAP events to Note In

Events are applied at the start of the block that contains them.

| CLAP event | Effect |
|---|---|
| `NOTE_ON` | The allocator picks a lane. All per-Voice Modules reset that lane. Pitch and velocity are written for the whole block; gate steps from 0 to 1 at the exact sample. |
| `NOTE_OFF` | Gate falls at the exact sample; release velocity is set. Sustain is handled before this point. |
| `NOTE_CHOKE` | The Voice ends at once with click correction. |
| `NOTE_EXPRESSION` | Tuning adds semitones to pitch; pressure and brightness drive pressure and slide. |
| `PARAM_VALUE` | Sets the Control Slot for everything. |
| `PARAM_MOD`, no address | Sets the Slot's global modulation. |
| `PARAM_MOD`, with a note address | Sets the modulation of that Voice. It **replaces** the global amount, because the host already includes it ([events.h:105-107](https://github.com/free-audio/clap/blob/e0657772aac32bb40ab383d9bc2e342ee77aab6a/include/clap/events.h#L105)). |
| `MIDI` | Notes, sustain, bend, pressure and CC 74, as MPE. |
| `NOTE_END` (we send it) | Once for every host note whose Voice has finished, was stolen, choked or merged. |

Details that matter:

- **Addresses are wildcards.** Port, channel, key and note id can each be -1, and a host may send the id only on note-on ([events.h:124-156](https://github.com/free-audio/clap/blob/e0657772aac32bb40ab383d9bc2e342ee77aab6a/include/clap/events.h#L124)). Match on all four.
- **`NOTE_END` is not optional.** CLAP uses it to end the host's modulators ([events.h:65-76](https://github.com/free-audio/clap/blob/e0657772aac32bb40ab383d9bc2e342ee77aab6a/include/clap/events.h#L65)), and the VST3 wrapper uses it to forget notes (section 6).
- **Retrigger.** When a sounding lane is retriggered without a reset, gate is 0 for one sample, then 1. That is why authors use `GateReader`.
- **Control Slots** are declared with range 0..1 and the flags automatable, modulatable, and modulatable per note id, key and channel. Changing range or modulation flags needs a full rescan while inactive, but a name may change at any time ([params.h:319-346](https://github.com/free-audio/clap/blob/e0657772aac32bb40ab383d9bc2e342ee77aab6a/include/clap/ext/params.h#L319)), so the flags are the same for all 64 and never change. Per-note automation is not offered.
- **A Slot on a once-per-Patch Module** uses only the global modulation; there is no Voice to apply the rest to.
- **Voice info** reports count = capacity = Polyphony, plus the overlapping-notes flag, and is announced again when Polyphony changes.

ADR-0011 lists six Note In outputs, so volume, pan, vibrato and expression events are ignored in v1.

### 5.2 MPE

The default is the Lower Zone: channel 1 is the Manager, channels 2-16 are Members, bend range 48 semitones on Members and 2 on the Manager ([MPE 1.1](https://community.vcvrack.com/uploads/short-url/d96VkDiPYCVqyBTk2JOjzv82oAJ.pdf), sections 2.2.1, 2.2.2 and 2.2.5). The two bends add (Appendix C). An ordinary keyboard on channel 1 therefore behaves normally with MPE left on. Honour RPN 0 and RPN 6.

**Keep the last bend, pressure and CC 74 of every channel, even with no note playing,** and apply them at note-on. The specification requires it (2.2.6 to 2.2.8). `sst-voicemanager` forwards Member values only to Voices that are already gated ([voicemanager_impl.h:276-302](https://github.com/surge-synthesizer/sst-voicemanager/blob/c08f7fb4d91f6c7802acdff8b7ac1c17adba5955/include/sst/voicemanager/voicemanager_impl.h#L276)), so our adapter must hold this state.

### 5.3 Allocation, stealing, mono

Use `sst-voicemanager`. It is MIT, header-only C++20, and its tests cover mono and legato, note priority, stealing, MPE, note ids and wildcard note-offs. Its audio-thread functions are marked non-blocking for the realtime sanitizer. Configure 128 physical Voices and set the group limit to Polyphony.

Facts to build around:

- It steals the oldest released Voice first, then the oldest held one ([voicemanager_impl.h:320-439](https://github.com/surge-synthesizer/sst-voicemanager/blob/c08f7fb4d91f6c7802acdff8b7ac1c17adba5955/include/sst/voicemanager/voicemanager_impl.h#L320)). Keep that default.
- Its polyphonic-modulation routing matches the voice id only ([1590-1601](https://github.com/surge-synthesizer/sst-voicemanager/blob/c08f7fb4d91f6c7802acdff8b7ac1c17adba5955/include/sst/voicemanager/voicemanager_impl.h#L1590)). An event addressed by key alone would reach every Voice, so match those against our own lane table.
- `discardHostVoice` tells us to send `NOTE_END` for notes merged into a legato Voice.

**Lanes.** Give a new Voice the lowest free lane, which keeps groups dense. Never move a sounding lane.

**Stealing without clicks.** The old lane's contribution stops at once and a correction takes over at the boundary. It starts from the lane's last value and slope and decays with a 2 ms time constant:

`y(t) = (d + (v + d/T) t) e^(-t/T)`, where `d` is the last sample and `v` the last difference.

One correction per boundary output is enough, because corrections add. Energy above 5 kHz relative to the whole signal, for a tone cut off at different points:

| Method | Range over 7 cases |
|---|---|
| Hard cut | -41 to -78 dB |
| 5 ms linear fade (needs a spare lane) | -86 to -98 dB |
| Correction by value only | -67 to -81 dB |
| Correction by value and slope | **-85 to -119 dB** |

It matches a fade without spare lanes or a delayed note. It was computed on tones, not judged by ear.

**Mono.** Polyphony 1 selects the mono mode. Retrigger keeps the lane's state and sends a new gate edge, so a string is struck again while ringing. Legato moves the pitch and leaves the gate high. Glide is a ramp in semitones inside Note In.

### 5.4 When is a Voice finished?

A Resonator rings long after note-off, so the gate cannot decide. Vital frees a released voice once a whole output buffer is silent ([voice_handler.cpp:319-332](https://github.com/mtytel/vital/blob/636ca0ef517a4db087a6a08a6a8a5e704e21f836/src/synthesis/framework/voice_handler.cpp#L319)). Our blocks are far shorter, so one silent block proves nothing. A Voice ends when all of these hold:

- its gate is low;
- at every boundary, maximum minus minimum over the last 50 ms is below -90 dBFS. Using the spread rather than the level ignores constants such as a pitch Cable crossing the boundary, and 50 ms covers one period of 20 Hz;
- that has lasted at least the largest `max_silent_frames()` among its Modules, so an echo is not cut off between repeats.

A drone with no envelope would never end. Voice Mix therefore has a **Max Tail** Parameter: after note-off plus Max Tail the Voice is stopped with the click correction. The 20 s default also applies where a Patch relies on automatic summing.

Implementers need to do nothing except override `max_silent_frames()` in delay-like Modules.

## 6. What survives in VST3 and AU

Read from clap-wrapper `c3a2531` (2026-11-19).

| Feature | CLAP | VST3 | AU v2 and v3 |
|---|---|---|---|
| Notes, velocity, release velocity | yes | yes | yes, 7-bit |
| Note ids | yes | yes | v2: -1 for MIDI notes; v3: invented by the wrapper. Absent as raw MIDI. |
| Tuning, brightness expression | yes | **only if the plugin opts in** | no |
| Pressure | yes | yes | from MIDI |
| MPE as MIDI | yes | **only if the port lists the MIDI dialect** | **only if the port prefers a MIDI dialect** |
| Slot automation | sample-accurate | **last point per host buffer** | with sample offset |
| Polyphonic modulation | yes | **lost** | **lost** |
| Choke from the host | yes | no | no |
| Voice info | yes | no | no |
| Latency | yes | yes | yes |

**VST3**

- Parameter changes become one `PARAM_VALUE` per host buffer, taken from the last point and always global ([vst3/process.cpp:367-393](https://github.com/free-audio/clap-wrapper/blob/c3a2531a5e66572b4246fc64271e2103d0de37bb/src/detail/vst3/process.cpp#L367)). Nothing in the adapter creates `PARAM_MOD`. MIDI bend and CCs are thinned the same way (318-365). Smoothing in the Engine is what hides these steps.
- By default only pressure is enabled ([wrapasvst3.h:616](https://github.com/free-audio/clap-wrapper/blob/c3a2531a5e66572b4246fc64271e2103d0de37bb/src/wrapasvst3.h#L616)). Implement the `clap.plugin-info-as-vst3/0` extension and return tuning, brightness and pressure ([vst3.h:137-163](https://github.com/free-audio/clap-wrapper/blob/c3a2531a5e66572b4246fc64271e2103d0de37bb/include/clapwrapper/vst3.h#L137)).
- MIDI bend and CCs are offered only if `supported_dialects` includes `CLAP_NOTE_DIALECT_MIDI`; the MPE bit alone is not checked ([wrapasvst3.cpp:1269-1289](https://github.com/free-audio/clap-wrapper/blob/c3a2531a5e66572b4246fc64271e2103d0de37bb/src/wrapasvst3.cpp#L1269)).
- Notes are collected before controllers (process.cpp:276-280) and ties keep that order, so an MPE bend sent just before a note arrives just after it. The "same block as Voice start means no ramp" rule in section 4.3 absorbs this.
- Its list of active notes shrinks only when the plugin sends `NOTE_END` (749-751) and otherwise grows on the audio thread (917-932).
- A poly-pressure event for an unknown note is forwarded with fields left unset (603-626). Validate every expression id and address we receive.
- Volume expression is passed through unscaled. VST3 puts unity at 0.25 ([ivstnoteexpression.h:47](https://github.com/steinbergmedia/vst3_pluginterfaces/blob/4f547e8e102b47de4a8b8aaf343c73b700786372/vst/ivstnoteexpression.h#L47)) and CLAP at 1. This matters only if Note In ever exposes volume.
- The wrapper does not implement `INoteExpressionPhysicalUIMapping`, so hosts that use it to connect MPE controllers to expressions will not find it.

**AU**

- If the plugin prefers the CLAP dialect, the wrapper turns pitch bend into tuning at a **fixed ±2 semitones** ([auv2/process.cpp:661-673](https://github.com/free-audio/clap-wrapper/blob/c3a2531a5e66572b4246fc64271e2103d0de37bb/src/detail/auv2/process.cpp#L661), [auv3/process.mm:393-410](https://github.com/free-audio/clap-wrapper/blob/c3a2531a5e66572b4246fc64271e2103d0de37bb/src/detail/auv3/process.mm#L393)). A 48-semitone MPE bend would arrive 24 times too small. When a MIDI dialect is preferred, raw MIDI is passed on.
- The wrapper's own comment states that AUv3 has no equivalent of `PARAM_MOD` (auv3/process.mm:466-472).

**What to do.** Declare one note port supporting CLAP, MIDI and MPE. Read the wrapper's host extension `clap-wrapper.host-information/0` ([wrapper_host.h:29-48](https://github.com/free-audio/clap-wrapper/blob/c3a2531a5e66572b4246fc64271e2103d0de37bb/include/clapwrapper/wrapper_host.h#L29)): if the flavor is `auv2` or `auv3`, prefer MPE; otherwise prefer CLAP.

## 7. Blocks, sample rate, latency and determinism

### 7.1 Host buffers

Input samples and events are collected until one block is complete; the block is rendered; its output is played while the next is collected. Latency is one block.

- With the default block of 16 at 48 kHz that is 0.33 ms, reported through the latency extension.
- **The result does not depend on the host's buffer sizes.** In the prototype, buffers of 17, 33 and three random patterns gave output bit-identical to buffers of 512.
- Rendering ahead with no latency was rejected. Events in the next host buffer would come too late for samples already rendered. Surge works this way with blocks of 32: it gathers the events it can see at the start of each block ([SurgeSynthProcessor.cpp:1234-1265](https://github.com/surge-synthesizer/surge/blob/cd2962fefa93194be81684a3a281aeef0b29a390/src/surge-xt/SurgeSynthProcessor.cpp#L1234)) and has to delay audio input when buffers do not line up (711-723).

Allow block sizes 1, 2, 4, 8, 16, 32 and 64 only.

CLAP permits latency to change only during activation ([latency.h:17-23](https://github.com/free-audio/clap/blob/e0657772aac32bb40ab383d9bc2e342ee77aab6a/include/clap/ext/latency.h#L17)). When a Patch changes block size or sample rate, switch at once and call `request_restart()` so that the host reads the new value. Until then compensation is off by a small number of samples.

### 7.2 Internal sample rate

Run at the host rate times a power of two, choosing the one that lands in the requested class:

| Host | eco | normal (default) | high |
|---|---|---|---|
| 44.1 / 48 kHz | 1/2 | **1** | 2 |
| 88.2 / 96 kHz | 1/4 | 1/2 | 1 |
| 176.4 / 192 kHz | 1/8 | 1/4 | 1/2 |

The common case needs no conversion. Every other case is a chain of 2:1 stages, and whole blocks always line up with whole host samples.

Use `HalfRateFilter` from `sst-filters` ([HalfRateFilter.h](https://github.com/surge-synthesizer/sst-filters/blob/67fcbae3888aabbd0dd52d4a6794d0d7faaa4038/include/sst/filters/HalfRateFilter.h)), order 12, steep. Computed from its published coefficients at a 96 kHz upper rate: flat to 20 kHz, below -100 dB from 28 kHz, and a delay of 2.0 samples at 48 kHz for most of the band, rising to 7.3 at 20 kHz. `r8brain` (MIT) handles arbitrary ratios but brings latency and size we do not need.

Total latency in host samples is one block plus the output converter:

| Case, block 16 | Latency |
|---|---|
| 48 kHz host, normal | 16 |
| 48 kHz host, high | 8 + 2 = 10 |
| 48 kHz host, eco | 32 + 4 = 36 |
| 96 kHz host, normal | 32 + 4 = 36 |

Audio In passes one more converter, so in converted Patches it lags by a further 2 to 4 samples per stage, which is not reported.

### 7.3 Determinism

The requirement is a bit-identical seeded render on one machine. These rules meet it, and go further for basic arithmetic:

- **`-ffp-contract=off`, and never `-ffast-math`.** Clang defaults to `on`, which may fuse a multiply and an add within one statement ([manual](https://clang.llvm.org/docs/UsersManual.html)). Measured on one filter, 320,000 samples:

| Setting | `f4` lanes equal scalar code (arm64) | arm64 equals x86-64 | Cost, arm64 |
|---|---|---|---|
| `off` | yes, every sample | **yes** | 118 ns |
| `on` (default) | no, 86% differ | no | 115 ns |
| `fast` | yes | no | 95 ns |

  Giving up fusion costs about 25% on this worst case and buys an exact test for every SIMD port. x86-64 ran under Rosetta.
- **Random numbers** come from `io.rng()`. The Engine seeds one generator per lane from the Patch seed, Module id and lane, and reseeds on CLAP `reset`. Ports must drop their own: `stmlib::Random` is one static generator ([random.h:38-58](https://github.com/pichenettes/stmlib/blob/d18def816c51d1da0c108236928b2bbd25c17481/utils/random.h#L38)), and STK's `Noise` calls `rand()` ([Noise.h:61](https://github.com/thestk/stk/blob/6aacd357d76250bb7da2b1ddf675651828784bbc/include/Noise.h#L61)).
- **Denormals** are flushed while the Engine runs, in the plugin and in the render CLI alike.
- **No AVX2 or FMA code paths,** so every x86-64 machine runs the same instructions. Rack targets `nehalem` ([compile.mk:30](https://github.com/VCVRack/Rack/blob/061ccf63c1758599396ac1bb10d47345d9d34076/compile.mk#L30)); use the same SSE4.2 level.
- The schedule order depends only on the Patch, never on pointers or hash order.

## 8. Libraries

| Need | Choice | Licence | Why |
|---|---|---|---|
| JSON | nlohmann/json 3.12 | MIT | Single header, locale-independent numbers, exact round trip for doubles. Slow to compile: include it in one `.cpp`. |
| SIMD | own `f4` over SIMDe | MIT | `sst-*` and Vital code needs SSE intrinsics on arm64 anyway; `sst-basic-blocks` and Rack both use SIMDe. xsimd and Highway would be a second abstraction. |
| Resampler | `HalfRateFilter`, sst-filters | GPL-3.0-or-later | Section 7.2. |
| Voice management | sst-voicemanager, sst-cpputils | MIT | Section 5.3. |
| Lock-free queue | moodycamel `ReaderWriterQueue`, `try_enqueue` only | Simplified BSD, zlib part | `try_enqueue` never allocates. The ring buffer in sst-cpputils is unsuitable: it uses relaxed ordering by default and overwrites unread items when full ([ring_buffer.h](https://github.com/surge-synthesizer/sst-cpputils/blob/67601c8d3cc7405569229b9618da55b6420633d7/include/sst/cpputils/ring_buffer.h)). |
| Tests | doctest | MIT | One header, quick to compile, with a CTest discovery script. Catch2 (BSL-1.0) is the fallback. |

`f4` should hold the native vector type and use the compiler's own operators, which GCC and Clang support for both `__m128` and `float32x4_t`. MSVC does not, so build with clang-cl on Windows. Self-registering Modules must be linked as CMake object libraries; a linker may drop them from a static library.

## 9. ADR check

No ADR is contradicted outright. These points need a ruling or a clarifying note:

1. **ADR-0009, "everything upstream runs per Voice".** Section 4.4 refines it: a source that also feeds once-per-Patch Modules runs once.
2. **ADR-0005, rate "independent of the host rate".** The proposal is a rate class. The exact rate still follows the host family: 44.1 or 48. A fixed rate would need an arbitrary-ratio resampler and add latency even in the default case.
3. **ADR-0008, "user-set, 1-64".** Restricted to powers of two.
4. **ADR-0009, "a monophonic Patch pays for one lane only".** True for scalar Modules. A SIMD Module always computes four lanes, at about the cost of one scalar lane.
5. **ADR-0010, "unchanged Modules keep their state".** Not across a change of Polyphony, block size or sample rate.
6. **ADR-0005, "127 or more".** Capped at 128.
7. **ADR-0011, polyphonic modulation.** Works only in the native CLAP build.

**Decisions that deserve their own ADR:**

- The Module interface and Lane Groups of 4, with `-ffp-contract=off`.
- Every Parameter accepts Cables; Cables add in the Parameter's own unit; pitch is in semitones.
- One block of constant latency, and rate classes as powers of two of the host rate.
- Voice lifetime: silence detection, Max Tail, and stealing with click correction.

**Suggested glossary terms:**

- **Lane**: the slot in which one Voice is computed inside a Module.
- **Lane Group**: four neighbouring Lanes processed together.
- **Feedback Cable**: a Cable that closes a loop and is delayed by one block.
- **Max Tail**: the longest time a Voice may sound after its note ends.

## 10. Not verified

- Speed on x86-64, and CPU cost at Patch scale. All timings are small loops on one machine.
- Behaviour inside real hosts. The wrapper findings come from reading source; no host or plugin was run. Which hosts send `PARAM_MOD` or per-key modulation was not established. Bitwig is the one most often named.
- How the click correction, the 5 ms ramp, the -90 dBFS threshold and the 20 s Max Tail sound.
- `sst-voicemanager` in use: it was read, not built. Reusing a lane at once, inside `terminateVoice`, needs an early test.
- The sst-filters converter in use. Its response was computed from coefficients.
- `f4` over SIMDe. The measurements used compiler vector types and direct NEON intrinsics.
- The prototype covers the interface, the scalar adapter and block buffering. Schedule compilation, swapping and Voice allocation are design only.

## Sources

| Repository | Commit | Licence |
|---|---|---|
| [free-audio/clap](https://github.com/free-audio/clap) | `e0657772aac32bb40ab383d9bc2e342ee77aab6a` | MIT |
| [free-audio/clap-wrapper](https://github.com/free-audio/clap-wrapper) | `c3a2531a5e66572b4246fc64271e2103d0de37bb` | MIT |
| [surge-synthesizer/clap-saw-demo](https://github.com/surge-synthesizer/clap-saw-demo) | `951ceda820532e992bdfa6f988e885246d2f0db3` | MIT |
| [surge-synthesizer/surge](https://github.com/surge-synthesizer/surge) | `cd2962fefa93194be81684a3a281aeef0b29a390` | GPL-3.0 |
| [surge-synthesizer/sst-voicemanager](https://github.com/surge-synthesizer/sst-voicemanager) | `c08f7fb4d91f6c7802acdff8b7ac1c17adba5955` | MIT |
| [surge-synthesizer/sst-cpputils](https://github.com/surge-synthesizer/sst-cpputils) | `67601c8d3cc7405569229b9618da55b6420633d7` | MIT |
| [surge-synthesizer/sst-filters](https://github.com/surge-synthesizer/sst-filters) | `67fcbae3888aabbd0dd52d4a6794d0d7faaa4038` | GPL-3.0-or-later |
| [surge-synthesizer/sst-basic-blocks](https://github.com/surge-synthesizer/sst-basic-blocks) | `50cedabd79b863e530e1906da2826946f1039c15` | GPL-3.0-or-later |
| [mtytel/vital](https://github.com/mtytel/vital) | `636ca0ef517a4db087a6a08a6a8a5e704e21f836` | GPL-3.0 |
| [VCVRack/Rack](https://github.com/VCVRack/Rack) | `061ccf63c1758599396ac1bb10d47345d9d34076` | GPL-3.0 |
| [VCVRack/Fundamental](https://github.com/VCVRack/Fundamental) | `ce3326407eb49ba188509b07912d58772b22e284` | GPL-3.0 |
| [pichenettes/eurorack](https://github.com/pichenettes/eurorack) | `f4cfa7697095a28d292bff758beb51deb49b5a86` | MIT (STM32 code) |
| [pichenettes/stmlib](https://github.com/pichenettes/stmlib) | `d18def816c51d1da0c108236928b2bbd25c17481` | MIT |
| [thestk/stk](https://github.com/thestk/stk) | `6aacd357d76250bb7da2b1ddf675651828784bbc` | MIT-style |
| [steinbergmedia/vst3_pluginterfaces](https://github.com/steinbergmedia/vst3_pluginterfaces) | `4f547e8e102b47de4a8b8aaf343c73b700786372` | MIT |
| [simd-everywhere/simde](https://github.com/simd-everywhere/simde) | `938298a5c7b05b5c216ad4b3bdb0dfae5faaaedd` | MIT |
| [nlohmann/json](https://github.com/nlohmann/json) | `63cb52b1f142ff647d99042c0965cddb7fa6f1b7` | MIT |
| [cameron314/readerwriterqueue](https://github.com/cameron314/readerwriterqueue) | `07abad57d6dfb95926f29498318d566161603278` | Simplified BSD, zlib |
| [doctest/doctest](https://github.com/doctest/doctest) | `d44d4f6e66232d716af82f00a063759e9d0e50d6` | MIT |
| [avaneev/r8brain-free-src](https://github.com/avaneev/r8brain-free-src) | `5792291ad66b04e87fd61a3d92606214632c6cfc` | MIT |

Documents: [MIDI Polyphonic Expression 1.1, M1-100-UM](https://community.vcvrack.com/uploads/short-url/d96VkDiPYCVqyBTk2JOjzv82oAJ.pdf) (a copy hosted by the VCV community); [Clang User's Manual](https://clang.llvm.org/docs/UsersManual.html).
