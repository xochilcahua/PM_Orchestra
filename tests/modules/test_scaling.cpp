// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/denormals.h>
#include <pmo/module_instance.h>
#include <pmo/registry.h>
#include <pmo/rng.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "conformance.h"

#if defined(__APPLE__)
#include <malloc/malloc.h>
#endif

namespace scaling_alloc {
inline bool active = false;
inline long bytes_allocated = 0;
inline long bytes_deallocated = 0;
}

namespace {

struct alignas(16) AllocHeader {
  void* raw;
  std::size_t size;
};

void* raw_malloc(std::size_t n) {
#if defined(__APPLE__)
  return malloc_zone_malloc(malloc_default_zone(), n != 0 ? n : 1);
#else
  return std::malloc(n != 0 ? n : 1);
#endif
}

void raw_free(void* p) {
  if (p == nullptr) return;
#if defined(__APPLE__)
  malloc_zone_t* zone = malloc_zone_from_ptr(p);
  if (zone != nullptr) malloc_zone_free(zone, p);
#else
  std::free(p);
#endif
}

void* probe_allocate(std::size_t n, std::size_t align) {
  if (n == 0) n = 1;
  align = std::max<std::size_t>(align, alignof(AllocHeader));
  const std::size_t total = n + sizeof(AllocHeader) + align;
  void* raw = raw_malloc(total);
  if (raw == nullptr) throw std::bad_alloc();
  const uintptr_t start = reinterpret_cast<uintptr_t>(raw) + sizeof(AllocHeader);
  const uintptr_t aligned = (start + align - 1) & ~uintptr_t(align - 1);
  AllocHeader* header = reinterpret_cast<AllocHeader*>(aligned - sizeof(AllocHeader));
  header->raw = raw;
  header->size = n;
  if (scaling_alloc::active) scaling_alloc::bytes_allocated += long(n);
  return reinterpret_cast<void*>(aligned);
}

void probe_release(void* p) noexcept {
  if (p == nullptr) return;
  AllocHeader* header =
      reinterpret_cast<AllocHeader*>(reinterpret_cast<uintptr_t>(p) - sizeof(AllocHeader));
  if (scaling_alloc::active) scaling_alloc::bytes_deallocated += long(header->size);
  raw_free(header->raw);
}

}

void* operator new(std::size_t n) { return probe_allocate(n, __STDCPP_DEFAULT_NEW_ALIGNMENT__); }
void* operator new[](std::size_t n) { return probe_allocate(n, __STDCPP_DEFAULT_NEW_ALIGNMENT__); }
void* operator new(std::size_t n, std::align_val_t a) { return probe_allocate(n, std::size_t(a)); }
void* operator new[](std::size_t n, std::align_val_t a) { return probe_allocate(n, std::size_t(a)); }
void operator delete(void* p) noexcept { probe_release(p); }
void operator delete[](void* p) noexcept { probe_release(p); }
void operator delete(void* p, std::size_t) noexcept { probe_release(p); }
void operator delete[](void* p, std::size_t) noexcept { probe_release(p); }
void operator delete(void* p, std::align_val_t) noexcept { probe_release(p); }
void operator delete[](void* p, std::align_val_t) noexcept { probe_release(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { probe_release(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { probe_release(p); }

#if defined(__APPLE__)
extern "C" {

void* scaling_malloc(std::size_t n) {
  if (scaling_alloc::active) scaling_alloc::bytes_allocated += long(n);
  return raw_malloc(n);
}

void* scaling_calloc(std::size_t count, std::size_t size) {
  const std::size_t n = count * size;
  if (scaling_alloc::active) scaling_alloc::bytes_allocated += long(n);
  void* p = raw_malloc(n);
  if (p != nullptr) std::memset(p, 0, n);
  return p;
}

void* scaling_realloc(void* p, std::size_t n) {
  if (scaling_alloc::active) scaling_alloc::bytes_allocated += long(n);
  if (p == nullptr) return raw_malloc(n);
  malloc_zone_t* zone = malloc_zone_from_ptr(p);
  if (zone == nullptr) zone = malloc_default_zone();
  return malloc_zone_realloc(zone, p, n != 0 ? n : 1);
}

void scaling_free(void* p) {
  if (p == nullptr) return;
  if (scaling_alloc::active) scaling_alloc::bytes_deallocated += long(malloc_size(p));
  raw_free(p);
}

}

#define PMO_DYLD_INTERPOSE(replacement, replacee)                                             \
  __attribute__((used)) static struct {                                                       \
    const void* replacement;                                                                  \
    const void* replacee;                                                                     \
  } pmo_interpose_##replacee __attribute__((section("__DATA,__interpose"))) = {                \
      reinterpret_cast<const void*>(reinterpret_cast<uintptr_t>(&replacement)),               \
      reinterpret_cast<const void*>(reinterpret_cast<uintptr_t>(&replacee))}

PMO_DYLD_INTERPOSE(scaling_malloc, malloc);
PMO_DYLD_INTERPOSE(scaling_calloc, calloc);
PMO_DYLD_INTERPOSE(scaling_realloc, realloc);
PMO_DYLD_INTERPOSE(scaling_free, free);
#endif

namespace {

using namespace pmo;
using namespace pmo::conformance;

constexpr int kBlock = 16;
constexpr int kFrames = 2400;
constexpr float kSampleRate = 48000.0f;
constexpr int kSizes[5] = {1, 4, 16, 64, 128};
constexpr int kSizeOrder[5] = {16, 64, 1, 128, 4};

int size_index(int lanes) {
  for (int i = 0; i < 5; ++i)
    if (kSizes[i] == lanes) return i;
  return -1;
}

float lane_param_value(const ParamInfo& pi, float base, int lane, int lanes) {
  if (pi.unit == Unit::Choice || !(pi.max > pi.min)) return base;
  const double span = double(pi.max) - double(pi.min);
  const double frac = (double(base) - double(pi.min)) / span;
  if (!(frac > 0.0 && frac < 1.0)) return base;
  const double t = lanes > 1 ? double(lane) / double(lanes - 1) - 0.5 : 0.0;
  return std::clamp(float(double(base) + t * 0.2 * span), pi.min, pi.max);
}

class PreparedRig {
 public:
  PreparedRig(const RegistryEntry& entry, int lanes, const void* data, uint64_t module_seed)
      : entry_(entry),
        info_(*entry.info),
        lanes_(lanes),
        groups_(groups_for(lanes)),
        module_seed_(module_seed) {
    scaling_alloc::bytes_allocated = 0;
    scaling_alloc::bytes_deallocated = 0;
    scaling_alloc::active = true;
    inst_ = entry_.make(lanes_);
    inst_->prepare(Setup{kSampleRate, kBlock});
    scaling_alloc::active = false;
    mem_per_lane_ =
        double(scaling_alloc::bytes_allocated - scaling_alloc::bytes_deallocated) / double(lanes_);

    input_streams_.resize(info_.inlets.size());
    for (size_t k = 0; k < info_.inlets.size(); ++k) {
      input_streams_[k].assign(size_t(groups_), std::vector<f4>(size_t(kFrames), f4(0.0f)));
      for (int g = 0; g < groups_; ++g) {
        std::array<TestRng, 4> rng = {
            TestRng(module_seed_ ^ (uint64_t(k + 1) * 0x9E3779B97F4A7C15ull) ^
                    (uint64_t(g * kLanes + 1) * 0xBF58476D1CE4E5B9ull)),
            TestRng(module_seed_ ^ (uint64_t(k + 1) * 0x9E3779B97F4A7C15ull) ^
                    (uint64_t(g * kLanes + 2) * 0xBF58476D1CE4E5B9ull)),
            TestRng(module_seed_ ^ (uint64_t(k + 1) * 0x9E3779B97F4A7C15ull) ^
                    (uint64_t(g * kLanes + 3) * 0xBF58476D1CE4E5B9ull)),
            TestRng(module_seed_ ^ (uint64_t(k + 1) * 0x9E3779B97F4A7C15ull) ^
                    (uint64_t(g * kLanes + 4) * 0xBF58476D1CE4E5B9ull)),
        };
        for (int i = 0; i < kFrames; ++i) {
          float v[4] = {0.0f, 0.0f, 0.0f, 0.0f};
          for (int l = 0; l < kLanes; ++l) {
            const int lane = g * kLanes + l;
            if (lane < lanes_) v[l] = rng[size_t(l)].signed_unit();
          }
          input_streams_[k][size_t(g)][size_t(i)] = f4(v[0], v[1], v[2], v[3]);
        }
      }
    }
    out_buf_.assign(info_.outlets.size(), std::vector<f4>(size_t(kBlock), f4(0.0f)));
    in_ptrs_.resize(info_.inlets.size());
    param_ptrs_.resize(info_.params.size());
    out_ptrs_.resize(info_.outlets.size());
    for (size_t o = 0; o < info_.outlets.size(); ++o) out_ptrs_[o] = out_buf_[o].data();
    connected_ = std::make_unique<bool[]>(info_.inlets.size());
    for (size_t i = 0; i < info_.inlets.size(); ++i) connected_[size_t(i)] = true;
    steady_.assign(info_.params.size(), 0);
    rngs_.resize(size_t(groups_) * kLanes);
    signals_.frames = kBlock;
    signals_.inlets = in_ptrs_.data();
    signals_.connected = connected_.get();
    signals_.params = param_ptrs_.data();
    signals_.steady = steady_.data();
    signals_.outlets = out_ptrs_.data();
    signals_.transport = &transport_;
    signals_.data = data;
  }

  double mem_per_lane() const { return mem_per_lane_; }

  double measure(const std::vector<float>& base_values, int runs, double target_seconds) {
    std::vector<std::vector<std::vector<f4>>> param_blocks(info_.params.size());
    for (size_t p = 0; p < info_.params.size(); ++p) {
      const ParamInfo& pi = info_.params[p];
      const bool constant = pi.unit == Unit::Choice || pi.structural || !(pi.max > pi.min) ||
                           held_still_in_moving(info_, p);
      if (constant) steady_[p] = kAllLanes;
      const double span = double(pi.max) - double(pi.min);
      param_blocks[p].resize(size_t(groups_));
      for (int g = 0; g < groups_; ++g) {
        std::vector<f4> block(size_t(kBlock), f4(0.0f));
        for (int i = 0; i < kBlock; ++i) {
          float v[4] = {0.0f, 0.0f, 0.0f, 0.0f};
          for (int l = 0; l < kLanes; ++l) {
            const int lane = g * kLanes + l;
            const float base = lane < lanes_ ? lane_param_value(pi, base_values[p], lane, lanes_)
                                             : std::clamp(pi.def, pi.min, pi.max);
            float value = base;
            if (!constant) {
              const double phase = 6.283185307179586 *
                  (double(i) / double(kBlock) + double(lane) * 0.125 + double(p) * 0.07);
              const double wave = 0.5 - 0.5 * std::cos(phase);
              if (double(base) <= double(pi.min)) value = float(double(base) + 0.04 * span * wave);
              else if (double(base) >= double(pi.max)) value = float(double(base) - 0.04 * span * wave);
              else value = float(double(base) + 0.04 * span * std::sin(phase));
            }
            v[l] = value;
          }
          block[size_t(i)] = f4(v[0], v[1], v[2], v[3]);
        }
        param_blocks[p][size_t(g)] = std::move(block);
      }
    }
    const auto pass = [&]() {
      for (int g = 0; g < groups_; ++g) inst_->reset(g, kAllLanes);
      for (size_t l = 0; l < rngs_.size(); ++l)
        rngs_[l].seed(0x504D4F5F4F524348ull, 0, uint32_t(l));
      for (int b = 0; b < kFrames / kBlock; ++b) {
        const int offset = b * kBlock;
        for (int g = 0; g < groups_; ++g) {
          for (size_t i = 0; i < in_ptrs_.size(); ++i)
            in_ptrs_[i] = input_streams_[i][size_t(g)].data() + offset;
          for (size_t p = 0; p < param_ptrs_.size(); ++p)
            param_ptrs_[p] = param_blocks[p][size_t(g)].data();
          signals_.rngs = rngs_.data() + size_t(g) * kLanes;
          const int lanes_here = std::min(kLanes, lanes_ - g * kLanes);
          const LaneBits active = LaneBits(lanes_here >= 4 ? 0xF : ((1u << lanes_here) - 1u));
          inst_->process(g, active, signals_);
        }
      }
    };
    const DenormalGuard guard;
    const auto timed = [&](int passes) {
      const std::clock_t start = std::clock();
      for (int i = 0; i < passes; ++i) pass();
      return double(std::clock() - start) / CLOCKS_PER_SEC;
    };
    int passes = 1;
    while (timed(passes) < target_seconds && passes < (1 << 20)) passes *= 2;
    double best = std::numeric_limits<double>::infinity();
    for (int i = 0; i < runs; ++i) best = std::min(best, timed(passes));
    const double audio_seconds = double(passes) * double(kFrames) / double(kSampleRate);
    return best / audio_seconds * 100.0;
  }

 private:
  const RegistryEntry& entry_;
  const ModuleInfo& info_;
  int lanes_;
  int groups_;
  uint64_t module_seed_;
  std::unique_ptr<ModuleInstance> inst_;
  double mem_per_lane_ = 0.0;
  std::vector<std::vector<std::vector<f4>>> input_streams_;
  std::vector<std::vector<f4>> out_buf_;
  std::vector<const f4*> in_ptrs_;
  std::vector<const f4*> param_ptrs_;
  std::vector<f4*> out_ptrs_;
  std::unique_ptr<bool[]> connected_;
  std::vector<LaneBits> steady_;
  std::vector<Rng> rngs_;
  Transport transport_;
  GroupSignals signals_;
};

bool is_whole(float x) {
  return std::isfinite(x) && x == std::floor(x);
}

struct Setting {
  std::vector<float> values;
  std::string name;
};

std::vector<Setting> candidate_settings(const ModuleInfo& info) {
  std::vector<float> defaults(info.params.size(), 0.0f);
  for (size_t p = 0; p < info.params.size(); ++p)
    defaults[p] = std::clamp(info.params[p].def, info.params[p].min, info.params[p].max);
  struct SettingValues {
    std::vector<float> values;
    std::string name;
  };
  std::vector<SettingValues> raw;
  std::vector<std::string> seen;
  const auto add = [&](const std::vector<float>& values, const std::string& name) {
    std::string key;
    for (float v : values) {
      char buf[32];
      std::snprintf(buf, sizeof(buf), "%.9g,", double(v));
      key += buf;
    }
    if (std::find(seen.begin(), seen.end(), key) != seen.end()) return;
    seen.push_back(key);
    raw.push_back({values, name});
  };
  add(defaults, "default");
  std::vector<float> all_whole = defaults;
  for (size_t p = 0; p < info.params.size(); ++p) {
    const ParamInfo& pi = info.params[p];
    if (pi.unit == Unit::Choice) {
      for (int v = int(pi.min); v <= int(pi.max); ++v) {
        std::vector<float> values = defaults;
        values[p] = float(v);
        add(values, std::string(pi.id) + "=" + std::to_string(v));
      }
    } else if (is_whole(pi.min) && is_whole(pi.max) && is_whole(pi.def) && pi.max > pi.min) {
      std::vector<float> values = defaults;
      values[p] = pi.max;
      all_whole[p] = pi.max;
      add(values, std::string(pi.id) + "=" +
                      std::to_string(int(std::llround(double(pi.max)))));
    }
  }
  add(all_whole, "all_whole_max");
  for (size_t p = 0; p < info.params.size(); ++p) {
    const ParamInfo& pi = info.params[p];
    if (pi.unit != Unit::Choice) continue;
    for (int v = int(pi.min); v <= int(pi.max); ++v) {
      std::vector<float> values = all_whole;
      values[p] = float(v);
      add(values, "all_whole_max," + std::string(pi.id) + "=" + std::to_string(v));
    }
  }
  std::vector<Setting> out;
  out.reserve(raw.size());
  for (SettingValues& s : raw) out.push_back({std::move(s.values), std::move(s.name)});
  return out;
}

void scaling_report(const RegistryEntry& entry) {
  const ModuleInfo& info = *entry.info;
  const std::vector<DataVariant> variants = data_variants(entry, Setup{kSampleRate, kBlock});
  const uint64_t module_seed = 0xB0A2D123ull ^ fnv1a(info.type);
  std::vector<Setting> candidates = candidate_settings(info);
  const DataVariant* data = &variants[0];
  double data_score = -1.0;
  for (const DataVariant& v : variants) {
    PreparedRig probe(entry, 64, v.loaded.get(), module_seed);
    const double score = probe.measure(candidates[0].values, 3, 0.003);
    if (score > data_score) {
      data_score = score;
      data = &v;
    }
  }
  const void* data_ptr = data->loaded.get();
  int worst_index = 0;
  double best_score = -1.0;
  {
    PreparedRig pick(entry, 64, data_ptr, module_seed);
    for (size_t i = 0; i < candidates.size(); ++i) {
      const double score = pick.measure(candidates[i].values, 5, 0.005);
      if (score > best_score) {
        best_score = score;
        worst_index = int(i);
      }
    }
  }
  if (worst_index == 0)
    for (size_t i = 1; i < candidates.size(); ++i) {
      PreparedRig pick(entry, 64, data_ptr, module_seed);
      const double score = pick.measure(candidates[i].values, 5, 0.005);
      if (score >= best_score * 0.95) {
        worst_index = int(i);
        break;
      }
    }
  const Setting& default_setting = candidates[0];
  const Setting& worst_setting = candidates[size_t(worst_index)];
  const Setting* settings[2] = {&default_setting, &worst_setting};
  double times[2][5] = {};
  double mem[5] = {};
  for (int pos = 0; pos < 5; ++pos) {
    const int lanes = kSizeOrder[pos];
    const int idx = size_index(lanes);
    PreparedRig rig(entry, lanes, data_ptr, module_seed);
    mem[idx] = rig.mem_per_lane();
    for (int s = 0; s < 2; ++s)
      times[s][idx] = rig.measure(settings[s]->values, 5, 0.004);
  }
  for (int s = 0; s < 2; ++s) {
    const double t1 = times[s][size_index(1)];
    const double t4 = times[s][size_index(4)];
    const double t16 = times[s][size_index(16)];
    const double t64 = times[s][size_index(64)];
    const double t128 = times[s][size_index(128)];
    const double per_voice = (t128 - t16) / 112.0;
    const double fixed = t1 - per_voice;
    const double growth = t16 > 0.0 ? (t128 * 16.0) / (t16 * 128.0) : 0.0;
    std::printf(
        "BENCH-SCALING %s %s one=%.5f at4=%.5f at16=%.5f at64=%.5f at128=%.5f "
        "fixed=%.5f per_voice=%.6f growth=%.4f "
        "mem_per_lane_1=%.1f mem_per_lane_4=%.1f mem_per_lane_16=%.1f mem_per_lane_64=%.1f "
        "mem_per_lane_128=%.1f\n",
        info.type, settings[s]->name.c_str(), t1, t4, t16, t64, t128, fixed, per_voice, growth,
        mem[0], mem[1], mem[2], mem[3], mem[4]);
  }
}

}

TEST_CASE("scaling: every Module at default and most expensive setting") {
  for (const RegistryEntry& entry : Registry::global().entries()) scaling_report(entry);
}
