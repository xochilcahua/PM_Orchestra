# Voices CPU profile

Measured on this Mac (Apple arm64, Apple clang 21, Release Ninja build) on 2026-12-18. The render is `tests/voices/fixtures/cases/cpu.json` with 16 Voices, block 16, 48 kHz, 2 s, best of 3 as `tests/voices/voices_cpu.cpp` runs it.

| | best s CPU per second of audio | percent per Voice |
|---|---:|---:|
| Before | 0.00778 | 0.0486 |
| After | 0.00404 | 0.0253 |

That is 48.1% less CPU. The frozen limit in `voices_cpu.cpp` stays at 0.016. The Linux CI runner measured 0.0162 to 0.0168 before; at this ratio it should measure about 0.0084 to 0.0087, under the 0.012 target.

## Top costs before

`sample` of a long render, 4 s at 1 ms (3416 samples):

| Function | Samples | Share |
|---|---:|---:|
| `CompiledSchedule::Impl::render_boundary` | 2740 | 80.2% |
| `CompiledSchedule::Impl::render_block` (mostly `render_note_in`) | 539 | 15.8% |
| `CompiledSchedule::Impl::prepare_next_note_block` | 91 | 2.7% |
| `CompiledSchedule::Impl::end_of_block` | 14 | 0.4% |
| `Engine::Impl::render_one` | 8 | 0.2% |
| `_platform_memmove` | 5 | 0.1% |

`render_boundary` dominated because it recomputed `equal_power_pan` for every frame of every Voice even when Pan was a shared constant buffer, read each Lane out of the interleaved `f4` through a branch per sample, and wrote `last1`/`last2` per sample. `render_note_in` and `prepare_next_note_block` rewrote all six Note In outlets for every Voice every block even when no note event had changed them.

## Top costs after

`sample` of a long render, 4 s at 1 ms (3416 samples):

| Function | Samples | Share |
|---|---:|---:|
| `CompiledSchedule::Impl::render_boundary` | 3000 | 87.8% |
| `Engine::process` | 61 | 1.8% |
| `_platform_memmove` | 58 | 1.7% |
| `CompiledSchedule::Impl::end_of_block` | 42 | 1.2% |
| `CompiledSchedule::Impl::render_block` | 20 | 0.6% |
| `Engine::Impl::render_one` | 17 | 0.5% |
| `Engine::Impl::write_audio_out` | 17 | 0.5% |

## Changes and contracts

- `render_boundary` hoists each Inlet's shared/per-Voice and null state out of the inner loops. A shared Pan law is computed once per block (once per block when block-constant, otherwise per frame), and a per-Voice Pan that is constant across the block computes its gains once per Lane. The pan law, clamping and `pmo::math` calls are unchanged and bit-exact.
- `render_boundary` accumulates per Lane in ascending Lane order into per-frame sums and applies the same click-correction sequence per frame and side. Only the final two contributions per Lane are kept for `last1`/`last2`; the final state is identical to the per-sample update.
- `prepare_next_note_block` runs only after a note state change or a suffix write that leaves another block's prefix stale. `render_note_in` rewrites the Note In outlets only while the note signal is dirty. Note on/off, expressions, voice moves, retriggers, lane reset and Voice end mark the state dirty. The dirty flag is captured at the start of a block, so a Voice Guard reset inside a block still renders the Note In outlets for the next block. Reset does not clear Note In node outlets directly; `render_note_in` owns them and refreshes them from `note_out`, so a stale outlet from a guarded Lane would otherwise be read in the next block.
- A Voice Guard or Voice end clears only the guarded Lane in its own Lane Group, never the same local Lane in another Lane Group. This fixes a pre-existing bug where a NaN in one Voice zeroed other Voices for a block. The `fx_nan` golden therefore changes from main's `e0c79e90...` to `c69945a1...` (only the guard block's other-Voice sample changes); that change is intended. The probe test in `voices_cpu_audit` shows the guarded Lane's Note In outlet is zero in the next block (`b3fe4b17...`), and fails (`23fce38f...`) if the dirty flag is cleared too late.
- The golden SHA-256 tests in `tests/voices/voices_cpu_sound.cpp` cover the determinism Patch, the cpu Patch, moving Pan, constant and clamped Pan, and automatic summing. They and `voices_determinism` stay identical.

No Module code changed; the work is in the Engine schedule in `core/src/engine/schedule.cpp` and `core/src/engine/schedule.h`.
