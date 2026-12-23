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
EVID=evidence/31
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

ctest --test-dir "$BUILD" -R '^module\.compressor$' --output-on-failure 2>&1 | tee "$EVID/ctest.txt"
if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest module.compressor -> $EVID/ctest.txt"; else fail "ctest module.compressor (see $EVID/ctest.txt)"; fi

"$ROOT/$BUILD/tests/test_module_compressor" 2>&1 | grep '^BENCH compressor ' >"$EVID/bench.txt" || true
if grep -q '^BENCH compressor ' "$EVID/bench.txt"; then pass "bench compressor -> $EVID/bench.txt"; else fail "bench.txt missing the compressor BENCH line"; fi

"$ROOT/$BUILD/tests/t15_evidence_compressor" "$ROOT/$EVID" || fail "compressor evidence render"
for name in oneband_down threeband sidechain; do
  base="$EVID/compressor_$name"
  if [ -s "$base.wav" ] && "$ANALYZE" "$base.wav" --json "$base.json" --spectrogram "${base}_spectrogram.png" >/dev/null 2>&1 \
     && [ -s "$base.json" ] && [ -s "${base}_spectrogram.png" ]; then
    pass "compressor_$name evidence WAV+JSON+PNG"
  else
    fail "compressor_$name evidence (pmo-analyze on $base.wav)"
  fi
done
if [ -s "$EVID/static_curve.txt" ]; then pass "static curve text"; else fail "static_curve.txt missing"; fi

line="$(grep -i '^| vital' THIRD_PARTY.md | head -1)"
if [ -n "$line" ] && grep -q '636ca0ef517a4db087a6a08a6a8a5e704e21f836' <<<"$line" && grep -q 'GPL-3.0-or-later' <<<"$line" && grep -q 'https://' <<<"$line"; then
  pass "THIRD_PARTY.md: vital"
else
  fail "THIRD_PARTY.md must have vital row with licence, https URL and commit 636ca0ef517a4db087a6a08a6a8a5e704e21f836"
fi
grep -q 'effects/compressor.h' THIRD_PARTY.md && grep -q 'effects/compressor.cpp' THIRD_PARTY.md \
  && pass "THIRD_PARTY.md names effects/compressor.h/.cpp" || fail "THIRD_PARTY.md must name effects/compressor.h and effects/compressor.cpp"
grep -q 'linkwitz_riley_filter.h' THIRD_PARTY.md && grep -q 'linkwitz_riley_filter.cpp' THIRD_PARTY.md \
  && pass "THIRD_PARTY.md names linkwitz_riley_filter.h/.cpp" || fail "THIRD_PARTY.md must name linkwitz_riley_filter.h and linkwitz_riley_filter.cpp"

echo
if [ "${#FAILS[@]}" -eq 0 ]; then echo "ALL T31 CHECKS PASSED"; exit 0; fi
echo "${#FAILS[@]} T31 CHECK(S) FAILED:"; printf '  - %s\n' "${FAILS[@]}"; exit 1
