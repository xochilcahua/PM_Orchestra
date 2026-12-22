// SPDX-License-Identifier: GPL-3.0-or-later
#include <clap/clap.h>

#include <pmo_window_probe.h>

#include <stb_image_write.h>

#include <X11/Xlib.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr const char* kClap = PMO_CLAP_ASSET;
constexpr const char* kFixture = PMO_XVFB_FIXTURE;
constexpr const char* kOutDir = PMO_XVFB_OUT_DIR;

int g_failures = 0;

void check(bool ok, const std::string& message) {
  if (ok) return;
  ++g_failures;
  std::fprintf(stderr, "FAIL: %s\n", message.c_str());
}

std::string slurp(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

struct Host {
  clap_host_t clap{};
  clap_host_timer_support_t timer{};
  clap_host_gui_t gui{};
  clap_id registered_id = 0;
  int next_id = 1;
};

Host* host_of(const clap_host_t* h) { return static_cast<Host*>(h->host_data); }

bool host_register_timer(const clap_host_t* h, uint32_t, clap_id* id) {
  Host* host = host_of(h);
  host->registered_id = clap_id(host->next_id++);
  *id = host->registered_id;
  return true;
}

bool host_unregister_timer(const clap_host_t* h, clap_id id) {
  Host* host = host_of(h);
  if (id != host->registered_id) return false;
  host->registered_id = 0;
  return true;
}

void host_gui_resize_hints_changed(const clap_host_t*) {}
bool host_gui_request_resize(const clap_host_t*, uint32_t, uint32_t) { return true; }
bool host_gui_request_show(const clap_host_t*) { return true; }
bool host_gui_request_hide(const clap_host_t*) { return true; }
void host_gui_closed(const clap_host_t*, bool) {}
void host_restart(const clap_host_t*) {}
void host_noop(const clap_host_t*) {}

const void* host_get_extension(const clap_host_t* h, const char* id) {
  Host* host = host_of(h);
  if (std::strcmp(id, CLAP_EXT_TIMER_SUPPORT) == 0) return &host->timer;
  if (std::strcmp(id, CLAP_EXT_GUI) == 0) return &host->gui;
  return nullptr;
}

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

struct XWindow {
  Display* display = nullptr;
  Window window = 0;

  bool create(uint32_t width, uint32_t height) {
    display = XOpenDisplay(nullptr);
    if (display == nullptr) return false;
    const int screen = DefaultScreen(display);
    window = XCreateSimpleWindow(display, RootWindow(display, screen), 0, 0, width, height, 0, 0, 0);
    XSelectInput(display, window, StructureNotifyMask | ExposureMask);
    XMapWindow(display, window);
    XSync(display, False);
    return window != 0;
  }

  ~XWindow() {
    if (display == nullptr) return;
    if (window != 0) XDestroyWindow(display, window);
    XCloseDisplay(display);
  }
};

struct OpenedGui {
  const clap_plugin_t* plugin = nullptr;
  const clap_plugin_gui_t* gui = nullptr;
  Host* host = nullptr;
  bool open = false;

  bool open_gui(XWindow& x, uint32_t width, uint32_t height) {
    if (!gui->create(plugin, CLAP_WINDOW_API_X11, false)) return false;
    if (!gui->set_size(plugin, width, height)) return false;
    clap_window_t window{};
    window.api = CLAP_WINDOW_API_X11;
    window.x11 = static_cast<clap_xwnd>(x.window);
    if (!gui->set_parent(plugin, &window)) return false;
    if (!gui->show(plugin)) return false;
    open = true;
    return true;
  }

  void close_gui() {
    if (!open) return;
    gui->destroy(plugin);
    open = false;
  }

  ~OpenedGui() { close_gui(); }
};

bool run_timer_ticks(const clap_plugin_t* plugin, const clap_plugin_timer_support_t* timer, Host& host, int count) {
  if (host.registered_id == 0) return false;
  for (int i = 0; i < count; ++i) {
    timer->on_timer(plugin, host.registered_id);
    std::this_thread::sleep_for(std::chrono::milliseconds(16));
  }
  return true;
}

bool box_has_ink(const pmo_window_probe_t* probe, const clap_plugin_t* plugin, const char* name,
                 const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h, float logical_w,
                 float logical_h, int& ink_out) {
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  if (!probe->widget_rect(plugin, name, &x0, &y0, &x1, &y1)) return false;
  const float sx = float(w) / logical_w;
  const float sy = float(h) / logical_h;
  const int ix0 = std::max(0, int(std::floor(x0 * sx)));
  const int iy0 = std::max(0, int(std::floor(y0 * sy)));
  const int ix1 = std::min(int(w), int(std::ceil(x1 * sx)));
  const int iy1 = std::min(int(h), int(std::ceil(y1 * sy)));
  const uint8_t background[3] = {32, 32, 32};
  int ink = 0;
  for (int y = iy0; y < iy1; ++y)
    for (int x = ix0; x < ix1; ++x) {
      const uint8_t* p = &rgba[(size_t(y) * w + size_t(x)) * 4];
      if (std::abs(int(p[0]) - int(background[0])) > 8 ||
          std::abs(int(p[1]) - int(background[1])) > 8 ||
          std::abs(int(p[2]) - int(background[2])) > 8)
        ++ink;
    }
  ink_out = ink;
  return ink >= 40;
}

}

int main() {
  std::filesystem::create_directories(kOutDir);
  const std::string fixture = slurp(kFixture);
  check(!fixture.empty(), std::string("fixture is empty: ") + kFixture);

  void* library = dlopen(kClap, RTLD_NOW | RTLD_LOCAL);
  check(library != nullptr, std::string("dlopen failed: ") + (library ? "" : dlerror()));
  if (library == nullptr) return 1;
  const void* symbol = dlsym(library, "clap_entry");
  check(symbol != nullptr, "clap_entry symbol is missing");
  if (symbol == nullptr) {
    dlclose(library);
    return 1;
  }
  const auto* entry = static_cast<const clap_plugin_entry_t*>(symbol);
  check(clap_version_is_compatible(entry->clap_version), "incompatible CLAP version");
  check(entry->init(kClap), "clap_entry.init failed");

  Host host;
  host.timer.register_timer = host_register_timer;
  host.timer.unregister_timer = host_unregister_timer;
  host.gui.resize_hints_changed = host_gui_resize_hints_changed;
  host.gui.request_resize = host_gui_request_resize;
  host.gui.request_show = host_gui_request_show;
  host.gui.request_hide = host_gui_request_hide;
  host.gui.closed = host_gui_closed;
  host.clap = {CLAP_VERSION_INIT, &host, "pmo-x11-smoke", "PM Orchestra", "", "0",
               host_get_extension, host_restart, host_noop, host_noop};

  const auto* factory = static_cast<const clap_plugin_factory_t*>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
  check(factory != nullptr, "CLAP plugin factory is missing");
  if (factory == nullptr) return 1;
  const clap_plugin_descriptor_t* descriptor = factory->get_plugin_descriptor(factory, 0);
  check(descriptor != nullptr, "CLAP plugin descriptor is missing");
  if (descriptor == nullptr) return 1;
  const clap_plugin_t* plugin = factory->create_plugin(factory, &host.clap, descriptor->id);
  check(plugin != nullptr && plugin->init(plugin), "plugin creation failed");
  if (plugin == nullptr) return 1;

  XWindow xwindow;
  check(xwindow.create(900, 600), "cannot create X11 window");
  if (xwindow.window == 0) return 1;
  const auto* gui = static_cast<const clap_plugin_gui_t*>(plugin->get_extension(plugin, CLAP_EXT_GUI));
  check(gui != nullptr, "CLAP gui extension is missing");
  const auto* timer = static_cast<const clap_plugin_timer_support_t*>(
      plugin->get_extension(plugin, CLAP_EXT_TIMER_SUPPORT));
  check(timer != nullptr, "CLAP timer support extension is missing");
  const auto* probe = static_cast<const pmo_window_probe_t*>(
      plugin->get_extension(plugin, PMO_WINDOW_PROBE_EXT));
  check(probe != nullptr, "window probe extension is missing");
  if (gui == nullptr || timer == nullptr || probe == nullptr) return 1;

  for (int cycle = 0; cycle < 5; ++cycle) {
    OpenedGui opened{plugin, gui, &host};
    check(opened.open_gui(xwindow, 900, 600), "open cycle " + std::to_string(cycle) + " failed");
    if (!opened.open) break;
    check(run_timer_ticks(plugin, timer, host, 3), "timer cycle " + std::to_string(cycle) + " failed");
    opened.close_gui();
    check(probe->live_imgui_contexts(plugin) == 0, "ImGui context leaked after close cycle " + std::to_string(cycle));
  }

  OpenedGui opened{plugin, gui, &host};
  check(opened.open_gui(xwindow, 900, 600), "final window open failed");
  if (!opened.open) return 1;
  const auto* state = static_cast<const clap_plugin_state_t*>(plugin->get_extension(plugin, CLAP_EXT_STATE));
  check(state != nullptr, "CLAP state extension is missing");
  StateIn in{&fixture, 0};
  clap_istream_t stream{&in, state_read};
  check(state != nullptr && state->load(plugin, &stream), "fixture Patch load failed");
  check(host.registered_id != 0, "timer is not registered");

  const auto start = std::chrono::steady_clock::now();
  int ticks = 0;
  while (std::chrono::steady_clock::now() - start < std::chrono::seconds(2)) {
    if (host.registered_id == 0) break;
    timer->on_timer(plugin, host.registered_id);
    ++ticks;
    std::this_thread::sleep_for(std::chrono::milliseconds(16));
  }
  check(ticks > 0, "no timer ticks ran");
  check(probe->rendered_frames(plugin) > 0, "no frame was rendered");
  check(probe->read_framebuffer != nullptr, "probe has no framebuffer read");

  std::vector<uint8_t> pixels;
  uint32_t width = 0, height = 0;
  bool read_ok = false;
  if (probe->read_framebuffer != nullptr) {
    const uint32_t cap = 32u * 1024u * 1024u;
    pixels.assign(cap, 0);
    read_ok = probe->read_framebuffer(plugin, pixels.data(), cap, &width, &height);
    if (read_ok) pixels.resize(size_t(width) * size_t(height) * 4);
  }
  check(read_ok, "GL framebuffer read failed");
  check(width > 0 && height > 0, "GL framebuffer has zero size");
  float logical_w = 0, logical_h = 0;
  probe->display_size(plugin, &logical_w, &logical_h);
  check(logical_w > 0 && logical_h > 0, "logical display size is zero");

  if (read_ok && width > 0 && height > 0) {
    const std::string png = std::string(kOutDir) + "/xvfb-window.png";
    check(stbi_write_png(png.c_str(), int(width), int(height), 4, pixels.data(), int(width * 4)) != 0,
          "PNG write failed: " + png);
    const char* names[] = {"box/Analog Osc#1", "box/VCA#2", "box/Audio Out#3"};
    std::string ink_line;
    for (const char* name : names) {
      int ink = 0;
      const bool found = box_has_ink(probe, plugin, name, pixels, width, height, logical_w,
                                     logical_h, ink);
      check(found, std::string("box has no ink or is missing: ") + name +
                       " (non-background pixels " + std::to_string(ink) + ")");
      if (!ink_line.empty()) ink_line += " ";
      ink_line += std::string(name) + "=" + std::to_string(ink);
    }
    std::ofstream log(std::string(kOutDir) + "/xvfb-window.log", std::ios::binary | std::ios::trunc);
    log << "frames=" << probe->rendered_frames(plugin) << " ticks=" << ticks
        << " size=" << width << "x" << height << " logical=" << logical_w << "x" << logical_h
        << " " << ink_line << "\n";
    std::printf("plugin_window_x11: frames=%llu ticks=%d size=%ux%u %s\n",
                static_cast<unsigned long long>(probe->rendered_frames(plugin)), ticks, width, height,
                ink_line.c_str());
  }

  opened.close_gui();
  plugin->destroy(plugin);
  entry->deinit();
  dlclose(library);
  if (g_failures > 0) {
    std::fprintf(stderr, "plugin_window_x11: %d failure(s)\n", g_failures);
    return 1;
  }
  return 0;
}
