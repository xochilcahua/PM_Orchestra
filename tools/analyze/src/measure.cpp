// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/analyze/measure.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <numeric>

#include "dsp.h"
#include "partials.h"

namespace pmo::analyze {
using namespace detail;

Levels measure_levels(std::span<const float> x) {
  double sumsq = 0.0, peak = 0.0;
  size_t n = 0;
  for (float f : x) {
    if (!std::isfinite(f)) continue;
    const double v = double(f);
    sumsq += v * v;
    peak = std::max(peak, std::abs(v));
    ++n;
  }
  return {n ? std::sqrt(sumsq / double(n)) : 0.0, peak};
}

ScanResult scan_non_finite(std::span<const float> x) {
  ScanResult r;
  for (size_t i = 0; i < x.size(); ++i) {
    uint32_t u;
    std::memcpy(&u, &x[i], 4);
    const uint32_t e = (u >> 23) & 0xFFu, m = u & 0x7FFFFFu;
    if (e == 0xFFu) {
      if (m != 0) { if (!r.nan_count++) r.first_nan = i; }
      else if (u >> 31) { if (!r.neg_inf_count++) r.first_neg_inf = i; }
      else { if (!r.pos_inf_count++) r.first_pos_inf = i; }
    } else if (e == 0 && m != 0) {
      if (!r.denormal_count++) r.first_denormal = i;
    }
  }
  return r;
}

double dc_mean(std::span<const float> x) {
  double s = 0.0;
  size_t n = 0;
  for (float f : x) if (std::isfinite(f)) { s += double(f); ++n; }
  return n ? s / double(n) : 0.0;
}

SilenceResult detect_silence_onset(std::span<const float> x, double threshold_db) {
  const double thr = std::pow(10.0, threshold_db / 20.0);
  SilenceResult r;
  for (size_t i = 0; i < x.size(); ++i)
    if (std::abs(double(x[i])) > thr) { r.onset_sample = i; return r; }
  r.silent = true;
  return r;
}

namespace {

bool all_finite(std::span<const float> x) {
  return std::all_of(x.begin(), x.end(), [](float v) { return std::isfinite(v); });
}

Peak measure_peak(std::span<const float> x, double sr, const Lines& ls, size_t i, const PeakOptions& opt) {
  const Line& l = ls.line[i];
  Peak p;
  p.freq_hz = l.freq;
  double d = 2.0 * std::min(l.freq, 0.5 * sr - l.freq);
  for (size_t j = i; j-- > 0;)
    if (ls.line[j].amp_max > 1e-5 * l.amp_max) { d = std::min(d, l.freq - ls.line[j].freq); break; }
  for (size_t j = i + 1; j < ls.line.size(); ++j)
    if (ls.line[j].amp_max > 1e-5 * l.amp_max) { d = std::min(d, ls.line[j].freq - l.freq); break; }
  if (ls.dc_amp > 1e-4 * l.amp_max) d = std::min(d, l.freq);
  d = std::max(d, 1e-3);

  Track tr(x, sr, ls.onset, l, d);
  if (tr.usable() && tr.peak_snr() < 1e6) {
    const Track::Fit f = tr.fit(0.0, -20.0);
    const double t60 = f.slope_db_s < 0.0 ? -60.0 / f.slope_db_s : 1e9;
    const double longer = std::min(t60 / 6.0, 0.125 * tr.total_s());
    if (longer > 1.25 * tr.frame_s()) tr = Track(x, sr, ls.onset, l, d, longer);
  }
  const Track::Onset o = tr.onset();
  p.onset_db = o.db;
  p.level_db = tr.mean_db(o);
  if (opt.measure_t60) {
    const Track::Fit f = tr.fit(opt.t60_from_db, opt.t60_to_db);
    if (f.ok && -f.slope_db_s * tr.total_s() >= 1.0) p.t60_s = -60.0 / f.slope_db_s;
  }
  return p;
}

}

std::vector<Peak> find_peaks(std::span<const float> x, double sr, const PeakOptions& opt) {
  std::vector<Peak> out;
  if (!(sr > 0.0) || opt.max_peaks == 0 || !all_finite(x)) return out;
  const size_t cap = std::max<size_t>(256, 2 * std::min<size_t>(opt.max_peaks, 1u << 20));
  const Lines ls = detect(x, sr, cap);
  std::vector<size_t> idx(ls.line.size());
  std::iota(idx.begin(), idx.end(), size_t(0));
  keep_loudest(idx, cap, [&](size_t i) { return 20.0 * std::log10(ls.line[i].amp_max); },
               [&](size_t i) { return ls.line[i].freq; });
  struct Item { Peak p; double db; };
  std::vector<Item> item;
  for (size_t i : idx) {
    const Peak p = measure_peak(x, sr, ls, i, opt);
    const double db = std::isfinite(p.onset_db) ? p.onset_db : 20.0 * std::log10(ls.line[i].amp_max);
    if (db >= opt.min_level_db) item.push_back({p, db});
  }
  keep_loudest(item, opt.max_peaks, [](const Item& i) { return i.db; }, [](const Item& i) { return i.p.freq_hz; });
  for (const Item& i : item) out.push_back(i.p);
  return out;
}

namespace {
constexpr double kMinSubharmonicHz = 20.0;
constexpr double kMinScore = 0.65;
constexpr double kMaxWanderCents = 5.0;
constexpr double kMaxOffsetCents = 2.0;

double harmonic_of(double f, double f0) {
  const double k = std::round(f / f0);
  return k >= 1.0 && std::abs(f - k * f0) <= std::min(0.005 * k, 0.1) * f0 ? k : 0.0;
}
}

F0Result estimate_f0(std::span<const float> x, double sr) {
  if (!(sr > 0.0) || !all_finite(x)) return {};
  const Lines ls = detect(x, sr, 4096);
  if (ls.line.empty()) return {};
  struct L { double f, sigma, a, e; };
  std::vector<L> all, strong;
  double longest = 0.0, amax = 0.0;
  for (const Line& l : ls.line) longest = std::max(longest, l.window_s);
  for (const Line& l : ls.line) {
    all.push_back({l.freq, l.sigma_hz, l.amp * std::sqrt(l.window_s / longest), 0.0});
    amax = std::max(amax, all.back().a);
  }
  double esum = 0.0;
  for (L& l : all) {
    l.e = std::pow(l.a / amax, 1.5);
    if (l.a >= 0.0316 * amax) { strong.push_back(l); esum += l.e; }
  }
  std::vector<size_t> seed(strong.size());
  std::iota(seed.begin(), seed.end(), size_t(0));
  std::stable_sort(seed.begin(), seed.end(), [&](size_t a, size_t b) { return strong[a].a > strong[b].a; });
  if (seed.size() > 24) seed.resize(24);
  for (size_t i = 0; i < std::min<size_t>(8, strong.size()); ++i) seed.push_back(i);
  double best = 0.0, f0 = 0.0;
  for (size_t s : seed)
    for (int m = 1; m <= 20; ++m) {
      const double c = strong[s].f / m;
      if (m > 1 && c < kMinSubharmonicHz) break;
      double e = 0.0, lo = 0.0, hi = 0.0, loud = 0.0, last = 0.0, count = 0.0;
      double spacing = c;
      for (const L& l : strong) {
        const double k = harmonic_of(l.f, spacing);
        if (k == 0.0) continue;
        if (k > last) spacing = std::clamp(l.f / k, spacing, 1.3 * c);
        e += l.e;
        if (lo == 0.0) lo = k;
        if (loud == 0.0 && l.a >= 0.178 * amax) loud = k;
        hi = k;
        if (k != last) ++count;
        last = k;
      }
      if (loud == 0.0) continue;
      const double score = e / esum * std::sqrt(count / (hi - lo + 1.0)) / (1.0 + 0.1 * (loud - 1.0));
      if (score > best * (1.0 + 1e-9) || (score > best * (1.0 - 1e-9) && c > f0)) { best = score; f0 = c; }
    }
  if (best < kMinScore) return {};
  for (int pass = 0; pass < 3; ++pass) {
    double num = 0.0, den = 0.0;
    for (const L& l : all) {
      const double k = harmonic_of(l.f, f0);
      if (k == 0.0 || l.a < 1e-3 * amax) continue;
      const double stretch = 5e-5 * (k * k - 1.0) * f0, v = l.sigma * l.sigma / (k * k) + stretch * stretch + 1e-16 * f0 * f0;
      num += l.f / k / v;
      den += 1.0 / v;
    }
    if (den > 0.0) f0 = num / den;
  }
  const L* top = nullptr;
  for (const L& l : strong)
    if (harmonic_of(l.f, f0) > 0.0 && (!top || l.a > top->a)) top = &l;
  if (!top) return {};
  Line line;
  for (const Line& l : ls.line) if (l.freq == top->f) line = l;
  Track track(x, sr, ls.onset, line, 0.5 * f0);
  const Track::Pitch p = track.pitch();
  const double cent = line.freq * std::log(2.0) / 1200.0;
  if (p.known && (p.wander_hz > kMaxWanderCents * cent || std::abs(p.offset_hz) > kMaxOffsetCents * cent)) return {};
  return {true, f0};
}

double alias_level_db(std::span<const float> x, double sr, double f0) {
  if (!(sr > 0.0) || !all_finite(x)) return kNaN;
  if (!(f0 > 0.0)) {
    const F0Result r = estimate_f0(x, sr);
    if (!r.valid) return kNaN;
    f0 = r.hz;
  }
  constexpr double kBeta = 20.0;
  const double lobe_bin = std::sqrt(kBeta * kBeta + kPi * kPi) / kPi;
  const double max_half = 0.05 * f0;
  const size_t nmin = std::max<size_t>(32, size_t(std::ceil(lobe_bin * sr / max_half)));
  if (x.size() < nmin) return kNaN;

  const Span sp = active_span(x, sr);
  const size_t s0 = sp.begin;
  if (sp.end - s0 < nmin) return kNaN;
  const double mean = dc_mean(x.subspan(s0, sp.end - s0));
  for (size_t n = sp.end - s0; n >= nmin; n = std::min(n - 1, size_t(double(n) / 1.25))) {
    const std::vector<double> w = kaiser(n, kBeta);
    std::vector<double> wx(n);
    const size_t edge = std::min(n / 8, size_t(std::ceil(2.0 * sr / f0)));
    double at_edge = 0.0, plain = 0.0, windowed = 0.0, sumw2 = 0.0;
    for (size_t i = 0; i < n; ++i) {
      const double v = double(x[s0 + i]) - mean;
      wx[i] = w[i] * v;
      plain += v * v;
      windowed += wx[i] * wx[i];
      sumw2 += w[i] * w[i];
      if (i < edge || i + edge >= n) at_edge = std::max(at_edge, w[0] * std::abs(v));
    }
    if (windowed / sumw2 < 0.5 * plain / double(n)) continue;
    const size_t nfft = next_pow2(n);
    const auto X = rfft(wx, nfft);
    const double bin = sr / double(nfft), lobe = lobe_bin * sr / double(n);
    double alias = 0.0, total = 0.0;
    for (size_t k = 1; k < X.size(); ++k) {
      const double f = double(k) * bin;
      if (f <= lobe) continue;
      const double e = std::norm(X[k]) * (k + 1 == X.size() ? 1.0 : 2.0);
      const double m = std::round(f / f0);
      total += e;
      if (m < 1.0 || std::abs(f - m * f0) > std::max(std::min(0.01 * m * f0, max_half), lobe)) alias += e;
    }
    if (!(total > 0.0)) return kNaN;
    if (at_edge * at_edge * sr / f0 > 1e-12 * total / double(nfft)) continue;
    return std::max(-300.0, 10.0 * std::log10(std::max(alias / total, 1e-30)));
  }
  return kNaN;
}

}
