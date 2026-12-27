# Delivery workflow

How agents turn an approved scope into working code. The orchestrator (the main Claude Code session) plans and coordinates; **it does not write tests or production code itself**. All work is ticket-based, test-first, and independently audited.

## Roles

| Role | Who | Does | Never |
|---|---|---|---|
| **Orchestrator** | Main session (Opus) | Plans, splits work, writes briefs, reads the proof, decides what it leaves open, merges | Writes tests or implementation |
| **Worker** | OpenCode session or Antigravity agent (`opencode.md` says which); a Claude sub-agent only as an escalation | Takes one brief to its end in its own worktree | Pushes, merges, or goes beyond the brief |
| **Test author** | Worker, separate from the implementer | On tickets marked for it: writes and freezes the tests first | Writes implementation |
| **Implementer** | Worker; model chosen by difficulty | Makes the tests pass. On other tickets it also writes the tests, and commits them failing before it writes code | Weakens a committed test (if one looks wrong, it reports it) |
| **Auditor** | A model of another family than the author's: Antigravity Neon for Helium's work and the reverse, or a Claude Opus sub-agent. Never a worker of that wave | Looks for what the tests miss; one verdict per ticket part | Fixes code itself |

The short briefs for each role are in `docs/agents/roles/`.

## Keeping the cost down

- **Few, full tickets.** A ticket holds 4 to 6 simple Modules or one hard subsystem. Split only when the parts share neither code nor context.
- **Only the context the ticket needs.** A brief names the exact files, ADR sections and glossary terms to read. It points to the rule; it doesn't paraphrase it.
- **Frozen scope.** Nothing is added to a ticket once its work starts. Only a wrong result, a missed criterion, a licence problem or a broken build blocks. Other findings go on issue #54.
- **At most three Claude sub-agents at once.** OpenCode sessions don't count.
- **One update to the human per wave**, plus anything that needs them.

## Proof instead of trust

Workers do the bulk of the work. Claude's tokens go to planning, judgement and the final audit. This is safe only because a worker's result is proved by things the worker doesn't control:

| Proof | What it shows |
|---|---|
| Conformance test | Every Module obeys the interface: block sizes, Lanes, reset, stability, no allocation, CPU in its worst setting |
| `prove history` | Tests came first, and which tests changed after the Module was written |
| `prove mutate` | The tests notice small faults planted in the Module. Survivors go back to a worker, to be tested or explained |
| Cross-check | A second worker, which saw no report, matches each "Done when" line to the test case that proves it and names the lines without proof |
| Full tests, sanitizers, Linux CI | It works, also on another system and a slower machine |

The orchestrator and the auditor read these outputs first, and then only the code that they leave in doubt. Anything that a script can check is not a question for the auditor. When an audit finds a kind of mistake that a script could have caught, the script gets a new check.

A worker keeps a hard task whole if it can handle it. Split it when its gate fails twice or when it has independent parts.

## Quality, scaling, cost

The order of priorities is in `AGENTS.md`. Every Module ticket has criteria for all three, in this order, and the auditor judges them in this order:

1. **Sound quality.** Numbers against theory, against a near-ideal render (the same Module at a much higher sample rate) and against the original it was ported from: aliasing, noise, distortion, smooth Parameter changes, and the character that the ticket names. Being cheap never excuses a worse sound.
2. **Scaling.** Measure 1, 4, 16, 64 and 128 Voices and split the cost into a fixed part and a part per added Voice. The CPU budgets of spec #6 apply to the part per added Voice, also on Linux CI. The fixed part is reported, and is a problem only if it is absurd.
3. **Single cost.** For Modules meant to run once per Patch the budget is a guide, not a wall: going over it is fine if measurements show what the sound gains. The orchestrator decides and records it.

Choose the battles: optimise the Modules that are used many times per Voice or in many Voices, and leave the others alone once they sound right.

## Ticket contract

Every ticket (a GitHub issue, see `issue-tracker.md`) must have all of these:

```markdown
## Goal
One sentence: what exists or works when this is done.

## Done when (empirical evidence)
- Concrete, objective checks, e.g. "`ctest -R ks_string` passes", "render of tests/patches/ks.json has f0 = 220 Hz ± 3 cents and T60 = 2.0 s ± 10%", "clap-validator reports 0 failures", "screenshot of the Patch Bay shows 3 Modules and 2 Cables".
- Evidence artifacts (WAV, PNG spectrogram/screenshot, benchmark log) are saved under `evidence/<ticket-number>/` and linked in the closing comment.

## Scope
In / out of scope, the relevant ADRs and CONTEXT.md terms.

## Difficulty: <1–5>   Model: <haiku | sonnet | opus>
## Blocked by: <ticket names/links, or "none">
```

Difficulty sets who does the work:

| Difficulty | Meaning | Worker |
|---|---|---|
| 1–3 | Small or standard, 1–2 subsystems | OpenCode, one session per ticket part |
| 4–5 | Cross-cutting, performance-sensitive or novel | OpenCode, split into chunks with numeric criteria; the orchestrator decides the interfaces between the chunks first |

A merged ticket takes the difficulty of its hardest part, but parts may go to different workers. If an OpenCode worker fails its gate twice, split the part or give it to another OpenCode model; if that fails too, it goes to a Claude Opus sub-agent. The same happens to any work that fails three blind audits (the human's rule, 2026-12-22). Which OpenCode models have proved themselves is recorded in `opencode.md`.

The Engine, Voices, Modal, String and "Plugin hosts the Engine" tickets have a separate test author.

## Evidence toolkit (built in the first wave)

- **Unit tests**: one C++ test framework via CTest.
- **Headless render CLI** (`tools/`): renders a Patch JSON + a note script to WAV, deterministically (fixed seed, fixed sample rate).
- **Audio analysis checks**: fundamental and partial frequencies (cents tolerance), T60/decay, RMS/peak (no clipping), NaN/Inf/denormal scan, silence/DC checks, plus a spectrogram PNG for the auditor.
- **Performance**: a benchmark of CPU time per Voice per second of audio, with budgets stated in tickets where relevant.
- **Plugin conformance**: `clap-validator` must pass for any ticket touching the plugin shell.
- **GUI**: screenshots rendered offscreen from Dear ImGui.

## Phases

1. **Orient.** Read `AGENTS.md`, `CONTEXT.md`, every ADR in `docs/adr/`, the latest file in `docs/handoff/`, and skim `PM_Orchestra_Research_Report.md`.
2. **Research (fog first).** Before cataloguing Modules, run the research tickets (see the handoff). The researcher's recommendations are final unless they contradict an ADR.
3. **Spec.** `/to-spec` writes the v1 spec issue: Module catalog, the Engine, the plugin shell, the UI, and acceptance criteria for "v1 is viable".
4. **Tickets.** `/to-tickets` turns the spec into vertical-slice tickets that follow the ticket contract, with blocking edges. Group them into **waves**: tickets in a wave have no blockers among themselves and run in parallel. **Checkpoint: show the human the ticket breakdown once and get approval before publishing.**
5. **For each wave (at most three tickets):**
   1. **Tests first.** The failing tests are committed before the implementation, by the separate test author where the ticket has one. The orchestrator checks that they fail for the right reason.
   2. **Implementation**, one commit or more per ticket part, with its evidence.
   3. **Gate.** Before any audit, all of these pass: the full test suite, the ticket's check script, one run with `-fsanitize=address,undefined`, Linux CI on the branch (while GitHub can't run it, a full `scripts/agents/pc-check <branch>` on the exact commit counts instead; the human's rule, 2026-12-22), the conformance test, `prove history`, `prove mutate` and the cross-check. The orchestrator reads exit codes and the diff summary, and sends failures straight back to the worker.
   4. **Audit.** One auditor takes the whole wave, merged on `b/wave-<n>`. It reads the gate's results instead of repeating them and checks:
      - that the tests prove each "Done when" line, and that committed tests were not weakened;
      - the diff against the goal, ADRs and CONTEXT.md vocabulary;
      - the evidence, and inputs the tests don't cover;
      - licence headers and `THIRD_PARTY.md` for borrowed code;
      - no comments, self-evident names, and docs that match the change (`AGENTS.md`, "Self-evident repo").

      A ticket that blocks the next wave, such as the Engine, is audited as soon as it is ready.
   5. The verdict is per ticket part. Only a failed part goes back; the rest can merge. The same auditor rechecks the changes once. If that fails too, escalate the worker one tier. After a third failure, a Claude Opus sub-agent takes the work over, without asking: it gets every audit's findings and may redesign the part. If its work fails two audits as well, ask the human.

      Taking work over is no reason for the other workers to stop. Keep OpenCode Go, the free models and Kimi busy with tasks that nothing blocks.
   6. On PASS, merge to `main`, close the issue with the evidence links, and update the spec's progress, `docs/roadmap.md` and the handoff.
   7. **Pause point.** Between waves, report what the wave cost. Stop there if the human's usage limit for the period is reached.
6. **v1 done** when every v1 ticket is closed and the spec's acceptance criteria pass on `main`.

## Two-way and one-way doors

The human's rule (2026-12-15): a two-way door never needs permission; a one-way door always does.

- **Two-way door:** git or a plain edit brings the old state back, and nobody outside the project has seen or relied on it. Examples: code, tests, docs, commits, branches, merging an audited ticket, adding a permission rule for a command that is itself a two-way door. Decide, do it, and report it.
- **One-way door:** it can't be undone, or undoing it breaks something others rely on. Examples:
  - deleting work that exists nowhere else, rewriting pushed history, force-pushing;
  - a release, making the repository public, anything sent or published outside the project;
  - the plugin's ID, and what saved Patches and host automation depend on (Module, Parameter and Choice ids, Parameter ranges and knob curves, the Patch format), from the first release on;
  - the project licence, spending money, weakening a security rule.

When in doubt, it is a one-way door. Before one is taken, in this order:

1. Tests or a rehearsal prove it: a failing test first, or a dry run on a copy for an action.
2. Two blind audits, by fresh Opus sub-agents that did not work on it. Each gets the goal, the ADRs and the change itself, but not the author's report, the orchestrator's opinion or the other auditor's verdict. Both must PASS.
3. The human gets the proposal, both verdicts and what can't be undone, and says yes to that one action. A yes never carries over to the next one.

## Standing rules

- Stop and ask the human only for: a one-way door, ticket-breakdown approval, an ADR conflict, or 2 failed audits of work that an Opus sub-agent took over after 3 failed audits.
- New hard-to-reverse decisions are one-way doors and get an ADR (`docs/adr/`, see the domain-modeling skill). New terms go in `CONTEXT.md`.
- Borrowed code keeps its original header; every source is listed in `THIRD_PARTY.md` (project licence: GPL-3.0-or-later, ADR-0003).

## Storage

The Mac has little room. Every agent keeps to this (the human, 2026-12-26):

- A work folder comes without the evidence, 46 MB instead of 400: `git worktree add --no-checkout`, then `git sparse-checkout set --no-cone '/*' '!/evidence/'`, then `git checkout`.
- At most two build folders on the Mac, about 1.6 GB each. Other full builds run on the Linux PC with `scripts/agents/pc-check`.
- All builds share the downloaded sources: `-DFETCHCONTENT_BASE_DIR=<repository>/.scratch/fetched-sources`. No build may point into another work folder.
- A work folder and its build go as soon as the branch is joined and pushed. Renders, pictures and logs in temporary folders go when their question is answered.
