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
EVID=evidence/20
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

ctest --test-dir "$BUILD" -R '^module\.operator$' --output-on-failure 2>&1 | tee "$EVID/ctest.txt"
if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest module.operator -> $EVID/ctest.txt"; else fail "ctest module.operator (see $EVID/ctest.txt)"; fi
"$ROOT/$BUILD/tests/test_module_operator" 2>&1 | grep '^BENCH operator' >"$EVID/bench.txt" || true
if grep -q '^BENCH operator_1x ' "$EVID/bench.txt"; then pass "bench operator -> $EVID/bench.txt"; else fail "bench.txt missing the operator BENCH line"; fi
"$ROOT/$BUILD/tests/t15_evidence_operator" "$ROOT/$EVID" || fail "operator evidence render"
for b in 0 1 2 3 4 5 6 7 8; do
  for q in 1x 4x; do
    base="$EVID/operator_beta_${b}_${q}"
    if [ -s "$base.wav" ] && "$ANALYZE" "$base.wav" --json "$base.json" --spectrogram "${base}_spectrogram.png" --min-level-db -140 >/dev/null 2>&1 \
       && [ -s "$base.json" ] && [ -s "${base}_spectrogram.png" ]; then
      pass "operator_beta_${b}_${q} evidence WAV+JSON+PNG"
    else
      fail "operator_beta_${b}_${q} evidence (pmo-analyze on $base.wav)"
    fi
  done
done
for n in stack feedback_0 feedback_025 feedback_05 feedback_075 feedback_1 \
         warp_bend warp_squeeze warp_quantize warp_sync warp_pulse_width; do
  base="$EVID/operator_$n"
  if [ -s "$base.wav" ] && "$ANALYZE" "$base.wav" --json "$base.json" --spectrogram "${base}_spectrogram.png" --min-level-db -140 >/dev/null 2>&1 \
     && [ -s "$base.json" ] && [ -s "${base}_spectrogram.png" ]; then
    pass "operator_$n evidence WAV+JSON+PNG"
  else
    fail "operator_$n evidence (pmo-analyze on $base.wav)"
  fi
done

for e in "eurorack:f4cfa7697095a28d292bff758beb51deb49b5a86:MIT" \
         "vital:636ca0ef517a4db087a6a08a6a8a5e704e21f836:GPL-3.0-or-later"; do
  IFS=: read -r n c l <<<"$e"
  line="$(grep -i "$n" THIRD_PARTY.md | head -1)"
  if [ -n "$line" ] && grep -q "$c" <<<"$line" && grep -q "$l" <<<"$line" && grep -q 'https://' <<<"$line"; then
    pass "THIRD_PARTY.md: $n"; else fail "THIRD_PARTY.md must have one row for $n with licence $l, https URL and commit $c"; fi
done
grep -q 'plaits/dsp/oscillator/sine_oscillator.h' THIRD_PARTY.md && grep -q 'plaits/dsp/engine/fm_engine.cc' THIRD_PARTY.md \
  && grep -q 'plaits/dsp/downsampler/4x_downsampler.h' THIRD_PARTY.md \
  && pass "THIRD_PARTY.md names the Plaits Operator files" || fail "THIRD_PARTY.md must name sine_oscillator.h, fm_engine.cc and 4x_downsampler.h"
grep -q 'synth_oscillator.cpp' THIRD_PARTY.md && pass "THIRD_PARTY.md names synth_oscillator.cpp" || fail "THIRD_PARTY.md must name synth_oscillator.cpp"

echo
if [ "${#FAILS[@]}" -eq 0 ]; then echo "ALL T20 CHECKS PASSED"; exit 0; fi
echo "${#FAILS[@]} T20 CHECK(S) FAILED:"; printf '  - %s\n' "${FAILS[@]}"; exit 1
