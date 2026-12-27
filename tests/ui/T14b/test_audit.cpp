// SPDX-License-Identifier: GPL-3.0-or-later
#include "editor_rig.h"

#include <tuple>

using namespace editortest;

namespace {

const std::string kEq = patch_with(R"({"id": 1, "type": "eq", "pos": [56, 56], "params": {"bell1_gain": 6}})");
const std::string kCompressor = patch_with(R"({"id": 1, "type": "compressor", "pos": [56, 56], "params": {"bands": 1}})");
const std::string kWavetable = patch_with(
    R"({"id": 1, "type": "wavetable", "pos": [56, 56], "data": {"factory": "akwf_epiano"}, "params": {"frame": 5}})");
const std::string kModal = patch_with(R"({"id": 1, "type": "modal", "pos": [56, 56]})");

void open_small(WindowRig& rig, const std::string& patch) {
  REQUIRE(rig.load_text(patch));
  rig.inspector().hooks().open_editor(1);
  rig.settle();
}

}

TEST_CASE("Audit: a graphic put off by the budget at revision 0 is drawn later") {
  pmo::ensure_builtin_modules();
  pmo::Patch patch;
  std::vector<const pmo::PatchModule*> shown;
  for (uint32_t id = 1; id <= 4; ++id) {
    pmo::PatchModule m;
    m.id = id;
    m.type = "envelope";
    patch.modules.push_back(m);
  }
  for (const pmo::PatchModule& m : patch.modules) shown.push_back(&m);
  GraphicCache cache(0.0);
  for (int i = 0; i < 20; ++i) cache.update(patch, 0, shown, pmo::Registry::global());
  for (uint32_t id = 1; id <= 4; ++id) CHECK(cache.find(id) != nullptr);
  CHECK_FALSE(cache.pending());
}

TEST_CASE("Audit: the wheel over a point does not scroll the editor") {
  WindowRig rig(1000, 420);
  open_small(rig, kEq);
  const Rect at = rig.rect("curve/graph/handle/bell1_freq");
  rig.move(at.cx(), at.cy());
  for (int i = 0; i < 3; ++i) rig.wheel(at.cx(), at.cy(), -1.0f);
  rig.settle();
  CHECK(rig.rect("curve/graph/handle/bell1_freq").y0 == doctest::Approx(at.y0));
  CHECK(rig.ed().find_module(1)->params.at("bell1_q") < 1.0);
  const Rect hint = rig.rect("curve/hint");
  rig.move(hint.cx(), hint.cy());
  rig.wheel(hint.cx(), hint.cy(), -1.0f);
  rig.settle();
  CHECK(rig.rect("curve/hint").y0 < hint.y0);
}

TEST_CASE("Audit: undo, and opening again, end a turn of the wheel") {
  WindowRig rig(1280, 800);
  open_small(rig, kEq);
  rig.history().clear();
  const Rect at = rig.rect("curve/graph/handle/bell1_freq");
  rig.wheel(at.cx(), at.cy(), 1.0f);
  CHECK(rig.history().undo_depth() == 1);
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.history().undo_depth() == 0);
  rig.wheel(at.cx(), at.cy(), 1.0f);
  CHECK(rig.history().undo_depth() == 1);
  rig.click("curve/close");
  rig.inspector().hooks().open_editor(1);
  rig.settle();
  rig.wheel(at.cx(), at.cy(), 1.0f);
  CHECK(rig.history().undo_depth() == 2);
}

TEST_CASE("Audit: the curve has its final place in the first frame") {
  for (const auto& [patch, w, h] : {std::tuple{kEq, 1280, 800}, std::tuple{kEq, 760, 800}, std::tuple{kCompressor, 1280, 800}}) {
    WindowRig rig(w, h);
    REQUIRE(rig.load_text(patch));
    rig.inspector().hooks().open_editor(1);
    rig.step();
    const Rect first = rig.rect("curve/graph");
    rig.settle();
    CHECK(rig.rect("curve/graph").y1 == doctest::Approx(first.y1));
  }
}

TEST_CASE("Audit: very small windows give no broken layout and no broken values") {
  for (const std::string& patch : {kEq, kCompressor, kWavetable, kModal})
    for (const int scale : {100, 200})
      for (int w = 26; w <= 300; w += w < 160 ? 2 : 20) {
        const int h = 100 + 3 * w % 300;
        CAPTURE(patch);
        CAPTURE(scale);
        CAPTURE(w);
        WindowRig rig(w, h, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
        set_scale(rig, scale);
        open_small(rig, patch);
        for (const char* name : {"curve/graph", "wavetable/graph", "wavetable/frames", "modetable/graph"}) {
          if (!rig.has(name)) continue;
          const Rect r = rig.rect(name);
          CHECK(std::isfinite(r.w()));
          rig.drag(r.x0 + 0.2f * r.w(), r.cy(), r.x1 - 0.2f * r.w(), r.cy(), 4);
          rig.settle();
        }
        for (const auto& [param, value] : rig.ed().find_module(1)->params) {
          CAPTURE(param);
          CHECK(std::isfinite(value));
        }
        if (rig.has("curve/graph"))
          for (const std::string& name : rig.h().names())
            if (name.starts_with("curve/point/")) {
              CAPTURE(name);
              CHECK(rig.rect(name).x0 >= rig.rect("curve/graph").x0);
            }
        if (rig.has("wavetable/frames")) {
          const auto frame = [&] { return rig.ed().find_module(1)->params.at("frame"); };
          const Rect strip = rig.rect("wavetable/frames");
          const double before = frame();
          rig.click(strip.x0 + 0.95f * strip.w(), strip.cy());
          rig.settle();
          CHECK(frame() >= before);
        }
      }
}

TEST_CASE("Audit: dragging to the right in a very narrow window never moves the Frame back or breaks it") {
  int dragged = 0;
  for (int w = 40; w <= 90; w += 2)
    for (const char* name : {"wavetable/frames", "wavetable/graph"}) {
      CAPTURE(w);
      CAPTURE(std::string(name));
      WindowRig rig(w, 1700, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
      open_small(rig, kWavetable);
      if (!rig.has(name)) continue;
      const auto frame = [&] { return rig.ed().find_module(1)->params.at("frame"); };
      const Rect r = rig.rect(name);
      if (r.w() < 1.0f || r.y1 > 1690.0f) continue;
      ++dragged;
      const float x = std::floor(r.cx());
      rig.ui().mouse_move(x, r.cy());
      rig.step();
      rig.ui().mouse_button(0, true);
      rig.step();
      rig.step();
      const double pressed = frame();
      CHECK(std::isfinite(pressed));
      for (int i = 1; i <= 3; ++i) {
        rig.ui().mouse_move(x + float(i), r.cy());
        rig.step();
        CHECK(std::isfinite(frame()));
        CHECK(frame() >= pressed);
      }
      rig.ui().mouse_button(0, false);
      rig.settle();
    }
  CHECK(dragged > 20);
}

TEST_CASE("Audit: dragging a point in a very narrow window keeps every value finite and the right way round") {
  int dragged = 0;
  for (const std::string& patch : {kEq, kCompressor, kModal})
    for (int w = 40; w <= 90; w += 2) {
      CAPTURE(patch);
      CAPTURE(w);
      WindowRig rig(w, 1700, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
      open_small(rig, patch);
      for (const char* name : {"curve/graph", "modetable/graph"}) {
        if (!rig.has(name) || rig.rect(name).w() < 1.0f) continue;
        ++dragged;
        const Rect r = rig.rect(name);
        const auto before = rig.ed().find_module(1)->params;
        rig.drag(r.cx(), r.cy(), r.cx() + 6.0f, r.cy(), 6);
        rig.settle();
        const auto& after = rig.ed().find_module(1)->params;
        for (const auto& [param, value] : after) {
          CAPTURE(param);
          CHECK(std::isfinite(value));
          if (param.ends_with("_freq") && before.contains(param)) CHECK(value >= before.at(param));
        }
      }
    }
  CHECK(dragged > 20);
}
