// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/gui/golden.h>
#include <imgui.h>
#include <pmo/gui/ui.h>

#include <cstdio>
#include <string>

#include "gui_test_util.h"

using namespace pmo::gui;

namespace {
Image make_image(int w, int h) {
  Image im;
  im.width = w;
  im.height = h;
  im.rgba.resize(size_t(w) * h * 4);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      uint8_t* p = &im.rgba[(size_t(y) * w + x) * 4];
      p[0] = uint8_t(x * 7);
      p[1] = uint8_t(y * 5);
      p[2] = uint8_t(100 + x + y);
      p[3] = 255;
    }
  return im;
}
void bump(Image& im, int x, int y, int ch, int by) { im.rgba[(size_t(y) * im.width + x) * 4 + ch] += uint8_t(by); }

bool save(const Image& im, const std::string& path) {
  UiConfig c;
  c.width = im.width;
  c.height = im.height;
  Ui ui(c);
  ui.set_scene([&] {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    for (int y = 0; y < im.height; ++y)
      for (int x = 0; x < im.width; ++x) {
        const uint8_t* p = &im.rgba[(size_t(y) * im.width + x) * 4];
        dl->AddRectFilled(ImVec2(float(x), float(y)), ImVec2(float(x + 1), float(y + 1)),
                          IM_COL32(p[0], p[1], p[2], 255));
      }
  });
  ui.settle();
  return ui.write_png(path);
}
}

TEST_CASE("compare_images: tolerance is per channel and inclusive") {
  Image a = make_image(16, 16);
  Image b = a;
  CHECK(compare_images(a, b).bad_pixels == 0);
  CHECK(compare_images(a, b).max_delta == 0);

  bump(b, 3, 4, 1, 2);
  auto r2 = compare_images(a, b);
  CHECK(r2.same_size);
  CHECK(r2.max_delta == 2);
  CHECK(r2.bad_pixels == 0);

  bump(b, 5, 6, 2, 3);
  auto r3 = compare_images(a, b);
  CHECK(r3.max_delta == 3);
  CHECK(r3.bad_pixels == 1);
  CHECK(compare_images(a, b, 3).bad_pixels == 0);

  Image c = make_image(16, 15);
  CHECK_FALSE(compare_images(a, c).same_size);
}

TEST_CASE("check_golden: passes within 2/255, fails beyond it and writes a diff PNG") {
  const std::string dir = PMO_TEST_TMP_DIR;
  const std::string golden = dir + "/golden_selftest.png";
  const std::string diff = dir + "/golden_selftest_diff.png";
  std::remove(diff.c_str());

  Image a = make_image(24, 12);
  REQUIRE(save(a, golden));

  Image back;
  REQUIRE(load_png(golden, back));
  REQUIRE(back.width == 24);
  REQUIRE(back.height == 12);
  CHECK(compare_images(a, back, 0).bad_pixels == 0);

  CHECK(check_golden(a, golden, diff).ok);

  Image near_image = a;
  bump(near_image, 2, 2, 0, 2);
  CHECK(check_golden(near_image, golden, diff).ok);

  Image far_image = a;
  bump(far_image, 7, 3, 2, 3);
  auto res = check_golden(far_image, golden, diff);
  CHECK_FALSE(res.ok);
  CHECK(res.max_delta == 3);
  CHECK(res.bad_pixels == 1);
  CHECK_FALSE(res.message.empty());

  Image d;
  REQUIRE(load_png(diff, d));
  CHECK(d.width == 24);
  CHECK(d.height == 12);

  CHECK_FALSE(check_golden(make_image(10, 10), golden, diff).ok);
  CHECK_FALSE(check_golden(a, dir + "/does_not_exist.png", diff).ok);
}
