# Roadmap

What is done, what comes next and what comes later. Updated at every join of branches; the branches themselves are in the newest file of `docs/handoff/`. State: 2026-12-26.

| Version | Holds | State |
|---|---|---|
| 1.0.0 | 25 Modules, Patch Bay, Control Bay, MCP server; Mac and Linux | Released 2026-12-23 |
| 1.5 | Everything meant for 1.1 (repaired window, Preset Bay, even knob curves, one Cable per Inlet, new Module graphics and editors, better Reed, Jet and filters), 32 Building Blocks, String with Buzz and Bow, Curve, Sequencer, Segments, Expression, CC In, Scope, Meter: 67 Modules | The next release (the human, 2026-12-26), in place of 1.1. Built, audited and joined on `t/v2-blocks-3`, installed on the human's Mac. What is left stands below |
| 2.0 | Seven note Building Blocks, below | Prototype written, waits for the decision on ADR-0020 |
| 1.x | Older Macs | After 1.5 |
| 3 | Mutable Instruments Modules, FM synth Patches, sampler, FFT | Candidates |
| 3 or 4 | Script: a Module whose code the user writes | Candidate |
| Open | Linux and Windows | After version 2, perhaps after 4 (the human, 2026-12-25) |

## Version 2, Building Blocks

The full list with what each one does is `docs/design/v2-modules.md`.

- **Built (32):** Math, Function, Range, Convert, Values, Accumulate, Statistics, Compare, Logic, Select, Route, Clock, Transport, Divider, Counter, Edge, Gate Length, Gate Delay, Chance, Timer, Rhythm, Hold, Slew, Random, Quantizer, Follower, Comb, One Pole, Crossfade, Pan, Mid/Side, Table.
- **Built since (7):** Curve, Sequencer, Segments and Expression with their editors, CC In, Scope and Meter (issues 17, 19 and 20).
- **To build (7):** MIDI Out, Note Filter, Note Transpose, Note Velocity, Chord, Arpeggiator, Note Delay (issues 9 and 18). They need Cables that carry notes: ADR-0020, proposed.
- **Also open:** the larger Scope window.

## Version 2, physical modeling

- **String:** repaired and audited 2026-12-26.
- **Buzz and Bow** (issues 3 and 2): audited 2026-12-26, inside String.
- **Later:** several coupled strings.

## Before 1.5 is released

No new scope: only what stands here, and repairs.

| # | Step | Needs | Done when |
|---|---|---|---|
| 1 | The human's hands-on test of the installed version | done 2026-12-26 | No significant faults found. Their notes on the UI are small and come after 1.5 |
| 2 | An automatic search for crashes: every Module and every example Patch, extreme values, many Cables, saving and loading; now and again on the final state. Done 2026-12-26: 4814 random Patches rendered, and changes, automation, saving and loading while playing (`test_plugin_random_changes`, over 15,000 sequences); no crash; two small faults in loading found and repaired. Still open: the window, and one repeat on the final state | nothing | No crash, no invalid number, no lost work |
| 3 | Bow and Blown cheaper on x86-64, same sound | done 2026-12-26: Bow 0.41%, Blown 0.40%, plain String 0.065% (was 0.13%); audited and joined | Both at most 0.47% per Voice alone on the Linux PC; audit passes |
| 4 | Icons for the new Modules, drawn as one set | done 2026-12-26: approved by the human, built in, joined | Every Module has its own icon; none is a placeholder |
| 5 | Version label counts the Modules itself (it says 27, there are 67) | done 2026-12-26, joined | Label and test follow the registry |
| 6 | Tests for CC In Parameters changed by Engine events, and for the keys of the Patch Bay window | done 2026-12-26, joined | Both would fail if the wiring broke |
| 7 | The four UI tests that fail on the Linux PC (`ui_T2b`, `ui_T6b`, `ui_T12`, `ui_T15`) | corrected 2026-12-26, all four were test faults; full run on the Linux PC: three timing tests failed under load and pass alone, `ui_T18` crashed on a fault of the test, repaired; repeated: only timing tests fail under load, they pass alone | Cause known; product faults repaired, test faults corrected |
| 8 | README, pictures, example Patches and release notes for 1.5 | 2, 4 | A newcomer finds every new Module |
| 9 | Version 1.5.0, full test run on both computers, two blind audits of the whole difference to 1.0.0. First round 2026-12-26: Engine, window and Building Blocks failed. Worst: a Cable into Voice Mix with an amount other than 1 is heard only for the first four Voices, measured, also in 1.0.0. Repaired with tests. Done 2026-12-26 at `d232ef3c`: on the Mac all tests with and without windows pass (after the last repair only the affected ones were repeated), memory checks and random searches clean; Linux passed all 287 at `ba939da1`. Two blind audits of the repairs passed; the last repair answers the final audit and was not audited again (the human, 2026-12-26: no more audits for 1.5) | 2 to 8 | Both audits pass |
| 10 | Join into `main` (done 2026-12-26), publish | 9 and the human's yes | Release is public |

2, 3, 5, 6 and 7 run side by side. A UI note is taken before 1.5 only if it changes a Parameter's range or curve or what a Patch saves, because that cannot be changed later without changing the users' Patches. The release notes must say that host automation recorded with 1.0.0 plays differently, because knob curves changed. They do not change again after 1.5.

## After 1.5, before 2.0

1. The human's UI notes, as a small release of their own.
2. The tidy-up in `docs/design/repo-tidy.md`: it renames files everywhere, so it waits until 1.5 is out.
3. The decision on ADR-0020, then the seven note Building Blocks.
4. A fresh look at version 2: what does it give that VCV Rack doesn't?

## Put off from 1.5 to the start of version 2

The human, 2026-12-26: only essentials for 1.5, the rest waits here.

- One more blind audit of the last repair (`d232ef3c`) and of the whole of 1.5; the full Linux run on that commit.
- A longer random search for crashes and sounds, also with memory checks.
- A very short note loses its delayed sound when the gate comes from a Clock, LFO, Noise or Random (`docs/modules/gate_delay.md`).
- New or Open drops a formula that was typed but not applied; only the unsaved mark warns.
- New pictures for the README, taken from the final build.
- Module CPU limit of a small block, evidence folders for issues 11 to 16.

## Later, small

- A structural Choice changed in the window reaches the Engine only with the next edit; to be repaired before the first Module gets one.
- After a failed hand-over of a schedule, a change of block size, rate class or Polyphony compiles again on every main-thread call until the host restarts the plugin.
- Voice Guard ends a Voice that was sounding without the short fade.
- Work per frame that grows with the Patch: Cable routing, Control Bay layout, pictures of more than four Modal or Wavetable Modules.
- String stays on its long path for some seconds after Tension Glide went back to 0.
- Sequencer keeps reading a step beyond Steps until it ends; Math Power and the Expression `^` differ for negative bases.
- Dragging a Module while the layout changes; Delete while a point is being drawn in Curve and Segments.
- File names with characters Windows forbids.
