#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -u
set -o pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT" || exit 2
. "$ROOT/tests/acceptance/settings_env.sh"
EVID=evidence/7
mkdir -p "$EVID"

SIMDE_COMMIT=938298a5c7b05b5c216ad4b3bdb0dfae5faaaedd
DOCTEST_COMMIT=d44d4f6e66232d716af82f00a063759e9d0e50d6

FAILS=()
pass() { echo "PASS: $*"; }
fail() { echo "FAIL: $*"; FAILS+=("$*"); }

build_and_test() {
  local label="$1" dir="$2" log="$3"; shift 3
  {
    echo "== $label: configure, build, ctest (Release) =="
    echo "host: $(uname -srm)"
    cmake -S . -B "$dir" -G Ninja -DCMAKE_BUILD_TYPE=Release "$@" &&
      cmake --build "$dir" &&
      ctest --test-dir "$dir" --output-on-failure
  } 2>&1 | tee "$log"
  return "${PIPESTATUS[0]}"
}

OS="$(uname -s)"
HOST_ARCH="$(uname -m)"

if [ "$OS" = Darwin ]; then
  if build_and_test "arm64" build/t7-arm64 "$EVID/ctest-arm64.txt" -DCMAKE_OSX_ARCHITECTURES=arm64; then
    pass "arm64 Release build + ctest"
  else
    fail "arm64 Release build + ctest (see $EVID/ctest-arm64.txt)"
  fi
  if arch -x86_64 /usr/bin/true 2>/dev/null; then
    if build_and_test "x86_64 (Rosetta)" build/t7-x86_64 "$EVID/ctest-x86_64.txt" -DCMAKE_OSX_ARCHITECTURES=x86_64; then
      pass "x86_64 Release build + ctest"
    else
      fail "x86_64 Release build + ctest (see $EVID/ctest-x86_64.txt)"
    fi
  else
    fail "Rosetta is not available, cannot run the x86_64 build"
  fi
else
  if build_and_test "$HOST_ARCH" build/t7-host "$EVID/ctest-$HOST_ARCH.txt"; then
    pass "$HOST_ARCH Release build + ctest"
  else
    fail "$HOST_ARCH Release build + ctest"
  fi
fi

if [ -f THIRD_PARTY.md ]; then
  grep -q 'SIMDe' THIRD_PARTY.md && grep -q "$SIMDE_COMMIT" THIRD_PARTY.md \
    && pass "THIRD_PARTY.md lists SIMDe at $SIMDE_COMMIT" \
    || fail "THIRD_PARTY.md must list SIMDe at $SIMDE_COMMIT"
  grep -q 'doctest' THIRD_PARTY.md && grep -q "$DOCTEST_COMMIT" THIRD_PARTY.md \
    && pass "THIRD_PARTY.md lists doctest at $DOCTEST_COMMIT" \
    || fail "THIRD_PARTY.md must list doctest at $DOCTEST_COMMIT"
  grep -qi 'MIT' THIRD_PARTY.md && grep -q 'https://' THIRD_PARTY.md \
    && pass "THIRD_PARTY.md has licence and URL entries" \
    || fail "THIRD_PARTY.md must give licence (MIT) and URL for each entry"
else
  fail "THIRD_PARTY.md does not exist"
fi
for pair in "simde:$SIMDE_COMMIT" "doctest:$DOCTEST_COMMIT"; do
  name="${pair%%:*}"; commit="${pair##*:}"
  f="third_party/$name/VENDORED.txt"
  if [ -f "$f" ] && grep -q "$commit" "$f" && grep -q 'https://' "$f" && grep -qi 'licen' "$f"; then
    pass "$f has URL, commit and licence"
  else
    fail "$f must exist with URL, commit $commit and licence"
  fi
done

CI=.github/workflows/ci.yml
if [ -f "$CI" ]; then
  grep -q 'ubuntu-24.04' "$CI" && pass "ci.yml targets ubuntu-24.04" || fail "ci.yml must target ubuntu-24.04"
  grep -q 'workflow_dispatch' "$CI" && pass "ci.yml has workflow_dispatch" || fail "ci.yml needs workflow_dispatch"
  grep -Eq 'push:' "$CI" && grep -Eq 'main' "$CI" && pass "ci.yml triggers on push to main" || fail "ci.yml must trigger on push to main"
  grep -q 'ctest' "$CI" && pass "ci.yml runs ctest" || fail "ci.yml must run ctest"
else
  fail "$CI does not exist"
fi

for d in core modules third_party shell tools tests evidence; do
  [ -d "$d" ] && pass "folder $d/ exists" || fail "folder $d/ missing"
done
for d in modules shell tools; do
  [ -f "$d/README.md" ] && pass "$d/README.md exists" || fail "$d/README.md missing"
done
for h in lanes rng denormals; do
  [ -f "core/include/pmo/$h.h" ] && pass "core/include/pmo/$h.h exists" || fail "core/include/pmo/$h.h missing"
done

case "$HOST_ARCH" in
  arm64|aarch64)
    ARGS=(-DPMO_TEST_CONTRACT_ON=ON)
    [ "$OS" = Darwin ] && ARGS+=(-DCMAKE_OSX_ARCHITECTURES=arm64)
    LOG="$EVID/contract-on.txt"
    {
      echo "== contraction guard: lanes_filter built with -ffp-contract=on must FAIL =="
      cmake -S . -B build/t7-contract-on -G Ninja -DCMAKE_BUILD_TYPE=Release "${ARGS[@]}" &&
        cmake --build build/t7-contract-on
    } 2>&1 | tee "$LOG"
    if [ "${PIPESTATUS[0]}" -ne 0 ]; then
      fail "contraction guard: the contract-on configuration did not build (must build, then fail at test time)"
    else
      if ctest --test-dir build/t7-contract-on -R '^lanes_filter$' --output-on-failure 2>&1 | tee -a "$LOG"; then
        fail "contraction guard: lanes_filter PASSED with -ffp-contract=on (it must fail)"
      else
        pass "contraction guard: lanes_filter fails with -ffp-contract=on"
      fi
    fi
    ;;
  *) echo "SKIP: contraction guard needs an FMA host (arm64/aarch64); host is $HOST_ARCH" ;;
esac

echo
if [ "${#FAILS[@]}" -eq 0 ]; then
  echo "ALL T7 CHECKS PASSED"
  exit 0
fi
echo "${#FAILS[@]} T7 CHECK(S) FAILED:"
printf '  - %s\n' "${FAILS[@]}"
exit 1
