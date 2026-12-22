// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/t38.h"

#include <pmo/module.h>

#include <nlohmann/json.hpp>

#include <memory>
#include <stdexcept>

namespace t38 {
using namespace pmo;

struct State {
  enum In { kIn };
  enum Param { kGain };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ParamInfo params[] = {{"gain", "Gain", 0.0f, 2.0f, 1.0f}};
  static constexpr ModuleInfo info = {"t38_state", "State Probe", inlets, outlets, params};

  struct Data {
    float add = 0.0f;
  };

  State() { live.fetch_add(1, std::memory_order_relaxed); }
  State(const State& other) : state_(other.state_) {
    live.fetch_add(1, std::memory_order_relaxed);
  }
  State(State&& other) noexcept : state_(other.state_) {
    live.fetch_add(1, std::memory_order_relaxed);
  }
  ~State() { live.fetch_sub(1, std::memory_order_relaxed); }
  State& operator=(const State& other) {
    state_ = other.state_;
    return *this;
  }
  State& operator=(State&& other) noexcept {
    state_ = other.state_;
    return *this;
  }

  static std::shared_ptr<const Data> load(const Json& j, const Setup&) {
    loads.fetch_add(1, std::memory_order_relaxed);
    if (!j.is_number()) throw std::runtime_error("a number is needed");
    const float value = j.get<float>();
    last_data.store(value, std::memory_order_relaxed);
    return std::make_shared<const Data>(Data{value});
  }

  void prepare(const Setup&) { prepares.fetch_add(1, std::memory_order_relaxed); }
  void reset() {
    resets.fetch_add(1, std::memory_order_relaxed);
    state_ = 0.0f;
  }
  void process(const LaneIo& io) {
    const float* in = io.in(kIn);
    const float* gain = io.param(kGain);
    float* out = io.out(kOut);
    const Data* data = io.data<Data>();
    const float add = data ? data->add : 0.0f;
    for (int i = 0; i < io.frames; ++i) {
      state_ = 0.5f * state_ + in[i] * gain[i];
      out[i] = state_ + add;
    }
  }

 private:
  float state_ = 0.0f;
};
PMO_MODULE(State);

}
