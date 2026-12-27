# Building blocks 5: Curve, Sequencer, Segments, Expression

Tickets 5, 9, 24 and 30. "All six" of `docs/design/v2-blocks-1.md` holds: one template over `float` and `f4` (`<Name>Scalar` and registered `<Name>` giving identical bits), `finite()` on every Inlet and Outlet, no added delay, Parameters read every frame, Choices once per block.

## Shared data, live edits, undo, Freeze and editor frame

- **Patch data.** Each Module stores its user-drawn or typed structure under the Module's `data` JSON object (ADR-0018). `load(const Json&, const Setup&)` validates strictly on the main thread, never repairs damaged input, and throws `<type>: <reason>` to reject the Patch. A Patch without `data` plays the default. Once `data` is there it must hold every key of its Module: a missing one is an error, never a silent default. Unknown top-level keys are ignored by `load()` and preserved by the editor when committing.
- **Live edits.** `PatchEditor::set_data` swaps the immutable `std::shared_ptr<const Data>` pointer (with a monotonic `revision`) between blocks without resetting the Module. `Curve`, `Segments` and `Expression` linearly crossfade from the old output to the new output over 5 ms (`round(0.005 * rate)` frames); `Sequencer` updates its step table immediately for the current and future steps. Data that arrives during a crossfade starts a new one from the output of that moment.
- **Undo & Freeze.** One drag, commit or text Apply calls `set_data` once, creating one `PatchHistory` step (`EDIT CURVE`, `EDIT SEQUENCER`, `EDIT SEGMENTS`, `EDIT EXPRESSION`). Under Freeze, `Data` is immutable constant state and unexposed Parameters become constants.
- **Editor frame.** All four editors open from `data/open/<title>` in the `EditorFrame` (`begin_editor_window` / `end_editor_window`, `shell/ui/tad/editor_window.*`), matching `shell/ui/editors/curve_editor.*`: docked beside the Inspector, only one open at a time, closing on `Escape`, `U`, `<prefix>/close`, Module deletion or Patch load. Editor keys act only while the editor has the keyboard (no alert or file question, no other widget taking them); one held key is one undo step, and a gesture that changes nothing records none. Mouse drags move with 1× scale (10× finer with `Shift`).

## Curve (`curve`)

Group: `Math`. Bends a signal through a user-drawn curve of 2 to 16 points.

Inlet `in` "In". Outlet `out` "Out".

| Parameter | Label | Range | Default | Unit | Curve |
| --- | --- | --- | --- | --- | --- |
| `model` | Shape | Linear, Smooth, Step | 0 (`Linear`) | Choice | |
| `outside` | Outside | Hold, Line, Wrap | 0 (`Hold`) | Choice | |

- **Data JSON.** `{"points":[{"x":-1,"y":-1},{"x":1,"y":1}]}` (default when absent: that 2-point identity). Limits: 2..16 points; `x` finite in `[-1, 1]`, strictly increasing with `x[i] - x[i-1] >= 1e-4`; `y` finite in `[-1, 1]`. Any violation throws `curve: <reason>`.
- **Models (`model`).** On interval `[x0, x1]` (`h = x1 - x0`, `t = (x - x0) / h`): `Linear` = `y0 + t * (y1 - y0)`. `Smooth` = Fritsch-Carlson monotone cubic Hermite (precomputed in `load()`): secants `d[i] = (y[i+1]-y[i])/(x[i+1]-x[i])`; `m[0] = d[0]`, `m[n-1] = d[n-2]`, interior `m[i] = (d[i-1]+d[i])/2` when same sign else `0`; for each segment if `d[i] == 0` set `m[i] = m[i+1] = 0`, else if `a^2+b^2 > 9` (`a = m[i]/d[i]`, `b = m[i+1]/d[i]`) scale both by `3/sqrt(a^2+b^2)`; eval `h00*y0 + h10*h*m0 + h01*y1 + h11*h*m1`. `Step` = `y0` for `x0 <= x < x1`, and `y[n-1]` at `x == x[n-1]`.
- **Outside (`outside`).** For `x < x[0]` or `x > x[n-1]`: `Hold` clamps to `y[0]` or `y[n-1]`. `Line` extends the end segment slope (`Linear`: `d`, `Smooth`: `m`, `Step`: `0`). `Wrap` maps `span = x[n-1]-x[0]`, `x = x[0] + (x-x[0]) - span*floor((x-x[0])/span)` (clamping rounding `>= x[n-1]` to `x[0]`).
- **First sample, reset, audio-rate, NaN, bypass, cost.** Stateless except 5 ms data-swap crossfade (first block after reset never fades). Audio-rate `in` evaluates per frame. `finite()` wraps `in` and `out`. Bypass: `Pass` (`in` to `out`). Cost: ~25–50 ns/Lane-second (≤ 16-point scan).
- **Editor (`curve_edit/*`, avoiding EQ/Compressor's `curve/*`).** Default size 720×460. Plot domain `x: [-1, 1]`, `y: [-1, 1]`. Handles `curve_edit/point/<i>`: drag moves `x` and `y` (`x` clamped between neighbours ±`1e-4`), `Shift` 10× finer. Double-click empty plot area inserts a point (up to 16); right-click or `Delete`/`Backspace` removes selected point (down to 2). Keyboard: `Tab`/`Left`/`Right` select point, arrows nudge by `0.01` (`Shift` `0.001`). Controls: `curve_edit/model`, `curve_edit/outside`, `curve_edit/field/x`, `curve_edit/field/y`, `curve_edit/add`, `curve_edit/delete`, `curve_edit/reset`, `curve_edit/graph`, `curve_edit/message`.

| # | Points / Setup | `in` | Expected `out` |
| --- | --- | --- | --- |
| 1 | Default `[(-1,-1),(1,1)]`, Linear | `-0.25` | `-0.25` |
| 2 | Default, Hold | `-1.5` | `-1.0` |
| 3 | Default, Hold | `1.5` | `1.0` |
| 4 | Default, Line | `1.5` | `1.5` |
| 5 | Default, Wrap | `1.25` | `-0.75` |
| 6 | Default, Wrap | `-1.25` | `0.75` |
| 7 | `[(0,0),(0.5,1),(1,0)]`, Linear | `0.75` | `0.5` |
| 8 | `[(0,0),(0.5,1),(1,0)]`, Step | `0.49` / `0.5` / `1.0` | `0.0` / `1.0` / `0.0` |
| 9 | `[(0,0),(0.5,1),(1,1)]`, Smooth | `0.75` | `1.0` (no overshoot) |
| 10 | Default, Linear | `NaN` | `0.0` |

## Sequencer (`sequencer`)

Group: `Clock`. 16-step value and Gate sequencer with per-step length and direction.

Inlets `clock` "Clock", `reset` "Reset". Outlets `value` "Value", `gate` "Gate", `pulse` "Pulse", `phase` "Position".

| Parameter | Label | Range | Default | Unit | Curve |
| --- | --- | --- | --- | --- | --- |
| `model` | Direction | Forward, Reverse, Ping-Pong, Random | 0 (`Forward`) | Choice | |
| `steps` | Steps | 1 .. 16 | 8 | Plain | linear (`jump = true`) |
| `gate_length` | Gate Length | 0 .. 1 | 0.5 | Plain | linear |
| `offset` | Offset | -100 .. 100 | 0 | Plain | two_sided(1) |

- **Data JSON.** `{"steps":[{"value":0,"gate":true,"length":1}, ...]}` with **exactly 16** entries (default when absent: all 16 `{0, true, 1}`). Limits: `value` finite in `[-100, 100]`, `gate` bool, `length` whole number `1..16`. Violations throw `sequencer: <reason>`.
- **Timing & Models.** `N = clamp(round(steps), 1, 16)`. The first clock Rise after reset enters step `0` (`N - 1` for `Reverse`) with `tick = 0`. Each later clock Rise increments `tick`; while `tick < step.length` it stays on the step without firing `pulse`; when `tick >= step.length` it resets `tick = 0` and advances: `Forward`: `(s + 1) mod N`; `Reverse`: `(s + N - 1) mod N`; `Ping-Pong`: bounces at `0` and `N - 1` without repeating ends (`0,1,2,3,2,1,0` for `N=4`, constant `0` for `N=1`); `Random`: `floor(u * N)` from `io.rng()` (one draw every frame in every Lane so scalar and SIMD match).
- **Outlets.** `value = finite(step.value + offset)`. `phase = min(step, N - 1) / N` (`0` before the first Rise). On entering a step with `gate == true`, `pulse` fires a 1 ms `pmo::dsp::Pulse`; `gate` is `pulse` when `gate_length <= 0`, full step (tying into next gated step) when `gate_length >= 1`, else `max(1, round(step.length * last_period * gate_length))` frames (`last_period` = frames between last two clock Rises, defaulting to `0.1 * rate` before measured). `gate_length` is read when a step begins; a later change waits for the next step. Muted steps output `gate = 0`, `pulse = 0`.
- **First sample, reset, audio-rate, NaN, bypass, cost.** Before the first Rise the step that this Rise will enter already stands: `step = 0` (`N - 1` in `Reverse`), `value = step.value + offset` (it follows `model` and `steps` at once), `gate = 0`, `pulse = 0`, `phase = 0`. Reset Rise sets `step = 0` (`N - 1` in `Reverse`), `dir = +1`, `tick = 0`, closes gate. Reset comes first: a Clock Rise in the same frame then enters the first step, as in Rhythm. Reset keeps `last_period`. A gate's time runs on while its step's `gate` is switched off, so switching it on again never revives a gate that is over. Audio-rate `offset` updates every frame; shrinking `steps` wraps `step` on the next advance. `finite()` on all Inlets/Outlets. Bypass: `Silence`. Cost: ~30 ns/Lane-second.
- **Editor (`seq/*`).** Default size 840×380. 16 vertical columns (`seq/step/0` .. `15`), muted beyond `steps`. Per column: value slider `seq/value/<i>` (drag vertical, `Shift` 10× finer, double-click resets to `0`), gate toggle `seq/gate/<i>`, length stepper `seq/len/<i>` (drag/wheel `1..16`). Keyboard: `Left`/`Right` select step, `Up`/`Down` adjust value (`Shift` 10×), `Space` toggles gate, `[`/`]` adjust length. Controls: `seq/model`, `seq/steps`, `seq/gate_length`, `seq/offset`, `seq/field/value`, `seq/field/length`, `seq/clear`, `seq/message`.

| # | Setup (48 kHz, period 4800 = 100 ms) | Input | Expected result |
| --- | --- | --- | --- |
| 1 | Default | Before first Rise | `value=0`, `gate=0`, `pulse=0`, `phase=0` |
| 2 | Forward, steps=4, step 2 val=12, off=7 | On 3rd Rise | `step=2`, `value=19.0`, `phase=0.5` |
| 3 | Forward, steps=4 | 5 Rises | Steps `0, 1, 2, 3, 0` |
| 4 | Reverse, steps=4 | 4 Rises | Steps `3, 2, 1, 0` |
| 5 | Ping-Pong, steps=4 | 7 Rises | Steps `0, 1, 2, 3, 2, 1, 0` |
| 6 | Step 0 `length=3`, Forward | 4 Rises | Step `0` on Rises 1–3 (`pulse` on 1 only), step `1` on Rise 4 |
| 7 | Step 0 `gate=false`, `value=5` | On Rise 1 | `value=5.0`, `gate=0`, `pulse=0`, `phase=0` |
| 8 | `length=2`, `gate_length=0.5` | On Rise 1 (after period 4800) | `gate=1` for 4800 frames, then `0` for 4800 frames |
| 9 | `gate_length=0`, `gate=true` | On Rise 1 | `gate=1` and `pulse=1` for 48 frames (1 ms) |
| 10 | Reset + Clock Rise same frame | Step was 3, Forward | Lands on step `0`, `tick=0` |

## Segments (`segments`)

Group: `Modulation`. Multi-stage envelope with 2 to 8 points of time, level and shape.

Inlets `gate` "Gate", `velocity` "Velocity" (default `1` when unconnected). Outlet `out` "Out".

| Parameter | Label | Range | Default | Unit | Curve |
| --- | --- | --- | --- | --- | --- |
| `model` | Mode | One-Shot, Sustain, Loop | 1 (`Sustain`) | Choice | |
| `rate` | Rate | 0.1 .. 10 | 1 | Plain | logarithmic |
| `velocity_amount` | Velocity | 0 .. 1 | 0 | Plain | linear |

- **Data JSON.** `{"sustain":2,"loop_start":1,"loop_end":2,"points":[{"time":0,"level":0,"shape":0},{"time":0.01,"level":1,"shape":0},{"time":0.1,"level":0.5,"shape":0},{"time":0.2,"level":0,"shape":0}]}` (default when absent). Limits: 2..8 points; `points[0].time == 0`; `points[i].time` finite in `[0, 30]` for `i >= 1`; `level` in `[0, 1]`; `shape` in `[-1, 1]`; `sustain` int in `0..count-1`; `loop_start` in `0..count-2`, `loop_end` in `1..count-1`, `loop_start < loop_end`. Violations throw `segments: <reason>`.
- **No endless notes.** Holding and looping need a high Gate: a release never turns into either, whatever `data` or `model` arrives. A held Voice leaves on Gate Fall in `Loop`, and at once in `One-Shot`. In `Sustain` with `sustain == count - 1` a Fall before that point goes in a straight line over 5 ms to the last level and stays there.
- **Curve law.** Moves `envelope::curve_shape` (`modules/envelope/envelope.h`) to `core/include/pmo/dsp/envelope_curve.h` so `envelope` stays bit-identical and `segments` shares it: `b = shape * -3`, `(exp2(b * u) - 1) / (exp2(b) - 1)` with the small-argument series for `|b| < 0.25`. `shape > 0` bulges upward, `< 0` sags downward, `0` is linear, for rising and falling segments alike: where a point is drawn lower than the one before, `b = shape * 3`. Segment frames `N = max(1, round(point.time / rate * sample_rate))`; zero-duration segments finish in 1 frame. Target levels multiply by `1 - velocity_amount + velocity_amount * clamp(velocity, 0, 1)`.
- **Models (`model`).** On Gate Rise, start from current level (click-free retrigger) toward `points[1]`. `One-Shot`: walks `1..count-1`, ignores Fall, holds `points[count-1].level`. `Sustain`: walks to `points[sustain]`, holds while Gate is high; on Fall starts from current level and walks `sustain+1..count-1`, holding final level. `Loop`: walks to `points[loop_end]`, wraps smoothly from current level to `points[loop_start+1]` while Gate is high; on Fall walks `loop_end+1..count-1` (if `loop_end == count-1` there is no segment left: it goes from the current level to `0` in a straight line over 5 ms and stays there).
- **First sample, reset, audio-rate, NaN, bypass, cost.** Starts at `0`, idle (`gate` low). Reset clears stage, phase and level to `0`. Audio-rate `rate` advances normalized segment progress `u` by `rate / (point.time * sample_rate)` per frame (or `1` when `point.time == 0`), so speed changes never jump. `finite()` on Inlets/Outlets, output clamped to `[0, 1]`. Bypass: `Silence`. Cost: ~30–50 ns/Lane-second.
- **Editor (`seg/*`).** Default size 800×440. Point handles `seg/point/<i>` (`i=0` locked at `time=0`, drags level only; others drag `time` and `level`, `Shift` 10× finer). Curve midpoint handles `seg/shape/<i>` drag `shape` vertically (`-1..1`, double-click resets to `0`). Double-click segment inserts point (up to 8); right-click or `Delete` removes (down to 2). Keyboard: `Tab`/`Left`/`Right` select point, arrows nudge (`Shift` 10×), `S` sets sustain point, `L`/`E` set loop start/end. Controls: `seg/model`, `seg/rate`, `seg/velocity_amount`, `seg/sustain`, `seg/loop_start`, `seg/loop_end`, `seg/field/time`, `seg/field/level`, `seg/field/shape`, `seg/add`, `seg/delete`, `seg/graph`, `seg/message`.

| # | Setup (48 kHz, default 4-point) | Input | Expected `out` |
| --- | --- | --- | --- |
| 1 | Sustain | Before Gate Rise | `0.0` |
| 2 | Sustain, seg 1 `time=0.01`, `shape=0` | Gate Rise at frame 0 | frame 239: `0.5`, frame 479: `1.0` |
| 3 | Seg 1 `shape=1.0`, `u=0.5` | Halfway through `0 -> 1` | `0.73879613` (`(1 - 2^-1.5) / 0.875`) |
| 4 | Seg 1 `shape=-1.0`, `u=0.5` | Halfway through `0 -> 1` | `0.26120388` (`(2^1.5 - 1) / 7`) |
| 5 | Sustain, `sustain=2` | Gate held 1 s | Holds `0.5` |
| 6 | Sustain, `sustain=2`, seg 3 `time=0.2` | Gate Fall at `0.5` | 0.1 s later: `0.25`, 0.2 s later: `0.0` |
| 7 | One-Shot | 1-frame Gate Pulse | Walks all 3 segments to final `0.0` |
| 8 | Loop `loop_start=0, loop_end=2` | Gate held past seg 2 | Wraps from `0.5` to `points[1]=1.0` over `0.01 s`, then back to `0.5` |
| 9 | `rate=2.0`, seg 1 `time=0.01` | Gate Rise at frame 0 | Reaches `1.0` at frame 239 (5 ms) |
| 10 | `velocity_amount=1.0`, `velocity=0.5` | Gate Rise, seg 1 `time=0.01` | Reaches peak `0.5` at frame 479 |

## Expression (`expression`)

Group: `Math`. Compiles and evaluates a typed math formula per sample on four Inlets and two Parameters.

Inlets `a` "A", `b` "B", `c` "C", `d` "D". Outlet `out` "Out".

| Parameter | Label | Range | Default | Unit | Curve |
| --- | --- | --- | --- | --- | --- |
| `x` | X | -100 .. 100 | 0 | Plain | two_sided(1) |
| `y` | Y | -100 .. 100 | 0 | Plain | two_sided(1) |

- **Data JSON.** `{"expr":"a * sin(b) + c"}` (default when absent: `{"expr":"a"}`). Limits: max 256 ASCII bytes, AST/nesting depth 16, 64 VM instructions, 16 float constants, stack depth 16.
- **Precedence (low to high).** (1) `cond ? t : f` (right-assoc; true when `cond > 0.5`; evaluates both branches and blends via `math::select` so SIMD never branches); (2) `< <= > >= == !=` (left-assoc, returns `1` or `0`); (3) `+ -` (left-assoc); (4) `* / %` (left-assoc; `/` returns `0` when divisor is `0`; `%` is `a - b * floor(a / b)`, `0` when `b == 0` or wrong sign/equal); (5) unary `+ -` (right-assoc); (6) `^` (right-assoc; `b == 0 -> 1`, `a == 0 -> 0`, else `exp2(b * log2(|a|))`, negative when `a < 0` unless `b` is an even whole number, so that `(-2) ^ 2 = 4`, `(-2) ^ 3 = -8` and `(-2) ^ 0.5 = -1.41421`; whole `|b| <= 8` gives the exact products); (7) literal, variable (`a b c d x y`), constant (`pi = 3.14159265f`, `tau = 6.28318531f`, `ln2 = 0.69314718f`, `e = 2.71828175f`), call, `(expr)`.
- **Functions (`pmo/math.h`).** Unary: `abs`, `sqrt` (`0` for `< 0`), `floor`, `exp2`, `log2` (`0` for `<= 0`), `sin`, `cos`, `tan_pi`, `tanh`, `atan`, `note_to_freq`, `db_to_gain`. Binary: `min`, `max`. Ternary: `select(c, u, v)` (`c > 0.5`).
- **Fixed VM & determinism.** Compiled off the audio thread in `load()` into immutable `Program { std::array<Instr, 64> code; std::array<float, 16> consts; uint8_t count, const_count, max_stack; uint64_t revision; }` (`Instr`: 4 bytes `op, arg, pad`). Runs identically on `float` and `f4` with `pmo::math` and `pmo::dsp::finite` on every input, hazardous op (`/ % ^ sqrt log2 exp2 tan_pi`) and Outlet — scalar and SIMD give identical bits.
- **Errors with position.** `CompileError { std::string message; int column; }` (0-based byte offset). `load()` throws `expression at col <column + 1>: <message>` for empty string, > 256 bytes, non-ASCII, bad token, unknown name, wrong arity, missing `)` or `:`, trailing input, or size-limit overflow.
- **First sample, reset, audio-rate, NaN, bypass, cost.** Stateless except 5 ms swap crossfade. All Inlets and `x`/`y` evaluate every frame. Non-finite inputs become `0` before evaluation; invalid math yields finite defined results. Bypass: `Silence`. Cost: ~3–8 ns per instruction per Lane-second (~40 ns for 8 instructions).
- **Editor (`expr/*`).** Default size 680×260. Multi-line/single-line mono input `expr/input`, buttons `expr/apply` (`Ctrl+Enter` / `Cmd+Enter` or `Apply`), `expr/reset`. Reference chips `expr/ref/vars`, `expr/ref/funcs` show clickable tokens that insert at cursor. Live validation displays `expr/message` with `line 1, col N` and highlights the error column; bad formulas never replace the stored Patch formula. A formula typed but not applied stays as that Module's draft, marked `expr/draft`, until it is applied, discarded with `RESET`, or the Module is deleted or another Patch is loaded; while a draft differs from the stored formula (also after undo or MCP changed it) `RESET` brings the stored one back into the field, and only without a draft restores the default `a`.

| # | Formula | Inputs | Expected `out` |
| --- | --- | --- | --- |
| 1 | `a` | `a=0.5` | `0.5` |
| 2 | `a + b * c` | `a=1, b=2, c=3` | `7.0` |
| 3 | `-2 ^ 2` | — | `-4.0` (`^` tighter than unary `-`) |
| 4 | `2 ^ 3 ^ 2` | — | `512.0` (right-associative) |
| 5 | `a / b` | `a=5, b=0` | `0.0` |
| 6 | `a % b` | `a=-1, b=3` (and `b=0`) | `2.0` (and `0.0`) |
| 7 | `log2(a) + sqrt(b)` | `a=0, b=-4` | `0.0` |
| 8 | `a > 0.5 ? b : c` | `a=1, b=10, c=20` (and `a=0`) | `10.0` (and `20.0`) |
| 9 | `note_to_freq(69) * db_to_gain(0)` | — | `440.0` |
| 10 | `sin(pi * 0.5) + a` | `a=NaN` | `1.0` (within `1e-6`) |

## Decisions

1. **Strict rejection in `load()`, never silent repair:** matches `pmo::modetable::parse` so damaged Patches fail loudly instead of changing sound invisibly.
2. **Fritsch-Carlson Hermite for Curve `Smooth`:** guarantees zero overshoot on flat or monotonic control segments while staying C1 continuous.
3. **Curve editor uses prefix `curve_edit/*` and Meter uses `meter_mod/*`:** avoids colliding with existing EQ/Compressor `curve/*` and top-bar `meter/*` widget names.
4. **Sequencer always stores 16 steps in JSON:** shortening the `Steps` Parameter hides steps without discarding user edits.
5. **Segments shares `envelope_curve.h` with ADSR:** guarantees one exponential curve law across the project with zero drift from `envelope`.
6. **Expression evaluates both ternary branches and blends via `math::select`:** keeps SIMD Lanes branchless and guarantees identical bits between `float` and `f4`.
7. **Expression limits: 256 bytes, 64 instructions, 16 constants, depth 16:** keeps the compiled program fixed-size on the stack/object with zero audio-thread heap indirection.
8. **Unary `-` binds looser than `^`:** matches standard mathematical notation (`-2^2 = -4`).
