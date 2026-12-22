// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/gui/golden.h>
#include <pmo/gui/ui.h>

#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

TEST_CASE("pmo_analyze and pmo_gui_harness link one stb_image_write implementation") {
  std::vector<float> x(4800);
  for (size_t i = 0; i < x.size(); ++i) x[i] = float(0.5 * std::sin(2.0 * 3.141592653589793 * 440.0 * double(i) / 48000.0));
  const std::string png = (std::filesystem::temp_directory_path() / "pmo_stb_once.png").string();
  std::string error;
  CHECK(pmo::analyze::write_spectrogram_png(png, x, 48000.0, {}, &error));
  pmo::gui::Image loaded;
  CHECK(pmo::gui::load_png(png, loaded));
  pmo::gui::UiConfig cfg;
  cfg.width = 32;
  cfg.height = 32;
  pmo::gui::Ui ui(cfg);
  ui.set_scene([] { ImGui::TextUnformatted("x"); });
  ui.step();
  CHECK(!ui.png_bytes().empty());
}
