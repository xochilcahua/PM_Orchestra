// SPDX-License-Identifier: GPL-3.0-or-later
#include <library/preset_library.h>

#include <file_read.h>
#include <file_write.h>
#include <library/factory_presets.h>
#include <pmo/patch.h>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <system_error>
#include <utility>

namespace pmo::ui {

namespace {

namespace fs = std::filesystem;

std::string utf8(const fs::path& path) {
  const std::u8string text = path.u8string();
  return {text.begin(), text.end()};
}

std::string upper(std::string text) {
  for (char& c : text)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return text;
}

bool is_hidden(const fs::path& path) { return utf8(path.filename()).starts_with("."); }

bool is_json_file(const fs::directory_entry& entry) {
  std::error_code ignored;
  return !is_hidden(entry.path()) && upper(utf8(entry.path().extension())) == ".JSON" && entry.is_regular_file(ignored);
}

bool looks_like_patch(std::string_view text) {
  const Json document = Json::parse(text, nullptr, false);
  return document.is_discarded() || (document.is_object() && (document.contains("modules") || document.contains("cables")));
}

Preset broken(std::string_view name, std::string error) {
  Preset preset;
  preset.name = name;
  preset.category = kNoCategory;
  preset.error = std::move(error);
  return preset;
}

std::string search_text_of(const Preset& preset) {
  std::string text = preset.name + " " + preset.author + " " + preset.category + " " + preset.notes + " " +
                     utf8(preset.path.filename());
  for (const std::string& tag : preset.tags) text += " " + tag;
  return upper(std::move(text));
}

}

std::string category_of(const std::vector<std::string>& tags) {
  return tags.empty() || tags.front().empty() ? kNoCategory : upper(tags.front());
}

std::optional<Preset> read_preset(std::string_view text, const Registry& registry, std::string_view fallback_name) {
  Patch patch;
  const LoadResult loaded = load_patch(text, registry, patch);
  if (!loaded.ok) {
    if (!looks_like_patch(text)) return std::nullopt;
    return broken(fallback_name, loaded.error);
  }
  if (patch.modules.empty() && !looks_like_patch(text)) return std::nullopt;
  Preset preset;
  const std::string name = patch.name.value_or("");
  preset.name = name.empty() ? std::string(fallback_name) : name;
  preset.author = patch.author.value_or("");
  preset.tags = patch.tags.value_or(std::vector<std::string>());
  preset.category = category_of(preset.tags);
  preset.notes = patch.notes.value_or("");
  preset.modules = patch.modules.size();
  preset.cables = patch.cables.size();
  preset.needs_audio_input =
      std::ranges::any_of(patch.modules, [](const PatchModule& module) { return module.type == "audio_in"; });
  return preset;
}

static void sort_by_name(std::vector<Preset>& presets) {
  std::ranges::sort(presets, [](const Preset& a, const Preset& b) {
    const std::string left = upper(a.name), right = upper(b.name);
    if (left != right) return left < right;
    return a.path != b.path ? a.path < b.path : a.id < b.id;
  });
}

PresetLibrary::PresetLibrary(const Registry& registry) : registry_(registry) {
  for (const FactoryPreset& item : factory_presets()) {
    std::optional<Preset> preset = read_preset(item.text, registry_, item.id);
    if (!preset) continue;
    preset->id = "factory/" + std::string(item.id);
    preset->factory_text = item.text;
    preset->search_text = search_text_of(*preset);
    factory_.push_back(std::move(*preset));
  }
  sort_by_name(factory_);
}

PresetLibrary::~PresetLibrary() {
  stop_.store(true, std::memory_order_relaxed);
  if (worker_.joinable()) worker_.join();
}

void PresetLibrary::scan(const fs::path& folder) {
  if (worker_.joinable())
    next_ = folder;
  else
    start(folder);
}

void PresetLibrary::start(const fs::path& folder) {
  done_.store(false, std::memory_order_relaxed);
  worker_ = std::thread([this, folder] {
    try {
      read_folder(folder);
    } catch (const std::exception&) {
      found_incomplete_ = true;
    }
    done_.store(true, std::memory_order_release);
  });
}

bool PresetLibrary::poll() {
  if (!worker_.joinable() || !done_.load(std::memory_order_acquire)) return false;
  worker_.join();
  files_ = std::move(found_);
  found_.clear();
  incomplete_ = found_incomplete_;
  ++revision_;
  if (next_) start(*std::exchange(next_, std::nullopt));
  return true;
}

const Preset* PresetLibrary::find(std::string_view id) const {
  for (const std::vector<Preset>* list : {&factory_, &files_})
    for (const Preset& preset : *list)
      if (preset.id == id) return &preset;
  return nullptr;
}

PresetLibrary::Known PresetLibrary::read_file(const fs::path& path, const fs::path& folder, const Stamp& stamp) const {
  Known known{stamp, std::nullopt};
  const Stamp read_again{stamp.time, UINTMAX_MAX, stamp.locked};
  const std::string name = utf8(path.stem());
  const FileText file = read_patch_file(path);
  known.preset = file.ok() ? read_preset(file.text, registry_, name) : broken(name, file.error);
  if (file.may_change) known.stamp = read_again;
  if (known.preset) {
    known.preset->id = "file/" + utf8(path.lexically_relative(folder));
    known.preset->path = path;
    known.preset->locked = stamp.locked;
    known.preset->search_text = search_text_of(*known.preset);
  }
  return known;
}

void PresetLibrary::read_entry(const fs::directory_entry& entry, const fs::path& folder, KnownFiles& seen) {
  std::error_code ignored;
  const fs::path& path = entry.path();
  Stamp stamp;
  stamp.time = entry.last_write_time(ignored);
  stamp.size = entry.file_size(ignored);
  stamp.locked = file_locked(path);
  const auto before = known_.find(path);
  const bool same = before != known_.end() && before->second.stamp == stamp;
  const auto [now, added] = seen.emplace(path, same ? before->second : read_file(path, folder, stamp));
  if (added && now->second.preset) found_.push_back(*now->second.preset);
}

void PresetLibrary::read_folder(const fs::path& folder) {
  found_.clear();
  found_incomplete_ = false;
  if (known_folder_ != folder) known_.clear();
  known_folder_ = folder;
  KnownFiles seen;
  std::error_code ec;
  fs::recursive_directory_iterator at(folder, fs::directory_options::skip_permission_denied, ec);
  const bool opened = !ec;
  for (const fs::recursive_directory_iterator end; !ec && at != end; at.increment(ec)) {
    if (stop_.load(std::memory_order_relaxed)) return;
    std::error_code ignored;
    if (at->is_directory(ignored)) {
      if (at.depth() + 1 >= kDeepestPresetFolder || is_hidden(at->path())) at.disable_recursion_pending();
      continue;
    }
    try {
      if (!is_json_file(*at)) continue;
      if (seen.size() >= kMostPresetFiles) {
        found_incomplete_ = true;
        break;
      }
      read_entry(*at, folder, seen);
    } catch (const std::exception&) {
      found_incomplete_ = true;
    }
  }
  if (opened && ec) found_incomplete_ = true;
  known_ = std::move(seen);
  sort_by_name(found_);
}

}
