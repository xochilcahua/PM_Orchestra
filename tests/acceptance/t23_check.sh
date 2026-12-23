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
EVID=evidence/23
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

check_filter() {
  echo "== filter -> $EVID =="
  ctest --test-dir "$BUILD" -R '^module\.filter$' --output-on-failure 2>&1 | tee -a "$EVID/ctest.txt"
  if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest module.filter -> $EVID/ctest.txt"; else fail "ctest module.filter (see $EVID/ctest.txt)"; fi
  "$ROOT/$BUILD/tests/test_module_filter" 2>&1 | grep '^BENCH filter ' >>"$EVID/bench.txt" || true
  if grep -q '^BENCH filter ' "$EVID/bench.txt"; then pass "bench filter -> $EVID/bench.txt"; else fail "bench.txt missing the filter BENCH line"; fi
  "$ROOT/$BUILD/tests/t15_evidence_filter" "$ROOT/$EVID" || { fail "filter evidence render"; return; }
  local base
  for base in filter_lp12_sweep filter_lp24_sweep filter_hp12_sweep filter_hp24_sweep filter_bp12_sweep filter_bp24_sweep filter_notch12_sweep filter_peak24_sweep filter_allpass12_sweep filter_bell12_sweep filter_lowshelf24_sweep filter_highshelf12_sweep; do
    if [ -s "$EVID/$base.wav" ] && "$ANALYZE" "$EVID/$base.wav" --json "$EVID/$base.json" --spectrogram "$EVID/${base}_spectrogram.png" >/dev/null 2>&1 \
       && [ -s "$EVID/$base.json" ] && [ -s "$EVID/${base}_spectrogram.png" ]; then
      pass "$base evidence WAV+JSON+PNG"
    else
      fail "$base evidence (pmo-analyze on $EVID/$base.wav)"
    fi
  done
  if [ -s "$EVID/filter_magnitude.txt" ]; then pass "filter_magnitude.txt"; else fail "filter_magnitude.txt missing"; fi
}

check_eq() {
  echo "== eq -> $EVID =="
  ctest --test-dir "$BUILD" -R '^module\.eq$' --output-on-failure 2>&1 | tee -a "$EVID/ctest.txt"
  if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest module.eq -> $EVID/ctest.txt"; else fail "ctest module.eq (see $EVID/ctest.txt)"; fi
  "$ROOT/$BUILD/tests/test_module_eq" 2>&1 | grep '^BENCH eq ' >>"$EVID/bench.txt" || true
  if grep -q '^BENCH eq ' "$EVID/bench.txt"; then pass "bench eq -> $EVID/bench.txt"; else fail "bench.txt missing the eq BENCH line"; fi
  "$ROOT/$BUILD/tests/t15_evidence_eq" "$ROOT/$EVID" || { fail "eq evidence render"; return; }
  local base
  for base in eq_boost eq_cut eq_flat; do
    if [ -s "$EVID/$base.wav" ] && "$ANALYZE" "$EVID/$base.wav" --json "$EVID/$base.json" --spectrogram "$EVID/${base}_spectrogram.png" >/dev/null 2>&1 \
       && [ -s "$EVID/$base.json" ] && [ -s "$EVID/${base}_spectrogram.png" ]; then
      pass "$base evidence WAV+JSON+PNG"
    else
      fail "$base evidence (pmo-analyze on $EVID/$base.wav)"
    fi
  done
  if [ -s "$EVID/eq_magnitude.txt" ]; then pass "eq_magnitude.txt"; else fail "eq_magnitude.txt missing"; fi
}

check_filter
check_eq

sst_line="$(grep 'sst-filters' THIRD_PARTY.md | head -1)"
if [ -n "$sst_line" ] && grep -q 'CytomicSVF\.h' <<<"$sst_line" && grep -q 'CytomicSVFQuadForm\.h' <<<"$sst_line" \
   && grep -q '67fcbae3888aabbd0dd52d4a6794d0d7faaa4038' <<<"$sst_line" && grep -q 'GPL-3.0' <<<"$sst_line" && grep -q 'https://' <<<"$sst_line"; then
  pass "THIRD_PARTY.md: sst-filters CytomicSVF.h and CytomicSVFQuadForm.h"
else
  fail "THIRD_PARTY.md must have one sst-filters row with CytomicSVF.h, CytomicSVFQuadForm.h, GPL-3.0, https URL and commit 67fcbae3888aabbd0dd52d4a6794d0d7faaa4038"
fi
eq_line="$(grep 'sst-effects' THIRD_PARTY.md | head -1)"
if [ -n "$eq_line" ] && grep -q 'EqNBandParametric\.h' <<<"$eq_line" \
   && grep -q '00ac1da5b18238f51a86dbbf4fe4a633510de0af' <<<"$eq_line" && grep -q 'GPL-3.0' <<<"$eq_line" && grep -q 'https://' <<<"$eq_line"; then
  pass "THIRD_PARTY.md: sst-effects EqNBandParametric.h"
else
  fail "THIRD_PARTY.md must have one sst-effects row with EqNBandParametric.h, GPL-3.0, https URL and commit 00ac1da5b18238f51a86dbbf4fe4a633510de0af"
fi

echo
if [ "${#FAILS[@]}" -eq 0 ]; then echo "ALL T23 CHECKS PASSED"; exit 0; fi
echo "${#FAILS[@]} T23 CHECK(S) FAILED:"; printf '  - %s\n' "${FAILS[@]}"; exit 1
