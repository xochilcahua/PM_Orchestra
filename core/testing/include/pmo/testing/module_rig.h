// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/module.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace pmo::testing {

using LaneSignals = std::vector<std::vector<float>>;

struct RigConfig {
  int lanes = 1;
  int block = 16;
  float sample_rate = 48000.0f;
  uint64_t seed = 0;
  uint32_t module_id = 0;
};

struct RigResult {
  int lanes = 0;
  int frames = 0;
  std::vector<LaneSignals> outlets;
  float sample_rate = 0.0f;

  bool write_wav(const std::string& path, int outlet) const;
};

class ModuleRig {
 public:
  template <class M>
  static ModuleRig of(const RigConfig& config = {}) {
    return ModuleRig(entry_of<M>(), config);
  }
  ModuleRig(const RegistryEntry& entry, const RigConfig& config);

  void set_inlet(int inlet, const LaneSignals& signal);
  void set_param(int param, const LaneSignals& signal);
  void set_transport(std::function<Transport(int block)> transport);
  void set_data(std::string_view json);

  RigResult run(int frames);

  double bench(double seconds);

  int max_silent_frames() const;

 private:
  struct Stream {
    std::vector<f4> samples;
    int frames = 0;
    std::vector<LaneBits> steady;
  };

  Stream make_stream(const LaneSignals& signal, float fill, const std::string& what) const;
  void render(int frames, RigResult* result);

  RegistryEntry entry_;
  RigConfig config_;
  int groups_;
  std::unique_ptr<ModuleInstance> instance_;
  std::vector<Stream> inlets_, params_;
  std::unique_ptr<bool[]> connected_;
  std::vector<std::vector<f4>> outlets_;
  std::vector<Rng> rngs_;
  std::vector<int> structural_;
  std::function<Transport(int)> transport_;
  std::shared_ptr<const void> data_;
};

}
