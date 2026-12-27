// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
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

extern std::atomic<long> g_audio_allocs;
extern thread_local bool g_audio_hook;

extern "C" {
bool clap_init(const char* plugin_path);
void clap_deinit(void);
const void* clap_get_factory(const char* factory_id);
}

namespace {

[[maybe_unused]] double vca_gain_slot(float gain) {
  const pmo::RegistryEntry* vca = pmo::Registry::global().find("vca");
  REQUIRE(vca != nullptr);
  return double(pmo::slot_from_param(vca->info->params[0], gain));
}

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
  clap_host_state_t state{};
  uint32_t registered_period = 0;
  clap_id registered_id = 0;
  int registers = 0;
  int unregisters = 0;
  int restarts = 0;
  int callbacks = 0;
  int callbacks_served = 0;
  int dirty_marks = 0;
  int resize_requests = 0;
  uint32_t requested_w = 0;
  uint32_t requested_h = 0;
  int next_id = 1;
};

Host* host_of(const clap_host_t* h) { return static_cast<Host*>(h->host_data); }

const void* host_get_extension(const clap_host_t* h, const char* id) {
  Host* host = host_of(h);
  if (std::strcmp(id, CLAP_EXT_TIMER_SUPPORT) == 0) return &host->timer;
  if (std::strcmp(id, CLAP_EXT_GUI) == 0) return &host->gui;
  if (std::strcmp(id, CLAP_EXT_STATE) == 0) return &host->state;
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
bool host_gui_request_resize(const clap_host_t* h, uint32_t width, uint32_t height) {
  ++host_of(h)->resize_requests;
  host_of(h)->requested_w = width;
  host_of(h)->requested_h = height;
  return true;
}
bool host_gui_request_show(const clap_host_t*) { return true; }
bool host_gui_request_hide(const clap_host_t*) { return true; }
void host_gui_closed(const clap_host_t*, bool) {}
void host_mark_dirty(const clap_host_t* h) { ++host_of(h)->dirty_marks; }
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
    host.state.mark_dirty = host_mark_dirty;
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
    REQUIRE(host.registers == 0);
    pmo_test_window_fire_timers();
    if (host.callbacks == host.callbacks_served) return;
    host.callbacks_served = host.callbacks;
    p->on_main_thread(p);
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

