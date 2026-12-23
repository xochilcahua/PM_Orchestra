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
EVID=evidence/19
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

: >"$EVID/ctest.txt"
echo "== analog_osc -> $EVID =="
ctest --test-dir "$BUILD" -R '^module\.analog_osc$' --output-on-failure 2>&1 | tee -a "$EVID/ctest.txt"
if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest module.analog_osc -> $EVID/ctest.txt"; else fail "ctest module.analog_osc (see $EVID/ctest.txt)"; fi
"$ROOT/$BUILD/tests/test_module_analog_osc" 2>&1 | grep '^BENCH analog_osc' >>"$EVID/bench.txt" || true
if grep -q '^BENCH analog_osc ' "$EVID/bench.txt"; then pass "bench analog_osc -> $EVID/bench.txt"; else fail "bench.txt missing the analog_osc BENCH line"; fi
"$ROOT/$BUILD/tests/t15_evidence_analog_osc" "$ROOT/$EVID" >"$EVID/alias.txt" || fail "analog_osc evidence render"
for n in saw_sweep pwm_sweep sync_sweep tzfm unison7; do
  base="$EVID/analog_osc_$n"
  if [ -s "$base.wav" ] && "$ANALYZE" "$base.wav" --json "$base.json" --spectrogram "${base}_spectrogram.png" >/dev/null 2>&1 \
     && [ -s "$base.json" ] && [ -s "${base}_spectrogram.png" ]; then
    pass "analog_osc_$n evidence WAV+JSON+PNG"
  else
    fail "analog_osc_$n evidence (pmo-analyze on $base.wav)"
  fi
done
grep -q 'saw_4997hz' "$EVID/alias.txt" && pass "alias.txt has saw_4997hz line" || fail "alias.txt missing saw_4997hz line"
grep -q 'sync_slave3691_master997' "$EVID/alias.txt" && pass "alias.txt has sync alias line" || fail "alias.txt missing sync alias line"

for e in "eurorack:f4cfa7697095a28d292bff758beb51deb49b5a86:MIT" \
         "stmlib:e3bd7c9cc00e4364166f9905c0509b6ffd0535ec:MIT"; do
  IFS=: read -r n c l <<<"$e"
  line="$(grep -i "$n" THIRD_PARTY.md | grep "$c" | head -1)"
  if [ -n "$line" ] && grep -q "$l" <<<"$line" && grep -q 'https://' <<<"$line"; then
    pass "THIRD_PARTY.md: $n $c"; else fail "THIRD_PARTY.md must have one row for $n with licence $l, https URL and commit $c"; fi
done
grep -q 'variable_shape_oscillator.h' THIRD_PARTY.md && grep -q 'plaits/dsp/oscillator/oscillator.h' THIRD_PARTY.md \
  && pass "THIRD_PARTY.md names the Plaits oscillator files" || fail "THIRD_PARTY.md must name variable_shape_oscillator.h and oscillator.h"
grep -q 'dsp/polyblep.h' THIRD_PARTY.md && pass "THIRD_PARTY.md names dsp/polyblep.h" || fail "THIRD_PARTY.md must name dsp/polyblep.h"

echo
if [ "${#FAILS[@]}" -eq 0 ]; then echo "ALL T19 CHECKS PASSED"; exit 0; fi
echo "${#FAILS[@]} T19 CHECK(S) FAILED:"; printf '  - %s\n' "${FAILS[@]}"; exit 1
