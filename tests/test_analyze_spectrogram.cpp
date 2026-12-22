// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "support/synth.h"

using namespace pmo::analyze;

namespace {
std::vector<uint8_t> slurp(const std::string& p) {
  std::ifstream f(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}
uint32_t be32(const std::vector<uint8_t>& b, size_t o) {
  return (uint32_t(b[o]) << 24) | (uint32_t(b[o + 1]) << 16) | (uint32_t(b[o + 2]) << 8) | b[o + 3];
}
}

TEST_CASE("a PNG of the requested size is written") {
  const double sr = 48000.0;
  auto x = pmot::render({{440.0, 0.5}, {3000.0, 0.1, 1.0}}, sr, 1.0);
  struct Size { int w, h; };
  for (Size s : {Size{640, 320}, Size{1024, 512}, Size{300, 200}}) {
    SpectrogramOptions opt;
    opt.width = s.w; opt.height = s.h;
    const std::string path = pmot::tmp_path("spec.png");
    std::string err;
    REQUIRE_MESSAGE(write_spectrogram_png(path, x, sr, opt, &err), err);
    auto b = slurp(path);
    REQUIRE(b.size() > 57);
    const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    CHECK(std::equal(sig, sig + 8, b.begin()));
    CHECK(be32(b, 8) == 13);
    CHECK(std::string(b.begin() + 12, b.begin() + 16) == "IHDR");
    CHECK(be32(b, 16) == uint32_t(s.w));
    CHECK(be32(b, 20) == uint32_t(s.h));
    CHECK(std::string(b.end() - 8, b.end() - 4) == "IEND");
  }
}

TEST_CASE("two runs on the same input give byte-identical files") {
  const double sr = 48000.0;
  auto x = pmot::render({{440.0, 0.5}, {3000.0, 0.1, 1.0, 0.5}}, sr, 1.0);
  SpectrogramOptions opt;
  opt.width = 512; opt.height = 256;
  const std::string p1 = pmot::tmp_path("spec_a.png"), p2 = pmot::tmp_path("spec_b.png");
  REQUIRE(write_spectrogram_png(p1, x, sr, opt));
  REQUIRE(write_spectrogram_png(p2, x, sr, opt));
  CHECK(slurp(p1) == slurp(p2));
}

TEST_CASE("different input gives a different image") {
  const double sr = 48000.0;
  SpectrogramOptions opt;
  opt.width = 256; opt.height = 128;
  const std::string p1 = pmot::tmp_path("spec_c.png"), p2 = pmot::tmp_path("spec_d.png");
  REQUIRE(write_spectrogram_png(p1, pmot::sine(440.0, 0.5, sr, 1.0), sr, opt));
  REQUIRE(write_spectrogram_png(p2, pmot::sine(4400.0, 0.5, sr, 1.0), sr, opt));
  CHECK(slurp(p1) != slurp(p2));
}

TEST_CASE("an unwritable path returns false with a message") {
  SpectrogramOptions opt;
  std::string err;
  CHECK_FALSE(write_spectrogram_png("/nonexistent_dir_pmo/x.png", pmot::sine(440.0, 0.5, 48000.0, 0.2), 48000.0, opt, &err));
  CHECK_FALSE(err.empty());
}
