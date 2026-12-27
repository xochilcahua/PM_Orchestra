// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugin_gui.h"

#include "laptop_keys.h"
#include "pmo_gl_tracker.h"
#include "pmo_imgui_pugl.h"
#include "window_size.h"

#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <pmo/controllers.h>
#include <pmo/tap.h>
#define PUGL_NO_INCLUDE_GL_H
#include <pugl/gl.h>
#include <pugl/pugl.h>

#include <chrome/app.h>
#include <controlbay/controlbay.h>
#include <curve_edit/curve_edit_editor.h>
#include <expression/expression_editor.h>
#include <file_write.h>
#include <output_meter/output_meter.h>
#include <segments/segments_editor.h>
#include <sequencer/sequencer_editor.h>
#include <settings/app_settings.h>
#include <modetable/mode_table_editor.h>
#include <tad/font.h>
#include <tad/theme.h>
#include <patchbay/patchbay.h>
#include <wavetable/wavetable_picker.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

#if defined(__APPLE__)
#include "pmo_mac_view.h"

#include <OpenGL/gl3.h>
#else
#include <GL/gl.h>
#endif

#ifndef PMO_PUGL_CLASS_NAME
#define PMO_PUGL_CLASS_NAME "PMO_pmorchestra"
#endif

#ifndef PMO_UI_V14_CHROME
#define PMO_UI_V14_CHROME 0
#endif

#if PMO_UI_V14_CHROME
#include "v14_patchbay.h"
#endif

namespace pmo::gui {

namespace {

std::atomic<uint32_t> g_imgui_contexts{0};
[[maybe_unused]] constexpr double kTimerSeconds = 0.016;
constexpr double kSizeSettleSeconds = 0.4;

#if defined(__APPLE__)
constexpr bool kMacText = true;
#else
constexpr bool kMacText = false;
#endif

}

struct PluginGui::Impl {
  ui::PatchEditor& ed_;
  ui::MeterFeed* meter_feed = nullptr;
  [[maybe_unused]] LiveControllers* controllers = nullptr;
  bool standalone = false;
  [[maybe_unused]] ui::AudioMidiHost* audio_midi = nullptr;
  std::shared_ptr<TapHub> taps;
  ui::MeterLevels shown_meter{};
  ImGuiContext* ctx = nullptr;
  PuglWorld* world = nullptr;
  PuglView* view = nullptr;
#if defined(__APPLE__)
  MacView* mac = nullptr;
#endif
  std::function<void()> on_timer;
  std::function<bool(const std::function<void()>& draw)> draw_gate;
  std::unique_ptr<ui::Patchbay> patchbay;
  std::unique_ptr<ui::ControlBay> controlbay;
  std::unique_ptr<ui::ModeTableEditor> modetable;
  std::unique_ptr<ui::WavetablePicker> wavetable;
  std::unique_ptr<ui::CurveEditEditor> curve_edit;
  std::unique_ptr<ui::SequencerEditor> sequencer;
  std::unique_ptr<ui::SegmentsEditor> segments;
  std::unique_ptr<ui::ExpressionEditor> expression;
#if PMO_UI_V14_CHROME
  std::unique_ptr<ui::chrome::App> chrome;
  std::unique_ptr<ui::ControlBayView> controlbay_view;
  std::array<float, 3> shown_controllers{};
  std::unique_ptr<V14PatchBay> patchbay_v14;
#endif
  WidgetRegistry current;
  WidgetRegistry last;
  std::vector<std::string> names;
  uint32_t logical_w = kDefaultWindow.width;
  uint32_t logical_h = kDefaultWindow.height;
  uint32_t fb_w = 0;
  uint32_t fb_h = 0;
  float scale = 1.0f;
  bool realized = false;
  bool gl_ready = false;
  bool visible = false;
  int view_mode = 0;
  double last_time = 0.0;
#if PMO_UI_V14_CHROME
  double last_chrome_time = 0.0;
#endif
  uint64_t frames = 0;
  uint64_t last_render_ns = 0;
  uint64_t redraw_requests = 0;
  uint64_t last_edit_revision = 0;
  bool dirty = true;
  int settle_frames = 4;
  bool text_focus = false;
  ImGuiPuglInput input;
  std::unique_ptr<LaptopKeys> laptop_keys;
  bool has_focus = false;
  WindowSize saved_size;
  WindowSize chosen_by_us;
  WindowSize watched_size;
  WindowSize refused_size;
  double watched_since = 0.0;
  [[maybe_unused]] std::string clipboard;
  std::array<char, 512> file_path{};
  ui::Theme tad_theme;
  ui::FontSet tad_fonts;

  Impl(ui::PatchEditor& editor, ui::MeterFeed* meter, LiveControllers* live_controllers, bool standalone_host = false,
       ui::AudioMidiHost* audio_host = nullptr, LiveNotes* notes = nullptr,
       std::shared_ptr<TapHub> tap_hub = nullptr)
      : ed_(editor), meter_feed(meter), controllers(live_controllers), standalone(standalone_host),
        audio_midi(audio_host), taps(std::move(tap_hub)) {
    ctx = ImGui::CreateContext();
    if (ctx == nullptr) return;
    saved_size = load_window_size(standalone);
    logical_w = saved_size.width;
    logical_h = saved_size.height;
#if defined(__APPLE__)
    mac_screen_limit(&logical_w, &logical_h);
    const WindowSize fitted = at_least_minimum({logical_w, logical_h});
    logical_w = fitted.width;
    logical_h = fitted.height;
#endif
    chosen_by_us = {logical_w, logical_h};
    g_imgui_contexts.fetch_add(1, std::memory_order_relaxed);
    ImGui::SetCurrentContext(ctx);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.DisplaySize = ImVec2(float(logical_w), float(logical_h));
    io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
    io.DeltaTime = 1.0f / 60.0f;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
    io.ConfigMacOSXBehaviors = kMacText;
    connect_clipboard();
    ImGui::GetStyle().AntiAliasedLinesUseTex = false;
    io.UserData = &current;
    io.Fonts->AddFontDefault();
    tad_fonts = ui::load_tad_fonts(io);

    world = puglNewWorld(PUGL_MODULE, 0);
    if (world == nullptr) return;
    puglSetWorldString(world, PUGL_CLASS_NAME, PMO_PUGL_CLASS_NAME);
    view = puglNewView(world);
    if (view == nullptr) return;
    puglSetBackend(view, puglGlBackend());
    puglSetViewHint(view, PUGL_CONTEXT_API, PUGL_OPENGL_API);
    puglSetViewHint(view, PUGL_CONTEXT_VERSION_MAJOR, 3);
    puglSetViewHint(view, PUGL_CONTEXT_VERSION_MINOR, 2);
    puglSetViewHint(view, PUGL_CONTEXT_PROFILE, PUGL_OPENGL_CORE_PROFILE);
    puglSetViewHint(view, PUGL_DOUBLE_BUFFER, PUGL_TRUE);
    puglSetViewHint(view, PUGL_RESIZABLE, PUGL_TRUE);
    puglSetViewHint(view, PUGL_SWAP_INTERVAL, 0);
    puglSetViewHint(view, PUGL_SAMPLES, 0);
    puglSetSizeHint(view, PUGL_DEFAULT_SIZE, logical_w, logical_h);
    puglSetHandle(view, this);
    puglSetEventFunc(view, &Impl::event);

    patchbay = std::make_unique<ui::Patchbay>(ed_);
    patchbay->set_on_open_modetable([this](uint32_t id) { modetable->open(id, 0); });
    patchbay->set_on_open_modetable_b([this](uint32_t id) { modetable->open(id, 1); });
    patchbay->set_on_open_wavetable([this](uint32_t id) { wavetable->open(id); });
    patchbay->set_on_open_curve([this](uint32_t id) { curve_edit->open(id); });
    patchbay->set_on_open_sequencer([this](uint32_t id) { sequencer->open(id); });
    patchbay->set_on_open_segments([this](uint32_t id) { segments->open(id); });
    patchbay->set_on_open_expression([this](uint32_t id) { expression->open(id); });
    controlbay = std::make_unique<ui::ControlBay>(ed_);
    modetable = std::make_unique<ui::ModeTableEditor>(ed_);
    wavetable = std::make_unique<ui::WavetablePicker>(ed_);
    curve_edit = std::make_unique<ui::CurveEditEditor>(ed_);
    sequencer = std::make_unique<ui::SequencerEditor>(ed_);
    segments = std::make_unique<ui::SegmentsEditor>(ed_);
    expression = std::make_unique<ui::ExpressionEditor>(ed_);
    curve_edit->set_look({&tad_theme, &tad_fonts});
    sequencer->set_look({&tad_theme, &tad_fonts});
    segments->set_look({&tad_theme, &tad_fonts});
    expression->set_look({&tad_theme, &tad_fonts});
#if PMO_UI_V14_CHROME
    chrome = std::make_unique<ui::chrome::App>(ed_);
    chrome->set_on_loaded([this] {
      modetable->close();
      wavetable->close();
      curve_edit->close();
      sequencer->close();
      segments->close();
      expression->close();
    });
    controlbay_view = std::make_unique<ui::ControlBayView>(ed_, tad_theme, tad_fonts, meter_feed, controllers);
    if (controllers != nullptr)
      for (int i = 0; i < 3; ++i)
        shown_controllers[size_t(i)] = controllers->position(static_cast<pmo::Controller>(i));
    patchbay_v14 = std::make_unique<V14PatchBay>(
        ed_, tad_theme, tad_fonts, *modetable, *wavetable, *chrome,
        standalone ? ui::HostMode::Standalone : ui::HostMode::Plugin, audio_midi);
    patchbay_v14->set_on_settings_changed([this] { mark_dirty(); });
    patchbay_v14->bay().set_meter(meter_feed);
    patchbay_v14->bay().set_taps(taps);
    patchbay_v14->attach_controlbay(*controlbay_view);
    if (standalone && notes != nullptr) {
      laptop_keys = std::make_unique<LaptopKeys>(*notes);
      laptop_keys->set_on_message([this](const std::string& text) { chrome->show_toast(text); });
      chrome->set_note_keys(laptop_keys.get());
    }
#endif
    last_edit_revision = ed_.edit_revision();
    const char* initial = "patch.json";
    std::copy(initial, initial + std::strlen(initial) + 1, file_path.begin());
  }

  void connect_clipboard() {
#if defined(__APPLE__)
    ImGuiPlatformIO& platform = ImGui::GetPlatformIO();
    platform.Platform_ClipboardUserData = this;
    platform.Platform_GetClipboardTextFn = [](ImGuiContext* context) -> const char* {
      Impl* self = static_cast<Impl*>(ImGui::GetPlatformIO().Platform_ClipboardUserData);
      (void)context;
      self->clipboard = mac_clipboard_text();
      return self->clipboard.c_str();
    };
    platform.Platform_SetClipboardTextFn = [](ImGuiContext*, const char* text) { mac_set_clipboard_text(text); };
#endif
  }

  void release_notes() {
    if (laptop_keys) laptop_keys->release_all();
  }

  static bool is_letter(uint32_t character) {
    return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z');
  }

  bool plays_notes(const PuglEvent& event, bool repeat) {
    if (!laptop_keys) return false;
    constexpr uint32_t kChord = PUGL_MOD_CTRL | PUGL_MOD_ALT | PUGL_MOD_SUPER;
    const bool plays = laptop_keys->on() && !text_focus;
    switch (event.type) {
      case PUGL_FOCUS_OUT:
        release_notes();
        return false;
      case PUGL_KEY_RELEASE:
        laptop_keys->release(event.key.keycode);
        return false;
      case PUGL_KEY_PRESS:
        if (event.key.key == PUGL_KEY_SUPER_L || event.key.key == PUGL_KEY_SUPER_R) release_notes();
        if (!plays || (event.key.state & kChord) != 0) return false;
        return laptop_keys->press(event.key.keycode, repeat) || is_letter(event.key.key);
      case PUGL_TEXT:
        return plays && (event.text.state & kChord) == 0 &&
               (laptop_keys->owns(event.text.keycode) || is_letter(event.text.character));
      default:
        return false;
    }
  }

  void poll_focus() {
#if defined(__APPLE__)
    if (mac_tracks_menu_or_window()) release_notes();
#endif
    const bool focused = realized && puglHasFocus(view);
    if (focused == has_focus) return;
    has_focus = focused;
    PuglEvent event{};
    event.type = focused ? PUGL_FOCUS_IN : PUGL_FOCUS_OUT;
    if (!focused) release_notes();
    ImGui::SetCurrentContext(ctx);
    input.handle(event, ImGui::GetIO(), scale);
    mark_dirty();
  }

  WindowSize current_size() const {
    WindowSize size{logical_w, logical_h};
#if defined(__APPLE__)
    if (mac != nullptr) mac_view_get_size(mac, &size.width, &size.height);
#endif
    return size;
  }

  void watch_size() {
    const WindowSize size = current_size();
    if (size == watched_size) return;
    watched_size = size;
    watched_since = puglGetTime(world);
    if (!(size == chosen_by_us)) chosen_by_us = {};
  }

  bool given_by_user(WindowSize size) const {
#if defined(__APPLE__)
    if (mac != nullptr && (mac_view_full_screen(mac) || mac_view_exceeds_parent(mac))) return false;
#endif
    return size == at_least_minimum(size) && !(size == chosen_by_us);
  }

  void remember_size() {
    if (!realized || !visible) return;
    watch_size();
    if (watched_size == saved_size || !given_by_user(watched_size)) return;
    saved_size = watched_size;
    save_window_size(standalone, saved_size);
  }

  bool size_settled() {
    watch_size();
    return puglGetTime(world) - watched_since >= kSizeSettleSeconds;
  }

  void mark_dirty() {
    dirty = true;
    settle_frames = 12;
  }

  void open_file() {
    std::ifstream in(file_path.data(), std::ios::binary);
    if (!in) {
      ed_.set_message("Cannot open " + std::string(file_path.data()));
      mark_dirty();
      return;
    }
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    ed_.load(text);
    modetable->close();
    wavetable->close();
    curve_edit->close();
    sequencer->close();
    segments->close();
    expression->close();
    mark_dirty();
  }

  void save_file() {
    const std::string text = ed_.save();
    std::string error;
    if (!ui::write_file_atomic(file_path.data(), text, error)) ed_.set_message(error);
    mark_dirty();
  }

  ~Impl() { shutdown(); }

#if defined(__APPLE__)
  void sync_mac_surface() {
    if (!realized || mac == nullptr) return;
    scale = float(puglGetScaleFactor(view));
    mac_view_get_size(mac, &logical_w, &logical_h);
    fb_w = uint32_t(std::max(1.0, std::round(double(logical_w) * scale)));
    fb_h = uint32_t(std::max(1.0, std::round(double(logical_h) * scale)));
    ImGui::SetCurrentContext(ctx);
    ImGui::GetIO().DisplaySize = ImVec2(float(logical_w), float(logical_h));
    ImGui::GetIO().DisplayFramebufferScale = ImVec2(scale, scale);
  }

  void pinch(float x, float y, float factor) {
    ImGui::SetCurrentContext(ctx);
#if PMO_UI_V14_CHROME
    if (patchbay_v14) patchbay_v14->pinch(x, y, factor);
#else
    (void)x;
    (void)y;
    (void)factor;
#endif
    mark_dirty();
  }

  void command(MacCommand wanted) {
    ImGui::SetCurrentContext(ctx);
    const auto press = [this](ImGuiKey key, uint32_t more = 0u) {
      input.press_chord(ImGui::GetIO(), PUGL_MOD_SUPER | more, key);
    };
    switch (wanted) {
#if PMO_UI_V14_CHROME
      case MacCommand::New: chrome->run(ui::chrome::FileCommand::New); break;
      case MacCommand::Open: chrome->run(ui::chrome::FileCommand::Open); break;
      case MacCommand::Save: chrome->run(ui::chrome::FileCommand::Save); break;
      case MacCommand::SaveAs: chrome->run(ui::chrome::FileCommand::SaveAs); break;
#else
      case MacCommand::New: press(ImGuiKey_N); break;
      case MacCommand::Open: press(ImGuiKey_O); break;
      case MacCommand::Save: press(ImGuiKey_S); break;
      case MacCommand::SaveAs: press(ImGuiKey_S, PUGL_MOD_SHIFT); break;
#endif
      case MacCommand::Undo: press(ImGuiKey_Z); break;
      case MacCommand::Redo: press(ImGuiKey_Z, PUGL_MOD_SHIFT); break;
      case MacCommand::Cut: press(ImGuiKey_X); break;
      case MacCommand::Copy: press(ImGuiKey_C); break;
      case MacCommand::Paste: press(ImGuiKey_V); break;
      case MacCommand::Duplicate: press(ImGuiKey_D); break;
      case MacCommand::SelectAll: press(ImGuiKey_A); break;
    }
    mark_dirty();
  }

  void screen_changed() {
    if (!realized || mac == nullptr || float(puglGetScaleFactor(view)) == scale) return;
    sync_mac_surface();
    mac_view_refresh_surface(mac);
    mark_dirty();
  }
#endif

  void shutdown() {
    on_timer = nullptr;
    release_notes();
    if (ctx != nullptr) remember_size();
#if defined(__APPLE__)
    mac_view_stop(mac);
#endif
#if PMO_UI_V14_CHROME
    if (controlbay_view) controlbay_view->cancel_drag();
    if (patchbay_v14) {
      ImGui::SetCurrentContext(ctx);
      patchbay_v14->leave();
    }
    patchbay_v14.reset();
#endif
    patchbay.reset();
    controlbay.reset();
    modetable.reset();
    wavetable.reset();
    curve_edit.reset();
    sequencer.reset();
    segments.reset();
    expression.reset();
#if PMO_UI_V14_CHROME
    controlbay_view.reset();
    chrome.reset();
#endif
    laptop_keys.reset();
    if (ctx == nullptr) return;
    ImGui::SetCurrentContext(ctx);
    if (gl_ready && view != nullptr && realized) {
      if (puglEnterContext(view) == PUGL_SUCCESS) {
        ensure_gl_loader();
        ImGui_ImplOpenGL3_Shutdown();
        puglLeaveContext(view);
      }
      gl_ready = false;
    }
    ImGui::GetIO().UserData = nullptr;
    ImGui::DestroyContext(ctx);
    ctx = nullptr;
    g_imgui_contexts.fetch_sub(1, std::memory_order_relaxed);
    if (view != nullptr) {
#if defined(__APPLE__)
      mac_stop_notifications(puglGetNativeView(view));
#endif
      puglFreeView(view);
      view = nullptr;
    }
    if (world != nullptr) {
      puglFreeWorld(world);
      world = nullptr;
    }
#if defined(__APPLE__)
    mac_view_destroy(mac);
    mac = nullptr;
#endif
  }

  static PuglStatus event(PuglView* pv, const PuglEvent* event) {
    Impl* self = static_cast<Impl*>(puglGetHandle(pv));
    if (self != nullptr) self->handle(event);
    return PUGL_SUCCESS;
  }

  void handle(const PuglEvent* event) {
    if (ctx == nullptr) return;
    ImGui::SetCurrentContext(ctx);
    switch (event->type) {
      case PUGL_REALIZE: {
        ensure_gl_loader();
        if (ImGui_ImplOpenGL3_Init("#version 150")) {
          gl_ready = true;
          ensure_gl_loader();
        }
        mark_dirty();
        break;
      }
      case PUGL_CONFIGURE: {
        const double s = event->configure.scale > 0.0 ? event->configure.scale : double(scale);
        scale = float(s > 0.0 ? s : 1.0);
        const uint32_t w = uint32_t(std::max<int>(1, event->configure.width));
        const uint32_t h = uint32_t(std::max<int>(1, event->configure.height));
        fb_w = w;
        fb_h = h;
        logical_w = uint32_t(std::max(1.0, std::round(double(w) / double(scale))));
        logical_h = uint32_t(std::max(1.0, std::round(double(h) / double(scale))));
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(float(logical_w), float(logical_h));
        io.DisplayFramebufferScale = ImVec2(scale, scale);
        mark_dirty();
        break;
      }
      case PUGL_EXPOSE:
        if (!draw_gate) render();
        else if (!draw_gate([this] { render(); })) repeat_last_frame();
        break;
      case PUGL_UPDATE:
      case PUGL_BLANK:
      case PUGL_DAMAGE:
      case PUGL_FLUSH:
        break;
      case PUGL_CLOSE:
        release_notes();
#if PMO_UI_V14_CHROME
        if (controlbay_view) controlbay_view->cancel_drag();
        if (patchbay_v14) {
          ImGui::SetCurrentContext(ctx);
          patchbay_v14->leave();
        }
#endif
        visible = false;
        break;
      default:
        if (event->type == PUGL_BUTTON_PRESS && !puglHasFocus(view)) puglGrabFocus(view);
        {
#if defined(__APPLE__)
          const bool repeat = mac_key_repeats();
#else
          const bool repeat = false;
#endif
          if (!plays_notes(*event, repeat)) input.handle(*event, ImGui::GetIO(), scale, repeat);
        }
        mark_dirty();
        break;
    }
  }

  void paint(ImDrawData* data) {
    glViewport(0, 0, int(fb_w), int(fb_h));
    glClearColor(32.0f / 255.0f, 32.0f / 255.0f, 32.0f / 255.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    if (data != nullptr) ImGui_ImplOpenGL3_RenderDrawData(data);
  }

  void repeat_last_frame() {
    mark_dirty();
    if (!gl_ready) return;
    ensure_gl_loader();
    paint(ImGui::GetDrawData());
  }

  void render() {
    if (ctx == nullptr || !gl_ready) return;
    const auto start = std::chrono::steady_clock::now();
    ImGui::SetCurrentContext(ctx);
    ensure_gl_loader();
    tad_theme.apply_to_context(&tad_fonts);
    const double now = puglGetTime(world);
    ImGuiIO& io = ImGui::GetIO();
    io.DeltaTime = last_time > 0.0 ? float(std::clamp(now - last_time, 1.0 / 1000.0, 0.1)) : 1.0f / 60.0f;
    last_time = now;
    current = WidgetRegistry{};
    io.UserData = &current;
    io.DisplaySize = ImVec2(float(logical_w), float(logical_h));
    io.DisplayFramebufferScale = ImVec2(scale, scale);
    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();
    draw_scene();
    ImGui::Render();
    paint(ImGui::GetDrawData());
    const auto end = std::chrono::steady_clock::now();
    last_render_ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count());
    last = std::move(current);
    current = WidgetRegistry{};
    names = last.names();
    last_edit_revision = ed_.edit_revision();
    text_focus = io.WantTextInput;
    if (meter_feed != nullptr) shown_meter = meter_feed->read();
#if PMO_UI_V14_CHROME
    if (controllers != nullptr)
      for (int i = 0; i < 3; ++i)
        shown_controllers[size_t(i)] = controllers->position(static_cast<pmo::Controller>(i));
#endif
    dirty = false;
    ++frames;
  }

#if PMO_UI_V14_CHROME
  void draw_scene_v14() {
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    const ui::Rect viewport{0.0f, 0.0f, ds.x, ds.y};
    chrome->draw(tad_theme, tad_fonts, ds.x, ds.y,
                 [this, viewport](const Rect& stage) { patchbay_v14->draw(stage, viewport); });
    patchbay_v14->handle_shortcuts();
  }
#endif

  void draw_scene() {
#if PMO_UI_V14_CHROME
    draw_scene_v14();
#else
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    constexpr ImGuiWindowFlags kBarFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                                           ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav |
                                           ImGuiWindowFlags_NoFocusOnAppearing;
    if (meter_feed != nullptr)
      ui::draw_output_meter("meter", *meter_feed, ds.x - 286.0f, 0.0f, 88.0f, 28.0f);
    ImGui::SetNextWindowPos(ImVec2(ds.x - 190.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(190.0f, 28.0f));
    if (ImGui::Begin("##viewtabs", nullptr, kBarFlags)) {
      if (ImGui::Button("Patch Bay")) view_mode = 0;
      name_item("view/patchbay");
      ImGui::SameLine();
      if (ImGui::Button("Control Bay")) view_mode = 1;
      name_item("view/controlbay");
    }
    ImGui::End();
    const float bar_w = std::max(120.0f, ds.x - 474.0f);
    ImGui::SetNextWindowPos(ImVec2(180.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(bar_w, 28.0f));
    if (ImGui::Begin("##filebar", nullptr, kBarFlags)) {
      ImGui::SetNextItemWidth(std::max(40.0f, bar_w - 124.0f));
      if (ImGui::InputText("##filepath", file_path.data(), file_path.size(), ImGuiInputTextFlags_AutoSelectAll))
        mark_dirty();
      name_item("file/path");
      ImGui::SameLine();
      if (ImGui::Button("Open")) open_file();
      name_item("file/open");
      ImGui::SameLine();
      if (ImGui::Button("Save")) save_file();
      name_item("file/save");
    }
    ImGui::End();
    if (!ed_.message().empty()) {
      ImGui::SetNextWindowPos(ImVec2(180.0f, 30.0f));
      ImGui::SetNextWindowSize(ImVec2(bar_w, 48.0f));
      if (ImGui::Begin("##filemessage", nullptr, kBarFlags)) {
        ImGui::TextWrapped("%s", ed_.message().c_str());
        name_item("file/message");
      }
      ImGui::End();
    }
    if (view_mode == 0)
      patchbay->draw("patchbay");
    else
      controlbay->draw(0.0f, 30.0f, ds.x, ds.y - 30.0f);
    modetable->draw("Mode Table");
    wavetable->draw("Wavetable");
    curve_edit->draw("Curve Edit");
    sequencer->draw("Sequencer");
    segments->draw("Segments");
    expression->draw("Expression");
#endif
  }
};

PluginGui::PluginGui(ui::PatchEditor& editor, ui::MeterFeed* meter, LiveControllers* controllers, bool standalone,
                     ui::AudioMidiHost* audio_midi, LiveNotes* notes, std::shared_ptr<TapHub> taps)
    : impl_(std::make_unique<Impl>(editor, meter, controllers, standalone, audio_midi, notes, std::move(taps))) {}
PluginGui::~PluginGui() = default;

bool PluginGui::ok() const { return impl_ && impl_->ctx != nullptr && impl_->world != nullptr && impl_->view != nullptr; }

bool PluginGui::set_parent(const clap_window_t* window) {
  if (!ok() || window == nullptr || impl_->realized) return false;
  if (std::strcmp(window->api, CLAP_WINDOW_API_COCOA) != 0 &&
      std::strcmp(window->api, CLAP_WINDOW_API_WIN32) != 0 &&
      std::strcmp(window->api, CLAP_WINDOW_API_X11) != 0)
    return false;
#if defined(__APPLE__)
  if (std::strcmp(window->api, CLAP_WINDOW_API_COCOA) != 0) return false;
  const PuglNativeView parent = PuglNativeView(window->cocoa);
#elif defined(_WIN32)
  if (std::strcmp(window->api, CLAP_WINDOW_API_WIN32) != 0) return false;
  const PuglNativeView parent = PuglNativeView(window->win32);
#else
  if (std::strcmp(window->api, CLAP_WINDOW_API_X11) != 0) return false;
  const PuglNativeView parent = PuglNativeView(window->x11);
#endif
#if defined(__APPLE__)
  Impl* self = impl_.get();
  MacViewCallbacks callbacks;
  callbacks.tick = [self] {
    if (self->on_timer) self->on_timer();
  };
  callbacks.screen_changed = [self] { self->screen_changed(); };
  callbacks.before_leaving = [self] { self->remember_size(); };
  callbacks.edits_text = [self] { return self->text_focus; };
  callbacks.pinch = [self](float x, float y, float factor) { self->pinch(x, y, factor); };
  callbacks.command = [self](MacCommand wanted) { self->command(wanted); };
  self->mac = mac_view_create(parent, self->logical_w, self->logical_h, std::move(callbacks));
  if (self->mac == nullptr) return false;
  if (puglSetParent(self->view, mac_view_native(self->mac)) != PUGL_SUCCESS ||
      puglRealize(self->view) != PUGL_SUCCESS) {
    mac_view_destroy(self->mac);
    self->mac = nullptr;
    return false;
  }
  self->realized = true;
  mac_view_embed(self->mac, puglGetNativeView(self->view));
  self->sync_mac_surface();
  self->visible = true;
  self->mark_dirty();
  if (self->standalone) mac_view_own_window(self->mac, kMinimumWindow.width, kMinimumWindow.height);
  mac_view_start_timer(self->mac, kTimerSeconds);
#else
  if (puglSetParent(impl_->view, parent) != PUGL_SUCCESS) return false;
  double s = puglGetWorldScaleFactor(impl_->world, parent, PuglPoint{0, 0});
  if (!(s > 0.0)) s = 1.0;
  impl_->scale = float(s);
  const uint32_t pw = uint32_t(std::max(1.0, std::round(double(impl_->logical_w) * s)));
  const uint32_t ph = uint32_t(std::max(1.0, std::round(double(impl_->logical_h) * s)));
  puglSetSizeHint(impl_->view, PUGL_DEFAULT_SIZE, pw, ph);
  if (puglRealize(impl_->view) != PUGL_SUCCESS) return false;
  impl_->realized = true;
  impl_->fb_w = pw;
  impl_->fb_h = ph;
  ImGui::SetCurrentContext(impl_->ctx);
  ImGuiIO& io = ImGui::GetIO();
  io.DisplaySize = ImVec2(float(impl_->logical_w), float(impl_->logical_h));
  io.DisplayFramebufferScale = ImVec2(impl_->scale, impl_->scale);
#endif
  return true;
}

bool PluginGui::show() {
  if (!ok() || !impl_->realized) return false;
#if defined(__APPLE__)
  mac_view_set_hidden(impl_->mac, false);
#endif
  if (puglShow(impl_->view, PUGL_SHOW_RAISE) != PUGL_SUCCESS) return false;
  impl_->visible = true;
  impl_->mark_dirty();
  puglObscureView(impl_->view);
  return true;
}

bool PluginGui::hide() {
  if (!ok() || !impl_->realized) return false;
#if PMO_UI_V14_CHROME
  if (impl_->controlbay_view) impl_->controlbay_view->cancel_drag();
  if (impl_->patchbay_v14) {
    ImGui::SetCurrentContext(impl_->ctx);
    impl_->patchbay_v14->leave();
  }
#endif
  impl_->release_notes();
  impl_->remember_size();
  impl_->visible = false;
#if defined(__APPLE__)
  mac_view_set_hidden(impl_->mac, true);
#endif
  return puglHide(impl_->view) == PUGL_SUCCESS;
}

bool PluginGui::set_size(uint32_t width, uint32_t height) {
  if (!ok() || width == 0 || height == 0) return false;
#if defined(__APPLE__)
  if (impl_->mac != nullptr) {
    mac_view_set_size(impl_->mac, width, height);
    impl_->sync_mac_surface();
    impl_->mark_dirty();
    return true;
  }
#endif
  impl_->logical_w = width;
  impl_->logical_h = height;
  if (impl_->realized) {
    const uint32_t pw = uint32_t(std::max(1.0, std::round(double(width) * impl_->scale)));
    const uint32_t ph = uint32_t(std::max(1.0, std::round(double(height) * impl_->scale)));
    puglSetSizeHint(impl_->view, PUGL_CURRENT_SIZE, pw, ph);
    impl_->fb_w = pw;
    impl_->fb_h = ph;
  }
  ImGui::SetCurrentContext(impl_->ctx);
  ImGui::GetIO().DisplaySize = ImVec2(float(width), float(height));
  return true;
}

bool PluginGui::get_size(uint32_t* width, uint32_t* height) const {
  if (!ok() || width == nullptr || height == nullptr) return false;
  *width = impl_->logical_w;
  *height = impl_->logical_h;
  return true;
}

bool PluginGui::set_scale(double scale) {
  if (!ok() || !(scale > 0.0) || !std::isfinite(scale)) return false;
#if defined(__APPLE__)
  return false;
#else
  impl_->scale = float(scale);
  return true;
#endif
}

bool PluginGui::adjust_size(uint32_t* width, uint32_t* height) const {
  if (!ok() || width == nullptr || height == nullptr) return false;
  const WindowSize size = at_least_minimum({*width, *height});
  *width = size.width;
  *height = size.height;
  return true;
}

bool PluginGui::take_minimum_request(uint32_t* width, uint32_t* height) {
  if (!ok() || !impl_->visible || !impl_->size_settled()) return false;
  const WindowSize size = impl_->current_size();
  const WindowSize wanted = at_least_minimum(size);
  if (wanted == size) impl_->refused_size = {};
  if (wanted == size || size == impl_->refused_size) return false;
  impl_->refused_size = size;
  impl_->chosen_by_us = wanted;
  *width = wanted.width;
  *height = wanted.height;
  return true;
}

bool PluginGui::pointer_held() const {
  if (!ok()) return false;
  ImGui::SetCurrentContext(impl_->ctx);
  return ImGui::IsAnyMouseDown();
}

ui::FileState PluginGui::file_state() const {
#if PMO_UI_V14_CHROME
  if (ok() && impl_->chrome) return impl_->chrome->file_state();
#endif
  return {};
}

void PluginGui::restore_file_state([[maybe_unused]] const ui::FileState& state) {
#if PMO_UI_V14_CHROME
  if (!ok() || !impl_->chrome) return;
  impl_->chrome->restore_file_state(state);
  impl_->mark_dirty();
#endif
}

bool PluginGui::runs_own_timer() const {
#if defined(__APPLE__)
  return true;
#else
  return false;
#endif
}

void PluginGui::set_on_timer(std::function<void()> callback) {
  if (impl_) impl_->on_timer = std::move(callback);
}

void PluginGui::set_draw_gate(std::function<bool(const std::function<void()>& draw)> gate) {
  if (impl_) impl_->draw_gate = std::move(gate);
}

void PluginGui::tick() {
  if (!ok()) return;
#if defined(__APPLE__)
  impl_->screen_changed();
#endif
  puglUpdate(impl_->world, 0.0);
#if PMO_UI_V14_CHROME
  if (impl_->patchbay_v14) impl_->patchbay_v14->take_file_answers();
#endif
  if (!impl_->visible || impl_->view == nullptr) return;
  impl_->poll_focus();
  if (impl_->size_settled()) impl_->remember_size();
#if PMO_UI_V14_CHROME
  if (impl_->chrome) {
    const double now = puglGetTime(impl_->world);
    const float dt = impl_->last_chrome_time > 0.0
                         ? float(std::clamp(now - impl_->last_chrome_time, 0.0, 0.1))
                         : 0.0f;
    impl_->last_chrome_time = now;
    if (impl_->chrome->update(dt)) impl_->dirty = true;
  }
#endif
  bool meter_changed = false;
  if (impl_->meter_feed != nullptr) {
    const ui::MeterLevels now = impl_->meter_feed->read();
    meter_changed = now.peak[0] != impl_->shown_meter.peak[0] ||
                    now.peak[1] != impl_->shown_meter.peak[1] ||
                    now.rms[0] != impl_->shown_meter.rms[0] ||
                    now.rms[1] != impl_->shown_meter.rms[1];
  }
  bool controller_changed = false;
#if PMO_UI_V14_CHROME
  if (impl_->controllers != nullptr)
    for (int i = 0; i < 3; ++i)
      controller_changed = controller_changed ||
                           impl_->controllers->position(static_cast<pmo::Controller>(i)) !=
                               impl_->shown_controllers[size_t(i)];
#endif
#if PMO_UI_V14_CHROME
  if (impl_->patchbay_v14 && impl_->patchbay_v14->bay().take_graphics_pending()) impl_->dirty = true;
#endif
  const bool changed = impl_->dirty || impl_->settle_frames > 0 || impl_->text_focus || meter_changed ||
                       controller_changed || impl_->ed_.edit_revision() != impl_->last_edit_revision;
  if (!changed) return;
  impl_->dirty = false;
  if (impl_->settle_frames > 0) --impl_->settle_frames;
  ++impl_->redraw_requests;
  puglObscureView(impl_->view);
}

uint32_t PluginGui::widget_count() const { return ok() ? uint32_t(impl_->names.size()) : 0u; }

const char* PluginGui::widget_name(uint32_t index) const {
  if (!ok() || index >= impl_->names.size()) return nullptr;
  return impl_->names[index].c_str();
}

bool PluginGui::widget_rect(const char* name, float* x0, float* y0, float* x1, float* y1) const {
  if (!ok() || name == nullptr || !impl_->last.has(name)) return false;
  const Rect r = impl_->last.rect(name);
  if (x0) *x0 = r.x0;
  if (y0) *y0 = r.y0;
  if (x1) *x1 = r.x1;
  if (y1) *y1 = r.y1;
  return true;
}

void PluginGui::inject_mouse_pos(float x, float y) {
  if (!ok()) return;
  ImGui::SetCurrentContext(impl_->ctx);
  ImGui::GetIO().AddMousePosEvent(x, y);
  impl_->mark_dirty();
}

void PluginGui::inject_mouse_button(int button, bool down) {
  if (!ok()) return;
  ImGui::SetCurrentContext(impl_->ctx);
  ImGui::GetIO().AddMouseButtonEvent(button, down);
  impl_->mark_dirty();
}

void PluginGui::inject_mouse_wheel(float dx, float dy) {
  if (!ok()) return;
  ImGui::SetCurrentContext(impl_->ctx);
  ImGui::GetIO().AddMouseWheelEvent(dx, dy);
  impl_->mark_dirty();
}

void PluginGui::inject_key(int imgui_key, bool down) {
  if (!ok()) return;
  ImGui::SetCurrentContext(impl_->ctx);
  ImGui::GetIO().AddKeyEvent(ImGuiKey(imgui_key), down);
  impl_->mark_dirty();
}

void PluginGui::inject_text(const char* utf8) {
  if (!ok() || utf8 == nullptr) return;
  ImGui::SetCurrentContext(impl_->ctx);
  ImGui::GetIO().AddInputCharactersUTF8(utf8);
  impl_->mark_dirty();
}

uint64_t PluginGui::rendered_frames() const { return ok() ? impl_->frames : 0u; }

bool PluginGui::read_framebuffer(uint8_t* rgba, uint32_t capacity, uint32_t* width, uint32_t* height) {
  if (!ok() || rgba == nullptr || width == nullptr || height == nullptr || !impl_->realized || !impl_->gl_ready)
    return false;
  if (impl_->fb_w == 0 || impl_->fb_h == 0) return false;
  const size_t need = size_t(impl_->fb_w) * size_t(impl_->fb_h) * 4;
  if (capacity < need) return false;
  if (puglEnterContext(impl_->view) != PUGL_SUCCESS) return false;
  pmo::gui::ensure_gl_loader();
  std::vector<uint8_t> raw(need, 0);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadBuffer(GL_FRONT);
  glReadPixels(0, 0, int(impl_->fb_w), int(impl_->fb_h), GL_RGBA, GL_UNSIGNED_BYTE, raw.data());
  puglLeaveContext(impl_->view);
  for (uint32_t y = 0; y < impl_->fb_h; ++y) {
    const uint8_t* src = raw.data() + size_t(impl_->fb_h - 1 - y) * size_t(impl_->fb_w) * 4;
    std::memcpy(rgba + size_t(y) * size_t(impl_->fb_w) * 4, src, size_t(impl_->fb_w) * 4);
  }
  *width = impl_->fb_w;
  *height = impl_->fb_h;
  return true;
}

void PluginGui::display_size(float* width, float* height) const {
  if (!ok()) return;
  if (width) *width = float(impl_->logical_w);
  if (height) *height = float(impl_->logical_h);
}

float PluginGui::display_scale() const { return ok() ? impl_->scale : 1.0f; }

float PluginGui::framebuffer_scale() const {
  if (!ok()) return 1.0f;
  ImGui::SetCurrentContext(impl_->ctx);
  return ImGui::GetIO().DisplayFramebufferScale.x;
}

int PluginGui::swap_interval() const {
  if (!ok() || impl_->view == nullptr) return -1;
  return puglGetViewHint(impl_->view, PUGL_SWAP_INTERVAL);
}

const char* PluginGui::class_name() const {
  if (!ok() || impl_->world == nullptr) return nullptr;
  return puglGetWorldString(impl_->world, PUGL_CLASS_NAME);
}

bool PluginGui::param_value(uint32_t module, const char* param, double* value) const {
  if (!ok() || param == nullptr || value == nullptr) return false;
  const PatchModule* m = impl_->ed_.find_module(module);
  if (m == nullptr) return false;
  const auto at = m->params.find(param);
  if (at == m->params.end()) return false;
  *value = at->second;
  return true;
}

uint64_t PluginGui::last_render_ns() const { return ok() ? impl_->last_render_ns : 0u; }

uint64_t PluginGui::redraw_requests() const { return ok() ? impl_->redraw_requests : 0u; }

uint32_t live_imgui_contexts() { return g_imgui_contexts.load(std::memory_order_relaxed); }

}
