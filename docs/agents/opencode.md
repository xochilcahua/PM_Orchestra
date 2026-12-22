# OpenCode workers

`scripts/agents/oc-task` hands a brief to an OpenCode session and reads the result back. It needs no MCP server or OpenCode config.

```bash
scripts/agents/oc-task models
scripts/agents/oc-task start <name> <provider/model>@<thinking level> <worktree> <brief.md>
scripts/agents/oc-task wait <name>      # run in the background; returns when the session succeeds
scripts/agents/oc-task list
scripts/agents/oc-task report <name>
scripts/agents/oc-task say <name> <message>
```

## Who does what

- The orchestrator writes the brief, starts the session and then leaves it alone. It runs `oc-task wait` in the background, which costs no tokens, and doesn't poll.
- The human watches the sessions in the OpenCode app. They are titled `PMO <name>`. The human answers permission requests, and restarts a session that hit a limit.
- The permission rules in `oc-task` follow the door rule in `workflow.md`: known commands that can be undone are allowed, and everything else asks the human. The list can't judge a command it doesn't know, so add harmless ones as they turn up. In each brief, say that scratch files stay in `build/`, because deleting files asks, and that regenerated evidence is undone with exactly `git checkout -- evidence/`.
- The orchestrator then checks the diff and runs the gate itself. A worker's report is not proof.

## Briefs

OpenCode models get smaller, more explicit tasks than Claude agents: one worktree, the files to read, the files they may change, the commands that prove the result, the commit message, and a word limit for the report. Point to a finished file as the pattern to copy. To use cheap models on a large ticket, let one worker set the pattern, then give each independent part to its own session and worktree. The orchestrator makes the design decisions in the brief, and nothing skips the gate or the audit. Two workers never share a worktree.

## Safety

- The model's provider sees the code in the worktree. That is fine for this project, which will be open source, but never put secrets there. Ask before using this setup on a private project.
- The script denies everything except file tools and a list of build, test and local git commands. Other commands ask the human. `git push`, `gh` and `sudo` are refused, and so are all connectors.
- These rules prevent accidents. They are not a sandbox, because a worker can build and run its own code.

## Models

The default is `opencode-go/deepseek-v4.1-flash@high` (DeepSeek V4.1 Flash 1214, in the human's OpenCode Go plan). Use neither the `-fast` version nor any other paid model: the script refuses them. `high` is the level for all work; the top level can do worse than the one below it.

The Go plan has a limit too, so don't waste it:

| Work | Model |
|---|---|
| Modules, tests, fixes, cross-checks | `opencode-go/deepseek-v4.1-flash@high` |
| Small, clear edits: documents, lists, renames | `opencode/deepseek-v4.1-flash-free@high`, or a free OpenRouter model. Their limits are small, so go back to the default when one stops |
| One hard task per day that nothing waits for | `nvidia/moonshotai/kimi-k3.1-pro@high`, started in the evening to run overnight. Good but slow |

Continue the session that already knows the code instead of starting a new one. Run a check by script instead of by model where possible. `oc-task cost` shows what the sessions have used at the plan's prices; report it with each wave. An overnight brief must avoid every command that asks for permission, because nobody is there to answer.

If DeepSeek is unavailable or fails a task twice, use a free model: first `opencode/muse-ember-1.1-free`, then `nvidia/moonshotai/kimi-k3.1-pro`, `nvidia/nvidia/nemotron-3-ultra-550b-a55b` or `openrouter/z-ai/glm-5.3:free`. The last three are often saturated, and a session may stop until someone says "continue". Name those sessions in the report so that the human can restart them.

When one route to a model is saturated, try another: OpenRouter also has Muse Ember and Nemotron 3 Ultra for free.

| Model | Did | Result |
|---|---|---|
| Muse Ember 1.1, high | 14 Modules of wave 4, eight sessions | Fast and complete; often corrected its own tests afterwards, which `prove history` now shows |
| Muse Ember 1.1, high | Lane reset and stereo copies (#9, #12) | Good: correct, minimal, fast; one silent no-op found in review |
| Kimi K3.1 Pro, high | Module interface tests (#9, round 2) | Good: complete, strict, and proved that its tests can fail |
| Nemotron 3 Ultra, high | DSP kit Lane reset tests (#12, round 2) | Good coverage, wordy code; slow |
| GLM | SPDX lines in 23 test files | Clean, after Nemotron 3 Ultra hit a rate limit partway |
| Mistral Large 4 | Probe | Retired by the provider on 2026-12-15 |

## Long jobs inside a worker

A worker that ends its turn stops its session, so it must never leave a build, test run or mutation run going in the background and stop. For anything longer than a couple of minutes it uses `scripts/agents/bg`:

```
scripts/agents/bg run <label> -- <command>   # detached; the log goes to build/bg/<label>.log
scripts/agents/bg status [label]
scripts/agents/bg log <label> [lines]
```

The job runs detached from the session. When it ends, `bg` finds the worker's session from the working directory (as `oc-task start` registered it) and posts a message with the label, exit code, duration and the last 30 log lines, which continues the session. So the worker can end its turn while it waits and costs no tokens, the same way the orchestrator waits on `oc-task wait`. Short commands still run in the foreground.

## When free DeepSeek runs out of quota

`oc-task go <name> [message]` moves the same session from `opencode/deepseek-v4.1-flash-free` to `opencode-go/deepseek-v4.1-flash` at the same thinking level and sends "Continue" (or the message). The session keeps its context, so nothing is re-read or redone. It refuses every other model: Kimi and other sessions are never switched this way.


## Checking on x86 Linux

`scripts/agents/pc-check <branch> [ctest -R regex]` sends a committed branch to the Linux PC (AMD Ryzen, GCC 14) over Tailscale SSH, builds it in Release with ccache and runs the tests on 6 threads. It prints the failures, every BENCH line and `pc-check: success|failure <sha> build Ns test Ns`. Runs queue one at a time. Use it through `scripts/agents/bg run` for anything that touches CPU limits: Mac numbers don't predict x86. GitHub's runner is slower than the PC, so aim for about half of a CPU limit there. `oc-task perms <name...>` applies the current worker permissions to sessions that already exist.
