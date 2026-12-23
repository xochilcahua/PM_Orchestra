#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -u
set -o pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT" || exit 2
. "$ROOT/tests/acceptance/settings_env.sh"
EVID=evidence/9
mkdir -p "$EVID"
JSON_COMMIT=63cb52b1f142ff647d99042c0965cddb7fa6f1b7
SELECT='module_api|rig|patch_json'
TESTS="module_api module_api_gate module_api_registry module_api_registry_dup module_api_choice_options module_api_alloc rig rig_block_size rig_transport patch_json patch_json_edge"

FAILS=()
pass() { echo "PASS: $*"; }
fail() { echo "FAIL: $*"; FAILS+=("$*"); }
check() { local what="$1"; shift; if "$@"; then pass "$what"; else fail "$what"; fi; }

build_and_select() {
  local dir="$1" log="$2"; shift 2
  cmake -S . -B "$dir" -G Ninja -DCMAKE_BUILD_TYPE=Release "$@" >"$dir.log" 2>&1 &&
    cmake --build "$dir" >>"$dir.log" 2>&1 || { grep -E "error|Error|FAILED" "$dir.log" | head -30; tail -5 "$dir.log"; return 1; }
  ctest --test-dir "$dir" -R "$SELECT" --output-on-failure 2>&1 | tee "$log" || return 1
  local t
  for t in $TESTS; do
    grep -Eq " $t \.+ +Passed" "$log" || { echo "$t did not run and pass"; return 1; }
  done
}

mkdir -p build
DIR=build/t9
if build_and_select "$DIR" "$EVID/ctest.txt"; then
  pass "Release build and ctest -R \"$SELECT\""
  check "full test suite" ctest --test-dir "$DIR" --output-on-failure
else
  fail "Release build and ctest -R \"$SELECT\""
fi
if [ "$(uname -s)" = Darwin ] && arch -x86_64 /usr/bin/true 2>/dev/null; then
  check "x86_64 (Rosetta) build and ctest" \
    build_and_select build/t9-x86_64 "$EVID/ctest-x86_64.txt" -DCMAKE_OSX_ARCHITECTURES=x86_64
fi

rm -f "$EVID/one_pole.wav" "$EVID/bench.txt"
if [ -x "$DIR/tests/t9_rig_evidence" ] && "$DIR/tests/t9_rig_evidence" "$EVID" | tee "$EVID/bench.txt"; then
  pass "t9_rig_evidence ran"
else
  fail "t9_rig_evidence did not run"
fi
wav_ok() {
  [ -f "$EVID/one_pole.wav" ] && [ "$(head -c 4 "$EVID/one_pole.wav")" = RIFF ] &&
    [ "$(wc -c <"$EVID/one_pole.wav")" -gt 768000 ]
}
check "$EVID/one_pole.wav holds 1 s of audio" wav_ok
bench_ok() {
  [ -f "$EVID/bench.txt" ] &&
    [ "$(grep -Ec ': [0-9]+\.[0-9]+ ns per Lane per second of audio \(48000 Hz, block 16' "$EVID/bench.txt")" = 2 ]
}
check "$EVID/bench.txt has both forms" bench_ok

count() { find "tests/patch/fixtures/$1" -name '*.json' | wc -l; }
check "ten good Patch fixtures" [ "$(count good)" -eq 10 ]
check "at least 12 broken Patch fixtures" [ "$(count broken)" -ge 12 ]

third_party_ok() {
  grep -F 'nlohmann/json' THIRD_PARTY.md | grep -F "$JSON_COMMIT" | grep -F 'https://github.com/nlohmann/json' | grep -qF 'MIT'
}
check "THIRD_PARTY.md lists nlohmann/json with licence, URL and commit" third_party_ok
vendored_ok() {
  local f
  f="$(grep -lF "$JSON_COMMIT" third_party/*/VENDORED.txt 2>/dev/null | head -1)"
  [ -n "$f" ] && grep -qF 'https://github.com/nlohmann/json' "$f" && ls "$(dirname "$f")"/LICENSE* >/dev/null 2>&1
}
check "nlohmann/json is vendored with VENDORED.txt and its licence file" vendored_ok

echo
if [ "${#FAILS[@]}" -eq 0 ]; then echo "ALL T9 CHECKS PASSED"; exit 0; fi
echo "${#FAILS[@]} T9 CHECK(S) FAILED:"
printf '  - %s\n' "${FAILS[@]}"
exit 1
