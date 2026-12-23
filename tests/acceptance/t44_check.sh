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
EVID=evidence/44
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
ctest --test-dir "$BUILD" -R '^module\.reverb$' --output-on-failure 2>&1 | tee "$EVID/ctest.txt"
if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest module.reverb -> $EVID/ctest.txt"; else fail "ctest module.reverb (see $EVID/ctest.txt)"; fi
"$ROOT/$BUILD/tests/test_module_reverb" 2>&1 | grep '^BENCH reverb_vast ' >>"$EVID/bench.txt" || true
if grep -q '^BENCH reverb_vast ' "$EVID/bench.txt"; then pass "bench reverb_vast -> $EVID/bench.txt"; else fail "bench.txt missing the reverb_vast BENCH line"; fi
"$ROOT/$BUILD/tests/test_module_reverb" -tc='*long tail*' 2>&1 | grep 'Vast decay=' >"$EVID/decay-calibration.txt" || true
if grep -q 'Vast decay=60' "$EVID/decay-calibration.txt" && grep -q 'measured=' "$EVID/decay-calibration.txt"; then
  pass "decay calibration -> $EVID/decay-calibration.txt"
else
  fail "decay-calibration.txt missing Vast decay measurements"
fi

"$ROOT/$BUILD/tests/t15_evidence_reverb" "$ROOT/$EVID" vast || fail "reverb vast evidence render"
for base in vast_impulse_decay5 vast_impulse_decay30 vast_impulse_decay60 vast_pluck vast_size_sweep; do
  wav="$EVID/$base.wav"
  json="$EVID/$base.json"
  png="$EVID/${base}_spectrogram.png"
  if [ -s "$wav" ] && "$ANALYZE" "$wav" --json "$json" --spectrogram "$png" --t60-range -5,-35 >/dev/null 2>&1 && [ -s "$json" ] && [ -s "$png" ] && grep -q '"t60_s":' "$json"; then
    pass "$base evidence WAV+JSON+PNG"
  else
    fail "$base evidence (pmo-analyze on $wav)"
  fi
done

line="$(grep -i 'airwindows' THIRD_PARTY.md | head -1)"
if [ -n "$line" ] && grep -q '6d87013e5091dbc907af7d62ab9451c0afb44b6e' <<<"$line" && grep -q 'MIT' <<<"$line" && grep -q 'https://' <<<"$line" && grep -q 'Galactic3' <<<"$line"; then
  pass "THIRD_PARTY.md: airwindows Galactic3"
else
  fail "THIRD_PARTY.md must have one row for airwindows with licence MIT, https URL, commit 6d87013e5091dbc907af7d62ab9451c0afb44b6e and Galactic3"
fi

echo
if [ "${#FAILS[@]}" -eq 0 ]; then echo "ALL T44 CHECKS PASSED"; exit 0; fi
echo "${#FAILS[@]} T44 CHECK(S) FAILED:"; printf '  - %s\n' "${FAILS[@]}"; exit 1
