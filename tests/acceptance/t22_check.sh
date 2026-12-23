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
EVID=evidence/22
mkdir -p "$EVID" "$EVID/generated"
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

ctest --test-dir "$BUILD" -R '^module\.wavetable$' --output-on-failure 2>&1 | tee "$EVID/ctest.txt"
if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest module.wavetable -> $EVID/ctest.txt"; else fail "ctest module.wavetable (see $EVID/ctest.txt)"; fi
"$ROOT/$BUILD/tests/test_module_wavetable" 2>&1 | grep '^BENCH wavetable' >"$EVID/bench.txt" || true
if grep -q '^BENCH wavetable ' "$EVID/bench.txt" && grep -q '^BENCH wavetable-unison7-warp ' "$EVID/bench.txt"; then pass "bench wavetable -> $EVID/bench.txt"; else fail "bench.txt missing the wavetable BENCH lines"; fi

"$ROOT/$BUILD/tests/t15_evidence_wavetable" "$ROOT/$EVID" >"$EVID/alias.txt" || fail "wavetable evidence render"
for name in pitch_sweep_clean pitch_sweep_raw fm_clean fm_raw frame_sweep warp_none warp_bend warp_squeeze warp_quantize warp_sync warp_pulse_width unison7; do
  wav="$EVID/$name.wav"
  json="$EVID/$name.json"
  png="$EVID/${name}_spectrogram.png"
  if [ -s "$wav" ] && "$ANALYZE" "$wav" --json "$json" --spectrogram "$png" >/dev/null 2>&1 \
     && [ -s "$json" ] && [ -s "$png" ]; then
    pass "wavetable evidence $name WAV+JSON+PNG"
  else
    fail "wavetable evidence $name (pmo-analyze on $wav)"
  fi
done
for line in steady_2003_clean steady_5003_clean steady_10003_clean steady_2003_raw fm_clean fm_raw warp_bend warp_squeeze warp_quantize warp_sync warp_pulse_width; do
  if grep -q "^$line f0=" "$EVID/alias.txt"; then pass "alias.txt has $line"; else fail "alias.txt missing $line"; fi
done

if "$ROOT/$BUILD/tools/pmo-make-wavetables" "$ROOT/$EVID/generated" >/dev/null 2>&1; then
  pass "pmo-make-wavetables runs"
else
  fail "pmo-make-wavetables runs"
fi
for name in sine_to_saw sine_to_square pwm harmonic_ladder formants stepped_triangle sync_sweep; do
  if [ -s "$EVID/generated/$name.wt" ]; then pass "generated $name.wt"; else fail "generated $name.wt"; fi
done

for e in "vital:636ca0ef517a4db087a6a08a6a8a5e704e21f836:GPL-3.0-or-later" \
         "surge:cd2962fefa93194be81684a3a281aeef0b29a390:GPL-3.0-or-later" \
         "eurorack:f4cfa7697095a28d292bff758beb51deb49b5a86:MIT" \
         "pocketfft:2b80f5e8f323e5c5f5aa8f4f579265d9c364728d:BSD-3-Clause"; do
  IFS=: read -r n c l <<<"$e"
  line="$(grep -i "$n" THIRD_PARTY.md | head -1)"
  if [ -n "$line" ] && grep -q "$c" <<<"$line" && grep -q "$l" <<<"$line" && grep -q 'https://' <<<"$line"; then
    pass "THIRD_PARTY.md: $n"; else fail "THIRD_PARTY.md must have one row for $n with licence $l, https URL and commit $c"; fi
done
grep -q 'wavetable.h' THIRD_PARTY.md && grep -q 'synth_oscillator.cpp' THIRD_PARTY.md \
  && pass "THIRD_PARTY.md names vital wavetable.h and synth_oscillator.cpp" || fail "THIRD_PARTY.md must name vital wavetable.h and synth_oscillator.cpp"
grep -q 'Wavetable.cpp' THIRD_PARTY.md && grep -q 'WT fileformat.txt' THIRD_PARTY.md \
  && pass "THIRD_PARTY.md names Surge Wavetable.cpp and WT fileformat.txt" || fail "THIRD_PARTY.md must name Surge Wavetable.cpp and WT fileformat.txt"
grep -q 'wavetable_oscillator.h' THIRD_PARTY.md && pass "THIRD_PARTY.md names wavetable_oscillator.h" || fail "THIRD_PARTY.md must name wavetable_oscillator.h"
grep -q 'No real Serum-exported file was available' docs/modules/wavetable.md \
  && pass "docs/modules/wavetable.md records the Serum clm check status" || fail "docs/modules/wavetable.md must record whether a real Serum file was checked"

echo
if [ "${#FAILS[@]}" -eq 0 ]; then echo "ALL T22 CHECKS PASSED"; exit 0; fi
echo "${#FAILS[@]} T22 CHECK(S) FAILED:"; printf '  - %s\n' "${FAILS[@]}"; exit 1
