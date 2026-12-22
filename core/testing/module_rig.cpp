// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/denormals.h>
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <nlohmann/json.hpp>

#include "support/timing.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <fstream>
#include <limits>
#include <span>
#include <stdexcept>

namespace pmo::testing {

namespace {

void require(bool ok, const std::string& message) {
  if (!ok) throw std::invalid_argument("ModuleRig: " + message);
}

void put_u16(std::string& s, uint32_t v) {
  s += char(v & 0xFF);
  s += char((v >> 8) & 0xFF);
}
void put_u32(std::string& s, uint32_t v) {
  put_u16(s, v & 0xFFFF);
  put_u16(s, v >> 16);
}

}

ModuleRig::ModuleRig(const RegistryEntry& entry, const RigConfig& config)
    : entry_(entry), config_(config), groups_(groups_for(config.lanes)) {
  require(config.lanes >= 1, "needs at least one Lane");
  require(config.block >= 1 && config.block <= kMaxFrames && std::has_single_bit(unsigned(config.block)),
          "the block size must be a power of two from 1 to 64");
  const ModuleInfo& info = *entry.info;
  structural_.assign(info.params.size(), 0);
  for (size_t p = 0; p < info.params.size(); ++p)
    if (info.params[p].structural) structural_[p] = int(float(info.params[p].def));
  inlets_.resize(info.inlets.size());
  for (Stream& s : inlets_) s.samples.assign(kMaxFrames, f4(0.0f));
  for (const ParamInfo& p : info.params) {
    Stream s;
    s.samples.assign(kMaxFrames, f4(p.def));
    s.steady.assign(1, kAllLanes);
    params_.push_back(std::move(s));
  }
  connected_ = std::make_unique<bool[]>(info.inlets.size());
  outlets_.assign(info.outlets.size(), std::vector<f4>(size_t(config.block)));
  rngs_.resize(size_t(groups_) * kLanes);
  instance_ = entry_.make(config.lanes);
  instance_->prepare(Setup{config.sample_rate, config.block, std::span<const int>(structural_)});
}

ModuleRig::Stream ModuleRig::make_stream(const LaneSignals& signal, float fill, const std::string& what) const {
  require(int(signal.size()) == config_.lanes, what + " has " + std::to_string(signal.size()) + " Lanes, not " +
                                                   std::to_string(config_.lanes));
  Stream s;
  s.frames = int(signal[0].size());
  for (const auto& lane : signal) require(int(lane.size()) == s.frames, what + " has Lanes of different lengths");
  require(s.frames >= config_.block, what + " is shorter than one block");
  s.samples.reserve(size_t(groups_) * size_t(s.frames));
  for (int g = 0; g < groups_; ++g)
    for (int i = 0; i < s.frames; ++i) {
      float v[kLanes];
      for (int l = 0; l < kLanes; ++l) {
        const size_t lane = size_t(g * kLanes + l);
        v[l] = lane < signal.size() ? signal[lane][size_t(i)] : fill;
      }
      s.samples.push_back(f4::load(v));
    }
  return s;
}

void ModuleRig::set_inlet(int inlet, const LaneSignals& signal) {
  require(inlet >= 0 && inlet < int(inlets_.size()), "there is no Inlet " + std::to_string(inlet));
  inlets_[size_t(inlet)] = make_stream(signal, 0.0f, std::string("Inlet ") + entry_.info->inlets[size_t(inlet)].id);
  connected_[size_t(inlet)] = true;
}

void ModuleRig::set_param(int param, const LaneSignals& signal) {
  require(param >= 0 && param < int(params_.size()), "there is no Parameter " + std::to_string(param));
  const ParamInfo& info = entry_.info->params[size_t(param)];
  const std::string what = std::string("Parameter ") + info.id;
  for (const auto& lane : signal)
    for (const float v : lane) {
      if (!(v >= info.min && v <= info.max)) require(false, what + " is outside its range: " + std::to_string(v));
      if (info.unit == Unit::Choice && v != std::floor(v)) require(false, what + " is a Choice: whole numbers only");
    }
  Stream s = make_stream(signal, info.def, what);
  const int block = config_.block;
  const int blocks = s.frames / block;
  for (int g = 0; g < groups_; ++g)
    for (int b = 0; b < blocks; ++b) {
      const f4* x = s.samples.data() + ptrdiff_t(g) * s.frames + ptrdiff_t(b) * block;
      const f4 before = b > 0 ? x[-1] : x[0];
      LaneBits steady = kAllLanes;
      for (int i = 0; i < block; ++i) {
        const m4 same = x[i] == before;
        for (int l = 0; l < kLanes; ++l)
          if (!same[l]) steady = LaneBits(steady & ~(1u << l));
      }
      s.steady.push_back(steady);
    }
  params_[size_t(param)] = std::move(s);
  if (info.structural) {
    float value = info.def;
    if (!signal.empty() && !signal[0].empty()) value = std::clamp(signal[0][0], info.min, info.max);
    structural_[size_t(param)] = int(std::floor(value + 0.5f));
    instance_ = entry_.make(config_.lanes);
    instance_->prepare(Setup{config_.sample_rate, config_.block, std::span<const int>(structural_)});
  }
}

void ModuleRig::set_transport(std::function<Transport(int block)> transport) { transport_ = std::move(transport); }

void ModuleRig::set_data(std::string_view json) {
  require(entry_.load != nullptr, std::string(entry_.info->type) + " has no load()");
  std::string error;
  const Json parsed = Json::parse(json, nullptr, false);
  require(!parsed.is_discarded(), "the data is not valid JSON");
  std::shared_ptr<const void> loaded =
      load_data(entry_, parsed, Setup{config_.sample_rate, config_.block, std::span<const int>(structural_)},
                error);
  require(loaded != nullptr, "load() failed: " + error);
  data_ = std::move(loaded);
}

void ModuleRig::render(int frames, RigResult* result) {
  const int block = config_.block;
  require(frames > 0 && frames % block == 0, "the frame count must be a positive multiple of the block size");
  for (const auto* streams : {&inlets_, &params_})
    for (const Stream& s : *streams)
      require(s.frames == 0 || s.frames >= frames, "a signal is shorter than the " + std::to_string(frames) +
                                                       " frames to render");

  std::vector<const f4*> in(inlets_.size()), param(params_.size());
  std::vector<LaneBits> steady(params_.size());
  std::vector<f4*> out;
  for (auto& o : outlets_) out.push_back(o.data());
  Transport transport;
  GroupSignals signals;
  signals.frames = block;
  signals.inlets = in.data();
  signals.connected = connected_.get();
  signals.params = param.data();
  signals.steady = steady.data();
  signals.outlets = out.data();
  signals.transport = &transport;
  signals.data = data_.get();

  const DenormalGuard guard;
  for (int g = 0; g < groups_; ++g) instance_->reset(g, kAllLanes);
  for (size_t l = 0; l < rngs_.size(); ++l) rngs_[l].seed(config_.seed, config_.module_id, uint32_t(l));

  for (int b = 0; b < frames / block; ++b) {
    if (transport_) transport = transport_(b);
    for (int g = 0; g < groups_; ++g) {
      const auto at = [&](const Stream& s) {
        return s.frames == 0 ? s.samples.data() : s.samples.data() + ptrdiff_t(g) * s.frames + ptrdiff_t(b) * block;
      };
      for (size_t i = 0; i < in.size(); ++i) {
        size_t source = i;
        if (!connected_[i]) {
          const int copies = entry_.info->inlets[i].copies;
          if (copies >= 0 && copies < int(inlets_.size()) && copies != int(i)) source = size_t(copies);
        }
        in[i] = at(inlets_[source]);
      }
      for (size_t i = 0; i < param.size(); ++i) {
        const Stream& s = params_[i];
        param[i] = at(s);
        steady[i] = s.steady[s.frames == 0 ? 0 : size_t(g) * size_t(s.frames / block) + size_t(b)];
      }
      signals.rngs = rngs_.data() + g * kLanes;
      const int lanes = std::min(kLanes, config_.lanes - g * kLanes);
      instance_->process(g, LaneBits((1u << lanes) - 1), signals);

      if (result == nullptr) continue;
      for (size_t o = 0; o < out.size(); ++o)
        for (int i = 0; i < block; ++i) {
          float v[kLanes];
          out[o][i].store(v);
          for (int l = 0; l < lanes; ++l)
            result->outlets[o][size_t(g * kLanes + l)][size_t(b) * size_t(block) + size_t(i)] = v[l];
        }
    }
  }
}

RigResult ModuleRig::run(int frames) {
  RigResult r;
  r.lanes = config_.lanes;
  r.frames = frames;
  r.sample_rate = config_.sample_rate;
  const std::vector<float> lane(size_t(std::max(frames, 0)));
  r.outlets.assign(outlets_.size(), LaneSignals(size_t(config_.lanes), lane));
  render(frames, &r);
  return r;
}

double ModuleRig::bench(double seconds) {
  const int blocks = std::max(1, int(seconds * double(config_.sample_rate) / config_.block + 1e-6));
  const int frames = blocks * config_.block;
  const auto measure = [&](int passes) {
    const double start = pmo_test::thread_cpu_seconds();
    for (int i = 0; i < passes; ++i) render(frames, nullptr);
    return pmo_test::thread_cpu_seconds() - start;
  };
  int passes = 1;
  while (measure(passes) < 0.01 && passes < (1 << 20)) passes *= 2;
  double best = std::numeric_limits<double>::infinity();
  for (int i = 0; i < 7; ++i) best = std::min(best, measure(passes));
  const double audio_seconds = double(passes) * frames / double(config_.sample_rate);
  return best * 1e9 / (audio_seconds * config_.lanes);
}

int ModuleRig::max_silent_frames() const {
  int most = 0;
  for (int l = 0; l < config_.lanes; ++l) most = std::max(most, instance_->max_silent_frames(l));
  return most;
}

bool RigResult::write_wav(const std::string& path, int outlet) const {
  if (outlet < 0 || outlet >= int(outlets.size())) return false;
  const uint64_t data_bytes = uint64_t(lanes) * uint64_t(frames) * 4;
  if (lanes > 0xFFFF / 4 || data_bytes > 0xFFFFFF00u) return false;
  const uint32_t rate = uint32_t(std::lround(sample_rate));
  std::string s;
  s.reserve(size_t(data_bytes) + 58);
  s += "RIFF";
  put_u32(s, uint32_t(data_bytes) + 50);
  s += "WAVEfmt ";
  put_u32(s, 18);
  put_u16(s, 3);
  put_u16(s, uint32_t(lanes));
  put_u32(s, rate);
  put_u32(s, rate * 4 * uint32_t(lanes));
  put_u16(s, 4 * uint32_t(lanes));
  put_u16(s, 32);
  put_u16(s, 0);
  s += "fact";
  put_u32(s, 4);
  put_u32(s, uint32_t(frames));
  s += "data";
  put_u32(s, uint32_t(data_bytes));
  for (int i = 0; i < frames; ++i)
    for (const auto& lane : outlets[size_t(outlet)]) put_u32(s, std::bit_cast<uint32_t>(lane[size_t(i)]));
  std::ofstream f(path, std::ios::binary | std::ios::trunc);
  f.write(s.data(), std::streamsize(s.size()));
  f.close();
  return bool(f);
}

}
