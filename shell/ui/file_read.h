// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <filesystem>
#include <string>

namespace pmo::ui {

inline constexpr const char* kCannotOpenFile = "Cannot open the file";

struct FileText {
  std::string text;
  std::string error;
  bool may_change = false;
  bool ok() const { return error.empty(); }
};

FileText read_patch_file(const std::filesystem::path& path);

}
