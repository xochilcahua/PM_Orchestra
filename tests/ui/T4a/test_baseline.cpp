// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <imgui.h>
#include <patchbay/patchbay.h>
#include <patchbay/patch_editor.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::string slurp(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::string fixture_path(const char* name) { return std::string(PMO_FIXTURES_DIR) + "/" + name; }

}

struct SizeResult {
  const char* label;
  int width;
  int height;
};

std::vector<double> measure(pmo::ui::PatchEditor& ed, int width, int height) {
  ImGuiContext* ctx = ImGui::CreateContext();
  ImGui::SetCurrentContext(ctx);
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.LogFilename = nullptr;
  io.DisplaySize = ImVec2(float(width), float(height));
  io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
  io.DeltaTime = 1.0f / 60.0f;
  io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
  io.ConfigMacOSXBehaviors = false;
  ImGui::GetStyle().AntiAliasedLinesUseTex = false;
  io.Fonts->AddFontDefault();

  std::vector<double> runs;
  {
    pmo::ui::Patchbay present(ed);
    auto frame = [&] {
      ImGui::NewFrame();
      present.draw("patchbay");
      ImGui::Render();
    };
    for (int i = 0; i < 4; ++i) frame();
    for (int i = 0; i < 9; ++i) {
      const auto t0 = std::chrono::steady_clock::now();
      frame();
      const auto t1 = std::chrono::steady_clock::now();
      runs.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
    }
  }
  ImGui::DestroyContext(ctx);
  std::sort(runs.begin(), runs.end());
  return runs;
}

TEST_CASE("T4a baseline: the present Patch Bay view renders 100 Modules") {
  pmo::ensure_builtin_modules();
  pmo::ui::PatchEditor ed(pmo::Registry::global());
  const std::string text = slurp(fixture_path("stress100.json"));
  REQUIRE_FALSE(text.empty());
  const pmo::LoadResult loaded = ed.load(text);
  REQUIRE_MESSAGE(loaded.ok, loaded.error);
  REQUIRE(ed.patch().modules.size() == 100);

  const SizeResult sizes[] = {{"800x500", 800, 500}, {"1344x756", 1344, 756}};
  std::ostringstream report;
  for (const SizeResult& sz : sizes) {
    const std::vector<double> runs = measure(ed, sz.width, sz.height);
    const double median = runs[4];
    std::printf("BENCH t4a_baseline_present_patchbay modules=100 size=%s median_ms=%.4f\n", sz.label, median);
    report << "size=" << sz.label << "\nmin_ms=" << runs.front() << "\nmedian_ms=" << median
           << "\nmax_ms=" << runs.back() << "\n";
    CHECK(median > 0.0);
    CHECK(std::isfinite(median));
    CHECK(median < 1000.0);
  }
  std::filesystem::create_directories(PMO_EVIDENCE_DIR);
  std::ofstream out(std::string(PMO_EVIDENCE_DIR) + "/baseline.txt", std::ios::trunc);
  out << "view=present_Patchbay\nmodules=100\nfixture=stress100.json\nplatform="
      << (sizeof(void*) == 8 ? "64-bit" : "32-bit") << "\nruns=9\n" << report.str();
}
