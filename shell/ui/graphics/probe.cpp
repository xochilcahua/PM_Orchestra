// SPDX-License-Identifier: GPL-3.0-or-later
#include <graphics/probe.h>
#include <pmo/denormals.h>

#include <algorithm>
#include <array>

namespace pmo::ui {

namespace {
constexpr int kBlock = 16;
using Block = std::array<f4, kBlock>;
}

std::vector<std::vector<float>> probe_module(const GraphicSource& source, float sample_rate, int frames,
                                             const std::vector<ProbeSignal>& inlets,
                                             const std::vector<ProbeSignal>& params) {
  const ModuleInfo& info = *source.entry.info;
  const size_t in_count = info.inlets.size(), param_count = info.params.size(), out_count = info.outlets.size();
  std::vector<int> structural(param_count, 0);
  std::vector<float> values(param_count);
  std::vector<const std::vector<float>*> moving(param_count, nullptr), feeding(in_count, nullptr);
  for (size_t p = 0; p < param_count; ++p) {
    values[p] = source.value(info.params[p].id);
    if (info.params[p].structural) structural[p] = int(values[p]);
    for (const ProbeSignal& signal : params)
      if (signal.port == info.params[p].id) moving[p] = &signal.samples;
  }
  for (size_t i = 0; i < in_count; ++i)
    for (const ProbeSignal& signal : inlets)
      if (signal.port == info.inlets[i].id) feeding[i] = &signal.samples;

  std::unique_ptr<ModuleInstance> instance = source.entry.make(1);
  instance->prepare(Setup{sample_rate, kBlock, structural});
  std::vector<Block> in(in_count), param(param_count), out(out_count);
  std::vector<const f4*> in_at, param_at;
  std::vector<f4*> out_at;
  for (const Block& b : in) in_at.push_back(b.data());
  for (Block& b : out) out_at.push_back(b.data());
  std::vector<LaneBits> steady(param_count, 0);
  for (size_t p = 0; p < param_count; ++p) {
    param[p].fill(f4(values[p]));
    param_at.push_back(param[p].data());
    if (moving[p] == nullptr) steady[p] = kAllLanes;
  }
  const std::unique_ptr<bool[]> connected(new bool[in_count + 1]());
  for (size_t i = 0; i < in_count; ++i) connected[i] = feeding[i] != nullptr;
  std::array<Rng, kLanes> rngs;
  for (int lane = 0; lane < kLanes; ++lane) rngs[size_t(lane)].seed(source.seed, source.module.id, uint32_t(lane));
  const Transport transport;
  const GroupSignals signals{kBlock,        in_at.data(), connected.get(), param_at.data(), steady.data(),
                             out_at.data(), rngs.data(),  &transport,      source.data};
  std::vector<std::vector<float>> result(out_count);
  for (auto& outlet : result) outlet.reserve(size_t(frames + kBlock));
  const DenormalGuard guard;
  const auto sample = [](const std::vector<float>& from, size_t at) { return at < from.size() ? from[at] : 0.0f; };
  for (int start = 0; start < frames; start += kBlock) {
    for (int i = 0; i < kBlock; ++i) {
      const size_t at = size_t(start + i);
      for (size_t n = 0; n < in_count; ++n) in[n][size_t(i)] = f4(feeding[n] ? sample(*feeding[n], at) : 0.0f);
      for (size_t p = 0; p < param_count; ++p)
        if (moving[p]) param[p][size_t(i)] = f4(sample(*moving[p], at));
    }
    instance->process(0, 1, signals);
    for (size_t n = 0; n < out_count; ++n)
      for (int i = 0; i < kBlock; ++i) result[n].push_back(out[n][size_t(i)][0]);
  }
  for (auto& outlet : result) outlet.resize(size_t(frames));
  return result;
}

}
