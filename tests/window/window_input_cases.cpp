// SPDX-License-Identifier: GPL-3.0-or-later
#include "window_rig.h"

#include <plugin_gui.h>
#include <pmo_imgui_pugl.h>
#include <settings/app_settings.h>
#include <window_size.h>

#include <cfloat>

namespace {

using pmo::gui::ImGuiPuglInput;
using pmo::gui::WindowSize;

struct InputRig {
  ImGuiContext* before = ImGui::GetCurrentContext();
  ImGuiContext* context = ImGui::CreateContext();
  ImGuiPuglInput input;

  InputRig() {
    ImGui::SetCurrentContext(context);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigMacOSXBehaviors = true;
    io.ConfigInputTrickleEventQueue = false;
    io.DisplaySize = ImVec2(400.0f, 300.0f);
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    frame();
  }
  ~InputRig() {
    ImGui::DestroyContext(context);
    ImGui::SetCurrentContext(before);
  }
  void frame() {
    ImGui::NewFrame();
    ImGui::EndFrame();
  }
  void key(PuglEventType type, uint32_t code, uint32_t key, uint32_t mods) {
    PuglEvent event{};
    event.key.type = type;
    event.key.keycode = code;
    event.key.key = key;
    event.key.state = mods;
    input.handle(event, ImGui::GetIO(), 2.0f);
  }
  void button(PuglEventType type, double x, double y) {
    PuglEvent event{};
    event.button.type = type;
    event.button.x = x;
    event.button.y = y;
    input.handle(event, ImGui::GetIO(), 2.0f);
  }
  void crossing(PuglEventType type, double x, double y) {
    PuglEvent event{};
    event.crossing.type = type;
    event.crossing.x = x;
    event.crossing.y = y;
    input.handle(event, ImGui::GetIO(), 2.0f);
  }
};

WindowSize shown_size(Plugin& plug) {
  float w = 0, h = 0;
  plug.probe()->display_size(plug.p, &w, &h);
  return {uint32_t(w), uint32_t(h)};
}

WindowSize offered_size(Plugin& plug) {
  WindowSize size;
  REQUIRE(plug.ext<clap_plugin_gui_t>(CLAP_EXT_GUI)->get_size(plug.p, &size.width, &size.height));
  return size;
}

}

TEST_CASE("window input: a Cmd chord without key up leaves no key held") {
  InputRig rig;
  rig.key(PUGL_KEY_PRESS, 55, PUGL_KEY_SUPER_L, 0);
  rig.key(PUGL_KEY_PRESS, 6, 'z', PUGL_MOD_SUPER);
  rig.frame();
  CHECK(ImGui::GetIO().KeyCtrl);
  rig.key(PUGL_KEY_RELEASE, 55, PUGL_KEY_SUPER_L, PUGL_MOD_SUPER);
  rig.frame();
  CHECK_FALSE(ImGui::GetIO().KeyCtrl);
  CHECK_FALSE(ImGui::IsKeyDown(ImGuiKey_Z));
}

TEST_CASE("window input: a key held before Cmd is released by Cmd") {
  InputRig rig;
  rig.key(PUGL_KEY_PRESS, 0, 'a', 0);
  rig.frame();
  CHECK(ImGui::IsKeyDown(ImGuiKey_A));
  rig.key(PUGL_KEY_PRESS, 55, PUGL_KEY_SUPER_L, 0);
  rig.frame();
  CHECK_FALSE(ImGui::IsKeyDown(ImGuiKey_A));
}

TEST_CASE("window input: a release finds its press when Shift changed the character") {
  InputRig rig;
  rig.key(PUGL_KEY_PRESS, 18, '1', 0);
  rig.frame();
  CHECK(ImGui::IsKeyDown(ImGuiKey_1));
  rig.key(PUGL_KEY_RELEASE, 18, '!', PUGL_MOD_SHIFT);
  rig.frame();
  CHECK_FALSE(ImGui::IsKeyDown(ImGuiKey_1));
}

TEST_CASE("window input: Shift pressed while a key repeats leaves no key held") {
  InputRig rig;
  rig.key(PUGL_KEY_PRESS, 18, '1', 0);
  rig.frame();
  CHECK(ImGui::IsKeyDown(ImGuiKey_1));
  rig.key(PUGL_KEY_PRESS, 18, '/', PUGL_MOD_SHIFT);
  rig.frame();
  CHECK_FALSE(ImGui::IsKeyDown(ImGuiKey_1));
  CHECK(ImGui::IsKeyDown(ImGuiKey_Slash));
  rig.key(PUGL_KEY_RELEASE, 18, '/', PUGL_MOD_SHIFT);
  rig.frame();
  CHECK_FALSE(ImGui::IsKeyDown(ImGuiKey_1));
  CHECK_FALSE(ImGui::IsKeyDown(ImGuiKey_Slash));
}

TEST_CASE("window input: the pointer leaves the interface, but not during a drag") {
  InputRig rig;
  rig.crossing(PUGL_POINTER_IN, 100.0, 80.0);
  rig.frame();
  CHECK(ImGui::GetIO().MousePos.x == doctest::Approx(50.0f));
  rig.crossing(PUGL_POINTER_OUT, -4.0, 80.0);
  rig.frame();
  CHECK_FALSE(ImGui::IsMousePosValid());
  rig.button(PUGL_BUTTON_PRESS, 100.0, 80.0);
  rig.frame();
  rig.crossing(PUGL_POINTER_OUT, -4.0, 80.0);
  rig.frame();
  CHECK(ImGui::IsMousePosValid());
  CHECK(ImGui::IsMouseDown(0));
  rig.button(PUGL_BUTTON_RELEASE, -20.0, 80.0);
  rig.frame();
  CHECK_FALSE(ImGui::IsMouseDown(0));
  CHECK_FALSE(ImGui::IsMousePosValid());
}

TEST_CASE("window input: the wheel arrives in lines and moves the content the natural way") {
  InputRig rig;
  PuglEvent event{};
  event.scroll.type = PUGL_SCROLL;
  event.scroll.x = 100.0;
  event.scroll.y = 80.0;
  event.scroll.dx = -1.5;
  event.scroll.dy = 2.0;
  rig.input.handle(event, ImGui::GetIO(), 2.0f);
  ImGui::NewFrame();
  CHECK(ImGui::GetIO().MouseWheelH == doctest::Approx(1.5f));
  CHECK(ImGui::GetIO().MouseWheel == doctest::Approx(2.0f));
  ImGui::EndFrame();
}

TEST_CASE("window size: default, minimum, damaged file and separate standalone and plugin sizes") {
  CHECK(pmo::gui::load_window_size(false) == pmo::gui::kDefaultWindow);
  REQUIRE(pmo::gui::save_window_size(true, {1500, 900}));
  CHECK(pmo::gui::load_window_size(true) == WindowSize{1500, 900});
  CHECK(pmo::gui::load_window_size(false) == pmo::gui::kDefaultWindow);
  REQUIRE(pmo::gui::save_window_size(false, {100, 700}));
  CHECK(pmo::gui::load_window_size(false) == WindowSize{900, 700});
  CHECK(pmo::gui::load_window_size(true) == WindowSize{1500, 900});
  const auto file = pmo::ui::user_settings_path().parent_path() / "window.json";
  for (const char* text : {"{", "[1]", "{\"plugin\":3}", "{\"plugin\":{\"width\":-5,\"height\":1e99}}"}) {
    std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
    CHECK(pmo::gui::load_window_size(false) == pmo::gui::kDefaultWindow);
  }
}

TEST_CASE("window: draws and follows its parent with no host timer, on the real run loop") {
  GuiHost host(1000, 700);
  Plugin& plug = host.plug;
  CHECK(plug.host.registers == 0);
  pmo_test_run_loop(0.6);
  const uint64_t idle = plug.probe()->rendered_frames(plug.p);
  CHECK(idle > 0);
  plug.probe()->inject_mouse_pos(plug.p, 300.0f, 300.0f);
  pmo_test_run_loop(0.4);
  CHECK(plug.probe()->rendered_frames(plug.p) > idle);
  for (const WindowSize size : {WindowSize{1240, 820}, WindowSize{940, 640}}) {
    pmo_test_window_resize(host.view, size.width, size.height);
    pmo_test_run_loop(0.6);
    CHECK(shown_size(plug) == size);
    std::vector<uint8_t> pixels;
    uint32_t w = 0, h = 0;
    REQUIRE(read_frame(plug, pixels, w, h));
    const float scale = plug.probe()->framebuffer_scale(plug.p);
    CHECK(w == uint32_t(float(size.width) * scale));
    CHECK(h == uint32_t(float(size.height) * scale));
  }
}

TEST_CASE("window: a host that goes below the minimum is asked once for 900x600") {
  GuiHost host(1000, 700);
  Plugin& plug = host.plug;
  pmo_test_window_resize(host.view, 400, 300);
  pmo_test_run_loop(1.2);
  CHECK(plug.host.resize_requests == 1);
  CHECK(plug.host.requested_w == 900);
  CHECK(plug.host.requested_h == 600);
}

TEST_CASE("window: the last size returns in the next window") {
  {
    GuiHost host(1000, 700);
    pmo_test_window_resize(host.view, 1100, 720);
    pmo_test_run_loop(0.1);
  }
  Plugin next;
  const auto* gui = next.ext<clap_plugin_gui_t>(CLAP_EXT_GUI);
  REQUIRE(gui->create(next.p, CLAP_WINDOW_API_COCOA, false));
  CHECK(offered_size(next) == WindowSize{1100, 720});
  uint32_t w = 100, h = 100;
  REQUIRE(gui->adjust_size(next.p, &w, &h));
  CHECK(WindowSize{w, h} == pmo::gui::kMinimumWindow);
  gui->destroy(next.p);
}

TEST_CASE("window: a size given just before the app quits is remembered") {
  GuiHost host(1000, 700);
  pmo_test_run_loop(0.1);
  pmo_test_window_resize(host.view, 1110, 730);
  pmo_test_announce_quit();
  CHECK(pmo::gui::load_window_size(false) == WindowSize{1110, 730});
}

TEST_CASE("window: the minimum we asked an undersized host for does not replace the user's size") {
  {
    GuiHost host(1000, 700);
    pmo_test_window_resize(host.view, 1100, 720);
    pmo_test_run_loop(0.6);
    pmo_test_window_resize(host.view, 400, 300);
    pmo_test_run_loop(0.7);
    REQUIRE(host.plug.host.resize_requests == 1);
    pmo_test_window_resize(host.view, 900, 600);
    pmo_test_run_loop(0.6);
  }
  CHECK(pmo::gui::load_window_size(false) == WindowSize{1100, 720});
}

TEST_CASE("window: a screen change after the window closed does not reach the freed drawing view") {
  for (const bool standalone : {false, true}) {
    CAPTURE(standalone);
    void* parent = pmo_test_window_create(900, 600);
    pmo::ui::PatchEditor editor(pmo::Registry::global());
    auto gui = std::make_unique<pmo::gui::PluginGui>(editor, nullptr, nullptr, standalone);
    clap_window_t window{};
    window.api = CLAP_WINDOW_API_COCOA;
    window.cocoa = parent;
    REQUIRE(gui->set_parent(&window));
    REQUIRE(gui->show());
    void* kept = pmo_test_keep_drawing_view(parent);
    REQUIRE(kept != nullptr);
    pmo_test_announce_screen_change();
    gui.reset();
    pmo_test_announce_screen_change();
    pmo_test_let_go(kept);
    pmo_test_window_destroy(parent);
    pmo_test_announce_screen_change();
  }
}

TEST_CASE("window: a screen change is harmless while the window is on no screen") {
  GuiHost host(1000, 700);
  pmo_test_run_loop(0.2);
  REQUIRE(pmo_test_window_leave_screen(host.view));
  pmo_test_announce_screen_change();
  pmo_test_run_loop(0.2);
  CHECK(host.plug.probe()->rendered_frames(host.plug.p) > 0);
}
