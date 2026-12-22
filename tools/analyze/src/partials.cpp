// SPDX-License-Identifier: GPL-3.0-or-later
#include "partials.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>

#include "dsp.h"

namespace pmo::analyze::detail {
namespace {

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kDbPerNeper = 8.685889638065037;
constexpr double kMinWindowS = 0.010;
constexpr double kMinFrameS = 0.004;
constexpr double kOverFloor = 6.7;
constexpr double kRange = 1e-5;
constexpr double kFloorHalfBins = 32.0;

struct Spectrum {
  double len_s = 0.0, bin = 0.0, sumw = 0.0, sumw2 = 0.0;
  std::vector<double> mag;
  size_t step = 1;
  std::vector<double> floor_log;

  double floor_at(double f) const {
    const double p = std::clamp(f / bin / double(step), 0.0, double(floor_log.size() - 1));
    const size_t i = std::min(size_t(p), floor_log.size() - 1), j = std::min(i + 1, floor_log.size() - 1);
    const double t = p - double(i);
    return std::exp((1.0 - t) * floor_log[i] + t * floor_log[j]);
  }

  double floor_beside(double f) const {
    auto median = [&](double lo, double hi) {
      std::vector<double> q;
      const size_t a = size_t(std::max(0.0, lo / bin)), b = std::min(mag.size(), size_t(std::max(0.0, hi / bin)) + 1);
      for (size_t k = a; k < b; ++k) q.push_back(mag[k]);
      if (q.empty()) return 0.0;
      std::nth_element(q.begin(), q.begin() + std::ptrdiff_t(q.size() / 2), q.end());
      return q[q.size() / 2];
    };
    const double in = 1.5 / len_s, out = 12.0 / len_s;
    return std::sqrt(median(f - out, f - in) * median(f + in, f + out));
  }

  double saddle(size_t k) const {
    const size_t reach = size_t(kFloorHalfBins / len_s / bin);
    double high = 0.0;
    for (int dir : {-1, 1}) {
      double low = mag[k];
      for (size_t i = 1; i <= reach && (dir > 0 ? k + i < mag.size() : i <= k); ++i) {
        const double v = mag[dir > 0 ? k + i : k - i];
        low = std::min(low, v);
        if (v > mag[k]) { high = std::max(high, low); break; }
      }
    }
    return high;
  }
};

Spectrum spectrum(std::span<const float> x, double sr) {
  Spectrum s;
  const size_t n = x.size();
  const std::vector<double> w = kaiser(n);
  std::vector<double> wx(n);
  for (size_t i = 0; i < n; ++i) { wx[i] = w[i] * double(x[i]); s.sumw += w[i]; s.sumw2 += w[i] * w[i]; }
  const size_t nfft = next_pow2(4 * n);
  const auto X = rfft(wx, nfft);
  s.len_s = double(n) / sr;
  s.bin = sr / double(nfft);
  s.mag.resize(X.size());
  for (size_t k = 0; k < X.size(); ++k) s.mag[k] = 2.0 * std::abs(X[k]) / s.sumw;
  const size_t half = std::max<size_t>(8, size_t(kFloorHalfBins * double(nfft) / double(n)));
  s.step = std::max<size_t>(1, half / 4);
  std::vector<double> q;
  for (size_t c = 0; c < s.mag.size() + s.step; c += s.step) {
    const size_t lo = c > half ? c - half : 0, hi = std::min(s.mag.size(), c + half + 1);
    q.clear();
    for (size_t k = std::min(lo, hi - 1); k < hi; k += 2) q.push_back(s.mag[k]);
    std::nth_element(q.begin(), q.begin() + std::ptrdiff_t(q.size() / 2), q.end());
    s.floor_log.push_back(std::log(q[q.size() / 2] + 1e-300));
  }
  return s;
}

}

Span active_span(std::span<const float> x, double sr) {
  const size_t B = std::max<size_t>(8, size_t(std::llround(0.002 * sr)));
  const size_t nb = (x.size() + B - 1) / B;
  std::vector<double> e(nb, 0.0);
  double emax = 0.0, total = 0.0;
  float peak = 0.0f;
  for (size_t i = 0; i < x.size(); ++i) {
    e[i / B] += double(x[i]) * double(x[i]);
    peak = std::max(peak, std::abs(x[i]));
  }
  for (double v : e) { emax = std::max(emax, v); total += v; }
  if (!(emax > 0.0)) return {};
  size_t b = 0;
  while (e[b] < 1e-2 * emax) ++b;
  double before = 0.0;
  if (b > 0) {
    std::vector<double> q(e.begin(), e.begin() + std::ptrdiff_t(b));
    std::nth_element(q.begin(), q.begin() + std::ptrdiff_t(b / 2), q.end());
    before = q[b / 2];
  }
  const size_t back = b > 25 ? b - 25 : 0;
  const double quiet = std::max(1e-8 * emax, 4.0 * before);
  while (b > back && e[b - 1] > quiet) --b;
  if (b > 0) --b;
  const double thr = std::max(1e-4 * double(peak), 5.0 * std::sqrt(before / double(B)));
  Span s;
  s.begin = b * B;
  while (s.begin < x.size() && !(std::abs(double(x[s.begin])) > thr)) ++s.begin;
  if (s.begin >= x.size()) s.begin = b * B;
  double tail = 0.0;
  size_t l = nb;
  while (l > 1 && tail + e[l - 1] < 1e-9 * total) tail += e[--l];
  s.end = std::min(x.size(), l * B);
  if (s.end < s.begin) s.end = x.size();
  return s;
}

double lobe_bins() { return std::sqrt(kKaiserBeta * kKaiserBeta + kPi * kPi) / kPi; }

Lines detect(std::span<const float> x, double sr, size_t max_lines) {
  Lines out;
  const Span sp = active_span(x, sr);
  const size_t n = sp.end - sp.begin;
  if (n < 32) return out;
  out.onset = sp.begin;
  const size_t nmin = std::min(n, std::max<size_t>(32, size_t(kMinWindowS * sr)));
  Spectrum longest;
  double len = double(n);
  for (bool first = true; size_t(len) >= nmin; len /= std::sqrt(2.0), first = false) {
    const size_t L = size_t(len);
    Spectrum s = spectrum(x.subspan(sp.begin, L), sr);
    const double lobe = lobe_bins() / s.len_s;
    double mmax = 0.0;
    for (double m : s.mag) mmax = std::max(mmax, m);
    if (2 * L >= n) out.dc_amp = std::max(out.dc_amp, s.mag[0]);
    if (mmax < 1e-8) { if (first) longest = std::move(s); continue; }
    struct Cand { double f, a, snr; };
    std::vector<Cand> cand;
    for (size_t k = size_t(std::ceil(lobe / s.bin)) + 1; k + 1 < s.mag.size(); ++k) {
      const double m = s.mag[k];
      if (!(m > s.mag[k - 1] && m >= s.mag[k + 1] && m >= kRange * mmax)) continue;
      double fl = s.floor_at(double(k) * s.bin);
      if (m < kOverFloor * fl) continue;
      fl = std::max(fl, s.floor_beside(double(k) * s.bin));
      if (m < kOverFloor * fl) continue;
      if (m - s.saddle(k) < (kOverFloor - 1.0) * s.floor_at(double(k) * s.bin)) continue;
      const double a = std::log(s.mag[k - 1] + 1e-300), b = std::log(m), c = std::log(s.mag[k + 1] + 1e-300);
      const double den = a - 2.0 * b + c;
      const double d = den < 0.0 ? std::clamp(0.5 * (a - c) / den, -0.5, 0.5) : 0.0;
      cand.push_back({(double(k) + d) * s.bin, std::exp(b - 0.25 * (a - c) * d), m / fl});
    }
    keep_loudest(cand, max_lines, [](const Cand& c) { return 20.0 * std::log10(c.a); }, [](const Cand& c) { return c.f; });
    const size_t known = out.line.size();
    for (const Cand& c : cand) {
      const double sigma = 0.5 / (s.len_s * std::min(c.snr, 1e5));
      const auto from = out.line.begin(), to = out.line.begin() + std::ptrdiff_t(known);
      auto it = std::lower_bound(from, to, c.f - 1.5 * lobe, [](const Line& l, double f) { return l.freq < f; });
      size_t nearby = 0, around = 0;
      Line* same = nullptr;
      for (; it != to && it->freq <= c.f + 1.5 * lobe; ++it) {
        ++around;
        if (std::abs(it->freq - c.f) <= lobe) { ++nearby; same = &*it; }
        if (std::abs(it->freq - c.f) <= 1.0 / s.len_s) ++it->seen;
      }
      if (nearby == 0) {
        out.line.push_back({c.f, c.a, c.a, s.len_s, sigma, 0.0, 1});
      } else if (around == 1) {
        same->amp_max = std::max(same->amp_max, c.a);
        if (sigma < same->sigma_hz) { same->freq = c.f; same->amp = c.a; same->window_s = s.len_s; same->sigma_hz = sigma; }
      }
    }
    std::sort(out.line.begin(), out.line.end(), [](const Line& p, const Line& q) { return p.freq < q.freq; });
    if (first) longest = std::move(s);
  }
  const std::vector<Line> found = out.line;
  std::erase_if(out.line, [&](const Line& l) {
    if (l.seen > 1) return false;
    return std::any_of(found.begin(), found.end(), [&](const Line& m) {
      return std::abs(m.freq - l.freq) < 3.0 * lobe_bins() / l.window_s && m.amp_max > 10.0 * l.amp_max;
    });
  });
  for (Line& l : out.line) {
    const double m = longest.floor_at(l.freq) * longest.sumw / 2.0;
    l.noise = m * m / 0.6931471805599453 / longest.sumw2;
  }
  return out;
}

Track::Track(std::span<const float> x, double sr, size_t onset, const Line& line, double d_hz, double min_len_s)
    : sr_(sr) {
  const size_t n = x.size() - onset;
  total_s_ = double(n) / sr;
  const double len = std::max({1.08 * lobe_bins() / d_hz, kMinFrameS, min_len_s}) * sr;
  len_ = len < double(n) ? std::max<size_t>(16, size_t(len)) : n;
  per_frame_ = double(n) / double(len_) < 16.0 ? 32 : 8;
  hop_ = std::max<size_t>(1, len_ / per_frame_);
  w_ = kaiser(len_);
  double sumw2 = 0.0;
  for (double v : w_) { sumw_ += v; sumw2 += v * v; }
  noise_pow_ = 4.0 * line.noise * sumw2 / (sumw_ * sumw_);
  std::vector<double> re(n), im(n);
  const double dw = 2.0 * kPi * line.freq / sr;
  const std::complex<double> rot(std::cos(dw), -std::sin(dw));
  for (size_t b = 0; b < n; b += 256) {
    const double ph = std::fmod(line.freq / sr * double(b), 1.0) * 2.0 * kPi;
    double zr = std::cos(ph), zi = -std::sin(ph);
    for (size_t i = b; i < std::min(n, b + 256); ++i) {
      const double v = double(x[onset + i]);
      re[i] = v * zr;
      im[i] = v * zi;
      const double t = zr * rot.real() - zi * rot.imag();
      zi = zr * rot.imag() + zi * rot.real();
      zr = t;
    }
  }
  std::vector<std::complex<double>>& z = z_;
  for (size_t s = 0; s + len_ <= n; s += hop_) {
    double r[4] = {}, q[4] = {};
    size_t i = 0;
    for (; i + 4 <= len_; i += 4)
      for (size_t j = 0; j < 4; ++j) { r[j] += w_[i + j] * re[s + i + j]; q[j] += w_[i + j] * im[s + i + j]; }
    for (; i < len_; ++i) { r[0] += w_[i] * re[s + i]; q[0] += w_[i] * im[s + i]; }
    const std::complex<double> v(2.0 * (r[0] + r[1] + r[2] + r[3]) / sumw_, 2.0 * (q[0] + q[1] + q[2] + q[3]) / sumw_);
    z.push_back(v);
    pow_.push_back(std::norm(v));
    if (pow_.back() > pow_[imax_]) imax_ = pow_.size() - 1;
  }
  drift_.assign(z.size(), 0.0);
  for (size_t i = 1; i < z.size(); ++i)
    drift_[i] = std::arg(z[i] * std::conj(z[i - 1])) / (2.0 * kPi) * double(len_) / double(hop_);
  if (z.size() > 1) drift_[0] = drift_[1];
}

double Track::peak_snr() const { return pow_.empty() ? 0.0 : pow_[imax_] / std::max(noise_pow_, 1e-300); }

Track::Pitch Track::pitch() const {
  Pitch out;
  if (z_.size() <= per_frame_) return out;
  std::vector<std::pair<double, double>> v;
  double sw = 0.0, sf = 0.0, noise = 0.0;
  for (size_t i = per_frame_; i < z_.size(); ++i) {
    const std::complex<double> c = z_[i] * std::conj(z_[i - per_frame_]);
    const double w = std::abs(c), f = std::arg(c) / (2.0 * kPi);
    v.push_back({f, w});
    sw += w;
    sf += w * f;
    noise += noise_pow_;
  }
  if (!(sw > 0.0)) return out;
  const double mean = sf / sw;
  double var = 0.0;
  for (const auto& [f, w] : v) var += w * (f - mean) * (f - mean);
  var = std::max(0.0, var / sw - 2.0 * noise / sw / (4.0 * kPi * kPi));
  const double unit = sr_ / double(per_frame_ * hop_);
  out.known = true;
  out.offset_hz = mean * unit;
  out.wander_hz = std::sqrt(var) * unit;
  return out;
}

Track::Fit Track::fit(double from_db, double to_db) const {
  Fit out;
  if (!usable()) return out;
  const double top = pow_[imax_] - noise_pow_;
  if (!(top > 0.0)) return out;
  struct P { double t, db, w, d; };
  std::vector<P> p;
  bool in = false;
  for (size_t i = imax_; i < pow_.size(); ++i) {
    if (pow_[i] < 10.0 * noise_pow_ || !(pow_[i] > 0.0)) break;
    const double db = 10.0 * std::log10((pow_[i] - noise_pow_) / top);
    if (db < to_db) break;
    in = in || db <= from_db;
    if (in) p.push_back({time(i), db, 1.0 / (noise_pow_ / pow_[i] + 1e-3), drift_[i]});
  }
  if (p.size() < 6) return out;
  struct Reg { double slope, rms, err; };
  const double overlap = 3.5 * double(len_) / double(hop_) / 8.0;
  auto reg = [overlap](const P* a, const P* b) {
    double sw = 0, st = 0, sd = 0, stt = 0, std_ = 0, r = 0;
    for (const P* q = a; q != b; ++q) { sw += q->w; st += q->w * q->t; sd += q->w * q->db; }
    const double tm = st / sw, dm = sd / sw;
    for (const P* q = a; q != b; ++q) { stt += q->w * (q->t - tm) * (q->t - tm); std_ += q->w * (q->t - tm) * (q->db - dm); }
    const double k = std_ / stt;
    for (const P* q = a; q != b; ++q) { const double e = q->db - dm - k * (q->t - tm); r += q->w * e * e; }
    return Reg{k, std::sqrt(r / sw), std::sqrt(overlap * r / double(b - a) / stt)};
  };
  const Reg all = reg(p.data(), p.data() + p.size());
  out.slope_db_s = all.slope;
  const double fall = -all.slope * (p.back().t - p.front().t);
  if (!(fall > 0.0)) return out;
  if (all.rms > 0.05 * fall || 2.0 * all.err > -0.05 * all.slope) return out;
  const double snr_top = pow_[imax_] / std::max(noise_pow_, 1e-300);
  if (all.rms > std::max(0.01, 150.0 / std::sqrt(snr_top))) return out;
  if (p.size() >= 12) {
    const size_t m = p.size() / 2;
    const Reg a = reg(p.data(), p.data() + m), b = reg(p.data() + m, p.data() + p.size());
    if (std::abs(a.slope - b.slope) > -0.25 * all.slope + 3.0 * std::hypot(a.err, b.err)) return out;
  }
  double sw = 0, sd = 0;
  for (const P& q : p) { sw += q.w; sd += q.w * q.d * q.d; }
  if (std::sqrt(sd / sw) > 0.3) return out;
  out.ok = true;
  return out;
}

double Track::gain(double slope) const {
  const double a = -slope / kDbPerNeper / sr_;
  double s = 0.0;
  for (size_t i = 0; i < len_; ++i) s += w_[i] * std::exp(-a * double(i));
  return s / sumw_;
}

Track::Onset Track::onset() const {
  Onset o;
  if (!usable()) return o;
  const double top = pow_[imax_] - noise_pow_;
  if (!(top > 0.0)) return o;
  const double db = 10.0 * std::log10(top);
  const Fit full = fit(0.0, -50.0);
  if (full.ok) {
    o.slope_db_s = full.slope_db_s;
    o.db = db - 20.0 * std::log10(gain(full.slope_db_s));
    return o;
  }
  const size_t j = std::min(pow_.size() - 1, imax_ + per_frame_);
  const size_t held = std::min(pow_.size() - 1, imax_ + 4 * per_frame_);
  if (pow_[j] > 0.8 * pow_[imax_] && pow_[held] > 0.8 * pow_[imax_]) o.db = db;
  return o;
}

double Track::mean_db(const Onset& o) const {
  if (pow_.size() < 2) return kNan;
  const double half = 0.5 * frame_s();
  const double g = gain(o.slope_db_s) * std::pow(10.0, -o.slope_db_s * half / 20.0);
  auto level = [&](size_t i) { return std::max(0.0, pow_[i] - noise_pow_) / (g * g); };
  double e = 0.0;
  for (size_t i = 1; i < pow_.size(); ++i) e += 0.5 * (level(i - 1) + level(i)) * double(hop_) / sr_;
  const double p0 = level(0), p1 = level(pow_.size() - 1);
  double head = p0;
  if (imax_ == 0 && std::isfinite(o.db) && p0 > 0.0) {
    const double a = std::pow(10.0, o.db / 10.0);
    if (a > 1.0001 * p0) head = (a - p0) / std::log(a / p0);
  }
  if (!std::isfinite(o.db) && imax_ < per_frame_ && half * p0 > 0.05 * e) return kNan;
  e += half * head + (total_s_ - time(pow_.size() - 1)) * p1;
  return 10.0 * std::log10(e / total_s_ + 1e-300);
}

}
