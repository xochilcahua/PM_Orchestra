// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/registry.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace pmo::ui {

struct Preset {
  std::string id;
  std::filesystem::path path;
  std::string_view factory_text;
  std::string name;
  std::string author;
  std::string category;
  std::vector<std::string> tags;
  std::string notes;
  std::string error;
  std::string search_text;
  size_t modules = 0;
  size_t cables = 0;
  bool needs_audio_input = false;
  bool locked = false;

  bool factory() const { return path.empty(); }
  bool broken() const { return !error.empty(); }
};

inline constexpr const char* kNoCategory = "UNSORTED";
inline constexpr size_t kMostPresetFiles = 5000;
inline constexpr int kDeepestPresetFolder = 4;

std::string category_of(const std::vector<std::string>& tags);
std::optional<Preset> read_preset(std::string_view text, const Registry& registry, std::string_view fallback_name);

class PresetLibrary {
 public:
  explicit PresetLibrary(const Registry& registry);
  ~PresetLibrary();
  PresetLibrary(const PresetLibrary&) = delete;
  PresetLibrary& operator=(const PresetLibrary&) = delete;

  void scan(const std::filesystem::path& folder);
  bool poll();
  bool scanning() const { return worker_.joinable(); }
  bool incomplete() const { return incomplete_; }
  uint64_t revision() const { return revision_; }
  const std::vector<Preset>& factory() const { return factory_; }
  const std::vector<Preset>& files() const { return files_; }
  const Preset* find(std::string_view id) const;

 private:
  struct Stamp {
    std::filesystem::file_time_type time;
    uintmax_t size = 0;
    bool locked = false;
    bool operator==(const Stamp&) const = default;
  };
  struct Known {
    Stamp stamp;
    std::optional<Preset> preset;
  };
  using KnownFiles = std::map<std::filesystem::path, Known>;

  void start(const std::filesystem::path& folder);
  void read_folder(const std::filesystem::path& folder);
  void read_entry(const std::filesystem::directory_entry& entry, const std::filesystem::path& folder, KnownFiles& seen);
  Known read_file(const std::filesystem::path& path, const std::filesystem::path& folder, const Stamp& stamp) const;

  const Registry& registry_;
  std::vector<Preset> factory_;
  std::vector<Preset> files_;
  bool incomplete_ = false;
  uint64_t revision_ = 1;
  std::optional<std::filesystem::path> next_;
  std::thread worker_;
  std::atomic<bool> stop_{false};
  std::atomic<bool> done_{false};
  std::filesystem::path known_folder_;
  KnownFiles known_;
  std::vector<Preset> found_;
  bool found_incomplete_ = false;
};

}
