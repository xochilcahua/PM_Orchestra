// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <clap/clap.h>
#include <imgui.h>
#include <nlohmann/json.hpp>
#include <pmo/analyze/wav.h>
#include <pmo/gui/patchbay_canvas.h>
#include <pmo/gui/ui.h>
#include <pmo/param_map.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <pmo_window_probe.h>
#include <patchbay/patchbay.h>
#include <stb_image_write.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <new>
#include <string>
#include <thread>
#include <vector>

#include "window_host.h"

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(undefined_behavior_sanitizer)
#define PMO_SANITIZED_BUILD 1
#endif
#endif
#ifndef PMO_SANITIZED_BUILD
#define PMO_SANITIZED_BUILD 0
#endif

namespace {

std::atomic<long> g_audio_allocs{0};
thread_local bool g_audio_hook = false;

void* take_alloc(std::size_t n, std::size_t align) {
  if (g_audio_hook) g_audio_allocs.fetch_add(1, std::memory_order_relaxed);
  if (n == 0) n = 1;
  void* p = align <= alignof(std::max_align_t)
                ? std::malloc(n)
                : std::aligned_alloc(align, (n + align - 1) / align * align);
  if (!p) throw std::bad_alloc();
  return p;
}

}

void* operator new(std::size_t n) { return take_alloc(n, 1); }
void* operator new[](std::size_t n) { return take_alloc(n, 1); }
void* operator new(std::size_t n, std::align_val_t a) { return take_alloc(n, std::size_t(a)); }
void* operator new[](std::size_t n, std::align_val_t a) { return take_alloc(n, std::size_t(a)); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { std::free(p); }

extern "C" {
bool clap_init(const char* plugin_path);
void clap_deinit(void);
const void* clap_get_factory(const char* factory_id);
}

namespace {

constexpr const char* kEvidence = PMO_WINDOW_OUT_DIR;
constexpr const char* kFixtures = PMO_WINDOW_FIXTURES;
constexpr const char* kExpectedEdit = PMO_WINDOW_EXPECTED;
constexpr const char* kRenderExe = PMO_RENDER_EXE;
constexpr size_t kBlock = 16;

std::string slurp(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

void write_text(const std::string& path, const std::string& text) {
  std::ofstream f(path, std::ios::binary | std::ios::trunc);
  f << text;
}

std::string quoted(const std::string& s) { return "\"" + s + "\""; }

bool wavs_bit_identical(const std::string& a_path, const std::string& b_path, std::string& error) {
  pmo::analyze::Audio a, b;
  if (!pmo::analyze::read_wav(a_path, a, &error)) return false;
  if (!pmo::analyze::read_wav(b_path, b, &error)) return false;
  if (a.sample_rate != b.sample_rate || a.channels.size() != b.channels.size()) {
    error = "WAV format differs";
    return false;
  }
  for (size_t c = 0; c < a.channels.size(); ++c) {
    if (a.channels[c].size() != b.channels[c].size()) {
      error = "WAV frame count differs";
      return false;
    }
    for (size_t i = 0; i < a.channels[c].size(); ++i)
      if (std::memcmp(&a.channels[c][i], &b.channels[c][i], sizeof(float)) != 0) {
        error = "WAV sample differs";
        return false;
      }
  }
  return true;
}

void evidence_dir() { std::filesystem::create_directories(kEvidence); }

void note_log(const std::string& line) {
  evidence_dir();
  std::ofstream f(std::string(kEvidence) + "/plugin_window.log", std::ios::app);
  f << line << "\n";
}

void write_png(const std::string& path, const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h) {
  REQUIRE(stbi_write_png(path.c_str(), int(w), int(h), 4, rgba.data(), int(w * 4)) != 0);
}

struct EventList {
  std::vector<std::array<uint8_t, 128>> raw;
  template <class T>
  T* add(uint16_t type, uint32_t time) {
    raw.emplace_back();
    raw.back().fill(0);
    T* e = reinterpret_cast<T*>(raw.back().data());
    e->header.size = sizeof(T);
    e->header.time = time;
    e->header.space_id = CLAP_CORE_EVENT_SPACE_ID;
    e->header.type = type;
    return e;
  }
  void note_on(uint32_t time, int key, double velocity) {
    auto* e = add<clap_event_note>(CLAP_EVENT_NOTE_ON, time);
    e->note_id = -1;
    e->port_index = 0;
    e->channel = 0;
    e->key = int16_t(key);
    e->velocity = velocity;
  }
  void slot_value(uint32_t time, int slot, double value) {
    auto* e = add<clap_event_param_value>(CLAP_EVENT_PARAM_VALUE, time);
    e->param_id = 1 + uint32_t(slot);
    e->note_id = -1;
    e->port_index = -1;
    e->channel = -1;
    e->key = -1;
    e->value = value;
  }
  clap_input_events_t iface() {
    return {this,
            [](const clap_input_events_t* l) -> uint32_t {
              return uint32_t(static_cast<const EventList*>(l->ctx)->raw.size());
            },
            [](const clap_input_events_t* l, uint32_t i) -> const clap_event_header_t* {
              return reinterpret_cast<const clap_event_header_t*>(
                  static_cast<const EventList*>(l->ctx)->raw[i].data());
            }};
  }
};

bool out_push(const clap_output_events_t*, const clap_event_header_t*) { return true; }

struct Host {
  clap_host_t h{};
  clap_host_timer_support_t timer{};
  clap_host_gui_t gui{};
  uint32_t registered_period = 0;
  clap_id registered_id = 0;
  int registers = 0;
  int unregisters = 0;
  int restarts = 0;
  int callbacks = 0;
  int next_id = 1;
};

Host* host_of(const clap_host_t* h) { return static_cast<Host*>(h->host_data); }

const void* host_get_extension(const clap_host_t* h, const char* id) {
  Host* host = host_of(h);
  if (std::strcmp(id, CLAP_EXT_TIMER_SUPPORT) == 0) return &host->timer;
  if (std::strcmp(id, CLAP_EXT_GUI) == 0) return &host->gui;
  return nullptr;
}

bool host_register_timer(const clap_host_t* h, uint32_t period_ms, clap_id* id) {
  Host* host = host_of(h);
  host->registered_period = period_ms;
  host->registered_id = clap_id(host->next_id++);
  *id = host->registered_id;
  ++host->registers;
  return true;
}

bool host_unregister_timer(const clap_host_t* h, clap_id id) {
  Host* host = host_of(h);
  if (id != host->registered_id) return false;
  ++host->unregisters;
  return true;
}

void host_gui_resize_hints_changed(const clap_host_t*) {}
bool host_gui_request_resize(const clap_host_t*, uint32_t, uint32_t) { return true; }
bool host_gui_request_show(const clap_host_t*) { return true; }
bool host_gui_request_hide(const clap_host_t*) { return true; }
void host_gui_closed(const clap_host_t*, bool) {}
void host_restart(const clap_host_t* h) { ++host_of(h)->restarts; }
void host_callback(const clap_host_t* h) { ++host_of(h)->callbacks; }
void host_noop(const clap_host_t*) {}

const clap_plugin_entry_t* entry() {
  static const clap_plugin_entry_t e = {
      CLAP_VERSION_INIT,
      [](const char* p) -> bool { return clap_init(p); },
      [] { clap_deinit(); },
      [](const char* id) -> const void* { return clap_get_factory(id); }};
  return &e;
}

struct EntryScope {
  const clap_plugin_entry_t* e = entry();
  EntryScope() {
    REQUIRE(clap_version_is_compatible(e->clap_version));
    REQUIRE(e->init("pmo-window-test"));
  }
  ~EntryScope() { e->deinit(); }
  const clap_plugin_factory_t* factory() const {
    const auto* f = static_cast<const clap_plugin_factory_t*>(e->get_factory(CLAP_PLUGIN_FACTORY_ID));
    REQUIRE(f != nullptr);
    return f;
  }
};

struct StateIn {
  const std::string* text = nullptr;
  size_t pos = 0;
};
int64_t state_read(const clap_istream_t* s, void* buf, uint64_t size) {
  auto* in = static_cast<StateIn*>(s->ctx);
  const size_t left = in->text->size() - in->pos;
  if (left == 0 || size == 0) return 0;
  const size_t n = std::min<size_t>(left, size_t(size));
  std::memcpy(buf, in->text->data() + in->pos, n);
  in->pos += n;
  return int64_t(n);
}
struct StateOut {
  std::string bytes;
};
int64_t state_write(const clap_ostream_t* s, const void* buf, uint64_t size) {
  static_cast<StateOut*>(s->ctx)->bytes.append(static_cast<const char*>(buf), size_t(size));
  return int64_t(size);
}

struct Plugin {
  EntryScope entry;
  Host host;
  const clap_plugin_t* p = nullptr;
  bool active = false;

  Plugin() {
    host.timer.register_timer = host_register_timer;
    host.timer.unregister_timer = host_unregister_timer;
    host.gui.resize_hints_changed = host_gui_resize_hints_changed;
    host.gui.request_resize = host_gui_request_resize;
    host.gui.request_show = host_gui_request_show;
    host.gui.request_hide = host_gui_request_hide;
    host.gui.closed = host_gui_closed;
    host.h = {CLAP_VERSION_INIT, &host, "pmo-window-test", "PM Orchestra", "", "0",
              host_get_extension, host_restart, host_callback, host_noop};
    const auto* f = entry.factory();
    const auto* d = f->get_plugin_descriptor(f, 0);
    REQUIRE(d != nullptr);
    p = f->create_plugin(f, &host.h, d->id);
    REQUIRE(p != nullptr);
    REQUIRE(p->init(p));
  }
  ~Plugin() {
    if (p != nullptr) {
      if (active) {
        p->stop_processing(p);
        p->deactivate(p);
      }
      p->destroy(p);
    }
  }
  Plugin(const Plugin&) = delete;
  Plugin& operator=(const Plugin&) = delete;

  template <class T>
  const T* ext(const char* id) const {
    const auto* x = static_cast<const T*>(p->get_extension(p, id));
    REQUIRE_MESSAGE(x != nullptr, "missing extension ", id);
    return x;
  }
  const pmo_window_probe_t* probe() const { return ext<pmo_window_probe_t>(PMO_WINDOW_PROBE_EXT); }

  bool load_state(const std::string& text) {
    const auto* st = ext<clap_plugin_state_t>(CLAP_EXT_STATE);
    StateIn in{&text, 0};
    clap_istream_t is = {&in, state_read};
    return st->load(p, &is);
  }
  std::string save_state() {
    const auto* st = ext<clap_plugin_state_t>(CLAP_EXT_STATE);
    StateOut out;
    clap_ostream_t os = {&out, state_write};
    REQUIRE(st->save(p, &os));
    return out.bytes;
  }
  void activate(double rate = 48000.0, uint32_t max_frames = 64) {
    REQUIRE(p->activate(p, rate, 1, max_frames));
    REQUIRE(p->start_processing(p));
    active = true;
  }
  void deactivate() {
    if (!active) return;
    p->stop_processing(p);
    p->deactivate(p);
    active = false;
  }
  void fire_timer() {
    const auto* t = ext<clap_plugin_timer_support_t>(CLAP_EXT_TIMER_SUPPORT);
    REQUIRE(host.registered_id != 0);
    t->on_timer(p, host.registered_id);
  }
  void process(uint32_t frames, const EventList& events, float* l, float* r, uint64_t steady,
               float input = 0.0f) {
    std::vector<float> in_l(frames, input), in_r(frames, input);
    float* in_ch[2] = {in_l.data(), in_r.data()};
    float* out_ch[2] = {l, r};
    clap_audio_buffer_t ib{};
    ib.data32 = in_ch;
    ib.channel_count = 2;
    clap_audio_buffer_t ob{};
    ob.data32 = out_ch;
    ob.channel_count = 2;
    clap_input_events_t in_events = const_cast<EventList&>(events).iface();
    clap_output_events_t out_events = {nullptr, out_push};
    clap_process_t pr{};
    pr.steady_time = int64_t(steady);
    pr.frames_count = frames;
    pr.audio_inputs = &ib;
    pr.audio_inputs_count = 1;
    pr.audio_outputs = &ob;
    pr.audio_outputs_count = 1;
    pr.in_events = &in_events;
    pr.out_events = &out_events;
    REQUIRE(p->process(p, &pr) != CLAP_PROCESS_ERROR);
  }
};

struct RectF {
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  float w() const { return x1 - x0; }
  float h() const { return y1 - y0; }
  float cx() const { return 0.5f * (x0 + x1); }
  float cy() const { return 0.5f * (y0 + y1); }
};

bool rect_of(Plugin& plug, const char* name, RectF& r) {
  return plug.probe()->widget_rect(plug.p, name, &r.x0, &r.y0, &r.x1, &r.y1);
}

void ui_tick(Plugin& plug, void* view) {
  const uint64_t before = plug.probe()->redraw_requests(plug.p);
  plug.fire_timer();
  if (plug.probe()->redraw_requests(plug.p) != before) pmo_test_window_pump(view);
}

void ui_settle(Plugin& plug, void* view, int n = 3) {
  for (int i = 0; i < n; ++i) ui_tick(plug, view);
}

void inject_click(Plugin& plug, void* view, float x, float y, int button = 0) {
  plug.probe()->inject_mouse_pos(plug.p, x, y);
  ui_settle(plug, view, 2);
  plug.probe()->inject_mouse_button(plug.p, button, true);
  ui_tick(plug, view);
  plug.probe()->inject_mouse_button(plug.p, button, false);
  ui_settle(plug, view, 2);
}

struct AudioRun {
  std::vector<float> l, r;
  size_t blocks() const { return l.size() / kBlock; }
};

AudioRun render_plain(const std::string& state, size_t blocks, int note_block) {
  Plugin plug;
  REQUIRE_MESSAGE(plug.load_state(state), "state load failed");
  plug.activate(48000.0, 64);
  AudioRun out;
  out.l.assign(blocks * kBlock, 0.0f);
  out.r.assign(blocks * kBlock, 0.0f);
  for (size_t b = 0; b < blocks; ++b) {
    EventList ev;
    if (int(b) == note_block) ev.note_on(0, 60, 0.8);
    plug.process(uint32_t(kBlock), ev, out.l.data() + b * kBlock, out.r.data() + b * kBlock,
                 uint64_t(b * kBlock));
  }
  plug.deactivate();
  return out;
}

AudioRun render_plain_slot(const std::string& state, size_t blocks, int slot_block, int slot,
                           double value) {
  Plugin plug;
  REQUIRE_MESSAGE(plug.load_state(state), "state load failed");
  plug.activate(48000.0, 64);
  AudioRun out;
  out.l.assign(blocks * kBlock, 0.0f);
  out.r.assign(blocks * kBlock, 0.0f);
  for (size_t b = 0; b < blocks; ++b) {
    EventList ev;
    if (int(b) == slot_block) ev.slot_value(0, slot, value);
    plug.process(uint32_t(kBlock), ev, out.l.data() + b * kBlock, out.r.data() + b * kBlock,
                 uint64_t(b * kBlock));
  }
  plug.deactivate();
  return out;
}

double peak_in_blocks(const AudioRun& run, size_t from_block, size_t to_block) {
  double peak = 0.0;
  const size_t end = std::min(run.l.size(), to_block * kBlock);
  for (size_t i = from_block * kBlock; i < end; ++i) {
    peak = std::max(peak, std::abs(double(run.l[i])));
    peak = std::max(peak, std::abs(double(run.r[i])));
  }
  return peak;
}

bool blocks_equal(const AudioRun& a, const AudioRun& b, size_t block_a, size_t block_b) {
  for (int i = 0; i < int(kBlock); ++i) {
    const size_t ia = block_a * kBlock + size_t(i);
    const size_t ib = block_b * kBlock + size_t(i);
    if (std::memcmp(&a.l[ia], &b.l[ib], sizeof(float)) != 0) return false;
    if (std::memcmp(&a.r[ia], &b.r[ib], sizeof(float)) != 0) return false;
  }
  return true;
}

size_t first_diff_block(const AudioRun& a, const AudioRun& b) {
  const size_t n = std::min(a.blocks(), b.blocks());
  for (size_t i = 0; i < n; ++i)
    if (!blocks_equal(a, b, i, i)) return i;
  return n;
}

bool any_equal_before(const AudioRun& a, const AudioRun& b, size_t before) {
  for (size_t i = 0; i < before && i < a.blocks() && i < b.blocks(); ++i)
    if (!blocks_equal(a, b, i, i)) return false;
  return true;
}

double max_abs_diff(const AudioRun& a, const AudioRun& b, size_t from_block) {
  double d = 0.0;
  for (size_t i = from_block * kBlock; i < std::min(a.l.size(), b.l.size()); ++i) {
    d = std::max(d, std::abs(double(a.l[i]) - double(b.l[i])));
    d = std::max(d, std::abs(double(a.r[i]) - double(b.r[i])));
  }
  return d;
}

void write_wav(const std::string& path, const AudioRun& run) {
  pmo::analyze::Audio a;
  a.sample_rate = 48000.0;
  a.channels = {run.l, run.r};
  std::string err;
  REQUIRE_MESSAGE(pmo::analyze::write_wav(path, a, pmo::analyze::WavFormat::Float32, &err), err);
}

struct GuiHost {
  Plugin plug;
  void* view = nullptr;
  const clap_plugin_gui_t* gui = nullptr;

  explicit GuiHost(uint32_t w = 900, uint32_t h = 600) {
    view = pmo_test_window_create(w, h);
    gui = plug.ext<clap_plugin_gui_t>(CLAP_EXT_GUI);
    REQUIRE(gui->create(plug.p, CLAP_WINDOW_API_COCOA, false));
    REQUIRE(gui->set_size(plug.p, w, h));
    clap_window_t win{};
    win.api = CLAP_WINDOW_API_COCOA;
    win.cocoa = view;
    REQUIRE(gui->set_parent(plug.p, &win));
    REQUIRE(gui->show(plug.p));
  }
  ~GuiHost() {
    if (view != nullptr) {
      if (gui != nullptr) gui->destroy(plug.p);
      pmo_test_window_destroy(view);
    }
  }
  GuiHost(const GuiHost&) = delete;
  GuiHost& operator=(const GuiHost&) = delete;
};

bool box_has_ink(const RectF& box, const std::vector<uint8_t>& rgba, uint32_t w,
                 uint32_t h, float logical_w, float logical_h) {
  const float sx = float(w) / logical_w;
  const float sy = float(h) / logical_h;
  const int x0 = std::max(0, int(std::floor(box.x0 * sx)));
  const int y0 = std::max(0, int(std::floor(box.y0 * sy)));
  const int x1 = std::min(int(w), int(std::ceil(box.x1 * sx)));
  const int y1 = std::min(int(h), int(std::ceil(box.y1 * sy)));
  const uint8_t* bg = &rgba[(size_t(1) * w + 1) * 4];
  int ink = 0;
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x) {
      const uint8_t* p = &rgba[(size_t(y) * w + size_t(x)) * 4];
      if (std::abs(int(p[0]) - int(bg[0])) > 8 || std::abs(int(p[1]) - int(bg[1])) > 8 ||
          std::abs(int(p[2]) - int(bg[2])) > 8)
        ++ink;
    }
  return ink >= 40;
}

int box_ink_difference(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, const RectF& box,
                       uint32_t w, uint32_t h, float lw, float lh) {
  if (w == 0 || h == 0 || lw <= 0 || lh <= 0) return 0;
  const float sx = float(w) / lw, sy = float(h) / lh;
  const int x0 = std::max(0, int(std::floor(box.x0 * sx)));
  const int y0 = std::max(0, int(std::floor(box.y0 * sy)));
  const int x1 = std::min(int(w), int(std::ceil(box.x1 * sx)));
  const int y1 = std::min(int(h), int(std::ceil(box.y1 * sy)));
  int changed = 0;
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x) {
      const size_t at = (size_t(y) * w + size_t(x)) * 4;
      if (a[at] != b[at] || a[at + 1] != b[at + 1] || a[at + 2] != b[at + 2]) ++changed;
    }
  return changed;
}

bool read_frame(Plugin& plug, std::vector<uint8_t>& pixels, uint32_t& w, uint32_t& h) {
  const auto* probe = plug.probe();
  uint32_t cw = 0, ch = 0;
  uint32_t cap = 32u * 1024u * 1024u;
  pixels.assign(cap, 0);
  if (!probe->read_framebuffer(plug.p, pixels.data(), cap, &cw, &ch)) return false;
  w = cw;
  h = ch;
  pixels.resize(size_t(w) * size_t(h) * 4);
  return true;
}

void pump_until_widget(Plugin& plug, void* view, const char* name, int max_ticks = 30) {
  RectF r;
  for (int i = 0; i < max_ticks; ++i) {
    if (rect_of(plug, name, r)) return;
    ui_tick(plug, view);
  }
}

}

TEST_CASE("plugin_window: GL read-back screenshot shows named Patch Bay boxes") {
  evidence_dir();
  const std::string fixture = slurp(std::string(kFixtures) + "/window.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  REQUIRE(host.plug.load_state(fixture));
  REQUIRE(host.plug.host.registered_period == 16);
  for (int i = 0; i < 63; ++i) {
    host.plug.fire_timer();
    pmo_test_window_pump(host.view);
    std::this_thread::sleep_for(std::chrono::milliseconds(16));
  }
  const auto* probe = host.plug.probe();
  CHECK(probe->rendered_frames(host.plug.p) > 0);
  std::vector<uint8_t> pixels;
  uint32_t w = 0, h = 0;
  REQUIRE(read_frame(host.plug, pixels, w, h));
  REQUIRE(w > 0);
  REQUIRE(h > 0);
  write_png(std::string(kEvidence) + "/window.png", pixels, w, h);
  float lw = 0, lh = 0;
  probe->display_size(host.plug.p, &lw, &lh);
  REQUIRE(lw > 0);
  REQUIRE(lh > 0);
  const char* titles[] = {"Note In#1", "Strike#2", "String#3", "Voice Mix#4", "Audio Out#5"};
  for (const char* title : titles) {
    const std::string name = pmo::gui::PatchbayCanvas::box_name(title);
    RectF r;
    REQUIRE_MESSAGE(rect_of(host.plug, name.c_str(), r), name);
    CHECK_MESSAGE(box_has_ink(r, pixels, w, h, lw, lh), name);
  }

  pmo::gui::UiConfig cfg;
  cfg.width = 900;
  cfg.height = 600;
  pmo::gui::Ui ui(cfg);
  pmo::ui::PatchEditor ed(pmo::Registry::global());
  pmo::ui::Patchbay pb(ed);
  ui.set_scene([&] { pb.draw("patchbay"); });
  REQUIRE(ed.load(fixture).ok);
  ui.settle();
  REQUIRE(ui.write_png(std::string(kEvidence) + "/window-offscreen.png"));
  note_log("window: frames=" + std::to_string(probe->rendered_frames(host.plug.p)) +
           " size=" + std::to_string(w) + "x" + std::to_string(h));
}

TEST_CASE("plugin_window: Patch Bay screenshot shows a musical Patch without overlaps") {
  evidence_dir();
  const std::string fixture = slurp(std::string(kFixtures) + "/patch-bay.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host(1280, 800);
  REQUIRE(host.plug.load_state(fixture));
  for (int i = 0; i < 16; ++i) {
    host.plug.fire_timer();
    pmo_test_window_pump(host.view);
    std::this_thread::sleep_for(std::chrono::milliseconds(16));
  }
  const auto* probe = host.plug.probe();
  CHECK(probe->rendered_frames(host.plug.p) > 0);
  std::vector<uint8_t> pixels;
  uint32_t w = 0, h = 0;
  REQUIRE(read_frame(host.plug, pixels, w, h));
  REQUIRE(w > 0);
  REQUIRE(h > 0);
  write_png(std::string(kEvidence) + "/patch-bay.png", pixels, w, h);
  float lw = 0, lh = 0;
  probe->display_size(host.plug.p, &lw, &lh);
  REQUIRE(lw > 0);
  REQUIRE(lh > 0);
  const char* titles[] = {"Note In#1", "Analog Osc#2", "Filter#3", "Envelope#4", "VCA#5",
                          "Chorus#6", "Reverb#7", "Voice Mix#8", "Audio Out#9"};
  std::array<RectF, 9> boxes{};
  for (size_t i = 0; i < boxes.size(); ++i) {
    const std::string name = pmo::gui::PatchbayCanvas::box_name(titles[i]);
    REQUIRE_MESSAGE(rect_of(host.plug, name.c_str(), boxes[i]), name);
    CHECK_MESSAGE(box_has_ink(boxes[i], pixels, w, h, lw, lh), name);
    CHECK(boxes[i].x0 >= 0.0f);
    CHECK(boxes[i].y0 >= 0.0f);
    CHECK(boxes[i].x1 <= lw);
    CHECK(boxes[i].y1 <= lh);
  }
  for (size_t a = 0; a < boxes.size(); ++a)
    for (size_t b = a + 1; b < boxes.size(); ++b) {
      const bool apart = boxes[a].x1 <= boxes[b].x0 || boxes[b].x1 <= boxes[a].x0 ||
                         boxes[a].y1 <= boxes[b].y0 || boxes[b].y1 <= boxes[a].y0;
      CHECK_MESSAGE(apart, titles[a] << " overlaps " << titles[b]);
    }
  note_log("patch-bay: frames=" + std::to_string(probe->rendered_frames(host.plug.p)) +
           " size=" + std::to_string(w) + "x" + std::to_string(h));
}

TEST_CASE("plugin_window: an injected edit is heard in the render and the saved state matches") {
  evidence_dir();
  const std::string fixture = slurp(std::string(kFixtures) + "/window.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  plug.activate(48000.0, 16);

  constexpr uint64_t kBlocksPerTick = 48;
  std::vector<float> out_l, out_r;
  uint64_t blocks_done = 0;
  int note_block = -1;
  auto process_blocks = [&](uint64_t count) {
    for (uint64_t k = 0; k < count; ++k) {
      out_l.resize(size_t(blocks_done + 1) * kBlock, 0.0f);
      out_r.resize(size_t(blocks_done + 1) * kBlock, 0.0f);
      EventList ev;
      if (int(blocks_done) == note_block) ev.note_on(0, 60, 0.8);
      plug.process(uint32_t(kBlock), ev, out_l.data() + blocks_done * kBlock,
                   out_r.data() + blocks_done * kBlock, blocks_done * kBlock);
      ++blocks_done;
    }
  };
  auto advance_ui_then_audio = [&]() {
    ui_tick(plug, host.view);
    process_blocks(kBlocksPerTick);
  };

  ui_settle(plug, host.view, 4);
  process_blocks(kBlocksPerTick);
  const auto* probe = plug.probe();
  const uint64_t rev0 = probe->structure_revision(plug.p);
  RectF from, to;
  REQUIRE(rect_of(plug, "outlet/Strike#2/Out", from));
  REQUIRE(rect_of(plug, "inlet/String#3/In", to));
  probe->inject_mouse_pos(plug.p, from.cx(), from.cy());
  advance_ui_then_audio();
  advance_ui_then_audio();
  probe->inject_mouse_button(plug.p, 0, true);
  advance_ui_then_audio();
  for (int i = 1; i <= 10; ++i) {
    const float t = float(i) / 10.0f;
    probe->inject_mouse_pos(plug.p, from.cx() + (to.cx() - from.cx()) * t,
                            from.cy() + (to.cy() - from.cy()) * t);
    advance_ui_then_audio();
  }
  note_block = int(blocks_done);
  process_blocks(1);
  probe->inject_mouse_button(plug.p, 0, false);
  int edit_block = -1;
  for (int i = 0; i < 20 && edit_block < 0; ++i) {
    ui_tick(plug, host.view);
    if (probe->structure_revision(plug.p) != rev0 && edit_block < 0) {
      edit_block = int(blocks_done);
    }
    process_blocks(kBlocksPerTick);
  }
  REQUIRE(edit_block >= 0);
  CHECK(note_block < edit_block);

  for (int i = 0; i < 4; ++i) advance_ui_then_audio();
  const uint64_t rev1 = probe->edit_revision(plug.p);
  RectF row;
  REQUIRE(rect_of(plug, "param/String#3/gain", row));
  probe->inject_key(plug.p, int(ImGuiMod_Ctrl), true);
  probe->inject_mouse_pos(plug.p, row.cx(), row.cy());
  advance_ui_then_audio();
  probe->inject_mouse_button(plug.p, 0, true);
  advance_ui_then_audio();
  probe->inject_mouse_button(plug.p, 0, false);
  advance_ui_then_audio();
  probe->inject_key(plug.p, int(ImGuiMod_Ctrl), false);
  for (int i = 0; i < 4; ++i) advance_ui_then_audio();
  probe->inject_text(plug.p, "0.25");
  advance_ui_then_audio();
  probe->inject_key(plug.p, int(ImGuiKey_Enter), true);
  advance_ui_then_audio();
  probe->inject_key(plug.p, int(ImGuiKey_Enter), false);
  double gain = 0.0;
  for (int i = 0; i < 40; ++i) {
    advance_ui_then_audio();
    if (probe->edit_revision(plug.p) != rev1 && probe->param_value(plug.p, 3, "gain", &gain)) break;
  }
  REQUIRE(probe->param_value(plug.p, 3, "gain", &gain));
  CHECK(gain == doctest::Approx(0.25).epsilon(1e-6));
  for (int i = 0; i < 8; ++i) advance_ui_then_audio();

  AudioRun edited;
  edited.l = out_l;
  edited.r = out_r;
  const size_t total_blocks = edited.blocks();
  AudioRun baseline = render_plain(fixture, total_blocks, note_block);

  REQUIRE(any_equal_before(edited, baseline, size_t(edit_block)));
  CHECK(peak_in_blocks(edited, 0, size_t(edit_block)) > 0.01);
  const double pre_peak = peak_in_blocks(baseline, 0, size_t(edit_block));
  CHECK(pre_peak > 0.01);
  const size_t d = first_diff_block(edited, baseline);
  CHECK(d >= size_t(edit_block));
  CHECK(d <= size_t(edit_block) + 2);
  const std::string saved = plug.save_state();
  const std::string expected = slurp(kExpectedEdit);
  CHECK(saved == expected);
  write_wav(std::string(kEvidence) + "/edit_baseline.wav", baseline);
  write_wav(std::string(kEvidence) + "/edit_edited.wav", edited);
  note_log("edit: note_block=" + std::to_string(note_block) + " edit_block=" +
           std::to_string(edit_block) + " first_diff=" + std::to_string(d) + " pre_peak=" +
           std::to_string(pre_peak) + " blocks=" + std::to_string(total_blocks) + " gain=" +
           std::to_string(gain));
}

TEST_CASE("plugin_window: Control Bay slider edits the running Engine") {
  const std::string fixture = slurp(std::string(kFixtures) + "/controlbay.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  plug.activate(48000.0, 16);
  const auto* probe = plug.probe();
  std::vector<float> out_l, out_r;
  uint64_t blocks_done = 0;
  auto process_blocks = [&](uint64_t count) {
    for (uint64_t k = 0; k < count; ++k) {
      out_l.resize(size_t(blocks_done + 1) * kBlock, 0.0f);
      out_r.resize(size_t(blocks_done + 1) * kBlock, 0.0f);
      EventList ev;
      plug.process(uint32_t(kBlock), ev, out_l.data() + blocks_done * kBlock,
                   out_r.data() + blocks_done * kBlock, blocks_done * kBlock);
      ++blocks_done;
    }
  };
  auto tick = [&]() {
    ui_tick(plug, host.view);
    process_blocks(1);
  };
  for (int i = 0; i < 4; ++i) tick();
  RectF row;
  REQUIRE(rect_of(plug, "param/VCA#2/gain", row));
  probe->inject_mouse_pos(plug.p, row.cx(), row.cy());
  tick();
  tick();
  probe->inject_mouse_button(plug.p, 1, true);
  tick();
  probe->inject_mouse_button(plug.p, 1, false);
  for (int i = 0; i < 4; ++i) tick();
  RectF expose_rect;
  bool have_expose = false;
  for (int i = 0; i < 10; ++i) {
    if (rect_of(plug, "menu/expose", expose_rect)) {
      have_expose = true;
      break;
    }
    tick();
  }
  REQUIRE(have_expose);
  probe->inject_mouse_pos(plug.p, expose_rect.cx(), expose_rect.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  probe->inject_mouse_button(plug.p, 0, false);
  for (int i = 0; i < 4; ++i) tick();
  RectF tab;
  REQUIRE(rect_of(plug, "view/controlbay", tab));
  probe->inject_mouse_pos(plug.p, tab.cx(), tab.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  probe->inject_mouse_button(plug.p, 0, false);
  for (int i = 0; i < 4; ++i) tick();
  RectF slider;
  REQUIRE(rect_of(plug, "controlbay/slider/0", slider));
  double before = 0.0;
  REQUIRE(probe->param_value(plug.p, 2, "gain", &before));
  const float x = slider.x0 + 0.85f * slider.w();
  probe->inject_mouse_pos(plug.p, x, slider.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  probe->inject_mouse_button(plug.p, 0, false);
  int edit_block = -1;
  double after = before;
  for (int i = 0; i < 12; ++i) {
    tick();
    if (probe->param_value(plug.p, 2, "gain", &after) && std::abs(after - before) > 1e-6 &&
        edit_block < 0)
      edit_block = int(blocks_done) - 1;
  }
  REQUIRE(edit_block >= 0);
  REQUIRE(std::abs(after - before) > 1e-6);
  for (int i = 0; i < 6; ++i) tick();
  AudioRun edited;
  edited.l = out_l;
  edited.r = out_r;
  const AudioRun baseline = render_plain(fixture, edited.blocks(), -1);
  const double diff = max_abs_diff(edited, baseline, size_t(std::max(0, edit_block)));
  CHECK(diff > 1e-4);
  const auto doc = nlohmann::json::parse(plug.save_state());
  bool exposed = false;
  for (const auto& e : doc.at("exposed"))
    if (e.at("module") == 2 && e.at("param") == "gain" && e.at("slot") == 0) exposed = true;
  CHECK(exposed);
  note_log("controlbay: gain " + std::to_string(before) + " -> " + std::to_string(after) +
           " edit_block=" + std::to_string(edit_block) + " diff=" + std::to_string(diff));
}

TEST_CASE("plugin_window: live Parameter edit matches the exact Engine Slot render") {
  const std::string fixture = slurp(std::string(kFixtures) + "/alloc.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  plug.activate(48000.0, 64);
  const auto* probe = plug.probe();
  std::vector<float> out_l, out_r;
  uint64_t blocks_done = 0;
  auto process_blocks = [&](uint64_t count) {
    for (uint64_t k = 0; k < count; ++k) {
      out_l.resize(size_t(blocks_done + 1) * kBlock, 0.0f);
      out_r.resize(size_t(blocks_done + 1) * kBlock, 0.0f);
      EventList ev;
      plug.process(uint32_t(kBlock), ev, out_l.data() + blocks_done * kBlock,
                   out_r.data() + blocks_done * kBlock, blocks_done * kBlock);
      ++blocks_done;
    }
  };
  auto tick = [&]() {
    ui_tick(plug, host.view);
    process_blocks(1);
  };
  for (int i = 0; i < 4; ++i) tick();
  RectF tab;
  REQUIRE(rect_of(plug, "view/controlbay", tab));
  probe->inject_mouse_pos(plug.p, tab.cx(), tab.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  probe->inject_mouse_button(plug.p, 0, false);
  RectF slider;
  bool have_slider = false;
  for (int i = 0; i < 12; ++i) {
    if (rect_of(plug, "controlbay/slider/0", slider)) {
      have_slider = true;
      break;
    }
    tick();
  }
  REQUIRE(have_slider);
  double before = 0.0;
  REQUIRE(probe->param_value(plug.p, 2, "gain", &before));
  CHECK(before == doctest::Approx(0.25).epsilon(1e-12));
  const uint64_t rev0 = probe->edit_revision(plug.p);
  probe->inject_key(plug.p, int(ImGuiMod_Ctrl), true);
  tick();
  probe->inject_mouse_pos(plug.p, slider.cx(), slider.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  probe->inject_mouse_button(plug.p, 0, false);
  tick();
  probe->inject_key(plug.p, int(ImGuiMod_Ctrl), false);
  for (int i = 0; i < 4; ++i) tick();
  probe->inject_text(plug.p, "0.75");
  tick();
  probe->inject_key(plug.p, int(ImGuiKey_Enter), true);
  ui_tick(plug, host.view);
  double gain = before;
  int edit_block = -1;
  if (probe->edit_revision(plug.p) != rev0 && probe->param_value(plug.p, 2, "gain", &gain) &&
      gain != before)
    edit_block = int(blocks_done);
  process_blocks(1);
  probe->inject_key(plug.p, int(ImGuiKey_Enter), false);
  for (int i = 0; i < 30 && edit_block < 0; ++i) {
    ui_tick(plug, host.view);
    if (probe->edit_revision(plug.p) != rev0 && probe->param_value(plug.p, 2, "gain", &gain) &&
        gain != before)
      edit_block = int(blocks_done);
    process_blocks(1);
  }
  REQUIRE(edit_block >= 0);
  CHECK(gain == doctest::Approx(0.5).epsilon(1e-12));
  for (int i = 0; i < 20; ++i) tick();
  AudioRun edited;
  edited.l = out_l;
  edited.r = out_r;
  const size_t total_blocks = edited.blocks();
  const AudioRun reference = render_plain_slot(fixture, total_blocks, edit_block, 0, 0.75);
  REQUIRE(any_equal_before(edited, reference, size_t(edit_block)));
  CHECK(peak_in_blocks(reference, 0, size_t(edit_block)) > 0.01);
  CHECK(first_diff_block(edited, reference) == edited.blocks());
  const AudioRun unchanged = render_plain_slot(fixture, total_blocks, -1, 0, 0.75);
  CHECK(max_abs_diff(edited, unchanged, size_t(edit_block)) > 1e-3);
  note_log("liveparam: edit_block=" + std::to_string(edit_block) + " gain=" +
           std::to_string(gain) + " blocks=" + std::to_string(total_blocks));
}

TEST_CASE("plugin_window: Mode Table edit changes Modal with no step above -40 dB") {
  evidence_dir();
  const std::string fixture = slurp(std::string(kFixtures) + "/modal_table.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  plug.activate(48000.0, 16);
  const auto* probe = plug.probe();
  std::vector<float> out_l, out_r;
  uint64_t blocks_done = 0;
  auto process_blocks = [&](uint64_t count) {
    for (uint64_t k = 0; k < count; ++k) {
      out_l.resize(size_t(blocks_done + 1) * kBlock, 0.0f);
      out_r.resize(size_t(blocks_done + 1) * kBlock, 0.0f);
      EventList ev;
      plug.process(uint32_t(kBlock), ev, out_l.data() + blocks_done * kBlock,
                   out_r.data() + blocks_done * kBlock, blocks_done * kBlock);
      ++blocks_done;
    }
  };
  auto tick = [&]() {
    ui_tick(plug, host.view);
    process_blocks(1);
  };
  for (int i = 0; i < 6; ++i) tick();
  RectF open;
  REQUIRE(rect_of(plug, "data/open/Modal#2", open));
  probe->inject_mouse_pos(plug.p, open.cx(), open.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  probe->inject_mouse_button(plug.p, 0, false);
  RectF field;
  bool have_field = false;
  for (int i = 0; i < 20; ++i) {
    if (rect_of(plug, "modetable/ratio/0", field)) {
      have_field = true;
      break;
    }
    tick();
  }
  REQUIRE(have_field);
  const uint64_t rev0 = probe->edit_revision(plug.p);
  probe->inject_mouse_pos(plug.p, field.cx(), field.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  probe->inject_mouse_button(plug.p, 0, false);
  for (int i = 0; i < 4; ++i) tick();
  probe->inject_text(plug.p, "1.5");
  tick();
  probe->inject_key(plug.p, int(ImGuiKey_Enter), true);
  int edit_block = -1;
  ui_tick(plug, host.view);
  if (probe->edit_revision(plug.p) != rev0) edit_block = int(blocks_done);
  process_blocks(1);
  probe->inject_key(plug.p, int(ImGuiKey_Enter), false);
  for (int i = 0; i < 20 && edit_block < 0; ++i) {
    ui_tick(plug, host.view);
    if (probe->edit_revision(plug.p) != rev0) edit_block = int(blocks_done);
    process_blocks(1);
  }
  REQUIRE(edit_block >= 0);
  process_blocks(240);
  AudioRun edited;
  edited.l = out_l;
  edited.r = out_r;
  const AudioRun baseline = render_plain(fixture, edited.blocks(), -1);
  REQUIRE(any_equal_before(edited, baseline, size_t(edit_block)));
  const size_t d = first_diff_block(edited, baseline);
  CHECK(d >= size_t(edit_block));
  CHECK(d <= size_t(edit_block) + 2);
  const size_t start = size_t(std::max(0, edit_block - 4)) * kBlock;
  double peak = 0.0;
  for (size_t i = start; i < edited.l.size(); ++i) {
    peak = std::max(peak, std::abs(double(edited.l[i])));
    peak = std::max(peak, std::abs(double(edited.r[i])));
  }
  double max_step = 0.0;
  for (size_t i = std::max<size_t>(start, 1); i < edited.l.size(); ++i) {
    max_step = std::max(max_step, std::abs(double(edited.l[i]) - double(edited.l[i - 1])));
    max_step = std::max(max_step, std::abs(double(edited.r[i]) - double(edited.r[i - 1])));
  }
  REQUIRE(peak > 1e-4);
  const double db = 20.0 * std::log10(max_step / peak);
  CHECK(db <= -40.0);
  note_log("modetable: edit_block=" + std::to_string(edit_block) + " first_diff=" +
           std::to_string(d) + " peak=" + std::to_string(peak) + " max_step=" +
           std::to_string(max_step) + " step_db=" + std::to_string(db));
}

TEST_CASE("plugin_window: Mode Table edit preserves the table_a and table_b wrapper") {
  const std::string fixture = slurp(std::string(kFixtures) + "/modal_table_b.json");
  REQUIRE_FALSE(fixture.empty());
  const auto before_doc = nlohmann::json::parse(fixture);
  const auto table_b_before = before_doc.at("modules").at(1).at("data").at("table_b");
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  const auto* probe = plug.probe();
  ui_settle(plug, host.view, 6);
  pump_until_widget(plug, host.view, "data/open/Modal#2");
  RectF open;
  REQUIRE(rect_of(plug, "data/open/Modal#2", open));
  probe->inject_mouse_pos(plug.p, open.cx(), open.cy());
  ui_tick(plug, host.view);
  probe->inject_mouse_button(plug.p, 0, true);
  ui_tick(plug, host.view);
  probe->inject_mouse_button(plug.p, 0, false);
  RectF field;
  bool have_field = false;
  for (int i = 0; i < 20; ++i) {
    if (rect_of(plug, "modetable/ratio/0", field)) {
      have_field = true;
      break;
    }
    ui_tick(plug, host.view);
  }
  REQUIRE(have_field);
  const uint64_t rev0 = probe->edit_revision(plug.p);
  probe->inject_mouse_pos(plug.p, field.cx(), field.cy());
  ui_tick(plug, host.view);
  probe->inject_mouse_button(plug.p, 0, true);
  ui_tick(plug, host.view);
  probe->inject_mouse_button(plug.p, 0, false);
  for (int i = 0; i < 4; ++i) ui_tick(plug, host.view);
  probe->inject_text(plug.p, "1.5");
  ui_tick(plug, host.view);
  probe->inject_key(plug.p, int(ImGuiKey_Enter), true);
  for (int i = 0; i < 12 && probe->edit_revision(plug.p) == rev0; ++i) ui_tick(plug, host.view);
  REQUIRE(probe->edit_revision(plug.p) != rev0);
  probe->inject_key(plug.p, int(ImGuiKey_Enter), false);
  ui_settle(plug, host.view, 2);
  const auto after_doc = nlohmann::json::parse(plug.save_state());
  const auto& data = after_doc.at("modules").at(1).at("data");
  REQUIRE(data.contains("table_a"));
  REQUIRE(data.contains("table_b"));
  CHECK(data.at("table_b") == table_b_before);
  CHECK(data.at("table_a").at("modes").at(0).at("ratio") == doctest::Approx(1.5));
  CHECK(data.at("table_a").at("name") == "A");
  note_log("modetable_b: preserved table_b");
}

TEST_CASE("plugin_window: picking a factory Wavetable changes the Wavetable sound") {
  const std::string fixture = slurp(std::string(kFixtures) + "/wavetable.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  plug.activate(48000.0, 16);
  const auto* probe = plug.probe();
  std::vector<float> out_l, out_r;
  uint64_t blocks_done = 0;
  auto process_blocks = [&](uint64_t count) {
    for (uint64_t k = 0; k < count; ++k) {
      out_l.resize(size_t(blocks_done + 1) * kBlock, 0.0f);
      out_r.resize(size_t(blocks_done + 1) * kBlock, 0.0f);
      EventList ev;
      plug.process(uint32_t(kBlock), ev, out_l.data() + blocks_done * kBlock,
                   out_r.data() + blocks_done * kBlock, blocks_done * kBlock);
      ++blocks_done;
    }
  };
  auto tick = [&]() {
    ui_tick(plug, host.view);
    process_blocks(1);
  };
  for (int i = 0; i < 6; ++i) tick();
  RectF open;
  REQUIRE(rect_of(plug, "data/open/Wavetable#1", open));
  probe->inject_mouse_pos(plug.p, open.cx(), open.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  probe->inject_mouse_button(plug.p, 0, false);
  RectF item;
  bool have_item = false;
  for (int i = 0; i < 20; ++i) {
    if (rect_of(plug, "wavetable/item/formants", item)) {
      have_item = true;
      break;
    }
    tick();
  }
  REQUIRE(have_item);
  const uint64_t rev0 = probe->edit_revision(plug.p);
  probe->inject_mouse_pos(plug.p, item.cx(), item.cy());
  tick();
  probe->inject_mouse_button(plug.p, 0, true);
  tick();
  probe->inject_mouse_button(plug.p, 0, false);
  int edit_block = -1;
  for (int i = 0; i < 20 && edit_block < 0; ++i) {
    ui_tick(plug, host.view);
    if (probe->edit_revision(plug.p) != rev0) edit_block = int(blocks_done);
    process_blocks(1);
  }
  REQUIRE(edit_block >= 0);
  process_blocks(40);
  AudioRun edited;
  edited.l = out_l;
  edited.r = out_r;
  const AudioRun baseline = render_plain(fixture, edited.blocks(), -1);
  REQUIRE(any_equal_before(edited, baseline, size_t(edit_block)));
  const size_t d = first_diff_block(edited, baseline);
  CHECK(d >= size_t(edit_block));
  CHECK(d <= size_t(edit_block) + 2);
  CHECK(max_abs_diff(edited, baseline, size_t(edit_block)) > 1e-4);
  const auto doc = nlohmann::json::parse(plug.save_state());
  bool factory_stored = false;
  for (const auto& m : doc.at("modules"))
    if (m.at("id") == 1 && m.at("data") == nlohmann::json{{"factory", "formants"}}) factory_stored = true;
  CHECK(factory_stored);
  note_log("wavetable: edit_block=" + std::to_string(edit_block) + " first_diff=" +
           std::to_string(d) + " factory=formants");
}

TEST_CASE("plugin_window: no allocation on the audio thread during a scripted 30 s GUI session") {
  const std::string fixture = slurp(std::string(kFixtures) + "/alloc.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  plug.activate(48000.0, 16);
  const auto* probe = plug.probe();
  ui_settle(plug, host.view, 4);
  RectF tab;
  REQUIRE(rect_of(plug, "view/controlbay", tab));
  inject_click(plug, host.view, tab.cx(), tab.cy());
  pump_until_widget(plug, host.view, "controlbay/slider/0");
  RectF slider;
  REQUIRE(rect_of(plug, "controlbay/slider/0", slider));

  constexpr uint64_t kTotalBlocks = 90000;
  std::atomic<uint64_t> blocks_done{0};
  g_audio_allocs.store(0);
  std::thread audio([&] {
    float l[kBlock] = {};
    float r[kBlock] = {};
    float in_l[kBlock] = {};
    float in_r[kBlock] = {};
    float* in_ch[2] = {in_l, in_r};
    float* out_ch[2] = {l, r};
    clap_audio_buffer_t ib{};
    ib.data32 = in_ch;
    ib.channel_count = 2;
    clap_audio_buffer_t ob{};
    ob.data32 = out_ch;
    ob.channel_count = 2;
    EventList none;
    clap_input_events_t in_events = none.iface();
    clap_output_events_t out_events = {nullptr, out_push};
    clap_process_t pr{};
    pr.frames_count = uint32_t(kBlock);
    pr.audio_inputs = &ib;
    pr.audio_inputs_count = 1;
    pr.audio_outputs = &ob;
    pr.audio_outputs_count = 1;
    pr.in_events = &in_events;
    pr.out_events = &out_events;
    for (uint64_t b = 0; b < kTotalBlocks; ++b) {
      pr.steady_time = int64_t(b * kBlock);
      g_audio_hook = true;
      const clap_process_status st = plug.p->process(plug.p, &pr);
      g_audio_hook = false;
      if (st == CLAP_PROCESS_ERROR) break;
      blocks_done.fetch_add(1, std::memory_order_relaxed);
      if ((b & 255) == 0) std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
  });
  int edits = 0;
  for (int i = 0; i < 60 && blocks_done.load(std::memory_order_relaxed) < kTotalBlocks; ++i) {
    const float fx = slider.x0 + (i % 2 ? 0.15f : 0.85f) * slider.w();
    probe->inject_mouse_pos(plug.p, fx, slider.cy());
    ui_tick(plug, host.view);
    probe->inject_mouse_button(plug.p, 0, true);
    ui_tick(plug, host.view);
    probe->inject_mouse_button(plug.p, 0, false);
    ui_tick(plug, host.view);
    ++edits;
  }
  audio.join();
  CHECK(blocks_done.load() == kTotalBlocks);
  CHECK(edits > 0);
  CHECK(g_audio_allocs.load() == 0);
  note_log("alloc: blocks=" + std::to_string(blocks_done.load()) + " edits=" +
           std::to_string(edits) + " audio_thread_allocs=" + std::to_string(g_audio_allocs.load()));
}

TEST_CASE("plugin_window: open and save a Patch JSON file") {
  evidence_dir();
  const std::string original = slurp(std::string(kFixtures) + "/controlbay.json");
  REQUIRE_FALSE(original.empty());
  const std::string dir = kEvidence;
  const std::string open_path = dir + "/open_save_source.json";
  const std::string save_a = dir + "/open_save_a.json";
  const std::string save_b = dir + "/open_save_b.json";
  const std::string broken_path = dir + "/open_save_broken.json";
  const std::string plugin_wav = dir + "/open_save_plugin.wav";
  const std::string render_wav = dir + "/open_save_render.wav";
  const std::string render_err = dir + "/open_save_render.err";
  write_text(open_path, original);
  write_text(broken_path,
             R"({"format": 1, "modules": [{"id": 1, "type": "no_such_module"}]})");

  GuiHost host;
  Plugin& plug = host.plug;
  const auto* probe = plug.probe();
  REQUIRE(probe->message != nullptr);
  ui_settle(plug, host.view, 6);
  auto set_path = [&](const std::string& path) {
    RectF r;
    REQUIRE_MESSAGE(rect_of(plug, "file/path", r), "file/path");
    inject_click(plug, host.view, r.cx(), r.cy());
    probe->inject_text(plug.p, path.c_str());
    ui_settle(plug, host.view, 2);
  };
  auto click = [&](const char* name) {
    RectF r;
    REQUIRE_MESSAGE(rect_of(plug, name, r), name);
    inject_click(plug, host.view, r.cx(), r.cy());
    ui_settle(plug, host.view, 2);
  };
  set_path(open_path);
  click("file/open");
  REQUIRE(probe->message(plug.p) != nullptr);
  CHECK(probe->message(plug.p)[0] == '\0');
  CHECK(plug.save_state() == pmo::save_patch([&] {
          pmo::Patch p;
          REQUIRE(pmo::load_patch(original, pmo::Registry::global(), p).ok);
          return p;
        }()));

  plug.activate(48000.0, 16);
  constexpr size_t kFrames = 4800;
  std::vector<float> l(kFrames), r(kFrames);
  for (size_t at = 0; at < kFrames; at += kBlock) {
    EventList ev;
    plug.process(uint32_t(kBlock), ev, l.data() + at, r.data() + at, at);
  }
  plug.deactivate();
  pmo::analyze::Audio audio;
  audio.sample_rate = 48000.0;
  audio.channels = {l, r};
  std::string err;
  REQUIRE_MESSAGE(pmo::analyze::write_wav(plugin_wav, audio, pmo::analyze::WavFormat::Float32, &err), err);
  const std::string cmd = quoted(kRenderExe) + " " + quoted(open_path) + " --seconds 0.1 --out " +
                          quoted(render_wav) + " > /dev/null 2> " + quoted(render_err);
  REQUIRE_MESSAGE(std::system(cmd.c_str()) == 0, slurp(render_err));
  std::string diff_error;
  CHECK_MESSAGE(wavs_bit_identical(plugin_wav, render_wav, diff_error), diff_error);

  const std::string expected_saved = pmo::save_patch([&] {
    pmo::Patch p;
    REQUIRE(pmo::load_patch(original, pmo::Registry::global(), p).ok);
    return p;
  }());
  set_path(save_a);
  click("file/save");
  CHECK(slurp(save_a) == expected_saved);
  set_path(save_a);
  click("file/open");
  CHECK(probe->message(plug.p)[0] == '\0');
  set_path(save_b);
  click("file/save");
  CHECK(slurp(save_b) == slurp(save_a));

  const std::string before_broken = plug.save_state();
  const std::string broken_text = slurp(broken_path);
  pmo::Patch scratch;
  const pmo::LoadResult expected_error =
      pmo::load_patch(broken_text, pmo::Registry::global(), scratch);
  REQUIRE_FALSE(expected_error.ok);
  set_path(broken_path);
  click("file/open");
  CHECK(std::string(probe->message(plug.p)) == expected_error.error);
  RectF message_rect;
  CHECK(rect_of(plug, "file/message", message_rect));
  CHECK(plug.save_state() == before_broken);
  note_log(std::string("files: render_bit_identical=1 save_roundtrip=1 error_shown=") +
           expected_error.error);
}

TEST_CASE("plugin_window: idle redraw stops and 60 Modules render under 2 ms") {
  evidence_dir();
  nlohmann::json doc;
  doc["format"] = 1;
  doc["settings"] = {{"polyphony", 8}, {"block_size", 16}, {"seed", 3}, {"safety_limiter", false}};
  doc["modules"] = nlohmann::json::array();
  for (int i = 0; i < 60; ++i) {
    doc["modules"].push_back({{"id", i + 1},
                              {"type", "vca"},
                              {"params", {{"gain", 0.25}}},
                              {"pos", {20 + 190 * (i % 5), 30 + 150 * (i / 5)}}});
  }
  doc["cables"] = nlohmann::json::array();
  doc["exposed"] = nlohmann::json::array();
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(doc.dump()));
  const auto* probe = plug.probe();
  REQUIRE(probe->last_render_ns != nullptr);
  ui_settle(plug, host.view, 12);
  for (int i = 0; i < 20; ++i) ui_tick(plug, host.view);
  const uint64_t idle_start = probe->rendered_frames(plug.p);
  for (int i = 0; i < 30; ++i) ui_tick(plug, host.view);
  const uint64_t idle_end = probe->rendered_frames(plug.p);
  CHECK(idle_end == idle_start);
  std::vector<uint64_t> samples;
  for (int i = 0; i < 7; ++i) {
    const uint64_t before = probe->rendered_frames(plug.p);
    probe->inject_mouse_pos(plug.p, 80.0f + float(i), 80.0f);
    ui_tick(plug, host.view);
    REQUIRE(probe->rendered_frames(plug.p) > before);
    samples.push_back(probe->last_render_ns(plug.p));
  }
  std::sort(samples.begin(), samples.end());
  const uint64_t best = samples.front();
  const uint64_t median = samples[samples.size() / 2];
  const uint64_t budget_ns = PMO_SANITIZED_BUILD ? 20000000ull : 2000000ull;
  CHECK(best < budget_ns);
  note_log("idle: extra_frames=" + std::to_string(idle_end - idle_start) +
           " budget: 60_modules best_us=" + std::to_string(best / 1000.0) +
           " median_us=" + std::to_string(median / 1000.0) +
           " limit_us=" + std::to_string(budget_ns / 1000));
}

TEST_CASE("plugin_window: output meters show the stereo output next to the view switch") {
  const std::string patch = R"({
    "format": 1,
    "settings": {"block_size": 16, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "analog_osc", "params": {"coarse": 48, "shape": 0, "unison": 0}},
      {"id": 2, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "out"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "out"}, "to": {"module": 2, "inlet": "right"}}
    ],
    "exposed": []
  })";
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(patch));
  plug.activate(48000.0, kBlock);
  for (int i = 0; i < 4; ++i) ui_settle(plug, host.view, 4);
  RectF meter, left, right, view;
  REQUIRE(rect_of(plug, "meter", meter));
  REQUIRE(rect_of(plug, "meter/left", left));
  REQUIRE(rect_of(plug, "meter/right", right));
  REQUIRE(rect_of(plug, "view/patchbay", view));
  CHECK(meter.x1 <= view.x0 + 4.0f);
  CHECK(meter.y0 >= 0.0f);
  CHECK(meter.y1 <= 32.0f);
  CHECK(left.w() > 20.0f);
  CHECK(right.w() == doctest::Approx(left.w()));
  CHECK(left.y1 <= right.y0);
  std::vector<uint8_t> quiet;
  uint32_t qw = 0, qh = 0;
  REQUIRE(read_frame(plug, quiet, qw, qh));
  REQUIRE(qw > 0);
  REQUIRE(qh > 0);
  float lw = 0, lh = 0;
  plug.probe()->display_size(plug.p, &lw, &lh);
  std::vector<float> l(kBlock), r(kBlock);
  for (int i = 0; i < 8; ++i) {
    plug.process(uint32_t(kBlock), EventList{}, l.data(), r.data(), uint64_t(i * kBlock), 0.25f);
  }
  ui_settle(plug, host.view, 4);
  for (int i = 0; i < 4; ++i) ui_tick(plug, host.view);
  std::vector<uint8_t> active;
  uint32_t aw = 0, ah = 0;
  REQUIRE(read_frame(plug, active, aw, ah));
  REQUIRE(aw == qw);
  REQUIRE(ah == qh);
  const int left_changed = box_ink_difference(quiet, active, left, qw, qh, lw, lh);
  const int right_changed = box_ink_difference(quiet, active, right, qw, qh, lw, lh);
  CAPTURE(left_changed);
  CAPTURE(right_changed);
  CHECK(left_changed > 0);
  CHECK(right_changed > 0);
  std::filesystem::create_directories(PMO_METER_OUT_DIR);
  write_png(std::string(PMO_METER_OUT_DIR) + "/meter_window.png", active, aw, ah);
  note_log("meter: left_changed=" + std::to_string(left_changed) +
           " right_changed=" + std::to_string(right_changed));
  plug.deactivate();
}

TEST_CASE("plugin_window: two instances draw and ObjC pugl classes are prefixed") {
  const std::string fixture = slurp(std::string(kFixtures) + "/window.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost a;
  GuiHost b;
  REQUIRE(a.plug.load_state(fixture));
  REQUIRE(b.plug.load_state(fixture));
  for (int i = 0; i < 8; ++i) {
    ui_tick(a.plug, a.view);
    ui_tick(b.plug, b.view);
  }
  CHECK(a.plug.probe()->live_imgui_contexts(a.plug.p) == 2);
  CHECK(a.plug.probe()->rendered_frames(a.plug.p) > 0);
  CHECK(b.plug.probe()->rendered_frames(b.plug.p) > 0);
  std::vector<uint8_t> pa, pb;
  uint32_t wa = 0, ha = 0, wb = 0, hb = 0;
  REQUIRE(read_frame(a.plug, pa, wa, ha));
  REQUIRE(read_frame(b.plug, pb, wb, hb));
  REQUIRE(wa > 0);
  REQUIRE(wb > 0);
  float lw = 0, lh = 0;
  a.plug.probe()->display_size(a.plug.p, &lw, &lh);
  RectF r;
  REQUIRE(rect_of(a.plug, "box/Strike#2", r));
  CHECK(box_has_ink(r, pa, wa, ha, lw, lh));
  REQUIRE(rect_of(b.plug, "box/Strike#2", r));
  CHECK(box_has_ink(r, pb, wb, hb, lw, lh));
  const char* classes[] = {"PuglWrapperView", "PuglWindow", "PuglOpenGLView",
                           "PuglApplicationDelegate", "PuglWindowDelegate"};
  for (const char* suffix : classes) {
    CHECK_FALSE(pmo_test_objc_class_exists(suffix));
    CHECK(pmo_test_objc_prefixed_class_exists(suffix));
  }
  const char* cls = a.plug.probe()->class_name(a.plug.p);
  REQUIRE(cls != nullptr);
  CHECK(std::string(cls).rfind("PMO_", 0) == 0);
  note_log(std::string("two: class=") + cls + " a=" + std::to_string(wa) + "x" + std::to_string(ha) +
           " b=" + std::to_string(wb) + "x" + std::to_string(hb));
}

TEST_CASE("plugin_window: open and close 20 times leaks no GL objects or ImGui contexts") {
  const std::string fixture = slurp(std::string(kFixtures) + "/window.json");
  REQUIRE_FALSE(fixture.empty());
  Plugin plug;
  REQUIRE(plug.load_state(fixture));
  void* view = pmo_test_window_create(900, 600);
  const auto* gui = plug.ext<clap_plugin_gui_t>(CLAP_EXT_GUI);
  const auto* probe = plug.probe();
  CHECK(probe->live_imgui_contexts(plug.p) == 0);
  CHECK(probe->live_gl_objects(plug.p) == 0);
  for (int i = 0; i < 20; ++i) {
    CAPTURE(i);
    REQUIRE(gui->create(plug.p, CLAP_WINDOW_API_COCOA, false));
    REQUIRE(gui->set_size(plug.p, 900, 600));
    clap_window_t win{};
    win.api = CLAP_WINDOW_API_COCOA;
    win.cocoa = view;
    REQUIRE(gui->set_parent(plug.p, &win));
    REQUIRE(gui->show(plug.p));
    CHECK(probe->live_imgui_contexts(plug.p) == 1);
    for (int k = 0; k < 3; ++k) {
      plug.fire_timer();
      pmo_test_window_pump(view);
    }
    CHECK(probe->live_gl_objects(plug.p) > 0);
    gui->destroy(plug.p);
    CHECK(probe->live_imgui_contexts(plug.p) == 0);
    CHECK(probe->live_gl_objects(plug.p) == 0);
  }
  pmo_test_window_destroy(view);
}

TEST_CASE("plugin_window: pugl recipe and Delete in a text field keeps the Module") {
  const std::string fixture = slurp(std::string(kFixtures) + "/window.json");
  REQUIRE_FALSE(fixture.empty());
  GuiHost host;
  Plugin& plug = host.plug;
  REQUIRE(plug.load_state(fixture));
  const auto* probe = plug.probe();
  CHECK(plug.host.registered_period == 16);
  ui_settle(plug, host.view, 4);
  CHECK(probe->swap_interval(plug.p) == 0);
  CHECK(probe->display_scale(plug.p) > 0.0f);
  CHECK(probe->framebuffer_scale(plug.p) == doctest::Approx(probe->display_scale(plug.p)));
  const char* cls = probe->class_name(plug.p);
  REQUIRE(cls != nullptr);
  CHECK(std::string(cls).rfind("PMO_", 0) == 0);
  for (int i = 0; i < 3; ++i) ui_tick(plug, host.view);
  RectF box;
  REQUIRE(rect_of(plug, "box/Strike#2", box));
  inject_click(plug, host.view, box.x0 + 40.0f, box.y0 + 8.0f);
  RectF row;
  REQUIRE(rect_of(plug, "param/Strike#2/level", row));
  probe->inject_key(plug.p, int(ImGuiMod_Ctrl), true);
  probe->inject_mouse_pos(plug.p, row.cx(), row.cy());
  ui_tick(plug, host.view);
  probe->inject_mouse_button(plug.p, 0, true);
  ui_tick(plug, host.view);
  probe->inject_mouse_button(plug.p, 0, false);
  ui_tick(plug, host.view);
  probe->inject_key(plug.p, int(ImGuiMod_Ctrl), false);
  ui_settle(plug, host.view, 4);
  probe->inject_key(plug.p, int(ImGuiKey_Delete), true);
  ui_tick(plug, host.view);
  probe->inject_key(plug.p, int(ImGuiKey_Delete), false);
  ui_settle(plug, host.view, 3);
  const auto doc = nlohmann::json::parse(plug.save_state());
  CHECK(doc.at("modules").size() == 6);
  RectF still;
  CHECK(rect_of(plug, "box/Strike#2", still));
  note_log("recipe: swap=0 scale=" + std::to_string(probe->display_scale(plug.p)) +
           " fb_scale=" + std::to_string(probe->framebuffer_scale(plug.p)) + " class=" + cls);
}
