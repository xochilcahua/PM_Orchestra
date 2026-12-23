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
EVID=evidence/25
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
: >"$EVID/alias.txt"

ctest --test-dir "$BUILD" -R '^module\.drive$' --output-on-failure 2>&1 | tee "$EVID/ctest.txt"
if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest module.drive -> $EVID/ctest.txt"; else fail "ctest module.drive (see $EVID/ctest.txt)"; fi

"$ROOT/$BUILD/tests/test_module_drive" >"$ROOT/$BUILD/drive_test_log.txt" 2>&1 || true
grep '^BENCH drive ' "$ROOT/$BUILD/drive_test_log.txt" >"$EVID/bench.txt" || true
if grep -q '^BENCH drive ' "$EVID/bench.txt"; then pass "bench drive -> $EVID/bench.txt"; else fail "bench.txt missing the drive BENCH line"; fi
grep '^ALIAS ' "$ROOT/$BUILD/drive_test_log.txt" >"$EVID/alias.txt" || true
if [ "$(grep -c '^ALIAS ' "$EVID/alias.txt")" -eq 12 ]; then pass "alias.txt has 12 ALIAS lines"; else fail "alias.txt must have 12 ALIAS lines"; fi

"$ROOT/$BUILD/tests/t15_evidence_drive" "$ROOT/$EVID" || fail "drive evidence render"
for name in soft hard asymmetric westcoast_fold sine_fold rectifier bit_crush rate_crush bias_sweep soft_naive hard_naive asymmetric_naive westcoast_fold_naive sine_fold_naive rectifier_naive bit_crush_naive rate_crush_naive bias_sweep_naive; do
  base="$EVID/drive_$name"
  if [ -s "$base.wav" ] && "$ANALYZE" "$base.wav" --json "$base.json" --spectrogram "${base}_spectrogram.png" --min-level-db -140 >/dev/null 2>&1 \
     && [ -s "$base.json" ] && [ -s "${base}_spectrogram.png" ]; then
    pass "drive_$name evidence WAV+JSON+PNG"
  else
    fail "drive_$name evidence (pmo-analyze on $base.wav)"
  fi
done

for f in ADAA.h Wavefolders.h Rectifiers.h Saturators.h DCBlocker.h; do
  grep -q "$f" THIRD_PARTY.md && pass "THIRD_PARTY.md names $f" || fail "THIRD_PARTY.md must name $f"
done
grep -q 'distortion.h' THIRD_PARTY.md && grep -q 'distortion.cpp' THIRD_PARTY.md \
  && pass "THIRD_PARTY.md names distortion.h/.cpp" || fail "THIRD_PARTY.md must name distortion.h and distortion.cpp"
grep -q 'HalfRateFilter.h' THIRD_PARTY.md && pass "THIRD_PARTY.md names HalfRateFilter.h" || fail "THIRD_PARTY.md must name HalfRateFilter.h"
line="$(grep -i 'sst-waveshapers' THIRD_PARTY.md | head -1)"
if [ -n "$line" ] && grep -q 'dd12f31a5a9016c9895e52d1a00eee0e1eebe6ce' <<<"$line" && grep -q 'GPL-3.0-or-later' <<<"$line" && grep -q 'https://' <<<"$line"; then
  pass "THIRD_PARTY.md: sst-waveshapers"
else
  fail "THIRD_PARTY.md must have sst-waveshapers row with licence, https URL and commit dd12f31a5a9016c9895e52d1a00eee0e1eebe6ce"
fi
line="$(grep -i '^| vital' THIRD_PARTY.md | head -1)"
if [ -n "$line" ] && grep -q '636ca0ef517a4db087a6a08a6a8a5e704e21f836' <<<"$line" && grep -q 'GPL-3.0-or-later' <<<"$line" && grep -q 'https://' <<<"$line"; then
  pass "THIRD_PARTY.md: vital"
else
  fail "THIRD_PARTY.md must have vital row with licence, https URL and commit 636ca0ef517a4db087a6a08a6a8a5e704e21f836"
fi

echo
if [ "${#FAILS[@]}" -eq 0 ]; then echo "ALL T25 CHECKS PASSED"; exit 0; fi
echo "${#FAILS[@]} T25 CHECK(S) FAILED:"; printf '  - %s\n' "${FAILS[@]}"; exit 1
