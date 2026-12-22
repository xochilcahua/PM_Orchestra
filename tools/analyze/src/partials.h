// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <complex>
#include <cstddef>
#include <limits>
#include <span>
#include <vector>

namespace pmo::analyze::detail {

struct Span { size_t begin = 0, end = 0; };
Span active_span(std::span<const float> x, double sr);

struct Line {
  double freq = 0.0;
  double amp = 0.0;
  double amp_max = 0.0;
  double window_s = 0.0;
  double sigma_hz = 0.0;
  double noise = 0.0;
  int seen = 0;
};

struct Lines {
  size_t onset = 0;
  double dc_amp = 0.0;
  std::vector<Line> line;
};

template <class T, class Db, class Hz>
void keep_loudest(std::vector<T>& v, size_t limit, Db db, Hz hz) {
  if (v.size() > limit) {
    std::stable_sort(v.begin(), v.end(), [&](const T& a, const T& b) { return db(a) > db(b); });
    const double cut = limit ? db(v[limit - 1]) : 0.0;
    auto rank = [&](const T& a) { return db(a) > cut + 0.1 ? 0 : db(a) >= cut - 0.1 ? 1 : 2; };
    std::stable_sort(v.begin(), v.end(), [&](const T& a, const T& b) {
      const int ra = rank(a), rb = rank(b);
      return ra != rb ? ra < rb : ra == 1 && hz(a) < hz(b);
    });
    v.erase(v.begin() + std::ptrdiff_t(limit), v.end());
  }
  std::sort(v.begin(), v.end(), [&](const T& a, const T& b) { return hz(a) < hz(b); });
}

Lines detect(std::span<const float> x, double sr, size_t max_lines);

double lobe_bins();

class Track {
 public:
  Track(std::span<const float> x, double sr, size_t onset, const Line& line, double d_hz, double min_len_s = 0.0);

  bool usable() const { return pow_.size() >= 4; }
  double frame_s() const { return double(len_) / sr_; }
  double total_s() const { return total_s_; }
  double peak_snr() const;

  struct Pitch { bool known = false; double offset_hz = 0.0, wander_hz = 0.0; };
  Pitch pitch() const;

  struct Fit { bool ok = false; double slope_db_s = 0.0; };
  Fit fit(double from_db, double to_db) const;

  struct Onset { double db = std::numeric_limits<double>::quiet_NaN(); double slope_db_s = 0.0; };
  Onset onset() const;
  double mean_db(const Onset& o) const;

 private:
  double time(size_t i) const { return (double(i * hop_) + 0.5 * double(len_)) / sr_; }
  double gain(double slope_db_s) const;
  double sr_, total_s_ = 0.0, noise_pow_ = 0.0;
  size_t len_ = 0, hop_ = 1, imax_ = 0, per_frame_ = 8;
  std::vector<double> w_;
  double sumw_ = 0.0;
  std::vector<std::complex<double>> z_;
  std::vector<double> pow_;
  std::vector<double> drift_;
};

}
