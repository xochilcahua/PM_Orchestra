// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <patchbay/bypass.h>
#include <pmo/engine.h>

#include <set>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using pmo::gui::Rgba;
using pmo::Patch;
using pmo::PatchModule;
using pmo::Registry;
using pmo::ui::Edit;
using t17test::WindowRig;
using t17test::blend;
using t17test::fixture_path;
using t17test::rgba_eq;
using t17test::slurp;

namespace {

const std::set<std::string, std::less<>>& forbidden_types() {
  static const std::set<std::string, std::less<>> types = {"audio_in", "audio_out", "note_in", "voice_mix"};
  return types;
}

int count_color(const pmo::gui::Image& img, const Rect& area, Color want) {
  int n = 0;
  const int x0 = std::max(0, int(std::floor(area.x0)));
  const int y0 = std::max(0, int(std::floor(area.y0)));
  const int x1 = std::min(img.width, int(std::ceil(area.x1)));
  const int y1 = std::min(img.height, int(std::ceil(area.y1)));
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x)
      if (rgba_eq(img.at(x, y), want)) ++n;
  return n;
}

std::vector<Rgba> pixels_in(const pmo::gui::Image& img, const Rect& area) {
  std::vector<Rgba> out;
  const int x0 = std::max(0, int(std::floor(area.x0)));
  const int y0 = std::max(0, int(std::floor(area.y0)));
  const int x1 = std::min(img.width, int(std::ceil(area.x1)));
  const int y1 = std::min(img.height, int(std::ceil(area.y1)));
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x) out.push_back(img.at(x, y));
  return out;
}

int count_near_cable(WindowRig& rig, Color want) {
  int count = 0;
  const pmo::gui::Image& img = rig.ui().image();
  for (size_t cable = 0; cable < rig.ed().patch().cables.size(); ++cable) {
    const std::vector<CanvasPoint> pts = rig.bay().cable_points_screen(cable);
    for (size_t i = 1; i < pts.size(); ++i) {
      const CanvasPoint mid{0.5f * (pts[i - 1].x + pts[i].x), 0.5f * (pts[i - 1].y + pts[i].y)};
      const Rect probe{mid.x - 2.0f, mid.y - 2.0f, mid.x + 3.0f, mid.y + 3.0f};
      count += count_color(img, probe, want);
    }
  }
  return count;
}

}

TEST_CASE("T17 bypass rules: every registered Module matches the Engine bypass table") {
  pmo::ensure_builtin_modules();
  const auto entries = Registry::global().entries();
  REQUIRE(entries.size() == 67);
  for (const pmo::RegistryEntry& entry : entries) {
    REQUIRE(entry.info != nullptr);
    const std::string type(entry.info->type);
    CAPTURE(type);
    CHECK(pmo::can_bypass(type) == !forbidden_types().contains(type));
  }
  CHECK_FALSE(pmo::can_bypass("no_such_type"));
}

TEST_CASE("T17 PatchEditor set_bypass: saved field, Structure notification, forbidden rejection and reload") {
  pmo::ensure_builtin_modules();
  PatchEditor ed(Registry::global());
  REQUIRE(ed.load(slurp(fixture_path("bypass.json"))).ok);
  const std::string start = ed.save();
  const uint64_t rev = ed.edit_revision();
  std::vector<Edit> edits;
  ed.on_edit = [&](const Edit& e) { edits.push_back(e); };

  CHECK_FALSE(ed.set_bypass(99, true));
  CHECK_FALSE(ed.set_bypass(1, true));
  CHECK_FALSE(ed.set_bypass(3, true));
  CHECK(ed.edit_revision() == rev);
  CHECK(ed.save() == start);
  CHECK(edits.empty());

  CHECK(ed.set_bypass(2, true));
  CHECK(ed.edit_revision() == rev + 1);
  REQUIRE(ed.find_module(2)->bypass.has_value());
  CHECK(*ed.find_module(2)->bypass);
  REQUIRE(edits.size() == 1);
  CHECK(edits.back().kind == Edit::Structure);
  CHECK(edits.back().module == 2);
  CHECK(edits.back().value == 1.0);
  const std::string bypassed = ed.save();
  CHECK(bypassed.find("\"bypass\": true") != std::string::npos);

  PatchEditor reloaded(Registry::global());
  REQUIRE(reloaded.load(bypassed).ok);
  REQUIRE(reloaded.find_module(2)->bypass.has_value());
  CHECK(*reloaded.find_module(2)->bypass);
  CHECK(reloaded.save() == bypassed);

  CHECK(ed.set_bypass(2, false));
  REQUIRE(ed.find_module(2)->bypass.has_value());
  CHECK_FALSE(*ed.find_module(2)->bypass);
  REQUIRE(edits.size() == 2);
  CHECK(edits.back().kind == Edit::Structure);
  CHECK(edits.back().value == 0.0);
  const std::string enabled = ed.save();
  CHECK(enabled.find("\"bypass\": false") != std::string::npos);
  PatchEditor reloaded_off(Registry::global());
  REQUIRE(reloaded_off.load(enabled).ok);
  CHECK_FALSE(*reloaded_off.find_module(2)->bypass);
  CHECK(reloaded_off.save() == enabled);
}

TEST_CASE("T17 bypass look: box border, header and tag change while Parameters stay contrast and editable") {
  WindowRig rig(1000, 650);
  REQUIRE(rig.load_fixture("bypass.json"));
  rig.app().set_inspector_open(false);
  rig.bay().clear_selection();
  rig.settle();
  rig.fit();
  rig.move(980.0f, 640.0f);
  rig.settle();
  REQUIRE(rig.has("patchbay/box/2"));
  REQUIRE(rig.has("patchbay/box/2/param/gain/svg"));
  const ColorTokens& col = rig.h().theme().colors().color;
  const Rect control = rig.rect("patchbay/box/2/param/gain/svg");
  const std::vector<Rgba> control_before = pixels_in(rig.ui().image(), control);

  const Color bright = col.cable_audio;
  const Color dim = blend(col.cable_audio, col.bg_canvas, 0.25f);
  CHECK(count_near_cable(rig, bright) > 0);
  CHECK(count_near_cable(rig, dim) == 0);

  REQUIRE(rig.ed().set_bypass(2, true));
  const std::string bypassed_start = rig.saved();
  rig.settle();
  REQUIRE(rig.has("patchbay/box/2/header/bypass_tag"));
  const Rect box = rig.rect("patchbay/box/2");
  const Rect header = rig.rect("patchbay/box/2/header");
  CHECK(rgba_eq(rig.px(int(box.x0), int(box.cy())), col.border_disabled));
  CHECK(rgba_eq(rig.px(int(header.x0 + header.w() * 0.5f), int(header.y0 + 3.0f)), col.border_subtle));
  CHECK(count_near_cable(rig, bright) == 0);
  CHECK(count_near_cable(rig, dim) > 0);

  rig.move(980.0f, 640.0f);
  rig.settle();
  REQUIRE(rig.has("patchbay/box/2/param/gain/svg"));
  const Rect control_after = rig.rect("patchbay/box/2/param/gain/svg");
  CHECK(control_after.x0 == doctest::Approx(control.x0));
  CHECK(control_after.y0 == doctest::Approx(control.y0));
  CHECK(control_after.x1 == doctest::Approx(control.x1));
  CHECK(control_after.y1 == doctest::Approx(control.y1));
  CHECK(pixels_in(rig.ui().image(), control_after) != control_before);

  rig.history().clear();
  const Rect knob = rig.rect("patchbay/box/2/param/gain/svg");
  rig.drag(knob.cx(), knob.cy(), knob.cx(), knob.cy() - 36.0f, 12);
  CHECK(rig.ed().find_module(2)->params.at("gain") != doctest::Approx(0.5));
  CHECK(rig.history().undo_depth() == 1);
  CHECK(*rig.ed().find_module(2)->bypass);
  REQUIRE(rig.has("patchbay/box/2/header/bypass_tag"));
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == bypassed_start);
}

TEST_CASE("T17 bypass look persists through save, reload and undo") {
  WindowRig rig(1000, 650);
  REQUIRE(rig.load_fixture("bypass.json"));
  rig.settle();
  rig.select_module(2);
  rig.history().clear();
  const std::string start = rig.saved();
  rig.tap(ImGuiKey_D);
  REQUIRE(rig.ed().find_module(2)->bypass.has_value());
  CHECK(*rig.ed().find_module(2)->bypass);
  REQUIRE(rig.has("patchbay/box/2/header/bypass_tag"));
  CHECK(rig.history().undo_depth() == 1);
  const std::string saved = rig.saved();

  WindowRig fresh(1000, 650);
  REQUIRE(fresh.load_text(saved));
  REQUIRE(fresh.ed().find_module(2)->bypass.has_value());
  CHECK(*fresh.ed().find_module(2)->bypass);
  REQUIRE(fresh.has("patchbay/box/2/header/bypass_tag"));
  CHECK(fresh.saved() == saved);

  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == start);
  CHECK_FALSE(rig.has("patchbay/box/2/header/bypass_tag"));
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Y);
  CHECK(rig.saved() == saved);
  CHECK(rig.has("patchbay/box/2/header/bypass_tag"));
}

TEST_CASE("T17 bypass look: body greys out in both themes and header touches outline at zoom") {
  for (const ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark}) {
    CAPTURE(int(mode));
    WindowRig rig(1000, 650, 1.0f, mode);
    REQUIRE(rig.load_fixture("bypass.json"));
    rig.app().set_inspector_open(false);
    rig.bay().clear_selection();
    rig.move(980.0f, 640.0f);
    rig.settle();

    const auto center_drive = [&](float zoom) {
      const Rect stage = rig.bay().viewport();
      const CanvasBox* b = rig.bay().find_box(4);
      REQUIRE(b != nullptr);
      rig.bay().set_view({stage.w() * 0.5f - b->world.cx() * zoom, stage.h() * 0.5f - b->world.cy() * zoom, zoom});
      rig.settle();
    };

    const ColorTokens& col = rig.h().theme().colors().color;
    const double ink_lum = relative_luminance(col.ink);
    center_drive(1.0f);
    REQUIRE(rig.has("patchbay/box/4/body"));
    REQUIRE(rig.has("patchbay/box/4/graphic"));
    REQUIRE(rig.has("patchbay/box/4/param/drive/svg"));

    const Rect body_before = rig.rect("patchbay/box/4/body");
    const Rect inner_before{body_before.x0 + 2.0f, body_before.y0 + 1.0f, body_before.x1 - 2.0f,
                            body_before.y1 - 2.0f};
    const std::vector<Rgba> knob_before = pixels_in(rig.ui().image(), rig.rect("patchbay/box/4/param/drive/svg"));
    bool saw_normal_red = false;
    bool saw_normal_ink = false;
    for (const Rgba& p : pixels_in(rig.ui().image(), inner_before)) {
      if (int(p.r) - std::max(int(p.g), int(p.b)) > 40) saw_normal_red = true;
      const double lum = relative_luminance({p.r, p.g, p.b, 255});
      if (mode == ThemeMode::Light ? (lum <= ink_lum + 0.05) : (lum >= ink_lum - 0.05)) saw_normal_ink = true;
    }
    CHECK(saw_normal_red);
    CHECK(saw_normal_ink);

    REQUIRE(rig.ed().set_bypass(4, true));
    rig.settle();
    REQUIRE(rig.has("patchbay/box/4/header/bypass_tag"));
    CHECK(pixels_in(rig.ui().image(), rig.rect("patchbay/box/4/param/drive/svg")) != knob_before);

    const Rect body_after = rig.rect("patchbay/box/4/body");
    const Rect inner_after{body_after.x0 + 2.0f, body_after.y0 + 1.0f, body_after.x1 - 2.0f, body_after.y1 - 2.0f};
    int bad_red = 0;
    int bad_ink = 0;
    for (const Rgba& p : pixels_in(rig.ui().image(), inner_after)) {
      if (int(p.r) - std::max(int(p.g), int(p.b)) >= 16) ++bad_red;
      const double lum = relative_luminance({p.r, p.g, p.b, 255});
      if (mode == ThemeMode::Light ? (lum <= ink_lum + 0.05) : (lum >= ink_lum - 0.05)) ++bad_ink;
    }
    CHECK(bad_red == 0);
    CHECK(bad_ink == 0);

    for (const float zoom : {1.0f, 1.16f, 0.8f}) {
      for (const bool is_bypassed : {false, true}) {
        CAPTURE(zoom);
        CAPTURE(is_bypassed);
        if (rig.ed().find_module(4)->bypass.value_or(false) != is_bypassed)
          REQUIRE(rig.ed().set_bypass(4, is_bypassed));
        center_drive(zoom);
        const Rect box = rig.rect("patchbay/box/4");
        const Rect header = rig.rect("patchbay/box/4/header");
        const Color outline_col = is_bypassed ? col.border_disabled : col.border;
        const Color header_col = is_bypassed ? col.border_subtle : col.module_header_bg;
        const int x0 = int(std::floor(box.x0 + 0.501f));
        const int y0 = int(std::floor(box.y0 + 0.501f));
        const int x1 = int(std::floor(box.x1 + 0.501f));
        const int header_y1 = int(std::floor(header.y1 + 0.501f));
        CHECK(rgba_eq(rig.px(x0, y0 + 2), outline_col));
        CHECK(rgba_eq(rig.px(x0 + 1, y0 + 2), header_col));
        CHECK(rgba_eq(rig.px(x0 + 1, header_y1 - 2), header_col));
        CHECK(rgba_eq(rig.px(x1 - 1, y0 + 2), outline_col));
        CHECK(rgba_eq(rig.px(x1 - 2, y0 + 2), header_col));
        CHECK(rgba_eq(rig.px(x1 - 2, header_y1 - 2), header_col));
        CHECK(rgba_eq(rig.px((x0 + x1) / 2, y0), outline_col));
        CHECK(rgba_eq(rig.px((x0 + x1) / 2, y0 + 1), header_col));
      }
    }
  }
}
