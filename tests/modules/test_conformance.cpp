// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/registry.h>

#include <cstddef>
#include <cstdlib>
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

void report(const std::vector<pmo::conformance::Failure>& failures) {
  for (const pmo::conformance::Failure& f : failures) {
    const std::string text = pmo::conformance::format_failure(f);
    CHECK_MESSAGE(false, text);
  }
}

}

TEST_CASE("conformance: 1 block size") {
  for (const pmo::RegistryEntry& entry : pmo::Registry::global().entries())
    report(pmo::conformance::check_block_size(entry));
}

TEST_CASE("conformance: 2 determinism") {
  for (const pmo::RegistryEntry& entry : pmo::Registry::global().entries())
    report(pmo::conformance::check_determinism(entry));
}

TEST_CASE("conformance: 3 lane independence") {
  for (const pmo::RegistryEntry& entry : pmo::Registry::global().entries())
    report(pmo::conformance::check_lane_independence(entry));
}

TEST_CASE("conformance: 4 lane reset") {
  for (const pmo::RegistryEntry& entry : pmo::Registry::global().entries())
    report(pmo::conformance::check_lane_reset(entry));
}

TEST_CASE("conformance: 5 scalar against SIMD") {
  for (const pmo::RegistryEntry& entry : pmo::Registry::global().entries())
    report(pmo::conformance::check_scalar_simd(entry));
}

TEST_CASE("conformance: 6 stability") {
  for (const pmo::RegistryEntry& entry : pmo::Registry::global().entries())
    report(pmo::conformance::check_stability(entry));
}

TEST_CASE("conformance: 7 no allocation") {
  for (const pmo::RegistryEntry& entry : pmo::Registry::global().entries())
    report(pmo::conformance::check_no_allocation(entry));
}
