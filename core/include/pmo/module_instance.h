// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/module.h>

#include <algorithm>
#include <utility>
#include <vector>

namespace pmo {

struct GroupSignals {
  int frames = 0;
  const f4* const* inlets = nullptr;
  const bool* connected = nullptr;
  const f4* const* params = nullptr;
  const LaneBits* steady = nullptr;
  f4* const* outlets = nullptr;
  Rng* rngs = nullptr;
  const Transport* transport = nullptr;
  const void* data = nullptr;
};

class ModuleInstance {
 public:
  virtual ~ModuleInstance() = default;

  virtual void prepare(const Setup& setup) = 0;

  virtual void reset(int group, LaneBits lanes) = 0;
  virtual void process(int group, LaneBits active, const GroupSignals& signals) = 0;
  virtual int max_silent_frames(int lane) const = 0;
};

inline LaneIo::LaneIo(const GroupSignals& s, int lane, bool fresh, const float* in, const float* param, float* out,
                      ptrdiff_t stride)
    : frames(s.frames), in_(in), param_(param), out_(out), stride_(stride), s_(&s), lane_(lane), fresh_(fresh) {}
inline bool LaneIo::connected(int inlet) const { return s_->connected[inlet]; }
inline bool LaneIo::steady(int p) const { return !fresh_ && ((s_->steady[p] >> lane_) & 1) != 0; }
inline Rng& LaneIo::rng() const { return s_->rngs[lane_]; }
inline const Transport& LaneIo::transport() const { return *s_->transport; }
template <class D>
inline const D* LaneIo::data() const {
  return static_cast<const D*>(s_->data);
}

inline GroupIo::GroupIo(const GroupSignals& s, LaneBits fresh) : frames(s.frames), s_(&s), fresh_(fresh) {}
inline const f4* GroupIo::in(int inlet) const { return s_->inlets[inlet]; }
inline bool GroupIo::connected(int inlet) const { return s_->connected[inlet]; }
inline const f4* GroupIo::param(int p) const { return s_->params[p]; }
inline bool GroupIo::steady(int p) const { return fresh_ == 0 && (s_->steady[p] & kAllLanes) == kAllLanes; }
inline LaneBits GroupIo::steady_lanes(int p) const { return s_->steady[p]; }
inline LaneBits GroupIo::fresh() const { return fresh_; }
inline const GroupSignals& GroupIo::signals() const { return *s_; }
inline f4* GroupIo::out(int outlet) const { return s_->outlets[outlet]; }
inline GroupRng GroupIo::rng() const { return GroupRng(s_->rngs); }
inline const Transport& GroupIo::transport() const { return *s_->transport; }
template <class D>
inline const D* GroupIo::data() const {
  return static_cast<const D*>(s_->data);
}

constexpr int groups_for(int lanes) { return (lanes + kLanes - 1) / kLanes; }

namespace detail {

void deinterleave(const f4* src, int frames, float* rows, ptrdiff_t stride);
void interleave(const float* rows, ptrdiff_t stride, int frames, LaneBits active, f4* dst);

template <class M>
int max_silent_frames_of(const M& m) {
  if constexpr (requires { { m.max_silent_frames() } -> std::convertible_to<int>; })
    return m.max_silent_frames();
  else
    return 0;
}

template <ScalarModule M>
class ScalarInstance final : public ModuleInstance {
 public:
  explicit ScalarInstance(int lanes)
      : modules_(static_cast<size_t>(lanes)), fresh_(static_cast<size_t>(groups_for(lanes)), kAllLanes) {}

  void prepare(const Setup& setup) override {
    stride_ = (setup.max_frames + 3) & ~3;
    const size_t signals = M::info.inlets.size() + M::info.params.size() + M::info.outlets.size();
    rows_.assign(signals * kLanes * static_cast<size_t>(stride_), 0.0f);
    for (M& m : modules_) {
      m.prepare(setup);
      m.reset();
    }
  }

  void reset(int group, LaneBits lanes) override {
    fresh_[static_cast<size_t>(group)] |= lanes;
    for (int l = 0; l < kLanes; ++l)
      if (((lanes >> l) & 1) != 0 && index(group, l) < modules_.size()) modules_[index(group, l)].reset();
  }

  void process(int group, LaneBits active, const GroupSignals& s) override {
    const size_t first_lane = static_cast<size_t>(group) * kLanes;
    const size_t lanes_here =
        first_lane < modules_.size() ? std::min<size_t>(kLanes, modules_.size() - first_lane) : 0;
    LaneBits existing = 0;
    for (size_t l = 0; l < lanes_here; ++l) existing = LaneBits(existing | (1u << l));
    active = LaneBits(active & existing);
    const int inlets = int(M::info.inlets.size());
    const int params = int(M::info.params.size());
    const int outlets = int(M::info.outlets.size());
    const ptrdiff_t signal = kLanes * stride_;
    float* const in = rows_.data();
    float* const param = in + inlets * signal;
    float* const out = param + params * signal;
    for (int i = 0; i < inlets; ++i) deinterleave(s.inlets[i], s.frames, in + i * signal, stride_);
    for (int i = 0; i < params; ++i) deinterleave(s.params[i], s.frames, param + i * signal, stride_);

    LaneBits& fresh = fresh_[static_cast<size_t>(group)];
    for (int l = 0; l < kLanes; ++l) {
      if (((active >> l) & 1) == 0) continue;
      const ptrdiff_t row = l * stride_;
      modules_[index(group, l)].process(
          LaneIo(s, l, ((fresh >> l) & 1) != 0, in + row, param + row, out + row, signal));
    }
    fresh = LaneBits(fresh & ~active);

    for (int i = 0; i < outlets; ++i) interleave(out + i * signal, stride_, s.frames, active, s.outlets[i]);
  }

  int max_silent_frames(int lane) const override {
    return max_silent_frames_of(modules_[static_cast<size_t>(lane)]);
  }

 private:
  static_assert(__STDCPP_DEFAULT_NEW_ALIGNMENT__ >= 16, "rows_ must be 16-byte aligned");
  static size_t index(int group, int lane) { return static_cast<size_t>(group * kLanes + lane); }

  std::vector<M> modules_;
  std::vector<LaneBits> fresh_;
  std::vector<float> rows_;
  ptrdiff_t stride_ = 0;
};

template <SimdModule M>
class SimdInstance final : public ModuleInstance {
 public:
  explicit SimdInstance(int lanes)
      : modules_(static_cast<size_t>(groups_for(lanes))), fresh_(modules_.size(), kAllLanes) {}

  void prepare(const Setup& setup) override {
    for (M& m : modules_) {
      m.prepare(setup);
      m.reset(m4::all());
    }
  }

  void reset(int group, LaneBits lanes) override {
    fresh_[static_cast<size_t>(group)] |= lanes;
    modules_[static_cast<size_t>(group)].reset(
        m4((lanes & 1) != 0, (lanes & 2) != 0, (lanes & 4) != 0, (lanes & 8) != 0));
  }

  void process(int group, LaneBits   , const GroupSignals& s) override {
    LaneBits& fresh = fresh_[static_cast<size_t>(group)];
    modules_[static_cast<size_t>(group)].process(GroupIo(s, fresh));
    fresh = 0;
  }

  int max_silent_frames(int lane) const override {
    const M& group = modules_[static_cast<size_t>(lane / kLanes)];
    if constexpr (requires { { group.max_silent_frames(lane) } -> std::convertible_to<int>; })
      return group.max_silent_frames(lane % kLanes);
    else
      return max_silent_frames_of(group);
  }

 private:
  std::vector<M> modules_;
  std::vector<LaneBits> fresh_;
};

}

enum class Form : uint8_t { Scalar, Simd };

struct RegistryEntry {
  const ModuleInfo* info = nullptr;
  Form form = Form::Scalar;
  std::unique_ptr<ModuleInstance> (*make)(int lanes) = nullptr;
  std::shared_ptr<const void> (*load)(const Json& data, const Setup& setup) = nullptr;
};

template <class M>
RegistryEntry entry_of() {
  static_assert(ScalarModule<M> || SimdModule<M>,
                "a Module needs a default constructor, a static `info`, prepare(const Setup&), and either "
                "reset() with process(const LaneIo&) or reset(m4) with process(const GroupIo&)");
  static_assert(!(ScalarModule<M> && SimdModule<M>), "a Module has one form, not both");
  static_assert(!requires { &M::max_silent_frames; } ||
                    requires(const M& m) { { m.max_silent_frames() } -> std::convertible_to<int>; } ||
                    (SimdModule<M> &&
                     requires(const M& m) { { m.max_silent_frames(0) } -> std::convertible_to<int>; }),
                "the signature is: int max_silent_frames() const, or with int lane in the SIMD form");
  constexpr bool has_load = requires(const Json& j, const Setup& s) {
    { M::load(j, s) } -> std::convertible_to<std::shared_ptr<const void>>;
  };
  static_assert(has_load || !requires { &M::load; },
                "the signature is: static std::shared_ptr<const Data> load(const Json&, const Setup&)");

  RegistryEntry e;
  e.info = &M::info;
  if constexpr (ScalarModule<M>) {
    e.form = Form::Scalar;
    e.make = [](int lanes) -> std::unique_ptr<ModuleInstance> {
      return std::make_unique<detail::ScalarInstance<M>>(lanes);
    };
  } else {
    e.form = Form::Simd;
    e.make = [](int lanes) -> std::unique_ptr<ModuleInstance> {
      return std::make_unique<detail::SimdInstance<M>>(lanes);
    };
  }
  if constexpr (has_load)
    e.load = [](const Json& j, const Setup& s) -> std::shared_ptr<const void> { return M::load(j, s); };
  return e;
}

namespace detail {
bool register_module(const RegistryEntry& entry);
}

}
