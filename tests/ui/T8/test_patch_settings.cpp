// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <pmo/module.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <settings/patch_settings.h>
#include <tad/tokens.h>

#include <cmath>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "harness.h"

#include "../ui_test_modules.cpp"

namespace t8test {

struct Osc {
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) io.out(0)[i] = 0.0f;
  }
  static constexpr pmo::PortInfo inlets[] = {{"fm", "FM"}};
  static constexpr pmo::PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* shapes[] = {"Sine", "Saw", "Square"};
  static constexpr pmo::ParamInfo params[] = {{"pitch", "Pitch", 0.0f, 127.0f, 60.0f, pmo::Unit::Semitones},
                                              {"shape", "Shape", 0.0f, 2.0f, 0.0f, pmo::Unit::Choice, shapes},
                                              {"level", "Level", -60.0f, 0.0f, -6.0f, pmo::Unit::Decibels}};
  static constexpr pmo::ModuleInfo info = {"t9_osc", "Osc", inlets, outlets, params};
};
PMO_MODULE(Osc);

}

using namespace pmo;
using namespace pmo::ui;
using t8test::Harness;
using t8test::Rect;
using t8test::check_px;
using t8test::count_color;
using t8test::fade;
using t8test::near;

namespace {

Patch load_patch_file(const std::string& relative) {
  const std::string path = std::string(PMO_SOURCE_DIR) + "/" + relative;
  std::ifstream in(path, std::ios::binary);
  REQUIRE(in.good());
  const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  Patch patch;
  const LoadResult r = load_patch(text, Registry::global(), patch);
  REQUIRE_MESSAGE(r.ok, r.error);
  return patch;
}

Patch default_fixture() { return load_patch_file("tests/ui/fixtures/three.json"); }
Patch low_fixture() { return load_patch_file("tests/patch/fixtures/good/07_settings_low.json"); }
Patch high_fixture() { return load_patch_file("tests/patch/fixtures/good/08_settings_high.json"); }

Rect panel_rect() { return {24.0f, 24.0f, 280.0f, 600.0f}; }

Rect viewport_rect(int w, int h) { return {0.0f, 0.0f, float(w), float(h)}; }

struct PatchRig {
  Harness h;
  Patch patch;
  PatchSettingsPanelState state;
  PatchSettingsCallbacks callbacks;
  PatchSettingsPanelResult result;
  int before = 0;
  int changes = 0;
  int commits = 0;
  double seen_before_value = -1.0;
  Rect rect = panel_rect();
  Rect viewport = viewport_rect(800, 640);

  explicit PatchRig(Patch p) : h(800, 640), patch(std::move(p)) {
    callbacks.on_before_change = [this] {
      ++before;
      seen_before_value = patch.settings.glide_time;
    };
    callbacks.on_change = [this] { ++changes; };
    callbacks.on_commit = [this] { ++commits; };
    h.set_scene([this] {
      ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(rect.x0, rect.y0), ImVec2(rect.x1, rect.y1),
                                                to_u32(h.theme().colors().color.panel));
      result = draw_patch_settings("settings/patch", rect, viewport, patch.settings, state, h.theme(), h.fonts(),
                                   callbacks);
    });
    h.settle();
  }

  void draw_again() {
    h.ui().step();
    h.settle();
  }

  Rect r(const char* suffix) const { return h.rect(std::string("settings/patch/") + suffix); }
  bool has(const char* suffix) const { return h.has(std::string("settings/patch/") + suffix); }
};

void enter_number(Harness& h, const char* field, const char* text) {
  h.click(std::string("settings/patch/") + field + "/val");
  REQUIRE(h.has(std::string("settings/patch/") + field + "/input"));
  h.type(text);
  h.key_tap(ImGuiKey_Enter);
  CHECK_FALSE(h.has(std::string("settings/patch/") + field + "/input"));
}

}

TEST_CASE("patch settings: real fixture defaults match PatchSettings and every control is named") {
  PatchRig rig(default_fixture());
  const PatchSettings& s = rig.patch.settings;
  CHECK(s.polyphony == 8);
  CHECK_FALSE(s.mono);
  CHECK_FALSE(s.legato);
  CHECK(s.glide_time == doctest::Approx(0.0));
  CHECK(s.note_priority == NotePriority::Last);
  CHECK(s.rate_class == RateClass::Normal);
  CHECK(s.block_size == 16);
  CHECK(s.seed == 0);
  CHECK(s.safety_limiter);

  REQUIRE(rig.h.has("settings/patch"));
  for (const char* name : {"heading/voices", "heading/engine", "row/polyphony", "row/mono", "row/legato",
                           "row/priority", "row/glide", "row/rate", "row/block", "row/seed", "row/limiter", "warning",
                           "polyphony", "polyphony/minus", "polyphony/val", "polyphony/plus", "mono", "mono/seg/0",
                           "mono/seg/1", "legato", "legato/box", "priority", "priority/seg/0", "priority/seg/1",
                           "priority/seg/2", "glide", "glide/head", "glide/label", "glide/value", "glide/track",
                           "glide/thumb", "rate", "rate/seg/0", "rate/seg/1", "rate/seg/2", "block", "seed", "seed/minus",
                           "seed/val", "seed/plus", "limiter", "limiter/box", "warning/icon", "warning/text"}) {
    INFO(name);
    CHECK(rig.has(name));
  }

  const Rect root = rig.h.rect("settings/patch");
  const Rect content = rig.rect;
  CHECK(root.x0 >= content.x0 - 0.5f);
  CHECK(root.y0 >= content.y0 - 0.5f);
  CHECK(root.x1 <= content.x1 + 0.5f);
  CHECK(root.y1 <= content.y1 + 0.5f);
  CHECK(rig.result.height > 200.0f);
  CHECK(rig.result.height <= content.h() + 0.5f);

  const Rect voices = rig.r("heading/voices");
  const Rect engine = rig.r("heading/engine");
  CHECK(voices.y1 <= rig.r("row/polyphony").y0 + 0.5f);
  CHECK(rig.r("row/polyphony").y1 <= rig.r("row/mono").y0 + 0.5f);
  CHECK(rig.r("row/mono").y1 <= rig.r("row/legato").y0 + 0.5f);
  CHECK(rig.r("row/legato").y1 <= rig.r("row/priority").y0 + 0.5f);
  CHECK(rig.r("row/priority").y1 <= rig.r("row/glide").y0 + 0.5f);
  CHECK(rig.r("row/glide").y1 <= engine.y0 + 0.5f);
  CHECK(engine.y1 <= rig.r("row/rate").y0 + 0.5f);
  CHECK(rig.r("warning").y0 > rig.r("row/limiter").y1);

  const float scale = rig.h.theme().scale();
  const Rect p_row = rig.r("row/polyphony");
  const Rect p_label = rig.r("label/polyphony");
  const Rect p_ctrl = rig.r("polyphony");
  CHECK(near(p_row.x0, content.x0));
  CHECK(near(p_row.x1, content.x0 + 256.0f, 0.5f));
  CHECK(near(p_label.x1, content.x0 + 84.0f * scale, 0.5f));
  CHECK(p_ctrl.x0 >= content.x0 + 92.0f * scale - 0.5f);
  CHECK(near(p_ctrl.x1, content.x0 + 256.0f, 0.5f));
  CHECK(near(p_ctrl.h(), 24.0f * scale, 0.5f));
  CHECK(p_label.y0 >= p_row.y0 - 0.5f);
  CHECK(p_label.y1 <= p_row.y1 + 0.5f);

  const Rect glide_track = rig.r("glide/track");
  const Rect glide_head = rig.r("glide/head");
  CHECK(near(glide_head.h(), 15.0f * scale, 0.5f));
  CHECK(near(glide_track.h(), 18.0f * scale, 0.5f));
  CHECK(near(glide_track.y0, glide_head.y1 + 3.0f * scale, 0.5f));
  CHECK(near(glide_track.w(), 256.0f * scale, 1.0f));

  for (const auto& name : rig.h.ui().widgets().names()) {
    const Rect r = rig.h.rect(name);
    INFO(name);
    CHECK(r.x0 >= content.x0 - 0.5f);
    CHECK(r.y0 >= content.y0 - 0.5f);
    CHECK(r.x1 <= content.x1 + 0.5f);
    CHECK(r.y1 <= content.y1 + 0.5f);
  }

  const ColorTokens& c = rig.h.theme().colors().color;
  const Rect warn = rig.r("warning");
  const int warn_border = count_color(rig.h.ui().image(), {warn.x0, warn.y0, warn.x1, warn.y0 + 1.5f},
                                      c.border_subtle, 0);
  CHECK(warn_border > 10);
  CHECK(count_color(rig.h.ui().image(), {warn.x0 + 2, warn.y0 + 2, warn.x1 - 2, warn.y1 - 2}, c.bg, 0) > 100);
  CHECK_FALSE(rig.state.restart_warning);

  PatchRig high(high_fixture());
  CHECK(high.patch.settings.polyphony == 128);
  CHECK(high.patch.settings.glide_time == doctest::Approx(10.0));
  CHECK(high.patch.settings.note_priority == NotePriority::High);
  CHECK(high.patch.settings.rate_class == RateClass::High);
  CHECK(high.patch.settings.block_size == 64);
  CHECK(high.patch.settings.seed == 4294967295ull);
  high.h.click("settings/patch/seed/val");
  REQUIRE(high.state.seed.editing);
  CHECK(high.state.seed.buffer == "4294967295");
  high.h.key_tap(ImGuiKey_Escape);
  CHECK_FALSE(high.state.seed.editing);
  CHECK(high.patch.settings.seed == 4294967295ull);
  high.h.click("settings/patch/glide/value");
  REQUIRE(high.state.glide.editing);
  CHECK(std::string(high.state.glide.edit_text) == "10.0 S");
  high.h.key_tap(ImGuiKey_Escape);
  CHECK_FALSE(high.state.glide.editing);
}

TEST_CASE("patch settings: controls bind to real fields, callbacks fire and only restart fields warn") {
  {
    PatchRig rig(default_fixture());
    rig.h.click("settings/patch/polyphony/plus");
    CHECK(rig.patch.settings.polyphony == 9);
    CHECK(rig.state.restart_warning);
    CHECK(rig.before == 1);
    CHECK(rig.changes == 1);
    enter_number(rig.h, "polyphony", "64");
    CHECK(rig.patch.settings.polyphony == 64);
    CHECK(rig.before == 2);
    CHECK(rig.changes == 2);
    enter_number(rig.h, "polyphony", "129");
    CHECK(rig.patch.settings.polyphony == 64);
    CHECK(rig.state.polyphony.invalid);
    enter_number(rig.h, "polyphony", "0");
    CHECK(rig.patch.settings.polyphony == 64);
    for (int i = 0; i < 70; ++i) rig.h.click("settings/patch/polyphony/plus");
    CHECK(rig.patch.settings.polyphony == 128);
    rig.h.click("settings/patch/polyphony/plus");
    CHECK(rig.patch.settings.polyphony == 128);
    for (int i = 0; i < 130; ++i) rig.h.click("settings/patch/polyphony/minus");
    CHECK(rig.patch.settings.polyphony == 1);
  }
  {
    PatchRig rig(default_fixture());
    rig.h.click("settings/patch/mono/seg/1");
    CHECK(rig.patch.settings.mono);
    CHECK_FALSE(rig.state.restart_warning);
    CHECK(rig.before == 1);
    CHECK(rig.changes == 1);
    rig.h.click("settings/patch/legato");
    CHECK(rig.patch.settings.legato);
    CHECK_FALSE(rig.state.restart_warning);
    rig.h.click("settings/patch/priority/seg/1");
    CHECK(rig.patch.settings.note_priority == NotePriority::Low);
    rig.h.click("settings/patch/priority/seg/2");
    CHECK(rig.patch.settings.note_priority == NotePriority::High);
    rig.h.click("settings/patch/mono/seg/0");
    CHECK_FALSE(rig.patch.settings.mono);
    CHECK(rig.patch.settings.legato);
    CHECK(rig.patch.settings.note_priority == NotePriority::High);
    rig.h.click("settings/patch/legato");
    CHECK(rig.patch.settings.legato);
    rig.h.click("settings/patch/priority/seg/0");
    CHECK(rig.patch.settings.note_priority == NotePriority::High);
    CHECK_FALSE(rig.state.restart_warning);
  }
  {
    PatchRig rig(default_fixture());
    rig.h.click("settings/patch/glide/value");
    REQUIRE(rig.state.glide.editing);
    rig.h.type("0.35");
    rig.h.key_tap(ImGuiKey_Enter);
    CHECK_FALSE(rig.state.glide.editing);
    CHECK(rig.patch.settings.glide_time == doctest::Approx(0.35));
    CHECK_FALSE(rig.state.restart_warning);
    CHECK(rig.before == 1);
    CHECK(rig.changes == 1);
    rig.h.click("settings/patch/glide/value");
    REQUIRE(rig.state.glide.editing);
    rig.h.type("999");
    rig.h.key_tap(ImGuiKey_Enter);
    CHECK(rig.state.glide.invalid);
    CHECK(rig.patch.settings.glide_time == doctest::Approx(0.35));
    rig.h.key_tap(ImGuiKey_Escape);
    CHECK_FALSE(rig.state.glide.editing);
    const Rect track = rig.r("glide/track");
    rig.h.click(track.x0 + 0.75f * track.w(), track.cy());
    CHECK(rig.patch.settings.glide_time == doctest::Approx(0.35));
    rig.h.drag(track.cx(), track.cy(), track.cx() + 0.25f * track.w(), track.cy());
    CHECK(rig.patch.settings.glide_time > 0.35);
    CHECK(rig.patch.settings.glide_time <= 30.0 + 1e-6);
    CHECK(rig.commits >= 1);
  }
  {
    PatchRig rig(default_fixture());
    rig.h.click("settings/patch/rate/seg/2");
    CHECK(rig.patch.settings.rate_class == RateClass::High);
    CHECK(rig.state.restart_warning);
    CHECK(rig.before == 1);
  }
  {
    PatchRig rig(default_fixture());
    rig.h.click("settings/patch/rate/seg/0");
    CHECK(rig.patch.settings.rate_class == RateClass::Eco);
    CHECK(rig.state.restart_warning);
  }
  {
    PatchRig rig(default_fixture());
    rig.h.click("settings/patch/block");
    REQUIRE(rig.has("block/popup"));
    rig.h.click("settings/patch/block/option/5");
    CHECK(rig.patch.settings.block_size == 32);
    CHECK(rig.state.restart_warning);
    CHECK(rig.before == 1);
    rig.h.click("settings/patch/block");
    REQUIRE(rig.has("block/popup"));
    rig.h.click("settings/patch/block/option/0");
    CHECK(rig.patch.settings.block_size == 1);
  }
  {
    PatchRig rig(default_fixture());
    rig.h.click("settings/patch/limiter");
    CHECK_FALSE(rig.patch.settings.safety_limiter);
    CHECK_FALSE(rig.state.restart_warning);
    CHECK(rig.before == 1);
    CHECK(rig.changes == 1);
    rig.h.click("settings/patch/limiter");
    CHECK(rig.patch.settings.safety_limiter);
  }
  {
    PatchRig rig(default_fixture());
    rig.h.click("settings/patch/seed/plus");
    CHECK(rig.patch.settings.seed == 1);
    CHECK_FALSE(rig.state.restart_warning);
    rig.h.click("settings/patch/seed/minus");
    CHECK(rig.patch.settings.seed == 0);
    rig.h.click("settings/patch/seed/minus");
    CHECK(rig.patch.settings.seed == 0);
    rig.h.click("settings/patch/seed/val");
    REQUIRE(rig.state.seed.editing);
    rig.h.type("4294967295");
    rig.h.key_tap(ImGuiKey_Enter);
    CHECK(rig.patch.settings.seed == 4294967295ull);
    rig.h.click("settings/patch/seed/val");
    rig.h.type("not-a-number");
    rig.h.key_tap(ImGuiKey_Enter);
    CHECK(rig.patch.settings.seed == 4294967295ull);
    CHECK(rig.state.seed.invalid);
    rig.h.click("settings/patch/seed/val");
    REQUIRE(rig.state.seed.editing);
    rig.h.type("18446744073709551615");
    rig.h.key_tap(ImGuiKey_Enter);
    CHECK(rig.patch.settings.seed == 18446744073709551615ull);
    rig.h.click("settings/patch/seed/plus");
    CHECK(rig.patch.settings.seed == 18446744073709551615ull);
    rig.h.click("settings/patch/seed/minus");
    CHECK(rig.patch.settings.seed == 18446744073709551614ull);
    rig.h.click("settings/patch/seed/val");
    rig.h.type("18446744073709551616");
    rig.h.key_tap(ImGuiKey_Enter);
    CHECK(rig.patch.settings.seed == 18446744073709551614ull);
    CHECK(rig.state.seed.invalid);
    rig.h.click("settings/patch/seed/val");
    REQUIRE(rig.state.seed.editing);
    rig.h.type("-1");
    rig.h.key_tap(ImGuiKey_Enter);
    CHECK(rig.state.seed.invalid);
    CHECK(rig.patch.settings.seed == 18446744073709551614ull);
  }
}

TEST_CASE("patch settings: saved Patch JSON keeps every edited real field") {
  PatchRig rig(default_fixture());
  rig.h.click("settings/patch/mono/seg/1");
  rig.h.click("settings/patch/legato");
  rig.h.click("settings/patch/priority/seg/2");
  rig.h.click("settings/patch/glide/value");
  REQUIRE(rig.state.glide.editing);
  rig.h.type("1.25");
  rig.h.key_tap(ImGuiKey_Enter);
  rig.h.click("settings/patch/rate/seg/2");
  rig.h.click("settings/patch/block");
  REQUIRE(rig.has("block/popup"));
  rig.h.click("settings/patch/block/option/6");
  rig.h.click("settings/patch/seed/plus");
  rig.h.click("settings/patch/limiter");
  enter_number(rig.h, "polyphony", "24");

  const std::string saved = save_patch(rig.patch);
  Patch reloaded;
  const LoadResult res = load_patch(saved, Registry::global(), reloaded);
  REQUIRE_MESSAGE(res.ok, res.error);
  const PatchSettings& s = reloaded.settings;
  CHECK(s.polyphony == 24);
  CHECK(s.mono);
  CHECK(s.legato);
  CHECK(s.glide_time == doctest::Approx(1.25));
  CHECK(s.note_priority == NotePriority::High);
  CHECK(s.rate_class == RateClass::High);
  CHECK(s.block_size == 64);
  CHECK(s.seed == 1);
  CHECK_FALSE(s.safety_limiter);
}

TEST_CASE("patch settings: keyboard focus, layout bounds, state colours and idle redraw") {
  {
    PatchRig rig(low_fixture());
    rig.state.restart_warning = true;
    rig.draw_again();
    const ColorTokens& c = rig.h.theme().colors().color;
    const Rect warn = rig.r("warning");
    CHECK(count_color(rig.h.ui().image(), {warn.x0, warn.y0, warn.x1, warn.y0 + 1.5f}, c.status_warning, 0) > 10);
    CHECK(count_color(rig.h.ui().image(), {warn.x0 + 2, warn.y0 + 2, warn.x1 - 2, warn.y1 - 2}, c.bg, 0) > 100);
    CHECK(count_color(rig.h.ui().image(), rig.r("warning/icon"), c.status_warning, 12) > 0);
    CHECK(rig.patch.settings.mono);
    CHECK(rig.patch.settings.legato);
    CHECK(rig.patch.settings.note_priority == NotePriority::Low);
    CHECK(rig.patch.settings.glide_time == doctest::Approx(0.35));
    const Rect legato_box = rig.r("legato/box");
    check_px(rig.h, int(legato_box.cx()), int(legato_box.cy()), c.ink);
    const Rect limiter_box = rig.r("limiter/box");
    check_px(rig.h, int(limiter_box.cx()), int(limiter_box.cy()), c.panel);
  }
  {
    PatchRig rig(default_fixture());
    const ColorTokens& c = rig.h.theme().colors().color;
    const Rect legato_box = rig.r("legato/box");
    const Color disabled_panel = fade(c.panel, c.bg, 0.42f);
    check_px(rig.h, int(legato_box.cx()), int(legato_box.cy()), disabled_panel);
    const uint64_t first = rig.h.ui().draw_hash();
    int changed = 0;
    for (int i = 0; i < 30; ++i) {
      rig.h.ui().step();
      if (rig.h.ui().draw_hash() != first) ++changed;
    }
    CHECK(changed == 0);
  }
  {
    PatchRig rig(default_fixture());
    const ColorTokens& c = rig.h.theme().colors().color;
    rig.h.key_tap(ImGuiKey_Tab);
    const Rect p = rig.r("polyphony");
    CHECK(count_color(rig.h.ui().image(), {p.x0 - 6, p.y0 - 4, p.x1 + 4, p.y1 + 4}, c.accent, 0) > 0);
    rig.h.key_tap(ImGuiKey_Enter);
    CHECK(rig.patch.settings.polyphony == 7);
  }
}
