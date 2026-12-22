// SPDX-License-Identifier: GPL-3.0-or-later
#include <clap/clap.h>
#include <pmo/analyze/wav.h>

#include "pmo_live_probe.h"
#include "support/alloc.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <new>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

extern "C" {
bool clap_init(const char* plugin_path);
void clap_deinit(void);
const void* clap_get_factory(const char* factory_id);
}

namespace {

std::atomic<long> g_audio_allocs{0};
thread_local bool g_audio_hook = false;

void* allocate_audio(std::size_t n, std::size_t align) {
  if (g_audio_hook) g_audio_allocs.fetch_add(1, std::memory_order_relaxed);
  void* p = pmo_test::aligned_new_allocate(n, align);
  if (!p) throw std::bad_alloc();
  return p;
}

}

void* operator new(std::size_t n) { return allocate_audio(n, 1); }
void* operator new[](std::size_t n) { return allocate_audio(n, 1); }
void* operator new(std::size_t n, std::align_val_t a) { return allocate_audio(n, std::size_t(a)); }
void* operator new[](std::size_t n, std::align_val_t a) { return allocate_audio(n, std::size_t(a)); }
void operator delete(void* p) noexcept { pmo_test::aligned_new_free(p); }
void operator delete[](void* p) noexcept { pmo_test::aligned_new_free(p); }
void operator delete(void* p, std::size_t) noexcept { pmo_test::aligned_new_free(p); }
void operator delete[](void* p, std::size_t) noexcept { pmo_test::aligned_new_free(p); }
void operator delete(void* p, std::align_val_t) noexcept { pmo_test::aligned_new_free(p); }
void operator delete[](void* p, std::align_val_t) noexcept { pmo_test::aligned_new_free(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { pmo_test::aligned_new_free(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { pmo_test::aligned_new_free(p); }

namespace {

std::atomic<bool> g_stop{false};

void on_signal(int) { g_stop.store(true, std::memory_order_relaxed); }

constexpr uint32_t kBlock = 512;

struct WrapperInformation {
  const char* (*get_wrapper_flavor)(const clap_host_t*);
  const char* (*get_underlying_host_name)(const clap_host_t*);
};

struct Host {
  clap_host_t clap{};
  WrapperInformation wrapper{};
  std::string flavor{"standalone"};
  std::atomic<bool> callback_requested{false};
  std::atomic<bool> process_requested{false};
};

Host* host_of(const clap_host_t* h) { return static_cast<Host*>(h->host_data); }

const char* wrapper_flavor(const clap_host_t* h) { return host_of(h)->flavor.c_str(); }
const char* wrapper_name(const clap_host_t*) { return nullptr; }

const void* host_extension(const clap_host_t* h, const char* id) {
  if (std::strcmp(id, "clap-wrapper.host-information/0") == 0) return &host_of(h)->wrapper;
  return nullptr;
}

void host_restart(const clap_host_t*) {}
void host_process(const clap_host_t* h) { host_of(h)->process_requested.store(true); }
void host_callback(const clap_host_t* h) { host_of(h)->callback_requested.store(true); }

struct InputState {
  bool has_slot = false;
  clap_event_param_value_t slot{};
};

uint32_t input_size(const clap_input_events_t* list) {
  return static_cast<const InputState*>(list->ctx)->has_slot ? 1u : 0u;
}

const clap_event_header_t* input_get(const clap_input_events_t* list, uint32_t index) {
  const InputState* input = static_cast<const InputState*>(list->ctx);
  if (index != 0 || !input->has_slot) return nullptr;
  return &input->slot.header;
}

bool out_push(const clap_output_events_t*, const clap_event_header_t*) { return true; }

bool read_text(const std::string& path, std::string& text) {
  std::ifstream file(path, std::ios::binary);
  if (!file.is_open()) return false;
  text.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
  return !file.bad();
}

void write_text(const std::string& path, const std::string& text) {
  const std::string temporary = path + ".tmp";
  {
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file << text;
  }
  std::error_code ec;
  std::filesystem::remove(path, ec);
  std::filesystem::rename(temporary, path, ec);
}

void handle_control(const std::string& path, const clap_plugin_t* plugin, const pmo_live_probe_t* probe,
                    uint64_t frame, InputState* input) {
  if (path.empty()) return;
  std::error_code ec;
  if (!std::filesystem::exists(path, ec) || ec) return;
  std::string line;
  if (!read_text(path, line)) return;
  std::filesystem::remove(path, ec);
  std::istringstream tokens(line);
  std::string command;
  tokens >> command;
  std::string response = "error unknown\n";
  if (command == "edit") {
    uint32_t module = 0;
    std::string param;
    double value = 0.0;
    if (tokens >> module >> param >> value) {
      if (probe != nullptr && probe->edit_param != nullptr &&
          probe->edit_param(plugin, module, param.c_str(), value))
        response = "ok\n";
      else
        response = "error edit\n";
    } else {
      response = "error arguments\n";
    }
  } else if (command == "read") {
    uint32_t module = 0;
    std::string param;
    double value = 0.0;
    if (tokens >> module >> param) {
      if (probe != nullptr && probe->read_param != nullptr &&
          probe->read_param(plugin, module, param.c_str(), &value)) {
        std::ostringstream out;
        out.precision(17);
        out << "value " << value << "\n";
        response = out.str();
      } else {
        response = "error read\n";
      }
    } else {
      response = "error arguments\n";
    }
  } else if (command == "revision") {
    if (probe != nullptr && probe->edit_revision != nullptr) {
      response = "value " + std::to_string(probe->edit_revision(plugin)) + "\n";
    } else {
      response = "error revision\n";
    }
  } else if (command == "slot") {
    uint32_t slot = 0;
    double value = 0.0;
    if (tokens >> slot >> value && slot < 64 && std::isfinite(value)) {
      input->has_slot = true;
      input->slot = {};
      input->slot.header.size = sizeof(input->slot);
      input->slot.header.time = 0;
      input->slot.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
      input->slot.header.type = CLAP_EVENT_PARAM_VALUE;
      input->slot.param_id = 1 + slot;
      input->slot.note_id = -1;
      input->slot.port_index = -1;
      input->slot.channel = -1;
      input->slot.key = -1;
      input->slot.value = value;
      response = "ok\n";
    } else {
      response = "error arguments\n";
    }
  } else if (command == "frames") {
    response = "value " + std::to_string(frame) + "\n";
  } else if (command == "allocs") {
    response = "value " + std::to_string(g_audio_allocs.load(std::memory_order_relaxed)) + "\n";
  } else if (command == "stop") {
    g_stop.store(true, std::memory_order_relaxed);
    response = "ok\n";
  }
  write_text(path + ".out", response);
}

}

int main(int argc, char** argv) {
  std::string flavor = "standalone";
  std::string capture_path;
  std::string control_path;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--mcp") continue;
    if (arg == "--flavor" && i + 1 < argc) {
      flavor = argv[++i];
      continue;
    }
    if (arg == "--capture" && i + 1 < argc) {
      capture_path = argv[++i];
      continue;
    }
    if (arg == "--control" && i + 1 < argc) {
      control_path = argv[++i];
      continue;
    }
  }
  std::signal(SIGTERM, on_signal);
  std::signal(SIGINT, on_signal);
#if !defined(_WIN32)
  std::signal(SIGPIPE, SIG_IGN);
#endif

  Host host;
  host.flavor = flavor;
  host.wrapper.get_wrapper_flavor = wrapper_flavor;
  host.wrapper.get_underlying_host_name = wrapper_name;
  host.clap.clap_version = CLAP_VERSION_INIT;
  host.clap.host_data = &host;
  host.clap.name = "pmo-live-test-host";
  host.clap.vendor = "PM Orchestra";
  host.clap.url = "";
  host.clap.version = "0.0.1";
  host.clap.get_extension = host_extension;
  host.clap.request_restart = host_restart;
  host.clap.request_process = host_process;
  host.clap.request_callback = host_callback;

  if (!clap_init(argv[0])) {
    std::fputs("pmo_live_test_host: clap_init failed\n", stderr);
    return 1;
  }
  const auto* factory =
      static_cast<const clap_plugin_factory_t*>(clap_get_factory(CLAP_PLUGIN_FACTORY_ID));
  if (factory == nullptr) {
    std::fputs("pmo_live_test_host: no factory\n", stderr);
    return 1;
  }
  const clap_plugin_descriptor_t* descriptor = factory->get_plugin_descriptor(factory, 0);
  if (descriptor == nullptr) {
    std::fputs("pmo_live_test_host: no descriptor\n", stderr);
    return 1;
  }
  const clap_plugin_t* plugin = factory->create_plugin(factory, &host.clap, descriptor->id);
  if (plugin == nullptr || !plugin->init(plugin)) {
    std::fputs("pmo_live_test_host: cannot create plugin\n", stderr);
    return 1;
  }
  if (!plugin->activate(plugin, 48000.0, 1, kBlock) || !plugin->start_processing(plugin)) {
    std::fputs("pmo_live_test_host: cannot activate plugin\n", stderr);
    plugin->destroy(plugin);
    return 1;
  }
  const auto* probe = static_cast<const pmo_live_probe_t*>(plugin->get_extension(plugin, PMO_LIVE_PROBE_EXT));

  std::vector<float> capture_l, capture_r;
  if (!capture_path.empty()) {
    const size_t capacity = size_t(48000) * 20;
    capture_l.reserve(capacity);
    capture_r.reserve(capacity);
  }
  std::array<float, kBlock> in_l{}, in_r{}, out_l{}, out_r{};
  float* in_channels[2] = {in_l.data(), in_r.data()};
  float* out_channels[2] = {out_l.data(), out_r.data()};
  clap_audio_buffer_t audio_in{};
  audio_in.data32 = in_channels;
  audio_in.channel_count = 2;
  clap_audio_buffer_t audio_out{};
  audio_out.data32 = out_channels;
  audio_out.channel_count = 2;
  InputState input_state;
  clap_input_events_t input_events{&input_state, input_size, input_get};
  clap_output_events_t output_events{nullptr, out_push};
  clap_event_transport_t transport{};
  transport.header.size = sizeof(transport);
  transport.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
  transport.header.type = CLAP_EVENT_TRANSPORT;
  transport.flags = CLAP_TRANSPORT_IS_PLAYING | CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE;
  transport.tempo = 120.0;
  uint64_t frame = 0;
  while (!g_stop.load(std::memory_order_relaxed)) {
    handle_control(control_path, plugin, probe, frame, &input_state);
    plugin->on_main_thread(plugin);
    const double beat = double(frame) * 120.0 / (60.0 * 48000.0);
    transport.song_pos_beats = int64_t(std::llround(beat * double(CLAP_BEATTIME_FACTOR)));
    clap_process_t process{};
    process.steady_time = int64_t(frame);
    process.frames_count = kBlock;
    process.audio_inputs = &audio_in;
    process.audio_inputs_count = 1;
    process.audio_outputs = &audio_out;
    process.audio_outputs_count = 1;
    process.in_events = &input_events;
    process.out_events = &output_events;
    process.transport = &transport;
    g_audio_hook = true;
    const clap_process_status status = plugin->process(plugin, &process);
    g_audio_hook = false;
    input_state.has_slot = false;
    if (status == CLAP_PROCESS_ERROR) {
      std::fputs("pmo_live_test_host: process failed\n", stderr);
      break;
    }
    if (!capture_path.empty() && capture_l.size() < size_t(48000) * 20) {
      const size_t room = size_t(48000) * 20 - capture_l.size();
      const size_t take = room < kBlock ? room : kBlock;
      capture_l.insert(capture_l.end(), out_l.begin(), out_l.begin() + std::ptrdiff_t(take));
      capture_r.insert(capture_r.end(), out_r.begin(), out_r.begin() + std::ptrdiff_t(take));
    }
    frame += kBlock;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  plugin->stop_processing(plugin);
  plugin->deactivate(plugin);
  plugin->destroy(plugin);
  if (!capture_path.empty()) {
    pmo::analyze::Audio audio;
    audio.sample_rate = 48000.0;
    audio.channels = {std::move(capture_l), std::move(capture_r)};
    std::string error;
    if (!pmo::analyze::write_wav(capture_path, audio, pmo::analyze::WavFormat::Float32, &error)) {
      std::fprintf(stderr, "pmo_live_test_host: %s\n", error.c_str());
      clap_deinit();
      return 1;
    }
  }
  clap_deinit();
  return 0;
}
