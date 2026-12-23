#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -u
set -o pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT" || exit 2
. "$ROOT/tests/acceptance/settings_env.sh"
EVID=evidence/12
mkdir -p "$EVID"
FAILS=()
pass() { echo "PASS: $*"; }
fail() { echo "FAIL: $*"; FAILS+=("$*"); }

bt() {
  local label="$1" dir="$2" log="$3"; shift 3
  { echo "== $label: configure, build, ctest -R dsp_kit (Release) =="; echo "host: $(uname -srm)"
    cmake -S . -B "$dir" -G Ninja -DCMAKE_BUILD_TYPE=Release "$@" && cmake --build "$dir" &&
      PMO_EVIDENCE_DIR="$ROOT/$EVID" ctest --test-dir "$dir" -R dsp_kit --output-on-failure
  } 2>&1 | tee "$log"
  return "${PIPESTATUS[0]}"
}
if [ "$(uname -s)" = Darwin ]; then
  bt arm64 build/t12-arm64 "$EVID/ctest-arm64.txt" -DCMAKE_OSX_ARCHITECTURES=arm64 && pass "arm64 dsp_kit" || fail "arm64 dsp_kit (see $EVID/ctest-arm64.txt)"
  if arch -x86_64 /usr/bin/true 2>/dev/null; then
    bt x86_64 build/t12-x86_64 "$EVID/ctest-x86_64.txt" -DCMAKE_OSX_ARCHITECTURES=x86_64 && pass "x86_64 dsp_kit" || fail "x86_64 dsp_kit (see $EVID/ctest-x86_64.txt)"
  else fail "Rosetta unavailable"; fi
else
  bt "$(uname -m)" build/t12-host "$EVID/ctest-$(uname -m).txt" && pass "dsp_kit" || fail "dsp_kit"
fi
[ -s "$EVID/math-errors.txt" ] && [ "$(grep -c 'max' "$EVID/math-errors.txt")" -ge 6 ] \
  && pass "math-errors.txt lists 6 functions" || fail "$EVID/math-errors.txt missing or incomplete"

for e in "sst-filters:67fcbae3888aabbd0dd52d4a6794d0d7faaa4038:GPL-3.0" \
         "sst-waveshapers:dd12f31a5a9016c9895e52d1a00eee0e1eebe6ce:GPL-3.0" \
         "stmlib:d18def816c51d1da0c108236928b2bbd25c17481:MIT"; do
  IFS=: read -r n c l <<<"$e"
  line="$(grep -i "$n" THIRD_PARTY.md | head -1)"
  if [ -n "$line" ] && grep -q "$c" <<<"$line" && grep -q "$l" <<<"$line" && grep -q 'https://' <<<"$line"; then
    pass "THIRD_PARTY.md: $n"; else fail "THIRD_PARTY.md must have one row for $n with licence $l, https URL and commit $c"; fi
done
grep -q 'CytomicSVF' THIRD_PARTY.md && grep -q 'HalfRateFilter' THIRD_PARTY.md \
  && pass "THIRD_PARTY.md names CytomicSVF and HalfRateFilter" || fail "THIRD_PARTY.md must name CytomicSVF and HalfRateFilter"

if [ -f LICENSE ] && grep -q 'GNU GENERAL PUBLIC LICENSE' LICENSE && grep -q 'Version 3, 29 June 2007' LICENSE \
   && grep -q 'END OF TERMS AND CONDITIONS' LICENSE && grep -q 'How to Apply These Terms' LICENSE \
   && [ "$(wc -l < LICENSE)" -ge 600 ]; then pass "LICENSE has the full GPL-3.0 text"; else fail "LICENSE missing or not the full GPL-3.0 text"; fi
missing=""
while IFS= read -r f; do
  head -3 "$f" | grep -q '^// SPDX-License-Identifier: GPL-3.0-or-later$' || missing="$missing $f"
done < <(find core modules shell tools tests -type f \( -name '*.h' -o -name '*.hpp' -o -name '*.cpp' -o -name '*.cc' \) 2>/dev/null)
[ -z "$missing" ] && pass "SPDX line in every first-party C++ file" || fail "missing SPDX line:$missing"
n_asm=$(grep -c 'asm volatile' core/include/pmo/denormals.h); n_mem=$(grep 'asm volatile' core/include/pmo/denormals.h | grep -c '"memory"')
[ "$n_asm" -gt 0 ] && [ "$n_asm" -eq "$n_mem" ] && pass "all $n_asm asm volatile statements have a memory clobber" || fail "denormals.h: $n_mem of $n_asm asm volatile statements have a \"memory\" clobber"
grep -Eq 'reinterpret_cast<(const )?float\*>\(w\)' core/include/pmo/lanes.h \
  && fail "lanes.h still reads a uint32_t array through float*" || pass "lanes.h has no uint32_t/float* punning"

for h in math dsp/delay_line dsp/svf dsp/one_pole dsp/dc_blocker dsp/adaa dsp/halfband; do
  [ -f "core/include/pmo/$h.h" ] && pass "core/include/pmo/$h.h exists" || fail "core/include/pmo/$h.h missing"
done
grep -qi 'Simper\|cytomic' core/include/pmo/dsp/svf.h 2>/dev/null && pass "svf.h keeps the Cytomic / sst-filters notice" || fail "svf.h must keep the original Cytomic/sst-filters header notice"
grep -qi 'sst-filters' core/include/pmo/dsp/halfband.h 2>/dev/null && pass "halfband.h keeps the sst-filters notice" || fail "halfband.h must keep the sst-filters header notice"

echo
if [ "${#FAILS[@]}" -eq 0 ]; then echo "ALL T12 CHECKS PASSED"; exit 0; fi
echo "${#FAILS[@]} T12 CHECK(S) FAILED:"; printf '  - %s\n' "${FAILS[@]}"; exit 1
