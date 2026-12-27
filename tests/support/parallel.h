// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <thread>
#include <vector>

namespace pmot {

template <class Fn>
void parallel_for(int count, Fn fn) {
  const unsigned hardware = std::thread::hardware_concurrency();
  const int workers = std::max(1, std::min(count, int(hardware ? hardware : 1)));
  if (workers <= 1) {
    for (int i = 0; i < count; ++i) fn(i);
    return;
  }
  std::vector<std::thread> threads;
  threads.reserve(size_t(workers));
  for (int worker = 0; worker < workers; ++worker)
    threads.emplace_back([&, worker] {
      for (int i = worker; i < count; i += workers) fn(i);
    });
  for (std::thread& thread : threads) thread.join();
}

}
