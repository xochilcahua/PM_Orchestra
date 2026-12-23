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
EVID=evidence/21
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

ctest --test-dir "$BUILD" -R '^module\.additive$' --output-on-failure 2>&1 | tee "$EVID/ctest.txt"
if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest module.additive -> $EVID/ctest.txt"; else fail "ctest module.additive (see $EVID/ctest.txt)"; fi
"$ROOT/$BUILD/tests/test_module_additive" 2>&1 | grep '^BENCH additive ' >"$EVID/bench.txt" || true
if grep -q '^BENCH additive ' "$EVID/bench.txt"; then pass "bench additive -> $EVID/bench.txt"; else fail "bench.txt missing the additive BENCH line"; fi
"$ROOT/$BUILD/tests/t15_evidence_additive" "$ROOT/$EVID" || fail "additive evidence render"
for n in centroid_sweep slope_sweep bumps_sweep pitch_sweep drawbar_aux; do
  base="$EVID/additive_$n"
  if [ -s "$base.wav" ] && "$ANALYZE" "$base.wav" --json "$base.json" --spectrogram "${base}_spectrogram.png" --min-level-db -140 >/dev/null 2>&1 \
     && [ -s "$base.json" ] && [ -s "${base}_spectrogram.png" ]; then
    pass "additive_$n evidence WAV+JSON+PNG"
  else
    fail "additive_$n evidence (pmo-analyze on $base.wav)"
  fi
done

for e in "eurorack:f4cfa7697095a28d292bff758beb51deb49b5a86:MIT" \
         "DaisySP:2c72eaf9eac5fc0dca1919d65d606da907832618:MIT"; do
  IFS=: read -r n c l <<<"$e"
  line="$(grep -i "$n" THIRD_PARTY.md | head -1)"
  if [ -n "$line" ] && grep -q "$c" <<<"$line" && grep -q "$l" <<<"$line" && grep -q 'https://' <<<"$line"; then
    pass "THIRD_PARTY.md: $n"; else fail "THIRD_PARTY.md must have one row for $n with licence $l, https URL and commit $c"; fi
done
grep -q 'harmonic_oscillator.h' THIRD_PARTY.md && grep -q 'additive_engine.cc' THIRD_PARTY.md \
  && pass "THIRD_PARTY.md names the Plaits Additive files" || fail "THIRD_PARTY.md must name harmonic_oscillator.h and additive_engine.cc"
grep -q 'harmonic_osc.h' THIRD_PARTY.md && pass "THIRD_PARTY.md names harmonic_osc.h" || fail "THIRD_PARTY.md must name harmonic_osc.h"

echo
if [ "${#FAILS[@]}" -eq 0 ]; then echo "ALL T21 CHECKS PASSED"; exit 0; fi
echo "${#FAILS[@]} T21 CHECK(S) FAILED:"; printf '  - %s\n' "${FAILS[@]}"; exit 1
