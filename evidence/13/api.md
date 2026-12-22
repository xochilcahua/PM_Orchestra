# Ticket #13: the API the tests need

Written by the test author. Tests: `tests/engine/`, `tests/acceptance/t13_check.sh`.

`ctest -R engine` is part 1, `-R rate_class` part 2, `-R safety` part 3. `<pmo/engine.h>` is needed whole from part 1 on. Until part 3 adds `<pmo/dsp/safety_limiter.h>`, `test_safety_limiter` does not compile: build with `cmake --build build -- -k 0`.

## `<pmo/engine.h>`

```cpp
namespace pmo {
class CompiledSchedule;
struct CompileResult { std::unique_ptr<CompiledSchedule> schedule; std::string error; };
CompileResult compile(const Patch&, const Registry&, double host_rate);
std::string dump(const CompiledSchedule&);
struct Event {
  enum Kind { Param, Slot } kind;
  int frame;
  uint32_t module;
  int index;
  float value;
};
class Engine {
 public:
  explicit Engine(std::unique_ptr<CompiledSchedule>);
  void process(const float* const in[2], float* const out[2], int frames, const Transport&, std::span<const Event>);
  int latency() const;
  double internal_rate() const;
  uint64_t scrub_events() const;
};
}
```

- `compile()` runs on the main thread and never throws. On failure `schedule` is null and `error` is for the user: it names an unknown Module type, and carries the message of a failed `load()`. Block size, rate class, seed and Safety Limiter come from `Patch::settings`.
- `dump()` gives the same text in every process, with at least one line per scheduled Module.
- `Event::frame` counts in the buffers of that call; events are in frame order. `Param`: `module` is the Module id, `index` the index in `ModuleInfo::params`, `value` is clamped to the range. `Slot`: `index` is the Control Slot, `value` is 0 to 1, `module` is unused.
- `process()` runs on the audio thread and never allocates.
- `latency()` is in host samples, `internal_rate()` in Hz. `scrub_events()` counts the non-finite samples replaced on Feedback Cables since the Engine was made.

## Behaviour beyond the ticket's text

- **Audio In and Audio Out** are the Module types `audio_in` (Outlets `left`, `right`) and `audio_out` (Inlets `left`, `right`; `right` copies `left`). Both are in `Registry::global()` of every program that uses the Engine. Several Audio Outs are summed in order of Module id, then limited once.
- **Transport** describes the first host frame of the call. The Engine works out the beat of each block's first frame. The beat moves only while `playing`.
- **Float sums** run left to right in drawing order. A Parameter starts from its own value: `((value + amount1 * signal1) + amount2 * signal2)`, then the clamp.
- **Cable Amount** has no effect on a Cable into an Inlet (CONTEXT.md).
- **Ramps.** An event at frame n ramps over frames n to n + N - 1 (N = 5 ms). The last of them is exactly the new value; frames before n keep the old one. Another event starts a new ramp from the value reached.
- **Choices** change at the first block that starts at or after the event.
- **Control Slots** drive nothing until their first event. Then `param_from_slot()` of `<pmo/param_map.h>` (#14) gives the Parameter's new target.
- **A Cable from a Module to itself** must not make an Outlet buffer overlap an Inlet buffer.
- **The Rng** is seeded with (`settings.seed`, Module id, Lane).
- **A Module without any Cable** is dropped from the Compiled Schedule (ADR-0010).
- **High class with block size 1** renders two blocks per host sample. The block part of the latency is 1 host sample (3 in all at 48 kHz); a Feedback Cable still costs one internal block.
- **Non-finite host input** becomes 0 before anything reads it. Otherwise one NaN would stay in the input converter for good. Test: `engine_host_input`.
- **A rate converter that overflows** (only possible near the largest float, for the output converter only with the Safety Limiter off) is reset, and its non-finite samples become 0. This applies to both converters, per channel. Test: `rate_class_overflow`.

## `tools/render`

Added before `add_subdirectory(tests)`:

- static library `pmo_render`, with `<pmo/render/main.h>`: `namespace pmo::render { int run(int argc, char** argv); }`, which does everything `main()` does;
- executable `pmo-render` at `<build>/tools/pmo-render`. The tests link `pmo_render` with the test-only Modules into `pmo-render-test`.

```
pmo-render patch.json [notes.txt] [--in in.wav] [--out out.wav] [--seconds S] [--rate R]
           [--seed N] [--tempo BPM] [--rate-class eco|normal|high] [--bench]
```

- `--seed` and `--rate-class` override the Patch Settings. An unknown rate class is an error.
- The output is a 32-bit float stereo WAV of round(S * R) frames. It starts with the latency, uncompensated. Silence follows the end of `--in`.
- The transport plays from beat 0.
- Errors go to standard error with a non-zero exit status, and no output file is written.
- `--bench` prints a line `bench: <number> s CPU per second of audio`.

## How latency is measured

A band-limited pulse made inside the Patch leaves at Audio Out. Its centre of gravity moves by exactly the path's delay at low frequencies, which must equal the reported latency ± 1 host sample. The converters are all-pass cascades, so a one-sample impulse peaks later than that; `evidence/39/latency.txt` lists those peaks for information.

Audio In passes one more converter. That lag is not reported. The test derives it per 2:1 stage from the published coefficients: the sum of (1 - a) / (1 + a) over one branch, 1.99 samples at the stage's lower rate.

## `<pmo/dsp/safety_limiter.h>`

```cpp
namespace pmo::dsp {
float soft_clip(float x);
class SafetyLimiter {
 public:
  void prepare(float sample_rate);
  void reset();
  void process(float* left, float* right, int frames);
};
}
```

`prepare()` also resets. `process()` works in place. Per frame: non-finite samples become 0, then stmlib's peak follower, `soft_clip` (stmlib's `SoftClip`), and a hard clamp at ±1.

While the Safety Limiter is on, the Engine also clamps the host-rate output at ±1.0, after conversion: the output converter overshoots the limited signal. With the limiter off there is no clamp, and non-finite values still become 0.

Deviations from stmlib's `Limiter`:

- **Its output gain of 0.8 is left out.** It alone turns everything down by 1.9 dB, and the ticket allows 0.2 dB at -12 dBFS.
- **The coefficients are rescaled.** 0.05 up and 0.00002 down per sample are taken to hold at 48 kHz.
- **One follower serves both channels**, fed with max(|left|, |right|), at most 100. Uncapped, a blow-up near the largest float would mute the output for about 90 s.

In float, `SoftClip` rounds to 1 + 1 ulp just below an input of 3. The test allows that for the bare function and holds the stage with its clamp to 1 exactly.

The release time is measured after a +20 dB burst, because a burst at 0 dBFS is not turned down.

## Why the blow-up Patch holds no NaN

The scrub turns the first Inf in the loop into 0, so the loop grows again from its noise and never reaches NaN. NaN is injected in separate tests.
