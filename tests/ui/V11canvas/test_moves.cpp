// SPDX-License-Identifier: GPL-3.0-or-later
#include "fresh.h"

#include <patchbay/placement.h>
#include <settings/app_settings.h>

#include <random>

using namespace t18test;

namespace {

bool on_grid(double v) { return std::abs(v / 24.0 - std::round(v / 24.0)) < 1e-6; }

void check_no_overlap(WindowRig& rig) {
  const std::vector<CanvasBox>& boxes = rig.bay().boxes();
  for (size_t i = 0; i < boxes.size(); ++i)
    for (size_t j = i + 1; j < boxes.size(); ++j) CHECK_FALSE(overlaps(boxes[i].world, boxes[j].world));
}

struct Drag {
  WindowRig& rig;
  float x;
  float y;
  Drag(WindowRig& r, uint32_t id) : rig(r) {
    const Rect header = r.rect(box(id) + "/header/title");
    x = header.cx();
    y = header.cy();
    r.move(x, y);
    r.ui().mouse_button(0, true);
    r.step();
  }
  void by(float dx, float dy) {
    for (int i = 1; i <= 8; ++i) {
      rig.ui().mouse_move(x + dx * float(i) / 8.0f, y + dy * float(i) / 8.0f);
      rig.step();
    }
    rig.step();
    x += dx;
    y += dy;
  }
  void drop() {
    rig.ui().mouse_button(0, false);
    rig.step();
    rig.settle();
  }
};

void open_at_full_size(WindowRig& rig) {
  load_synth(rig);
  rig.bay().set_view({0.0f, 0.0f, 0.7f});
  rig.settle();
}

}

TEST_CASE("V11 a dragged Module follows the pointer, shows where it lands and lands there on the grid") {
  FreshRig rig(1280, 800);
  open_at_full_size(rig);
  const uint32_t osc = id_of(rig, "analog_osc");
  const std::string before = rig.saved();
  const Rect start = rig.rect(box(osc));
  Drag drag(rig, osc);
  drag.by(37.0f, 251.0f);
  CHECK(rig.rect(box(osc)).x0 - start.x0 == doctest::Approx(37.0f).epsilon(0.03));
  CHECK(rig.rect(box(osc)).y0 - start.y0 == doctest::Approx(251.0f).epsilon(0.01));
  REQUIRE(rig.has("patchbay/landing/" + std::to_string(osc)));
  const Rect landing = rig.rect("patchbay/landing/" + std::to_string(osc));
  picture(rig, "A-landing-outline");
  drag.drop();
  const Rect after = rig.rect(box(osc));
  CHECK(after.x0 == doctest::Approx(landing.x0));
  CHECK(after.y0 == doctest::Approx(landing.y0));
  const auto pos = rig.ed().find_module(osc)->pos;
  CHECK(on_grid(pos[0]));
  CHECK(on_grid(pos[1]));
  CHECK_FALSE(rig.has("patchbay/landing/" + std::to_string(osc)));
  REQUIRE(rig.commands().undo());
  CHECK(rig.saved() == before);
}

TEST_CASE("V11 a Module dropped on another goes to the closest free place, with snap on and off, in one undo step") {
  for (const bool snap : {true, false}) {
    CAPTURE(snap);
    FreshRig rig(1280, 800);
    open_at_full_size(rig);
    if (!snap) {
      rig.click("inspector/tabs_switcher/seg/2");
      rig.click("settings/app/snap_to_grid/seg/0");
      rig.settle();
      REQUIRE_FALSE(rig.bay().snap_to_grid());
      CHECK_FALSE(load_user_settings().settings.snap_to_grid);
    }
    const uint32_t osc = id_of(rig, "analog_osc");
    const uint32_t vca = id_of(rig, "vca");
    const std::string before = rig.saved();
    const Rect target = rig.rect(box(vca));
    Drag drag(rig, osc);
    const Rect from = rig.rect(box(osc));
    drag.by(target.x0 + 20.0f - from.x0, target.y0 + 30.0f - from.y0);
    CHECK(overlaps(rig.rect(box(osc)), rig.rect(box(vca))));
    drag.drop();
    check_no_overlap(rig);
    const auto pos = rig.ed().find_module(osc)->pos;
    if (snap) {
      CHECK(on_grid(pos[0]));
      CHECK(on_grid(pos[1]));
    }
    REQUIRE(rig.commands().undo());
    CHECK(rig.saved() == before);
  }
}

TEST_CASE("V11 with snap off a Module stays exactly where it is dropped when nothing is in the way") {
  FreshRig rig(1280, 800);
  open_at_full_size(rig);
  rig.click("inspector/tabs_switcher/seg/2");
  rig.click("settings/app/snap_to_grid/seg/0");
  rig.settle();
  const uint32_t note = id_of(rig, "note_in");
  const auto start = rig.ed().find_module(note)->pos;
  Drag drag(rig, note);
  drag.by(-9.0f, 301.0f);
  drag.drop();
  CHECK(rig.ed().find_module(note)->pos[0] == doctest::Approx(start[0] - 9.0 / 0.7).epsilon(0.02));
  CHECK(rig.ed().find_module(note)->pos[1] == doctest::Approx(start[1] + 301.0 / 0.7).epsilon(0.01));
}

TEST_CASE("V11 a selection moves as one block, keeps its shape and lands clear of the others") {
  FreshRig rig(1280, 800);
  open_at_full_size(rig);
  const uint32_t osc = id_of(rig, "analog_osc");
  const uint32_t env = id_of(rig, "envelope");
  const auto a = rig.ed().find_module(osc)->pos;
  const auto b = rig.ed().find_module(env)->pos;
  rig.bay().set_selected_modules({osc, env});
  rig.settle();
  Drag drag(rig, osc);
  drag.by(180.0f, 40.0f);
  drag.drop();
  const auto a2 = rig.ed().find_module(osc)->pos;
  const auto b2 = rig.ed().find_module(env)->pos;
  CHECK(a2 != a);
  CHECK(a2[0] - a[0] == doctest::Approx(b2[0] - b[0]));
  CHECK(a2[1] - a[1] == doctest::Approx(b2[1] - b[1]));
  check_no_overlap(rig);
}

TEST_CASE("V11 new, pasted, duplicated, starter and arranged Modules stand on the grid, and a loaded Patch never moves") {
  FreshRig rig(1280, 800);
  load_synth(rig);
  for (const pmo::PatchModule& m : rig.ed().patch().modules) CHECK((on_grid(m.pos[0]) && on_grid(m.pos[1])));
  rig.move(333.0f, 517.0f);
  rig.tap(ImGuiKey_Tab);
  rig.type("reverb");
  rig.tap(ImGuiKey_Enter);
  rig.settle();
  REQUIRE_FALSE(rig.commands().duplicate_selected().clones.empty());
  REQUIRE(rig.commands().copy_selected());
  REQUIRE_FALSE(rig.commands().paste().clones.empty());
  REQUIRE(rig.ed().patch().modules.size() == 9);
  for (const pmo::PatchModule& m : rig.ed().patch().modules) CHECK((on_grid(m.pos[0]) && on_grid(m.pos[1])));
  REQUIRE(rig.commands().auto_arrange_all());
  for (const pmo::PatchModule& m : rig.ed().patch().modules) CHECK((on_grid(m.pos[0]) && on_grid(m.pos[1])));
  const std::string odd = R"({"format":1,"modules":[{"id":1,"type":"lfo","pos":[61.5,83]},{"id":2,"type":"vca","pos":[70,90]}],"cables":[]})";
  if (rig.load_text(odd)) {
    CHECK(rig.ed().patch().modules[0].pos[0] == doctest::Approx(61.5));
    CHECK(rig.ed().patch().modules[1].pos[1] == doctest::Approx(90.0));
  }
}

TEST_CASE("V11 the closest free place is really the closest, for random blocks") {
  std::mt19937 rng(11);
  auto pick = [&](int lo, int hi) { return float(std::uniform_int_distribution<int>(lo, hi)(rng)); };
  for (int round = 0; round < 60; ++round) {
    CAPTURE(round);
    std::vector<Rect> others, block;
    for (int i = 0; i < 7; ++i) {
      const float x = pick(0, 700), y = pick(0, 700);
      others.push_back({x, y, x + pick(80, 260), y + pick(60, 260)});
    }
    for (int i = 0; i < 1 + round % 3; ++i) {
      const float x = 24.0f * pick(0, 6) + 300.0f * float(i), y = 24.0f * pick(0, 6);
      block.push_back({x, y, x + pick(80, 260), y + pick(60, 200)});
    }
    const CanvasPoint anchor{block[0].x0, block[0].y0};
    const CanvasPoint wanted{pick(-100, 500), pick(-100, 500)};
    const float step = round % 2 == 0 ? 24.0f : 1.0f;
    const auto free = [&](float dx, float dy) {
      for (const Rect& b : block)
        for (const Rect& o : others)
          if (b.x0 + dx < o.x1 + 12.0f && b.x1 + dx > o.x0 - 12.0f && b.y0 + dy < o.y1 + 12.0f &&
              b.y1 + dy > o.y0 - 12.0f)
            return false;
      return true;
    };
    const CanvasPoint got = nearest_free_offset(block, others, wanted, anchor, step);
    CHECK(free(got.x, got.y));
    const float reached = std::hypot(got.x - wanted.x, got.y - wanted.y);
    const float probe = step == 24.0f ? 24.0f : 3.0f;
    for (float gx = std::floor((anchor.x + wanted.x - reached) / probe) * probe; gx <= anchor.x + wanted.x + reached; gx += probe)
      for (float gy = std::floor((anchor.y + wanted.y - reached) / probe) * probe; gy <= anchor.y + wanted.y + reached; gy += probe) {
        const float dx = gx - anchor.x, dy = gy - anchor.y;
        if (std::hypot(dx - wanted.x, dy - wanted.y) < reached - 0.01f) CHECK_FALSE(free(dx, dy));
      }
  }
}
