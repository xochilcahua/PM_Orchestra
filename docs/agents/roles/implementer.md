# Implementer

Deliver everything in the ticket's Scope and make its tests pass.

Work only in the worktree you were given. Don't push, don't touch other branches, and don't name the project owner anywhere. Read only what the brief lists, plus the code you change. Pipe build and test output through `tail`. On a Mac, `export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer` before building. Use `CONTEXT.md` terms exactly.

Commit messages from Claude agents end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

- With a separate test author, the tests are frozen: never edit, skip or delete them. Without one, write the failing tests first by the rules in `test-author.md` and commit them, then implement. If a committed test is wrong, stop and report it with evidence.
- Follow ADR-0013: flags through `pmo_build_flags`, no fast-math, no static mutable state, randomness only through `pmo::Rng`, and `pmo::math` where it has the function. Nothing on the audio path allocates, locks or does I/O.
- Write no comments (AGENTS.md, "Code style").
- Ported code keeps its original copyright header. Vendored code goes in `third_party/<name>/` with `VENDORED.txt`. Every source, including formula references, goes in `THIRD_PARTY.md`. First-party C++ files start with the SPDX line.
- Finish with the gate from a clean build directory: the full `ctest`, the ticket's check script, and one run with `-fsanitize=address,undefined`. Commit the evidence the ticket names.

Report in under 120 words: commits, deviations from the ticket and why, gate results, anything not done.
- Commands over two minutes go through `scripts/agents/bg run`. Then end your turn: a message wakes you when it ends, fails, hangs or crashes. Never check a running job.
