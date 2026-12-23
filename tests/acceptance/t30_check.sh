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
EVID=evidence/30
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
"$ROOT/$BUILD/tests/test_module_reverb" 2>&1 | grep '^BENCH reverb ' >>"$EVID/bench.txt" || true
if grep -q '^BENCH reverb ' "$EVID/bench.txt"; then pass "bench reverb -> $EVID/bench.txt"; else fail "bench.txt missing the reverb BENCH line"; fi

"$ROOT/$BUILD/tests/t15_evidence_reverb" "$ROOT/$EVID" space || fail "reverb evidence render"
for base in space_impulse_decay0p5 space_impulse_decay2 space_impulse_decay10 space_impulse_size_min space_impulse_size_max space_impulse_damping_min space_impulse_damping_max space_pluck; do
  wav="$EVID/$base.wav"
  json="$EVID/$base.json"
  png="$EVID/${base}_spectrogram.png"
  if [ -s "$wav" ] && "$ANALYZE" "$wav" --json "$json" --spectrogram "$png" --t60-range -5,-35 >/dev/null 2>&1 && [ -s "$json" ] && [ -s "$png" ] && grep -q '"t60_s":' "$json"; then
    pass "$base evidence WAV+JSON+PNG"
  else
    fail "$base evidence (pmo-analyze on $wav)"
  fi
done

line="$(grep -i 'sst-effects' THIRD_PARTY.md | head -1)"
if [ -n "$line" ] && grep -q '00ac1da5b18238f51a86dbbf4fe4a633510de0af' <<<"$line" && grep -q 'GPL-3.0-or-later' <<<"$line" && grep -q 'https://' <<<"$line" && grep -q 'Reverb2.h' <<<"$line"; then
  pass "THIRD_PARTY.md: sst-effects Reverb2.h"
else
  fail "THIRD_PARTY.md must have one row for sst-effects with licence GPL-3.0-or-later, https URL, commit 00ac1da5b18238f51a86dbbf4fe4a633510de0af and Reverb2.h"
fi

echo
if [ "${#FAILS[@]}" -eq 0 ]; then echo "ALL T30 CHECKS PASSED"; exit 0; fi
echo "${#FAILS[@]} T30 CHECK(S) FAILED:"; printf '  - %s\n' "${FAILS[@]}"; exit 1
