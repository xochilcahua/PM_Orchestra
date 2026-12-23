// SPDX-License-Identifier: GPL-3.0-or-later
#include <wavetable/wavetable_picker.h>

#include <imgui.h>
#include <patchbay/history.h>
#include <pmo/gui/ui.h>
#include <wavetable/wavetable.h>

#include <algorithm>
#include <cctype>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace pmo::ui {

using pmo::gui::name_item;

namespace {

constexpr uintmax_t kMaxImportBytes = 40u * 1024u * 1024u;

std::string lower(std::string s) {
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

std::string extension_of(const std::string& path) {
  const size_t dot = path.find_last_of('.');
  return dot == std::string::npos ? std::string() : lower(path.substr(dot));
}

}

void WavetablePicker::open(uint32_t module) {
  module_ = module;
  open_ = true;
  category_ = "all";
  import_path_.fill('\0');
  message_.clear();
}

void WavetablePicker::close() {
  open_ = false;
  message_.clear();
}

void WavetablePicker::pick(const std::string& name) {
  for (const wavetable::FactoryTable& table : wavetable::factory_tables()) {
    if (name != table.name) continue;
    Json doc = Json::object();
    doc["factory"] = name;
    if (history_ != nullptr) history_->record("SELECT WAVETABLE");
    if (!ed_.set_data(module_, doc)) {
      message_ = "The Wavetable Module is no longer in the Patch.";
      return;
    }
    message_.clear();
    return;
  }
}

bool WavetablePicker::import_file() {
  const std::string path = import_path_.data();
  std::error_code ec;
  const uintmax_t file_size = std::filesystem::file_size(path, ec);
  if (!ec && file_size > kMaxImportBytes) {
    message_ = "Wavetable file is larger than 40 MiB";
    return false;
  }
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    message_ = "Cannot open " + path;
    return false;
  }
  in.seekg(0, std::ios::end);
  const std::streamoff length = in.tellg();
  if (length < 0 || uintmax_t(length) > kMaxImportBytes) {
    message_ = length < 0 ? "Cannot read " + path : "Wavetable file is larger than 40 MiB";
    return false;
  }
  in.seekg(0, std::ios::beg);
  const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  const std::span<const uint8_t> bytes(reinterpret_cast<const uint8_t*>(text.data()), text.size());
  try {
    const std::string ext = extension_of(path);
    std::shared_ptr<const wavetable::WavetableData> data;
    if (ext == ".wt")
      data = wavetable::parse_wt(bytes);
    else if (ext == ".wav")
      data = wavetable::parse_wav(bytes, wavetable::kFrameSize);
    else {
      message_ = "Wavetable file must end in .wav or .wt";
      return false;
    }
    if (!data) {
      message_ = "The Wavetable importer rejected the file.";
      return false;
    }
    const Json doc = wavetable::encode_pcm16(*data);
    if (history_ != nullptr) history_->record("IMPORT WAVETABLE");
    if (!ed_.set_data(module_, doc)) {
      message_ = "The Wavetable Module is no longer in the Patch.";
      return false;
    }
    message_.clear();
    return true;
  } catch (const std::exception& e) {
    message_ = e.what();
    return false;
  }
}

void WavetablePicker::draw(const char* id) {
  if (!open_) return;
  ImGui::SetNextWindowPos(ImVec2(80, 30), ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize(ImVec2(640, 540), ImGuiCond_FirstUseEver);
  constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoSavedSettings;
  if (!ImGui::Begin(id, nullptr, kFlags)) {
    ImGui::End();
    return;
  }
  if (ImGui::Button("Close")) close();
  name_item("wavetable/close");
  if (!open_) {
    ImGui::End();
    return;
  }
  ImGui::Separator();
  std::vector<std::string> categories;
  categories.push_back("all");
  for (const wavetable::FactoryTable& table : wavetable::factory_tables()) {
    const std::string c = table.category;
    if (std::find(categories.begin(), categories.end(), c) == categories.end()) categories.push_back(c);
  }
  for (size_t i = 0; i < categories.size(); ++i) {
    if (i % 4 != 0) ImGui::SameLine();
    const std::string& cat = categories[i];
    const std::string label = category_ == cat ? "[" + cat + "]" : cat;
    if (ImGui::Button(label.c_str())) category_ = cat;
    name_item(("wavetable/category/" + cat).c_str());
  }
  ImGui::Separator();
  std::vector<const wavetable::FactoryTable*> visible;
  for (int pass = 0; pass < 2; ++pass) {
    for (const wavetable::FactoryTable& table : wavetable::factory_tables()) {
      const bool generated = std::string_view(table.category) == "generated";
      if ((pass == 0) != generated) continue;
      if (category_ != "all" && category_ != table.category) continue;
      visible.push_back(&table);
    }
  }
  if (ImGui::BeginChild("##wavetable_list", ImVec2(0, 280), true)) {
    constexpr int kCols = 2;
    if (ImGui::BeginTable("##wavetable_table", kCols, ImGuiTableFlags_SizingStretchSame)) {
      for (size_t i = 0; i < visible.size(); ++i) {
        if (i % kCols == 0) ImGui::TableNextRow();
        ImGui::TableNextColumn();
        const std::string name = visible[i]->name;
        if (ImGui::Selectable(name.c_str())) pick(name);
        name_item(("wavetable/item/" + name).c_str());
      }
      ImGui::EndTable();
    }
  }
  ImGui::EndChild();
  ImGui::Separator();
  ImGui::TextUnformatted("Import Wavetable (.wav or .wt)");
  ImGui::SetNextItemWidth(500.0f);
  ImGui::InputText("##wavetable_import_path", import_path_.data(), import_path_.size(),
                   ImGuiInputTextFlags_AutoSelectAll);
  name_item("wavetable/import_path");
  if (ImGui::Button("Import")) import_file();
  name_item("wavetable/import");
  if (!message_.empty()) {
    ImGui::TextWrapped("%s", message_.c_str());
    name_item("wavetable/message");
  }
  ImGui::End();
}

}
