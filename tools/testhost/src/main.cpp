// SPDX-License-Identifier: GPL-3.0-or-later
#include <clap/clap.h>
#include <pmo/analyze/wav.h>
#include <pmo/render/notes.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "settings_isolation.h"

#if !defined(_WIN32)
#include <dlfcn.h>
#endif

namespace {

constexpr uint32_t kSlotIdBase = 1;

struct ScriptEvent {
  enum Kind { NoteOn, NoteOff, Expr, Slot, Mod, Sustain, Midi } kind = NoteOn;
  bool mpe = false;
  uint8_t status = 0;
  uint8_t data1 = 0;
  uint8_t data2 = 0;
  int frame = 0;
  int channel = 0;
  int key = 60;
  int note_id = -1;
  int port = 0;
  int index = 0;
  int addr_port = -1;
  int addr_channel = -1;
  int addr_key = -1;
  int addr_note_id = -1;
  float value = 0.0f;
  float retune = 0.0f;
};

[[noreturn]] void fail(const std::string& message) { throw std::runtime_error(message); }

double number_in(const std::string& what, const std::string& text, double lo, double hi) {
  size_t used = 0;
  double value = 0.0;
  try {
    value = std::stod(text, &used);
  } catch (const std::exception&) {
    used = 0;
  }
  if (used == 0 || used != text.size() || !std::isfinite(value) || value < lo || value > hi)
    fail(what + " must be a number from " + std::to_string(lo) + " to " + std::to_string(hi) +
         ", not \"" + text + "\"");
  return value;
}

int whole_in(const std::string& what, const std::string& text, long long lo, long long hi) {
  long long value = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  if (error != std::errc() || end != text.data() + text.size() || value < lo || value > hi)
    fail(what + " must be a whole number from " + std::to_string(lo) + " to " + std::to_string(hi) +
         ", not \"" + text + "\"");
  return int(value);
}

uint64_t whole(const std::string& option, const std::string& text) {
  uint64_t value = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  if (error != std::errc() || end != text.data() + text.size())
    fail(option + " needs a whole number from 0 to 2^64 - 1, not \"" + text + "\"");
  return value;
}

struct Options {
  std::string clap;
  std::string patch;
  std::string notes;
  std::string in;
  std::string out;
  std::optional<double> seconds;
  std::optional<double> rate;
  std::optional<uint64_t> seed;
  std::optional<std::string> rate_class;
  double tempo = 120.0;
  std::string host_buffer = "512";
  std::string state_out;
};

Options parse_options(int argc, char** argv) {
  Options o;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (!arg.starts_with("--")) {
      if (o.patch.empty()) o.patch = arg;
      else if (o.notes.empty()) o.notes = arg;
      else fail("unexpected argument \"" + arg + "\"");
      continue;
    }
    constexpr const char* known[] = {"--clap", "--out", "--seconds", "--rate", "--seed",
                                     "--tempo", "--rate-class", "--host-buffer", "--in", "--state-out"};
    bool ok = false;
    for (const char* k : known)
      if (arg == k) ok = true;
    if (!ok) fail("unknown option " + arg);
    if (++i == argc) fail(arg + " needs a value");
    const std::string value = argv[i];
    if (arg == "--clap") o.clap = value;
    else if (arg == "--out") o.out = value;
    else if (arg == "--in") o.in = value;
    else if (arg == "--seconds") o.seconds = number_in("--seconds", value, 1e-9, 1e9);
    else if (arg == "--rate") o.rate = number_in("--rate", value, 1.0, 1e7);
    else if (arg == "--seed") o.seed = whole("--seed", value);
    else if (arg == "--tempo") o.tempo = number_in("--tempo", value, 1e-6, 1e6);
    else if (arg == "--rate-class") o.rate_class = value;
    else if (arg == "--host-buffer") o.host_buffer = value;
    else if (arg == "--state-out") o.state_out = value;
  }
  if (o.clap.empty()) fail("--clap is required");
  if (o.patch.empty()) fail("a Patch JSON is required");
  if (o.rate_class && *o.rate_class != "eco" && *o.rate_class != "normal" && *o.rate_class != "high")
    fail("--rate-class is eco, normal or high");
  if (o.host_buffer != "random") {
    const int n = whole_in("--host-buffer", o.host_buffer, 1, 1 << 20);
    if (n < 1) fail("--host-buffer needs a positive size or random");
  }
  return o;
}

std::string read_text(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  std::string text{std::istreambuf_iterator<char>(file), {}};
  if (!file.is_open() || file.bad()) fail("cannot read " + path);
  return text;
}

std::vector<ScriptEvent> parse_notes(const std::string& text) {
  std::vector<ScriptEvent> events;
  for (const pmo::render::ScriptItem& item : pmo::render::parse_script(text)) {
    if (item.midi) {
      ScriptEvent s;
      s.kind = ScriptEvent::Midi;
      s.mpe = item.mpe;
      s.status = item.status;
      s.data1 = item.data1;
      s.data2 = item.data2;
      s.frame = item.frame;
      events.push_back(s);
      continue;
    }
    const pmo::Event& e = item.event;
    ScriptEvent s;
    s.frame = e.frame;
    s.channel = e.channel;
    s.key = e.key;
    s.note_id = e.note_id;
    s.port = e.port;
    s.value = e.value;
    if (e.kind == pmo::Event::NoteOn) {
      s.kind = ScriptEvent::NoteOn;
      s.value = e.velocity;
    } else if (e.kind == pmo::Event::NoteOff) {
      s.kind = ScriptEvent::NoteOff;
      s.value = e.release_velocity;
    } else if (e.kind == pmo::Event::NoteExpression) {
      s.kind = ScriptEvent::Expr;
      s.index = e.index;
    } else if (e.kind == pmo::Event::Slot) {
      s.kind = ScriptEvent::Slot;
      s.index = e.index;
    } else if (e.kind == pmo::Event::Sustain) {
      s.kind = ScriptEvent::Sustain;
    } else if (e.kind == pmo::Event::ParamMod) {
      s.kind = ScriptEvent::Mod;
      s.index = e.index;
      s.addr_port = e.port;
      s.addr_channel = e.channel;
      s.addr_key = e.key;
      s.addr_note_id = e.note_id;
    } else {
      continue;
    }
    events.push_back(s);
  }
  return events;
}

struct EventList {
  std::vector<std::array<uint8_t, 128>> raw;
  template <class T>
  T* add(uint16_t type, uint32_t time, uint16_t space = CLAP_CORE_EVENT_SPACE_ID) {
    raw.emplace_back();
    raw.back().fill(0);
    T* e = reinterpret_cast<T*>(raw.back().data());
    e->header.size = sizeof(T);
    e->header.time = time;
    e->header.space_id = space;
    e->header.type = type;
    e->header.flags = 0;
    return e;
  }
  clap_input_events_t iface() {
    return {this, [](const clap_input_events_t* l) -> uint32_t {
              return static_cast<uint32_t>(static_cast<const EventList*>(l->ctx)->raw.size());
            },
            [](const clap_input_events_t* l, uint32_t i) -> const clap_event_header_t* {
              return reinterpret_cast<const clap_event_header_t*>(
                  static_cast<const EventList*>(l->ctx)->raw[i].data());
            }};
  }
};

bool out_push(const clap_output_events_t*, const clap_event_header_t*) { return true; }

struct Host {
  clap_host_t h;
  struct WrapperInfo {
    const char* (*get_flavor)(const clap_host_t*);
    const char* (*get_name)(const clap_host_t*);
  } wrapper;
  std::string flavor;
  bool restart_requested = false;
};

const char* host_wrapper_flavor(const clap_host_t* h) {
  return static_cast<const Host*>(h->host_data)->flavor.c_str();
}
const char* host_wrapper_name(const clap_host_t*) { return nullptr; }

const void* host_get_extension(const clap_host_t* h, const char* id) {
  const Host* host = static_cast<const Host*>(h->host_data);
  if (host->flavor.empty()) return nullptr;
  if (std::strcmp(id, "clap-wrapper.host-information/0") == 0) return &host->wrapper;
  return nullptr;
}
void host_request_restart(const clap_host_t* h) {
  static_cast<Host*>(h->host_data)->restart_requested = true;
}
void host_noop(const clap_host_t*) {}

struct MemIn {
  const std::string* bytes = nullptr;
  size_t pos = 0;
};
struct MemOut {
  std::string bytes;
};
int64_t mem_write(const clap_ostream_t* s, const void* buf, uint64_t size) {
  static_cast<MemOut*>(s->ctx)->bytes.append(static_cast<const char*>(buf), size_t(size));
  return int64_t(size);
}
int64_t mem_read(const clap_istream_t* s, void* buf, uint64_t size) {
  auto* i = static_cast<MemIn*>(s->ctx);
  const size_t left = i->bytes->size() - i->pos;
  if (left == 0 || size == 0) return 0;
  const size_t n = std::min<size_t>(left, size_t(size));
  std::memcpy(buf, i->bytes->data() + i->pos, n);
  i->pos += n;
  return int64_t(n);
}

std::string resolve_clap_path(const std::string& path) {
  const std::filesystem::path p(path);
  if (path.find('/') == std::string::npos) return path;
  if (!std::filesystem::is_directory(p)) return path;
  const std::filesystem::path mac = p / "Contents" / "MacOS";
  if (std::filesystem::is_directory(mac))
    for (const auto& e : std::filesystem::directory_iterator(mac))
      if (e.is_regular_file()) return e.path().string();
  for (const auto& e : std::filesystem::recursive_directory_iterator(p))
    if (e.is_regular_file() && e.path().filename() != "Info.plist") return e.path().string();
  fail("cannot find the CLAP binary inside " + path);
}

std::string patch_state(const Options& o) {
  nlohmann::json j = nlohmann::json::parse(read_text(o.patch));
  if (o.seed) j["settings"]["seed"] = *o.seed;
  if (o.rate_class) j["settings"]["rate_class"] = *o.rate_class;
  return j.dump(2);
}

struct InputAudio {
  std::vector<float> l, r;
  double rate = 48000.0;
};

InputAudio read_input(const Options& o) {
  InputAudio in;
  if (o.in.empty()) return in;
  pmo::analyze::Audio a;
  std::string err;
  if (!pmo::analyze::read_wav(o.in, a, &err)) fail(o.in + ": " + err);
  if (a.channels.empty() || a.channels.size() > 2) fail(o.in + ": one or two channels are needed");
  in.rate = a.sample_rate;
  in.l = std::move(a.channels[0]);
  in.r = a.channels.size() > 1 ? std::move(a.channels[1]) : in.l;
  return in;
}

void run(const Options& o) {
  InputAudio input = read_input(o);
  const double rate = o.rate.value_or(o.in.empty() ? 48000.0 : input.rate);
  const double seconds = o.seconds.value_or(o.in.empty() ? 10.0 : double(input.l.size()) / input.rate);
  const size_t frames = size_t(std::llround(seconds * rate));
  input.l.resize(frames, 0.0f);
  input.r.resize(frames, 0.0f);

  std::vector<ScriptEvent> events;
  if (!o.notes.empty()) events = parse_notes(read_text(o.notes));
  bool has_mpe = false;
  for (const ScriptEvent& event : events)
    if (event.mpe) has_mpe = true;

  const std::string binary = resolve_clap_path(o.clap);
#if defined(_WIN32)
  fail("pmo-testhost needs dlopen");
#else
  void* handle = dlopen(binary.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (handle == nullptr) fail("dlopen failed for " + binary + ": " + dlerror());
  const void* sym = dlsym(handle, "clap_entry");
  if (sym == nullptr) fail("no clap_entry symbol in " + binary);
  const auto* entry = static_cast<const clap_plugin_entry_t*>(sym);
  if (!clap_version_is_compatible(entry->clap_version)) fail("incompatible CLAP version");
  if (!entry->init(o.clap.c_str())) fail("clap_entry.init failed");
  const auto* factory = static_cast<const clap_plugin_factory_t*>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
  if (factory == nullptr) fail("no CLAP plugin factory");
  if (factory->get_plugin_count(factory) < 1) fail("no CLAP plugin");
  const clap_plugin_descriptor_t* desc = factory->get_plugin_descriptor(factory, 0);
  Host host{};
  host.wrapper = {host_wrapper_flavor, host_wrapper_name};
  host.flavor = has_mpe ? "auv2" : "";
  host.h = {CLAP_VERSION_INIT, &host, "pmo-testhost", "PM Orchestra", "", "0", host_get_extension,
            host_request_restart, host_noop, host_noop};
  const clap_plugin_t* plugin = factory->create_plugin(factory, &host.h, desc->id);
  if (plugin == nullptr) fail("create_plugin failed");
  if (!plugin->init(plugin)) fail("plugin init failed");

  const auto* state = static_cast<const clap_plugin_state_t*>(plugin->get_extension(plugin, CLAP_EXT_STATE));
  if (state == nullptr) fail("plugin has no state extension");
  const std::string state_text = patch_state(o);
  MemIn in_state{&state_text, 0};
  clap_istream_t is = {&in_state, mem_read};
  if (!state->load(plugin, &is)) fail("plugin refused the Patch state");
  if (!o.state_out.empty()) {
    MemOut saved;
    clap_ostream_t os = {&saved, mem_write};
    if (!state->save(plugin, &os)) fail("plugin refused to save its state");
    MemIn reload{&saved.bytes, 0};
    clap_istream_t ris = {&reload, mem_read};
    if (!state->load(plugin, &ris)) fail("plugin refused its saved state");
    MemOut again;
    clap_ostream_t os2 = {&again, mem_write};
    if (!state->save(plugin, &os2)) fail("plugin refused to save its reloaded state");
    if (saved.bytes != again.bytes) fail("plugin state changed after reload");
    std::ofstream out(o.state_out, std::ios::binary);
    if (!out) fail("cannot write " + o.state_out);
    out.write(again.bytes.data(), std::streamsize(again.bytes.size()));
    if (!out) fail("cannot write " + o.state_out);
  }

  constexpr uint32_t kMaxBuffer = 4096;
  if (!plugin->activate(plugin, rate, 1, kMaxBuffer)) fail("plugin activate failed");
  if (!plugin->start_processing(plugin)) fail("plugin start_processing failed");

  std::vector<float> out_l(frames), out_r(frames);
  std::mt19937 random_host(0x5EED1234u);
  const int fixed_host = o.host_buffer == "random" ? 0 : std::stoi(o.host_buffer);
  auto next_host = [&]() -> int {
    if (o.host_buffer == "random") return 1 + int(random_host() % 97u);
    return fixed_host;
  };
  clap_output_events_t out_events = {nullptr, out_push};
  std::vector<float> buf_in_l(kMaxBuffer, 0.0f), buf_in_r(kMaxBuffer, 0.0f);
  std::vector<float> buf_out_l(kMaxBuffer, 0.0f), buf_out_r(kMaxBuffer, 0.0f);
  size_t next_event = 0;
  for (size_t at = 0; at < frames;) {
    const int n = int(std::min<size_t>(size_t(next_host()), frames - at));
    EventList list;
    while (next_event < events.size() && events[next_event].frame < int(at) + n) {
      const ScriptEvent& se = events[next_event++];
      const uint32_t time = uint32_t(std::max(se.frame - int(at), 0));
      if (se.kind == ScriptEvent::NoteOn || se.kind == ScriptEvent::NoteOff) {
        auto* e = list.add<clap_event_note>(se.kind == ScriptEvent::NoteOn ? CLAP_EVENT_NOTE_ON
                                                                          : CLAP_EVENT_NOTE_OFF,
                                            time);
        e->note_id = se.note_id;
        e->port_index = int16_t(se.port);
        e->channel = int16_t(se.channel);
        e->key = int16_t(se.key);
        e->velocity = se.value;
      } else if (se.kind == ScriptEvent::Expr) {
        auto* e = list.add<clap_event_note_expression>(CLAP_EVENT_NOTE_EXPRESSION, time);
        e->expression_id = se.index == 1 ? CLAP_NOTE_EXPRESSION_TUNING
                          : se.index == 2 ? CLAP_NOTE_EXPRESSION_PRESSURE
                                          : CLAP_NOTE_EXPRESSION_BRIGHTNESS;
        e->note_id = se.note_id;
        e->port_index = int16_t(se.port);
        e->channel = int16_t(se.channel);
        e->key = int16_t(se.key);
        e->value = se.value;
      } else if (se.kind == ScriptEvent::Slot) {
        auto* e = list.add<clap_event_param_value>(CLAP_EVENT_PARAM_VALUE, time);
        e->param_id = kSlotIdBase + uint32_t(se.index);
        e->note_id = -1;
        e->port_index = -1;
        e->channel = -1;
        e->key = -1;
        e->value = se.value;
      } else if (se.kind == ScriptEvent::Sustain) {
        auto* e = list.add<clap_event_midi>(CLAP_EVENT_MIDI, time);
        e->port_index = 0;
        e->data[0] = uint8_t(0xB0 + se.channel);
        e->data[1] = 64;
        e->data[2] = se.value > 0.5f ? 127 : 0;
      } else if (se.kind == ScriptEvent::Midi) {
        auto* e = list.add<clap_event_midi>(CLAP_EVENT_MIDI, time);
        e->port_index = 0;
        e->data[0] = se.status;
        e->data[1] = se.data1;
        e->data[2] = se.data2;
      } else {
        auto* e = list.add<clap_event_param_mod>(CLAP_EVENT_PARAM_MOD, time);
        e->param_id = kSlotIdBase + uint32_t(se.index);
        e->note_id = se.addr_note_id;
        e->port_index = int16_t(se.addr_port);
        e->channel = int16_t(se.addr_channel);
        e->key = int16_t(se.addr_key);
        e->amount = se.value;
      }
    }
    for (int i = 0; i < n; ++i) {
      buf_in_l[size_t(i)] = input.l[at + size_t(i)];
      buf_in_r[size_t(i)] = input.r[at + size_t(i)];
      buf_out_l[size_t(i)] = 99.0f;
      buf_out_r[size_t(i)] = 99.0f;
    }
    float* in_ch[2] = {buf_in_l.data(), buf_in_r.data()};
    float* out_ch[2] = {buf_out_l.data(), buf_out_r.data()};
    clap_audio_buffer_t ib{};
    ib.data32 = in_ch;
    ib.channel_count = 2;
    clap_audio_buffer_t ob{};
    ob.data32 = out_ch;
    ob.channel_count = 2;
    clap_event_transport_t transport{};
    transport.header.size = sizeof(transport);
    transport.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
    transport.header.type = CLAP_EVENT_TRANSPORT;
    transport.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE |
                      CLAP_TRANSPORT_IS_PLAYING;
    transport.tempo = o.tempo;
    const double beat = double(at) * o.tempo / (60.0 * rate);
    transport.song_pos_beats = int64_t(std::llround(beat * double(CLAP_BEATTIME_FACTOR)));
    clap_input_events_t in_events = list.iface();
    clap_process_t pr{};
    pr.steady_time = int64_t(at);
    pr.frames_count = uint32_t(n);
    pr.transport = &transport;
    pr.audio_inputs = &ib;
    pr.audio_inputs_count = 1;
    pr.audio_outputs = &ob;
    pr.audio_outputs_count = 1;
    pr.in_events = &in_events;
    pr.out_events = &out_events;
    const clap_process_status st = plugin->process(plugin, &pr);
    if (st == CLAP_PROCESS_ERROR) fail("plugin process failed");
    for (int i = 0; i < n; ++i) {
      out_l[at + size_t(i)] = buf_out_l[size_t(i)];
      out_r[at + size_t(i)] = buf_out_r[size_t(i)];
    }
    at += size_t(n);
  }
  plugin->stop_processing(plugin);
  plugin->deactivate(plugin);
  plugin->destroy(plugin);
  if (host.restart_requested) std::fprintf(stderr, "pmo-testhost: host saw request_restart\n");
  entry->deinit();
  dlclose(handle);

  if (!o.out.empty()) {
    pmo::analyze::Audio result;
    result.sample_rate = rate;
    result.channels = {std::move(out_l), std::move(out_r)};
    std::string err;
    if (!pmo::analyze::write_wav(o.out, result, pmo::analyze::WavFormat::Float32, &err))
      fail(o.out + ": " + err);
  }
#endif
}

}

int main(int argc, char** argv) {
  pmo::test_support::isolate_settings_unless_set("pmo-testhost");
  try {
    run(parse_options(argc, argv));
    return 0;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "pmo-testhost: %s\n", e.what());
    return 1;
  }
}
