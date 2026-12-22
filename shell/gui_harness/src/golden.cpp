// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/gui/golden.h>

#include <stb_image.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>

#include "png_io.h"

namespace pmo::gui {

bool load_png(const std::string& path, Image& out) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  if (bytes.empty()) return false;
  int w = 0, h = 0, n = 0;
  unsigned char* px = stbi_load_from_memory(bytes.data(), int(bytes.size()), &w, &h, &n, 4);
  if (!px) return false;
  out.width = w;
  out.height = h;
  out.rgba.assign(px, px + size_t(w) * size_t(h) * 4);
  stbi_image_free(px);
  return true;
}

CompareResult compare_images(const Image& actual, const Image& expected, int tolerance) {
  CompareResult r;
  r.same_size = actual.width == expected.width && actual.height == expected.height;
  if (!r.same_size) return r;
  r.diff.width = actual.width;
  r.diff.height = actual.height;
  r.diff.rgba.assign(actual.rgba.size(), 255);
  for (size_t i = 0; i < actual.rgba.size(); i += 4) {
    int d = 0;
    for (int k = 0; k < 4; ++k) d = std::max(d, std::abs(int(actual.rgba[i + size_t(k)]) - int(expected.rgba[i + size_t(k)])));
    r.max_delta = std::max(r.max_delta, d);
    const bool bad = d > tolerance;
    if (bad) ++r.bad_pixels;
    const int grey = (int(actual.rgba[i]) + int(actual.rgba[i + 1]) + int(actual.rgba[i + 2])) / 6;
    r.diff.rgba[i + 0] = uint8_t(bad ? 255 : grey);
    r.diff.rgba[i + 1] = uint8_t(bad ? 0 : grey);
    r.diff.rgba[i + 2] = uint8_t(bad ? 0 : grey);
  }
  return r;
}

GoldenResult check_golden(const Image& actual, const std::string& golden_path,
                          const std::string& diff_png_path, int tolerance) {
  GoldenResult res;
  const char* upd = std::getenv("PMO_UPDATE_GOLDEN");
  if (upd && *upd && std::string(upd) != "0") {
    res.ok = detail::write_png_file(golden_path, actual);
    res.message = res.ok ? "golden updated: " + golden_path : "cannot write golden: " + golden_path;
    return res;
  }
  Image expected;
  if (!load_png(golden_path, expected)) {
    res.message = "golden missing or unreadable: " + golden_path;
    return res;
  }
  CompareResult c = compare_images(actual, expected, tolerance);
  if (!c.same_size) {
    res.message = "size mismatch: actual " + std::to_string(actual.width) + "x" + std::to_string(actual.height) +
                  ", golden " + std::to_string(expected.width) + "x" + std::to_string(expected.height);
    detail::write_png_file(diff_png_path, actual);
    return res;
  }
  res.max_delta = c.max_delta;
  res.bad_pixels = c.bad_pixels;
  res.ok = c.bad_pixels == 0;
  if (res.ok) {
    res.message = "matches golden (max delta " + std::to_string(c.max_delta) + ")";
  } else {
    res.message = std::to_string(c.bad_pixels) + " pixels differ by more than " + std::to_string(tolerance) +
                  " (max delta " + std::to_string(c.max_delta) + "); diff: " + diff_png_path;
    detail::write_png_file(diff_png_path, c.diff);
  }
  return res;
}

}
