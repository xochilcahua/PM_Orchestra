#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -u
set -o pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT" || exit 2
. "$ROOT/tests/acceptance/settings_env.sh"
mkdir -p evidence/14 evidence/41
FAILS=()
pass() { echo "PASS: $*"; }
fail() { echo "FAIL: $*"; FAILS+=("$*"); }

BUILD=build/t14
{
  echo "== Release build, ctest -R patchbay =="
  echo "host: $(uname -srm)"
  cmake -S . -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release &&
    cmake --build "$BUILD" &&
    ctest --test-dir "$BUILD" -R patchbay --output-on-failure
} 2>&1 | tee evidence/14/ctest.txt
if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest -R patchbay"; else fail "ctest -R patchbay"; fi

{
  echo "== ctest -R controlbay =="
  echo "host: $(uname -srm)"
  ctest --test-dir "$BUILD" -R controlbay --output-on-failure
} 2>&1 | tee evidence/41/ctest.txt
if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest -R controlbay"; else fail "ctest -R controlbay"; fi

if ctest --test-dir "$BUILD" 2>&1 | tee evidence/14/ctest-all.txt | tail -3 | grep -q "100% tests passed"; then
  pass "full ctest"
else
  fail "full ctest"
fi

ASAN=build/t14-asan
{
  cmake -S . -B "$ASAN" -G Ninja -DCMAKE_BUILD_TYPE=Debug \
    -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
    -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined" &&
    cmake --build "$ASAN" --target test_patchbay_ui test_controlbay_ui test_gui_harness_followups test_param_map &&
    ctest --test-dir "$ASAN" -R "patchbay_ui|controlbay_ui|followups|param_map" --output-on-failure
} 2>&1 | tee evidence/14/asan.txt
if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "address and undefined sanitizers"; else fail "sanitizers"; fi

for f in "$BUILD/tests/evidence/14/after-cables.png" "$BUILD/tests/evidence/14/after-amount.png" \
         "$BUILD/tests/evidence/14/after-save.png" "$BUILD/tests/evidence/14/fine-parameter.png" \
         "$BUILD/tests/evidence/41/patchbay-menu.png" "$BUILD/tests/evidence/41/controlbay.png" \
         tests/ui/golden/loaded.png tests/ui/golden/patchbay-menu.png tests/ui/golden/controlbay.png \
         tests/ui/expected/patchbay_session.json tests/ui/expected/controlbay_session.json; do
  if [ -s "$f" ]; then pass "$f exists"; else fail "$f missing"; fi
done

if grep -rnE '^\s*//|\s//\s' shell/ui tests/ui core/include/pmo/param_map.h | grep -v SPDX | grep -q .; then
  fail "comments in first-party files"
else
  pass "no comments in first-party files"
fi

if [ ${#FAILS[@]} -ne 0 ]; then
  printf 'FAILED: %s\n' "${FAILS[@]}"
  exit 1
fi
echo "ALL CHECKS PASSED"
