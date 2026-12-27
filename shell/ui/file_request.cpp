// SPDX-License-Identifier: GPL-3.0-or-later
#include <file_request.h>

#include <cstdlib>
#include <system_error>

namespace pmo::ui {

namespace {

std::string home_folder() {
#if defined(_WIN32)
  const char* home = std::getenv("USERPROFILE");
#else
  const char* home = std::getenv("HOME");
#endif
  return home == nullptr ? std::string() : std::string(home);
}

}

std::filesystem::path expand_home(std::string_view text) {
  const std::string home = home_folder();
  const bool in_home = text == "~" || text.starts_with("~/");
  if (!in_home || home.empty()) return std::filesystem::path(text);
  const std::string_view rest = text.size() > 2 ? text.substr(2) : std::string_view();
  return rest.empty() ? std::filesystem::path(home) : std::filesystem::path(home) / rest;
}

std::string shorten_home(const std::filesystem::path& path) {
  const std::string home = home_folder();
  const std::string text = path.string();
  if (home.size() > 1 && text.starts_with(home + "/")) return "~" + text.substr(home.size());
  return text;
}

bool ensure_folder(const std::filesystem::path& folder) {
  std::error_code ec;
  if (std::filesystem::is_directory(folder, ec)) return true;
  std::filesystem::create_directories(folder, ec);
  return std::filesystem::is_directory(folder, ec);
}

}
