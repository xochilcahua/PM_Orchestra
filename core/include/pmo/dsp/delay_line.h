// SPDX-License-Identifier: GPL-3.0-or-later
// Written for PM Orchestra; the idea (power-of-two ring, fractional read between taps) follows
// stmlib's dsp/delay_line.h (Copyright 2014 Emilie Gillet, MIT), used as a reference only.
#pragma once
#include <pmo/lanes.h>
#include <pmo/math.h>

#include <cstddef>
#include <type_traits>
#include <vector>

namespace pmo::dsp {

#if defined(_MSC_VER)
#define PMO_DELAY_INLINE __forceinline
#else
#define PMO_DELAY_INLINE inline __attribute__((always_inline))
#endif

template <class T>
class DelayLine {
 public:
  void prepare(int max_delay) {
    size_t n = 8;
    while (n < size_t(max_delay) + 4) n <<= 1;
    buf_.assign(n, T());
    mask_ = n - 1;
    write_ = 0;
    max_read_ = size_t(max_delay) + 1;
    clean_at_ = 0;
    for (size_t& r : reset_at_) r = 0;
  }
  void reset() {
    write_ = 0;
    clean_at_ = max_read_;
    for (size_t& r : reset_at_) r = 0;
  }
  void reset(m4 lanes) requires std::is_same_v<T, f4> {
    for (int l = 0; l < 4; ++l)
      if (lanes[l]) reset_at_[l] = write_;
    clean_at_ = write_ + max_read_;
  }
  void push(T x) {
    ++write_;
    buf_[write_ & mask_] = x;
  }
  bool clean() const { return write_ >= clean_at_; }

  PMO_DELAY_INLINE T read_clean(int d) const { return buf_[(write_ - size_t(d)) & mask_]; }
  PMO_DELAY_INLINE T read_guarded(int d) const {
    const size_t ud = size_t(d);
    if constexpr (std::is_same_v<T, float>) {
      if (ud >= write_ - reset_at_[0]) return T();
      return buf_[(write_ - ud) & mask_];
    } else {
      const T v = buf_[(write_ - ud) & mask_];
      const m4 keep(ud < write_ - reset_at_[0], ud < write_ - reset_at_[1],
                    ud < write_ - reset_at_[2], ud < write_ - reset_at_[3]);
      return select(keep, v, T());
    }
  }
  T read(int d) const {
    if (write_ < clean_at_) return read_guarded(d);
    return read_clean(d);
  }

  PMO_DELAY_INLINE T read_lagrange3_clean(T delay) const {
    const T fl = math::floor(delay);
    const T f = delay - fl;
    const T one = T(1.0f), two = T(2.0f);
    const T fm1 = f - one, fm2 = f - two, fp1 = f + one;
    const T w0 = -(f * fm1 * fm2) * T(1.0f / 6.0f);
    const T w1 = (fp1 * fm1 * fm2) * T(0.5f);
    const T w2 = -(fp1 * f * fm2) * T(0.5f);
    const T w3 = (fp1 * f * fm1) * T(1.0f / 6.0f);
    return ((tap_clean(fl, -1) * w0 + tap_clean(fl, 0) * w1) + tap_clean(fl, 1) * w2) +
           tap_clean(fl, 2) * w3;
  }
  PMO_DELAY_INLINE T read_lagrange3_guarded(T delay) const {
    const T fl = math::floor(delay);
    const T f = delay - fl;
    const T one = T(1.0f), two = T(2.0f);
    const T fm1 = f - one, fm2 = f - two, fp1 = f + one;
    const T w0 = -(f * fm1 * fm2) * T(1.0f / 6.0f);
    const T w1 = (fp1 * fm1 * fm2) * T(0.5f);
    const T w2 = -(fp1 * f * fm2) * T(0.5f);
    const T w3 = (fp1 * f * fm1) * T(1.0f / 6.0f);
    if constexpr (std::is_same_v<T, float>) {
      const int base = int(fl);
      const size_t v = write_ - reset_at_[0];
      if (base >= 1 && size_t(base + 2) < v)
        return ((tap_clean(fl, -1) * w0 + tap_clean(fl, 0) * w1) + tap_clean(fl, 1) * w2) +
               tap_clean(fl, 2) * w3;
      if (v == 0 || (base >= 1 && size_t(base - 1) >= v)) return T();
    } else {
      alignas(16) float idx[4];
      fl.store(idx);
      const bool same = reset_at_[0] == reset_at_[1] && reset_at_[0] == reset_at_[2] &&
                        reset_at_[0] == reset_at_[3];
      if (same) {
        const size_t v = write_ - reset_at_[0];
        if (v == 0) return T();
        const float lim = v >= 3 ? float(v - 2) : 0.0f;
        const m4 ok = (fl >= T(1.0f)) & (fl < T(lim));
        if (!pmo::any(~ok))
          return ((tap_clean_idx(idx, -1) * w0 + tap_clean_idx(idx, 0) * w1) +
                  tap_clean_idx(idx, 1) * w2) + tap_clean_idx(idx, 2) * w3;
        const m4 stale = fl >= T(float(v + 1));
        if (!pmo::any(~stale)) return T();
        const size_t vv[4] = {v, v, v, v};
        return ((tap_guarded_idx(idx, -1, vv) * w0 + tap_guarded_idx(idx, 0, vv) * w1) +
                tap_guarded_idx(idx, 1, vv) * w2) + tap_guarded_idx(idx, 2, vv) * w3;
      }
      size_t v[4];
      float lims[4], thrs[4];
      for (int l = 0; l < 4; ++l) {
        v[l] = write_ - reset_at_[l];
        lims[l] = v[l] >= 3 ? float(v[l] - 2) : 0.0f;
        thrs[l] = v[l] == 0 ? 0.0f : float(v[l] + 1);
      }
      const f4 lim(lims[0], lims[1], lims[2], lims[3]);
      const m4 ok = (fl >= T(1.0f)) & (fl < lim);
      if (!pmo::any(~ok)) {
        return tap_clean_idx(idx, -1) * w0 + tap_clean_idx(idx, 0) * w1 +
               tap_clean_idx(idx, 1) * w2 + tap_clean_idx(idx, 2) * w3;
      }
      const f4 thr(thrs[0], thrs[1], thrs[2], thrs[3]);
      const m4 stale = fl >= thr;
      if (!pmo::any(~stale)) return T();
      return ((tap_guarded_idx(idx, -1, v) * w0 + tap_guarded_idx(idx, 0, v) * w1) +
              tap_guarded_idx(idx, 1, v) * w2) + tap_guarded_idx(idx, 2, v) * w3;
    }
    return ((tap_guarded(fl, -1) * w0 + tap_guarded(fl, 0) * w1) + tap_guarded(fl, 1) * w2) +
           tap_guarded(fl, 2) * w3;
  }
  T read_lagrange3(T delay) const {
    if (write_ < clean_at_) return read_lagrange3_guarded(delay);
    return read_lagrange3_clean(delay);
  }

 private:
  size_t valid(int lane) const { return write_ - reset_at_[lane]; }

  PMO_DELAY_INLINE T tap_clean(T fl, int off) const {
    if constexpr (std::is_same_v<T, float>) {
      return buf_[(write_ - size_t(int(fl) + off)) & mask_];
    } else {
      alignas(16) float idx[4];
      fl.store(idx);
      alignas(16) float out[4];
      for (int l = 0; l < 4; ++l)
        out[l] = buf_[(write_ - size_t(int(idx[l]) + off)) & mask_][l];
      return T::load(out);
    }
  }

  PMO_DELAY_INLINE T tap_clean_idx(const float* idx, int off) const {
    if constexpr (std::is_same_v<T, float>) {
      return buf_[(write_ - size_t(int(idx[0]) + off)) & mask_];
    } else {
      alignas(16) float out[4];
      for (int l = 0; l < 4; ++l)
        out[l] = buf_[(write_ - size_t(int(idx[l]) + off)) & mask_][l];
      return T::load(out);
    }
  }

  PMO_DELAY_INLINE T tap_guarded_idx(const float* idx, int off, const size_t* v) const {
    if constexpr (std::is_same_v<T, float>) {
      const size_t di = size_t(int(idx[0]) + off);
      if (di >= v[0]) return T();
      return buf_[(write_ - di) & mask_];
    } else {
      alignas(16) float out[4];
      for (int l = 0; l < 4; ++l) {
        const size_t di = size_t(int(idx[l]) + off);
        out[l] = di >= v[l] ? 0.0f : buf_[(write_ - di) & mask_][l];
      }
      return T::load(out);
    }
  }

  PMO_DELAY_INLINE T tap_guarded(T fl, int off) const {
    if constexpr (std::is_same_v<T, float>) {
      const size_t di = size_t(int(fl) + off);
      if (di >= valid(0)) return T();
      return buf_[(write_ - di) & mask_];
    } else {
      alignas(16) float idx[4];
      fl.store(idx);
      alignas(16) float out[4];
      const size_t v[4] = {valid(0), valid(1), valid(2), valid(3)};
      for (int l = 0; l < 4; ++l) {
        const size_t di = size_t(int(idx[l]) + off);
        out[l] = di >= v[l] ? 0.0f : buf_[(write_ - di) & mask_][l];
      }
      return T::load(out);
    }
  }

  std::vector<T> buf_;
  size_t mask_ = 0;
  size_t write_ = 0;
  size_t max_read_ = 0;
  size_t clean_at_ = 0;
  size_t reset_at_[4] = {};
};

#undef PMO_DELAY_INLINE

}
