// SPDX-License-Identifier: GPL-3.0-or-later
#include "standalone_audio_midi_host.h"

#include <clap/clap.h>
#include <clapwrapper/standalone_features.h>

#include <settings/app_settings.h>

#include <charconv>
#include <string>
#include <system_error>
#include <vector>

namespace pmo::ui {

namespace {

constexpr const char* kNoneId = "";
constexpr const char* kNoneLabel = "NONE";
constexpr const char* kMultiMidiId = "pmo:multi";

std::string text_of(const char* s) { return s != nullptr ? std::string(s) : std::string(); }

bool parse_u32(std::string_view s, uint32_t& out) {
  if (s.empty()) return false;
  const char* first = s.data();
  const char* last = s.data() + s.size();
  const auto res = std::from_chars(first, last, out, 10);
  return res.ec == std::errc{} && res.ptr == last;
}

struct Endpoint {
  std::string id;
  std::string name;
  uint32_t channels = 0;
  uint32_t flags = 0;
  uint32_t index = 0;
};

class StandaloneAudioMidiHost final : public AudioMidiHost {
 public:
  StandaloneAudioMidiHost(const clap_host_t* host, const clap_wrapper_standalone_features_t* features)
      : host_(host), features_(features) {}

  std::vector<AudioMidiRow> rows() const override;
  bool select(const AudioMidiRow& row, const AudioMidiOption& option, std::string& error) override;
  std::string error() const override { return error_; }

 private:
  std::vector<Endpoint> endpoints(uint32_t kind) const;
  bool status(clap_wrapper_standalone_audio_status_t& out) const;
  std::vector<AudioMidiRow> build_rows(std::string& output_id, std::string& input_id, bool& have_output,
                                       bool& have_input) const;

  const clap_host_t* host_ = nullptr;
  const clap_wrapper_standalone_features_t* features_ = nullptr;
  mutable std::string error_;
};

std::vector<Endpoint> StandaloneAudioMidiHost::endpoints(uint32_t kind) const {
  std::vector<Endpoint> out;
  if (features_ == nullptr || features_->count_endpoints == nullptr || features_->get_endpoint == nullptr)
    return out;
  const uint32_t count = features_->count_endpoints(host_, kind);
  out.reserve(count);
  for (uint32_t i = 0; i < count; ++i) {
    clap_wrapper_standalone_endpoint_t ep{};
    if (!features_->get_endpoint(host_, kind, i, &ep)) continue;
    out.push_back({text_of(ep.id), text_of(ep.name), ep.channel_count, ep.flags, i});
  }
  return out;
}

bool StandaloneAudioMidiHost::status(clap_wrapper_standalone_audio_status_t& out) const {
  out = {};
  if (features_ == nullptr || features_->get_audio_status == nullptr) return false;
  return features_->get_audio_status(host_, &out);
}

std::vector<AudioMidiRow> StandaloneAudioMidiHost::build_rows(std::string& output_id, std::string& input_id,
                                                              bool& have_output, bool& have_input) const {
  std::vector<AudioMidiRow> rows;
  clap_wrapper_standalone_audio_status_t st{};
  const bool have_status = status(st);
  if (have_status) error_ = st.last_error;
  have_output = false;
  have_input = false;

  if (features_->count_audio_apis != nullptr && features_->get_audio_api != nullptr) {
    const uint32_t count = features_->count_audio_apis(host_);
    if (count > 0) {
      AudioMidiRow row;
      row.key = "audio_api";
      row.kind = AudioMidiRowKind::Devices;
      row.label = "AUDIO API:";
      row.options.push_back({kNoneId, kNoneLabel});
      for (uint32_t i = 0; i < count; ++i) {
        clap_wrapper_standalone_audio_api_t api{};
        if (!features_->get_audio_api(host_, i, &api)) continue;
        const std::string id = text_of(api.id);
        const std::string name = text_of(api.name);
        row.options.push_back({id, name});
        if ((api.flags & CLAP_WRAPPER_STANDALONE_IS_BOUND) != 0) row.selected = id;
      }
      if (row.selected.empty()) row.selected = kNoneId;
      rows.push_back(std::move(row));
    }
  }

  const std::vector<Endpoint> outputs = endpoints(CLAP_WRAPPER_STANDALONE_AUDIO_OUTPUT);
  const std::vector<Endpoint> inputs = endpoints(CLAP_WRAPPER_STANDALONE_AUDIO_INPUT);

  auto add_device_row = [&](const char* key, const char* label, const std::vector<Endpoint>& list,
                            std::string& selected, bool& have) {
    if (list.empty()) return;
    AudioMidiRow row;
    row.key = key;
    row.kind = AudioMidiRowKind::Devices;
    row.label = label;
    row.options.push_back({kNoneId, kNoneLabel});
    for (const Endpoint& ep : list) {
      row.options.push_back({ep.id, ep.name});
      if ((ep.flags & CLAP_WRAPPER_STANDALONE_IS_BOUND) != 0) row.selected = ep.id;
    }
    if (row.selected.empty()) row.selected = kNoneId;
    selected = row.selected;
    have = true;
    rows.push_back(std::move(row));
  };

  add_device_row("output_device", "OUTPUT DEVICE:", outputs, output_id, have_output);
  add_device_row("input_device", "INPUT DEVICE:", inputs, input_id, have_input);

  auto add_channel_row = [&](const char* key, const char* label, const std::vector<Endpoint>& list,
                             const std::string& selected_id, uint32_t kind, uint32_t current_first) {
    if (features_->supports_channel_selection == nullptr || !features_->supports_channel_selection(host_) ||
        features_->get_endpoint_channel_name == nullptr)
      return;
    const Endpoint* endpoint = nullptr;
    for (const Endpoint& ep : list)
      if (ep.id == selected_id) endpoint = &ep;
    if (endpoint == nullptr || endpoint->channels == 0) return;
    AudioMidiRow row;
    row.key = key;
    row.kind = AudioMidiRowKind::Channels;
    row.label = label;
    for (uint32_t first = 0; first < endpoint->channels; first += 2) {
      const uint32_t count = first + 1 < endpoint->channels ? 2 : 1;
      std::string label_text;
      for (uint32_t c = 0; c < count; ++c) {
        char name[CLAP_NAME_SIZE] = {};
        if (!features_->get_endpoint_channel_name(host_, kind, endpoint->index, first + c, name)) continue;
        if (!label_text.empty()) label_text += " + ";
        label_text += name;
      }
      if (label_text.empty()) label_text = std::to_string(first);
      const std::string id = std::to_string(first);
      row.options.push_back({id, label_text});
      if (first == current_first) row.selected = id;
    }
    if (!row.options.empty()) {
      if (row.selected.empty()) row.selected = row.options.front().id;
      rows.push_back(std::move(row));
    }
  };

  if (have_output)
    add_channel_row("output_channels", "OUTPUT CHANNELS:", outputs, output_id, CLAP_WRAPPER_STANDALONE_AUDIO_OUTPUT,
                    have_status && st.running ? st.output_first_channel : 0);
  if (have_input)
    add_channel_row("input_channels", "INPUT CHANNELS:", inputs, input_id, CLAP_WRAPPER_STANDALONE_AUDIO_INPUT,
                    have_status && st.running ? st.input_first_channel : 0);

  const char* output_arg = have_output && !output_id.empty() ? output_id.c_str() : nullptr;
  const char* input_arg = have_input && !input_id.empty() ? input_id.c_str() : nullptr;

  if (features_->count_sample_rates != nullptr && features_->get_sample_rate != nullptr) {
    const uint32_t count = features_->count_sample_rates(host_, output_arg, input_arg);
    AudioMidiRow row;
    row.key = "sample_rate";
    row.kind = AudioMidiRowKind::Rates;
    row.label = "SAMPLE RATE:";
    for (uint32_t i = 0; i < count; ++i) {
      const uint32_t rate = features_->get_sample_rate(host_, i);
      if (rate == 0) continue;
      row.options.push_back({std::to_string(rate), std::to_string(rate) + " HZ"});
    }
    if (!row.options.empty()) {
      if (have_status && st.running) {
        const std::string current = std::to_string(st.sample_rate);
        for (const AudioMidiOption& opt : row.options)
          if (opt.id == current) row.selected = opt.id;
      }
      if (row.selected.empty()) row.selected = row.options.front().id;
      rows.push_back(std::move(row));
    }
  }

  if (features_->count_buffer_sizes != nullptr && features_->get_buffer_size != nullptr) {
    const uint32_t count = features_->count_buffer_sizes(host_, output_arg, input_arg);
    AudioMidiRow row;
    row.key = "buffer_size";
    row.kind = AudioMidiRowKind::BufferSizes;
    row.label = "BUFFER SIZE:";
    for (uint32_t i = 0; i < count; ++i) {
      const uint32_t size = features_->get_buffer_size(host_, i);
      if (size == 0) continue;
      row.options.push_back({std::to_string(size), std::to_string(size) + " FRAMES"});
    }
    if (!row.options.empty()) {
      if (have_status && st.running) {
        const std::string current = std::to_string(st.buffer_size);
        for (const AudioMidiOption& opt : row.options)
          if (opt.id == current) row.selected = opt.id;
      }
      if (row.selected.empty()) row.selected = row.options.front().id;
      rows.push_back(std::move(row));
    }
  }

  const std::vector<Endpoint> midi_inputs = endpoints(CLAP_WRAPPER_STANDALONE_MIDI_INPUT);
  if (!midi_inputs.empty()) {
    AudioMidiRow row;
    row.key = "midi_input";
    row.kind = AudioMidiRowKind::MidiInputs;
    row.label = "MIDI INPUT:";
    row.options.push_back({kNoneId, kNoneLabel});
    int bound_count = 0;
    std::string single_bound;
    for (const Endpoint& ep : midi_inputs) {
      row.options.push_back({ep.id, ep.name});
      if ((ep.flags & CLAP_WRAPPER_STANDALONE_IS_BOUND) != 0) {
        ++bound_count;
        single_bound = ep.id;
      }
    }
    if (bound_count > 1) {
      const std::string label = bound_count == int(midi_inputs.size())
                                    ? std::string("ALL")
                                    : std::to_string(bound_count) + " BOUND";
      row.options.insert(row.options.begin() + 1, {kMultiMidiId, label});
      row.selected = kMultiMidiId;
    } else if (bound_count == 1) {
      row.selected = single_bound;
    } else {
      row.selected = kNoneId;
    }
    rows.push_back(std::move(row));
  }

  if (!have_output && !have_input && error_.empty()) error_ = "No audio device available";
  return rows;
}

std::vector<AudioMidiRow> StandaloneAudioMidiHost::rows() const {
  std::string output_id, input_id;
  bool have_output = false, have_input = false;
  return build_rows(output_id, input_id, have_output, have_input);
}

bool StandaloneAudioMidiHost::select(const AudioMidiRow& row, const AudioMidiOption& option, std::string& error) {
  if (host_ == nullptr || features_ == nullptr) {
    error = "Standalone host unavailable";
    return false;
  }
  if (row.key == "midi_input") {
    if (features_->request_midi_bindings == nullptr) {
      error = "MIDI binding is not supported";
      error_ = error;
      return false;
    }
    bool ok = false;
    if (option.id == kNoneId) {
      ok = features_->request_midi_bindings(host_, CLAP_WRAPPER_STANDALONE_MIDI_INPUT, nullptr, 0, false);
    } else if (option.id == kMultiMidiId) {
      const std::vector<Endpoint> inputs = endpoints(CLAP_WRAPPER_STANDALONE_MIDI_INPUT);
      std::vector<std::string> bound;
      for (const Endpoint& ep : inputs)
        if ((ep.flags & CLAP_WRAPPER_STANDALONE_IS_BOUND) != 0) bound.push_back(ep.id);
      if (bound.size() == inputs.size() && !inputs.empty()) {
        ok = features_->request_midi_bindings(host_, CLAP_WRAPPER_STANDALONE_MIDI_INPUT, nullptr, 0, true);
      } else {
        std::vector<const char*> ids;
        ids.reserve(bound.size());
        for (const std::string& id : bound) ids.push_back(id.c_str());
        ok = features_->request_midi_bindings(host_, CLAP_WRAPPER_STANDALONE_MIDI_INPUT, ids.data(),
                                              uint32_t(ids.size()), false);
      }
    } else {
      const char* ids[1] = {option.id.c_str()};
      ok = features_->request_midi_bindings(host_, CLAP_WRAPPER_STANDALONE_MIDI_INPUT, ids, 1, false);
    }
    if (!ok) {
      error = "MIDI binding request failed";
      error_ = error;
      return false;
    }
    error_.clear();
    return true;
  }
  if (features_->request_audio_config == nullptr) {
    error = "Audio configuration is not supported";
    error_ = error;
    return false;
  }
  std::string output_id, input_id;
  bool have_output = false, have_input = false;
  const std::vector<AudioMidiRow> current_rows = build_rows(output_id, input_id, have_output, have_input);
  (void)current_rows;
  clap_wrapper_standalone_audio_status_t st{};
  const bool have_status = status(st);
  clap_wrapper_standalone_audio_config_t cfg{};
  if (row.key == "audio_api") cfg.api_id = option.id == kNoneId ? nullptr : option.id.c_str();
  if (row.key == "input_device") {
    cfg.input_id = option.id == kNoneId ? nullptr : option.id.c_str();
  } else {
    cfg.input_id = have_input && !input_id.empty() ? input_id.c_str() : nullptr;
  }
  if (row.key == "output_device") {
    cfg.output_id = option.id == kNoneId ? nullptr : option.id.c_str();
  } else {
    cfg.output_id = have_output && !output_id.empty() ? output_id.c_str() : nullptr;
  }
  cfg.sample_rate = have_status && st.running ? st.sample_rate : 0;
  cfg.buffer_size = have_status && st.running ? st.buffer_size : 0;
  cfg.input_first_channel = have_status && st.running ? st.input_first_channel : 0;
  cfg.output_first_channel = have_status && st.running ? st.output_first_channel : 0;
  auto numeric = [&](uint32_t& out, const char* what) {
    if (parse_u32(option.id, out)) return true;
    error = std::string("Invalid ") + what + " selection";
    error_ = error;
    return false;
  };
  if (row.key == "sample_rate" && !numeric(cfg.sample_rate, "sample rate")) return false;
  if (row.key == "buffer_size" && !numeric(cfg.buffer_size, "buffer size")) return false;
  if (row.key == "input_channels" && !numeric(cfg.input_first_channel, "input channel")) return false;
  if (row.key == "output_channels" && !numeric(cfg.output_first_channel, "output channel")) return false;
  if (!features_->request_audio_config(host_, &cfg)) {
    error = "Audio configuration request failed";
    error_ = error;
    return false;
  }
  error_.clear();
  return true;
}

}

std::unique_ptr<AudioMidiHost> make_standalone_audio_midi_host(const clap_host* host) {
  if (host == nullptr || host->get_extension == nullptr) return nullptr;
  auto* features = static_cast<const clap_wrapper_standalone_features_t*>(
      host->get_extension(host, CLAP_WRAPPER_STANDALONE_FEATURES));
  if (features == nullptr) return nullptr;
  return std::make_unique<StandaloneAudioMidiHost>(host, features);
}

}
