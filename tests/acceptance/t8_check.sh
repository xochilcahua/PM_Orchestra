#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -u
set -o pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT" || exit 2
. "$ROOT/tests/acceptance/settings_env.sh"
EVID=evidence/8
mkdir -p "$EVID"
BUILD=build/t8

STB_COMMIT=21866938dc8288aec83f31bb02e655a0d3847cd7

FAILS=()
pass() { echo "PASS: $*"; }
fail() { echo "FAIL: $*"; FAILS+=("$*"); }

{
  echo "== configure, build, ctest -R analyze (Release) =="
  echo "host: $(uname -srm)"
  ARGS=()
  [ "$(uname -s)" = Darwin ] && ARGS+=(-DCMAKE_OSX_ARCHITECTURES="$(uname -m)")
  cmake -S . -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release "${ARGS[@]}" &&
    cmake --build "$BUILD" &&
    ctest --test-dir "$BUILD" -R analyze --output-on-failure
} 2>&1 | tee "$EVID/ctest.txt"
if [ "${PIPESTATUS[0]}" -eq 0 ]; then pass "build + ctest -R analyze"; else fail "build + ctest -R analyze (see $EVID/ctest.txt)"; fi

EXE="$BUILD/tools/pmo-analyze"
if [ ! -x "$EXE" ]; then fail "$EXE does not exist (CLI must be built to <build>/tools/pmo-analyze)"; fi

WAV="$EVID/test.wav"; JSON="$EVID/analysis.json"; PNG="$EVID/spectrogram.png"
python3 tests/acceptance/make_t8_wav.py "$WAV" && pass "generated $WAV" || fail "could not generate $WAV"
if [ -x "$EXE" ]; then
  if "$EXE" "$WAV" --json "$JSON" --spectrogram "$PNG"; then pass "pmo-analyze ran on $WAV"; else fail "pmo-analyze failed on $WAV"; fi
  [ -s "$JSON" ] && pass "$JSON written" || fail "$JSON missing or empty"
  [ -s "$PNG" ]  && pass "$PNG written"  || fail "$PNG missing or empty"

  if python3 - "$JSON" <<'PY'
import json, math, sys
d = json.load(open(sys.argv[1]))
errs = []
def need(c, msg):
    if not c: errs.append(msg)
def cents(a, b): return 1200 * math.log2(a / b)
try:
    need(d["sample_rate"] == 48000, "sample_rate")
    need(d["num_channels"] == 1, "num_channels")
    need(d["num_frames"] == 1000 + 96000, "num_frames")
    c = d["channels"][0]
    need(c["index"] == 0, "index")
    for k in ("nan_count", "pos_inf_count", "neg_inf_count", "denormal_count"):
        need(c[k] == 0, k + " should be 0")
    for k in ("first_nan", "first_pos_inf", "first_neg_inf", "first_denormal"):
        need(c[k] is None, k + " should be null")
    need(c["silent"] is False, "silent should be false")
    need(c["onset_sample"] is not None and abs(c["onset_sample"] - 1000) <= 1, "onset_sample 1000 +- 1")
    need(c["f0_hz"] is not None and abs(cents(c["f0_hz"], 440.0)) <= 0.1, "f0 440 Hz +- 0.1 cent")
    need(abs(c["dc_mean"]) <= 1e-4, "dc_mean ~ 0")
    need(abs(c["peak"] - 0.5) < 0.06, "peak near 0.5")
    need(0.30 < c["rms"] < 0.36, "rms plausible")
    need(c["alias_db"] is not None, "alias_db present")
    peaks = c["peaks"]
    p440 = [p for p in peaks if abs(cents(p["freq_hz"], 440.0)) <= 0.1]
    p1320 = [p for p in peaks if abs(cents(p["freq_hz"], 1320.0)) <= 5.0]
    need(len(p440) == 1, "one peak at 440 Hz +- 0.1 cent")
    need(len(p1320) == 1, "one peak at 1320 Hz")
    if p440: need(abs(p440[0]["level_db"] - (-6.0206)) <= 0.1, "440 Hz level -6.02 dB +- 0.1")
    if p1320:
        t = p1320[0]["t60_s"]
        need(t is not None and abs(t - 1.0) <= 0.02, "1320 Hz T60 1.0 s +- 2%% (got %r)" % (t,))
    fr = [p["freq_hz"] for p in peaks]
    need(fr == sorted(fr), "peaks sorted by frequency")
except Exception as e:
    errs.append("exception: %r" % (e,))
for e in errs: print("  JSON check failed:", e)
sys.exit(1 if errs else 0)
PY
  then pass "JSON values are correct"; else fail "JSON values are wrong"; fi

  "$EXE" "$WAV" --json "$EVID/.again.json" --spectrogram "$EVID/.again.png"
  cmp -s "$JSON" "$EVID/.again.json" && pass "JSON is byte-identical across runs" || fail "JSON differs between runs"
  cmp -s "$PNG" "$EVID/.again.png"   && pass "PNG is byte-identical across runs"  || fail "PNG differs between runs"
  rm -f "$EVID/.again.json" "$EVID/.again.png"

  if python3 - "$PNG" <<'PY'
import struct, sys, zlib
b = open(sys.argv[1], "rb").read()
errs = []
if b[:8] != b"\x89PNG\r\n\x1a\n": errs.append("bad signature")
pos, idat, ihdr, iend = 8, b"", None, False
while pos < len(b):
    n, t = struct.unpack(">I4s", b[pos:pos+8]); body = b[pos+8:pos+8+n]
    crc = struct.unpack(">I", b[pos+8+n:pos+12+n])[0]
    if zlib.crc32(t + body) & 0xffffffff != crc: errs.append("bad CRC in " + t.decode())
    if t == b"IHDR": ihdr = struct.unpack(">IIBBBBB", body)
    if t == b"IDAT": idat += body
    if t == b"IEND": iend = True
    pos += 12 + n
if not iend: errs.append("no IEND")
if ihdr is None: errs.append("no IHDR")
else:
    w, h = ihdr[0], ihdr[1]
    if w < 100 or h < 100: errs.append("image too small: %dx%d" % (w, h))
    try:
        raw = zlib.decompress(idat)
        if len(set(raw)) < 8: errs.append("image looks blank (%d distinct byte values)" % len(set(raw)))
    except Exception as e:
        errs.append("IDAT does not inflate: %r" % (e,))
for e in errs: print("  PNG check failed:", e)
sys.exit(1 if errs else 0)
PY
  then pass "PNG decodes and is not blank"; else fail "PNG check failed"; fi

  if "$EXE" "$EVID/does_not_exist.wav" >/dev/null 2>&1; then fail "pmo-analyze must exit non-zero for a missing file"; else pass "missing file gives non-zero exit"; fi
fi

R=tools/analyze/README.md
if [ -f "$R" ]; then
  miss=""
  for k in sample_rate num_channels num_frames channels index rms peak dc_mean nan_count pos_inf_count neg_inf_count \
           denormal_count first_nan first_pos_inf first_neg_inf first_denormal silent onset_sample f0_hz alias_db \
           peaks freq_hz level_db t60_s; do
    grep -q "$k" "$R" || miss="$miss $k"
  done
  [ -z "$miss" ] && pass "$R documents every JSON key" || fail "$R is missing JSON keys:$miss"
else
  fail "$R does not exist"
fi

SIG="$BUILD/signals"
python3 tests/acceptance/make_t8_signals.py "$SIG" && pass "generated round-2 signals in $SIG" || fail "could not generate round-2 signals"
if [ -x "$EXE" ] && [ -d "$SIG" ]; then
  r2() {
    local name="$1" body="$2"; shift 2
    local out="$SIG/$name.json"
    if ! "$EXE" "$SIG/${name%%.*}.wav" --json "$out" "$@" >/dev/null 2>&1; then fail "r2 $name: pmo-analyze failed (args: $*)"; return; fi
    if python3 - "$out" <<PY
import json, math, sys
c = json.load(open(sys.argv[1]))["channels"][0]
def cents(a, b): return 1200 * math.log2(a / b)
def near(hz, tol_cents=10.0):
    p = [q for q in c["peaks"] if abs(cents(q["freq_hz"], hz)) <= tol_cents]
    return p[0] if p else None
errs = []
def need(cond, msg):
    if not cond: errs.append(msg)
try:
$body
except Exception as e:
    errs.append("exception: %r" % (e,))
for e in errs: print("  r2 check failed:", e)
sys.exit(1 if errs else 0)
PY
    then pass "r2 $name"; else fail "r2 $name"; fi
  }

  r2 weak '
    need(c["f0_hz"] is not None and abs(cents(c["f0_hz"], 110.0)) <= 1.0, "f0 110 Hz +- 1 cent with --f0 110 (got %r)" % (c["f0_hz"],))
    need(len(c["peaks"]) > 0 and all("onset_db" in q for q in c["peaks"]), "every peak has onset_db")
    need(c["alias_db"] is not None and c["alias_db"] < -100, "alias_db below -100 with --f0 110 (got %r)" % (c["alias_db"],))
' --f0 110
  r2 weak '
    need(c["f0_hz"] is not None and abs(cents(c["f0_hz"], 110.0)) <= 1.0, "f0 110 Hz +- 1 cent without --f0 (got %r)" % (c["f0_hz"],))
'
  r2 fast '
    p = near(1000.0)
    need(p is not None, "1000 Hz partial listed within 10 cents")
    if p:
        need(abs(p["onset_db"] - (-20.0)) <= 1.0, "onset_db -20 +- 1 (got %r)" % (p["onset_db"],))
        need(p["t60_s"] is not None and abs(p["t60_s"] - 0.1) <= 0.01, "t60 0.1 +- 10%% (got %r)" % (p["t60_s"],))
'
  r2 steady '
    need(len(c["peaks"]) > 0 and all(q["t60_s"] is None for q in c["peaks"]), "t60_s is null for a steady sine")
'
  r2 twostage '
    p = near(440.0); need(p is not None and p["t60_s"] is not None and abs(p["t60_s"] - 0.5) <= 0.025, "stage 1 t60 0.5 +- 5%% (got %r)" % (p and p["t60_s"],))
' --t60-range 0,-15
  "$EXE" "$SIG/twostage.wav" --json "$SIG/twostage2.json" --t60-range -60,-80 --min-level-db -90 >/dev/null 2>&1
  python3 - "$SIG/twostage2.json" <<'PY' && pass "r2 twostage stage 2 (--t60-range -60,-80)" || fail "r2 twostage stage 2 (--t60-range -60,-80)"
import json, math, sys
c = json.load(open(sys.argv[1]))["channels"][0]
p = [q for q in c["peaks"] if abs(1200 * math.log2(q["freq_hz"] / 440.0)) <= 10]
ok = bool(p) and p[0]["t60_s"] is not None and abs(p[0]["t60_s"] - 5.0) <= 0.25
if not ok: print("  stage 2 t60 5 +- 5%%, got", p and p[0]["t60_s"])
sys.exit(0 if ok else 1)
PY
  r2 short '
    need(c["alias_db"] is None, "alias_db is null when the window main lobe is wider than 5%% of f0 (got %r)" % (c["alias_db"],))
' --f0 55
  r2 nonfinite '
    need(c["nan_count"] == 1, "nan_count 1")
    need(c["peaks"] == [], "no peaks on non-finite input")
    need(c["f0_hz"] is None, "f0_hz null on non-finite input")
'
  if python3 - "$EXE" "$SIG/noise10.wav" <<'PY'
import subprocess, sys, time
t = time.time()
try:
    r = subprocess.run([sys.argv[1], sys.argv[2], "--json", "/dev/null"], stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL, timeout=60)
except subprocess.TimeoutExpired:
    print("  pmo-analyze on 10 s of white noise: killed after 60 s")
    sys.exit(1)
dt = time.time() - t
print("  pmo-analyze on 10 s of white noise: %.2f s (exit %d)" % (dt, r.returncode))
sys.exit(0 if r.returncode == 0 and dt < 10.0 else 1)
PY
  then pass "10 s of white noise analysed in under 10 s"; else fail "10 s of white noise must analyse in under 10 s"; fi
fi
for w in 'level_db' 'onset_db' '--f0' '--t60-range' 'null'; do
  grep -q -- "$w" tools/analyze/README.md 2>/dev/null || fail "tools/analyze/README.md must explain $w"
done

if [ -f THIRD_PARTY.md ]; then
  grep -i 'pocketfft' THIRD_PARTY.md | grep -q 'BSD' && grep -i 'pocketfft' THIRD_PARTY.md | grep -Eq '[0-9a-f]{40}' \
    && grep -i 'pocketfft' THIRD_PARTY.md | grep -q 'https://' \
    && pass "THIRD_PARTY.md lists pocketfft with licence, URL and a 40-hex commit" \
    || fail "THIRD_PARTY.md must list pocketfft with BSD-3-Clause, URL and pinned commit"
  grep -i 'stb_image_write' THIRD_PARTY.md | grep -q "$STB_COMMIT" && grep -i 'stb_image_write' THIRD_PARTY.md | grep -q 'https://' \
    && grep -i 'stb_image_write' THIRD_PARTY.md | grep -Eqi 'public domain|MIT' \
    && pass "THIRD_PARTY.md lists stb_image_write at $STB_COMMIT" \
    || fail "THIRD_PARTY.md must list stb_image_write at $STB_COMMIT with licence and URL"
else
  fail "THIRD_PARTY.md does not exist"
fi
for name in pocketfft stb_image_write; do
  f="third_party/$name/VENDORED.txt"
  if [ -f "$f" ] && grep -q 'https://' "$f" && grep -Eq '[0-9a-f]{40}' "$f" && grep -qi 'licen' "$f"; then
    pass "$f has URL, commit and licence"
  else
    fail "$f must exist with URL, 40-hex commit and licence"
  fi
  ls third_party/$name/ 2>/dev/null | grep -Eqi 'licen|copying|readme' \
    && pass "third_party/$name keeps its licence/readme file" || fail "third_party/$name needs its original licence file"
done
grep -q "$STB_COMMIT" third_party/stb_image_write/VENDORED.txt 2>/dev/null \
  && pass "stb_image_write VENDORED.txt pins $STB_COMMIT" || fail "stb_image_write VENDORED.txt must pin $STB_COMMIT"

echo
if [ "${#FAILS[@]}" -eq 0 ]; then echo "ALL T8 CHECKS PASSED"; exit 0; fi
echo "${#FAILS[@]} T8 CHECK(S) FAILED:"
printf '  - %s\n' "${FAILS[@]}"
exit 1
