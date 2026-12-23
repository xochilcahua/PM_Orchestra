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
EVID=evidence/28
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

echo "== freq_shifter -> $EVID =="
ctest --test-dir "$BUILD" -R '^module\.freq_shifter$' --output-on-failure 2>&1 | tee "$EVID/ctest.txt"
if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest module.freq_shifter -> $EVID/ctest.txt"; else fail "ctest module.freq_shifter (see $EVID/ctest.txt)"; fi
"$ROOT/$BUILD/tests/test_module_freq_shifter" 2>&1 | grep '^BENCH freq_shifter ' >"$EVID/bench.txt" || true
if grep -q '^BENCH freq_shifter ' "$EVID/bench.txt"; then pass "bench freq_shifter -> $EVID/bench.txt"; else fail "bench.txt missing the freq_shifter BENCH line"; fi
"$ROOT/$BUILD/tests/t15_evidence_freq_shifter" "$ROOT/$EVID" || fail "freq_shifter evidence render"
for name in tone_up7 tone_minus200 feedback_riser sweep; do
  wav="$EVID/freqshift_${name}.wav"
  json="$EVID/freqshift_${name}.json"
  png="$EVID/freqshift_${name}_spectrogram.png"
  if [ -s "$wav" ] && "$ANALYZE" "$wav" --json "$json" --spectrogram "$png" >/dev/null 2>&1 \
     && [ -s "$json" ] && [ -s "$png" ]; then
    pass "freqshift_${name} evidence WAV+JSON+PNG"
  else
    fail "freqshift_${name} evidence (pmo-analyze on $wav)"
  fi
done

for e in "sst-basic-blocks:50cedabd79b863e530e1906da2826946f1039c15:GPL-3.0-or-later" \
         "sst-effects:00ac1da5b18238f51a86dbbf4fe4a633510de0af:GPL-3.0-or-later"; do
  IFS=: read -r n c l <<<"$e"
  line="$(grep -i "$n" THIRD_PARTY.md | tail -1)"
  if [ -n "$line" ] && grep -q "$c" <<<"$line" && grep -q "$l" <<<"$line" && grep -q 'https://' <<<"$line"; then
    pass "THIRD_PARTY.md: $n"; else fail "THIRD_PARTY.md must have one row for $n with licence $l, https URL and commit $c"; fi
done
grep -q 'HilbertTransform.h' THIRD_PARTY.md && grep -q 'QuadratureOscillators.h' THIRD_PARTY.md \
  && pass "THIRD_PARTY.md names HilbertTransform.h and QuadratureOscillators.h" || fail "THIRD_PARTY.md must name HilbertTransform.h and QuadratureOscillators.h"
grep -q 'FreqShiftMod.h' THIRD_PARTY.md && pass "THIRD_PARTY.md names FreqShiftMod.h" || fail "THIRD_PARTY.md must name FreqShiftMod.h"

echo
if [ "${#FAILS[@]}" -eq 0 ]; then echo "ALL T28 CHECKS PASSED"; exit 0; fi
echo "${#FAILS[@]} T28 CHECK(S) FAILED:"; printf '  - %s\n' "${FAILS[@]}"; exit 1
