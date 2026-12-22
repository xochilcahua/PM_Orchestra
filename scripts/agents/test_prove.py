#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
import os
import re
import shutil
import subprocess
import sys
import tempfile
import textwrap
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PROVE = Path(__file__).resolve().parent / "prove"
SCRATCH = ROOT / "build" / "prove-selftest"

VALID_THIRD_PARTY = textwrap.dedent("""\
    | Name | Licence | URL | Pinned commit | Use |
    |---|---|---|---|---|
    | dep | MIT | https://github.com/example/dep | `0123456789abcdef0123456789abcdef01234567` | Used |
""")

CLEAN_TEST = textwrap.dedent("""\
    // SPDX-License-Identifier: GPL-3.0-or-later
    #include <doctest/doctest.h>
    TEST_CASE("foo: value is one") {
      CHECK(foo_value() == 1);
    }
""")

CLEAN_HEADER = textwrap.dedent("""\
    // SPDX-License-Identifier: GPL-3.0-or-later
    #pragma once
    inline int foo_value() { return 1; }
""")


def git(repo, *args, check=True):
    p = subprocess.run(["git", *args], cwd=str(repo), capture_output=True, text=True)
    if check and p.returncode != 0:
        raise RuntimeError(f"git {' '.join(args)}: {p.stderr}")
    return p.stdout.strip()


def init_repo(prefix):
    SCRATCH.mkdir(parents=True, exist_ok=True)
    repo = Path(tempfile.mkdtemp(prefix=prefix + "-", dir=str(SCRATCH)))
    git(repo, "init", "-q", "-b", "main")
    git(repo, "config", "user.email", "selftest@example.invalid")
    git(repo, "config", "user.name", "Selftest")
    return repo


def write_files(repo, files):
    for name, content in files.items():
        path = repo / name
        if content is None:
            if path.exists():
                path.unlink()
            continue
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content, encoding="utf-8")


def commit(repo, message, files):
    write_files(repo, files)
    git(repo, "add", "-A")
    git(repo, "commit", "-q", "-m", message)
    return git(repo, "rev-parse", "HEAD")


def make_history_repo(prefix="hist"):
    repo = init_repo(prefix)
    commit(repo, "base", {"THIRD_PARTY.md": VALID_THIRD_PARTY, ".gitignore": "build/\n"})
    git(repo, "checkout", "-q", "-b", "branch")
    return repo


def clean_branch(repo):
    c1 = commit(repo, "tests for foo", {"tests/modules/test_foo.cpp": CLEAN_TEST})
    c2 = commit(repo, "foo module", {
        "modules/foo/foo.h": CLEAN_HEADER,
        "modules/foo/foo.cpp": "// SPDX-License-Identifier: GPL-3.0-or-later\n#include \"foo.h\"\n",
    })
    return c1, c2


def prove(repo, *args):
    return subprocess.run([sys.executable, str(PROVE), *args], cwd=str(repo), capture_output=True, text=True)


class HistoryTests(unittest.TestCase):
    def test_commits_clean_and_violation(self):
        repo = make_history_repo("commits")
        clean_branch(repo)
        r = prove(repo, "history", "main", "branch")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("COMMITS PASS foo", r.stdout)
        repo2 = make_history_repo("commits-bad")
        commit(repo2, "foo module", {
            "modules/foo/foo.h": CLEAN_HEADER,
            "modules/foo/foo.cpp": "// SPDX-License-Identifier: GPL-3.0-or-later\n",
        })
        commit(repo2, "tests for foo", {"tests/modules/test_foo.cpp": CLEAN_TEST})
        r2 = prove(repo2, "history", "main", "branch")
        self.assertNotEqual(r2.returncode, 0)
        self.assertIn("COMMITS FAIL foo", r2.stdout)

    def test_frozen_changes_and_after_impl(self):
        repo = make_history_repo("frozen")
        clean_branch(repo)
        changed = CLEAN_TEST.replace("CHECK(foo_value() == 1);", "CHECK(foo_value() <= 0.1);")
        sha = commit(repo, "weaken test", {"tests/modules/test_foo.cpp": changed})
        r = prove(repo, "history", "main", "branch")
        line = [l for l in r.stdout.splitlines() if l.startswith("FROZEN ") and "test_foo.cpp" in l]
        self.assertEqual(len(line), 1, r.stdout)
        self.assertIn(sha[:12], line[0])
        self.assertIn("assertions +1 -1", line[0])
        self.assertIn("1 -> 0.1", line[0])
        self.assertIn("AFTER-IMPL", line[0])

    def test_frozen_before_impl_not_marked(self):
        repo = make_history_repo("frozen-before")
        commit(repo, "tests for foo", {"tests/modules/test_foo.cpp": CLEAN_TEST})
        changed = CLEAN_TEST.replace("CHECK(foo_value() == 1);", "CHECK(foo_value() == 2);")
        commit(repo, "adjust test before impl", {"tests/modules/test_foo.cpp": changed})
        commit(repo, "foo module", {
            "modules/foo/foo.h": CLEAN_HEADER,
            "modules/foo/foo.cpp": "// SPDX-License-Identifier: GPL-3.0-or-later\n",
        })
        r = prove(repo, "history", "main", "branch")
        line = [l for l in r.stdout.splitlines() if l.startswith("FROZEN ") and "test_foo.cpp" in l]
        self.assertEqual(len(line), 1, r.stdout)
        self.assertNotIn("AFTER-IMPL", line[0])
        self.assertIn("1 -> 2", line[0])

    def test_suspicious_tokens_return_and_lowered(self):
        repo = make_history_repo("suspicious")
        clean_branch(repo)
        bad = textwrap.dedent("""\
            // SPDX-License-Identifier: GPL-3.0-or-later
            #include <doctest/doctest.h>
            TEST_CASE("foo: value is one") {
              return;
              skip();
              may_fail = true;
              should_fail = true;
              expected_failures = 1;
              WARN("x");
            #if 0
              CHECK(foo_value() == 1);
            #endif
              CHECK(foo_value() == 1);
            }
        """)
        commit(repo, "suspicious additions", {"tests/modules/test_foo.cpp": bad})
        r = prove(repo, "history", "main", "branch")
        self.assertNotEqual(r.returncode, 0)
        for token in ("skip", "may_fail", "should_fail", "expected_failures", "WARN(", "#if 0", "return before first assertion"):
            self.assertIn(token, r.stdout)
        repo2 = make_history_repo("lowered")
        clean_branch(repo2)
        lowered = CLEAN_TEST.replace("  CHECK(foo_value() == 1);\n", "")
        commit(repo2, "remove assertion", {"tests/modules/test_foo.cpp": lowered})
        r2 = prove(repo2, "history", "main", "branch")
        self.assertNotEqual(r2.returncode, 0)
        self.assertIn("assertions lowered 1 -> 0", r2.stdout)

    def test_suspicious_clean(self):
        repo = make_history_repo("suspicious-clean")
        clean_branch(repo)
        r = prove(repo, "history", "main", "branch")
        self.assertIn("SUSPICIOUS PASS none", r.stdout)

    def test_comments_violations_and_exemptions(self):
        repo = make_history_repo("comments")
        files = {
            "core/a.h": "// SPDX-License-Identifier: GPL-3.0-or-later\n// bad comment\nint a = 1;\n",
            "CMakeLists.txt": "# bad cmake\nset(X 1)\n",
            "scripts/x.sh": "#!/bin/sh\n# bad shell\necho ok\n",
            "scripts/y.py": "#!/usr/bin/env python3\n# bad python\nprint(1)\n",
        }
        commit(repo, "bad comments", files)
        r = prove(repo, "history", "main", "branch")
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("COMMENTS FAIL", r.stdout)
        for name in ("core/a.h", "CMakeLists.txt", "scripts/x.sh", "scripts/y.py"):
            self.assertIn(name, r.stdout)
        repo2 = make_history_repo("comments-clean")
        clean = textwrap.dedent("""\
            // SPDX-License-Identifier: GPL-3.0-or-later
            // Ported from foo at 0123456789abcdef0123456789abcdef01234567
            /* Copyright 2020 Someone
             *
             * This program is free software under the GNU General Public License.
             */
            #pragma once
            inline const char* s = "// not a comment";
            inline const char* raw = R"(// not a comment /* not a comment */)";
        """)
        files2 = {
            "core/clean.cpp": clean,
            "CMakeLists.txt": "set(X \"# not a comment\")\n",
            "scripts/x.sh": "#!/bin/sh\necho \"# not a comment\"\n",
            "scripts/y.py": "#!/usr/bin/env python3\nprint(\"# not a comment\")\n",
        }
        commit(repo2, "clean comments", files2)
        r2 = prove(repo2, "history", "main", "branch")
        self.assertIn("COMMENTS PASS none", r2.stdout, r2.stdout)

    def test_scope(self):
        repo = make_history_repo("scope")
        clean_branch(repo)
        commit(repo, "outside scope", {"docs/note.md": "hello\n"})
        r = prove(repo, "history", "main", "branch", "--allow", "modules/foo/**", "--allow", "tests/**")
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("SCOPE FAIL docs/note.md", r.stdout)
        self.assertNotIn("SCOPE FAIL modules/foo/foo.h", r.stdout)
        repo2 = make_history_repo("scope-clean")
        clean_branch(repo2)
        r2 = prove(repo2, "history", "main", "branch", "--allow", "modules/foo/**", "--allow", "tests/**")
        self.assertEqual(r2.returncode, 0, r2.stdout + r2.stderr)
        self.assertIn("SCOPE PASS", r2.stdout)

    def test_third_party(self):
        cases = {
            "duplicate": (
                VALID_THIRD_PARTY + "| dep2 | MIT | https://github.com/example/dep | `0123456789abcdef0123456789abcdef01234567` | More |\n",
                "duplicate repository",
            ),
            "http": (
                "| Name | Licence | URL | Pinned commit | Use |\n|---|---|---|---|---|\n"
                "| dep | MIT | http://github.com/example/dep | `0123456789abcdef0123456789abcdef01234567` | Used |\n",
                "URL is not https",
            ),
            "short": (
                "| Name | Licence | URL | Pinned commit | Use |\n|---|---|---|---|---|\n"
                "| dep | MIT | https://github.com/example/dep | `abcdef123` | Used |\n",
                "commit is not 40 hex characters",
            ),
        }
        for label, (content, expected) in cases.items():
            with self.subTest(label=label):
                repo = make_history_repo("tp-" + label)
                commit(repo, "third party", {"THIRD_PARTY.md": content})
                r = prove(repo, "history", "main", "branch")
                self.assertNotEqual(r.returncode, 0)
                self.assertIn(expected, r.stdout)
        repo = make_history_repo("tp-clean")
        commit(repo, "third party clean", {"README.md": "ok\n"})
        r = prove(repo, "history", "main", "branch")
        self.assertIn("THIRD-PARTY PASS 1 rows", r.stdout)

    def test_third_party_pinned_version_note_only_from_base(self):
        repo = init_repo("tp-note")
        table = (
            "| Name | Licence | URL | Pinned commit | Use |\n|---|---|---|---|---|\n"
            "| dep | MIT | https://github.com/example/dep | v1.2.3 | Used |\n"
        )
        commit(repo, "base", {"THIRD_PARTY.md": table, ".gitignore": "build/\n"})
        git(repo, "checkout", "-q", "-b", "branch")
        commit(repo, "unrelated", {"README.md": "ok\n"})
        r = prove(repo, "history", "main", "branch")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("THIRD-PARTY NOTE dep pinned without commit: v1.2.3", r.stdout)
        self.assertIn("CHECK THIRD-PARTY NOTE 1", r.stdout)
        repo2 = init_repo("tp-note-new")
        commit(repo2, "base", {"THIRD_PARTY.md": VALID_THIRD_PARTY, ".gitignore": "build/\n"})
        git(repo2, "checkout", "-q", "-b", "branch")
        new_table = (
            "| Name | Licence | URL | Pinned commit | Use |\n|---|---|---|---|---|\n"
            "| dep | MIT | https://github.com/example/dep | `0123456789abcdef0123456789abcdef01234567` | Used |\n"
            "| dep2 | MIT | https://github.com/example/dep2 | v1.2.3 | New |\n"
        )
        commit(repo2, "new version row", {"THIRD_PARTY.md": new_table})
        r2 = prove(repo2, "history", "main", "branch")
        self.assertNotEqual(r2.returncode, 0)
        self.assertIn("THIRD-PARTY FAIL dep2 commit is not 40 hex characters", r2.stdout)

    def test_raw_string_and_traceback_exit_code(self):
        repo = make_history_repo("raw-string")
        commit(repo, "raw string", {
            "core/raw.cpp": "// SPDX-License-Identifier: GPL-3.0-or-later\nconst char* s = R\"(// not a comment /* not */)\";\n",
        })
        r = prove(repo, "history", "main", "branch")
        self.assertIn("COMMENTS PASS none", r.stdout)
        self.assertIn("CHECK COMMENTS PASS 0", r.stdout)
        r2 = prove(repo, "history", "missing-base-ref", "branch")
        self.assertEqual(r2.returncode, 2)
        self.assertIn("Traceback (most recent call last)", r2.stderr)

    def test_merge_side_branch_order(self):
        repo = init_repo("merge-side")
        commit(repo, "base", {"THIRD_PARTY.md": VALID_THIRD_PARTY, ".gitignore": "build/\n"})
        git(repo, "checkout", "-q", "-b", "topic")
        commit(repo, "tests for foo", {"tests/modules/test_foo.cpp": CLEAN_TEST})
        commit(repo, "foo module", {
            "modules/foo/foo.h": CLEAN_HEADER,
            "modules/foo/foo.cpp": "// SPDX-License-Identifier: GPL-3.0-or-later\n",
        })
        changed = CLEAN_TEST.replace("CHECK(foo_value() == 1);", "CHECK(foo_value() == 2);")
        commit(repo, "adjust test after impl", {"tests/modules/test_foo.cpp": changed})
        git(repo, "checkout", "-q", "main")
        git(repo, "checkout", "-q", "-b", "feature")
        commit(repo, "feature side", {"README.md": "feature\n"})
        git(repo, "merge", "-q", "--no-ff", "topic", "-m", "Join topic")
        r = prove(repo, "history", "main", "feature")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("COMMITS PASS foo", r.stdout)
        frozen = [l for l in r.stdout.splitlines() if l.startswith("FROZEN ") and "test_foo.cpp" in l]
        self.assertEqual(len(frozen), 1, r.stdout)
        self.assertIn("AFTER-IMPL", frozen[0])
        self.assertIn("CHECK COMMITS PASS 1", r.stdout)

        repo2 = init_repo("merge-side-bad")
        commit(repo2, "base", {"THIRD_PARTY.md": VALID_THIRD_PARTY, ".gitignore": "build/\n"})
        git(repo2, "checkout", "-q", "-b", "topic")
        commit(repo2, "foo module", {
            "modules/foo/foo.h": CLEAN_HEADER,
            "modules/foo/foo.cpp": "// SPDX-License-Identifier: GPL-3.0-or-later\n",
        })
        commit(repo2, "tests for foo", {"tests/modules/test_foo.cpp": CLEAN_TEST})
        git(repo2, "checkout", "-q", "main")
        git(repo2, "checkout", "-q", "-b", "feature")
        commit(repo2, "feature side", {"README.md": "feature\n"})
        git(repo2, "merge", "-q", "--no-ff", "topic", "-m", "Join topic")
        r2 = prove(repo2, "history", "main", "feature")
        self.assertNotEqual(r2.returncode, 0)
        self.assertIn("COMMITS FAIL foo", r2.stdout)
        self.assertIn("CHECK COMMITS FAIL 1", r2.stdout)

    def test_merge_commit_only_change(self):
        repo = init_repo("merge-only")
        commit(repo, "base", {"THIRD_PARTY.md": VALID_THIRD_PARTY, ".gitignore": "build/\n"})
        git(repo, "checkout", "-q", "-b", "topic")
        commit(repo, "topic change", {"README.md": "topic\n"})
        git(repo, "checkout", "-q", "main")
        git(repo, "checkout", "-q", "-b", "feature")
        commit(repo, "feature change", {"docs.txt": "feature\n"})
        subprocess.run(["git", "merge", "-q", "--no-ff", "--no-commit", "topic"], cwd=str(repo), check=True, capture_output=True)
        commit(repo, "merge resolution", {"core/merged.cpp": "// SPDX-License-Identifier: GPL-3.0-or-later\n// bad merged comment\nint x = 1;\n"})
        r = prove(repo, "history", "main", "feature")
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("COMMENTS FAIL", r.stdout)
        self.assertIn("core/merged.cpp:2", r.stdout)
        self.assertIn("CHECK COMMENTS FAIL 1", r.stdout)


class MutateTests(unittest.TestCase):
    def make_tiny(self, prefix, failing=False):
        repo = init_repo(prefix)
        cmake = textwrap.dedent("""\
            cmake_minimum_required(VERSION 3.28)
            project(tiny LANGUAGES CXX)
            set(CMAKE_CXX_STANDARD 20)
            enable_testing()
            add_executable(test_module_toy tests/modules/test_toy.cpp)
            target_include_directories(test_module_toy PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/modules)
            add_test(NAME module.toy COMMAND test_module_toy)
        """)
        header = textwrap.dedent("""\
            // SPDX-License-Identifier: GPL-3.0-or-later
            #pragma once

            inline double tested_fn(double x) {
              if (x > 100.0) return x * 2.0;
              return x + 1.0;
            }

            inline double untested_fn(double x) {
              if (x < 5.0) return x / 3.0;
              return x * 7.0 + 2.0;
            }
        """)
        cpp = "// SPDX-License-Identifier: GPL-3.0-or-later\n#include \"toy.h\"\n"
        if failing:
            test = textwrap.dedent("""\
                #include <cmath>
                #include "toy/toy.h"
                int main() {
                  if (std::fabs(tested_fn(1.0) - 99.0) > 1e-12) return 1;
                  return 0;
                }
            """)
        else:
            test = textwrap.dedent("""\
                #include <cmath>
                #include "toy/toy.h"
                double (*volatile keep_untested)(double) = &untested_fn;
                int main() {
                  (void)keep_untested;
                  for (int i = -20; i <= 250; ++i) {
                    double x = double(i);
                    double expected = x > 100.0 ? x * 2.0 : x + 1.0;
                    if (std::fabs(tested_fn(x) - expected) > 1e-12) return 1;
                  }
                  if (std::fabs(tested_fn(100.5) - 201.0) > 1e-12) return 1;
                  return 0;
                }
            """)
        files = {
            ".gitignore": "build/\n",
            "CMakeLists.txt": cmake,
            "modules/toy/toy.h": header,
            "modules/toy/toy.cpp": cpp,
            "tests/modules/test_toy.cpp": test,
        }
        commit(repo, "tiny project", files)
        return repo

    def test_killed_and_surviving(self):
        repo = self.make_tiny("mutate")
        before = (repo / "modules" / "toy" / "toy.h").read_text(encoding="utf-8")
        r = prove(repo, "mutate", "main", "toy", "--count", "40", "--jobs", "2", "--seed", "1")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        m = re.search(r"^MUTATE toy killed (\d+) of (\d+) \(([\d.]+) %\)$", r.stdout, re.M)
        self.assertIsNotNone(m, r.stdout)
        killed = int(m.group(1))
        total = int(m.group(2))
        self.assertGreater(killed, 0)
        self.assertGreater(total, killed)
        survivor_lines = []
        for line in r.stdout.splitlines():
            sm = re.match(r"^modules/toy/toy\.h:(\d+) (.*)$", line)
            if sm:
                survivor_lines.append((int(sm.group(1)), line))
        self.assertTrue(survivor_lines, r.stdout)
        for lineno, line in survivor_lines:
            self.assertIn(lineno, (10, 11), line)
        self.assertEqual((repo / "modules" / "toy" / "toy.h").read_text(encoding="utf-8"), before)
        self.assertEqual(git(repo, "status", "--porcelain"), "")
        prove_dir = repo / "build" / "prove"
        self.assertTrue((prove_dir / "toy.log").exists())
        self.assertTrue((prove_dir / "worktree-0").exists())
        self.assertTrue((prove_dir / "worktree-1").exists())
        log_text = (prove_dir / "toy.log").read_text(encoding="utf-8")
        for line in log_text.splitlines():
            if line.startswith("ATTEMPT modules/toy/toy.h:") and "SURVIVED" in line:
                self.assertTrue(":10 " in line or ":11 " in line, line)
            if line.startswith("ATTEMPT modules/toy/toy.h:5 ") or line.startswith("ATTEMPT modules/toy/toy.h:6 "):
                self.assertIn("KILLED", line)
        r2 = prove(repo, "mutate", "main", "toy", "--count", "4", "--jobs", "1", "--seed", "1")
        self.assertEqual(r2.returncode, 0, r2.stdout + r2.stderr)
        self.assertRegex(r2.stdout, r"(?m)^MUTATE toy killed \d+ of \d+ \([\d.]+ %\)$")

    def test_baseline_failure_stops(self):
        repo = self.make_tiny("mutate-fail", failing=True)
        r = prove(repo, "mutate", "main", "toy", "--count", "4", "--jobs", "1", "--seed", "1")
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("FAILED baseline", r.stdout)
        self.assertNotRegex(r.stdout, r"MUTATE toy killed")


if __name__ == "__main__":
    unittest.main(verbosity=2)
