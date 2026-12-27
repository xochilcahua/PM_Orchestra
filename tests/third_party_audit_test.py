#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path


def make_copy(root: Path, destination: Path) -> None:
    for name in ("LICENSE", "THIRD_PARTY.md", "CMakeLists.txt"):
        shutil.copy2(root / name, destination / name)
    for name in ("core", "modules", "shell", "tools", "tests", "scripts", "design"):
        shutil.copytree(root / name, destination / name)
    third = destination / "third_party"
    third.mkdir()
    for source in sorted((root / "third_party").iterdir()):
        if not source.is_dir():
            continue
        target = third / source.name
        target.mkdir()
        vendored = source / "VENDORED.txt"
        if vendored.is_file():
            shutil.copy2(vendored, target / "VENDORED.txt")
        for child in source.iterdir():
            if child.is_file() and (
                child.name.startswith(("LICENSE", "COPYING")) or child.name == "AUTHORS"
            ):
                shutil.copy2(child, target / child.name)
            elif child.is_dir() and child.name in {"LICENSES", "include"}:
                shutil.copytree(child, target / child.name)
            elif child.is_file() and child.name in {"stb_image.h", "stb_image_write.h"}:
                shutil.copy2(child, target / child.name)


def run_audit(root: Path, audited: Path) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [sys.executable, str(root / "scripts" / "third-party-audit"), "--root", str(audited)],
        text=True,
        capture_output=True,
    )


def expect_failure(root: Path, copy: Path, label: str, mutate, needles) -> bool:
    if isinstance(needles, str):
        needles = [needles]
    work = copy.parent / label
    if work.exists():
        shutil.rmtree(work)
    shutil.copytree(copy, work, symlinks=True)
    mutate(work)
    result = run_audit(root, work)
    if result.returncode != 1:
        print(f"{label}: audit did not fail")
        print(result.stdout)
        print(result.stderr)
        return False
    problems = [line for line in result.stdout.splitlines() if line.startswith("problem:")]
    for needle in needles:
        if not any(needle in line for line in problems):
            print(f"{label}: failure does not mention {needle!r}")
            print(result.stdout)
            return False
    return True


def edit(path: Path, old: str, new: str, count: int = 1) -> None:
    text = path.read_text()
    if old not in text:
        raise RuntimeError(f"{path}: missing text {old!r}")
    path.write_text(text.replace(old, new, count))


def remove_row(path: Path, prefix: str) -> None:
    lines = path.read_text().splitlines()
    kept = [line for line in lines if not line.startswith(prefix)]
    if len(kept) == len(lines):
        raise RuntimeError(f"{path}: missing row {prefix!r}")
    path.write_text("\n".join(kept) + "\n")


def append_text(path: Path, text: str) -> None:
    path.write_text(path.read_text() + text)


def main() -> int:
    root = Path(sys.argv[1]).resolve()
    scratch = Path(sys.argv[2]).resolve() / "third_party_audit_test"
    if scratch.exists():
        shutil.rmtree(scratch)
    scratch.mkdir(parents=True)
    try:
        copy = scratch / "copy"
        copy.mkdir()
        make_copy(root, copy)
        baseline = run_audit(root, copy)
        if baseline.returncode != 0:
            print("baseline copy failed:")
            print(baseline.stdout)
            print(baseline.stderr)
            return 1

        def damage_notice(work: Path) -> None:
            edit(
                work / "modules" / "wavetable" / "table_read.h",
                "LIABILITY, WHETHER IN AN ACTION OF CONTRACT",
                "LIABILITY",
            )

        def delete_vital_notice(work: Path) -> None:
            path = work / "modules" / "phaser" / "phaser.h"
            text = path.read_text()
            result, count = re.subn(
                r"/\* Copyright 2013-2019 Matt Tytel.*?\*/", "", text, count=1, flags=re.S
            )
            if count != 1:
                raise RuntimeError("Vital notice not found")
            path.write_text(result)

        def duplicate_notice(work: Path) -> None:
            path = work / "modules" / "phaser" / "phaser.h"
            text = path.read_text()
            match = re.search(r"/\* Copyright 2013-2019 Matt Tytel.*?\*/", text, re.S)
            if not match:
                raise RuntimeError("Vital notice not found")
            path.write_text(text + "\n" + match.group(0) + "\n")

        def delete_ported_file(work: Path) -> None:
            (work / "modules" / "phaser" / "phaser.h").unlink()

        def delete_table_row(work: Path) -> None:
            path = work / "scripts" / "licence-notices.json"
            data = json.loads(path.read_text())
            del data["PORTED"]["modules/additive/additive.h"]
            path.write_text(json.dumps(data, indent=2, sort_keys=True) + "\n")

        def untabled_ported_header(work: Path) -> None:
            append_text(work / "modules" / "vca" / "vca.h", "\n// Ported from upstream.\n")

        def untabled_adapted_cpp(work: Path) -> None:
            append_text(work / "modules" / "vca" / "vca.cpp", "\n// Adapted from upstream.\n")

        def untabled_based_on_py(work: Path) -> None:
            append_text(work / "scripts" / "demo" / "make_demo.py", "\n# based on upstream\n")

        def untabled_ported_js(work: Path) -> None:
            append_text(work / "design" / "missing-modules.js", "\n// Ported from upstream.\n")

        def untabled_commit_json(work: Path) -> None:
            (work / "tests" / "planted_commit.json").write_text(
                json.dumps({"source": "copied at 0123456789abcdef0123456789abcdef01234567"}) + "\n"
            )

        def untabled_marker_hpp(work: Path) -> None:
            (work / "modules" / "vca" / "planted.hpp").write_text(
                "// Adapted from upstream.\n"
            )

        def untabled_marker_c(work: Path) -> None:
            (work / "core" / "planted.c").write_text("/* based on upstream */\n")

        def untabled_marker_cc(work: Path) -> None:
            (work / "core" / "planted.cc").write_text("// Ported from upstream.\n")

        def untabled_marker_inl(work: Path) -> None:
            (work / "core" / "planted.inl").write_text("// Adapted from upstream.\n")

        def tabled_unknown_commit(work: Path) -> None:
            edit(
                work / "modules" / "additive" / "additive.h",
                "f4cfa7697095a28d292bff758beb51deb49b5a86",
                "1234567890abcdef1234567890abcdef12345678",
                1,
            )

        def remove_vendored_row(work: Path) -> None:
            remove_row(work / "THIRD_PARTY.md", "| SIMDe |")

        def remove_sdt_row(work: Path) -> None:
            remove_row(work / "THIRD_PARTY.md", "| SDT |")

        def remove_fmt_row(work: Path) -> None:
            remove_row(work / "THIRD_PARTY.md", "| fmt |")

        def remove_eurorack_row(work: Path) -> None:
            remove_row(work / "THIRD_PARTY.md", "| eurorack ")

        def remove_vital_row(work: Path) -> None:
            remove_row(work / "THIRD_PARTY.md", "| vital |")

        def remove_clap_row(work: Path) -> None:
            remove_row(work / "THIRD_PARTY.md", "| CLAP headers |")

        def change_vital_licence(work: Path) -> None:
            edit(work / "THIRD_PARTY.md", "| vital | GPL-3.0-or-later |", "| vital | MIT |")

        def change_eurorack_licence(work: Path) -> None:
            edit(
                work / "THIRD_PARTY.md",
                "| eurorack (Plaits, Elements, Rings) | MIT |",
                "| eurorack (Plaits, Elements, Rings) | Apache-2.0 |",
            )

        def change_clap_licence(work: Path) -> None:
            edit(work / "THIRD_PARTY.md", "| CLAP headers | MIT |", "| CLAP headers | GPL-3.0-or-later |")

        def licence_table(work: Path) -> None:
            path = work / "THIRD_PARTY.md"
            edits = 0
            lines = path.read_text().splitlines()
            for index, line in enumerate(lines):
                if line.startswith("| SIMDe |"):
                    lines[index] = line.replace("| MIT |", "| Apache-2.0 |", 1)
                    edits += 1
                    break
            if edits != 1:
                raise RuntimeError("SIMDe row not found")
            path.write_text("\n".join(lines) + "\n")

        def licence_vendored(work: Path) -> None:
            path = work / "third_party" / "simde" / "VENDORED.txt"
            path.write_text(path.read_text().replace("Licence: MIT", "Licence: Apache-2.0", 1))

        def licence_deleted(work: Path) -> None:
            (work / "third_party" / "doctest" / "LICENSE.txt").unlink()

        def vendored_licence_changed(work: Path) -> None:
            append_text(work / "third_party" / "simde" / "COPYING", "\nchanged\n")

        def module_licence_deleted(work: Path) -> None:
            (work / "modules" / "reverb" / "AIRWINDOWS_LICENSE").unlink()

        def module_licence_changed(work: Path) -> None:
            append_text(work / "modules" / "chorus" / "DAISYSP_LICENSE", "\nchanged\n")

        def root_licence_deleted(work: Path) -> None:
            (work / "LICENSE").unlink()

        def root_licence_changed(work: Path) -> None:
            edit(work / "LICENSE", "GNU GENERAL PUBLIC LICENSE", "GNU GENERAL PUBLIC LICENCE")

        def wrong_path(work: Path) -> None:
            edit(
                work / "THIRD_PARTY.md",
                "AIRWINDOWS_LICENSE",
                "WRONG_LICENSE",
            )

        def missing_vendored_notice(work: Path) -> None:
            (work / "third_party" / "simde" / "VENDORED.txt").unlink()

        def vendored_wrong_kind(work: Path) -> None:
            (work / "third_party" / "imgui" / "LICENSE.txt").write_text(
                "Apache License Version 2.0\n"
            )

        def path_kind_mismatch(work: Path) -> None:
            path = work / "modules" / "reverb" / "AIRWINDOWS_LICENSE"
            path.write_text("GNU General Public License\n")

        def wrong_fetch_pin(work: Path) -> None:
            edit(
                work / "shell" / "CMakeLists.txt",
                "GIT_TAG 195b42a004144fab0b3cf95e9c067187d15365b7",
                "GIT_TAG 0000000000000000000000000000000000000000",
            )

        def wrong_foreach_pin(work: Path) -> None:
            edit(
                work / "shell" / "CMakeLists.txt",
                'foreach(_pin "AudioUnitSDK-1.1.0" "6.0.1" "6.0.0")',
                'foreach(_pin "AudioUnitSDK-1.1.0" "6.0.2" "6.0.0")',
            )

        cases = [
            ("damaged_notice", damage_notice, "notice is missing or damaged"),
            ("delete_vital_notice", delete_vital_notice, "missing required notice GPL_VITAL"),
            ("duplicate_notice", duplicate_notice, "notice GPL_VITAL not listed in the licence table"),
            ("delete_ported_file", delete_ported_file, "licence table row modules/phaser/phaser.h has no file"),
            ("delete_table_row", delete_table_row, "modules/additive/additive.h is ported"),
            ("untabled_ported_header", untabled_ported_header, "modules/vca/vca.h is ported"),
            ("untabled_adapted_cpp", untabled_adapted_cpp, "modules/vca/vca.cpp is ported"),
            ("untabled_based_on_py", untabled_based_on_py, "scripts/demo/make_demo.py is ported"),
            ("untabled_ported_js", untabled_ported_js, "design/missing-modules.js is ported"),
            ("untabled_commit_json", untabled_commit_json, "tests/planted_commit.json is ported"),
            ("untabled_marker_hpp", untabled_marker_hpp, "modules/vca/planted.hpp is ported"),
            ("untabled_marker_c", untabled_marker_c, "core/planted.c is ported"),
            ("untabled_marker_cc", untabled_marker_cc, "core/planted.cc is ported"),
            ("untabled_marker_inl", untabled_marker_inl, "core/planted.inl is ported"),
            ("tabled_unknown_commit", tabled_unknown_commit, "ported source commit 1234567890abcdef1234567890abcdef12345678 is missing from THIRD_PARTY.md"),
            ("remove_vendored_row", remove_vendored_row, "third_party/simde has no entry in THIRD_PARTY.md"),
            ("remove_sdt_row", remove_sdt_row, "missing row for SDT"),
            ("remove_fmt_row", remove_fmt_row, "missing row for fmt"),
            ("remove_eurorack_row", remove_eurorack_row, "missing row for eurorack"),
            ("remove_vital_row", remove_vital_row, "missing row for vital"),
            ("remove_clap_row", remove_clap_row, "missing row for CLAP headers"),
            ("change_vital_licence", change_vital_licence, "THIRD_PARTY.md licence for vital is MIT"),
            ("change_eurorack_licence", change_eurorack_licence, "THIRD_PARTY.md licence for eurorack"),
            ("change_clap_licence", change_clap_licence, "THIRD_PARTY.md licence for CLAP headers"),
            ("licence_table", licence_table, "third_party/simde"),
            ("licence_vendored", licence_vendored, "third_party/simde"),
            ("licence_deleted", licence_deleted, "LICENSE.txt"),
            ("vendored_licence_changed", vendored_licence_changed, "third_party/simde/COPYING licence text SHA-256 differs"),
            ("module_licence_deleted", module_licence_deleted, "modules/reverb/AIRWINDOWS_LICENSE licence text is missing"),
            ("module_licence_changed", module_licence_changed, "modules/chorus/DAISYSP_LICENSE licence text SHA-256 differs"),
            ("root_licence_deleted", root_licence_deleted, "root LICENSE is missing"),
            ("root_licence_changed", root_licence_changed, "root LICENSE SHA-256 differs"),
            ("wrong_path", wrong_path, "WRONG_LICENSE"),
            ("missing_vendored_notice", missing_vendored_notice, "third_party/simde has no VENDORED.txt"),
            ("vendored_wrong_kind", vendored_wrong_kind, "licence text kind"),
            ("path_kind_mismatch", path_kind_mismatch, "kind gpl-3.0-or-later does not match licence MIT"),
            ("wrong_fetch_pin", wrong_fetch_pin, "FetchContent clap pin"),
            ("wrong_foreach_pin", wrong_foreach_pin, "pinned dependency 6.0.2"),
        ]
        for label, mutate, needle in cases:
            if not expect_failure(root, copy, label, mutate, needle):
                return 1
        print(f"third-party audit fault tests: {len(cases)} passed")
        return 0
    finally:
        shutil.rmtree(scratch, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
