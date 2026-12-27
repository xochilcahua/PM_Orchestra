// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <pmo/rng.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace pmo::random_changes {

class Random {
 public:
  explicit Random(uint64_t seed) : rng_(seed, 0x52414E44u, 0) {}

  uint32_t u32() { return rng_.next_u32(); }
  uint64_t u64() { return (uint64_t(u32()) << 32) | uint64_t(u32()); }
  bool chance(double probability) { return double(rng_.uniform()) < probability; }

  int range(int lo, int hi) {
    if (hi <= lo) return lo;
    const uint64_t span = uint64_t(int64_t(hi) - int64_t(lo)) + 1u;
    return lo + int(uint64_t(u32()) % span);
  }

  size_t index(size_t count) {
    if (count == 0) return 0;
    return size_t(uint64_t(u32()) % uint64_t(count));
  }

  double uniform(double lo, double hi) {
    return lo + (hi - lo) * double(rng_.uniform());
  }

 private:
  pmo::Rng rng_;
};

struct Failure {
  uint64_t seed = 0;
  int step = -1;
  std::string reason;
  std::vector<std::string> steps;
  std::string patch_text;
};

}
