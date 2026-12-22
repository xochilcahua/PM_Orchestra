# Proof script

`python3 scripts/agents/prove history <base> <branch> [--allow <glob>]...` reads only git.
It reports these facts, and exits non-zero when any line says `FAIL`. An unexpected error prints a traceback to stderr and exits 2.

- `COMMITS PASS|FAIL <Module>`: the Module test was added before the first commit adding `modules/<Module>/`; merge commits count only changes differing from every parent, and order is checked along the ancestry of the branch where the Module was made.
- `FROZEN <commit> <file> assertions +A -R [numbers old -> new] [AFTER-IMPL]`: a test change after its first add; `AFTER-IMPL` means after the Module implementation commit.
- `SUSPICIOUS FAIL <commit> <file>...`: added `skip`, `may_fail`, `should_fail`, `expected_failures`, `WARN(`, `#if 0`, an early `return`, or a lowered assertion count.
- `COMMENTS FAIL <commit> <file>:<line> ...`: an added first-party comment, excluding SPDX, licence headers, ported-code attribution, shebangs and compiler directives. A marker inside a string or raw string is not a comment.
- `SCOPE FAIL <path>`: a changed file matching none of the `--allow` globs.
- `THIRD-PARTY FAIL ...`: duplicate repository URLs, a non-https URL, or a pinned cell without a 40-character hex commit in `THIRD_PARTY.md` at `<branch>`. An existing base row with a non-empty pinned tag/version and no commit prints `THIRD-PARTY NOTE` instead.

The output ends with one `CHECK <name> <PASS|FAIL|NOTE> <count>` line per check: `COMMITS`, `FROZEN`, `SUSPICIOUS`, `COMMENTS`, `SCOPE`, `THIRD-PARTY`.

`python3 scripts/agents/prove mutate <branch> <module>... [--count 40] [--jobs 4] [--seed 1]`
builds in a reusable git worktree and build folder per job under `build/prove/`, never touching this checkout.
It first builds and runs `module.<name>`, and stops with `FAILED baseline` if that fails.
Each seeded fault changes one token in `modules/<name>/*.h` or `*.cpp`: operators, numeric constants (1%, 10%, 0),
condition negation, assignment statements, or `std::min` to `std::max`. It never edits strings, includes, names, SPDX lines,
licence headers or Parameter descriptions. Invalid builds are replaced; identical object files count as equivalent.

CPU timing test cases are excluded with the doctest filter and named on `EXCLUDED <module> <test case>` lines.
Faults run with a timeout of five times the filtered baseline run time. Each Module prints one line:
`MUTATE <name> killed K of N (P %)`, then each survivor as `file:line old -> new`.
The full baseline, attempts, compile output and test output are in `build/prove/<name>.log`.

`python3 scripts/agents/prove selftest` runs `scripts/agents/test_prove.py`.
