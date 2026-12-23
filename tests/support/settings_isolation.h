// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <string>

namespace pmo::test_support {

inline void set_env_text(const char* name, const std::string& value) {
#if defined(_WIN32)
  _putenv_s(name, value.c_str());
#else
  ::setenv(name, value.c_str(), 1);
#endif
}

inline std::string fresh_settings_dir(const char* tag) {
  static std::atomic<unsigned long long> sequence{0};
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const unsigned long long n = sequence.fetch_add(1, std::memory_order_relaxed);
  const std::filesystem::path dir =
      std::filesystem::temp_directory_path() / "pmo-orchestra-test-settings" /
      (std::string(tag != nullptr ? tag : "test") + "-" + std::to_string(stamp) + "-" + std::to_string(n));
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  return dir.string();
}

inline void isolate_settings_unless_set(const char* tag) {
  const char* existing = std::getenv("PMO_SETTINGS_DIR");
  if (existing == nullptr || existing[0] == '\0') set_env_text("PMO_SETTINGS_DIR", fresh_settings_dir(tag));
  set_env_text("PMO_SETTINGS_GUARD", "1");
}

}
