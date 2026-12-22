# Handoff 2026-12-18 (orchestrator)

## Merged to main today (all audited, Linux CI and Mac green)
- Voices speed-up (Voice Guard fixes, NaN no longer zeroes other Voices) and faster CI (ccache, cached deps, parallel ctest; about 13 min).
- Wave 6: #48 Part 1 (plugin hosts the Engine) and #34 Part 2. #48 and #34 closed.
- #57 Structural Choices (re-prepare with 5 ms crossfade). Closed.
- #56 Part 1 `pmo-mcp` (headless MCP server, stdio). Part 2 open.
- #50 Parts 1-3 (plugin window, Mode Table editor, factory Wavetables and picker). Closed.
- Wavetable x86 CPU work (AVX2 with runtime dispatch; CI: Unison 7 Warp 0.96 %, scaling 0.19).

## In flight (branches in `.worktrees/`, OpenCode sessions tracked in a local task list outside the repository)
| Branch | Worker | State | Next step |
|---|---|---|---|
| t/37-live | Go DeepSeek `37-live` | #37 Part 2 done; audit FAIL, fixes made (acb8aa4); Opus re-audit running, verdict posted as a comment on #37 | If PASS: merge main into it, Linux CI, merge, then #37 Part 3 (MPE). If FAIL: send findings to `37-live`. |
| t/35-string | Kimi `35-string` | Part 1 audit FAIL (Open-end T60 halved) being fixed with Part 4 | Re-audit Open T60 fix, merge Part 1, audit Part 4. Part 2 is unblocked (#57 merged). Part 3 (Bow) after. |
| t/56-live | free DeepSeek `56-live` | #56 Part 2 (MCP on the live standalone, criteria in a #56 comment) | Blind audit, CI, merge. |
| t/54-later | Go DeepSeek `54-later` | Non-blocking findings from #54, excluding core/src/engine and shell/plugin.cpp | Audit, CI, merge. |

Workers write final reports to a local reports folder outside the repository.

## Tools added today
- `scripts/agents/pc-check <branch> [ctest regex]`: builds and tests a committed branch on the Linux PC (`ssh linux-pc`, Rocky 9, Ryzen 5500X3D); workers may run it through `scripts/agents/bg`.
- `scripts/agents/bg` wakes the running session when several share a folder.
- `oc-task perms` and `oc-task go` (free DeepSeek out of quota only).

## Open follow-ups
- Running ctest rewrites tracked `evidence/11/three-boxes.png`; make the test write to the build dir.
- Delay's reset-timing check is unguarded under sanitizers (#54).
- `oc-task list` fails on sessions OpenCode has deleted; prune the local session task list.
- Remove each worktree right after its merge (disk space).
- #52 (Windows build, gallery, v1 acceptance) after the above.
