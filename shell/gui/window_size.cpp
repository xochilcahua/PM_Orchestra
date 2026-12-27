// SPDX-License-Identifier: GPL-3.0-or-later
#include "window_size.h"

#include <file_write.h>
#include <nlohmann/json.hpp>
#include <settings/app_settings.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

namespace pmo::gui {

namespace {

using Json = nlohmann::json;

constexpr uint32_t kLargest = 16384;

std::filesystem::path window_file() { return ui::user_settings_path().parent_path() / "window.json"; }

const char* window_key(bool standalone) { return standalone ? "standalone" : "plugin"; }

Json read_document() {
  std::ifstream in(window_file(), std::ios::binary);
  if (!in) return Json::object();
  const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  Json document = Json::parse(text, nullptr, false);
  return document.is_object() ? document : Json::object();
}

bool read_length(const Json& entry, const char* key, uint32_t& out) {
  const auto at = entry.find(key);
  if (at == entry.end() || !at->is_number_integer()) return false;
  const long long value = at->get<long long>();
  if (value < 1 || value > (long long)(kLargest)) return false;
  out = uint32_t(value);
  return true;
}

}

WindowSize at_least_minimum(WindowSize size) {
  return {std::max(size.width, kMinimumWindow.width), std::max(size.height, kMinimumWindow.height)};
}

WindowSize load_window_size(bool standalone) {
  const Json document = read_document();
  const auto entry = document.find(window_key(standalone));
  WindowSize size;
  if (entry == document.end() || !entry->is_object() || !read_length(*entry, "width", size.width) ||
      !read_length(*entry, "height", size.height))
    return kDefaultWindow;
  return at_least_minimum(size);
}

bool save_window_size(bool standalone, WindowSize size) {
  Json document = read_document();
  document["format"] = 1;
  document[window_key(standalone)] = {{"width", size.width}, {"height", size.height}};
  const std::filesystem::path path = window_file();
  std::error_code ec;
  std::filesystem::create_directories(path.parent_path(), ec);
  std::string error;
  return !ec && ui::write_file_atomic(path, document.dump(2) + "\n", error);
}

}
