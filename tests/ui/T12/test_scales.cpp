// SPDX-License-Identifier: GPL-3.0-or-later
#include "../T11/graphics_rig.h"

#include <chrono>
#include <iostream>

using namespace graphictest;
using t4btest::Rig;

namespace {

constexpr const char* kTypes[] = {"envelope", "lfo",    "filter",    "analog_filter", "analog_osc", "wavetable",
                                  "operator", "additive", "modal",   "blown",         "strike",     "particles",
                                  "eq",       "drive",  "delay",     "reverb",        "compressor", "audio_out"};

pmo::Patch all_drawn() {
  pmo::Patch patch;
  uint32_t id = 0;
  for (const char* type : kTypes) {
    pmo::PatchModule m = sounding(type);
    m.density = pmo::ModuleDensity::Expanded;
    m.pos = {30.0 + 290.0 * (id % 6), 30.0 + 560.0 * (id / 6)};
    m.id = ++id;
    patch.modules.push_back(std::move(m));
  }
  return patch;
}

}

TEST_CASE("Graphics at 75 to 200 % UI scale: inside the box, clear of the controls, and visible") {
  for (float scale : {0.75f, 1.0f, 1.25f, 1.5f, 2.0f})
    for (const char* type : kTypes) {
      INFO(type, " at ", scale);
      Rig rig(int(500 * scale), int(800 * scale), scale);
      show(rig, sounding(type));
      const auto frame = rig.h().rect("patchbay/box/1/graphic");
      CHECK(t4btest::inside(frame, rig.h().rect("patchbay/box/1")));
      for (const std::string& name : rig.h().names())
        if (name.rfind("patchbay/box/1/param/", 0) == 0) CHECK_FALSE(t4btest::overlaps(frame, rig.h().rect(name)));
      CHECK(t4btest::count_near(rig.h(), frame, rig.h().theme().colors().color.bg, 3) <
            t4btest::count_near(rig.h(), frame, rig.h().theme().colors().color.bg, 255));
      if (std::string(type) == "wavetable" || std::string(type) == "eq")
        picture(rig, std::string("scale_") + type + "_" + std::to_string(int(scale * 100)));
    }
}

TEST_CASE("Graphics: a frame with 100 expanded, drawn Modules stays within 4 ms of CPU time") {
  pmo::ensure_builtin_modules();
  for (float zoom : {0.17f, 0.66f}) {
    pmo::Patch patch;
    for (uint32_t i = 0; i < 100; ++i) {
      pmo::PatchModule m = sounding(kTypes[i % 17]);
      m.id = i + 1;
      m.density = pmo::ModuleDensity::Expanded;
      m.pos = {20.0 + 290.0 * (i % 14), 20.0 + 560.0 * (i / 14)};
      patch.modules.push_back(std::move(m));
    }
    pmo::ui::PatchEditor ed(pmo::Registry::global());
    ed.replace_patch(patch);
    ImGuiContext* ctx = ImGui::CreateContext();
    ImGui::SetCurrentContext(ctx);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.DisplaySize = {1344.0f, 756.0f};
    io.DeltaTime = 1.0f / 60.0f;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
    const pmo::ui::FontSet fonts = pmo::ui::load_tad_fonts(io, false);
    pmo::ui::Theme theme;
    theme.apply_to_context(&fonts);
    std::vector<double> runs;
    {
      pmo::ui::PatchBay bay(ed, theme, fonts);
      bay.set_view({0.0f, 0.0f, zoom});
      for (int i = 0; i < 30; ++i) {
        const auto start = std::chrono::steady_clock::now();
        ImGui::NewFrame();
        t4btest::host_begin(1344, 756);
        bay.draw("patchbay", {0.0f, 0.0f, 1344.0f, 756.0f});
        t4btest::host_end();
        ImGui::Render();
        if (i >= 9)
          runs.push_back(
              std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
      }
    }
    ImGui::DestroyContext(ctx);
    std::sort(runs.begin(), runs.end());
    std::cout << "BENCH 100 drawn Modules at zoom " << zoom << ": median " << runs[10] << " ms\n";
    CHECK(runs[10] <= kFrameBudgetMs);
  }
}

TEST_CASE("Graphics: every Module together, near, mid and far, light and dark") {
  for (auto mode : {pmo::ui::ThemeMode::Light, pmo::ui::ThemeMode::Dark})
    for (float zoom : {1.0f, 0.5f, 0.3f}) {
      Rig rig(int(1780 * zoom), int(1740 * zoom), 1.0f, mode);
      rig.ed().replace_patch(all_drawn());
      rig.bay().set_view({0.0f, 0.0f, zoom});
      rig.h().settle();
      for (uint32_t id = 1; id <= 18; ++id)
        CHECK(rig.h().has("patchbay/box/" + std::to_string(id) + "/graphic"));
      picture(rig, std::string("all_") + (mode == pmo::ui::ThemeMode::Dark ? "dark_" : "light_") +
                       std::to_string(int(zoom * 100)));
    }
}

TEST_CASE("Graphics: the frame keeps all four edges at every zoom") {
  Rig rig(800, 700);
  show(rig, sounding("filter"));
  const auto& col = rig.h().theme().colors().color;
  for (float zoom = 0.66f; zoom < 1.3f; zoom += 0.037f) {
    INFO("zoom ", zoom);
    rig.bay().set_view({7.3f, 5.1f, zoom});
    rig.h().settle();
    const auto f = rig.h().rect("patchbay/box/1/graphic");
    const float across = 0.8f * f.w(), down = 0.8f * f.h();
    CHECK(t4btest::count_near(rig.h(), {f.x0 + 8, f.y0 - 1, f.x1 - 8, f.y0 + 2}, col.border_subtle, 3) > across);
    CHECK(t4btest::count_near(rig.h(), {f.x0 + 8, f.y1 - 2, f.x1 - 8, f.y1 + 1}, col.border_subtle, 3) > across);
    CHECK(t4btest::count_near(rig.h(), {f.x0 - 1, f.y0, f.x0 + 2, f.y1}, col.border_subtle, 3) > down);
    CHECK(t4btest::count_near(rig.h(), {f.x1 - 2, f.y0, f.x1 + 1, f.y1}, col.border_subtle, 3) > down);
  }
}

TEST_CASE("Graphics: the documented size of every expanded box is the real one") {
  pmo::ensure_builtin_modules();
  const std::string page = t4btest::slurp(std::string(PMO_SOURCE_DIR) + "/docs/design/ui-v14-patchbay-canvas.md");
  for (const pmo::RegistryEntry& entry : pmo::Registry::global().entries()) {
    pmo::Patch patch;
    pmo::PatchModule m;
    m.id = 1;
    m.type = entry.info->type;
    m.density = pmo::ModuleDensity::Expanded;
    patch.modules.push_back(m);
    const pmo::ui::Rect box = pmo::ui::layout_canvas_boxes(patch, pmo::Registry::global()).at(0).world;
    char row[128];
    std::snprintf(row, sizeof row, "| `%s` | %g x %g |", m.type.c_str(), double(box.w()), double(box.h()));
    if (std::getenv("PMO_PRINT_BOXES") != nullptr) std::cout << row << "\n";
    CHECK_MESSAGE(page.find(row) != std::string::npos, row);
  }
}
