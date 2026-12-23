#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -u
set -o pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT" || exit 2
. "$ROOT/tests/acceptance/settings_env.sh"
EVID=evidence/11
mkdir -p "$EVID"

IMGUI_COMMIT=f1cc2ae15e53a861a874c3034aae6798fde194ab
NODEED_COMMIT=1e0e494f1a86885eb332ca518543108ccd88d13e
STB_COMMIT=21866938dc8288aec83f31bb02e655a0d3847cd7

FAILS=()
pass() { echo "PASS: $*"; }
fail() { echo "FAIL: $*"; FAILS+=("$*"); }

sha() { if command -v shasum >/dev/null; then shasum -a 256 "$1" | cut -d' ' -f1; else sha256sum "$1" | cut -d' ' -f1; fi; }

BUILD=build/t11
{
  echo "== gui_harness: configure, build, ctest -R gui_harness (Release) =="
  echo "host: $(uname -srm)"
  cmake -S . -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release &&
    cmake --build "$BUILD" &&
    ctest --test-dir "$BUILD" -R gui_harness --output-on-failure
} 2>&1 | tee "$EVID/ctest.txt"
if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "ctest -R gui_harness"; else fail "ctest -R gui_harness"; fi

if ctest --test-dir "$BUILD" --output-on-failure >"$EVID/ctest-all.txt" 2>&1; then
  pass "full ctest suite"; else fail "full ctest suite (see $EVID/ctest-all.txt)"; fi

PNG="$EVID/three-boxes.png"
GOLD=tests/gui/golden/three-boxes.png
check_png() {
  python3 -I - "$1" <<'PY'
import struct, sys
d = open(sys.argv[1], 'rb').read()
assert d[:8] == b'\x89PNG\r\n\x1a\n', 'bad signature'
assert d[12:16] == b'IHDR', 'no IHDR'
w, h = struct.unpack('>II', d[16:24])
print(f'{w}x{h}')
PY
}
for f in "$PNG" "$GOLD"; do
  if [ -f "$f" ]; then
    if dims="$(check_png "$f" 2>/dev/null)"; then
      [ "$dims" = "800x400" ] && pass "$f is a PNG, $dims" || fail "$f has size $dims, expected 800x400"
    else fail "$f is not a valid PNG"; fi
  else fail "$f missing"; fi
done
[ -f "$EVID/ctest.txt" ] && pass "$EVID/ctest.txt saved" || fail "$EVID/ctest.txt missing"

EXE="$BUILD/tests/gui/test_gui_harness_patchbay"
OUT="$BUILD/tests/gui/evidence/11/three-boxes.png"
if [ -x "$EXE" ]; then
  rm -f "$OUT"; "$EXE" >/dev/null 2>&1; h1=""; [ -f "$OUT" ] && h1="$(sha "$OUT")"
  rm -f "$OUT"; "$EXE" >/dev/null 2>&1; h2=""; [ -f "$OUT" ] && h2="$(sha "$OUT")"
  if [ -n "$h1" ] && [ "$h1" = "$h2" ]; then pass "three-boxes.png identical across two runs ($h1)"
  else fail "three-boxes.png differs across two runs ($h1 vs $h2)"; fi
else
  fail "$EXE not built"
fi

vend() {
  local f="$1/VENDORED.txt"
  if [ -f "$f" ] && grep -q "$2" "$f" && grep -q 'https://' "$f" && grep -qi 'licen' "$f"; then
    pass "$f has URL, commit and licence ($3)"
  else fail "$f must exist with URL, commit $2 and licence"; fi
}
vend third_party/imgui "$IMGUI_COMMIT" "Dear ImGui v1.92.9b"
vend third_party/imgui-node-editor "$NODEED_COMMIT" "imgui-node-editor v0.9.4"
STB_DIR=""
for d in third_party/stb third_party/stb_image_write; do [ -f "$d/VENDORED.txt" ] && STB_DIR="$d"; done
if [ -n "$STB_DIR" ]; then vend "$STB_DIR" "$STB_COMMIT" "stb_image_write"
else fail "stb_image_write VENDORED.txt not found (third_party/stb/ or third_party/stb_image_write/)"; fi

for pair in "Dear ImGui:$IMGUI_COMMIT" "imgui-node-editor:$NODEED_COMMIT"; do
  n="${pair%%:*}"; c="${pair##*:}"
  grep -q "$n" THIRD_PARTY.md && grep -q "$c" THIRD_PARTY.md \
    && pass "THIRD_PARTY.md lists $n at $c" || fail "THIRD_PARTY.md must list $n at $c"
done
grep -q 'stb_image_write' THIRD_PARTY.md && pass "THIRD_PARTY.md lists stb_image_write" \
  || fail "THIRD_PARTY.md must list stb_image_write"

for f in imgui_node_editor.cpp imgui_node_editor_api.cpp imgui_canvas.cpp crude_json.cpp imgui_node_editor.h; do
  [ -n "$(find third_party/imgui-node-editor -name "$f" 2>/dev/null | head -1)" ] \
    && pass "node editor source $f vendored" || fail "node editor source $f not found"
done
[ -n "$(find third_party/imgui -maxdepth 1 -name imgui.h | head -1)" ] && pass "imgui.h vendored" || fail "imgui.h not vendored"
[ -n "$(find third_party -iname '*test_engine*' | head -1)" ] \
  && fail "Dear ImGui Test Engine must not be vendored" || pass "no Dear ImGui Test Engine"
HARNESS_SRC="$(find shell/gui_harness tests/gui -type f \( -name '*.cpp' -o -name '*.h' -o -name 'CMakeLists.txt' \) 2>/dev/null)"
if [ -n "$HARNESS_SRC" ] && grep -Eli 'pugl|imgui_impl_|opengl|glfw|sdl' $HARNESS_SRC >/dev/null 2>&1; then
  fail "harness sources mention pugl/OpenGL/GLFW/SDL/imgui_impl_ (out of scope)"
else pass "harness has no window or OpenGL dependency"; fi
HDR="$(find shell tests -name patchbay_canvas.h 2>/dev/null | head -1)"
if [ -n "$HDR" ]; then
  grep -Eq 'imgui_node_editor|ax::NodeEditor|namespace ed' "$HDR" \
    && fail "$HDR leaks imgui-node-editor types" || pass "$HDR hides imgui-node-editor"
else fail "patchbay_canvas.h not found under shell/ or tests/"; fi

echo
if [ "${#FAILS[@]}" -eq 0 ]; then echo "ALL CHECKS PASSED"; exit 0; fi
echo "${#FAILS[@]} CHECK(S) FAILED:"; printf '  - %s\n' "${FAILS[@]}"; exit 1
