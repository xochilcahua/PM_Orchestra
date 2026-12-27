// SPDX-License-Identifier: GPL-3.0-or-later
#include "patch_generator.h"
#include "runner.h"
#include "../support/settings_isolation.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#ifndef PMO_GALLERY_DIR
#define PMO_GALLERY_DIR "gallery"
#endif

#ifndef PMO_RANDOM_CHANGES_OUT_DIR
#define PMO_RANDOM_CHANGES_OUT_DIR "."
#endif

namespace {

constexpr uint64_t kDefaultFirstSeed = 1;
constexpr uint64_t kDefaultCount = 16;

bool parse_u64(const char* text, uint64_t& out) {
  if (text == nullptr || text[0] == '\0') return false;
  char* end = nullptr;
  const unsigned long long value = std::strtoull(text, &end, 10);
  if (end == text || *end != '\0') return false;
  out = uint64_t(value);
  return true;
}

bool parse_seconds(const char* text, double& out) {
  if (text == nullptr || text[0] == '\0') return false;
  char* end = nullptr;
  const double value = std::strtod(text, &end);
  if (end == text || *end != '\0' || !(value >= 0.0)) return false;
  out = value;
  return true;
}

}

int main(int argc, char** argv) {
  const std::string settings_dir = pmo::test_support::fresh_settings_dir("plugin_random_changes");
  pmo::test_support::set_env_text("PMO_SETTINGS_DIR", settings_dir);
  pmo::test_support::set_env_text("HOME", settings_dir + "/home");
  pmo::test_support::set_env_text("PMO_SETTINGS_GUARD", "1");
  pmo::test_support::set_env_text("PMO_FILE_PANEL", "off");
  const auto cleanup = [&] {
    std::error_code ec;
    std::filesystem::remove_all(settings_dir, ec);
  };

  uint64_t first_seed = kDefaultFirstSeed;
  uint64_t count = kDefaultCount;
  double budget_seconds = 0.0;
  if (argc >= 2 && !parse_u64(argv[1], first_seed)) {
    std::fprintf(stderr, "usage: test_plugin_random_changes [first_seed [count [seconds]]]\n");
    cleanup();
    return 2;
  }
  if (argc == 2) {
    count = 1;
  } else if (argc >= 3 && !parse_u64(argv[2], count)) {
    std::fprintf(stderr, "invalid seed count: %s\n", argv[2]);
    cleanup();
    return 2;
  }
  if (argc >= 4 && !parse_seconds(argv[3], budget_seconds)) {
    std::fprintf(stderr, "invalid seconds budget: %s\n", argv[3]);
    cleanup();
    return 2;
  }
  if (argc > 4) {
    std::fprintf(stderr, "usage: test_plugin_random_changes [first_seed [count [seconds]]]\n");
    cleanup();
    return 2;
  }

  pmo::random_changes::RunOptions options;
  options.gallery_dir = PMO_GALLERY_DIR;
  options.out_dir = PMO_RANDOM_CHANGES_OUT_DIR;
  const std::vector<pmo::random_changes::FactoryPresetEntry> presets =
      pmo::random_changes::load_factory_presets(options.gallery_dir);

  const auto start = std::chrono::steady_clock::now();
  uint64_t ran = 0;
  uint64_t threaded_ran = 0;
  uint64_t total_steps = 0;
  for (uint64_t i = 0; i < count; ++i) {
    if (budget_seconds > 0.0 && i > 0) {
      const double elapsed =
          std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
      if (elapsed >= budget_seconds) break;
    }
    const uint64_t seed = first_seed + i;
    bool threaded = false;
    int steps = 0;
    const std::optional<pmo::random_changes::Failure> failure =
        pmo::random_changes::run_seed(seed, presets, options, threaded, steps);
    ++ran;
    if (threaded) ++threaded_ran;
    total_steps += uint64_t(steps);
    if (failure) {
      const std::string path = pmo::random_changes::dump_failure_patch(*failure, options.out_dir);
      pmo::random_changes::print_failure(*failure, path);
      cleanup();
      return 1;
    }
  }
  const double elapsed =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  std::printf("plugin_random_changes: OK seeds=%llu (threaded=%llu) steps=%llu presets=%zu elapsed=%.2fs\n",
              static_cast<unsigned long long>(ran), static_cast<unsigned long long>(threaded_ran),
              static_cast<unsigned long long>(total_steps), presets.size(), elapsed);
  cleanup();
  return 0;
}
