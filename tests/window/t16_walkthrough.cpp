// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#if PMO_UI_V14_CHROME
#include "window_rig.h"

#include <pmo/analyze/wav.h>
#include <pmo_live_probe.h>
#include <settings/app_settings.h>
#include <tad/tokens.h>

using namespace pmo::ui;

#include <cmath>

namespace {

void key_tap(Plugin& plug, void* view, ImGuiKey key) {
  plug.probe()->inject_key(plug.p, int(key), true);
  ui_tick(plug, view);
  plug.probe()->inject_key(plug.p, int(key), false);
  ui_tick(plug, view);
}

void key_chord(Plugin& plug, void* view, ImGuiKey mod, ImGuiKey key) {
  plug.probe()->inject_key(plug.p, int(mod), true);
  ui_tick(plug, view);
  key_tap(plug, view, key);
  plug.probe()->inject_key(plug.p, int(mod), false);
  ui_tick(plug, view);
}

void click_widget(Plugin& plug, void* view, const char* name) {
  RectF r;
  REQUIRE_MESSAGE(rect_of(plug, name, r), name);
  inject_click(plug, view, r.cx(), r.cy());
  ui_settle(plug, view, 2);
}

void right_click_widget(Plugin& plug, void* view, const char* name) {
  RectF r;
  REQUIRE_MESSAGE(rect_of(plug, name, r), name);
  plug.probe()->inject_mouse_pos(plug.p, r.cx(), r.cy());
  ui_settle(plug, view, 1);
  plug.probe()->inject_mouse_button(plug.p, 1, true);
  ui_tick(plug, view);
  plug.probe()->inject_mouse_button(plug.p, 1, false);
  ui_settle(plug, view, 2);
}

void fit_window(Plugin& plug, void* view) {
  ui_settle(plug, view, 4);
  key_tap(plug, view, ImGuiKey_Home);
  ui_settle(plug, view, 4);
}

bool wait_widget(Plugin& plug, void* view, const char* name, int max_ticks = 40) {
  RectF r;
  for (int i = 0; i < max_ticks; ++i) {
    if (rect_of(plug, name, r)) return true;
    ui_tick(plug, view);
  }
  return false;
}

void click_when_ready(Plugin& plug, void* view, const char* name) {
  REQUIRE_MESSAGE(wait_widget(plug, view, name), std::string(name));
  click_widget(plug, view, name);
}

std::array<uint8_t, 3> frame_pixel(const std::vector<uint8_t>& px, uint32_t w, uint32_t h, float lw, float lh,
                                   float x, float y) {
  const float sx = float(w) / lw;
  const float sy = float(h) / lh;
  const size_t ix = size_t(std::clamp(int(x * sx), 0, int(w) - 1));
  const size_t iy = size_t(std::clamp(int(y * sy), 0, int(h) - 1));
  const size_t at = (iy * size_t(w) + ix) * 4;
  return {px[at], px[at + 1], px[at + 2]};
}

void inject_drag(Plugin& plug, void* view, float x, float y, float dx, float dy, int frames = 6) {
  plug.probe()->inject_mouse_pos(plug.p, x, y);
  ui_tick(plug, view);
  plug.probe()->inject_mouse_button(plug.p, 0, true);
  ui_tick(plug, view);
  for (int i = 1; i <= frames; ++i) {
    const float t = float(i) / float(frames);
    plug.probe()->inject_mouse_pos(plug.p, x + dx * t, y + dy * t);
    ui_tick(plug, view);
  }
  plug.probe()->inject_mouse_button(plug.p, 0, false);
  ui_settle(plug, view, 2);
}

void scroll_to_widget(Plugin& plug, void* view, const char* name) {
  RectF scroll;
  REQUIRE(rect_of(plug, "inspector/scroll", scroll));
  for (int i = 0; i < 80; ++i) {
    RectF r;
    REQUIRE_MESSAGE(rect_of(plug, name, r), name);
    if (r.y0 >= scroll.y0 && r.y1 <= scroll.y1) return;
    plug.probe()->inject_mouse_pos(plug.p, scroll.cx(), scroll.cy());
    plug.probe()->inject_mouse_wheel(plug.p, 0.0f, r.y1 > scroll.y1 ? -1.0f : 1.0f);
    ui_tick(plug, view);
    ui_tick(plug, view);
  }
  FAIL("could not scroll to " << name);
}

void choose_ui_scale(Plugin& plug, void* view, int option) {
  const auto name = [](int i) { return "settings/app/ui_scale/option/" + std::to_string(i); };
  scroll_to_widget(plug, view, "settings/app/ui_scale");
  click_when_ready(plug, view, "settings/app/ui_scale");
  for (int turn = 0; turn < 40; ++turn) {
    ui_settle(plug, view, 1);
    RectF r;
    if (rect_of(plug, name(option).c_str(), r)) break;
    int shown = 0;
    while (shown < 9 && !rect_of(plug, name(shown).c_str(), r)) ++shown;
    REQUIRE(shown < 9);
    plug.probe()->inject_mouse_pos(plug.p, r.cx(), r.cy());
    plug.probe()->inject_mouse_wheel(plug.p, 0.0f, shown < option ? -1.0f : 1.0f);
    ui_tick(plug, view);
  }
  click_when_ready(plug, view, name(option).c_str());
}

void type_into_widget(Plugin& plug, void* view, const char* name, const char* text) {
  scroll_to_widget(plug, view, name);
  click_when_ready(plug, view, name);
  ui_settle(plug, view, 2);
  plug.probe()->inject_text(plug.p, text);
  ui_tick(plug, view);
  key_tap(plug, view, ImGuiKey_Enter);
  ui_settle(plug, view, 2);
}

}

TEST_CASE("T16 real window walkthrough: both bays, Inspector, both settings pages, menus, editors and resize") {
  evidence_dir();
  for (const auto& size : {std::pair<uint32_t, uint32_t>{800, 500}, std::pair<uint32_t, uint32_t>{1344, 756}}) {
    const std::string tag = std::to_string(size.first) + "x" + std::to_string(size.second);
    GuiHost host(size.first, size.second);
    Plugin& plug = host.plug;
    const std::string fixture = slurp(std::string(kFixtures) + "/window_v14.json");
    REQUIRE(plug.load_state(fixture));
    fit_window(plug, host.view);
    const auto* probe = plug.probe();
    REQUIRE(probe->rendered_frames(plug.p) > 0);
    for (const char* name : {"topbar", "topbar/bay/seg/0", "topbar/bay/seg/1", "topbar/bay/seg/2", "inspector", "inspector/tabs_switcher/seg/0",
                             "inspector/tabs_switcher/seg/1", "inspector/tabs_switcher/seg/2",
                             "patchbay/box/1", "patchbay/box/2", "patchbay/box/3"})
      CHECK_MESSAGE(probe->widget_rect(plug.p, name, nullptr, nullptr, nullptr, nullptr), name);
    click_when_ready(plug, host.view, "inspector/tabs_switcher/seg/1");
    CHECK(wait_widget(plug, host.view, "inspector/patch_settings"));
    click_when_ready(plug, host.view, "inspector/tabs_switcher/seg/2");
    CHECK(wait_widget(plug, host.view, "settings/app"));
    CHECK(wait_widget(plug, host.view, "settings/app/host_note"));
    CHECK_FALSE(probe->widget_rect(plug.p, "settings/app/fake_output", nullptr, nullptr, nullptr, nullptr));
    click_when_ready(plug, host.view, "inspector/tabs_switcher/seg/0");

    click_when_ready(plug, host.view, "topbar/bay/seg/0");
    CHECK(wait_widget(plug, host.view, "controlbay/deck"));
    for (const char* name : {"controlbay/deck/pitch_bend", "controlbay/deck/mod_wheel",
                             "controlbay/deck/expression", "controlbay/deck/meters",
                             "controlbay/deck/master", "controlbay/deck/limiter"})
      CHECK_MESSAGE(probe->widget_rect(plug.p, name, nullptr, nullptr, nullptr, nullptr), name);
    click_when_ready(plug, host.view, "topbar/bay/seg/1");
    fit_window(plug, host.view);

    right_click_widget(plug, host.view, "patchbay/box/2/header");
    CHECK(wait_widget(plug, host.view, "patchbay/menu"));
    key_tap(plug, host.view, ImGuiKey_Escape);
    CHECK_FALSE(probe->widget_rect(plug.p, "patchbay/menu", nullptr, nullptr, nullptr, nullptr));

    plug.probe()->inject_key(plug.p, int(ImGuiKey_Tab), true);
    ui_tick(plug, host.view);
    plug.probe()->inject_key(plug.p, int(ImGuiKey_Tab), false);
    CHECK(wait_widget(plug, host.view, "patchbay/add_modal"));
    key_tap(plug, host.view, ImGuiKey_Escape);
    CHECK_FALSE(probe->widget_rect(plug.p, "patchbay/add_modal", nullptr, nullptr, nullptr, nullptr));

    const std::string modal = slurp(std::string(kFixtures) + "/modal_table.json");
    REQUIRE(plug.load_state(modal));
    fit_window(plug, host.view);
    click_when_ready(plug, host.view, "patchbay/box/2/header/editor");
    CHECK(wait_widget(plug, host.view, "modetable/close"));
    REQUIRE(host.gui->set_size(plug.p, size.first + 120u, size.second + 80u));
    ui_settle(plug, host.view, 4);
    float sw = 0, sh = 0;
    probe->display_size(plug.p, &sw, &sh);
    CHECK(sw == doctest::Approx(float(size.first + 120u)).epsilon(0.02));
    CHECK(sh == doctest::Approx(float(size.second + 80u)).epsilon(0.02));
    CHECK(wait_widget(plug, host.view, "modetable/close"));
    click_when_ready(plug, host.view, "modetable/close");
    REQUIRE(host.gui->set_size(plug.p, size.first, size.second));
    ui_settle(plug, host.view, 4);

    const std::string wave = slurp(std::string(kFixtures) + "/wavetable.json");
    REQUIRE(plug.load_state(wave));
    fit_window(plug, host.view);
    click_when_ready(plug, host.view, "patchbay/box/1/header/editor");
    CHECK(wait_widget(plug, host.view, "wavetable/close"));
    click_when_ready(plug, host.view, "wavetable/close");
    CHECK_FALSE(probe->widget_rect(plug.p, "wavetable/close", nullptr, nullptr, nullptr, nullptr));

    REQUIRE(plug.load_state(fixture));
    fit_window(plug, host.view);
    click_when_ready(plug, host.view, "inspector/tabs_switcher/seg/2");
    click_when_ready(plug, host.view, "settings/app/mode/seg/1");
    ui_settle(plug, host.view, 4);
    std::vector<uint8_t> px;
    uint32_t w = 0, h = 0;
    REQUIRE(read_frame(plug, px, w, h));
    float lw = 0, lh = 0;
    probe->display_size(plug.p, &lw, &lh);
    const ColorTokens& dark_col = kTokens.themes[1].color;
    const auto dark_px = frame_pixel(px, w, h, lw, lh, 2.0f, 2.0f);
    CHECK(dark_px == std::array<uint8_t, 3>{dark_col.panel.r, dark_col.panel.g, dark_col.panel.b});
    write_png(std::string(kEvidence) + "/t16_walkthrough_dark_" + tag + ".png", px, w, h);
    click_when_ready(plug, host.view, "settings/app/mode/seg/0");
    ui_settle(plug, host.view, 4);
    REQUIRE(read_frame(plug, px, w, h));
    const ColorTokens& light_col = kTokens.themes[0].color;
    const auto light_px = frame_pixel(px, w, h, lw, lh, 2.0f, 2.0f);
    CHECK(light_px == std::array<uint8_t, 3>{light_col.panel.r, light_col.panel.g, light_col.panel.b});
    write_png(std::string(kEvidence) + "/t16_walkthrough_light_" + tag + ".png", px, w, h);

    RectF top100;
    REQUIRE(probe->widget_rect(plug.p, "topbar", nullptr, nullptr, nullptr, nullptr));
    REQUIRE(rect_of(plug, "topbar", top100));
    for (const auto& [scale, option] : {std::pair{75, 0}, std::pair{150, 5}, std::pair{200, 7}, std::pair{100, 2}}) {
      choose_ui_scale(plug, host.view, option);
      ui_settle(plug, host.view, 4);
      RectF top;
      REQUIRE(rect_of(plug, "topbar", top));
      CHECK(top.h() >= top100.h() * float(scale) / 100.0f * 0.97f);
      CHECK(wait_widget(plug, host.view, "settings/app/ui_scale"));
      REQUIRE(read_frame(plug, px, w, h));
      write_png(std::string(kEvidence) + "/t16_walkthrough_scale" + std::to_string(scale) + "_" + tag + ".png", px,
                w, h);
    }
    CHECK(probe->display_scale(plug.p) > 0.0f);
    note_log("t16_walkthrough: size=" + tag + " display_scale=" +
             std::to_string(probe->display_scale(plug.p)) + " fb_scale=" +
             std::to_string(probe->framebuffer_scale(plug.p)));
  }
}

TEST_CASE("T16 host: every edit kind marks state dirty, unused keys change nothing, save/load while open") {
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(slurp(std::string(kFixtures) + "/window_v14.json")));
  fit_window(plug, host.view);
  auto* probe = plug.probe();
  const auto dirty = [&] { return plug.host.dirty_marks; };
  const std::string base = plug.save_state();

  key_tap(plug, host.view, ImGuiKey_F5);
  key_tap(plug, host.view, ImGuiKey_B);
  ui_settle(plug, host.view, 2);
  CHECK(plug.save_state() == base);
  CHECK(dirty() == 0);

  click_when_ready(plug, host.view, "patchbay/box/6/header");
  ui_settle(plug, host.view, 2);
  CHECK(wait_widget(plug, host.view, "inspector/param/coarse/control"));
  RectF control;
  REQUIRE(rect_of(plug, "inspector/param/coarse/control", control));
  const uint64_t rev_param = probe->edit_revision(plug.p);
  const int dirty_param = dirty();
  inject_drag(plug, host.view, control.cx(), control.cy(), 0.0f, -28.0f);
  ui_settle(plug, host.view, 2);
  CHECK(probe->edit_revision(plug.p) > rev_param);
  CHECK(dirty() > dirty_param);

  RectF box6;
  REQUIRE(rect_of(plug, "patchbay/box/6/header", box6));
  const uint64_t rev_move = probe->edit_revision(plug.p);
  const int dirty_move = dirty();
  inject_drag(plug, host.view, box6.x0 + box6.w() * 0.6f, box6.cy(), 30.0f, 18.0f);
  ui_settle(plug, host.view, 2);
  CHECK(dirty() > dirty_move);
  CHECK(probe->edit_revision(plug.p) > rev_move);

  right_click_widget(plug, host.view, "patchbay/box/6/header");
  CHECK(wait_widget(plug, host.view, "patchbay/menu/item/0"));
  const int dirty_struct = dirty();
  const uint64_t rev_struct = probe->edit_revision(plug.p);
  click_when_ready(plug, host.view, "patchbay/menu/item/0");
  ui_settle(plug, host.view, 2);
  CHECK(dirty() > dirty_struct);
  CHECK(probe->edit_revision(plug.p) > rev_struct);
  CHECK(nlohmann::json::parse(plug.save_state()).at("modules").at(5).at("bypass") == true);

  const std::string wave = slurp(std::string(kFixtures) + "/wavetable.json");
  REQUIRE(plug.load_state(wave));
  fit_window(plug, host.view);
  click_when_ready(plug, host.view, "patchbay/box/1/header/editor");
  click_when_ready(plug, host.view, "wavetable/category/generated");
  CHECK(wait_widget(plug, host.view, "wavetable/item/formants"));
  const int dirty_data = dirty();
  const uint64_t rev_data = probe->edit_revision(plug.p);
  click_when_ready(plug, host.view, "wavetable/item/formants");
  ui_settle(plug, host.view, 2);
  CHECK(dirty() > dirty_data);
  CHECK(probe->edit_revision(plug.p) > rev_data);

  REQUIRE(plug.load_state(slurp(std::string(kFixtures) + "/window_v14.json")));
  fit_window(plug, host.view);
  click_when_ready(plug, host.view, "patchbay/box/6/header");
  ui_settle(plug, host.view, 2);
  CHECK(wait_widget(plug, host.view, "inspector/expose"));
  const int dirty_exposed = dirty();
  const uint64_t rev_exposed = probe->edit_revision(plug.p);
  click_when_ready(plug, host.view, "inspector/expose");
  ui_settle(plug, host.view, 2);
  CHECK(dirty() > dirty_exposed);
  CHECK(probe->edit_revision(plug.p) > rev_exposed);
  CHECK_FALSE(nlohmann::json::parse(plug.save_state()).at("exposed").empty());

  const std::string out_dir = kEvidence;
  const std::string valid_path = out_dir + "/t16_dirty_open.json";
  write_text(valid_path, slurp(std::string(kFixtures) + "/controlbay.json"));
  RectF path;
  click_when_ready(plug, host.view, "topbar/bay/seg/2");
  ui_settle(plug, host.view, 2);
  REQUIRE(rect_of(plug, "file/path", path));
  inject_click(plug, host.view, path.cx(), path.cy());
  ui_settle(plug, host.view, 1);
  probe->inject_text(plug.p, valid_path.c_str());
  ui_settle(plug, host.view, 2);
  const int dirty_loaded = dirty();
  click_when_ready(plug, host.view, "file/open");
  ui_settle(plug, host.view, 3);
  CHECK(dirty() > dirty_loaded);
  click_when_ready(plug, host.view, "topbar/bay/seg/1");
  REQUIRE(wait_widget(plug, host.view, "patchbay/box/1"));

  const std::string saved_control = plug.save_state();
  const std::string window = slurp(std::string(kFixtures) + "/window_v14.json");
  REQUIRE(plug.load_state(window));
  ui_settle(plug, host.view, 3);
  CHECK(wait_widget(plug, host.view, "patchbay/box/1"));
  REQUIRE(plug.load_state(saved_control));
  ui_settle(plug, host.view, 3);
  CHECK(plug.save_state() == saved_control);
  CHECK(wait_widget(plug, host.view, "patchbay/box/1"));
  note_log("t16_dirty: marks=" + std::to_string(dirty()));
}

TEST_CASE("T16 host: automation changes a control while the user drags it") {
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(slurp(std::string(kFixtures) + "/alloc.json")));
  plug.activate(48000.0, 16);
  fit_window(plug, host.view);
  click_when_ready(plug, host.view, "topbar/bay/seg/0");
  ui_settle(plug, host.view, 3);
  CHECK(wait_widget(plug, host.view, "controlbay/control/0/svg"));
  RectF knob;
  REQUIRE(rect_of(plug, "controlbay/control/0/svg", knob));
  auto* probe = plug.probe();
  probe->inject_mouse_pos(plug.p, knob.cx(), knob.cy());
  ui_tick(plug, host.view);
  probe->inject_mouse_button(plug.p, 0, true);
  ui_tick(plug, host.view);
  probe->inject_mouse_pos(plug.p, knob.cx(), knob.cy() - 18.0f);
  ui_tick(plug, host.view);
  EventList events;
  events.slot_value(0, 0, vca_gain_slot(0.5f));
  std::vector<float> l(kBlock), r(kBlock);
  plug.process(uint32_t(kBlock), events, l.data(), r.data(), 0);
  ui_settle(plug, host.view, 3);
  double during = 0.0;
  REQUIRE(probe->param_value(plug.p, 2, "gain", &during));
  CHECK(during == doctest::Approx(0.5).epsilon(1e-6));
  probe->inject_mouse_pos(plug.p, knob.cx(), knob.cy() - 28.0f);
  ui_tick(plug, host.view);
  probe->inject_mouse_button(plug.p, 0, false);
  ui_settle(plug, host.view, 3);
  double after = 0.0;
  REQUIRE(probe->param_value(plug.p, 2, "gain", &after));
  CHECK(std::isfinite(after));
  plug.process(uint32_t(kBlock), EventList{}, l.data(), r.data(), 16);
  const std::string saved = plug.save_state();
  pmo::Patch patch;
  REQUIRE(pmo::load_patch(saved, pmo::Registry::global(), patch).ok);
  CHECK(pmo::save_patch(patch) == saved);
  note_log("t16_automation: during=" + std::to_string(during) + " after=" + std::to_string(after));
  plug.deactivate();
}

TEST_CASE("T16 host: 200 automation ticks keep structure and Pitch Bend drag") {
  GuiHost host(900, 600);
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(slurp(std::string(kFixtures) + "/alloc.json")));
  plug.activate(48000.0, 16);
  fit_window(plug, host.view);
  click_when_ready(plug, host.view, "topbar/bay/seg/0");
  ui_settle(plug, host.view, 3);
  REQUIRE(wait_widget(plug, host.view, "controlbay/deck/pitch_bend/bar"));
  RectF bar;
  REQUIRE(rect_of(plug, "controlbay/deck/pitch_bend/bar", bar));
  const auto* probe = plug.probe();
  const auto* live = plug.ext<pmo_live_probe_t>(PMO_LIVE_PROBE_EXT);
  const uint64_t structure0 = probe->structure_revision(plug.p);
  probe->inject_mouse_pos(plug.p, bar.x0 + bar.w() * 0.83f, bar.cy());
  ui_tick(plug, host.view);
  probe->inject_mouse_button(plug.p, 0, true);
  ui_tick(plug, host.view);
  std::vector<float> l(kBlock), r(kBlock);
  plug.process(uint32_t(kBlock), EventList{}, l.data(), r.data(), 0);
  REQUIRE(live->controller_position(plug.p, 0) > 0.5f);
  for (int i = 0; i < 200; ++i) {
    EventList events;
    events.slot_value(0, 0, (i % 2) == 0 ? 0.25 : 0.75);
    plug.process(uint32_t(kBlock), events, l.data(), r.data(), uint64_t(i + 1) * kBlock);
    ui_tick(plug, host.view);
    CHECK(probe->structure_revision(plug.p) == structure0);
  }
  plug.process(uint32_t(kBlock), EventList{}, l.data(), r.data(), 201 * kBlock);
  CHECK(live->controller_position(plug.p, 0) > 0.5f);
  probe->inject_mouse_button(plug.p, 0, false);
  ui_tick(plug, host.view);
  plug.deactivate();
}

TEST_CASE("T16 host: 200 automation ticks preserve every user gesture") {
  struct Outcome {
    int ticks = 0;
    int64_t structure_delta = -1;
    double pitch_held = 0.0;
    double pitch_released = -1.0;
    double cutoff_before = 0.0;
    double cutoff_knob = 0.0;
    size_t cables_before = 0;
    size_t cables_after = 0;
    std::string cables;
    int last_cable_from = 0;
    std::string last_cable_to;
    double attack_before = 0.0;
    double attack_after = 0.0;
    double typed_cutoff = 0.0;
    bool menu_held = false;
    bool idle_clean = false;
  };
  auto fixture_text = [&] {
    std::string text = slurp(std::string(PMO_SOURCE_DIR) + "/tests/ui/T16/fixtures/commands.json");
    const std::string old = "\"block_size\": 32";
    const size_t at = text.find(old);
    REQUIRE(at != std::string::npos);
    text.replace(at, old.size(), "\"block_size\": 16");
    return text;
  };
  auto run = [&](bool automate) {
    Outcome out;
    GuiHost host(1344, 756);
    Plugin& plug = host.plug;
    REQUIRE(plug.load_state(fixture_text()));
    plug.activate(48000.0, 16);
    fit_window(plug, host.view);
    click_when_ready(plug, host.view, "topbar/bay/seg/0");
    ui_settle(plug, host.view, 3);
    REQUIRE(wait_widget(plug, host.view, "controlbay/deck/pitch_bend/bar"));
    REQUIRE(wait_widget(plug, host.view, "controlbay/control/0/svg"));
    REQUIRE(wait_widget(plug, host.view, "controlbay/envelope/node/attack"));
    const auto* probe = plug.probe();
    const auto* live = plug.ext<pmo_live_probe_t>(PMO_LIVE_PROBE_EXT);
    const uint64_t structure0 = probe->structure_revision(plug.p);
    std::vector<float> l(kBlock), r(kBlock);
    auto auto_tick = [&] {
      EventList events;
      if (automate) {
        const double value = 0.1 + 0.8 * double(out.ticks % 17) / 16.0;
        events.slot_value(0, 3, value);
      }
      plug.process(uint32_t(kBlock), events, l.data(), r.data(), uint64_t(out.ticks + 1) * kBlock);
      ui_tick(plug, host.view);
      ++out.ticks;
    };
    auto click_auto = [&](const char* name) {
      RectF r;
      REQUIRE_MESSAGE(rect_of(plug, name, r), name);
      probe->inject_mouse_pos(plug.p, r.cx(), r.cy());
      auto_tick();
      probe->inject_mouse_button(plug.p, 0, true);
      auto_tick();
      probe->inject_mouse_button(plug.p, 0, false);
      auto_tick();
      auto_tick();
    };
    RectF bar;
    REQUIRE(rect_of(plug, "controlbay/deck/pitch_bend/bar", bar));
    probe->inject_mouse_pos(plug.p, bar.x0 + bar.w() * 0.83f, bar.cy());
    auto_tick();
    probe->inject_mouse_button(plug.p, 0, true);
    auto_tick();
    for (int i = 0; i < 26; ++i) auto_tick();
    out.pitch_held = double(live->controller_position(plug.p, 0));
    probe->inject_mouse_button(plug.p, 0, false);
    auto_tick();
    auto_tick();
    out.pitch_released = double(live->controller_position(plug.p, 0));

    double cutoff_before = 0.0;
    REQUIRE(probe->param_value(plug.p, 4, "cutoff", &cutoff_before));
    out.cutoff_before = cutoff_before;
    RectF knob;
    REQUIRE(rect_of(plug, "controlbay/control/0/svg", knob));
    probe->inject_mouse_pos(plug.p, knob.cx(), knob.cy());
    auto_tick();
    probe->inject_mouse_button(plug.p, 0, true);
    auto_tick();
    for (int i = 1; i <= 12; ++i) {
      probe->inject_mouse_pos(plug.p, knob.cx(), knob.cy() - float(i) * 2.5f);
      auto_tick();
    }
    for (int i = 0; i < 14; ++i) auto_tick();
    probe->inject_mouse_button(plug.p, 0, false);
    auto_tick();
    auto_tick();
    REQUIRE(probe->param_value(plug.p, 4, "cutoff", &out.cutoff_knob));

    click_auto("topbar/bay/seg/1");
    RectF src, dst;
    REQUIRE(rect_of(plug, "patchbay/box/1/port/outlet/out", src));
    REQUIRE(rect_of(plug, "patchbay/box/3/port/param/gain", dst));
    const auto before_cables = nlohmann::json::parse(plug.save_state()).at("cables");
    out.cables_before = before_cables.size();
    probe->inject_mouse_pos(plug.p, src.cx(), src.cy());
    auto_tick();
    probe->inject_mouse_button(plug.p, 0, true);
    auto_tick();
    for (int i = 1; i <= 8; ++i) {
      const float t = float(i) / 8.0f;
      probe->inject_mouse_pos(plug.p, src.cx() + (dst.cx() - src.cx()) * t,
                              src.cy() + (dst.cy() - src.cy()) * t);
      auto_tick();
    }
    for (int i = 0; i < 20; ++i) auto_tick();
    probe->inject_mouse_button(plug.p, 0, false);
    auto_tick();
    for (int i = 0; i < 4; ++i) auto_tick();
    const auto after_cables = nlohmann::json::parse(plug.save_state()).at("cables");
    out.cables_after = after_cables.size();
    out.cables = after_cables.dump();
    out.last_cable_from = after_cables.back().at("from").at("module").get<int>();
    out.last_cable_to = after_cables.back().at("to").value("param", "");

    click_auto("topbar/bay/seg/0");
    double attack_before = 0.0;
    REQUIRE(probe->param_value(plug.p, 2, "attack", &attack_before));
    out.attack_before = attack_before;
    RectF node;
    REQUIRE(rect_of(plug, "controlbay/envelope/node/attack", node));
    probe->inject_mouse_pos(plug.p, node.cx(), node.cy());
    auto_tick();
    probe->inject_mouse_button(plug.p, 0, true);
    auto_tick();
    for (int i = 1; i <= 10; ++i) {
      probe->inject_mouse_pos(plug.p, node.cx() + float(i) * 4.0f, node.cy());
      auto_tick();
    }
    for (int i = 0; i < 15; ++i) auto_tick();
    probe->inject_mouse_button(plug.p, 0, false);
    auto_tick();
    auto_tick();
    auto_tick();
    REQUIRE(probe->param_value(plug.p, 2, "attack", &out.attack_after));

    RectF readout;
    REQUIRE(rect_of(plug, "controlbay/control/0/readout", readout));
    probe->inject_mouse_pos(plug.p, readout.cx(), readout.cy());
    auto_tick();
    probe->inject_mouse_button(plug.p, 0, true);
    auto_tick();
    probe->inject_mouse_button(plug.p, 0, false);
    auto_tick();
    auto_tick();
    auto_tick();
    auto_tick();
    probe->inject_key(plug.p, int(ImGuiMod_Super), true);
    auto_tick();
    probe->inject_key(plug.p, int(ImGuiKey_A), true);
    auto_tick();
    probe->inject_key(plug.p, int(ImGuiKey_A), false);
    auto_tick();
    probe->inject_key(plug.p, int(ImGuiMod_Super), false);
    auto_tick();
    probe->inject_text(plug.p, "8");
    auto_tick();
    probe->inject_text(plug.p, "8");
    auto_tick();
    probe->inject_text(plug.p, "0");
    auto_tick();
    probe->inject_key(plug.p, int(ImGuiKey_Enter), true);
    auto_tick();
    probe->inject_key(plug.p, int(ImGuiKey_Enter), false);
    auto_tick();
    for (int i = 0; i < 18; ++i) auto_tick();
    REQUIRE(probe->param_value(plug.p, 4, "cutoff", &out.typed_cutoff));

    click_auto("topbar/bay/seg/1");
    RectF header;
    REQUIRE(rect_of(plug, "patchbay/box/1/header", header));
    probe->inject_mouse_pos(plug.p, header.cx(), header.cy());
    auto_tick();
    probe->inject_mouse_button(plug.p, 0, true);
    auto_tick();
    probe->inject_mouse_button(plug.p, 0, false);
    auto_tick();
    auto_tick();
    probe->inject_mouse_button(plug.p, 1, true);
    auto_tick();
    probe->inject_mouse_button(plug.p, 1, false);
    auto_tick();
    auto_tick();
    bool menu_held = true;
    for (int i = 0; i < 23; ++i) {
      auto_tick();
      RectF menu;
      if (!rect_of(plug, "patchbay/menu", menu)) menu_held = false;
    }
    out.menu_held = menu_held;
    out.structure_delta = int64_t(probe->structure_revision(plug.p)) - int64_t(structure0);
    const uint64_t frames = probe->rendered_frames(plug.p);
    for (int i = 0; i < 12; ++i) ui_tick(plug, host.view);
    out.idle_clean = probe->rendered_frames(plug.p) == frames;
    plug.deactivate();
    return out;
  };
  const Outcome baseline = run(false);
  const Outcome automated = run(true);
  CHECK(baseline.ticks == 200);
  CHECK(automated.ticks == 200);
  CHECK(baseline.structure_delta == 1);
  CHECK(automated.structure_delta == 1);
  CHECK(automated.pitch_held == doctest::Approx(baseline.pitch_held).epsilon(1e-6));
  CHECK(automated.pitch_held > 0.5);
  CHECK(automated.pitch_released == doctest::Approx(0.0).epsilon(1e-6));
  CHECK(automated.pitch_released == doctest::Approx(baseline.pitch_released).epsilon(1e-6));
  CHECK(automated.cutoff_knob != doctest::Approx(automated.cutoff_before));
  CHECK(automated.cutoff_knob == doctest::Approx(baseline.cutoff_knob).epsilon(1e-9));
  CHECK(baseline.cables_after == baseline.cables_before);
  CHECK(automated.cables_after == automated.cables_before);
  CHECK(baseline.last_cable_from == 1);
  CHECK(baseline.last_cable_to == "gain");
  CHECK(automated.cables == baseline.cables);
  CHECK(automated.attack_after != doctest::Approx(automated.attack_before));
  CHECK(automated.attack_after == doctest::Approx(baseline.attack_after).epsilon(1e-9));
  CHECK(automated.typed_cutoff == doctest::Approx(baseline.typed_cutoff).epsilon(1e-6));
  CHECK(automated.typed_cutoff == doctest::Approx(81.0).epsilon(1e-6));
  CHECK(automated.menu_held);
  CHECK(automated.idle_clean);
}

TEST_CASE("T16 settings guard: plugin window uses an isolated temporary settings folder") {
  const char* dir = std::getenv("PMO_SETTINGS_DIR");
  REQUIRE(dir != nullptr);
  REQUIRE(dir[0] != '\0');
  const char* guard = std::getenv("PMO_SETTINGS_GUARD");
  REQUIRE(guard != nullptr);
  REQUIRE(std::string(guard) == "1");
  const std::filesystem::path root =
      std::filesystem::weakly_canonical(std::filesystem::temp_directory_path() / "pmo-orchestra-test-settings");
  const std::string prefix = root.string();
  const std::string actual = std::filesystem::weakly_canonical(std::filesystem::path(dir)).string();
  REQUIRE(actual.size() > prefix.size());
  CHECK(actual.rfind(prefix, 0) == 0);
  const std::filesystem::path path = user_settings_path();
  CHECK(path == std::filesystem::path(dir) / "settings.json");
  CHECK_FALSE(std::filesystem::exists(path));
  GuiHost host;
  fit_window(host.plug, host.view);
  CHECK_FALSE(std::filesystem::exists(path));
}

TEST_CASE("T16 two live instances keep separate undo and settings") {
  GuiHost a;
  GuiHost b;
  const std::string fixture = slurp(std::string(kFixtures) + "/window_v14.json");
  REQUIRE(a.plug.load_state(fixture));
  REQUIRE(b.plug.load_state(fixture));
  fit_window(a.plug, a.view);
  fit_window(b.plug, b.view);
  auto* pa = a.plug.probe();
  auto* pb = b.plug.probe();
  CHECK(pa->live_imgui_contexts(a.plug.p) == 2);
  CHECK(pa->rendered_frames(a.plug.p) > 0);
  CHECK(pb->rendered_frames(b.plug.p) > 0);
  const std::string a_before = a.plug.save_state();
  const std::string b_before = b.plug.save_state();

  right_click_widget(a.plug, a.view, "patchbay/box/6/header");
  CHECK(wait_widget(a.plug, a.view, "patchbay/menu/item/0"));
  click_when_ready(a.plug, a.view, "patchbay/menu/item/0");
  ui_settle(a.plug, a.view, 2);
  CHECK(nlohmann::json::parse(a.plug.save_state()).at("modules").at(5).at("bypass") == true);
  CHECK(b.plug.save_state() == b_before);
  key_chord(a.plug, a.view, ImGuiMod_Ctrl, ImGuiKey_Z);
  ui_settle(a.plug, a.view, 2);
  CHECK(a.plug.save_state() == a_before);
  CHECK(b.plug.save_state() == b_before);

  click_when_ready(a.plug, a.view, "inspector/tabs_switcher/seg/2");
  CHECK(wait_widget(a.plug, a.view, "settings/app/mode/seg/1"));
  click_when_ready(a.plug, a.view, "settings/app/mode/seg/1");
  ui_settle(a.plug, a.view, 4);
  std::vector<uint8_t> fa, fb;
  uint32_t wa = 0, ha = 0, wb = 0, hb = 0;
  REQUIRE(read_frame(a.plug, fa, wa, ha));
  REQUIRE(read_frame(b.plug, fb, wb, hb));
  float lwa = 0, lha = 0, lwb = 0, lhb = 0;
  pa->display_size(a.plug.p, &lwa, &lha);
  pb->display_size(b.plug.p, &lwb, &lhb);
  const ColorTokens& dark = kTokens.themes[1].color;
  const ColorTokens& light = kTokens.themes[0].color;
  CHECK(frame_pixel(fa, wa, ha, lwa, lha, 2.0f, 2.0f) ==
        std::array<uint8_t, 3>{dark.panel.r, dark.panel.g, dark.panel.b});
  CHECK(frame_pixel(fb, wb, hb, lwb, lhb, 2.0f, 2.0f) ==
        std::array<uint8_t, 3>{light.panel.r, light.panel.g, light.panel.b});
  CHECK(b.plug.save_state() == b_before);
  const char* classes[] = {"PuglWrapperView", "PuglWindow", "PuglOpenGLView",
                           "PuglApplicationDelegate", "PuglWindowDelegate"};
  for (const char* suffix : classes) {
    CHECK_FALSE(pmo_test_objc_class_exists(suffix));
    CHECK(pmo_test_objc_prefixed_class_exists(suffix));
  }
  const char* cls = pa->class_name(a.plug.p);
  REQUIRE(cls != nullptr);
  CHECK(std::string(cls).rfind("PMO_", 0) == 0);
  note_log(std::string("t16_two_live: class=") + cls + " a=" + std::to_string(wa) + "x" +
           std::to_string(ha) + " b=" + std::to_string(wb) + "x" + std::to_string(hb));
}
#endif
