// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

namespace pmo {

class MidiMpeState {
 public:
  MidiMpeState() { reset(false); }

  void reset(bool mpe_enabled) {
    mpe_ = mpe_enabled;
    members_ = 15;
    for (auto& row : data_) row.fill(RpnData{});
    selected_.fill(-1);
    rpn_msb_.fill(127);
    rpn_lsb_.fill(127);
    selection_kind_.fill(0);
    bend_.fill(0.0);
    bend_norm_.fill(0.0);
    for (int c = 0; c < kChannels; ++c) {
      range_[size_t(c)] = 2.0;
      store_rpn_data(c, 0, 2, 0);
    }
    if (mpe_) {
      for (int c = 1; c < kChannels; ++c) {
        range_[size_t(c)] = 48.0;
        store_rpn_data(c, 0, 48, 0);
      }
    }
  }

  void enable_mpe() {
    mpe_ = true;
    members_ = 15;
    reset_ranges_and_data();
  }

  bool mpe_enabled() const { return mpe_; }
  int member_channels() const { return members_; }

  bool is_member(int channel) const {
    return mpe_ && channel > 0 && channel <= members_;
  }

  bool handle_control_change(int channel, int cc, int value) {
    if (channel < 0 || channel >= kChannels || cc < 0 || cc > 127 || value < 0 || value > 127)
      return false;
    const size_t ch = size_t(channel);
    if (cc == 101) {
      rpn_msb_[ch] = uint8_t(value);
      selection_kind_[ch] = 1;
      update_selection(channel);
      return false;
    }
    if (cc == 100) {
      rpn_lsb_[ch] = uint8_t(value);
      selection_kind_[ch] = 1;
      update_selection(channel);
      return false;
    }
    if (cc == 99 || cc == 98) {
      selection_kind_[ch] = 2;
      update_selection(channel);
      return false;
    }
    if (cc != 6 && cc != 38) return false;
    const int rpn = selected_[ch];
    if (rpn < 0) return false;
    RpnData& data = data_slot(channel, uint16_t(rpn));
    if (cc == 6) {
      data.msb = uint8_t(value);
      data.lsb = 0;
    } else {
      data.lsb = uint8_t(value);
    }
    if (rpn == 0) {
      apply_rpn0(channel, data.msb, data.lsb);
      return true;
    }
    if (rpn == 6) {
      if (mpe_ && channel == 0 && cc == 6) {
        apply_rpn6(value);
        return true;
      }
    }
    return false;
  }

  bool handle_pitch_bend(int channel, int raw14) {
    if (channel < 0 || channel >= kChannels) return false;
    const int raw = std::clamp(raw14, 0, 16383);
    const size_t ch = size_t(channel);
    bend_norm_[ch] = double(raw - 8192) / 8192.0;
    bend_[ch] = bend_norm_[ch] * range_[ch];
    return true;
  }

  double bend_range(int channel) const {
    if (channel < 0 || channel >= kChannels) return 0.0;
    return range_[size_t(channel)];
  }

  double bend_normalized(int channel) const {
    if (channel < 0 || channel >= kChannels) return 0.0;
    return bend_norm_[size_t(channel)];
  }

  double total_bend_normalized(int channel) const {
    if (channel < 0 || channel >= kChannels) return 0.0;
    double total = bend_norm_[size_t(channel)];
    if (is_member(channel)) total += bend_norm_[0];
    return std::clamp(total, -1.0, 1.0);
  }

  void set_bend_normalized(int channel, double value) {
    if (channel < 0 || channel >= kChannels) return;
    const size_t ch = size_t(channel);
    bend_norm_[ch] = std::clamp(value, -1.0, 1.0);
    bend_[ch] = bend_norm_[ch] * range_[ch];
  }

  void reset_controllers(int channel) {
    if (channel < 0 || channel >= kChannels) return;
    bend_norm_[size_t(channel)] = 0.0;
    bend_[size_t(channel)] = 0.0;
  }

  double bend(int channel) const {
    if (channel < 0 || channel >= kChannels) return 0.0;
    return bend_[size_t(channel)];
  }

  double tuning(int channel) const {
    if (channel < 0 || channel >= kChannels) return 0.0;
    double total = bend_[size_t(channel)];
    if (is_member(channel)) total += bend_[0];
    return total;
  }

 private:
  static constexpr int kChannels = 16;
  static constexpr int kDataSlots = 16;

  struct RpnData {
    uint16_t rpn = 0xFFFF;
    uint8_t msb = 0;
    uint8_t lsb = 0;
  };

  void update_selection(int channel) {
    const size_t ch = size_t(channel);
    if (selection_kind_[ch] != 1) {
      selected_[ch] = -1;
      return;
    }
    if (rpn_msb_[ch] == 127 && rpn_lsb_[ch] == 127) {
      selected_[ch] = -1;
      return;
    }
    selected_[ch] = (int(rpn_msb_[ch]) << 7) | int(rpn_lsb_[ch]);
  }

  RpnData& data_slot(int channel, uint16_t rpn) {
    auto& row = data_[size_t(channel)];
    for (RpnData& d : row)
      if (d.rpn == rpn) return d;
    for (RpnData& d : row)
      if (d.rpn == 0xFFFF) {
        d.rpn = rpn;
        d.msb = 0;
        d.lsb = 0;
        return d;
      }
    RpnData& d = row.back();
    d.rpn = rpn;
    d.msb = 0;
    d.lsb = 0;
    return d;
  }

  void store_rpn_data(int channel, uint16_t rpn, uint8_t msb, uint8_t lsb) {
    RpnData& d = data_slot(channel, rpn);
    d.msb = msb;
    d.lsb = lsb;
  }

  void recompute_bend(int channel) {
    const size_t ch = size_t(channel);
    bend_[ch] = bend_norm_[ch] * range_[ch];
  }

  void reset_ranges_and_data() {
    for (int c = 0; c < kChannels; ++c) {
      range_[size_t(c)] = 2.0;
      store_rpn_data(c, 0, 2, 0);
      recompute_bend(c);
    }
    for (int c = 1; c < kChannels; ++c) {
      if (!is_member(c)) continue;
      range_[size_t(c)] = 48.0;
      store_rpn_data(c, 0, 48, 0);
      recompute_bend(c);
    }
  }

  void apply_rpn0(int channel, uint8_t msb, uint8_t lsb) {
    const double value = double(msb) + double(lsb) / 100.0;
    if (is_member(channel)) {
      for (int c = 1; c < kChannels; ++c) {
        if (!is_member(c)) continue;
        range_[size_t(c)] = value;
        store_rpn_data(c, 0, msb, lsb);
        recompute_bend(c);
      }
      return;
    }
    range_[size_t(channel)] = value;
    recompute_bend(channel);
  }

  void apply_rpn6(int value) {
    members_ = std::clamp(value, 0, 15);
    reset_ranges_and_data();
  }

  std::array<std::array<RpnData, kDataSlots>, kChannels> data_{};
  std::array<int, kChannels> selected_{};
  std::array<uint8_t, kChannels> rpn_msb_{};
  std::array<uint8_t, kChannels> rpn_lsb_{};
  std::array<uint8_t, kChannels> selection_kind_{};
  std::array<double, kChannels> bend_{};
  std::array<double, kChannels> bend_norm_{};
  std::array<double, kChannels> range_{};
  bool mpe_ = false;
  int members_ = 15;
};

}
