// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/module.h>
#include <pmo/module_instance.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "conformance.h"

#if defined(__APPLE__)
#include <malloc/malloc.h>
#endif

namespace {

void* probe_allocate(std::size_t n, std::size_t align) {
  if (pmo::conformance::alloc_probe::active) ++pmo::conformance::alloc_probe::allocations;
  if (n == 0) n = 1;
  void* p = nullptr;
  if (align <= alignof(std::max_align_t)) {
    p = std::malloc(n);
  } else {
    const std::size_t rounded = ((n + align - 1) / align) * align;
    p = std::aligned_alloc(align, rounded);
  }
  if (!p) throw std::bad_alloc();
  return p;
}

void probe_release(void* p) noexcept {
  if (pmo::conformance::alloc_probe::active) ++pmo::conformance::alloc_probe::deallocations;
  std::free(p);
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

void* probe_malloc(std::size_t n) {
  if (pmo::conformance::alloc_probe::active) ++pmo::conformance::alloc_probe::allocations;
  return malloc_zone_malloc(malloc_default_zone(), n != 0 ? n : 1);
}

void* probe_calloc(std::size_t n, std::size_t size) {
  if (pmo::conformance::alloc_probe::active) ++pmo::conformance::alloc_probe::allocations;
  return malloc_zone_calloc(malloc_default_zone(), n, size);
}

void* probe_realloc(void* p, std::size_t n) {
  if (pmo::conformance::alloc_probe::active) ++pmo::conformance::alloc_probe::allocations;
  malloc_zone_t* zone = p != nullptr ? malloc_zone_from_ptr(p) : malloc_default_zone();
  if (zone == nullptr) zone = malloc_default_zone();
  return malloc_zone_realloc(zone, p, n != 0 ? n : 1);
}

void probe_free(void* p) {
  if (pmo::conformance::alloc_probe::active) ++pmo::conformance::alloc_probe::deallocations;
  if (p == nullptr) return;
  malloc_zone_t* zone = malloc_zone_from_ptr(p);
  if (zone != nullptr) malloc_zone_free(zone, p);
}

}

#define PMO_DYLD_INTERPOSE(replacement, replacee)                                             \
  __attribute__((used)) static struct {                                                       \
    const void* replacement;                                                                  \
    const void* replacee;                                                                     \
  } pmo_interpose_##replacee __attribute__((section("__DATA,__interpose"))) = {                \
      reinterpret_cast<const void*>(reinterpret_cast<uintptr_t>(&replacement)),               \
      reinterpret_cast<const void*>(reinterpret_cast<uintptr_t>(&replacee))}

PMO_DYLD_INTERPOSE(probe_malloc, malloc);
PMO_DYLD_INTERPOSE(probe_calloc, calloc);
PMO_DYLD_INTERPOSE(probe_realloc, realloc);
PMO_DYLD_INTERPOSE(probe_free, free);
#endif

namespace {

using namespace pmo;
using namespace pmo::conformance;

struct FaultBlockSizeInfo {
  enum In { kIn };
  enum Param { kGain };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ParamInfo params[] = {{"gain", "Gain", 0.0f, 2.0f, 1.0f}};
};

struct FaultBlockSize : FaultBlockSizeInfo {
  static constexpr ModuleInfo info = {"fault_block_size", "Fault Block Size", inlets, outlets, params};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    const int n = (io.frames / 4) * 4;
    for (int i = 0; i < n; ++i) io.out(kOut)[i] = io.in(kIn)[i] * io.param(kGain)[i];
    for (int i = n; i < io.frames; ++i) io.out(kOut)[i] = 0.0f;
  }
};

struct FaultBlockSizeOk : FaultBlockSizeInfo {
  static constexpr ModuleInfo info = {"fault_block_size_ok", "Fault Block Size Ok", inlets, outlets, params};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) io.out(kOut)[i] = io.in(kIn)[i] * io.param(kGain)[i];
  }
};

inline float g_fault_drift = 0.0f;

struct FaultDeterminismInfo {
  enum In { kIn };
  enum Param { kGain };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ParamInfo params[] = {{"gain", "Gain", 0.0f, 2.0f, 1.0f}};
};

struct FaultDeterminism : FaultDeterminismInfo {
  static constexpr ModuleInfo info = {"fault_determinism", "Fault Determinism", inlets, outlets, params};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    g_fault_drift += 0.001f;
    for (int i = 0; i < io.frames; ++i)
      io.out(kOut)[i] = io.in(kIn)[i] * io.param(kGain)[i] + g_fault_drift;
  }
};

struct FaultDeterminismOk : FaultDeterminismInfo {
  static constexpr ModuleInfo info = {"fault_determinism_ok", "Fault Determinism Ok", inlets, outlets, params};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    for (int i = 0; i < io.frames; ++i)
      io.out(kOut)[i] = io.in(kIn)[i] * io.param(kGain)[i];
  }
};

inline float g_fault_lane_shared = 0.0f;

struct FaultLaneInfo {
  enum In { kIn };
  enum Param { kGain };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ParamInfo params[] = {{"gain", "Gain", 0.0f, 2.0f, 1.0f}};
};

struct FaultLaneIndependence : FaultLaneInfo {
  static constexpr ModuleInfo info = {"fault_lane_independence", "Fault Lane Independence", inlets, outlets, params};
  void prepare(const Setup&) {}
  void reset() { g_fault_lane_shared = 0.0f; }
  void process(const LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) {
      g_fault_lane_shared = 0.9f * g_fault_lane_shared + 0.1f * io.in(kIn)[i];
      io.out(kOut)[i] = io.in(kIn)[i] * io.param(kGain)[i] + g_fault_lane_shared;
    }
  }
};

struct FaultLaneIndependenceOk : FaultLaneInfo {
  static constexpr ModuleInfo info = {"fault_lane_independence_ok", "Fault Lane Independence Ok", inlets, outlets, params};
  void prepare(const Setup&) {}
  void reset() { state_ = 0.0f; }
  void process(const LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) {
      state_ = 0.9f * state_ + 0.1f * io.in(kIn)[i];
      io.out(kOut)[i] = io.in(kIn)[i] * io.param(kGain)[i] + state_;
    }
  }
  float state_ = 0.0f;
};

struct FaultReset : FaultLaneInfo {
  static constexpr ModuleInfo info = {"fault_lane_reset", "Fault Lane Reset", inlets, outlets, params};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) {
      state_ = 0.5f * state_ + io.in(kIn)[i];
      io.out(kOut)[i] = io.in(kIn)[i] * io.param(kGain)[i] + state_;
    }
  }
  float state_ = 0.0f;
};

struct FaultResetOk : FaultLaneInfo {
  static constexpr ModuleInfo info = {"fault_lane_reset_ok", "Fault Lane Reset Ok", inlets, outlets, params};
  void prepare(const Setup&) {}
  void reset() { state_ = 0.0f; }
  void process(const LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) {
      state_ = 0.5f * state_ + io.in(kIn)[i];
      io.out(kOut)[i] = io.in(kIn)[i] * io.param(kGain)[i] + state_;
    }
  }
  float state_ = 0.0f;
};

struct FaultSteadyCache : FaultLaneInfo {
  static constexpr ModuleInfo info = {"fault_steady_cache", "Fault Steady Cache", inlets, outlets, params};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    if (io.steady(kGain)) cached_ = io.value(kGain);
    for (int i = 0; i < io.frames; ++i) io.out(kOut)[i] = io.in(kIn)[i] * cached_;
  }
  float cached_ = 0.0f;
};

struct FaultSteadyCacheOk : FaultLaneInfo {
  static constexpr ModuleInfo info = {"fault_steady_cache_ok", "Fault Steady Cache Ok", inlets, outlets, params};
  void prepare(const Setup&) {}
  void reset() { cached_ = 0.0f; }
  void process(const LaneIo& io) {
    if (!io.steady(kGain)) cached_ = io.value(kGain);
    for (int i = 0; i < io.frames; ++i) io.out(kOut)[i] = io.in(kIn)[i] * cached_;
  }
  float cached_ = 0.0f;
};

struct FaultSimdScalar : FaultLaneInfo {
  static constexpr ModuleInfo info = {"fault_scalar_simd", "Fault Scalar Simd", inlets, outlets, params};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) io.out(kOut)[i] = io.in(kIn)[i] * io.param(kGain)[i];
  }
};

struct FaultSimdBroken : FaultLaneInfo {
  static constexpr ModuleInfo info = {"fault_scalar_simd", "Fault Scalar Simd", inlets, outlets, params};
  void prepare(const Setup&) {}
  void reset(m4) {}
  void process(const GroupIo& io) {
    const f4* in = io.in(kIn);
    const f4* gain = io.param(kGain);
    f4* out = io.out(kOut);
    for (int i = 0; i < io.frames; ++i) out[i] = in[i] * gain[i] + f4(0.001f);
  }
};

struct FaultSimdScalarOk : FaultLaneInfo {
  static constexpr ModuleInfo info = {"fault_scalar_simd_ok", "Fault Scalar Simd Ok", inlets, outlets, params};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) io.out(kOut)[i] = io.in(kIn)[i] * io.param(kGain)[i];
  }
};

struct FaultSimdOk : FaultLaneInfo {
  static constexpr ModuleInfo info = {"fault_scalar_simd_ok", "Fault Scalar Simd Ok", inlets, outlets, params};
  void prepare(const Setup&) {}
  void reset(m4) {}
  void process(const GroupIo& io) {
    const f4* in = io.in(kIn);
    const f4* gain = io.param(kGain);
    f4* out = io.out(kOut);
    for (int i = 0; i < io.frames; ++i) out[i] = in[i] * gain[i];
  }
};

struct FaultStabilityInfo {
  enum In { kIn };
  enum Param { kGain };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ParamInfo params[] = {{"gain", "Gain", 0.0f, 128.0f, 1.0f}};
};

struct FaultStability : FaultStabilityInfo {
  static constexpr ModuleInfo info = {"fault_stability", "Fault Stability", inlets, outlets, params};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) io.out(kOut)[i] = io.in(kIn)[i] * io.param(kGain)[i];
  }
};

struct FaultStabilityOk : FaultStabilityInfo {
  static constexpr ModuleInfo info = {"fault_stability_ok", "Fault Stability Ok", inlets, outlets, params};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) {
      const float y = io.in(kIn)[i] * io.param(kGain)[i];
      io.out(kOut)[i] = std::clamp(y, -32.0f, 32.0f);
    }
  }
};

struct FaultAllocation : FaultLaneInfo {
  static constexpr ModuleInfo info = {"fault_allocation", "Fault Allocation", inlets, outlets, params};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    scratch_ = std::make_unique<float[]>(8);
    for (int i = 0; i < io.frames; ++i) {
      scratch_[size_t(i % 8)] = io.in(kIn)[i];
      io.out(kOut)[i] = scratch_[size_t(i % 8)] * io.param(kGain)[i];
    }
  }
  std::unique_ptr<float[]> scratch_;
};

struct FaultAllocationOk : FaultLaneInfo {
  static constexpr ModuleInfo info = {"fault_allocation_ok", "Fault Allocation Ok", inlets, outlets, params};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) io.out(kOut)[i] = io.in(kIn)[i] * io.param(kGain)[i];
  }
};

template <class Fn>
void expect_report(const RegistryEntry& broken, const RegistryEntry& ok, const char* check, Fn fn) {
  const std::vector<Failure> bad = fn(broken);
  bool found = false;
  for (const Failure& f : bad)
    if (f.module == broken.info->type && f.check == check) found = true;
  const std::string missing =
      std::string("broken Module ") + broken.info->type + " was not reported by " + check;
  CHECK_MESSAGE(found, missing);
  if (!found)
    for (const Failure& f : bad) {
      const std::string text = format_failure(f);
      CHECK_MESSAGE(false, text);
    }
  const std::vector<Failure> good = fn(ok);
  for (const Failure& f : good) {
    const std::string text = format_failure(f);
    CHECK_MESSAGE(false, text);
  }
}

}

TEST_CASE("conformance_faults: each check reports its broken Module and passes its correct twin") {
  expect_report(entry_of<FaultBlockSize>(), entry_of<FaultBlockSizeOk>(), "block_size",
                [](const RegistryEntry& e) { return check_block_size(e); });
  expect_report(entry_of<FaultDeterminism>(), entry_of<FaultDeterminismOk>(), "determinism",
                [](const RegistryEntry& e) { return check_determinism(e); });
  expect_report(entry_of<FaultLaneIndependence>(), entry_of<FaultLaneIndependenceOk>(),
                "lane_independence",
                [](const RegistryEntry& e) { return check_lane_independence(e); });
  expect_report(entry_of<FaultReset>(), entry_of<FaultResetOk>(), "lane_reset",
                [](const RegistryEntry& e) { return check_lane_reset(e); });
  expect_report(entry_of<FaultSteadyCache>(), entry_of<FaultSteadyCacheOk>(), "lane_reset",
                [](const RegistryEntry& e) { return check_lane_reset(e); });
  expect_report(entry_of<FaultStability>(), entry_of<FaultStabilityOk>(), "stability",
                [](const RegistryEntry& e) { return check_stability(e); });
  expect_report(entry_of<FaultAllocation>(), entry_of<FaultAllocationOk>(), "no_allocation",
                [](const RegistryEntry& e) { return check_no_allocation(e); });

  const RegistryEntry bad_scalar = entry_of<FaultSimdScalar>();
  const RegistryEntry bad_simd = entry_of<FaultSimdBroken>();
  const std::vector<Failure> bad_pair = check_scalar_simd(bad_scalar, bad_simd);
  bool found = false;
  for (const Failure& f : bad_pair)
    if (f.module == bad_scalar.info->type && f.check == "scalar_simd") found = true;
  CHECK(found);
  const RegistryEntry ok_scalar = entry_of<FaultSimdScalarOk>();
  const RegistryEntry ok_simd = entry_of<FaultSimdOk>();
  const std::vector<Failure> ok_pair = check_scalar_simd(ok_scalar, ok_simd);
  for (const Failure& f : ok_pair) {
    const std::string text = format_failure(f);
    CHECK_MESSAGE(false, text);
  }
}
