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
EVID=evidence/26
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

echo "== chorus -> $EVID =="
ctest --test-dir "$BUILD" -R '^module\.chorus$' --output-on-failure 2>&1 | tee "$EVID/ctest.txt"
if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest module.chorus -> $EVID/ctest.txt"; else fail "ctest module.chorus (see $EVID/ctest.txt)"; fi
"$ROOT/$BUILD/tests/test_module_chorus" 2>&1 | grep '^BENCH chorus ' >"$EVID/bench.txt" || true
if grep -q '^BENCH chorus ' "$EVID/bench.txt"; then pass "bench chorus -> $EVID/bench.txt"; else fail "bench.txt missing the chorus BENCH line"; fi
"$ROOT/$BUILD/tests/t15_evidence_chorus" "$ROOT/$EVID" || fail "chorus evidence render"
for name in chorus ensemble flanger vibrato; do
  for src in saw noise; do
    wav="$EVID/${name}_${src}.wav"
    json="$EVID/${name}_${src}.json"
    png="$EVID/${name}_${src}_spectrogram.png"
    if [ -s "$wav" ] && "$ANALYZE" "$wav" --json "$json" --spectrogram "$png" >/dev/null 2>&1 \
       && [ -s "$json" ] && [ -s "$png" ]; then
      pass "${name}_${src} evidence WAV+JSON+PNG"
    else
      fail "${name}_${src} evidence (pmo-analyze on $wav)"
    fi
  done
done

for e in "DaisySP:2c72eaf9eac5fc0dca1919d65d606da907832618:MIT" \
         "eurorack:f4cfa7697095a28d292bff758beb51deb49b5a86:MIT"; do
  IFS=: read -r n c l <<<"$e"
  line="$(grep -i "$n" THIRD_PARTY.md | head -1)"
  if [ -n "$line" ] && grep -q "$c" <<<"$line" && grep -q "$l" <<<"$line" && grep -q 'https://' <<<"$line"; then
    pass "THIRD_PARTY.md: $n"; else fail "THIRD_PARTY.md must have one row for $n with licence $l, https URL and commit $c"; fi
done
grep -q 'Source/Effects/chorus.h' THIRD_PARTY.md && grep -q 'Source/Effects/flanger.h' THIRD_PARTY.md \
  && pass "THIRD_PARTY.md names DaisySP chorus.h and flanger.h" || fail "THIRD_PARTY.md must name Source/Effects/chorus.h and Source/Effects/flanger.h"
grep -q 'plaits/dsp/fx/ensemble.h' THIRD_PARTY.md && pass "THIRD_PARTY.md names plaits/dsp/fx/ensemble.h" || fail "THIRD_PARTY.md must name plaits/dsp/fx/ensemble.h"

echo
if [ "${#FAILS[@]}" -eq 0 ]; then echo "ALL T26 CHECKS PASSED"; exit 0; fi
echo "${#FAILS[@]} T26 CHECK(S) FAILED:"; printf '  - %s\n' "${FAILS[@]}"; exit 1
