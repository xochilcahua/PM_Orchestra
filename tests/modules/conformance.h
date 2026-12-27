// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/denormals.h>
#include <pmo/module_instance.h>
#include <pmo/registry.h>
#include <pmo/rng.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace pmo::conformance {

namespace alloc_probe {
inline bool active = false;
inline long allocations = 0;
inline long deallocations = 0;
}

struct Failure {
  std::string module;
  std::string check;
  std::string settings;
  int lane = -1;
  int frame = -1;
  std::string values;
};

inline std::string format_failure(const Failure& f) {
  char buf[64];
  std::snprintf(buf, sizeof(buf), " Lane=%d frame=%d", f.lane, f.frame);
  return "Module=" + f.module + " check=" + f.check + " settings=" + f.settings + buf +
         " values=" + f.values;
}

using Signals3 = std::vector<std::vector<std::vector<float>>>;

inline uint32_t fbits(float f) {
  uint32_t u = 0;
  std::memcpy(&u, &f, sizeof(u));
  return u;
}

inline float ffrom(uint32_t u) {
  float f = 0.0f;
  std::memcpy(&f, &u, sizeof(f));
  return f;
}

inline std::string float_values(float expected, float actual) {
  char buf[160];
  std::snprintf(buf, sizeof(buf), "expected=%g(0x%08x) actual=%g(0x%08x)",
                double(expected), fbits(expected), double(actual), fbits(actual));
  return buf;
}

struct TestRng {
  uint64_t s;
  explicit TestRng(uint64_t seed) : s(seed ? seed : 0x9E3779B97F4A7C15ull) {}
  uint32_t next() {
    s ^= s << 13;
    s ^= s >> 7;
    s ^= s << 17;
    return uint32_t(s >> 32);
  }
  float unit() { return float(next()) * (1.0f / 4294967296.0f); }
  float signed_unit() { return float(int32_t(next())) * (1.0f / 2147483648.0f); }
};

inline uint64_t fnv1a(std::string_view text) {
  uint64_t h = 1469598103934665603ull;
  for (char c : text) {
    h ^= uint64_t(static_cast<unsigned char>(c));
    h *= 1099511628211ull;
  }
  return h;
}

struct DataVariant {
  std::string name;
  std::string json;
  std::shared_ptr<const void> loaded;
};

inline std::vector<std::string> generic_data_candidates() {
  return {
      R"({"frames":[[0.0,0.5,1.0,0.5,0.0,-0.5,-1.0,-0.5],[0.0,0.25,0.5,0.75,1.0,0.75,0.5,0.25]]})",
      R"({"modes":[{"ratio":1.0,"gain":1.0},{"ratio":2.0,"gain":0.5}]})",
  };
}

inline std::vector<DataVariant> data_variants(const RegistryEntry& entry, const Setup& setup) {
  std::vector<DataVariant> out;
  out.push_back({"no_data", "", nullptr});
  if (entry.load == nullptr) return out;
  for (const std::string& candidate : generic_data_candidates()) {
    const Json parsed = Json::parse(candidate, nullptr, false);
    if (parsed.is_discarded()) continue;
    std::string error;
    std::shared_ptr<const void> loaded = load_data(entry, parsed, setup, error);
    if (loaded) {
      out.push_back({"with_data", candidate, std::move(loaded)});
      break;
    }
  }
  return out;
}

inline bool held_still_in_moving(const ModuleInfo& info, size_t param) {
  struct Entry {
    std::string_view module;
    std::string_view param;
  };
  static constexpr Entry table[] = {
      {"noise", "seed"},
  };
  const std::string_view module = info.type;
  const std::string_view id = info.params[param].id;
  for (const Entry& entry : table)
    if (entry.module == module && entry.param == id) return true;
  return false;
}

struct ResetEvent {
  int block = 0;
  int group = 0;
  LaneBits lanes = 0;
};

struct RenderRequest {
  int lanes = 4;
  float sample_rate = 48000.0f;
  int max_frames = 64;
  std::vector<int> blocks;
  Signals3 inlets;
  Signals3 params;
  std::vector<bool> connected;
  const void* data = nullptr;
  uint64_t seed = 0x504D4F5F4F524348ull;
  uint32_t module_id = 0;
  std::vector<Rng> initial_rngs;
  uint64_t base_frame = 0;
  double tempo = 120.0;
  bool playing = true;
  std::vector<ResetEvent> resets;
  std::vector<std::vector<Rng>>* rng_snapshots = nullptr;
  void (*process_probe)(void*, int, long, long) = nullptr;
  void* process_probe_ctx = nullptr;
};

struct RenderOutput {
  int lanes = 0;
  int frames = 0;
  Signals3 outlets;
};

inline RenderOutput render(const RegistryEntry& entry, const RenderRequest& req) {
  const ModuleInfo& info = *entry.info;
  RenderOutput out;
  out.lanes = req.lanes;
  int total = 0;
  int max_block = 0;
  for (int b : req.blocks) {
    total += b;
    max_block = std::max(max_block, b);
  }
  out.frames = total;
  const int n_in = int(info.inlets.size());
  const int n_p = int(info.params.size());
  const int n_out = int(info.outlets.size());
  out.outlets.assign(size_t(n_out),
                     std::vector<std::vector<float>>(size_t(req.lanes),
                                                     std::vector<float>(size_t(total), 0.0f)));
  const int groups = groups_for(req.lanes);
  std::vector<int> structural(info.params.size(), 0);
  for (size_t p = 0; p < info.params.size(); ++p) {
    const ParamInfo& pi = info.params[p];
    if (!pi.structural) continue;
    float value = pi.def;
    if (p < req.params.size() && !req.params[p].empty() && !req.params[p][0].empty())
      value = req.params[p][0][0];
    value = std::clamp(value, pi.min, pi.max);
    structural[p] = int(std::floor(value + 0.5f));
  }
  std::unique_ptr<ModuleInstance> inst = entry.make(req.lanes);
  inst->prepare(Setup{req.sample_rate, req.max_frames, std::span<const int>(structural)});
  for (int g = 0; g < groups; ++g) inst->reset(g, kAllLanes);
  const int cap = std::max(std::max(max_block, req.max_frames), 1);
  std::vector<std::vector<f4>> in_buf(size_t(n_in), std::vector<f4>(size_t(cap), f4(0.0f)));
  std::vector<std::vector<f4>> param_buf(size_t(n_p), std::vector<f4>(size_t(cap), f4(0.0f)));
  std::vector<std::vector<f4>> out_buf(size_t(n_out), std::vector<f4>(size_t(cap), f4(0.0f)));
  std::unique_ptr<bool[]> connected(new bool[size_t(n_in)]);
  for (int i = 0; i < n_in; ++i)
    connected[size_t(i)] = size_t(i) < req.connected.size() ? req.connected[size_t(i)] : true;
  std::vector<Rng> rngs(size_t(groups) * kLanes);
  if (!req.initial_rngs.empty()) {
    for (size_t i = 0; i < rngs.size() && i < req.initial_rngs.size(); ++i)
      rngs[i] = req.initial_rngs[i];
  } else {
    for (size_t l = 0; l < rngs.size(); ++l) rngs[l].seed(req.seed, req.module_id, uint32_t(l));
  }
  std::vector<const f4*> in_ptrs((size_t(n_in)));
  std::vector<const f4*> param_ptrs((size_t(n_p)));
  std::vector<f4*> out_ptrs((size_t(n_out)));
  std::vector<LaneBits> steady(size_t(n_p), 0);
  std::vector<bool> fresh_lanes(size_t(req.lanes), true);
  Transport transport;
  GroupSignals signals;
  signals.inlets = in_ptrs.data();
  signals.connected = connected.get();
  signals.params = param_ptrs.data();
  signals.steady = steady.data();
  signals.outlets = out_ptrs.data();
  signals.transport = &transport;
  signals.data = req.data;
  const DenormalGuard guard;
  int offset = 0;
  for (size_t bi = 0; bi < req.blocks.size(); ++bi) {
    const int frames = req.blocks[bi];
    if (req.rng_snapshots != nullptr) req.rng_snapshots->push_back(rngs);
    for (const ResetEvent& ev : req.resets) {
      if (ev.block != int(bi)) continue;
      inst->reset(ev.group, ev.lanes);
      for (int l = 0; l < kLanes; ++l)
        if (((ev.lanes >> l) & 1) != 0) {
          const size_t lane = size_t(ev.group * kLanes + l);
          if (lane < fresh_lanes.size()) fresh_lanes[lane] = true;
        }
    }
    for (int g = 0; g < groups; ++g) {
      const int lanes_here = std::min(kLanes, req.lanes - g * kLanes);
      const LaneBits active = LaneBits(lanes_here >= 4 ? 0xF : ((1u << lanes_here) - 1u));
      for (int i = 0; i < n_in; ++i) {
        int source = -1;
        if (connected[size_t(i)]) {
          source = i;
        } else {
          const int copies = info.inlets[size_t(i)].copies;
          if (copies >= 0 && copies < n_in && connected[size_t(copies)]) source = copies;
        }
        for (int f = 0; f < frames; ++f) {
          float v[4] = {0.0f, 0.0f, 0.0f, 0.0f};
          if (source >= 0 && size_t(source) < req.inlets.size()) {
            for (int l = 0; l < lanes_here; ++l) {
              const size_t lane = size_t(g * kLanes + l);
              if (lane < req.inlets[size_t(source)].size() &&
                  size_t(offset + f) < req.inlets[size_t(source)][lane].size())
                v[l] = req.inlets[size_t(source)][lane][size_t(offset + f)];
            }
          }
          in_buf[size_t(i)][size_t(f)] = f4(v[0], v[1], v[2], v[3]);
        }
        in_ptrs[size_t(i)] = in_buf[size_t(i)].data();
      }
      for (int p = 0; p < n_p; ++p) {
        for (int f = 0; f < frames; ++f) {
          float v[4] = {0.0f, 0.0f, 0.0f, 0.0f};
          if (size_t(p) < req.params.size()) {
            for (int l = 0; l < lanes_here; ++l) {
              const size_t lane = size_t(g * kLanes + l);
              if (lane < req.params[size_t(p)].size() &&
                  size_t(offset + f) < req.params[size_t(p)][lane].size())
                v[l] = req.params[size_t(p)][lane][size_t(offset + f)];
            }
          }
          param_buf[size_t(p)][size_t(f)] = f4(v[0], v[1], v[2], v[3]);
        }
        param_ptrs[size_t(p)] = param_buf[size_t(p)].data();
        LaneBits st = 0;
        for (int l = 0; l < kLanes; ++l) {
          const size_t lane = size_t(g * kLanes + l);
          bool ok = int(lane) < req.lanes && size_t(p) < req.params.size() &&
                    lane < req.params[size_t(p)].size() && !fresh_lanes[lane] && offset > 0;
          if (ok) {
            const std::vector<float>& values = req.params[size_t(p)][lane];
            if (size_t(offset - 1) >= values.size() || size_t(offset + frames) > values.size()) {
              ok = false;
            } else {
              const float ref = values[size_t(offset - 1)];
              for (int f = 0; f < frames; ++f)
                if (values[size_t(offset + f)] != ref) {
                  ok = false;
                  break;
                }
            }
          }
          if (ok) st = LaneBits(st | (1u << l));
        }
        steady[size_t(p)] = st;
      }
      for (int o = 0; o < n_out; ++o) {
        std::fill(out_buf[size_t(o)].begin(), out_buf[size_t(o)].begin() + frames, f4(0.0f));
        out_ptrs[size_t(o)] = out_buf[size_t(o)].data();
      }
      transport.tempo = req.tempo;
      transport.playing = req.playing;
      const double position = double(req.base_frame + uint64_t(offset));
      transport.beat = req.playing ? position * req.tempo / (60.0 * double(req.sample_rate)) : 0.0;
      signals.frames = frames;
      signals.rngs = rngs.data() + size_t(g) * kLanes;
      if (req.process_probe != nullptr) {
        alloc_probe::allocations = 0;
        alloc_probe::deallocations = 0;
        alloc_probe::active = true;
        inst->process(g, active, signals);
        alloc_probe::active = false;
        req.process_probe(req.process_probe_ctx, int(bi), alloc_probe::allocations,
                          alloc_probe::deallocations);
      } else {
        inst->process(g, active, signals);
      }
      for (int o = 0; o < n_out; ++o) {
        for (int f = 0; f < frames; ++f) {
          float v[4] = {0.0f, 0.0f, 0.0f, 0.0f};
          out_buf[size_t(o)][size_t(f)].store(v);
          for (int l = 0; l < lanes_here; ++l)
            out.outlets[size_t(o)][size_t(g * kLanes + l)][size_t(offset + f)] = v[l];
        }
      }
    }
    for (size_t l = 0; l < fresh_lanes.size(); ++l) fresh_lanes[l] = false;
    offset += frames;
  }
  return out;
}

inline void compare_outputs(std::vector<Failure>& failures, const std::string& module,
                            const std::string& check, const std::string& settings,
                            const Signals3& expected, const Signals3& actual, int skip_lane = -1,
                            int only_lane = -1, int start_expected = 0, int start_actual = 0,
                            int count = -1) {
  if (expected.size() != actual.size()) {
    Failure f;
    f.module = module;
    f.check = check;
    f.settings = settings;
    f.values = "outlet count expected=" + std::to_string(expected.size()) +
               " actual=" + std::to_string(actual.size());
    failures.push_back(std::move(f));
    return;
  }
  for (size_t o = 0; o < expected.size(); ++o) {
    if (expected[o].size() != actual[o].size()) {
      Failure f;
      f.module = module;
      f.check = check;
      f.settings = settings + " outlet=" + std::to_string(o);
      f.values = "lane count expected=" + std::to_string(expected[o].size()) +
                 " actual=" + std::to_string(actual[o].size());
      failures.push_back(std::move(f));
      continue;
    }
    bool found = false;
    Failure failure;
    failure.module = module;
    failure.check = check;
    failure.settings = settings + " outlet=" + std::to_string(o);
    for (size_t l = 0; l < expected[o].size() && !found; ++l) {
      if (int(l) == skip_lane) continue;
      if (only_lane >= 0 && int(l) != only_lane) continue;
      const int n = count >= 0 ? count
                               : int(std::min(expected[o][l].size() - size_t(start_expected),
                                              actual[o][l].size() - size_t(start_actual)));
      for (int i = 0; i < n; ++i) {
        const size_t ea = size_t(start_expected + i);
        const size_t aa = size_t(start_actual + i);
        if (ea >= expected[o][l].size() || aa >= actual[o][l].size()) {
          found = true;
          failure.lane = int(l);
          failure.frame = start_expected + i;
          failure.values = "signal length mismatch";
          break;
        }
        const float ev = expected[o][l][ea];
        const float av = actual[o][l][aa];
        if (fbits(ev) != fbits(av)) {
          found = true;
          failure.lane = int(l);
          failure.frame = start_expected + i;
          failure.values = float_values(ev, av);
          break;
        }
      }
    }
    if (found) failures.push_back(std::move(failure));
  }
}

inline Signals3 audio_inlets(const ModuleInfo& info, int lanes, int total, float sample_rate,
                             uint64_t seed, float amp) {
  Signals3 out(info.inlets.size(),
               std::vector<std::vector<float>>(size_t(lanes), std::vector<float>(size_t(total))));
  for (size_t k = 0; k < info.inlets.size(); ++k) {
    for (int l = 0; l < lanes; ++l) {
      TestRng rng(seed ^ (uint64_t(k + 1) * 0x9E3779B97F4A7C15ull) ^
                  (uint64_t(l + 1) * 0xBF58476D1CE4E5B9ull));
      const double f1 = 103.0 + 37.0 * double(k) + 53.0 * double(l);
      const double f2 = 421.0 + 71.0 * double(k) + 29.0 * double(l);
      const double phase = 0.31 * double(k + 1) + 0.17 * double(l);
      for (int i = 0; i < total; ++i) {
        const double t = double(i) / double(sample_rate);
        double v = 0.55 * std::sin(6.283185307179586 * f1 * t + phase) +
                   0.25 * std::sin(6.283185307179586 * f2 * t + 1.7 * phase) +
                   0.20 * double(rng.signed_unit());
        v = std::clamp(v, -1.0, 1.0);
        out[k][size_t(l)][size_t(i)] = float(v * double(amp));
      }
    }
  }
  return out;
}

inline Signals3 moving_params(const ModuleInfo& info, int lanes, int total, int mode) {
  Signals3 out(info.params.size(),
               std::vector<std::vector<float>>(size_t(lanes), std::vector<float>(size_t(total))));
  for (size_t p = 0; p < info.params.size(); ++p) {
    const ParamInfo& pi = info.params[p];
    if (pi.unit == Unit::Choice) {
      const int top = int(pi.max);
      const int cv = top > 0 ? int((p + size_t(mode)) % size_t(top + 1)) : 0;
      const float v = float(std::clamp(cv, int(pi.min), top));
      for (int l = 0; l < lanes; ++l)
        for (int i = 0; i < total; ++i) out[p][size_t(l)][size_t(i)] = v;
    } else if (mode == 0 || held_still_in_moving(info, p)) {
      const float v = std::clamp(pi.def, pi.min, pi.max);
      for (int l = 0; l < lanes; ++l)
        for (int i = 0; i < total; ++i) out[p][size_t(l)][size_t(i)] = v;
    } else {
      const float center = 0.5f * (pi.min + pi.max);
      const float half = 0.25f * (pi.max - pi.min);
      for (int l = 0; l < lanes; ++l)
        for (int i = 0; i < total; ++i) {
          const double phase = 6.283185307179586 * double(i) * 2.0 / double(total) +
                               0.7 * double(p) + 0.31 * double(l);
          const float v = std::clamp(center + half * float(std::sin(phase)), pi.min, pi.max);
          out[p][size_t(l)][size_t(i)] = v;
        }
    }
  }
  return out;
}

inline RenderRequest base_request(const ModuleInfo& info, int lanes, int total, int block,
                                  const DataVariant& data, uint64_t seed) {
  RenderRequest req;
  req.lanes = lanes;
  req.sample_rate = 48000.0f;
  req.max_frames = block;
  req.blocks.assign(size_t(total / block), block);
  req.connected.assign(info.inlets.size(), true);
  req.data = data.loaded.get();
  req.seed = seed;
  return req;
}

inline std::vector<Failure> check_block_size(const RegistryEntry& entry) {
  const ModuleInfo& info = *entry.info;
  const std::string module = info.type;
  constexpr int kLanesUsed = 4;
  constexpr int kTotal = 512;
  constexpr int kRefBlock = 16;
  std::vector<Failure> failures;
  for (const DataVariant& data : data_variants(entry, Setup{48000.0f, 64})) {
    for (int scenario = 0; scenario < 2; ++scenario) {
      RenderRequest base = base_request(info, kLanesUsed, kTotal, kRefBlock, data,
                                        0xB10C5A1Eull ^ fnv1a(module));
      base.inlets = audio_inlets(info, kLanesUsed, kTotal, base.sample_rate,
                                 0x11112222ull ^ fnv1a(module), 0.9f);
      base.params = moving_params(info, kLanesUsed, kTotal, scenario);
      const RenderOutput reference = render(entry, base);
      for (int block : {1, 2, 4, 8, 32, 64}) {
        RenderRequest req = base;
        req.blocks.assign(size_t(kTotal / block), block);
        req.max_frames = block;
        const RenderOutput got = render(entry, req);
        const std::string settings = "params=" + std::string(scenario == 0 ? "still" : "moving") +
                                     " block=" + std::to_string(block) + " data=" + data.name;
        compare_outputs(failures, module, "block_size", settings, reference.outlets, got.outlets);
      }
    }
  }
  return failures;
}

inline std::vector<Failure> check_determinism(const RegistryEntry& entry) {
  const ModuleInfo& info = *entry.info;
  const std::string module = info.type;
  constexpr int kLanesUsed = 4;
  constexpr int kTotal = 512;
  std::vector<Failure> failures;
  for (const DataVariant& data : data_variants(entry, Setup{48000.0f, 16})) {
    RenderRequest req =
        base_request(info, kLanesUsed, kTotal, 16, data, 0xD37E4A11ull ^ fnv1a(module));
    req.module_id = 7;
    req.inlets = audio_inlets(info, kLanesUsed, kTotal, req.sample_rate,
                              0x33334444ull ^ fnv1a(module), 0.9f);
    req.params = moving_params(info, kLanesUsed, kTotal, 1);
    const RenderOutput first = render(entry, req);
    const RenderOutput second = render(entry, req);
    const std::string settings = "block=16 seed=0xD37E4A11 module_id=7 data=" + data.name;
    compare_outputs(failures, module, "determinism", settings, first.outlets, second.outlets);
  }
  return failures;
}

inline std::vector<Failure> check_lane_independence(const RegistryEntry& entry) {
  const ModuleInfo& info = *entry.info;
  const std::string module = info.type;
  constexpr int kLanesUsed = 4;
  constexpr int kTotal = 256;
  std::vector<Failure> failures;
  for (const DataVariant& data : data_variants(entry, Setup{48000.0f, 16})) {
    for (int scenario = 0; scenario < 2; ++scenario) {
      RenderRequest base =
          base_request(info, kLanesUsed, kTotal, 16, data, 0x1A2E3D4Cull ^ fnv1a(module));
      base.inlets = audio_inlets(info, kLanesUsed, kTotal, base.sample_rate,
                                 0x55556666ull ^ fnv1a(module), 0.8f);
      base.params.assign(info.params.size(),
                         std::vector<std::vector<float>>(
                             size_t(kLanesUsed), std::vector<float>(size_t(kTotal), 0.0f)));
      for (size_t p = 0; p < info.params.size(); ++p) {
        const ParamInfo& pi = info.params[p];
        if (pi.unit == Unit::Choice) {
          const int top = int(pi.max);
          const int cv = top > 0 ? int(p % size_t(top + 1)) : 0;
          const float v = float(std::clamp(cv, int(pi.min), top));
          for (int l = 0; l < kLanesUsed; ++l)
            for (int i = 0; i < kTotal; ++i) base.params[p][size_t(l)][size_t(i)] = v;
        } else if (scenario == 0 || held_still_in_moving(info, p)) {
          for (int l = 0; l < kLanesUsed; ++l) {
            const float v = std::clamp(pi.min + (0.20f + 0.18f * float(l)) * (pi.max - pi.min),
                                       pi.min, pi.max);
            for (int i = 0; i < kTotal; ++i) base.params[p][size_t(l)][size_t(i)] = v;
          }
        } else {
          const float center = 0.5f * (pi.min + pi.max);
          const float half = 0.25f * (pi.max - pi.min);
          for (int l = 0; l < kLanesUsed; ++l)
            for (int i = 0; i < kTotal; ++i) {
              const double phase = 6.283185307179586 * double(i) * 2.0 / double(kTotal) +
                                   0.43 * double(p) + 0.37 * double(l);
              base.params[p][size_t(l)][size_t(i)] =
                  std::clamp(center + half * float(std::sin(phase)), pi.min, pi.max);
            }
        }
      }
      const RenderOutput reference = render(entry, base);
      for (int changed = 0; changed < kLanesUsed; ++changed) {
        RenderRequest req = base;
        for (int k = 0; k < int(info.inlets.size()); ++k)
          for (int i = 0; i < kTotal; ++i) {
            const float old = base.inlets[size_t(k)][size_t(changed)][size_t(i)];
            req.inlets[size_t(k)][size_t(changed)][size_t(i)] = std::clamp(-0.75f * old, -2.0f, 2.0f);
          }
        for (size_t p = 0; p < info.params.size(); ++p) {
          const ParamInfo& pi = info.params[p];
          if (pi.unit == Unit::Choice || !(pi.max > pi.min)) continue;
          const float old = base.params[p][size_t(changed)][0];
          const float target = old == pi.max ? pi.min : pi.max;
          for (int i = 0; i < kTotal; ++i)
            req.params[p][size_t(changed)][size_t(i)] = target;
        }
        const RenderOutput got = render(entry, req);
        const std::string settings = "params=" + std::string(scenario == 0 ? "still" : "moving") +
                                     " changed_lane=" + std::to_string(changed) +
                                     " block=16 data=" + data.name;
        compare_outputs(failures, module, "lane_independence", settings, reference.outlets,
                        got.outlets, changed);
      }
    }
  }
  return failures;
}

inline Signals3 slice_signals(const Signals3& src, int start, int count) {
  Signals3 out = src;
  for (auto& stream : out)
    for (auto& lane : stream) lane = std::vector<float>(lane.begin() + start, lane.begin() + start + count);
  return out;
}

inline std::vector<Failure> check_lane_reset(const RegistryEntry& entry) {
  const ModuleInfo& info = *entry.info;
  const std::string module = info.type;
  constexpr int kLanesUsed = 4;
  constexpr int kTotal = 512;
  constexpr int kBlock = 16;
  constexpr int kResetBlock = 16;
  constexpr int kResetFrame = kResetBlock * kBlock;
  std::vector<Failure> failures;
  for (const DataVariant& data : data_variants(entry, Setup{48000.0f, 16})) {
    for (int scenario = 0; scenario < 2; ++scenario) {
      RenderRequest plain =
          base_request(info, kLanesUsed, kTotal, kBlock, data, 0x7A3C5E11ull ^ fnv1a(module));
      plain.inlets = audio_inlets(info, kLanesUsed, kTotal, plain.sample_rate,
                                  0x77778888ull ^ fnv1a(module), 0.85f);
      plain.params = moving_params(info, kLanesUsed, kTotal, scenario);
      const RenderOutput base = render(entry, plain);
      for (int lane = 0; lane < kLanesUsed; ++lane) {
        RenderRequest reset_req = plain;
        reset_req.resets.push_back(ResetEvent{kResetBlock, 0, LaneBits(1u << lane)});
        const RenderOutput reset_out = render(entry, reset_req);
        const std::string base_settings =
            "params=" + std::string(scenario == 0 ? "still" : "moving") +
            " reset_lane=" + std::to_string(lane) + " block=16 data=" + data.name;
        compare_outputs(failures, module, "lane_reset", base_settings + " others", base.outlets,
                        reset_out.outlets, lane);
        RenderRequest history_req = reset_req;
        for (int k = 0; k < int(info.inlets.size()); ++k)
          for (int i = 0; i < kResetFrame; ++i) {
            const float old = plain.inlets[size_t(k)][size_t(lane)][size_t(i)];
            history_req.inlets[size_t(k)][size_t(lane)][size_t(i)] =
                std::clamp(-0.8f * old + 0.2f * float((i / 7) % 2 ? 1 : -1), -2.0f, 2.0f);
          }
        for (size_t p = 0; p < info.params.size(); ++p) {
          const ParamInfo& pi = info.params[p];
          if (pi.unit == Unit::Choice || !(pi.max > pi.min) ||
              held_still_in_moving(info, p))
            continue;
          const float old = plain.params[p][size_t(lane)][0];
          const float target = old == pi.max ? pi.min : pi.max;
          for (int i = 0; i < kResetFrame; ++i)
            history_req.params[p][size_t(lane)][size_t(i)] = target;
        }
        const RenderOutput history_out = render(entry, history_req);
        compare_outputs(failures, module, "lane_reset", base_settings + " prehistory",
                        reset_out.outlets, history_out.outlets, -1, lane, kResetFrame, kResetFrame,
                        kTotal - kResetFrame);
      }
    }
  }
  return failures;
}

inline std::vector<Failure> check_scalar_simd(const RegistryEntry& scalar_entry,
                                              const RegistryEntry& simd_entry) {
  const RegistryEntry* scalar = &scalar_entry;
  const RegistryEntry* simd = &simd_entry;
  if (scalar->form != Form::Scalar && simd->form == Form::Scalar) std::swap(scalar, simd);
  std::vector<Failure> failures;
  if (scalar->form != Form::Scalar || simd->form != Form::Simd) {
    Failure f;
    f.module = scalar->info->type;
    f.check = "scalar_simd";
    f.settings = "registry forms";
    f.values = "the pair needs one scalar and one SIMD entry";
    failures.push_back(std::move(f));
    return failures;
  }
  const ModuleInfo& info = *scalar->info;
  const std::string module = info.type;
  constexpr int kLanesUsed = 4;
  constexpr int kTotal = 512;
  for (const DataVariant& data : data_variants(*scalar, Setup{48000.0f, 16})) {
    RenderRequest req =
        base_request(info, kLanesUsed, kTotal, 16, data, 0x5C4A1A2Bull ^ fnv1a(module));
    req.inlets = audio_inlets(info, kLanesUsed, kTotal, req.sample_rate,
                              0x9999AAAABBBBull ^ fnv1a(module), 0.9f);
    req.params = moving_params(info, kLanesUsed, kTotal, 1);
    req.resets.push_back(ResetEvent{8, 0, kAllLanes});
    const RenderOutput scalar_out = render(*scalar, req);
    const RenderOutput simd_out = render(*simd, req);
    const std::string settings = "block=16 data=" + data.name;
    compare_outputs(failures, module, "scalar_simd", settings, scalar_out.outlets,
                    simd_out.outlets);
  }
  return failures;
}

inline std::vector<Failure> check_scalar_simd(const RegistryEntry& entry) {
  const RegistryEntry* alternate = nullptr;
  for (const RegistryEntry& other : Registry::global().entries()) {
    if (other.form != entry.form && other.info != entry.info &&
        std::string_view(other.info->type) == std::string_view(entry.info->type)) {
      alternate = &other;
      break;
    }
  }
  if (alternate == nullptr) return {};
  if (entry.form == Form::Scalar) return check_scalar_simd(entry, *alternate);
  return check_scalar_simd(*alternate, entry);
}

inline std::string describe_values(const ModuleInfo& info, const std::vector<float>& values) {
  std::string out;
  for (size_t p = 0; p < values.size(); ++p) {
    if (p > 0) out += " ";
    out += info.params[p].id;
    out += "=";
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.9g", double(values[p]));
    out += buf;
  }
  if (values.empty()) out = "no_params";
  return out;
}

inline bool is_number_block(std::string_view type) {
  static constexpr std::string_view kNumberBlocks[] = {
      "math",     "range",    "function", "convert",  "values", "accumulate", "statistics",
      "select",   "route",    "transport", "counter", "timer",  "quantizer",  "expression",
      "sequencer"};
  for (const std::string_view name : kNumberBlocks)
    if (name == type) return true;
  return false;
}

inline std::vector<Failure> check_stability(const RegistryEntry& entry) {
  const ModuleInfo& info = *entry.info;
  const std::string module = info.type;
  constexpr int kLanesUsed = 4;
  constexpr int kBlock = 16;
  constexpr int kTotal = 512;
  constexpr int kSettings = 200;
  const float rates[4] = {44100.0f, 48000.0f, 96000.0f, 192000.0f};
  std::vector<Failure> failures;
  std::vector<std::vector<DataVariant>> by_rate(4);
  for (int r = 0; r < 4; ++r) by_rate[size_t(r)] = data_variants(entry, Setup{rates[r], kBlock});
  double highest_peak = 0.0;
  const uint64_t base_seed = 0x51A1B1C2ull ^ fnv1a(module);
  for (int setting = 0; setting < kSettings; ++setting) {
    const int rate_index = setting % 4;
    TestRng rng(base_seed ^ (uint64_t(setting + 1) * 0x9E3779B97F4A7C15ull));
    std::vector<float> param_values(info.params.size(), 0.0f);
    for (size_t p = 0; p < info.params.size(); ++p) {
      const ParamInfo& pi = info.params[p];
      if (pi.unit == Unit::Choice) {
        const int top = int(pi.max);
        const int options = top - int(pi.min) + 1;
        const int cv = options > 0 ? (setting + int(p)) % options + int(pi.min) : int(pi.min);
        param_values[p] = float(cv);
      } else {
        int mode = 3;
        if (setting < 4) {
          mode = (setting + int(p)) % 4;
        } else {
          mode = int(rng.next() % 4u);
        }
        if (mode == 0)
          param_values[p] = pi.min;
        else if (mode == 1)
          param_values[p] = pi.max;
        else if (mode == 2)
          param_values[p] = pi.def;
        else
          param_values[p] = pi.min + (pi.max - pi.min) * rng.unit();
        param_values[p] = std::clamp(param_values[p], pi.min, pi.max);
      }
    }
    const float amp = (setting % 4 == 1 || setting % 4 == 3) ? 2.0f
                      : (setting % 4 == 0 ? 1.0f : 0.5f);
    const double peak_limit = is_number_block(module) ? 1e6 : 64.0 * std::max(1.0, double(amp));
    const bool sweep = ((setting / 4) % 4) == 3;
    std::vector<bool> connected(info.inlets.size(), true);
    if (!info.inlets.empty()) {
      if (setting == 0 || setting % 17 == 0) {
        std::fill(connected.begin(), connected.end(), true);
      } else if (setting % 17 == 1) {
        std::fill(connected.begin(), connected.end(), false);
      } else {
        for (size_t k = 0; k < connected.size(); ++k) connected[k] = (rng.next() % 3u) != 0u;
      }
    }
    Signals3 inlets(info.inlets.size(),
                    std::vector<std::vector<float>>(size_t(kLanesUsed),
                                                    std::vector<float>(size_t(kTotal), 0.0f)));
    for (size_t k = 0; k < info.inlets.size(); ++k) {
      for (int l = 0; l < kLanesUsed; ++l) {
        TestRng sig_rng(base_seed ^ (uint64_t(setting + 1) * 0xD1B54A32D192ED03ull) ^
                        (uint64_t(k + 1) * 0x94D049BB133111EBull) ^
                        (uint64_t(l + 1) * 0x2545F4914F6CDD1Dull));
        const int shape = int((setting + int(k) * 3 + l) % 4);
        const double freq = 31.0 + 17.0 * double(k) + 29.0 * double(l);
        const int period = 7 + int((setting + int(k) * 5 + l * 3) % 37);
        for (int i = 0; i < kTotal; ++i) {
          double v = 0.0;
          if (shape == 0) {
            v = std::sin(6.283185307179586 * freq * double(i) / double(rates[rate_index]));
          } else if (shape == 1) {
            v = (sig_rng.next() & 1u) ? 1.0 : -1.0;
          } else if (shape == 2) {
            v = ((i / period) % 2 == 0) ? 1.0 : -1.0;
          } else {
            const double x = std::fmod(double(i) * freq / double(rates[rate_index]), 1.0);
            v = 2.0 * x - 1.0;
          }
          inlets[k][size_t(l)][size_t(i)] = float(double(amp) * v);
        }
      }
    }
    Signals3 params(info.params.size(),
                    std::vector<std::vector<float>>(size_t(kLanesUsed),
                                                    std::vector<float>(size_t(kTotal), 0.0f)));
    for (size_t p = 0; p < params.size(); ++p) {
      const ParamInfo& pi = info.params[p];
      const bool moving = sweep && pi.unit != Unit::Choice && !held_still_in_moving(info, p);
      for (int l = 0; l < kLanesUsed; ++l) {
        for (int i = 0; i < kTotal; ++i) {
          float value = param_values[p];
          if (moving) {
            const double x = std::fmod(double(i) * 0.083 + 0.19 * double(p) + 0.13 * double(l), 1.0);
            const double tri = x < 0.5 ? 4.0 * x - 1.0 : 3.0 - 4.0 * x;
            const double t = 0.5 + 0.5 * tri;
            value = std::clamp(pi.min + (pi.max - pi.min) * float(t), pi.min, pi.max);
          }
          params[p][size_t(l)][size_t(i)] = value;
        }
      }
    }
    const std::string setting_text =
        "rate=" + std::to_string(int(rates[rate_index])) + " " + describe_values(info, param_values) +
        " amp=" + std::to_string(double(amp)) + " sweep=" + std::to_string(sweep ? 1 : 0);
    for (const DataVariant& data : by_rate[size_t(rate_index)]) {
      RenderRequest req;
      req.lanes = kLanesUsed;
      req.sample_rate = rates[rate_index];
      req.max_frames = kBlock;
      req.blocks.assign(size_t(kTotal / kBlock), kBlock);
      req.inlets = inlets;
      req.params = params;
      req.connected = connected;
      req.data = data.loaded.get();
      req.seed = base_seed ^ uint64_t(setting + 1) * 0x9E3779B97F4A7C15ull;
      req.module_id = uint32_t(setting);
      const RenderOutput out = render(entry, req);
      double setting_peak = 0.0;
      bool bad = false;
      Failure failure;
      failure.module = module;
      failure.check = "stability";
      failure.settings = setting_text + " data=" + data.name;
      for (size_t o = 0; o < out.outlets.size() && !bad; ++o) {
        for (size_t l = 0; l < out.outlets[o].size() && !bad; ++l) {
          for (int i = 0; i < out.frames; ++i) {
            const float x = out.outlets[o][l][size_t(i)];
            const uint32_t u = fbits(x);
            const uint32_t exponent = (u >> 23) & 0xFFu;
            const uint32_t mantissa = u & 0x7FFFFFu;
            const double ax = std::isfinite(x) ? std::fabs(double(x))
                                               : std::numeric_limits<double>::infinity();
            setting_peak = std::max(setting_peak, ax);
            if (exponent == 0xFFu) {
              bad = true;
              failure.lane = int(l);
              failure.frame = i;
              failure.settings += " outlet=" + std::string(info.outlets[o].id);
              failure.values = mantissa != 0 ? "NaN" : (u >> 31 ? "-Inf" : "Inf");
              failure.values += " value_bits=" + std::to_string(u);
              break;
            }
            if (exponent == 0 && mantissa != 0) {
              bad = true;
              failure.lane = int(l);
              failure.frame = i;
              failure.settings += " outlet=" + std::string(info.outlets[o].id);
              failure.values = "denormal bits=" + std::to_string(u);
              break;
            }
          }
        }
      }
      highest_peak = std::max(highest_peak, setting_peak);
      if (!bad && setting_peak > peak_limit) {
        bad = true;
        failure.values = "peak=" + std::to_string(setting_peak) + " > " + std::to_string(peak_limit);
      }
      if (bad) failures.push_back(std::move(failure));
    }
  }
  std::printf("PEAK %s %.6g\n", module.c_str(), highest_peak);
  return failures;
}

inline std::vector<Failure> check_no_allocation(const RegistryEntry& entry) {
  const ModuleInfo& info = *entry.info;
  const std::string module = info.type;
  constexpr int kLanesUsed = 4;
  struct Probe {
    bool bad = false;
    int block = -1;
    long allocations = 0;
    long deallocations = 0;
  };
  std::vector<Failure> failures;
  for (int block : {1, 16, 64}) {
    for (const DataVariant& data : data_variants(entry, Setup{48000.0f, block})) {
      RenderRequest req = base_request(info, kLanesUsed, block * 4, block, data,
                                       0xA110C8E0ull ^ fnv1a(module));
      req.inlets = audio_inlets(info, kLanesUsed, block * 4, req.sample_rate,
                                0xBABECAFEull ^ fnv1a(module), 0.9f);
      req.params = moving_params(info, kLanesUsed, block * 4, 1);
      Probe probe;
      req.process_probe = [](void* ctx, int index, long allocations, long deallocations) {
        Probe* p = static_cast<Probe*>(ctx);
        if (!p->bad && (allocations != 0 || deallocations != 0)) {
          p->bad = true;
          p->block = index;
          p->allocations = allocations;
          p->deallocations = deallocations;
        }
      };
      req.process_probe_ctx = &probe;
      (void)render(entry, req);
      if (probe.bad) {
        Failure f;
        f.module = module;
        f.check = "no_allocation";
        f.settings = "block=" + std::to_string(block) + " data=" + data.name;
        f.frame = probe.block * block;
        f.values = "allocations=" + std::to_string(probe.allocations) +
                   " deallocations=" + std::to_string(probe.deallocations);
        failures.push_back(std::move(f));
      }
    }
  }
  return failures;
}

}
