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
EVID=evidence/29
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

: >"$EVID/ctest.txt"
: >"$EVID/bench.txt"

echo "== delay -> $EVID =="
ctest --test-dir "$BUILD" -R '^module\.delay$' --output-on-failure 2>&1 | tee "$EVID/ctest.txt"
if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest module.delay -> $EVID/ctest.txt"; else fail "ctest module.delay (see $EVID/ctest.txt)"; fi
"$ROOT/$BUILD/tests/test_module_delay" 2>&1 | grep '^BENCH delay ' >>"$EVID/bench.txt" || true
"$ROOT/$BUILD/tests/test_module_delay" 2>&1 | grep '^MEMORY delay ' >>"$EVID/bench.txt" || true
if grep -q '^BENCH delay ' "$EVID/bench.txt"; then pass "bench delay -> $EVID/bench.txt"; else fail "bench.txt missing the delay BENCH line"; fi
"$ROOT/$BUILD/tests/t15_evidence_delay" "$ROOT/$EVID" || fail "delay evidence render"
for name in stereo_pluck pingpong_pluck synced_120 glide max_feedback; do
  wav="$EVID/delay_$name.wav"
  json="$EVID/delay_$name.json"
  png="$EVID/delay_${name}_spectrogram.png"
  if [ -s "$wav" ] && "$ANALYZE" "$wav" --json "$json" --spectrogram "$png" >/dev/null 2>&1 \
     && [ -s "$json" ] && [ -s "$png" ]; then
    pass "delay_$name evidence WAV+JSON+PNG"
  else
    fail "delay_$name evidence (pmo-analyze on $wav)"
  fi
done

line="$(grep -i 'vital' THIRD_PARTY.md | head -1)"
if [ -n "$line" ] && grep -q '636ca0ef517a4db087a6a08a6a8a5e704e21f836' <<<"$line" && grep -q 'GPL-3.0-or-later' <<<"$line" && grep -q 'https://' <<<"$line"; then
  pass "THIRD_PARTY.md: vital"; else fail "THIRD_PARTY.md must have one row for vital with licence GPL-3.0-or-later, https URL and commit 636ca0ef517a4db087a6a08a6a8a5e704e21f836"; fi
grep -q 'src/synthesis/effects/delay.h' THIRD_PARTY.md && grep -q 'src/synthesis/effects/delay.cpp' THIRD_PARTY.md && grep -q 'src/synthesis/lookups/memory.h' THIRD_PARTY.md \
  && pass "THIRD_PARTY.md names delay.h, delay.cpp and memory.h" || fail "THIRD_PARTY.md must name src/synthesis/effects/delay.h, src/synthesis/effects/delay.cpp and src/synthesis/lookups/memory.h"

echo
if [ "${#FAILS[@]}" -eq 0 ]; then echo "ALL T29 CHECKS PASSED"; exit 0; fi
echo "${#FAILS[@]} T29 CHECK(S) FAILED:"; printf '  - %s\n' "${FAILS[@]}"; exit 1
