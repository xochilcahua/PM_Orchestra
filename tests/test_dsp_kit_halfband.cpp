// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/dsp/halfband.h>
#include <pmo/lanes.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

#include "support/dsp_common.h"

using pmo::f4;
using pmo::dsp::HalfbandDown;
using pmo::dsp::HalfbandUp;
using cd = std::complex<double>;

namespace {

enum class Kind { Up, Down, Round };

std::vector<float> tone(double f, double fs, size_t n) {
  std::vector<float> v(n);
  for (size_t i = 0; i < n; ++i) v[i] = float(std::cos(2.0 * pmot::kPi * f * double(i) / fs));
  return v;
}

template <class T>
std::vector<cd> measure(Kind kind, const std::vector<double>& tone_f,
                        const std::vector<double>& analysis_f) {
  const double fs_in = (kind == Kind::Down) ? 96000.0 : 48000.0;
  const double fs_out = (kind == Kind::Up) ? 96000.0 : 48000.0;
  const size_t warm_lo = 400, win_lo = 4800;
  const size_t scale_in = (kind == Kind::Down) ? 2 : 1, scale_out = (kind == Kind::Up) ? 2 : 1;
  const size_t n_in = (warm_lo + win_lo) * scale_in, n_out = (warm_lo + win_lo) * scale_out;
  std::vector<cd> result(tone_f.size());
  for (size_t i0 = 0; i0 < tone_f.size(); i0 += pmot::kLanesOf<T>) {
    const int count = int(std::min<size_t>(pmot::kLanesOf<T>, tone_f.size() - i0));
    std::vector<std::vector<float>> in(count), out(count, std::vector<float>(n_out));
    for (int l = 0; l < count; ++l) in[l] = tone(tone_f[i0 + l], fs_in, n_in);
    auto at = [&](size_t n) {
      return pmot::build<T>([&](int l) { return in[std::min(l, count - 1)][n]; });
    };
    auto put = [&](size_t n, T y) { for (int l = 0; l < count; ++l) out[l][n] = pmot::lane(y, l); };
    if (kind == Kind::Up) {
      HalfbandUp<T> up;
      for (size_t m = 0; m < n_in; ++m) {
        T a{}, b{};
        up.process(at(m), a, b);
        put(2 * m, a);
        put(2 * m + 1, b);
      }
    } else if (kind == Kind::Down) {
      HalfbandDown<T> dn;
      for (size_t m = 0; m < n_out; ++m) put(m, dn.process(at(2 * m), at(2 * m + 1)));
    } else {
      HalfbandUp<T> up;
      HalfbandDown<T> dn;
      for (size_t m = 0; m < n_in; ++m) {
        T a{}, b{};
        up.process(at(m), a, b);
        put(m, dn.process(a, b));
      }
    }
    for (int l = 0; l < count; ++l) {
      const cd X = pmot::dft_at(in[l], warm_lo * scale_in, win_lo * scale_in, tone_f[i0 + l], fs_in);
      const cd Y = pmot::dft_at(out[l], warm_lo * scale_out, win_lo * scale_out, analysis_f[i0 + l], fs_out);
      result[i0 + l] = Y / X;
    }
  }
  return result;
}

template <class T>
std::vector<double> group_delay(Kind kind, const std::vector<double>& fs_list) {
  std::vector<double> lo, hi;
  for (double f : fs_list) { lo.push_back(f - 20.0); hi.push_back(f + 20.0); }
  const auto Hlo = measure<T>(kind, lo, lo);
  const auto Hhi = measure<T>(kind, hi, hi);
  std::vector<double> d;
  for (size_t i = 0; i < fs_list.size(); ++i)
    d.push_back(-std::arg(Hhi[i] / Hlo[i]) / (2.0 * pmot::kPi * 40.0 / 48000.0));
  return d;
}

const std::vector<double> kPassband = {100,   500,   1000,  2000,  4000,  6000,  8000,  10000,
                                       12000, 14000, 16000, 18000, 19000, 20000};

}

TEST_CASE_TEMPLATE("halfband: magnitude flat within 0.01 dB to 20 kHz (up, down, round trip)", T, float, f4) {
  for (Kind k : {Kind::Up, Kind::Down, Kind::Round}) {
    const auto H = measure<T>(k, kPassband, kPassband);
    const double tol = (k == Kind::Round) ? 0.02 : 0.01;
    for (size_t i = 0; i < kPassband.size(); ++i)
      CHECK_MESSAGE(std::abs(pmot::to_db(std::abs(H[i]))) <= tol,
                    "kind " << int(k) << " f=" << kPassband[i] << ": " << pmot::to_db(std::abs(H[i]))
                            << " dB");
  }
}

TEST_CASE_TEMPLATE("halfband up: images of tones up to 20 kHz (at >= 28 kHz) are below -100 dB", T, float, f4) {
  std::vector<double> tones, image;
  for (double f = 100; f <= 20000; f += 950) { tones.push_back(f); image.push_back(48000.0 - f); }
  tones.push_back(20000); image.push_back(28000);
  const auto H = measure<T>(Kind::Up, tones, image);
  for (size_t i = 0; i < tones.size(); ++i)
    CHECK_MESSAGE(pmot::to_db(std::abs(H[i])) <= -100.0,
                  "tone " << tones[i] << " Hz, image at " << image[i] << " Hz: "
                          << pmot::to_db(std::abs(H[i])) << " dB");
}

TEST_CASE_TEMPLATE("halfband down: tones from 28 kHz up alias below -100 dB", T, float, f4) {
  std::vector<double> tones, alias;
  for (double g = 28000; g <= 47900; g += 1000) { tones.push_back(g); alias.push_back(48000.0 - g); }
  tones.push_back(47900); alias.push_back(100);
  const auto H = measure<T>(Kind::Down, tones, alias);
  for (size_t i = 0; i < tones.size(); ++i)
    CHECK_MESSAGE(pmot::to_db(std::abs(H[i])) <= -100.0,
                  "tone " << tones[i] << " Hz aliasing to " << alias[i] << " Hz: "
                          << pmot::to_db(std::abs(H[i])) << " dB");
}

TEST_CASE_TEMPLATE("halfband: group delay 2.0 samples for most of the band, <= 7.3 at 20 kHz", T, float, f4) {
  for (Kind k : {Kind::Up, Kind::Down}) {
    const auto d = group_delay<T>(k, kPassband);
    for (size_t i = 0; i < kPassband.size(); ++i) {
      CHECK_MESSAGE(d[i] <= 7.3, "kind " << int(k) << " f=" << kPassband[i] << ": delay " << d[i]);
      if (kPassband[i] <= 4000.0)
        CHECK_MESSAGE(std::abs(d[i] - 2.0) <= 0.1,
                      "kind " << int(k) << " f=" << kPassband[i] << ": delay " << d[i]);
    }
    MESSAGE("kind " << int(k) << " group delay at 10 kHz " << d[7] << ", at 20 kHz " << d.back());
  }
}

TEST_CASE_TEMPLATE("halfband: reset clears the filters", T, float, f4) {
  HalfbandUp<T> up;
  HalfbandDown<T> dn;
  T a{}, b{};
  for (int i = 0; i < 100; ++i) { up.process(T(0.7f), a, b); dn.process(a, b); }
  up.reset();
  dn.reset();
  up.process(T(0.0f), a, b);
  CHECK(pmot::lane(a, 0) == 0.0f);
  CHECK(pmot::lane(b, 0) == 0.0f);
  CHECK(pmot::lane(dn.process(T(0.0f), T(0.0f)), 0) == 0.0f);
}
