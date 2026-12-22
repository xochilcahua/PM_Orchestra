// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <clap/clap.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#ifndef PMO_SHELL_IN_PROCESS
#define PMO_SHELL_IN_PROCESS 1
#endif

#if PMO_SHELL_IN_PROCESS
extern "C" {
bool clap_init(const char* plugin_path);
void clap_deinit(void);
const void* clap_get_factory(const char* factory_id);
}
#endif

namespace {

const clap_plugin_entry_t* get_entry() {
  static const clap_plugin_entry_t in_process = {
      CLAP_VERSION_INIT,
      [](const char* p) -> bool { return clap_init(p); },
      [] { clap_deinit(); },
      [](const char* id) -> const void* { return clap_get_factory(id); },
  };
  const char* bin = std::getenv("PMO_CLAP_BINARY");
  if (bin == nullptr || *bin == '\0') return &in_process;
#if defined(_WIN32)
  static HMODULE handle = LoadLibraryA(bin);
  REQUIRE_MESSAGE(handle != nullptr, "LoadLibrary failed for ", bin, ": error ", GetLastError());
  static const void* sym = reinterpret_cast<const void*>(GetProcAddress(handle, "clap_entry"));
  REQUIRE_MESSAGE(sym != nullptr, "no clap_entry symbol in ", bin);
  return static_cast<const clap_plugin_entry_t*>(sym);
#else
  static void* handle = dlopen(bin, RTLD_NOW | RTLD_LOCAL);
  REQUIRE_MESSAGE(handle != nullptr, "dlopen failed for ", bin, ": ", dlerror());
  static const void* sym = dlsym(handle, "clap_entry");
  REQUIRE_MESSAGE(sym != nullptr, "no clap_entry symbol in ", bin);
  return static_cast<const clap_plugin_entry_t*>(sym);
#endif
}

std::string entry_path() {
  const char* bin = std::getenv("PMO_CLAP_BINARY");
  return (bin != nullptr && *bin != '\0') ? std::string(bin) : std::string("pmo-test");
}

const void* host_get_extension(const clap_host_t*, const char*) { return nullptr; }
void host_noop(const clap_host_t*) {}

const clap_host_t* test_host() {
  static const clap_host_t h = {CLAP_VERSION_INIT, nullptr, "pmo-test-host", "pmo", "", "0",
                                host_get_extension, host_noop, host_noop, host_noop};
  return &h;
}

struct EntryScope {
  const clap_plugin_entry_t* e;
  EntryScope() : e(get_entry()) {
    REQUIRE(e != nullptr);
    REQUIRE(clap_version_is_compatible(e->clap_version));
    REQUIRE(e->init(entry_path().c_str()));
  }
  ~EntryScope() { e->deinit(); }
  const clap_plugin_factory_t* factory() const {
    auto* f = static_cast<const clap_plugin_factory_t*>(e->get_factory(CLAP_PLUGIN_FACTORY_ID));
    REQUIRE(f != nullptr);
    return f;
  }
};

struct Instance {
  const clap_plugin_factory_t* fac;
  const clap_plugin_t* p = nullptr;
  Instance(const clap_plugin_factory_t* f) : fac(f) {
    REQUIRE(f->get_plugin_count(f) == 1);
    const clap_plugin_descriptor_t* d = f->get_plugin_descriptor(f, 0);
    REQUIRE(d != nullptr);
    p = f->create_plugin(f, test_host(), d->id);
    REQUIRE(p != nullptr);
    REQUIRE(p->init(p));
  }
  ~Instance() {
    if (p != nullptr) p->destroy(p);
  }
  Instance(const Instance&) = delete;
  Instance& operator=(const Instance&) = delete;
  template <class T>
  const T* ext(const char* id) const {
    auto* x = static_cast<const T*>(p->get_extension(p, id));
    REQUIRE_MESSAGE(x != nullptr, "missing extension ", id);
    return x;
  }
};

struct Lcg {
  uint64_t s;
  explicit Lcg(uint64_t seed) : s(seed) {}
  uint32_t next() {
    s += 0x9E3779B97F4A7C15ull;
    uint64_t z = s;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return static_cast<uint32_t>(z >> 32);
  }
  uint32_t below(uint32_t n) { return next() % n; }
};

struct OutCtx {
  std::vector<uint8_t> bytes;
  Lcg rng{7};
};
int64_t out_write(const clap_ostream_t* s, const void* buf, uint64_t size) {
  auto* c = static_cast<OutCtx*>(s->ctx);
  if (size == 0) return 0;
  uint64_t n = 1 + c->rng.below(static_cast<uint32_t>(std::min<uint64_t>(size, 4096)));
  const auto* b = static_cast<const uint8_t*>(buf);
  c->bytes.insert(c->bytes.end(), b, b + n);
  return static_cast<int64_t>(n);
}

struct InCtx {
  const std::vector<uint8_t>* bytes;
  size_t pos = 0;
  Lcg rng{11};
};
int64_t in_read(const clap_istream_t* s, void* buf, uint64_t size) {
  auto* c = static_cast<InCtx*>(s->ctx);
  size_t left = c->bytes->size() - c->pos;
  if (left == 0 || size == 0) return 0;
  size_t n = std::min<size_t>({left, static_cast<size_t>(size), 1 + c->rng.below(1000)});
  std::memcpy(buf, c->bytes->data() + c->pos, n);
  c->pos += n;
  return static_cast<int64_t>(n);
}

bool save_state(const Instance& in, std::vector<uint8_t>& out) {
  auto* st = in.ext<clap_plugin_state_t>(CLAP_EXT_STATE);
  OutCtx c;
  clap_ostream_t os = {&c, out_write};
  bool ok = st->save(in.p, &os);
  out = std::move(c.bytes);
  return ok;
}

bool load_state(const Instance& in, const std::vector<uint8_t>& bytes) {
  auto* st = in.ext<clap_plugin_state_t>(CLAP_EXT_STATE);
  InCtx c;
  c.bytes = &bytes;
  clap_istream_t is = {&c, in_read};
  return st->load(in.p, &is);
}

struct EventQueue {
  std::vector<clap_event_note_t> ev;
};
uint32_t eq_size(const clap_input_events_t* l) {
  return static_cast<uint32_t>(static_cast<const EventQueue*>(l->ctx)->ev.size());
}
const clap_event_header_t* eq_get(const clap_input_events_t* l, uint32_t i) {
  return &static_cast<const EventQueue*>(l->ctx)->ev[i].header;
}
bool oq_push(const clap_output_events_t*, const clap_event_header_t*) { return true; }

clap_event_note_t note_event(uint16_t type, uint32_t time, int16_t key) {
  clap_event_note_t e{};
  e.header.size = sizeof(e);
  e.header.time = time;
  e.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
  e.header.type = type;
  e.header.flags = 0;
  e.note_id = 1;
  e.port_index = 0;
  e.channel = 0;
  e.key = key;
  e.velocity = 0.8;
  return e;
}

}

TEST_CASE("entry and descriptor") {
  EntryScope scope;
  auto* f = scope.factory();
  REQUIRE(f->get_plugin_count(f) == 1);
  const clap_plugin_descriptor_t* d = f->get_plugin_descriptor(f, 0);
  REQUIRE(d != nullptr);
  CHECK(clap_version_is_compatible(d->clap_version));
  CHECK(std::string(d->id).size() > 0);
  CHECK(std::string(d->name) == "PM Orchestra");
  CHECK(d->vendor != nullptr);
  CHECK(std::string(d->vendor).size() > 0);
  CHECK(d->version != nullptr);
  CHECK(std::string(d->version).size() > 0);

  bool instrument = false, audio_effect = false;
  for (const char* const* ft = d->features; ft != nullptr && *ft != nullptr; ++ft) {
    if (std::strcmp(*ft, CLAP_PLUGIN_FEATURE_INSTRUMENT) == 0) instrument = true;
    if (std::strcmp(*ft, CLAP_PLUGIN_FEATURE_AUDIO_EFFECT) == 0) audio_effect = true;
  }
  CHECK_MESSAGE(instrument, "features must include instrument (AUv2 type aumu)");
  CHECK_MESSAGE(!audio_effect, "AUv2 type is aumu, so audio-effect must not be declared");

  CHECK(f->create_plugin(f, test_host(), "no.such.plugin.id") == nullptr);

  std::string id = d->id;
  scope.e->deinit();
  REQUIRE(scope.e->init(entry_path().c_str()));
  auto* f2 = scope.factory();
  REQUIRE(f2->get_plugin_count(f2) == 1);
  CHECK(std::string(f2->get_plugin_descriptor(f2, 0)->id) == id);
}

TEST_CASE("audio ports: one stereo input, one stereo output") {
  EntryScope scope;
  Instance in(scope.factory());
  auto* ap = in.ext<clap_plugin_audio_ports_t>(CLAP_EXT_AUDIO_PORTS);
  CHECK(ap->count(in.p, true) == 1);
  CHECK(ap->count(in.p, false) == 1);
  for (bool is_input : {true, false}) {
    clap_audio_port_info_t info{};
    REQUIRE(ap->get(in.p, 0, is_input, &info));
    INFO("is_input = ", is_input);
    CHECK(info.channel_count == 2);
    const bool type_ok = info.port_type == nullptr || std::strcmp(info.port_type, CLAP_PORT_STEREO) == 0;
    CHECK_MESSAGE(type_ok, "port_type must be unset or stereo");
    CHECK_FALSE((info.flags & CLAP_AUDIO_PORT_SUPPORTS_64BITS) != 0);
    clap_audio_port_info_t none{};
    CHECK_FALSE(ap->get(in.p, 1, is_input, &none));
  }
}

TEST_CASE("note ports: one input with CLAP, MIDI and MPE dialects") {
  EntryScope scope;
  Instance in(scope.factory());
  auto* np = in.ext<clap_plugin_note_ports_t>(CLAP_EXT_NOTE_PORTS);
  REQUIRE(np->count(in.p, true) == 1);
  clap_note_port_info_t info{};
  REQUIRE(np->get(in.p, 0, true, &info));
  const uint32_t want = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI | CLAP_NOTE_DIALECT_MIDI_MPE;
  CHECK(info.supported_dialects == want);
  const bool single = (info.preferred_dialect & (info.preferred_dialect - 1)) == 0;
  const bool supported = (info.preferred_dialect & want) == info.preferred_dialect;
  CHECK_MESSAGE(single, "preferred_dialect must be a single dialect");
  CHECK_MESSAGE(supported, "preferred_dialect must be one of the supported dialects");
  clap_note_port_info_t none{};
  CHECK_FALSE(np->get(in.p, 1, true, &none));
}

TEST_CASE("params: 64 Control Slots with stable ids and the required flags") {
  const uint32_t want_flags = CLAP_PARAM_IS_AUTOMATABLE | CLAP_PARAM_IS_MODULATABLE |
                              CLAP_PARAM_IS_MODULATABLE_PER_NOTE_ID |
                              CLAP_PARAM_IS_MODULATABLE_PER_KEY |
                              CLAP_PARAM_IS_MODULATABLE_PER_CHANNEL;
  std::vector<clap_id> first_ids;
  std::vector<std::string> first_names;
  for (int round = 0; round < 2; ++round) {
    EntryScope scope;
    Instance in(scope.factory());
    auto* pr = in.ext<clap_plugin_params_t>(CLAP_EXT_PARAMS);
    REQUIRE(pr->count(in.p) == 64);
    std::vector<clap_id> ids;
    std::vector<std::string> names;
    std::set<clap_id> unique;
    std::set<std::string> unique_names;
    for (uint32_t i = 0; i < 64; ++i) {
      clap_param_info_t pi{};
      REQUIRE(pr->get_info(in.p, i, &pi));
      INFO("slot index ", i);
      CHECK(pi.id != CLAP_INVALID_ID);
      CHECK(pi.min_value == 0.0);
      CHECK(pi.max_value == 1.0);
      CHECK(pi.default_value >= 0.0);
      CHECK(pi.default_value <= 1.0);
      CHECK((pi.flags & want_flags) == want_flags);
      CHECK_FALSE((pi.flags & CLAP_PARAM_IS_STEPPED) != 0);
      CHECK_FALSE((pi.flags & CLAP_PARAM_IS_HIDDEN) != 0);
      CHECK_FALSE((pi.flags & CLAP_PARAM_IS_READONLY) != 0);
      CHECK(std::string(pi.name) == "Slot " + std::to_string(i + 1));
      ids.push_back(pi.id);
      names.push_back(pi.name);
      unique.insert(pi.id);
      unique_names.insert(pi.name);

      double v = -1.0;
      CHECK(pr->get_value(in.p, pi.id, &v));
      CHECK(v >= 0.0);
      CHECK(v <= 1.0);
    }
    CHECK(unique.size() == 64);
    CHECK(unique_names.size() == 64);
    clap_param_info_t none{};
    CHECK_FALSE(pr->get_info(in.p, 64, &none));
    if (round == 0) {
      first_ids = ids;
      first_names = names;
    } else {
      CHECK_MESSAGE(ids == first_ids, "param ids must be stable across instances");
      CHECK(names == first_names);
    }
  }
}

TEST_CASE("latency is one block of 16 samples at 48 kHz") {
  EntryScope scope;
  Instance in(scope.factory());
  auto* lat = in.ext<clap_plugin_latency_t>(CLAP_EXT_LATENCY);
  REQUIRE(in.p->activate(in.p, 48000.0, 1, 4096));
  CHECK(lat->get(in.p) == 16);
  in.p->deactivate(in.p);
}

TEST_CASE("process writes exact zeros for 10 s of random-sized host buffers") {
  constexpr double kRate = 48000.0;
  constexpr uint32_t kMaxFrames = 4096;
  constexpr uint64_t kTotal = 480000;

  EntryScope scope;
  Instance in(scope.factory());
  REQUIRE(in.p->activate(in.p, kRate, 1, kMaxFrames));
  REQUIRE(in.p->start_processing(in.p));

  std::vector<float> in_l(kMaxFrames), in_r(kMaxFrames), out_l(kMaxFrames), out_r(kMaxFrames);
  Lcg rng(20261214);
  uint64_t done = 0, nonzero = 0, blocks = 0;
  uint32_t sizes_seen_small = 0, sizes_seen_large = 0;
  EventQueue q;
  clap_input_events_t in_events = {&q, eq_size, eq_get};
  clap_output_events_t out_events = {nullptr, oq_push};

  while (done < kTotal) {
    uint32_t n;
    switch (rng.below(4)) {
      case 0: n = 1 + rng.below(8); break;
      case 1: n = 16; break;
      case 2: n = 1 + rng.below(512); break;
      default: n = 1 + rng.below(kMaxFrames); break;
    }
    n = static_cast<uint32_t>(std::min<uint64_t>(n, kTotal - done));
    if (n < 16) ++sizes_seen_small;
    if (n > 1024) ++sizes_seen_large;

    for (uint32_t i = 0; i < n; ++i) {
      in_l[i] = (static_cast<float>(rng.next() >> 8) / 8388608.0f) - 1.0f;
      in_r[i] = (static_cast<float>(rng.next() >> 8) / 8388608.0f) - 1.0f;
      out_l[i] = 0.5f;
      out_r[i] = -0.5f;
    }
    q.ev.clear();
    if (rng.below(4) == 0) {
      uint32_t t0 = rng.below(n);
      uint32_t t1 = t0 + rng.below(n - t0);
      q.ev.push_back(note_event(CLAP_EVENT_NOTE_ON, t0, static_cast<int16_t>(40 + rng.below(40))));
      q.ev.push_back(note_event(CLAP_EVENT_NOTE_OFF, t1, q.ev[0].key));
    }

    float* in_ch[2] = {in_l.data(), in_r.data()};
    float* out_ch[2] = {out_l.data(), out_r.data()};
    clap_audio_buffer_t ib{};
    ib.data32 = in_ch;
    ib.channel_count = 2;
    clap_audio_buffer_t ob{};
    ob.data32 = out_ch;
    ob.channel_count = 2;

    clap_process_t pr{};
    pr.steady_time = static_cast<int64_t>(done);
    pr.frames_count = n;
    pr.transport = nullptr;
    pr.audio_inputs = &ib;
    pr.audio_inputs_count = 1;
    pr.audio_outputs = &ob;
    pr.audio_outputs_count = 1;
    pr.in_events = &in_events;
    pr.out_events = &out_events;

    clap_process_status st = in.p->process(in.p, &pr);
    REQUIRE(st != CLAP_PROCESS_ERROR);
    for (uint32_t i = 0; i < n; ++i) {
      if (!(out_l[i] == 0.0f)) ++nonzero;
      if (!(out_r[i] == 0.0f)) ++nonzero;
    }
    done += n;
    ++blocks;
  }
  CHECK(done == kTotal);
  CHECK(nonzero == 0);
  CHECK_MESSAGE(blocks > 100, "sanity: many blocks were rendered");
  CHECK_MESSAGE(sizes_seen_small > 0, "sanity: buffers below 16 frames occurred");
  CHECK_MESSAGE(sizes_seen_large > 0, "sanity: buffers above 1024 frames occurred");

  in.p->stop_processing(in.p);
  in.p->deactivate(in.p);
}

TEST_CASE("state: Patch JSON round-trips exactly and a broken document keeps the old Patch") {
  EntryScope scope;
  auto* fac = scope.factory();
  const std::string patch = R"({"format":1,"settings":{"polyphony":3},"modules":[{"id":1,"type":"noise"},{"id":2,"type":"audio_out"}],"cables":[{"from":{"module":1,"outlet":"out"},"to":{"module":2,"inlet":"left"}}]})";
  const std::vector<uint8_t> bytes(patch.begin(), patch.end());
  Instance one(fac);
  REQUIRE(load_state(one, bytes));
  std::vector<uint8_t> a;
  REQUIRE(save_state(one, a));
  Instance two(fac);
  REQUIRE(load_state(two, a));
  std::vector<uint8_t> b;
  REQUIRE(save_state(two, b));
  CHECK(a == b);
  const std::vector<uint8_t> broken = {'n', 'o', 't', ' ', 'j', 's', 'o', 'n'};
  CHECK_FALSE(load_state(two, broken));
  std::vector<uint8_t> c;
  REQUIRE(save_state(two, c));
  CHECK(c == a);
}
