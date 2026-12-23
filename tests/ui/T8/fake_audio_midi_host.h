// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <settings/app_settings.h>

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace t8test {

class FakeAudioMidiHost : public pmo::ui::AudioMidiHost {
 public:
  FakeAudioMidiHost() { reset(); }

  void reset() {
    rows_.clear();
    error_.clear();
    fail_key_.clear();
    fail_error_.clear();
    last_key_.clear();
    last_option_.clear();
    select_calls_ = 0;
    rows_.push_back({"fake_output", pmo::ui::AudioMidiRowKind::Devices, "FAKE OUTPUT:",
                     {{"fake_out_1", "FAKE OUT ONE"}, {"fake_out_2", "FAKE OUT TWO"}}, "fake_out_1"});
    rows_.push_back({"fake_input", pmo::ui::AudioMidiRowKind::Devices, "FAKE INPUT:",
                     {{"fake_in_1", "FAKE IN ONE"}, {"fake_in_2", "FAKE IN TWO"}}, "fake_in_1"});
    rows_.push_back({"fake_channels", pmo::ui::AudioMidiRowKind::Channels, "FAKE CHANNELS:",
                     {{"0", "FAKE CHANNEL A"}, {"1", "FAKE CHANNEL B"}}, "0"});
    rows_.push_back({"fake_rate", pmo::ui::AudioMidiRowKind::Rates, "FAKE RATE:",
                     {{"11111", "11111 FAKE HZ"}, {"22222", "22222 FAKE HZ"}}, "11111"});
    rows_.push_back({"fake_buffer", pmo::ui::AudioMidiRowKind::BufferSizes, "FAKE BUFFER:",
                     {{"64", "64 FAKE FRAMES"}, {"128", "128 FAKE FRAMES"}}, "64"});
    rows_.push_back({"fake_midi", pmo::ui::AudioMidiRowKind::MidiInputs, "FAKE MIDI IN:",
                     {{"fake_midi_1", "FAKE MIDI PORT ONE"}, {"fake_midi_2", "FAKE MIDI PORT TWO"}},
                     "fake_midi_1"});
  }

  void set_no_device() {
    rows_.clear();
    rows_.push_back({"fake_midi", pmo::ui::AudioMidiRowKind::MidiInputs, "FAKE MIDI IN:",
                     {{"fake_midi_1", "FAKE MIDI PORT ONE"}}, "fake_midi_1"});
    error_ = "FAKE NO DEVICE ERROR";
  }

  void fail_select(std::string_view key, std::string_view message) {
    fail_key_ = std::string(key);
    fail_error_ = std::string(message);
  }

  void clear_failure() {
    fail_key_.clear();
    fail_error_.clear();
  }

  std::vector<pmo::ui::AudioMidiRow> rows() const override { return rows_; }

  bool select(const pmo::ui::AudioMidiRow& row, const pmo::ui::AudioMidiOption& option,
              std::string& error) override {
    ++select_calls_;
    last_key_ = row.key;
    last_option_ = option.id;
    if (row.key == fail_key_) {
      error = fail_error_;
      error_ = fail_error_;
      return false;
    }
    for (pmo::ui::AudioMidiRow& r : rows_) {
      if (r.key == row.key) {
        r.selected = option.id;
        break;
      }
    }
    error_.clear();
    return true;
  }

  std::string error() const override { return error_; }

  void set_error(std::string message) { error_ = std::move(message); }

  int select_calls() const { return select_calls_; }
  const std::string& last_key() const { return last_key_; }
  const std::string& last_option() const { return last_option_; }
  const std::vector<pmo::ui::AudioMidiRow>& current_rows() const { return rows_; }

 private:
  std::vector<pmo::ui::AudioMidiRow> rows_;
  std::string error_;
  std::string fail_key_;
  std::string fail_error_;
  std::string last_key_;
  std::string last_option_;
  int select_calls_ = 0;
};

}
