// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <clap/clap.h>
#include <clapwrapper/standalone_features.h>

#include <standalone_audio_midi_host.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

using namespace pmo::ui;

namespace {

struct FakeEndpoint {
  std::string id;
  std::string name;
  uint32_t channels = 0;
  uint32_t flags = 0;
};

struct FakeApi {
  std::string id;
  std::string name;
  uint32_t flags = 0;
};

struct FakeState {
  std::vector<FakeEndpoint> outputs;
  std::vector<FakeEndpoint> inputs;
  std::vector<FakeEndpoint> midi;
  std::vector<FakeApi> apis;
  clap_wrapper_standalone_audio_status_t status{};
  clap_wrapper_standalone_features_t features{};
  bool have_config = false;
  std::string cfg_api;
  std::string cfg_output;
  std::string cfg_input;
  bool cfg_has_api = false;
  bool cfg_has_output = false;
  bool cfg_has_input = false;
  uint32_t midi_calls = 0;
  uint32_t last_midi_kind = 0;
  bool last_bind_all = false;
  std::vector<std::string> last_midi_ids;
};

void copy_text(char* dst, size_t size, const std::string& src) {
  if (size == 0) return;
  std::strncpy(dst, src.c_str(), size - 1);
  dst[size - 1] = '\0';
}

const void* get_ext(const clap_host_t* host, const char* id) {
  if (std::strcmp(id, CLAP_WRAPPER_STANDALONE_FEATURES) != 0) return nullptr;
  return &static_cast<FakeState*>(host->host_data)->features;
}

uint32_t count_apis(const clap_host_t* host) {
  return uint32_t(static_cast<FakeState*>(host->host_data)->apis.size());
}

bool get_api(const clap_host_t* host, uint32_t index, clap_wrapper_standalone_audio_api_t* api) {
  auto* st = static_cast<FakeState*>(host->host_data);
  if (index >= st->apis.size() || api == nullptr) return false;
  *api = {};
  copy_text(api->id, sizeof api->id, st->apis[index].id);
  copy_text(api->name, sizeof api->name, st->apis[index].name);
  api->flags = st->apis[index].flags;
  return true;
}

std::vector<FakeEndpoint>& endpoints(FakeState& st, uint32_t kind) {
  if (kind == CLAP_WRAPPER_STANDALONE_AUDIO_OUTPUT) return st.outputs;
  if (kind == CLAP_WRAPPER_STANDALONE_AUDIO_INPUT) return st.inputs;
  return st.midi;
}

uint32_t count_endpoints(const clap_host_t* host, uint32_t kind) {
  auto* st = static_cast<FakeState*>(host->host_data);
  return uint32_t(endpoints(*st, kind).size());
}

bool get_endpoint(const clap_host_t* host, uint32_t kind, uint32_t index, clap_wrapper_standalone_endpoint_t* ep) {
  auto* st = static_cast<FakeState*>(host->host_data);
  auto& list = endpoints(*st, kind);
  if (index >= list.size() || ep == nullptr) return false;
  *ep = {};
  copy_text(ep->id, sizeof ep->id, list[index].id);
  copy_text(ep->name, sizeof ep->name, list[index].name);
  ep->channel_count = list[index].channels;
  ep->flags = list[index].flags;
  return true;
}

bool get_status(const clap_host_t* host, clap_wrapper_standalone_audio_status_t* status) {
  auto* st = static_cast<FakeState*>(host->host_data);
  if (status == nullptr) return false;
  *status = st->status;
  return true;
}

bool request_config(const clap_host_t* host, const clap_wrapper_standalone_audio_config_t* cfg) {
  auto* st = static_cast<FakeState*>(host->host_data);
  if (cfg == nullptr) return false;
  st->have_config = true;
  st->cfg_has_api = cfg->api_id != nullptr;
  st->cfg_api = cfg->api_id != nullptr ? cfg->api_id : "";
  st->cfg_has_output = cfg->output_id != nullptr;
  st->cfg_output = cfg->output_id != nullptr ? cfg->output_id : "";
  st->cfg_has_input = cfg->input_id != nullptr;
  st->cfg_input = cfg->input_id != nullptr ? cfg->input_id : "";
  return true;
}

bool request_midi(const clap_host_t* host, uint32_t kind, const char* const* ids, uint32_t count, bool bind_all) {
  auto* st = static_cast<FakeState*>(host->host_data);
  ++st->midi_calls;
  st->last_midi_kind = kind;
  st->last_bind_all = bind_all;
  st->last_midi_ids.clear();
  if (!bind_all)
    for (uint32_t i = 0; i < count; ++i)
      if (ids != nullptr && ids[i] != nullptr) st->last_midi_ids.emplace_back(ids[i]);
  return true;
}

struct HostRig {
  FakeState state;
  clap_host_t host{};
  std::unique_ptr<AudioMidiHost> audio;

  HostRig() {
    state.features.count_audio_apis = count_apis;
    state.features.get_audio_api = get_api;
    state.features.count_endpoints = count_endpoints;
    state.features.get_endpoint = get_endpoint;
    state.features.get_audio_status = get_status;
    state.features.request_audio_config = request_config;
    state.features.request_midi_bindings = request_midi;
    host.host_data = &state;
    host.get_extension = get_ext;
    audio = make_standalone_audio_midi_host(&host);
  }
};

const AudioMidiRow* find_row(const std::vector<AudioMidiRow>& rows, const char* key) {
  for (const auto& r : rows)
    if (r.key == key) return &r;
  return nullptr;
}

const AudioMidiOption* selected_option(const AudioMidiRow& row) {
  for (const auto& o : row.options)
    if (o.id == row.selected) return &o;
  return nullptr;
}

const AudioMidiOption* find_option(const AudioMidiRow& row, const char* id) {
  for (const auto& o : row.options)
    if (o.id == id) return &o;
  return nullptr;
}

bool is_none_label(const std::string& label) { return label == "NONE" || label == "DISCONNECTED"; }

}

TEST_CASE("standalone host shows NONE when nothing is bound and lets the sole device be chosen") {
  HostRig rig;
  rig.state.apis = {{"core", "CoreAudio", CLAP_WRAPPER_STANDALONE_IS_DEFAULT}};
  rig.state.outputs = {{"out1", "Out One", 2, CLAP_WRAPPER_STANDALONE_IS_DEFAULT}};
  rig.state.inputs = {{"in1", "In One", 2, CLAP_WRAPPER_STANDALONE_IS_DEFAULT}};
  rig.state.midi = {{"m1", "MIDI One", 0, 0}};
  rig.state.status.running = false;
  copy_text(rig.state.status.api_id, sizeof rig.state.status.api_id, "core");
  REQUIRE(rig.audio != nullptr);

  const std::vector<AudioMidiRow> rows = rig.audio->rows();
  const AudioMidiRow* out = find_row(rows, "output_device");
  const AudioMidiRow* in = find_row(rows, "input_device");
  const AudioMidiRow* midi = find_row(rows, "midi_input");
  REQUIRE(out != nullptr);
  REQUIRE(in != nullptr);
  REQUIRE(midi != nullptr);

  for (const AudioMidiRow* row : {out, in, midi}) {
    INFO(row->key);
    REQUIRE(selected_option(*row) != nullptr);
    CHECK(is_none_label(selected_option(*row)->label));
    CHECK(row->selected != "out1");
    CHECK(row->selected != "in1");
    CHECK(row->selected != "m1");
  }
  REQUIRE(find_option(*out, "out1") != nullptr);
  REQUIRE(find_option(*in, "in1") != nullptr);
  REQUIRE(find_option(*midi, "m1") != nullptr);

  std::string error;
  CHECK(rig.audio->select(*out, *find_option(*out, "out1"), error));
  CHECK(rig.state.have_config);
  CHECK(rig.state.cfg_has_output);
  CHECK(rig.state.cfg_output == "out1");
  CHECK(rig.audio->select(*in, *find_option(*in, "in1"), error));
  CHECK(rig.state.cfg_input == "in1");
  CHECK(rig.audio->select(*midi, *find_option(*midi, "m1"), error));
  CHECK(rig.state.midi_calls == 1);
  CHECK(rig.state.last_midi_kind == CLAP_WRAPPER_STANDALONE_MIDI_INPUT);
  CHECK_FALSE(rig.state.last_bind_all);
  CHECK(rig.state.last_midi_ids == std::vector<std::string>{"m1"});
}

TEST_CASE("standalone host shows bound devices and names multi-bound MIDI inputs without silently dropping them") {
  HostRig rig;
  rig.state.apis = {{"core", "CoreAudio", CLAP_WRAPPER_STANDALONE_IS_BOUND | CLAP_WRAPPER_STANDALONE_IS_DEFAULT}};
  rig.state.outputs = {{"out1", "Out One", 2,
                        CLAP_WRAPPER_STANDALONE_IS_BOUND | CLAP_WRAPPER_STANDALONE_IS_DEFAULT}};
  rig.state.midi = {{"m1", "MIDI One", 0, CLAP_WRAPPER_STANDALONE_IS_BOUND},
                    {"m2", "MIDI Two", 0, CLAP_WRAPPER_STANDALONE_IS_BOUND},
                    {"m3", "MIDI Three", 0, 0}};
  rig.state.status.running = true;
  rig.state.status.sample_rate = 48000;
  rig.state.status.buffer_size = 64;
  copy_text(rig.state.status.api_id, sizeof rig.state.status.api_id, "core");
  REQUIRE(rig.audio != nullptr);

  std::vector<AudioMidiRow> rows = rig.audio->rows();
  const AudioMidiRow* out = find_row(rows, "output_device");
  const AudioMidiRow* midi = find_row(rows, "midi_input");
  REQUIRE(out != nullptr);
  REQUIRE(midi != nullptr);
  CHECK(out->selected == "out1");
  REQUIRE(selected_option(*midi) != nullptr);
  const std::string multi_label = selected_option(*midi)->label;
  CHECK((multi_label.find("ALL") != std::string::npos || multi_label.find("2") != std::string::npos));
  CHECK(multi_label != "MIDI One");
  REQUIRE(find_option(*midi, "m1") != nullptr);
  REQUIRE(find_option(*midi, "m2") != nullptr);
  REQUIRE(find_option(*midi, "m3") != nullptr);

  std::string error;
  CHECK(rig.audio->select(*midi, *selected_option(*midi), error));
  REQUIRE(rig.state.midi_calls == 1);
  CHECK_FALSE(rig.state.last_bind_all);
  std::vector<std::string> preserved = rig.state.last_midi_ids;
  std::sort(preserved.begin(), preserved.end());
  CHECK(preserved == std::vector<std::string>{"m1", "m2"});

  CHECK(rig.audio->select(*midi, *find_option(*midi, "m3"), error));
  CHECK(rig.state.midi_calls == 2);
  CHECK_FALSE(rig.state.last_bind_all);
  CHECK(rig.state.last_midi_ids == std::vector<std::string>{"m3"});

  rig.state.midi[2].flags = CLAP_WRAPPER_STANDALONE_IS_BOUND;
  rows = rig.audio->rows();
  midi = find_row(rows, "midi_input");
  REQUIRE(midi != nullptr);
  REQUIRE(selected_option(*midi) != nullptr);
  CHECK(selected_option(*midi)->label == "ALL");
}
