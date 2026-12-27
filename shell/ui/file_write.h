// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>

namespace pmo::ui {

enum class ReadStatus { Read, TooLarge, Failed };
enum class CopyStatus { Copied, Exists, Failed };

bool write_file_atomic(const std::filesystem::path& path, std::string_view text, std::string& error);
ReadStatus read_file_capped(const std::filesystem::path& path, size_t most, std::string& text, std::string& error);
bool file_locked(const std::filesystem::path& path);
bool lock_file(const std::filesystem::path& path, bool locked, std::string& error);
CopyStatus copy_file_no_replace(const std::filesystem::path& source, const std::filesystem::path& destination,
                                std::string& error);

}
