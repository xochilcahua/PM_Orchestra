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
EVID=evidence/27
mkdir -p "$EVID"
FAILS=()
pass() { echo "PASS: $*"; }
fail() { echo "FAIL: $*"; FAILS+=("$*"); }
ANALYZE="$ROOT/$BUILD/tools/pmo-analyze"

echo "== configure + build (Release, $BUILD) =="
if cmake -S . -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release >/dev/null 2>&1 && cmake --build "$BUILD" 2>&1 | tail -5; then
  pass "Release build"
else
  fail "Release build (see output above)"
fi

if ctest --test-dir "$BUILD" -R "module.registry" --output-on-failure >/dev/null 2>&1; then
  pass "ctest module.registry"
else
  fail "ctest module.registry"
fi

echo "== phaser -> $EVID =="
ctest --test-dir "$BUILD" -R '^module\.phaser$' --output-on-failure 2>&1 | tee "$EVID/ctest.txt"
if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest module.phaser -> $EVID/ctest.txt"; else fail "ctest module.phaser (see $EVID/ctest.txt)"; fi
"$ROOT/$BUILD/tests/test_module_phaser" 2>&1 | grep '^BENCH phaser ' >"$EVID/bench.txt" || true
if grep -q '^BENCH phaser ' "$EVID/bench.txt"; then pass "bench phaser -> $EVID/bench.txt"; else fail "bench.txt missing the phaser BENCH line"; fi
"$ROOT/$BUILD/tests/t15_evidence_phaser" "$ROOT/$EVID" || fail "phaser evidence render"
for src in saw noise; do
  for suffix in 0 0p5 0p9; do
    wav="$EVID/phaser_${src}_fb${suffix}.wav"
    json="$EVID/phaser_${src}_fb${suffix}.json"
    png="$EVID/phaser_${src}_fb${suffix}_spectrogram.png"
    if [ -s "$wav" ] && "$ANALYZE" "$wav" --json "$json" --spectrogram "$png" >/dev/null 2>&1 \
       && [ -s "$json" ] && [ -s "$png" ]; then
      pass "phaser_${src}_fb${suffix} evidence WAV+JSON+PNG"
    else
      fail "phaser_${src}_fb${suffix} evidence (pmo-analyze on $wav)"
    fi
  done
done

line="$(grep -i '^| vital' THIRD_PARTY.md | head -1)"
if [ -n "$line" ] && grep -q '636ca0ef517a4db087a6a08a6a8a5e704e21f836' <<<"$line" && grep -q 'GPL-3.0-or-later' <<<"$line" && grep -q 'https://' <<<"$line"; then
  pass "THIRD_PARTY.md: vital"; else fail "THIRD_PARTY.md must have one row for vital with licence GPL-3.0-or-later, https URL and commit 636ca0ef517a4db087a6a08a6a8a5e704e21f836"; fi
grep -q 'src/synthesis/filters/phaser_filter.h' THIRD_PARTY.md && grep -q 'src/synthesis/effects/phaser.h' THIRD_PARTY.md \
  && pass "THIRD_PARTY.md names phaser_filter.h and phaser.h" || fail "THIRD_PARTY.md must name src/synthesis/filters/phaser_filter.h and src/synthesis/effects/phaser.h"

echo
if [ "${#FAILS[@]}" -eq 0 ]; then echo "ALL T27 CHECKS PASSED"; exit 0; fi
echo "${#FAILS[@]} T27 CHECK(S) FAILED:"; printf '  - %s\n' "${FAILS[@]}"; exit 1
