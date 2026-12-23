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
EVID=evidence/36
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

echo "== blown -> $EVID =="
ctest --test-dir "$BUILD" -R '^module\.blown$' --output-on-failure 2>&1 | tee "$EVID/ctest.txt"
if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest module.blown -> $EVID/ctest.txt"; else fail "ctest module.blown (see $EVID/ctest.txt)"; fi
"$ROOT/$BUILD/tests/test_module_blown" 2>&1 | grep '^BENCH blown ' >"$EVID/bench.txt" || true
if [ "$(wc -l <"$EVID/bench.txt" | tr -d ' ')" -ge 3 ]; then pass "bench -> $EVID/bench.txt"; else fail "bench.txt missing the three Model BENCH lines"; fi
"$ROOT/$BUILD/tests/t15_evidence_blown" "$ROOT/$EVID" || fail "blown evidence render"
for name in blown_reed_110 blown_reed_440 blown_reed_1760 blown_jet_110 blown_jet_440 blown_jet_1760 blown_lip_110 blown_lip_440 blown_lip_1760 blown_reed_taper_sweep blown_lip_breath_sweep; do
  wav="$EVID/${name}.wav"
  json="$EVID/${name}.json"
  png="$EVID/${name}_spectrogram.png"
  if [ -s "$wav" ] && "$ANALYZE" "$wav" --json "$json" --spectrogram "$png" >/dev/null 2>&1 \
     && [ -s "$json" ] && [ -s "$png" ]; then
    pass "${name} evidence WAV+JSON+PNG"
  else
    fail "${name} evidence (pmo-analyze on $wav)"
  fi
done
if [ -s "$EVID/tuning.txt" ]; then pass "tuning.txt"; else fail "tuning.txt missing"; fi

for e in "STK:6aacd357d76250bb7da2b1ddf675651828784bbc:MIT-style" \
         "faustlibraries:c0af057525166fea01a83c8b86e2079a450edee2:LGPL-2.1-or-later"; do
  IFS=: read -r n c l <<<"$e"
  line="$(grep -i "$n" THIRD_PARTY.md | grep "$c" | head -1)"
  if [ -n "$line" ] && grep -q "$l" <<<"$line" && grep -q 'https://' <<<"$line"; then
    pass "THIRD_PARTY.md: $n $c"; else fail "THIRD_PARTY.md must have one row for $n with licence $l, https URL and commit $c"; fi
done
for f in src/Clarinet.cpp src/Saxofony.cpp src/Flute.cpp src/Brass.cpp include/Clarinet.h include/ReedTable.h include/Saxofony.h include/Flute.h include/JetTable.h include/Brass.h brassLipsTable; do
  grep -q "$f" THIRD_PARTY.md && pass "THIRD_PARTY.md names $f" || fail "THIRD_PARTY.md must name $f"
done

echo
if [ "${#FAILS[@]}" -eq 0 ]; then echo "ALL T32 CHECKS PASSED"; exit 0; fi
echo "${#FAILS[@]} T32 CHECK(S) FAILED:"; printf '  - %s\n' "${FAILS[@]}"; exit 1
