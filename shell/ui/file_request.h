// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace pmo::ui {

enum class FilePurpose { OpenPatch, SavePatch, ChooseFolder, OpenModeTable, SaveModeTable, OpenWavetable };

struct FileRequest {
  FilePurpose purpose = FilePurpose::OpenPatch;
  std::filesystem::path folder;
  std::string name;
};

using FileAnswer = std::function<void(std::optional<std::filesystem::path>)>;
using FilePanel = std::function<bool(const FileRequest&, FileAnswer)>;
using TrashFile = std::function<bool(const std::filesystem::path&, std::string& error)>;
using AskFile = std::function<void(FilePurpose, std::string name, std::function<void(const std::filesystem::path&)>)>;

std::filesystem::path expand_home(std::string_view text);
std::string shorten_home(const std::filesystem::path& path);
bool ensure_folder(const std::filesystem::path& folder);

}
