// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/math.h>
#include <pmo/module.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#if defined(__aarch64__)
#include <arm_neon.h>
#endif

#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
#include <immintrin.h>
#define PMO_WT_AVX2 __attribute__((target("avx2"), always_inline)) inline
#define PMO_WT_AVX2_FN __attribute__((target("avx2"), noinline))
#if defined(__clang__)
#define PMO_WT_AVX2_STREAM __attribute__((target("avx2"), noinline))
#else
#define PMO_WT_AVX2_STREAM __attribute__((optimize("no-unroll-loops"), target("avx2"), noinline))
#endif
#define PMO_WT_AVX2_NOINLINE __attribute__((target("avx2"), noinline))
#define PMO_WT_HAS_AVX2 1
#endif

namespace pmo::wavetable {

#if defined(__GNUC__) && !defined(__clang__)
#define PMO_WT_HOT __attribute__((always_inline)) inline
#else
#define PMO_WT_HOT inline
#endif
#define PMO_WT_FORCE __attribute__((always_inline)) inline
#define PMO_WT_APART __attribute__((noinline)) inline

#if defined(__SSE4_1__)
PMO_WT_HOT float floor_f(float x) {
  return simde_mm_cvtss_f32(simde_mm_floor_ss(simde_mm_setzero_ps(), simde_mm_set_ss(x)));
}

PMO_WT_HOT double floor_d(double x) {
  return simde_mm_cvtsd_f64(simde_mm_floor_sd(simde_mm_setzero_pd(), simde_mm_set_sd(x)));
}
#elif defined(__x86_64__) || defined(_M_X64)
PMO_WT_HOT float floor_f(float x) {
  if (!(x >= -8388608.0f && x < 8388608.0f)) return std::floor(x);
  const float t = static_cast<float>(static_cast<int32_t>(x));
  return x == 0.0f ? x : (t > x ? t - 1.0f : t);
}

PMO_WT_HOT double floor_d(double x) {
  if (!(x >= -4503599627370496.0 && x < 4503599627370496.0)) return std::floor(x);
  const double t = static_cast<double>(static_cast<int64_t>(x));
  return x == 0.0 ? x : (t > x ? t - 1.0 : t);
}
#else
PMO_WT_HOT float floor_f(float x) { return std::floor(x); }
PMO_WT_HOT double floor_d(double x) { return std::floor(x); }
#endif

PMO_WT_HOT simde__m128d floor_pd2(simde__m128d a) {
#if defined(__SSE4_1__)
  return simde_mm_floor_pd(a);
#elif defined(__x86_64__) || defined(_M_X64)
  const simde__m128d abs_a = simde_mm_andnot_pd(simde_mm_set1_pd(-0.0), a);
  const simde__m128d zero = simde_mm_setzero_pd();
  const simde__m128d small = simde_mm_cmplt_pd(abs_a, simde_mm_set1_pd(2147483000.0));
  if (simde_mm_movemask_pd(small) == 3 && simde_mm_movemask_pd(simde_mm_cmpeq_pd(a, zero)) == 0) {
    const simde__m128d t = simde_mm_cvtepi32_pd(simde_mm_cvttpd_epi32(a));
    const simde__m128d gt = simde_mm_cmpgt_pd(t, a);
    return simde_mm_sub_pd(t, simde_mm_and_pd(gt, simde_mm_set1_pd(1.0)));
  }
  alignas(16) double v[2];
  simde_mm_store_pd(v, a);
  v[0] = floor_d(v[0]);
  v[1] = floor_d(v[1]);
  return simde_mm_load_pd(v);
#else
  return simde_mm_floor_pd(a);
#endif
}

inline constexpr int kFrameSize = 2048;
inline constexpr int kMaxFrames = 512;
inline constexpr int kLevels = 11;
inline constexpr int kLevelSizes[kLevels] = {2048, 2048, 2048, 2048, 2048, 1024, 512, 256, 128, 64, 32};
inline constexpr int kLevelHarmonics[kLevels] = {1024, 512, 256, 128, 64, 32, 16, 8, 4, 2, 1};
inline constexpr int kLevelOffsets[kLevels] = {1,     2052,  4100,  6148,  8196,  10244,
                                               11268, 11780, 12036, 12164, 12229};
inline constexpr int kMipFloatsPerFrame = 12264;

struct WavetableData {
  int frames = 0;
  int source_size = 0;
  std::vector<float> mip;
  std::vector<f4> cubic;

  const float* level(int frame, int lvl) const {
    return mip.data() + size_t(frame) * size_t(kMipFloatsPerFrame) + size_t(kLevelOffsets[lvl]);
  }
  float level0(int frame, int i) const { return level(frame, 0)[size_t(i)]; }
  const f4* level0_cubic(int frame) const {
    return cubic.data() + size_t(frame) * size_t(kFrameSize);
  }
  size_t mip_bytes() const { return mip.size() * sizeof(float) + cubic.size() * sizeof(f4); }
};

struct MipSelection {
  int lo = 0;
  int hi = 0;
  float mix_hi = 0.0f;
};

inline MipSelection mip_selection(float abs_inc) {
  if (!(abs_inc > 0.0f)) return MipSelection{};
  const float u = math::log2(abs_inc) + 11.0f;
  if (!(u > 0.0f)) return MipSelection{};
  const float m = math::floor(u);
  const float frac = u - m;
  int a = int(m) + 1;
  if (a >= 10) return MipSelection{10, 10, 0.0f};
  if (frac < 0.5f) return MipSelection{a, a, 0.0f};
  return MipSelection{a, a + 1, (frac - 0.5f) * 2.0f};
}

PMO_WT_HOT void mip_selection4(f4 abs_inc, int* lo, int* hi, float* mix) {
  const f4 zero(0.0f);
  const f4 ten(10.0f);
  if (none(~(abs_inc >= f4(0.251f)))) {
    for (int l = 0; l < 4; ++l) {
      lo[l] = 10;
      hi[l] = 10;
      mix[l] = 0.0f;
    }
    return;
  }
  const m4 positive = abs_inc > zero;
  const f4 safe = select(positive, abs_inc, f4(1.0f));
  const simde__m128i bits = simde_mm_castps_si128(safe.v);
  const simde__m128i exponent = simde_mm_and_si128(simde_mm_srli_epi32(bits, 23),
                                                    simde_mm_set1_epi32(0xff));
  const f4 a_f = f4(simde_mm_cvtepi32_ps(exponent)) - f4(115.0f);
  const f4 mantissa(simde_mm_castsi128_ps(simde_mm_or_si128(
      simde_mm_and_si128(bits, simde_mm_set1_epi32(0x007fffff)), simde_mm_set1_epi32(0x3f800000))));
  const f4 r = (mantissa - f4(1.0f)) / (mantissa + f4(1.0f));
  const f4 r2 = r * r;
  const f4 q = r + r * r2 * (f4(1.0f / 3.0f) + r2 * (f4(1.0f / 5.0f) + r2 * f4(1.0f / 7.0f)));
  const f4 frac = q * f4(2.8853900817779268f);
  const m4 cap = abs_inc >= f4(0.25f);
  const m4 active = positive & ~cap & (abs_inc > f4(0.00048828125f));
  const m4 high = frac >= f4(0.5f);
  const f4 lo_f = select(cap, ten, select(active, a_f, zero));
  const f4 hi_f = select(cap, ten,
                         select(active, select(high, a_f + f4(1.0f), a_f), zero));
  const f4 mix_f = select(active & high, (frac - f4(0.5f)) * f4(2.0f), zero);
  alignas(16) int32_t lo_i[4];
  alignas(16) int32_t hi_i[4];
  simde_mm_store_si128(reinterpret_cast<simde__m128i*>(lo_i), simde_mm_cvttps_epi32(lo_f.v));
  simde_mm_store_si128(reinterpret_cast<simde__m128i*>(hi_i), simde_mm_cvttps_epi32(hi_f.v));
  for (int l = 0; l < 4; ++l) {
    lo[l] = lo_i[l];
    hi[l] = hi_i[l];
  }
  mix_f.store(mix);
}

#if defined(PMO_WT_HAS_AVX2)
PMO_WT_AVX2 __m256 f8_select(__m256 m, __m256 t, __m256 f) { return _mm256_blendv_ps(f, t, m); }
PMO_WT_AVX2 __m256 f8_gt(__m256 a, __m256 b) {
  return _mm256_cmp_ps(a, b, _CMP_GT_OQ);
}
PMO_WT_AVX2 __m256 f8_ge(__m256 a, __m256 b) {
  return _mm256_cmp_ps(a, b, _CMP_GE_OQ);
}
PMO_WT_AVX2 __m256 f8_lt(__m256 a, __m256 b) {
  return _mm256_cmp_ps(a, b, _CMP_LT_OQ);
}
PMO_WT_AVX2 __m256 f8_abs(__m256 a) {
  return _mm256_andnot_ps(_mm256_set1_ps(-0.0f), a);
}

PMO_WT_AVX2 __m256 f8_pair(f4 lo, f4 hi) {
  return _mm256_insertf128_ps(_mm256_castps128_ps256(lo.v), hi.v, 1);
}

PMO_WT_AVX2 bool f8_mip_selection(__m256 abs_inc, int* lo, int* hi, float* mix) {
  const __m256 zero = _mm256_setzero_ps();
  const __m256 ten = _mm256_set1_ps(10.0f);
  if (_mm256_movemask_ps(_mm256_cmp_ps(abs_inc, _mm256_set1_ps(0.251f), _CMP_GE_OQ)) == 0xFF) {
    return true;
  }
  const __m256 positive = f8_gt(abs_inc, zero);
  const __m256 safe = f8_select(positive, abs_inc, _mm256_set1_ps(1.0f));
  const __m256i bits = _mm256_castps_si256(safe);
  const __m256i exponent = _mm256_and_si256(_mm256_srli_epi32(bits, 23), _mm256_set1_epi32(0xff));
  const __m256 a_f = _mm256_sub_ps(_mm256_cvtepi32_ps(exponent), _mm256_set1_ps(115.0f));
  const __m256i mant = _mm256_or_si256(_mm256_and_si256(bits, _mm256_set1_epi32(0x007fffff)),
                                      _mm256_set1_epi32(0x3f800000));
  const __m256 m = _mm256_castsi256_ps(mant);
  const __m256 r = _mm256_div_ps(_mm256_sub_ps(m, _mm256_set1_ps(1.0f)),
                                 _mm256_add_ps(m, _mm256_set1_ps(1.0f)));
  const __m256 r2 = _mm256_mul_ps(r, r);
  const __m256 inner = _mm256_add_ps(_mm256_set1_ps(1.0f / 5.0f),
                                     _mm256_mul_ps(r2, _mm256_set1_ps(1.0f / 7.0f)));
  const __m256 outer = _mm256_add_ps(_mm256_set1_ps(1.0f / 3.0f), _mm256_mul_ps(r2, inner));
  const __m256 q = _mm256_add_ps(r, _mm256_mul_ps(_mm256_mul_ps(r, r2), outer));
  const __m256 frac = _mm256_mul_ps(q, _mm256_set1_ps(2.8853900817779268f));
  const __m256 cap = f8_ge(abs_inc, _mm256_set1_ps(0.25f));
  const __m256 active =
      _mm256_and_ps(_mm256_andnot_ps(cap, positive), f8_gt(abs_inc, _mm256_set1_ps(0.00048828125f)));
  const __m256 high = f8_ge(frac, _mm256_set1_ps(0.5f));
  const __m256 lo_f = f8_select(cap, ten, f8_select(active, a_f, zero));
  const __m256 hi_f = f8_select(
      cap, ten,
      f8_select(active, f8_select(high, _mm256_add_ps(a_f, _mm256_set1_ps(1.0f)), a_f), zero));
  const __m256 mix_f = f8_select(
      _mm256_and_ps(active, high),
      _mm256_mul_ps(_mm256_sub_ps(frac, _mm256_set1_ps(0.5f)), _mm256_set1_ps(2.0f)), zero);
  alignas(32) int32_t lo_i[8], hi_i[8];
  _mm256_store_si256(reinterpret_cast<__m256i*>(lo_i), _mm256_cvttps_epi32(lo_f));
  _mm256_store_si256(reinterpret_cast<__m256i*>(hi_i), _mm256_cvttps_epi32(hi_f));
  for (int l = 0; l < 8; ++l) {
    lo[l] = lo_i[l];
    hi[l] = hi_i[l];
  }
  _mm256_storeu_ps(mix, mix_f);
  return false;
}
#endif

std::shared_ptr<const WavetableData> make_wavetable(const std::vector<std::vector<float>>& frames);
std::shared_ptr<const WavetableData> parse_wt(std::span<const uint8_t> bytes);
std::shared_ptr<const WavetableData> parse_wav(std::span<const uint8_t> bytes, int frame_length);

int16_t pcm16_from_float(float value);
float float_from_pcm16(int16_t value);
std::string base64_encode(std::span<const uint8_t> bytes);
std::vector<uint8_t> base64_decode(std::string_view text);
Json encode_pcm16(const WavetableData& data);

struct FactoryTable {
  const char* name;
  const char* category;
  const char* source;
  int frames;
  int frame_length;
  const int16_t* pcm;
  int generated_kind;
};
std::span<const FactoryTable> factory_tables();

enum GeneratedKind {
  kSineToSaw,
  kSineToSquare,
  kPwm,
  kHarmonicLadder,
  kFormants,
  kSteppedTriangle,
  kSyncSweep
};

inline constexpr int kGeneratedKindCount = kSyncSweep + 1;

std::vector<float> generated_frame(int kind, int frame_index, int frame_count);
std::vector<std::vector<float>> generated_frames(int kind);

inline const char* generated_name(int kind) {
  switch (kind) {
    case kSineToSaw:
      return "sine_to_saw";
    case kSineToSquare:
      return "sine_to_square";
    case kPwm:
      return "pwm";
    case kHarmonicLadder:
      return "harmonic_ladder";
    case kFormants:
      return "formants";
    case kSteppedTriangle:
      return "stepped_triangle";
    case kSyncSweep:
      return "sync_sweep";
    default:
      return "sine_to_saw";
  }
}

const char* generated_filename(int kind);
bool write_wt_file(const std::string& path, const std::vector<std::vector<float>>& frames);

}
