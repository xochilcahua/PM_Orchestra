// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/module.h>
#include <pmo/module_instance.h>
#include <pmo/rng.h>

#include <array>
#include <memory>

namespace {

struct OneRealLane {
  enum Out { kOut };
  static constexpr std::span<const pmo::PortInfo> inlets{};
  static constexpr pmo::PortInfo outlets[] = {{"out", "Out"}};
  static constexpr std::span<const pmo::ParamInfo> params{};
  static constexpr pmo::ModuleInfo info = {"t9_round2_one_real_lane", "One real Lane", inlets, outlets, params};

  void prepare(const pmo::Setup&) { state_ = 0.0f; }
  void reset() { state_ = 0.0f; }
  void process(const pmo::LaneIo& io) {
    state_ += 1.0f;
    for (int i = 0; i < io.frames; ++i) io.out(kOut)[i] = state_;
  }

  float state_ = 0.0f;
};

}

TEST_CASE("module_api_round2_lanes: active bits beyond a scalar Module's Lane count produce zero outputs") {
  constexpr int frames = 8;
  const pmo::RegistryEntry entry = pmo::entry_of<OneRealLane>();
  std::unique_ptr<pmo::ModuleInstance> instance = entry.make(1);
  REQUIRE(instance != nullptr);
  instance->prepare(pmo::Setup{48000.0f, frames});

  std::array<pmo::f4, frames> storage;
  storage.fill(pmo::f4(-99.0f));
  std::array<pmo::f4*, 1> outlets{storage.data()};
  pmo::Rng rngs[pmo::kLanes];
  pmo::Transport transport;
  pmo::GroupSignals signals;
  signals.frames = frames;
  signals.outlets = outlets.data();
  signals.rngs = rngs;
  signals.transport = &transport;

  instance->process(0, 0b1111, signals);

  for (int i = 0; i < frames; ++i) {
    float lane[pmo::kLanes];
    storage[size_t(i)].store(lane);
    CAPTURE(i);
    CHECK(lane[0] == 1.0f);
    CHECK(lane[1] == 0.0f);
    CHECK(lane[2] == 0.0f);
    CHECK(lane[3] == 0.0f);
  }
}
