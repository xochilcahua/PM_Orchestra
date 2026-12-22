// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/registry.h>

#include <nlohmann/json.hpp>

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pmo {

inline constexpr int kMaxPolyphony = 128;
inline constexpr int kControlSlots = 64;
inline constexpr int kMaxPatchDepth = 100;

enum class NotePriority : uint8_t { Last, Low, High };
enum class RateClass : uint8_t { Eco, Normal, High };

struct PatchSettings {
  int polyphony = 8;
  bool mono = false;
  bool legato = false;
  double glide_time = 0.0;
  NotePriority note_priority = NotePriority::Last;
  RateClass rate_class = RateClass::Normal;
  int block_size = 16;
  uint64_t seed = 0;
  bool safety_limiter = true;
  Json unknown = Json::object();
};

struct PatchModule {
  uint32_t id = 0;
  std::string type;
  std::map<std::string, double> params;
  std::optional<Json> data;
  std::array<double, 2> pos{};
  Json unknown_params = Json::object();
  Json unknown = Json::object();
};

struct CableSource {
  uint32_t module = 0;
  std::string outlet;
  Json unknown = Json::object();
};

struct CableTarget {
  uint32_t module = 0;
  std::string inlet, param;
  Json unknown = Json::object();
};

struct PatchCable {
  CableSource from;
  CableTarget to;
  double amount = 1.0;
  Json unknown = Json::object();
};

struct ExposedControl {
  uint32_t module = 0;
  std::string param, label;
  int slot = 0;
  Json unknown = Json::object();
};

struct Patch {
  PatchSettings settings;
  std::vector<PatchModule> modules;
  std::vector<PatchCable> cables;
  std::vector<ExposedControl> exposed;
  Json unknown = Json::object();
};

struct LoadResult {
  bool ok = false;
  std::string error;
};

LoadResult load_patch(std::string_view text, const Registry& registry, Patch& patch, float sample_rate = 48000.0f);

std::string save_patch(const Patch& patch);

}
