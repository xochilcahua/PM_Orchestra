#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -u
set -o pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT" || exit 2
. "$ROOT/tests/acceptance/settings_env.sh"
if [ "$(uname -s)" = Darwin ] && [ -d /Applications/Xcode.app/Contents/Developer ]; then
  export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer
fi
BUILD=build/oc
EVID=evidence/65
mkdir -p "$EVID"
FAILS=()
pass() { echo "PASS: $*"; }
fail() { echo "FAIL: $*"; FAILS+=("$*"); }

echo "== configure + build (Release, $BUILD) =="
if cmake -S . -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release >/dev/null 2>&1 && cmake --build "$BUILD" -j 3 2>&1 | tail -5; then
  pass "Release build"
else
  fail "Release build (see output above)"
fi

ctest --test-dir "$BUILD" -j 3 -R '^(module\.note_in|voices_note_in|voices_controllers|plugin|plugin_alloc|moduleref|moduleref_format)$' --output-on-failure 2>&1 | tee "$EVID/ctest.txt"
if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest controllers -> $EVID/ctest.txt"; else fail "ctest controllers (see $EVID/ctest.txt)"; fi

if [ -s docs/modules.md ]; then pass "docs/modules.md present"; else fail "docs/modules.md missing"; fi

echo
if [ "${#FAILS[@]}" -eq 0 ]; then echo "ALL T65 CHECKS PASSED"; exit 0; fi
echo "${#FAILS[@]} T65 CHECK(S) FAILED:"; printf '  - %s\n' "${FAILS[@]}"; exit 1
