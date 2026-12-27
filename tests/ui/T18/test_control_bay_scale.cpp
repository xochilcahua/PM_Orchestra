// SPDX-License-Identifier: GPL-3.0-or-later
#include "rig.h"

#include <controlbay/deck.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

using namespace t18test;

namespace {

struct Scene {
  const char* name;
  ControlBayLayoutKind kind;
  std::vector<std::string> types;
  int exposed_per_module;
  std::string unexposed;
};

const std::vector<Scene>& scenes() {
  static const std::vector<Scene> all = {
      {"empty", ControlBayLayoutKind::Empty, {"filter"}, 0, ""},
      {"one group", ControlBayLayoutKind::Minimal, {"filter"}, 5, ""},
      {"two groups", ControlBayLayoutKind::Minimal, {"filter", "drive"}, 5, ""},
      {"two full groups", ControlBayLayoutKind::Minimal, {"reverb", "modal"}, 9, ""},
      {"macro", ControlBayLayoutKind::Macro, {"filter", "drive", "vca", "envelope"}, 4, "envelope"},
      {"grid", ControlBayLayoutKind::Grid, {"filter", "drive", "vca", "lfo", "envelope"}, 3, "envelope"},
      {"dense", ControlBayLayoutKind::Dense, {"reverb", "modal", "filter", "drive", "analog_osc"}, 6, ""},
  };
  return all;
}

void build(WindowRig& rig, const Scene& scene) {
  double x = 40.0;
  for (const std::string& type : scene.types) {
    const uint32_t id = rig.ed().add_module(type, x += 300.0, 40.0);
    REQUIRE(id != 0);
    if (type == scene.unexposed) continue;
    const pmo::ModuleInfo* info = rig.ed().info_of(id);
    for (size_t i = 0; i < info->params.size() && int(i) < scene.exposed_per_module; ++i)
      REQUIRE(rig.ed().expose(id, info->params[i].id) >= 0);
  }
}

bool within(float lo, float hi, float from, float to) { return lo >= from - 0.5f && hi <= to + 0.5f; }

void check_reachable(const ControlBayLayout& l, float s) {
  const float top = l.content.y0, bottom = l.content.y1 + l.max_scroll;
  CHECK(l.content.h() >= 20.0f * s);
  for (const ControlBayItemLayout& item : l.items) {
    CAPTURE(item.slot);
    CHECK(item.cell.w() > 0.0f);
    CHECK(within(item.cell.x0, item.cell.x1, l.content.x0, l.content.x1));
    CHECK(within(item.cell.y0, item.cell.y1, top, bottom));
    CHECK(within(item.widget_rect.x0, item.widget_rect.x1, l.content.x0, l.content.x1));
    for (const ControlBayItemLayout& other : l.items)
      if (&other != &item) CHECK_FALSE(overlaps(item.cell, other.cell));
  }
  for (const ControlBayBoxLayout& box : l.boxes) {
    CHECK(within(box.rect.x0, box.rect.x1, l.content.x0, l.content.x1));
    CHECK(within(box.rect.y0, box.rect.y1, top, bottom));
  }
  for (const ControlBayMinimalColumn& column : l.minimal_columns) {
    CHECK(within(column.rect.x0, column.rect.x1, l.content.x0, l.content.x1));
    CHECK(within(column.rect.y0, column.rect.y1, top, bottom));
  }
}

void check_deck(const ControlBayLayout& l, Theme theme) {
  theme.set_zoomed_scale(l.scale);
  const PerformanceDeckGeometry g = compute_performance_deck_geometry(l.deck, l.deck_boxed, theme);
  CHECK(within(g.box.y0, g.box.y1, l.stage.y0, l.stage.y1));
  CHECK(g.box.y0 >= l.content.y1 - 0.5f);
  const std::vector<std::pair<const char*, Rect>> parts = {
      {"pitch", g.pitch_bend}, {"mod", g.mod_wheel}, {"expression", g.expression}, {"left meter", g.meter_l_segs},
      {"right meter", g.meter_r_segs}, {"last segment", g.meter_r_seg.back()}, {"clip", g.clip}, {"master", g.master},
      {"limiter lamp", g.limiter_led}, {"limiter", g.limiter_check}};
  for (const auto& [name, part] : parts) {
    CAPTURE(name);
    CHECK(part.w() > 0.0f);
    CHECK(within(part.x0, part.x1, g.box.x0, g.box.x1));
    CHECK(within(part.y0, part.y1, g.box.y0, g.box.y1));
  }
  CHECK(g.meter_l_seg[0].w() >= 1.0f);
  CHECK(g.master.w() >= 60.0f);
}

void turn(WindowRig& rig, const ControlBayItemLayout wanted) {
  const Rect content = rig.control().layout().content;
  rig.move(content.cx(), content.cy());
  const std::string name = "controlbay/cell/" + std::to_string(wanted.slot);
  const auto hidden = [&] {
    if (!rig.has(name)) return true;
    const Rect cell = rig.rect(name);
    return cell.y0 + 0.3f * cell.h() < content.y0 + 2.0f || cell.y0 + 0.3f * cell.h() > content.y1 - 2.0f;
  };
  for (int i = 0; i < 400 && hidden(); ++i) rig.wheel(content.cx(), content.cy(), -0.1f);
  REQUIRE_FALSE(hidden());
  const Rect cell = rig.rect(name);
  const double before = rig.ed().find_module(wanted.module)->params.at(wanted.param);
  const float y = cell.y0 + 0.3f * cell.h();
  rig.drag(cell.cx(), y, cell.cx() + 1.0f, before > 0.5 * wanted.spec.max ? y + 60.0f : y - 60.0f);
  CHECK(rig.ed().find_module(wanted.module)->params.at(wanted.param) != before);
}

const char* picture_folder() { return std::getenv("PMO_SCALE_PICTURES"); }

void picture(WindowRig& rig, const std::string& name) {
  if (picture_folder() == nullptr) return;
  REQUIRE(rig.h().write_png(std::string(picture_folder()) + "/" + name + ".png"));
}

}

TEST_CASE("every layout of the Control Bay keeps every control in reach from 75 to 200 percent") {
  for (const auto& [width, height] : {std::pair{900, 600}, {1280, 800}, {1600, 1000}})
    for (const Scene& scene : scenes()) {
      WindowRig rig(width, height, 1.0f, ThemeMode::Light, "#C93B2B", 60, picture_folder() != nullptr);
      build(rig, scene);
      rig.tap(ImGuiKey_1);
      rig.app().set_inspector_open(true);
      for (const int scale : {75, 100, 125, 150, 175, 200}) {
        set_scale(rig, scale);
        CAPTURE(width);
        const std::string layout = scene.name;
        CAPTURE(layout);
        CAPTURE(scale);
        const ControlBayLayout& l = rig.control().layout();
        if (scale == 75) CHECK(l.kind == scene.kind);
        CHECK(l.scale >= 0.6f);
        CHECK(l.scale <= float(scale) / 100.0f);
        check_reachable(l, l.scale);
        check_deck(l, rig.h().theme());
        for (const std::string control : {"pitch_bend", "mod_wheel", "expression"}) {
          const std::string name = "controlbay/deck/" + control;
          CHECK(rig.rect(name + "/label").x1 + 2.0f <= rig.rect(name + "/value/text").x0);
        }
        picture(rig, layout + "-" + std::to_string(width) + "-" + std::to_string(scale));
      }
    }
}

TEST_CASE("a window smaller than the smallest gives the Control Bay sizes that are finite and not negative") {
  for (const auto& [width, height] : {std::pair{900, 600}, {800, 500}, {700, 400}, {500, 300}, {200, 120}})
    for (const Scene& scene : scenes()) {
      const std::string layout = scene.name;
      CAPTURE(width);
      CAPTURE(layout);
      WindowRig rig(width, height, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
      build(rig, scene);
      rig.app().select_bay(chrome::Bay::Control);
      rig.app().set_inspector_open(true);
      set_scale(rig, 200);
      const ControlBayLayout& l = rig.control().layout();
      const auto sound = [](const Rect& r) {
        return std::isfinite(r.x0) && std::isfinite(r.y0) && std::isfinite(r.x1) && std::isfinite(r.y1) &&
               r.x1 >= r.x0 && r.y1 >= r.y0;
      };
      CHECK(l.content.w() > 0.0f);
      CHECK(l.content.h() > 0.0f);
      CHECK(sound(l.deck));
      for (const ControlBayItemLayout& item : l.items) CHECK(sound(item.cell));
      for (const ControlBayBoxLayout& box : l.boxes) CHECK(sound(box.rect));
      for (const ControlBayMinimalColumn& column : l.minimal_columns) CHECK(sound(column.rect));
    }
}

TEST_CASE("the last knob of the second group turns at 200 percent with the Inspector open") {
  for (const auto& [width, height] : {std::pair{900, 600}, {1280, 800}}) {
    CAPTURE(width);
    WindowRig rig(width, height, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
    build(rig, {"", ControlBayLayoutKind::Minimal, {"filter", "drive"}, 3, ""});
    rig.tap(ImGuiKey_1);
    rig.app().set_inspector_open(true);
    set_scale(rig, 200);
    turn(rig, rig.control().layout().items.back());
  }
}
