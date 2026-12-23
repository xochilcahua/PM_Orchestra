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
EVID=evidence/24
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
: >"$EVID/bench.txt"

check_analog_filter() {
  echo "== analog_filter -> $EVID =="
  ctest --test-dir "$BUILD" -R '^module\.analog_filter$' --output-on-failure 2>&1 | tee -a "$EVID/ctest.txt"
  if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest module.analog_filter -> $EVID/ctest.txt"; else fail "ctest module.analog_filter (see $EVID/ctest.txt)"; fi
  "$ROOT/$BUILD/tests/test_module_analog_filter" 2>&1 | grep '^BENCH analog_filter_' >>"$EVID/bench.txt" || true
  local m
  for m in transistor diode sallen_key; do
    if grep -q "^BENCH analog_filter_$m " "$EVID/bench.txt"; then pass "bench analog_filter_$m -> $EVID/bench.txt"; else fail "bench.txt missing the analog_filter_$m BENCH line"; fi
  done
  "$ROOT/$BUILD/tests/t15_evidence_analog_filter" "$ROOT/$EVID" || { fail "analog_filter evidence render"; return; }
  local base
  for base in analog_transistor_saw_sweep analog_transistor_noise_sweep analog_transistor_selfosc440 analog_transistor_maxdrive analog_diode_saw_sweep analog_diode_noise_sweep analog_diode_selfosc440 analog_diode_maxdrive analog_sallen_key_saw_sweep analog_sallen_key_noise_sweep analog_sallen_key_selfosc440 analog_sallen_key_maxdrive; do
    if [ -s "$EVID/$base.wav" ] && "$ANALYZE" "$EVID/$base.wav" --json "$EVID/$base.json" --spectrogram "$EVID/${base}_spectrogram.png" >/dev/null 2>&1 \
       && [ -s "$EVID/$base.json" ] && [ -s "$EVID/${base}_spectrogram.png" ]; then
      pass "$base evidence WAV+JSON+PNG"
    else
      fail "$base evidence (pmo-analyze on $EVID/$base.wav)"
    fi
  done
  for m in transistor diode sallen_key; do
    if grep -q '"silent": false' "$EVID/analog_${m}_selfosc440.json" 2>/dev/null \
       && grep -Eq '"freq_hz": (439|440|441)\.' "$EVID/analog_${m}_selfosc440.json" 2>/dev/null; then
      pass "analog_${m}_selfosc440.json has a 440 Hz peak"
    else
      fail "analog_${m}_selfosc440.json missing a 440 Hz peak"
    fi
  done
}

check_analog_filter

daisy_line="$(grep 'DaisySP' THIRD_PARTY.md | head -1)"
if [ -n "$daisy_line" ] && grep -q 'ladder\.h' <<<"$daisy_line" && grep -q 'ladder\.cpp' <<<"$daisy_line" \
   && grep -q '2c72eaf9eac5fc0dca1919d65d606da907832618' <<<"$daisy_line" && grep -q 'MIT' <<<"$daisy_line" && grep -q 'https://' <<<"$daisy_line"; then
  pass "THIRD_PARTY.md: DaisySP ladder.h/ladder.cpp"
else
  fail "THIRD_PARTY.md must have one DaisySP row with ladder.h, ladder.cpp, MIT, https URL and commit 2c72eaf9eac5fc0dca1919d65d606da907832618"
fi
vital_line="$(grep 'vital' THIRD_PARTY.md | head -1)"
if [ -n "$vital_line" ] && grep -q 'diode_filter\.h' <<<"$vital_line" && grep -q 'diode_filter\.cpp' <<<"$vital_line" \
   && grep -q '636ca0ef517a4db087a6a08a6a8a5e704e21f836' <<<"$vital_line" && grep -q 'GPL-3.0' <<<"$vital_line" && grep -q 'https://' <<<"$vital_line"; then
  pass "THIRD_PARTY.md: vital diode_filter.h/diode_filter.cpp"
else
  fail "THIRD_PARTY.md must have one vital row with diode_filter.h, diode_filter.cpp, GPL-3.0, https URL and commit 636ca0ef517a4db087a6a08a6a8a5e704e21f836"
fi
sst_line="$(grep 'sst-filters' THIRD_PARTY.md | head -1)"
if [ -n "$sst_line" ] && grep -q 'K35Filter\.h' <<<"$sst_line" \
   && grep -q '67fcbae3888aabbd0dd52d4a6794d0d7faaa4038' <<<"$sst_line" && grep -q 'GPL-3.0' <<<"$sst_line" && grep -q 'https://' <<<"$sst_line"; then
  pass "THIRD_PARTY.md: sst-filters K35Filter.h"
else
  fail "THIRD_PARTY.md must mention K35Filter.h on the sst-filters row with GPL-3.0, https URL and commit 67fcbae3888aabbd0dd52d4a6794d0d7faaa4038"
fi
odin_line="$(grep 'Odin 2' THIRD_PARTY.md | head -1)"
if [ -n "$odin_line" ] && grep -q 'Korg35Filter\.cpp' <<<"$odin_line" \
   && grep -q '265e9e227581357efb87ed7217381f8a40c5e2bf' <<<"$odin_line" && grep -q 'GPL-3.0' <<<"$odin_line" && grep -q 'https://' <<<"$odin_line"; then
  pass "THIRD_PARTY.md: Odin 2 Korg35Filter.cpp"
else
  fail "THIRD_PARTY.md must have one Odin 2 row with Korg35Filter.cpp, GPL-3.0, https URL and commit 265e9e227581357efb87ed7217381f8a40c5e2bf"
fi

echo
if [ "${#FAILS[@]}" -eq 0 ]; then echo "ALL T24 CHECKS PASSED"; exit 0; fi
echo "${#FAILS[@]} T24 CHECK(S) FAILED:"; printf '  - %s\n' "${FAILS[@]}"; exit 1
