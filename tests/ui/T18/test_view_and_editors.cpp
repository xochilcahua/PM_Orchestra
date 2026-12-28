// SPDX-License-Identifier: GPL-3.0-or-later
#include "rig.h"

#include <patchbay/cables.h>
#include <tad/fill.h>

using namespace t18test;

namespace {

constexpr size_t kFitsSmallWindow = 30;

std::string gallery(const std::string& name) {
  return slurp(std::string(PMO_GALLERY_DIR) + "/" + name + "/patch.json");
}

std::vector<std::string> gallery_names() {
  std::vector<std::string> names;
  for (const auto& entry : std::filesystem::directory_iterator(PMO_GALLERY_DIR))
    if (std::filesystem::exists(entry.path() / "patch.json")) names.push_back(entry.path().filename().string());
  std::sort(names.begin(), names.end());
  REQUIRE(names.size() >= 14);
  return names;
}

class SessionRig {
 public:
  SessionRig(const std::string& before_the_window, int w, int h)
      : width(w),
        height(h),
        h_(1728, 1084),
        ed(pmo::Registry::global()),
        modetable_(ed),
        wavetable_(ed),
        app(ed),
        v14(ed, h_.theme(), h_.fonts(), modetable_, wavetable_, app, HostMode::Plugin, nullptr, 60) {
    pmo::ensure_builtin_modules();
    if (!before_the_window.empty()) restore(before_the_window);
    h_.set_root_scene([this] {
      app.draw(h_.theme(), h_.fonts(), float(width), float(height), [this](const Rect& stage) {
        v14.draw(stage, {0.0f, 0.0f, float(width), float(height)});
      });
      v14.handle_shortcuts();
    });
    h_.settle();
  }

  void restore(const std::string& text) {
    pmo::Patch patch;
    REQUIRE(pmo::load_patch(text, pmo::Registry::global(), patch).ok);
    ed.replace_patch_silently(patch);
  }

  void settle() { h_.settle(); }

  bool whole_patch_shown() {
    Rect stage = app.workspace_rect(float(width), float(height), h_.theme());
    stage.x1 = h_.rect("inspector/handle").x0;
    bool shown = !v14.bay().boxes().empty();
    for (const CanvasBox& b : v14.bay().boxes()) shown = shown && inside(v14.bay().box_rect_screen(b.module), stage);
    return shown;
  }

  int width;
  int height;

 private:
  t17test::Harness h_;

 public:
  PatchEditor ed;

 private:
  ModeTableEditor modetable_;
  WavetablePicker wavetable_;

 public:
  chrome::App app;
  pmo::gui::V14PatchBay v14;
};

bool same_view(const CanvasView& a, const CanvasView& b) {
  return a.pan_x == b.pan_x && a.pan_y == b.pan_y && a.zoom == b.zoom;
}

void open_editor_window(WindowRig& rig, const std::string& patch, const std::string& type) {
  REQUIRE(rig.load_text(gallery(patch)));
  rig.select_module(id_of(rig, type));
  rig.move(300.0f, 60.0f);
  rig.tap(ImGuiKey_I);
  rig.settle();
}

}

TEST_CASE("T18 a restored session shows the whole Patch, before or after the window opens") {
  for (const auto& [w, h] : {std::pair{1280, 800}, std::pair{1728, 1084}})
    for (const std::string& name : gallery_names()) {
      CAPTURE(w);
      CAPTURE(name);
      SessionRig early(gallery(name), w, h);
      if (w < 1728 && early.v14.bay().boxes().size() > kFitsSmallWindow) continue;
      CHECK(early.whole_patch_shown());
      SessionRig late("", w, h);
      late.restore(gallery(name));
      late.settle();
      CHECK(late.whole_patch_shown());
    }
}

TEST_CASE("T18 the Patch stays fitted when the window grows or shrinks, until the view is moved") {
  SessionRig rig(gallery("subtractive_pad"), 1728, 1084);
  const CanvasView large = rig.v14.bay().view();
  rig.width = 1280;
  rig.height = 800;
  rig.settle();
  CHECK_FALSE(same_view(rig.v14.bay().view(), large));
  CHECK(rig.whole_patch_shown());
  rig.v14.bay().set_view({40.0f, 30.0f, 0.8f});
  rig.settle();
  rig.width = 1728;
  rig.height = 1084;
  rig.settle();
  CHECK(same_view(rig.v14.bay().view(), {40.0f, 30.0f, 0.8f}));
}

TEST_CASE("T18 an ordinary edit that the shell writes back never moves the view") {
  SessionRig rig(gallery("bell"), 1280, 800);
  rig.v14.bay().set_view({40.0f, 30.0f, 0.8f});
  rig.settle();
  const uint64_t loads = rig.ed.host_loads();
  rig.ed.on_edit = [&](const Edit&) {
    pmo::Patch answer = rig.ed.patch();
    answer.name = "Answer";
    rig.ed.replace_patch_silently(answer);
  };
  REQUIRE(rig.ed.add_module("delay", 900.0f, 700.0f) != 0);
  rig.settle();
  CHECK(rig.ed.host_loads() == loads);
  CHECK(same_view(rig.v14.bay().view(), {40.0f, 30.0f, 0.8f}));
}

TEST_CASE("T18 a Module added after a click lands at the clicked point and covers nothing") {
  for (const auto& [w, h] : {std::pair{1280, 800}, std::pair{1728, 1084}})
    for (const char* patch : {"additive_organ", "bell", "reed"}) {
      CAPTURE(w);
      CAPTURE(patch);
      WindowRig rig(w, h);
      REQUIRE(rig.load_text(gallery(patch)));
      turn_snap_off(rig);
      rig.fit();
      const Rect area = uncovered(rig);
      float right = 0.0f;
      for (const CanvasBox& b : rig.bay().boxes()) right = std::max(right, b.world.x1);
      const CanvasView view = rig.bay().view();
      rig.bay().set_view({view.pan_x - 160.0f, view.pan_y, view.zoom});
      rig.settle();
      const float x = area.x1 - 60.0f, y = area.cy();
      const CanvasPoint clicked = canvas_to_world(rig.bay().view(), rig.app().stage_rect(float(w), float(h), rig.h().theme()),
                                                  rig.h().theme().scale(), {x, y});
      REQUIRE(clicked.x > right);
      rig.click(x, y);
      rig.tap(ImGuiKey_Tab);
      rig.type("modal");
      rig.tap(ImGuiKey_Enter);
      const CanvasBox& added = rig.bay().boxes().back();
      REQUIRE(rig.ed().find_module(added.module)->type == "modal");
      const float left = clicked.x - kPointerInset.x;
      CHECK(added.world.x0 >= left - 0.5f);
      CHECK(added.world.x0 <= std::max(left, right + 40.0f) + 0.5f);
      CHECK(added.world.y0 == doctest::Approx(clicked.y - kPointerInset.y).epsilon(0.01));
      for (const CanvasBox& b : rig.bay().boxes())
        if (b.module != added.module) CHECK_FALSE(overlaps(b.world, added.world));
      const Rect shown = rig.bay().box_rect_screen(added.module);
      CHECK(shown.x0 >= area.x0);
      CHECK(shown.x1 <= area.x1 + 0.5f);
    }
}

TEST_CASE("T18 every fitted gallery Patch shows its Parameters and no Cable runs behind a Module") {
  for (const auto& [w, h] : {std::pair{1280, 800}, std::pair{1728, 1084}})
    for (const std::string& patch : gallery_names()) {
      CAPTURE(w);
      CAPTURE(patch);
      WindowRig rig(w, h);
      REQUIRE(rig.load_text(gallery(patch)));
      rig.fit();
      if (w >= 1728 || rig.bay().boxes().size() <= kFitsSmallWindow) CHECK(rig.bay().zoom_level() != ZoomLevel::Far);
      int hidden = 0, overlapping = 0;
      const std::vector<CanvasBox>& boxes = rig.bay().boxes();
      for (const CanvasBox& b : boxes) {
        const Rect core = grown(b.world, -2.0f);
        for (const CanvasBox& other : boxes) overlapping += &other != &b && overlaps(b.world, other.world) ? 1 : 0;
        for (const CableRoute& route : rig.bay().cable_routes().routes)
          for (size_t i = 1; i < route.points.size(); ++i) {
            const CanvasPoint p = route.points[i - 1], q = route.points[i];
            hidden += overlaps({std::min(p.x, q.x) - 0.1f, std::min(p.y, q.y) - 0.1f, std::max(p.x, q.x) + 0.1f,
                                std::max(p.y, q.y) + 0.1f},
                               core)
                          ? 1
                          : 0;
          }
      }
      CHECK(hidden == 0);
      CHECK(overlapping == 0);
    }
}

TEST_CASE("T18 a line thinner than a pixel still covers one whole pixel") {
  for (const float density : {1.0f, 2.0f})
    for (float at = 10.0f; at < 11.0f; at += 0.05f) {
      float lo = at, hi = at + 0.4f / density;
      fill::snap_span(lo, hi, density);
      CHECK((hi - lo) * density == doctest::Approx(1.0f));
      CHECK(lo * density == doctest::Approx(std::round(lo * density)));
      CHECK(std::abs(lo - at) <= 1.0f / density);
    }
  for (float at = 3.0f; at < 4.0f; at += 0.05f) {
    float lo = at, hi = at + 2.1f;
    fill::snap_span(lo, hi, 1.0f);
    CHECK(hi - lo == 2.0f);
    CHECK(lo == std::round(lo));
  }
}

TEST_CASE("T18 both editors use the panel colours, a header bar and choices without brackets") {
  for (const ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark})
    for (const auto& [patch, type, prefix] :
         {std::tuple{"bell", "modal", "modetable"}, std::tuple{"wavetable", "wavetable", "wavetable"}}) {
      CAPTURE(prefix);
      WindowRig rig(1280, 800, 1.0f, mode);
      open_editor_window(rig, patch, type);
      const ColorTokens& c = rig.h().theme().colors().color;
      const std::string p = prefix;
      REQUIRE(rig.has(p + "/header"));
      const Rect header = rig.rect(p + "/header"), window = rig.rect(p + "/window");
      CHECK(pixel_is(rig, int(header.x0 + 5), int(header.cy()), c.module_header_bg));
      CHECK(pixel_is(rig, int(window.x0 + 5), int(window.y1 - 5), c.bg));
      CHECK(pixel_is(rig, int(window.x0), int(window.cy()), c.border));
      const std::string chosen = p == "modetable" ? "modetable/tab/tables" : "wavetable/category/all";
      const std::string other = p == "modetable" ? "modetable/tab/list" : "wavetable/category/bass";
      const Rect on = rig.rect(chosen), off = rig.rect(other);
      CHECK(pixel_is(rig, int(on.x0 + 4), int(on.y0 + 4), c.button_primary_bg));
      CHECK_FALSE(pixel_is(rig, int(off.x0 + 4), int(off.y0 + 4), c.button_primary_bg));
    }
}

TEST_CASE("T18 at 200 % in the smallest window every row of both editors can be reached") {
  WindowRig rig(900, 600);
  set_scale(rig, 200);
  open_editor_window(rig, "bell", "modal");
  rig.click("modetable/tab/list");
  const Rect window = rig.rect("modetable/window");
  const auto shown = [&](const std::string& name) {
    return rig.has(name) && rig.rect(name).y1 <= window.y1 && rig.rect(name).y0 >= rig.rect("modetable/header").y1;
  };
  CHECK_FALSE(shown("modetable/delete/6"));
  for (int i = 0; i < 40; ++i) rig.wheel(window.cx(), window.y1 - 60.0f, -1.0f);
  CHECK(shown("modetable/delete/6"));
}

TEST_CASE("T18 the text on an accent button is readable in both themes and with other accents") {
  for (const auto& [mode, accent] : {std::pair{ThemeMode::Light, "#C93B2B"}, std::pair{ThemeMode::Dark, "#3B6EA5"},
                                     std::pair{ThemeMode::Dark, "#C93B2B"}, std::pair{ThemeMode::Light, "#E0B23C"}}) {
    CAPTURE(accent);
    WindowRig rig(1280, 800, 1.0f, mode, accent);
    REQUIRE(rig.load_text(gallery("bell")));
    rig.click("topbar/bay/seg/0");
    rig.settle();
    const Color fill = rig.h().theme().colors().color.accent;
    const Rect r = rig.rect("inspector/control/remove");
    REQUIRE(r.w() > 0.0f);
    double best = 1.0;
    for (int y = int(r.y0) + 3; y < int(r.y1) - 3; ++y)
      for (int x = int(r.x0) + 3; x < int(r.x1) - 3; ++x) {
        const auto p = rig.px(x, y);
        best = std::max(best, contrast_ratio({p.r, p.g, p.b, p.a}, fill));
      }
    CHECK(best >= 4.2);
  }
}

TEST_CASE("T18 goldens: the Mode Table and Wavetable editors in both themes") {
  std::filesystem::create_directories(PMO_EVIDENCE_DIR);
  for (const bool dark : {false, true})
    for (const auto& [patch, type, tab] :
         {std::tuple{"bell", "modal", "modetable/tab/list"}, std::tuple{"bell", "modal", "modetable/formula/bar"},
          std::tuple{"wavetable", "wavetable", "wavetable/category/all"}}) {
      WindowRig rig(1000, 700, 1.0f, dark ? ThemeMode::Dark : ThemeMode::Light, dark ? "#3B6EA5" : "#C93B2B");
      open_editor_window(rig, patch, type);
      const std::string choice = tab;
      rig.click(choice);
      rig.move(5.0f, 690.0f);
      const std::string name = "editor_" + std::string(type) + (choice == "modetable/formula/bar" ? "_formula" : "") +
                               (dark ? "_dark" : "_light");
      const std::string out = std::string(PMO_EVIDENCE_DIR) + "/" + name;
      REQUIRE(rig.h().write_png(out + ".png"));
      const auto result = pmo::gui::check_golden(rig.ui().image(), std::string(PMO_GOLDEN_DIR) + "/" + name + ".png",
                                                 out + "-diff.png", 2);
      CHECK_MESSAGE(result.ok, result.message);
    }
}
