// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <filesystem>
#include <string>
#include <string_view>

namespace pmo::ui {

enum class CopyStatus { Copied, Exists, Failed };

bool write_file_atomic(const std::filesystem::path& path, std::string_view text, std::string& error);
CopyStatus copy_file_no_replace(const std::filesystem::path& source, const std::filesystem::path& destination,
                                std::string& error);

}
