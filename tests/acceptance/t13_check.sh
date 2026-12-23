#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -u
set -o pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT" || exit 2
. "$ROOT/tests/acceptance/settings_env.sh"
PARTS="${*:-1 2 3}"
DIR=build/t13
FIX=tests/engine/fixtures
RENDER="$DIR/tools/pmo-render"
RENDER_TEST="$DIR/tools/pmo-render-test"
ANALYZE="$DIR/tools/pmo-analyze"
FAILS=()
pass() { echo "PASS: $*"; }
fail() { echo "FAIL: $*"; FAILS+=("$*"); }
check() { local what="$1"; shift; if "$@"; then pass "$what"; else fail "$what"; fi; }
sha() { if command -v sha256sum >/dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1; }
run_tests() {
  local select="$1" log="$2"
  { uname -srm; ctest --test-dir "$DIR" -R "$select" --no-tests=error --output-on-failure; } 2>&1 | tee "$log" | tail -25
  return "${PIPESTATUS[0]}"
}
render_and_analyze() {
  local out="$1"; shift
  "$RENDER_TEST" "$@" --out "$out.wav" && "$ANALYZE" "$out.wav" --json "$out.json" --spectrogram "$out.png"
}

mkdir -p build evidence/13 evidence/39 evidence/40
TMP="$(mktemp -d)" || exit 2
trap 'rm -rf "${TMP:?}"' EXIT
cmake -S . -B "$DIR" -G Ninja -DCMAKE_BUILD_TYPE=Release >"$TMP/configure.log" 2>&1 || { tail -20 "$TMP/configure.log"; fail "configure"; }
cmake --build "$DIR" -- -k 0 >"$TMP/build.log" 2>&1 || { grep -E 'error|FAILED' "$TMP/build.log" | head -20; fail "build"; }

hash_run() {
  "$1" "$FIX/noise.json" --seconds 10 --rate 48000 --seed "$3" --out "$TMP/$2-$3.wav" || return 1
  echo "$(sha "$TMP/$2-$3.wav")  $2 seed $3" >>evidence/13/hashes.txt
}
distinct_hashes() { grep "$1" evidence/13/hashes.txt | cut -d' ' -f1 | sort -u | wc -l; }

part1() {
  local E=evidence/13 want=4
  check "part 1: ctest -R engine" run_tests engine "$E/ctest.txt"

  "$RENDER_TEST" "$FIX/noise.json" --seconds 2 --seed 7 --out "$TMP/in.wav"
  check "part 1: pmo-render writes a WAV" "$RENDER" "$FIX/pass_through.json" --in "$TMP/in.wav" --seconds 10 --rate 48000 \
    --seed 1 --tempo 120 --out "$E/example.wav"
  { echo "pmo-render $FIX/pass_through.json --in in.wav --seconds 10 --rate 48000 --seed 1 --tempo 120 --out example.wav"
    "$ANALYZE" "$E/example.wav"; } >"$E/example.txt"
  "$RENDER" "$FIX/pass_through.json" --seconds 60 --bench | tee "$E/bench.txt"
  check "part 1: bench line" grep -Eq '^bench: [0-9.eE+-]+ s CPU per second of audio' "$E/bench.txt"

  : >"$E/hashes.txt"
  for seed in 1 1 1 2; do hash_run "$RENDER_TEST" "$(uname -m)" "$seed"; done
  if [ "$(uname -s)" = Darwin ]; then
    want=6
    if cmake -S . -B build/t13-x86_64 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=x86_64 >"$TMP/x86.log" 2>&1 &&
      cmake --build build/t13-x86_64 --target pmo-render-test >>"$TMP/x86.log" 2>&1; then
      for seed in 1 2; do hash_run build/t13-x86_64/tools/pmo-render-test x86_64 "$seed"; done
    else
      tail -20 "$TMP/x86.log"
      fail "part 1: x86_64 build"
    fi
  fi
  cat "$E/hashes.txt"
  check "part 1: $want hashes" [ "$(wc -l <"$E/hashes.txt")" -eq "$want" ]
  check "part 1: one hash for seed 1" [ "$(distinct_hashes 'seed 1$')" -eq 1 ]
  check "part 1: one hash for seed 2" [ "$(distinct_hashes 'seed 2$')" -eq 1 ]
  check "part 1: seeds 1 and 2 differ" [ "$(distinct_hashes seed)" -eq 2 ]
}

part2() {
  local E=evidence/39
  export PMO_EVIDENCE_DIR="$TMP"
  check "part 2: ctest -R rate_class" run_tests rate_class "$E/ctest.txt"
  unset PMO_EVIDENCE_DIR
  check "part 2: a new latency table" cp "$TMP/latency.txt" "$E/latency.txt"
  check "part 2: latency table has 126 rows" [ "$(grep -Ec '(eco|normal|high) ' "$E/latency.txt")" -eq 126 ]
  for cls in eco normal high; do
    check "part 2: 440 Hz in $cls" render_and_analyze "$E/sine_440_$cls" "$FIX/sine_440.json" --seconds 2 --rate 48000 --rate-class "$cls"
  done
  check "part 2: 30 kHz in high" render_and_analyze "$E/tone_30k_high" "$FIX/tone_30k.json" --seconds 2 --rate 48000 --rate-class high
  check "part 2: THIRD_PARTY.md lists HalfRateFilter" grep -q 'HalfRateFilter' THIRD_PARTY.md
}

part3() {
  local E=evidence/40 H=core/include/pmo/dsp/safety_limiter.h row
  check "part 3: ctest -R safety" run_tests safety "$E/ctest.txt"
  sed 's/"format": 1,/"format": 1, "settings": {"safety_limiter": false},/' "$FIX/blow_up.json" >"$TMP/off.json"
  check "part 3: blow-up with the limiter" render_and_analyze "$E/blow_up_limiter_on" "$FIX/blow_up.json" --seconds 5 --rate 48000
  check "part 3: blow-up without the limiter" render_and_analyze "$E/blow_up_limiter_off" "$TMP/off.json" --seconds 5 --rate 48000
  row="$(grep -i 'stmlib' THIRD_PARTY.md | grep 'dsp/limiter.h' | grep 'dsp/dsp.h')"
  for want in MIT https://github.com/pichenettes/stmlib d18def816c51d1da0c108236928b2bbd25c17481; do
    check "part 3: THIRD_PARTY.md stmlib row has $want" grep -qF "$want" <<<"$row"
  done
  check "part 3: the limiter keeps the original copyright" grep -q 'Copyright .*Gillet' "$H"
  check "part 3: the limiter keeps the MIT licence text" grep -q 'Permission is hereby granted, free of charge' "$H"
}

for part in $PARTS; do "part$part"; done
echo
if [ "${#FAILS[@]}" -eq 0 ]; then echo "ALL T13 CHECKS PASSED (parts: $PARTS)"; exit 0; fi
echo "${#FAILS[@]} T13 CHECK(S) FAILED:"
printf '  - %s\n' "${FAILS[@]}"
exit 1
