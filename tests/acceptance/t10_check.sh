#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -u
set -o pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT" || exit 2
. "$ROOT/tests/acceptance/settings_env.sh"
EVID=evidence/10
mkdir -p "$EVID"
BUILD="${PMO_T10_BUILD_DIR:-build/t10}"

CLAP_SHA=195b42a004144fab0b3cf95e9c067187d15365b7
WRAPPER_SHA=c3a2531a5e66572b4246fc64271e2103d0de37bb

CV_BASE=https://github.com/free-audio/clap-validator/releases/download/0.4.1
CV_ASSET_MAC_ARM=clap-validator-0.4.1-127-g152b982-macos-15-aarch64.zip
CV_SHA_MAC_ARM=719a0248ea431718bb7c92c8a0b9a78afa0bb23d692cf452e80973fe8b89282d
CV_ASSET_MAC_UNI=clap-validator-0.4.1-127-g152b982-macos-universal.zip
CV_SHA_MAC_UNI=bbec8cd7d18274e549d5d8c12ece3cec54be966129388dd2e742b9957f2ba9f1
CV_ASSET_LINUX=clap-validator-0.4.1-127-g152b982-ubuntu-22.04.zip
CV_SHA_LINUX=49edadcfb407ea0dd946ce418300e853fbd2660fa4b0d00e4f19ff8eef24ad90
CV_CACHE=.cache/clap-validator/0.4.1

PLUGIN_NAME="PM Orchestra"
COMPONENT_DEST="$HOME/Library/Audio/Plug-Ins/Components/$PLUGIN_NAME.component"
AU_INSTALLED_BY_US=0

FAILS=()
pass() { echo "PASS: $*"; }
fail() { echo "FAIL: $*"; FAILS+=("$*"); }
OS="$(uname -s)"
ARCH="$(uname -m)"
if [ "$OS" = Darwin ]; then SUFFIX=macos; else SUFFIX=linux; fi

cleanup() {
  if [ "$AU_INSTALLED_BY_US" = 1 ] && [ -d "$COMPONENT_DEST" ]; then
    rm -rf "$COMPONENT_DEST"
    echo "cleanup: removed $COMPONENT_DEST"
    killall -9 AudioComponentRegistrar >/dev/null 2>&1 || true
  fi
}
trap cleanup EXIT
trap 'exit 130' INT TERM

strip_ansi() { perl -pe 's/\e\[[0-9;]*[A-Za-z]//g'; }

find_artifact() { find -L "$BUILD" -name "$1" -not -path '*/CMakeFiles/*' "${@:2}" 2>/dev/null | head -n 1; }

if [ "${PMO_T10_SKIP_BUILD:-0}" != 1 ]; then
  ARGS=()
  [ "$OS" = Darwin ] && ARGS+=(-DCMAKE_OSX_ARCHITECTURES="$ARCH")
  {
    echo "== configure + build (Release) in $BUILD; host: $(uname -srm) =="
    cmake -S . -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release "${ARGS[@]}"
  } 2>&1 | tee "$EVID/build.txt"
  if [ "${PIPESTATUS[0]}" -ne 0 ]; then
    fail "configure failed (see $EVID/build.txt)"
  else
    if cmake --build "$BUILD" -- -k 0 2>&1 | tee -a "$EVID/build.txt"; [ "${PIPESTATUS[0]}" -eq 0 ]; then
      pass "full build succeeds (CLAP, VST3, AUv2 where applicable, standalone, tests)"
    else
      fail "build failed (see $EVID/build.txt); standalone needs ibtool/Xcode on macOS, see header"
    fi
  fi
fi

{
  echo "== ctest in $BUILD =="
  ctest --test-dir "$BUILD" --output-on-failure -V
} > "$EVID/ctest.txt" 2>&1
CTEST_RC=$?
tail -n 15 "$EVID/ctest.txt"
if [ "$CTEST_RC" -eq 0 ] && grep -q 'shell_entry' "$EVID/ctest.txt"; then
  pass "ctest passes, including shell_entry"
else
  fail "ctest failed or shell_entry did not run (see $EVID/ctest.txt)"
fi

CLAP="$(find_artifact "$PLUGIN_NAME.clap")"
VST3="$(find_artifact "$PLUGIN_NAME.vst3")"
COMPONENT=""
[ "$OS" = Darwin ] && COMPONENT="$(find_artifact "$PLUGIN_NAME.component")"
if [ "$OS" = Darwin ]; then
  STANDALONE="$(find_artifact "$PLUGIN_NAME.app")"
  [ -n "$STANDALONE" ] && STANDALONE="$STANDALONE/Contents/MacOS/$PLUGIN_NAME"
else
  STANDALONE="$(find_artifact "$PLUGIN_NAME" -type f -perm -u+x -not -path '*.clap/*' -not -path '*.vst3/*')"
fi

[ -n "$CLAP" ] && pass "built $CLAP" || fail "no '$PLUGIN_NAME.clap' under $BUILD"
[ -n "$VST3" ] && pass "built $VST3" || fail "no '$PLUGIN_NAME.vst3' under $BUILD"
if [ "$OS" = Darwin ]; then
  [ -n "$COMPONENT" ] && pass "built $COMPONENT" || fail "no '$PLUGIN_NAME.component' under $BUILD"
fi
if [ -n "$STANDALONE" ] && [ -x "$STANDALONE" ]; then
  pass "standalone built: $STANDALONE"
else
  fail "standalone target did not produce an executable (on macOS: '$PLUGIN_NAME.app'; ibtool needs Xcode)"
fi
if find -L "$BUILD" -name "*.appex" -not -path '*/CMakeFiles/*' 2>/dev/null | grep -q .; then
  fail "an AUv3 .appex was built; AUv3 is out of scope"
else
  pass "no AUv3 artifact"
fi

if [ -n "$CLAP" ]; then
  if [ -d "$CLAP" ]; then CLAP_BIN="$CLAP/Contents/MacOS/$PLUGIN_NAME"; else CLAP_BIN="$CLAP"; fi
  TESTBIN="$(find_artifact test_shell_entry -type f)"
  if [ -n "$TESTBIN" ] && [ -f "$CLAP_BIN" ]; then
    if PMO_CLAP_BINARY="$ROOT/$CLAP_BIN" "$TESTBIN" 2>&1 | tee "$EVID/clap-dlopen.txt" | tail -n 4; then
      pass "test_shell_entry passes against the dlopen'ed .clap"
    else
      fail "test_shell_entry fails against the dlopen'ed .clap (see $EVID/clap-dlopen.txt)"
    fi
  else
    fail "cannot run the dlopen check: test_shell_entry=[$TESTBIN] clap binary=[$CLAP_BIN]"
  fi
fi

sha256_of() { if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1" | cut -d' ' -f1; else shasum -a 256 "$1" | cut -d' ' -f1; fi; }

CV=""
fetch_clap_validator() {
  local asset sha
  case "$OS-$ARCH" in
    Darwin-arm64) asset=$CV_ASSET_MAC_ARM; sha=$CV_SHA_MAC_ARM ;;
    Darwin-x86_64) asset=$CV_ASSET_MAC_UNI; sha=$CV_SHA_MAC_UNI ;;
    Linux-x86_64) asset=$CV_ASSET_LINUX; sha=$CV_SHA_LINUX ;;
    *) echo "no clap-validator 0.4.1 asset for $OS-$ARCH"; return 1 ;;
  esac
  local dir="$CV_CACHE/$asset.d"
  if [ ! -x "$dir/clap-validator" ]; then
    mkdir -p "$dir" || return 1
    curl -fsSL -o "$dir/$asset" "$CV_BASE/$asset" || { echo "download failed: $CV_BASE/$asset"; return 1; }
    local got; got="$(sha256_of "$dir/$asset")"
    if [ "$got" != "$sha" ]; then
      echo "SHA-256 mismatch for $asset: expected $sha, got $got"
      rm -f "$dir/$asset"
      return 1
    fi
    ( cd "$dir" && unzip -o -q "$asset" && tar xzf ./*.tar.gz ) || return 1
    [ "$OS" = Darwin ] && xattr -d com.apple.quarantine "$dir/clap-validator" 2>/dev/null
    chmod +x "$dir/clap-validator"
  fi
  CV="$dir/clap-validator"
  "$CV" --version | grep -q 'clap-validator 0.4.1' || { echo "binary is not clap-validator 0.4.1"; return 1; }
}

if fetch_clap_validator; then
  pass "clap-validator 0.4.1 available ($CV, SHA-256 verified)"
  if [ -n "$CLAP" ]; then
    "$CV" validate "$CLAP" 2>&1 | strip_ansi > "$EVID/clap-validator-$SUFFIX.txt"
    CV_RC=${PIPESTATUS[0]}
    tail -n 3 "$EVID/clap-validator-$SUFFIX.txt"
    SUMMARY="$(grep -E '^[0-9]+ tests run, ' "$EVID/clap-validator-$SUFFIX.txt" | tail -n 1)"
    FAILED="$(echo "$SUMMARY" | sed -n 's/.* \([0-9][0-9]*\) failed.*/\1/p')"
    PASSED="$(echo "$SUMMARY" | sed -n 's/.* \([0-9][0-9]*\) passed.*/\1/p')"
    if [ "$CV_RC" -eq 0 ] && [ "$FAILED" = 0 ] && [ -n "$PASSED" ] && [ "$PASSED" -gt 0 ]; then
      pass "clap-validator: 0 failures ($SUMMARY)"
    else
      fail "clap-validator: failures or unparsable result [rc=$CV_RC summary='$SUMMARY'] (see $EVID/clap-validator-$SUFFIX.txt)"
    fi
  else
    fail "clap-validator not run: no .clap built"
  fi
else
  fail "could not obtain clap-validator 0.4.1"
fi

VALIDATOR=""
find_validator() { find -L "$BUILD/validator-build" -name validator -type f -perm -u+x 2>/dev/null | head -n 1; }
build_vst3_validator() {
  VALIDATOR="$(find_validator)"
  [ -n "$VALIDATOR" ] && return 0
  if [ "$OS" = Darwin ]; then
    local sdk; sdk="$(find -L "$BUILD/cpm" "$BUILD/_deps" -maxdepth 2 -type d -name 'vst3sdk*' 2>/dev/null | head -n 1)"
    [ -n "$sdk" ] || { echo "VST3 SDK source dir not found under $BUILD"; return 1; }
    local out="$ROOT/$BUILD/validator-build"
    ( cd "$sdk" && XCODE_VERSION=15 cmake -DXCODE_VERSION=15 -DCMAKE_BUILD_TYPE=Debug -GNinja \
        -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DSMTG_ADD_VSTGUI=OFF -DSMTG_ADD_VST3_PLUGINS_SAMPLES=OFF \
        -DSMTG_ADD_VST3_HOSTING_SAMPLES=OFF -DSMTG_ENABLE_VSTGUI_SUPPORT=OFF \
        -DSMTG_ENABLE_VST3_PLUGIN_EXAMPLES=OFF -DSMTG_ENABLE_VST3_HOSTING_EXAMPLES=OFF -B "$out" &&
      cmake --build "$out" --config Debug --target validator ) >> "$EVID/vst3-validator-build.txt" 2>&1
  else
    cmake --build "$BUILD" --target vst3_validator >> "$EVID/vst3-validator-build.txt" 2>&1
  fi
  VALIDATOR="$(find_validator)"
  [ -n "$VALIDATOR" ]
}
: > "$EVID/vst3-validator-build.txt"
if [ -n "$VST3" ]; then
  if build_vst3_validator; then
    pass "VST3 validator built ($VALIDATOR)"
    "$VALIDATOR" "$VST3" > "$EVID/vst3-validator-$SUFFIX.txt" 2>&1
    V_RC=$?
    tail -n 3 "$EVID/vst3-validator-$SUFFIX.txt"
    RES="$(grep -E '^Result: [0-9]+ tests passed, [0-9]+ tests failed' "$EVID/vst3-validator-$SUFFIX.txt" | tail -n 1)"
    V_FAILED="$(echo "$RES" | sed -n 's/.*passed, \([0-9][0-9]*\) tests failed.*/\1/p')"
    V_PASSED="$(echo "$RES" | sed -n 's/^Result: \([0-9][0-9]*\) tests passed.*/\1/p')"
    if [ "$V_RC" -eq 0 ] && [ "$V_FAILED" = 0 ] && [ -n "$V_PASSED" ] && [ "$V_PASSED" -gt 0 ]; then
      pass "VST3 validator: 0 failures ($RES)"
    else
      fail "VST3 validator: failures or unparsable result [rc=$V_RC '$RES'] (see $EVID/vst3-validator-$SUFFIX.txt)"
    fi
  else
    fail "could not build the VST3 validator (see $EVID/vst3-validator-build.txt)"
  fi
else
  fail "VST3 validator not run: no .vst3 built"
fi

README=shell/README.md
SUBTYPE=""; MANUF=""
if [ -f "$README" ]; then
  SUBTYPE="$(sed -n 's/^.*[Ss]ubtype[^`]*`\([^`][^`][^`][^`]\)`.*$/\1/p' "$README" | head -n 1)"
  MANUF="$(sed -n 's/^.*[Mm]anufacturer[^`]*`\([^`][^`][^`][^`]\)`.*$/\1/p' "$README" | head -n 1)"
fi
if [ ${#SUBTYPE} -eq 4 ] && [ ${#MANUF} -eq 4 ]; then
  pass "shell/README.md records AU subtype '$SUBTYPE' and manufacturer '$MANUF'"
else
  fail "shell/README.md must record 'AU subtype: \`Xxxx\`' and 'AU manufacturer: \`Xxxx\`' (4 characters each)"
fi
if echo "$MANUF" | grep -q '[A-Z]'; then pass "manufacturer code has an uppercase letter"; else fail "manufacturer code must contain an uppercase letter"; fi

if [ "$OS" = Darwin ]; then
  if [ -n "$COMPONENT" ] && [ ${#SUBTYPE} -eq 4 ] && [ ${#MANUF} -eq 4 ]; then
    PL="$COMPONENT/Contents/Info.plist"
    p_type="$(/usr/libexec/PlistBuddy -c "Print :AudioComponents:0:type" "$PL" 2>/dev/null)"
    p_sub="$(/usr/libexec/PlistBuddy -c "Print :AudioComponents:0:subtype" "$PL" 2>/dev/null)"
    p_man="$(/usr/libexec/PlistBuddy -c "Print :AudioComponents:0:manufacturer" "$PL" 2>/dev/null)"
    if [ "$p_type" = aumu ] && [ "$p_sub" = "$SUBTYPE" ] && [ "$p_man" = "$MANUF" ]; then
      pass "component Info.plist: type aumu, subtype $p_sub, manufacturer $p_man match shell/README.md"
    else
      fail "component Info.plist has type='$p_type' subtype='$p_sub' manufacturer='$p_man'; expected aumu/$SUBTYPE/$MANUF"
    fi

    if [ -e "$COMPONENT_DEST" ]; then
      fail "$COMPONENT_DEST already exists; this script will not overwrite or delete it. Remove it and re-run."
    else
      mkdir -p "$(dirname "$COMPONENT_DEST")"
      cp -R "$COMPONENT" "$COMPONENT_DEST" && AU_INSTALLED_BY_US=1
      killall -9 AudioComponentRegistrar >/dev/null 2>&1 || true
      sleep 1
      auval -strict -v aumu "$SUBTYPE" "$MANUF" > "$EVID/auval.txt" 2>&1
      AU_RC=$?
      tail -n 4 "$EVID/auval.txt"
      if [ "$AU_RC" -eq 0 ] && grep -q 'AU VALIDATION SUCCEEDED' "$EVID/auval.txt"; then
        pass "auval -strict: AU VALIDATION SUCCEEDED"
      else
        fail "auval -strict did not succeed [rc=$AU_RC] (see $EVID/auval.txt)"
      fi
      cleanup
      AU_INSTALLED_BY_US=0
      [ ! -e "$COMPONENT_DEST" ] && pass "installed component removed again" || fail "could not remove $COMPONENT_DEST"
    fi
  else
    fail "auval not run: component or AU codes missing"
  fi

  for b in "$CLAP" "$VST3" "$COMPONENT"; do
    [ -n "$b" ] || continue
    if codesign --verify --deep --strict "$b" 2>/dev/null; then
      pass "signature verifies: $b"
    else
      fail "signature does not verify (run codesign --force --deep -s - after build): $b"
    fi
  done
else
  echo "SKIP: auval and codesign checks are macOS only"
fi

TP=THIRD_PARTY.md
grep -q 'CLAP' "$TP" && grep -q "$CLAP_SHA" "$TP" && pass "THIRD_PARTY.md lists CLAP at $CLAP_SHA" || fail "THIRD_PARTY.md must list CLAP at $CLAP_SHA"
grep -q 'clap-wrapper' "$TP" && grep -q "$WRAPPER_SHA" "$TP" && pass "THIRD_PARTY.md lists clap-wrapper at $WRAPPER_SHA" || fail "THIRD_PARTY.md must list clap-wrapper at $WRAPPER_SHA"
if grep -i 'VST3' "$TP" | grep -Eq '[0-9a-f]{40}'; then
  pass "THIRD_PARTY.md lists the VST3 SDK with an exact commit"
else
  fail "THIRD_PARTY.md must list the VST3 SDK with the exact 40-hex commit clap-wrapper fetches"
fi
grep -qi 'AudioUnitSDK' "$TP" && pass "THIRD_PARTY.md lists the AudioUnitSDK" || fail "THIRD_PARTY.md must list the AudioUnitSDK (fetched by clap-wrapper)"
grep -i 'VST3\|AudioUnitSDK\|clap-wrapper' "$TP" | grep -Eqi 'MIT|Apache' && pass "THIRD_PARTY.md gives licences for them" || fail "THIRD_PARTY.md must give licences (MIT / Apache-2.0)"

CMAKE_FILES="$(find . -path ./build -prune -o -path ./.worktrees -prune -o -path ./.cache -prune -o -path ./third_party -prune -o \( -name CMakeLists.txt -o -name '*.cmake' \) -print 2>/dev/null)"
for pair in "CLAP:$CLAP_SHA" "clap-wrapper:$WRAPPER_SHA"; do
  if echo "$CMAKE_FILES" | xargs grep -l "${pair##*:}" >/dev/null 2>&1; then
    pass "CMake pins ${pair%%:*} at ${pair##*:}"
  else
    fail "CMake must pin ${pair%%:*} at ${pair##*:} (FetchContent GIT_TAG)"
  fi
done
echo "$CMAKE_FILES" | xargs grep -l 'make_clapfirst_plugins' >/dev/null 2>&1 \
  && pass "CMake uses make_clapfirst_plugins()" || fail "CMake must call make_clapfirst_plugins()"
echo "$CMAKE_FILES" | xargs grep -i 'aumu' >/dev/null 2>&1 \
  && pass "AUv2 instrument type aumu configured" || fail "AUV2_INSTRUMENT_TYPE must be aumu"

CI=.github/workflows/ci.yml
if [ -f "$CI" ]; then
  grep -q 'ubuntu-24.04' "$CI" && pass "ci.yml targets ubuntu-24.04" || fail "ci.yml must target ubuntu-24.04"
  for pkg in libx11-dev libxext-dev libxrandr-dev libxcursor-dev libgl-dev libasound2-dev; do
    grep -q "$pkg" "$CI" && pass "ci.yml installs $pkg" || fail "ci.yml must install $pkg"
  done
  grep -q "$CV_SHA_LINUX" "$CI" && pass "ci.yml checks the clap-validator Linux SHA-256" || fail "ci.yml must check SHA-256 $CV_SHA_LINUX"
  grep -q '0\.4\.1' "$CI" && grep -q 'clap-validator' "$CI" && pass "ci.yml uses clap-validator 0.4.1" || fail "ci.yml must download clap-validator 0.4.1"
  grep -Eq 'sha256sum|shasum' "$CI" && pass "ci.yml verifies the checksum" || fail "ci.yml must verify the checksum"
  grep -q 'vst3_validator' "$CI" && pass "ci.yml builds the VST3 validator" || fail "ci.yml must build vst3_validator"
  grep -q 'validate' "$CI" && pass "ci.yml runs clap-validator validate" || fail "ci.yml must run 'clap-validator validate'"
  grep -q 'ctest' "$CI" && grep -q 'workflow_dispatch' "$CI" && pass "ci.yml keeps ctest and workflow_dispatch" || fail "ci.yml must keep ctest and workflow_dispatch"
else
  fail "$CI does not exist"
fi

echo
if [ "${#FAILS[@]}" -eq 0 ]; then
  echo "ALL T10 CHECKS PASSED"
  exit 0
fi
echo "${#FAILS[@]} T10 CHECK(S) FAILED:"
printf '  - %s\n' "${FAILS[@]}"
exit 1
