// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <vector>

#include "string_modulation.h"
#include "support/parallel.h"

using namespace pmot::string_modulation;

namespace {

struct Found {
  double score = 0.0;
  Setting setting;
  Verdict verdict;
};

double score(const Verdict& v, int goal) {
  if (!v.finite) return 1.0e9;
  return goal <= 1 ? v.regrowth_db : goal == 2 ? v.final_db : v.peak;
}

std::vector<Found> measure(const std::vector<Setting>& settings, double seconds, int goal) {
  std::vector<Found> found(settings.size());
  pmot::parallel_for(int(settings.size()), [&](int i) {
    const Setting& s = settings[size_t(i)];
    const int frames = int(seconds * s.sample_rate / 16.0) * 16;
    const Verdict v = judge(render_impulse(s, frames), s.sample_rate);
    found[size_t(i)] = {score(v, goal), s, v};
  });
  return found;
}

void keep_worst(std::vector<Found>& pool, const std::vector<Found>& more, size_t size) {
  pool.insert(pool.end(), more.begin(), more.end());
  std::stable_sort(pool.begin(), pool.end(),
                   [](const Found& a, const Found& b) { return a.score > b.score; });
  if (pool.size() > size) pool.resize(size);
}

}

int main(int argc, char** argv) {
  const int count = argc > 1 ? std::atoi(argv[1]) : 1000;
  const double seconds = argc > 2 ? std::atof(argv[2]) : 30.0;
  const uint64_t seed = argc > 3 ? uint64_t(std::atoll(argv[3])) : 1;
  constexpr const char* kGoals[] = {"regrowth from 20 Hz up", "regrowth from 0.5 Hz up",
                                       "final level", "peak"};
  int broken = 0;
  long renders = 0;
  for (int goal = 0; goal < 4; ++goal) {
    Generator generate(seed + uint64_t(goal), goal == 0 ? 20.0 : 0.5);
    std::vector<Found> pool;
    for (int done = 0; done < count; done += 200) {
      std::vector<Setting> settings;
      for (int i = 0; i < std::min(200, count - done); ++i) settings.push_back(generate.setting());
      const auto found = measure(settings, seconds, goal);
      renders += long(found.size());
      for (const Found& f : found) broken += f.verdict.finite ? 0 : 1;
      keep_worst(pool, found, 12);
    }
    const double random_worst = pool.front().score;
    for (int round = 0; round < 10; ++round) {
      std::vector<Setting> settings;
      for (const Found& f : pool)
        for (int i = 0; i < 10; ++i)
          settings.push_back(generate.neighbour(f.setting, std::pow(0.6, round)));
      const auto found = measure(settings, seconds, goal);
      renders += long(found.size());
      for (const Found& f : found) broken += f.verdict.finite ? 0 : 1;
      keep_worst(pool, found, 12);
    }
    std::printf("goal %s: worst random %.4g, worst after local search %.4g\n", kGoals[goal],
                random_worst, pool.front().score);
    for (size_t i = 0; i < 3; ++i) {
      const Verdict& v = pool[i].verdict;
      std::printf("  finite=%d regrowth=%.2f dB final=%.2f dB peak=%.3f %s\n", int(v.finite),
                  v.regrowth_db, v.final_db, v.peak, describe(pool[i].setting).c_str());
    }
    std::fflush(stdout);
  }
  std::printf("renders %ld of %.0f s, non-finite %d\n", renders, seconds, broken);
  return broken == 0 ? 0 : 1;
}
