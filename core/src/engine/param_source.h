// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/module.h>
#include <pmo/param_map.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace pmo {

class ParamSource {
 public:
  ParamSource(const ParamInfo& info, float value, int block, int ramp_frames)
      : info_(&info),
        map_(double(info.min), double(info.max), info.curve),
        ramp_frames_(ramp_frames),
        block_(block) {
    initial_ = in_range(value);
    initial_slot_ = slot_from_param(info, initial_);
    configure(1, block, false);
  }

  void configure(int groups, int block, bool per_voice) {
    groups_ = groups;
    block_ = block;
    per_voice_ = per_voice;
    frames_.assign(size_t(groups) * size_t(block), f4(initial_));
    LaneState fresh;
    fresh.value = fresh.from = fresh.target = initial_;
    lanes_.assign(size_t(groups) * kLanes, fresh);
  }

  const ParamInfo& info() const { return *info_; }
  float initial_value() const { return initial_; }
  float initial_slot() const { return initial_slot_; }
  float value_at_slot(float slot) const {
    if (slot == initial_slot_ && info_->curve.kind != Curve::Kind::Linear) return initial_;
    return param_from_slot(*info_, map_, slot);
  }
  void take_live_state_from(ParamSource& other) {
    if (frames_.size() == other.frames_.size())
      std::copy(other.frames_.begin(), other.frames_.end(), frames_.begin());
    if (lanes_.size() == other.lanes_.size())
      std::copy(other.lanes_.begin(), other.lanes_.end(), lanes_.begin());
  }
  bool per_voice() const { return per_voice_; }
  uint32_t module() const { return module_; }
  int index() const { return index_; }
  void identify(uint32_t module, int index) {
    module_ = module;
    index_ = index;
  }
  const f4* frames(int group = 0) const { return frames_.data() + size_t(group) * size_t(block_); }

  float current_choice() const { return lanes_.empty() ? initial_ : lanes_[0].value; }
  bool has_pending_choice() const { return pending_choice_; }

  float finish_choice() {
    if (pending_choice_) {
      for (LaneState& s : lanes_)
        if (s.has_next_choice) jump_state(s, s.next_choice);
      pending_choice_ = false;
    }
    return current_choice();
  }

  void set_all(float value, int frame, bool at_block_start) {
    if (std::isnan(value)) return;
    const float v = in_range(value);
    for (size_t lane = 0; lane < lanes_.size(); ++lane) set_lane_value(lane, v, frame, at_block_start);
  }

  void set_lane(int lane, float value, int frame, bool at_block_start) {
    if (std::isnan(value)) return;
    if (!per_voice_) {
      set_all(value, frame, at_block_start);
      return;
    }
    if (lane < 0 || size_t(lane) >= lanes_.size()) return;
    set_lane_value(size_t(lane), in_range(value), frame, at_block_start);
  }

  void jump_lane(int lane, float value) {
    if (std::isnan(value)) return;
    if (!per_voice_) {
      const float v = in_range(value);
      for (int l = 0; l < kLanes; ++l) jump_state(lanes_[size_t(l)], v);
      return;
    }
    if (lane < 0 || size_t(lane) >= lanes_.size()) return;
    jump_state(lanes_[size_t(lane)], in_range(value));
  }

  LaneBits finish_block(int group) {
    LaneBits steady = 0;
    for (int l = 0; l < kLanes; ++l) {
      const size_t idx = size_t(group) * kLanes + size_t(l);
      LaneState& s = lanes_[idx];
      write_lane_to(int(idx), block_);
      const bool is_steady = !s.ramped && !s.jumped;
      if (is_steady) steady = LaneBits(steady | (1u << l));
      s.ramped = false;
      s.jumped = false;
      s.written = 0;
      if (s.has_next_choice) jump_state(s, s.next_choice);
    }
    return steady;
  }

  LaneBits finish_block_hidden(int group) {
    for (int l = 0; l < kLanes; ++l) {
      LaneState& s = lanes_[size_t(group) * kLanes + size_t(l)];
      for (; s.written < block_ && s.remaining > 0; ++s.written) {
        --s.remaining;
        const double done = double(ramp_frames_ - s.remaining) / double(ramp_frames_);
        s.value = s.remaining == 0 ? s.target
                                   : float(double(s.from) + (double(s.target) - double(s.from)) * done);
      }
      if (s.written < block_) s.written = block_;
      s.ramped = false;
      s.jumped = false;
      s.written = 0;
      if (s.has_next_choice) jump_state(s, s.next_choice);
    }
    return 0;
  }

 private:
  struct LaneState {
    float value = 0.0f;
    float from = 0.0f;
    float target = 0.0f;
    float next_choice = 0.0f;
    int remaining = 0;
    int written = 0;
    bool ramped = false;
    bool jumped = false;
    bool has_next_choice = false;
  };

  float in_range(float value) const {
    value = std::clamp(value, info_->min, info_->max);
    return info_->unit == Unit::Choice ? std::floor(value + 0.5f) : value;
  }

  void set_lane_value(size_t lane, float value, int frame, bool at_block_start) {
    if (info_->unit == Unit::Choice)
      set_lane_choice(lane, value, at_block_start);
    else if (info_->jump)
      set_lane_jump(lane, value, frame);
    else
      set_lane_ramp(lane, value, frame);
  }

  void set_lane_choice(size_t lane, float value, bool at_block_start) {
    LaneState& s = lanes_[lane];
    if (at_block_start) {
      pending_choice_ = false;
      jump_state(s, value);
    } else {
      s.next_choice = value;
      s.has_next_choice = true;
      pending_choice_ = true;
    }
  }

  void jump_state(LaneState& s, float value) {
    s.has_next_choice = false;
    if (value == s.value && s.remaining == 0) return;
    s.value = s.from = s.target = value;
    s.remaining = 0;
    s.jumped = true;
    s.written = 0;
  }

  void set_lane_jump(size_t lane, float v, int frame) {
    LaneState& s = lanes_[lane];
    if (s.remaining == 0 && s.target == v) return;
    write_lane_to(int(lane), frame);
    s.value = s.from = s.target = v;
    s.remaining = 0;
    s.jumped = true;
  }

  void set_lane_ramp(size_t lane, float v, int frame) {
    LaneState& s = lanes_[lane];
    if (s.remaining == 0 && s.target == v) return;
    write_lane_to(int(lane), frame);
    s.from = s.value;
    s.target = v;
    s.remaining = ramp_frames_;
  }

  void write_component(int lane, int frame, float v) {
    const int group = lane / kLanes;
    const int local = lane % kLanes;
    f4& cell = frames_[size_t(group) * size_t(block_) + size_t(frame)];
    float t[4];
    cell.store(t);
    t[local] = v;
    cell = f4::load(t);
  }

  void write_lane_to(int lane, int end) {
    LaneState& s = lanes_[size_t(lane)];
    end = std::clamp(end, 0, block_);
    for (; s.written < end && s.remaining > 0; ++s.written) {
      --s.remaining;
      const double done = double(ramp_frames_ - s.remaining) / double(ramp_frames_);
      s.value = s.remaining == 0 ? s.target : float(double(s.from) + (double(s.target) - double(s.from)) * done);
      write_component(lane, s.written, s.value);
      s.ramped = true;
    }
    if (s.written < end) {
      for (int i = s.written; i < end; ++i) write_component(lane, i, s.value);
      s.written = end;
    }
  }

  const ParamInfo* info_;
  CurveMap map_;
  int ramp_frames_ = 1;
  int block_ = 1;
  int groups_ = 1;
  bool per_voice_ = false;
  float initial_ = 0.0f;
  float initial_slot_ = 0.0f;
  bool pending_choice_ = false;
  uint32_t module_ = 0;
  int index_ = 0;
  std::vector<f4> frames_;
  std::vector<LaneState> lanes_;
};

}
