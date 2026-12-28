// SPDX-License-Identifier: GPL-3.0-or-later
#include "preset_rig.h"

#include <imgui_internal.h>
#include <laptop_keys.h>
#include <pmo/live_notes.h>

#include <array>
#include <cmath>
#include <map>
#include <set>

using namespace t15test;

namespace {

constexpr ImU32 kAreaUnderTheAdsrCurve = IM_COL32(0xC9, 0x3B, 0x2B, 0x11);
constexpr ImU32 kAreaUnderAGraphicsCurve = IM_COL32(0xC9, 0x3B, 0x2B, 0x17);

struct Loose {
  std::map<std::string, int> windows;
  std::string first;
  int quads = 0;
};

bool same_point(const ImVec2& a, const ImVec2& b) { return a.x == b.x && a.y == b.y; }

bool upright_box(const ImDrawList& list, unsigned at) {
  const ImDrawIdx* idx = list.IdxBuffer.Data + at;
  if (idx[0] != idx[3] || idx[2] != idx[4]) return false;
  const ImDrawVert &a = list.VtxBuffer[idx[0]], &b = list.VtxBuffer[idx[1]], &c = list.VtxBuffer[idx[2]],
                   &d = list.VtxBuffer[idx[5]];
  if ((a.col & IM_COL32_A_MASK) == 0 || a.col == kAreaUnderTheAdsrCurve ||
      a.col == kAreaUnderAGraphicsCurve)
    return false;
  const ImVec2 white = ImGui::GetDrawListSharedData()->TexUvWhitePixel;
  for (const ImDrawVert* v : {&a, &b, &c, &d})
    if (!same_point(v->uv, white) || v->col != a.col) return false;
  return a.pos.y == b.pos.y && b.pos.x == c.pos.x && c.pos.y == d.pos.y && d.pos.x == a.pos.x;
}

Loose loose_boxes(float density, const std::set<std::string>& apart = {}) {
  Loose out;
  const ImDrawData* data = ImGui::GetDrawData();
  REQUIRE(data != nullptr);
  const auto whole = [&](float v) { return std::abs(v * density - std::round(v * density)) < 0.01f; };
  for (const ImDrawList* list : data->CmdLists) {
    const std::string name = list->_OwnerName != nullptr ? list->_OwnerName : "";
    if (apart.contains(name)) continue;
    for (int at = 0; at + 5 < list->IdxBuffer.Size; at += 3) {
      if (!upright_box(*list, unsigned(at))) continue;
      ++out.quads;
      const ImVec2 lo = list->VtxBuffer[list->IdxBuffer[at]].pos, hi = list->VtxBuffer[list->IdxBuffer[at + 2]].pos;
      if (whole(lo.x) && whole(lo.y) && whole(hi.x) && whole(hi.y)) continue;
      ++out.windows[name];
      if (out.first.empty())
        out.first = name + " " + std::to_string(lo.x) + "," + std::to_string(lo.y) + " to " + std::to_string(hi.x) +
                    "," + std::to_string(hi.y) + " colour " +
                    std::to_string(list->VtxBuffer[list->IdxBuffer[at]].col);
    }
  }
  return out;
}

void check_whole(float density, const std::string& view) {
  const Loose loose = loose_boxes(density);
  CAPTURE(view);
  CAPTURE(loose.first);
  CHECK(loose.quads > 50);
  int count = 0;
  for (const auto& [name, n] : loose.windows) count += n;
  CHECK(count == 0);
}

std::array<int, 4> outline_px(WindowRig& rig, const Rect& r, float density) {
  const pmo::ui::Color ink = rig.h().theme().colors().color.border;
  const auto snap = [&](float v) { return int(std::floor(v * density + 0.501f)); };
  const int x0 = snap(r.x0), y0 = snap(r.y0), x1 = snap(r.x1) - 1, y1 = snap(r.y1) - 1;
  const int inset = int(4.0f * density);
  const auto run = [&](int x, int y, int dx, int dy) {
    int n = 0;
    while (n < 20 && rgba_eq(rig.px(x + n * dx, y + n * dy), ink)) ++n;
    return n;
  };
  return {run(x0 + inset, y0, 0, 1), run(x0 + inset, y1, 0, -1), run(x0, y0 + inset, 1, 0), run(x1, y0 + inset, -1, 0)};
}

void check_outline(WindowRig& rig, const std::string& name, float density, int percent) {
  CAPTURE(name);
  REQUIRE(rig.has(name));
  const int want = std::max(1, int(std::floor(float(percent) / 100.0f * density + 0.501f)));
  const std::array<int, 4> sides = outline_px(rig, rig.rect(name), density);
  for (const int side : sides) CHECK(side == want);
}

template <class Check>
void at_every_scale(int step, bool pictures, Check check) {
  for (const float density : {1.0f, 2.0f}) {
    PresetRig p(fresh_folder("even_lines"), 1344, 756, density, ThemeMode::Light, pictures);
    for (int percent = 75; percent <= 200; percent += step) {
      CAPTURE(density);
      CAPTURE(percent);
      set_scale(p.rig, percent);
      check(p, density, percent);
    }
  }
}

}

TEST_CASE("every box, outline and shadow lies on whole screen pixels at every UI Scale") {
  at_every_scale(5, false, [](PresetRig& p, float density, int) {
    p.open_bay();
    p.click("factory/bell");
    p.rig.click("inspector/tabs_switcher/seg/0");
    check_whole(density, "INFO");
    p.rig.click("inspector/tabs_switcher/seg/1");
    check_whole(density, "CREATE");
    p.rig.click("inspector/tabs_switcher/seg/2");
    check_whole(density, "SETTINGS");
    p.rig.tap(ImGuiKey_1);
    p.rig.settle();
    check_whole(density, "Control Bay");
    p.rig.tap(ImGuiKey_2);
    p.rig.settle();
    check_whole(density, "Patch Bay");
  });
}

TEST_CASE("outlines have the same width on all four sides at every UI Scale") {
  at_every_scale(5, true, [](PresetRig& p, float density, int percent) {
    p.open_bay();
    p.rig.click("inspector/tabs_switcher/seg/1");
    p.rig.move(2.0f, 2.0f);
    p.rig.settle();
    for (const char* name : {"preset/search", "preset/filter", "file/path", "file/open", "preset/card/factory/acid_line",
                             "preset/create/name", "preset/create/author"})
      check_outline(p.rig, name, density, percent);
    p.rig.click("inspector/tabs_switcher/seg/2");
    p.rig.move(2.0f, 2.0f);
    p.rig.settle();
    for (const char* name : {"settings/app/accent", "settings/app/ui_scale"}) check_outline(p.rig, name, density, percent);
  });
}

TEST_CASE("pictures of the human's view: 105 percent on a 2x screen") {
  fs::create_directories(PMO_EVIDENCE_DIR);
  const std::string folder = std::string(PMO_EVIDENCE_DIR) + "/";
  for (const ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark}) {
    const std::string look = mode == ThemeMode::Light ? "light" : "dark";
    const fs::path patches = fresh_folder("human_" + look);
    write_file(patches / "a.json", named_patch("Rainy Rhodes", {"warm", "keys"}, "Ana"));
    PresetRig p(patches, 1280, 800, 2.0f, mode, true);
    set_scale(p.rig, 105);
    p.open_bay();
    p.click("file/a.json");
    p.rig.app().clear_toast();
    p.rig.settle();
    p.rig.ui().write_png(folder + "human_presets_" + look + ".png");
    p.rig.click("inspector/tabs_switcher/seg/1");
    p.rig.move(2.0f, 2.0f);
    p.rig.settle();
    p.rig.ui().write_png(folder + "human_create_" + look + ".png");
    pmo::LiveNotes notes;
    pmo::gui::LaptopKeys keys(notes, pmo::gui::KeyCodes::Mac);
    keys.set_on(true);
    WindowRig alone(1280, 800, 2.0f, mode, "#C93B2B", 60, true, nullptr, HostMode::Standalone);
    alone.app().set_note_keys(&keys);
    set_scale(alone, 105);
    alone.click("inspector/tabs_switcher/seg/2");
    alone.move(2.0f, 2.0f);
    alone.settle();
    CHECK(alone.has("settings/app/laptop_keys/seg/1"));
    alone.ui().write_png(folder + "human_settings_" + look + ".png");
  }
}
