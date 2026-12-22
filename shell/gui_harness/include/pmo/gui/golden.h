// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>

#include <string>

namespace pmo::gui {

bool load_png(const std::string& path, Image& out);

struct CompareResult {
  bool same_size = false;
  int max_delta = 0;
  size_t bad_pixels = 0;
  Image diff;
};
CompareResult compare_images(const Image& actual, const Image& expected, int tolerance = 2);

struct GoldenResult {
  bool ok = false;
  std::string message;
  int max_delta = 0;
  size_t bad_pixels = 0;
};
GoldenResult check_golden(const Image& actual, const std::string& golden_path,
                          const std::string& diff_png_path, int tolerance = 2);

}
