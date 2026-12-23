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
EVID15=evidence/15
EVID16=evidence/16
EVID17=evidence/17
EVID18=evidence/18
mkdir -p "$EVID15" "$EVID16" "$EVID17" "$EVID18"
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

: >"$EVID15/ctest.txt"
: >"$EVID15/bench.txt"

check_vca() {
  local evid="$EVID15"
  echo "== vca -> $evid =="
  ctest --test-dir "$BUILD" -R '^module\.vca$' --output-on-failure 2>&1 | tee -a "$evid/ctest.txt"
  if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest module.vca -> $evid/ctest.txt"; else fail "ctest module.vca (see $evid/ctest.txt)"; fi
  "$ROOT/$BUILD/tests/test_module_vca" 2>&1 | grep '^BENCH vca ' >>"$evid/bench.txt" || true
  if grep -q '^BENCH vca ' "$evid/bench.txt"; then pass "bench vca -> $evid/bench.txt"; else fail "bench.txt missing the vca BENCH line"; fi
  local wav="$evid/vca_ringmod.wav" json="$evid/vca_ringmod.json" png="$evid/vca_ringmod_spectrogram.png"
  "$ROOT/$BUILD/tests/t15_evidence_vca" "$ROOT/$evid" || { fail "vca evidence render"; return; }
  if [ -s "$wav" ] && "$ANALYZE" "$wav" --json "$json" --spectrogram "$png" --min-level-db -140 >/dev/null 2>&1 \
     && [ -s "$json" ] && [ -s "$png" ]; then
    pass "vca evidence WAV+JSON+PNG"
  else
    fail "vca evidence (pmo-analyze on $wav)"
    return
  fi
  grep -q '"freq_hz": 900' "$json" && grep -q '"freq_hz": 1100' "$json" \
    && pass "vca_ringmod.json has 900 and 1100 Hz peaks" || fail "vca_ringmod.json missing 900/1100 Hz peaks"
}

check_mixer() {
  local evid="$EVID15"
  echo "== mixer -> $evid =="
  ctest --test-dir "$BUILD" -R '^module\.mixer$' --output-on-failure 2>&1 | tee -a "$evid/ctest.txt"
  if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest module.mixer -> $evid/ctest.txt"; else fail "ctest module.mixer (see $evid/ctest.txt)"; fi
  "$ROOT/$BUILD/tests/test_module_mixer" 2>&1 | grep '^BENCH mixer ' >>"$evid/bench.txt" || true
  if grep -q '^BENCH mixer ' "$evid/bench.txt"; then pass "bench mixer -> $evid/bench.txt"; else fail "bench.txt missing the mixer BENCH line"; fi
  local wav="$evid/mixer_pansweep.wav" json="$evid/mixer_pansweep.json" png="$evid/mixer_pansweep_spectrogram.png"
  "$ROOT/$BUILD/tests/t15_evidence_mixer" "$ROOT/$evid" || { fail "mixer evidence render"; return; }
  if [ -s "$wav" ] && "$ANALYZE" "$wav" --json "$json" --spectrogram "$png" >/dev/null 2>&1 \
     && [ -s "$json" ] && [ -s "$png" ]; then
    pass "mixer evidence WAV+JSON+PNG"
  else
    fail "mixer evidence (pmo-analyze on $wav)"
  fi
}

check_envelope() {
  local evid="$EVID16"
  echo "== envelope -> $evid =="
  ctest --test-dir "$BUILD" -R '^module\.envelope$' --output-on-failure 2>&1 | tee "$evid/ctest.txt"
  if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest module.envelope -> $evid/ctest.txt"; else fail "ctest module.envelope (see $evid/ctest.txt)"; fi
  "$ROOT/$BUILD/tests/test_module_envelope" 2>&1 | grep '^BENCH envelope ' >"$evid/bench.txt" || true
  if grep -q '^BENCH envelope ' "$evid/bench.txt"; then pass "bench envelope -> $evid/bench.txt"; else fail "bench.txt missing the envelope BENCH line"; fi
  "$ROOT/$BUILD/tests/t15_evidence_envelope" "$ROOT/$evid" || { fail "envelope evidence render"; return; }
  local suffix wav json png
  for suffix in n1 0 p1; do
    wav="$evid/envelope_curve_${suffix}.wav"
    json="$evid/envelope_curve_${suffix}.json"
    png="$evid/envelope_curve_${suffix}_spectrogram.png"
    if [ -s "$wav" ] && "$ANALYZE" "$wav" --json "$json" --spectrogram "$png" >/dev/null 2>&1 \
       && [ -s "$json" ] && [ -s "$png" ]; then
      pass "envelope evidence curve $suffix WAV+JSON+PNG"
    else
      fail "envelope evidence curve $suffix (pmo-analyze on $wav)"
    fi
  done
}

check_lfo() {
  local evid="$EVID17"
  echo "== lfo -> $evid =="
  ctest --test-dir "$BUILD" -R '^module\.lfo$' --output-on-failure 2>&1 | tee "$evid/ctest.txt"
  if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest module.lfo -> $evid/ctest.txt"; else fail "ctest module.lfo (see $evid/ctest.txt)"; fi
  "$ROOT/$BUILD/tests/test_module_lfo" 2>&1 | grep '^BENCH lfo ' >"$evid/bench.txt" || true
  if grep -q '^BENCH lfo ' "$evid/bench.txt"; then pass "bench lfo -> $evid/bench.txt"; else fail "bench.txt missing the lfo BENCH line"; fi
  "$ROOT/$BUILD/tests/t15_evidence_lfo" "$ROOT/$evid" || { fail "lfo evidence render"; return; }
  local name wav json png
  for name in sine triangle saw square sample_hold smooth_random synced; do
    wav="$evid/lfo_$name.wav"
    json="$evid/lfo_$name.json"
    png="$evid/lfo_${name}_spectrogram.png"
    if [ -s "$wav" ] && "$ANALYZE" "$wav" --json "$json" --spectrogram "$png" >/dev/null 2>&1 \
       && [ -s "$json" ] && [ -s "$png" ]; then
      pass "lfo_$name evidence WAV+JSON+PNG"
    else
      fail "lfo_$name evidence (pmo-analyze on $wav)"
    fi
  done
}

check_noise() {
  local evid="$EVID18"
  echo "== noise -> $evid =="
  ctest --test-dir "$BUILD" -R '^module\.noise$' --output-on-failure 2>&1 | tee "$evid/ctest.txt"
  if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest module.noise -> $evid/ctest.txt"; else fail "ctest module.noise (see $evid/ctest.txt)"; fi
  "$ROOT/$BUILD/tests/test_module_noise" 2>&1 | grep '^BENCH noise ' >"$evid/bench.txt" || true
  if grep -q '^BENCH noise ' "$evid/bench.txt"; then pass "bench noise -> $evid/bench.txt"; else fail "bench.txt missing the noise BENCH line"; fi
  "$ROOT/$BUILD/tests/t15_evidence_noise" "$ROOT/$evid" || { fail "noise evidence render"; return; }
  local n base
  for n in violet white pink brown dust clocked; do
    base="$evid/noise_$n"
    if [ -s "$base.wav" ] && "$ANALYZE" "$base.wav" --json "$base.json" --spectrogram "${base}_spectrogram.png" >/dev/null 2>&1 \
       && [ -s "$base.json" ] && [ -s "${base}_spectrogram.png" ]; then
      pass "noise_$n evidence WAV+JSON+PNG"
    else
      fail "noise_$n evidence (pmo-analyze on $base.wav)"
    fi
  done
}

check_vca
check_mixer
check_envelope
check_lfo
check_noise

for e in "VCV Fundamental:ce3326407eb49ba188509b07912d58772b22e284:GPL-3.0" \
         "sst-basic-blocks:50cedabd79b863e530e1906da2826946f1039c15:GPL-3.0" \
         "eurorack:f4cfa7697095a28d292bff758beb51deb49b5a86:MIT"; do
  IFS=: read -r n c l <<<"$e"
  line="$(grep -i "$n" THIRD_PARTY.md | head -1)"
  if [ -n "$line" ] && grep -q "$c" <<<"$line" && grep -q "$l" <<<"$line" && grep -q 'https://' <<<"$line"; then
    pass "THIRD_PARTY.md: $n"; else fail "THIRD_PARTY.md must have one row for $n with licence $l, https URL and commit $c"; fi
done
grep -q 'src/VCA-1.cpp' THIRD_PARTY.md && grep -q 'src/VCMixer.cpp' THIRD_PARTY.md \
  && pass "THIRD_PARTY.md names VCA-1.cpp and VCMixer.cpp" || fail "THIRD_PARTY.md must name src/VCA-1.cpp and src/VCMixer.cpp"
grep -q 'PanLaws.h' THIRD_PARTY.md && pass "THIRD_PARTY.md names PanLaws.h" || fail "THIRD_PARTY.md must name PanLaws.h"
grep -q 'PinkNoise.h' THIRD_PARTY.md && pass "THIRD_PARTY.md names PinkNoise.h" || fail "THIRD_PARTY.md must name PinkNoise.h"
grep -q 'clocked_noise.h' THIRD_PARTY.md && grep -q 'plaits/dsp/noise/dust.h' THIRD_PARTY.md \
  && pass "THIRD_PARTY.md names clocked_noise.h and dust.h" || fail "THIRD_PARTY.md must name plaits/dsp/noise/clocked_noise.h and plaits/dsp/noise/dust.h"

echo
if [ "${#FAILS[@]}" -eq 0 ]; then echo "ALL T15 CHECKS PASSED"; exit 0; fi
echo "${#FAILS[@]} T15 CHECK(S) FAILED:"; printf '  - %s\n' "${FAILS[@]}"; exit 1
