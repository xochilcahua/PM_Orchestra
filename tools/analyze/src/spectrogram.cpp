// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/analyze/measure.h>

#include <stb_image_write.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>

#include "dsp.h"

namespace pmo::analyze {
using namespace detail;

namespace {
void colour(double t, uint8_t* rgb) {
  static const double stops[5][3] = {{0, 0, 0}, {60, 0, 100}, {200, 40, 80}, {250, 170, 30}, {255, 255, 230}};
  t = std::clamp(t, 0.0, 1.0) * 4.0;
  const int i = std::min(3, int(t));
  const double u = t - i;
  for (int c = 0; c < 3; ++c) rgb[c] = uint8_t(std::lround(stops[i][c] + u * (stops[i + 1][c] - stops[i][c])));
}
}

bool write_spectrogram_png(const std::string& path, std::span<const float> x, double sr,
                           const SpectrogramOptions& opt, std::string* err) {
  auto fail = [&](const std::string& m) { if (err) *err = m; return false; };
  if (opt.width < 1 || opt.height < 2) return fail("bad spectrogram size");
  const size_t W = size_t(opt.width), H = size_t(opt.height);
  const size_t nfft = sr > 64000.0 ? 8192 : 4096;
  const double nyq = 0.5 * sr, bin = sr / double(nfft);
  const double fmin = std::min(opt.min_hz, nyq * 0.5);
  std::vector<double> win(nfft);
  double sumw = 0.0;
  for (size_t i = 0; i < nfft; ++i) { win[i] = 0.5 - 0.5 * std::cos(2.0 * kPi * (double(i) + 0.5) / double(nfft)); sumw += win[i]; }
  std::vector<uint8_t> img(W * H * 3, 0);
  std::vector<double> frame(nfft), db(nfft / 2 + 1);
  auto edge = [&](double r) { return fmin * std::pow(nyq / fmin, 1.0 - r / double(H)); };
  for (size_t c = 0; c < W; ++c) {
    const double centre = (double(c) + 0.5) / double(W) * double(x.size());
    const int64_t start = int64_t(std::llround(centre)) - int64_t(nfft / 2);
    for (size_t i = 0; i < nfft; ++i) {
      const int64_t j = start + int64_t(i);
      const bool in = j >= 0 && uint64_t(j) < x.size() && std::isfinite(x[size_t(j)]);
      frame[i] = in ? win[i] * double(x[size_t(j)]) : 0.0;
    }
    const auto X = rfft(frame, nfft);
    for (size_t k = 0; k < X.size(); ++k) db[k] = 20.0 * std::log10(2.0 * std::abs(X[k]) / sumw + 1e-30);
    for (size_t r = 0; r < H; ++r) {
      const double flo = edge(double(r) + 1.0), fhi = edge(double(r));
      const double klo = flo / bin, khi = fhi / bin;
      double v;
      if (khi - klo < 1.0) {
        const double k = 0.5 * (klo + khi);
        const size_t k0 = std::min(size_t(k), db.size() - 2);
        const double u = std::min(1.0, k - double(k0));
        v = db[k0] + u * (db[k0 + 1] - db[k0]);
      } else {
        const size_t a = size_t(std::ceil(klo)), b = std::min(size_t(std::floor(khi)), db.size() - 1);
        v = -1e30;
        for (size_t k = a; k <= b; ++k) v = std::max(v, db[k]);
      }
      colour((v - opt.min_db) / (opt.max_db - opt.min_db), &img[(r * W + c) * 3]);
    }
  }
  for (double f : {100.0, 1000.0, 10000.0}) {
    if (f <= fmin || f >= nyq) continue;
    const size_t r = std::min(H - 1, size_t(std::lround((1.0 - std::log(f / fmin) / std::log(nyq / fmin)) * double(H))));
    for (size_t xx = 0; xx < std::min<size_t>(W, 8); ++xx) for (int c = 0; c < 3; ++c) img[(r * W + xx) * 3 + size_t(c)] = 255;
  }
  stbi_write_png_compression_level = 9;
  if (!stbi_write_png(path.c_str(), int(W), int(H), 3, img.data(), int(W * 3))) return fail("cannot write " + path);
  return true;
}

}
