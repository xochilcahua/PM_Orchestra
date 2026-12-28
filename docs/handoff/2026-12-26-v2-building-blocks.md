# Handoff: 1.5 is the next release (2026-12-26)

Read `docs/roadmap.md` for the order of work. This page says where everything is.

## Branches

All are pushed to the private repository (`origin`). `t/v2-blocks-3` is on `main` since 2026-12-26; nothing below is public. Work happens in worktrees under `.worktrees/`.

| Branch | Holds | State | Worktree |
|---|---|---|---|
| `b/window` | Version 1.1 and the even grey of bypassed Modules | Audited, tested with real windows. Contained in `t/v2-blocks-3`; no longer released on its own | none |
| `t/v2-blocks-3` | The join of version 2: 32 Building Blocks, Curve, Sequencer, Segments and Expression with their editors, CC In, Scope and Meter with live pictures, String with Buzz and Bow, example Patches Plucked Wire and Drawn Steps, large files split by subject | Joined, everything audited (`24817ca6`). On the Mac all tests pass, with and without windows. Installed on the human's Mac since 2026-12-26 (`df0d2d38`; the two differ only in a test); they are trying it | `win-core` |
| `t/v2-cheaper-winds`, `t/v15-gaps` | Cheaper Bow, Blown and String; Module count, CC In events, Linux tests, editor keys under an alert | Joined into `t/v2-blocks-3` | `v2-editors`, `v15-gaps` |
| `t/v15-icons` | 39 icon drawings, `design/icons/` | Approved, built into the icon atlas, joined into `t/v2-blocks-3` | `v15-icons` |
| `t/v15-docs`, `t/v15-live-changes` | README and release notes for 1.5.0; `test_plugin_random_changes` and two repairs in loading Patches | Joined into `t/v2-blocks-3` | `v15-gaps`, `v2-editors` |
| `t/v15-engine-repairs`, `t/v15-module-repairs`, `t/v15-window-repairs` | Repairs after the first release audits | Joined into `t/v2-blocks-3`, now at `ba939da1` | `v2-editors`, `v15-icons`, `v15-gaps` |
| `t/v2-notes` | Prototype for Note Cables (ADR-0020, proposed): MIDI In, Chord, CV to Note | Code and tests written, never compiled. Parked: ADR-0020 needs the human's decision | `v2-notes` |
| `t/v2-lanes`, `t/v2-blocks-4`, `t/v2-bow`, `t/v2-split`, `t/v2-string`, `t/v2-tidy`, `t/v2-looking`, `t/v2-editors` | Parts of the above | Joined into `t/v2-blocks-3` | none |
| `t/mcp-sweep` | A test that drives every Module and Patch over MCP | Never merged | none |
| `t/w4-quality` | A sound-quality measuring tool with report | Never merged | none |
| `b/wave-3`, `t/ci-fixes` | A small Noise speed-up; a Blown test overflow | Look whether `b/window` already has them | none |

## Next steps

The working plan with quotas and reserve is `.scratch/v2/PLAN.md`. No new scope before these are done.

The steps to 1.5 stand in `docs/roadmap.md`, "Before 1.5 is released". The version installed before is kept in `.scratch/v1/run/before-v2`.

Right now (2026-12-28): the 1.5.0 code is public (`e767cf7`), but there is no release page yet; it waits for the new presets. They are on `t/v15-presets` (worktree `win-core`), installed on the human's Mac, 33 in all, not yet on `main`. All tests without windows pass there, except that the Module tests were not repeated (no Module changed); the tests with real windows, Linux and a code audit of the scroll bar change were not run.

Next: 1. the human listens and says yes or names presets to change (weakest in blind listening: Shaker Roll, Snare Drum Physics, Reed Wind, Deep Bass, Freak Box). 2. Join into `main`. 3. `bash .scratch/v1/public-sync.sh main main "<message>"`. 4. Change the count of example Patches from 44 to 33 in `.scratch/v1/package-mac.sh` and both `release-readme*.txt`, then build both downloads again with `bash .scratch/v1/package-mac.sh PM-Orchestra-1.5.0-mac-arm64` and `bash .scratch/v1/package-linux.sh PM-Orchestra-1.5.0-linux-x86_64`. 5. Release page: text in `.scratch/v1/release-notes-1.5.0.md`, whose part on presets must be taken from `docs/releases/1.5.0.md` again, and `@SUMS@` replaced by the checksums. GitHub's own check fails only on speed limits and one time-out of its slow machine.

Tools for presets by ear: `.scratch/v2/listen.py` (turns every saved Patch into sound), `.scratch/v2/preset-check.py` (knobs, envelopes, CPU), `.scratch/v2/pack.py` (layout).

Afterwards: several coupled strings (Part C of `docs/design/string-bow-buzz.md`), the larger Scope window, note Cables if ADR-0020 is accepted, the tidy-up in `docs/design/repo-tidy.md`. Still owed for the blocks: the CPU limit of a small block in `docs/test-numbers.md`, evidence folders for issues 11 to 16.

## Known on the Linux PC

Measured alone, limit 0.5% per Voice: Bow 0.41%, Blown 0.40% for all Models. `module.wavetable` sits at its limit of 0.45%. The speed of this computer drifts by about 5%, so compare old and new alternately.

## Decided lately

- One Cable per Inlet; a new one replaces the old (ADR-0014).
- Knob curves are even, and do not change again after the next release.
- 1.5 is the next release, in place of 1.1, without the note Modules (the human, 2026-12-26). It goes to `main` and to the public only after their test and their yes.
- Antigravity gets no more tasks (the human, 2026-12-26). Claude does the work itself; fresh Claude sub-agents audit.
- Code carries no comments, and names explain themselves (`AGENTS.md`).

## Known and accepted

- Gate Delay costs about a quarter more per Voice with many Voices; its queue stays separate per Lane.
- Statistics, Model 2, costs twice as much per Voice at 64 Voices.
- String: with a bright low string, moving Pitch leaves -69 dB and moving Position -58 dB above 4 kHz. That is interpolation; no sample is cut.
- String: very fast Pitch jumps over several octaves hide and release stored energy, up to 29 dB. Ordinary vibrato changes at most 0.5 dB.
- Statistics above 549 kHz and counts beyond 32 bits are not exact.
- Bow: speaks from a Bow Speed of about 0.05; slow and forceful bowing slips several times per period, with pitch and tone right. With the bow near the end of the string at full speed the output is about 20 dB louder. Buzz brightens less at 96 and 192 kHz.
- Two window repairs answer findings that were only read in the code: a click beside the Filter box, and file questions behind an editor. Neither fault could be made to happen in the old code, so their tests also pass there.
- GitHub's CI is slower than the CPU limits of `module.wavetable` and `module.blown` (issue 10).
