// SPDX-License-Identifier: GPL-3.0-or-later
#include <modetable/mode_table_editor.h>

#include <file_write.h>
#include <imgui.h>
#include <patchbay/history.h>
#include <pmo/gui/ui.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace pmo::ui {

using pmo::gui::name_item;

namespace {

std::string format_number(double v) {
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.17g", v);
  return buf;
}

double parse_number(const std::string& text) {
  if (text.empty()) return std::numeric_limits<double>::quiet_NaN();
  char* end = nullptr;
  const double v = std::strtod(text.c_str(), &end);
  if (end == text.c_str()) return std::numeric_limits<double>::quiet_NaN();
  while (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n') ++end;
  if (*end != '\0') return std::numeric_limits<double>::quiet_NaN();
  return v;
}

double json_number(const Json& object, const char* key, double fallback) {
  if (!object.contains(key) || !object.at(key).is_number()) return fallback;
  return object.at(key).get<double>();
}

Json harmonic_doc() {
  Json modes = Json::array();
  for (int i = 1; i <= 32; ++i)
    modes.push_back(Json{{"ratio", double(i)}, {"gain", 1.0}, {"t60", 1.0}, {"k", double(i)}});
  return Json{{"format", 1}, {"name", "Harmonic"}, {"shape", "sin"}, {"modes", modes}};
}

Json formula_defaults(const std::string& name) {
  Json f = Json{{"name", name}, {"count", 32}};
  if (name == "bar") f["ends"] = "free";
  if (name == "series") {
    f["step"] = 1.0;
    f["power"] = 1.0;
    f["B"] = 0.0;
  }
  if (name == "rect") {
    f["aspect"] = 1.0;
    f["power"] = 0.5;
  }
  if (name == "chladni") {
    f["power"] = 2.0;
    f["b"] = 2.1;
  }
  return f;
}

bool parse_table(const Json& doc, modetable::Table& out, std::string& error) {
  try {
    const auto parsed = modetable::parse(doc);
    if (!parsed) {
      error = "The Mode Table could not be read.";
      return false;
    }
    out = *parsed;
    return true;
  } catch (const std::exception& e) {
    error = e.what();
    return false;
  }
}

Json get_table_source(const Json& data, int table) {
  if (!data.is_object() || data.empty()) return Json();
  if (data.contains("table_a")) {
    const char* key = table == 0 ? "table_a" : "table_b";
    return data.contains(key) ? data.at(key) : Json();
  }
  if (table == 0) return data;
  return data.contains("table_b") ? data.at("table_b") : Json();
}

struct ShippedEntry {
  std::string id;
  std::string label;
  Json doc;
};

const std::vector<ShippedEntry>& shipped_entries() {
  static const std::vector<ShippedEntry> entries = [] {
    std::vector<ShippedEntry> out;
    for (const modetable::ShippedTable& item : modetable::shipped_tables()) {
      Json doc = Json::parse(item.json);
      std::string label = item.id;
      try {
        const auto parsed = modetable::parse(doc);
        if (parsed && !parsed->name.empty()) label = parsed->name;
      } catch (const std::exception&) {
      }
      out.push_back({item.id, label, std::move(doc)});
    }
    return out;
  }();
  return entries;
}

}

void ModeTableEditor::open(uint32_t module, int table) {
  module_ = module;
  which_ = table == 0 ? 0 : 1;
  tab_ = 0;
  open_ = true;
  message_.clear();
  file_path_.fill('\0');
  load_table();
  tab_ = 0;
}

void ModeTableEditor::close() {
  open_ = false;
  message_.clear();
}

Json ModeTableEditor::current_data() const {
  const Json* data = ed_.data_of(module_);
  return data != nullptr ? *data : Json::object();
}

bool ModeTableEditor::load_table() {
  const Json current = current_data();
  table_source_ = get_table_source(current, which_);
  if (!table_source_.is_object() || table_source_.empty()) table_source_ = harmonic_doc();
  std::string error;
  if (!parse_table(table_source_, table_, error)) {
    message_ = error;
    table_source_ = harmonic_doc();
    parse_table(table_source_, table_, error);
  }
  if (table_source_.contains("formula") && table_source_.at("formula").is_object())
    formula_state_ = table_source_.at("formula");
  else
    formula_state_ = formula_defaults("series");
  return message_.empty();
}

Json ModeTableEditor::stored_data(const Json& current, const Json& source) const {
  if (current.is_object() && current.contains("table_a")) {
    Json data = current;
    data[which_ == 0 ? "table_a" : "table_b"] = source;
    return data;
  }
  if (which_ == 0) return source;
  Json data = current.is_object() ? current : Json::object();
  if (!data.contains("table_a") && !data.contains("modes") && !data.contains("formula")) {
    data = Json::object();
    data["table_a"] = harmonic_doc();
  }
  data["table_b"] = source;
  return data;
}

bool ModeTableEditor::commit_source(const Json& candidate) {
  modetable::Table parsed;
  std::string error;
  if (!parse_table(candidate, parsed, error)) {
    message_ = error;
    return false;
  }
  const Json current = current_data();
  const Json stored = stored_data(current, candidate);
  if (history_ != nullptr) history_->record("EDIT MODE TABLE");
  if (!ed_.set_data(module_, stored)) {
    message_ = "The Modal Module is no longer in the Patch.";
    return false;
  }
  table_source_ = candidate;
  table_ = std::move(parsed);
  message_.clear();
  return true;
}

bool ModeTableEditor::edit_mode_field(size_t mode, const std::string& key, const std::string& text) {
  if (!table_source_.contains("modes") || !table_source_.at("modes").is_array() ||
      mode >= table_source_.at("modes").size())
    return false;
  Json candidate = table_source_;
  Json& item = candidate["modes"][mode];
  if (!item.is_object()) item = Json::object();
  if (text.empty())
    item.erase(key);
  else
    item[key] = parse_number(text);
  return commit_source(candidate);
}

bool ModeTableEditor::add_mode(bool fixed) {
  if (!table_source_.contains("modes") || !table_source_.at("modes").is_array()) return false;
  Json candidate = table_source_;
  const double k = double(table_.modes.size() + 1);
  Json item;
  if (fixed)
    item = Json{{"hz", 440.0}, {"gain", 1.0}, {"t60", 1.0}, {"k", k}};
  else
    item = Json{{"ratio", 1.0}, {"gain", 1.0}, {"t60", 1.0}, {"k", k}};
  candidate["modes"].push_back(std::move(item));
  return commit_source(candidate);
}

bool ModeTableEditor::delete_mode(size_t index) {
  if (!table_source_.contains("modes") || !table_source_.at("modes").is_array() ||
      index >= table_source_.at("modes").size())
    return false;
  Json candidate = table_source_;
  candidate["modes"].erase(candidate["modes"].begin() + ptrdiff_t(index));
  return commit_source(candidate);
}

bool ModeTableEditor::set_shape(const std::string& shape) {
  if (!table_source_.contains("modes")) return false;
  Json candidate = table_source_;
  candidate["shape"] = shape;
  return commit_source(candidate);
}

bool ModeTableEditor::set_formula(const std::string& name) {
  Json formula = formula_defaults(name);
  Json candidate = Json{{"format", 1}, {"formula", formula}};
  if (!commit_source(candidate)) return false;
  formula_state_ = std::move(formula);
  return true;
}

bool ModeTableEditor::edit_formula_field(const std::string& key, const std::string& text) {
  if (!table_source_.contains("formula") || !table_source_.at("formula").is_object()) return false;
  Json candidate = table_source_;
  if (key == "ends")
    candidate["formula"][key] = text;
  else
    candidate["formula"][key] = parse_number(text);
  if (!commit_source(candidate)) return false;
  formula_state_ = candidate["formula"];
  return true;
}

bool ModeTableEditor::convert_to_list() {
  if (!table_source_.contains("formula")) return false;
  try {
    const auto listed = modetable::to_list(table_);
    if (!listed) return false;
    return commit_source(modetable::save(*listed));
  } catch (const std::exception& e) {
    message_ = e.what();
    return false;
  }
}

bool ModeTableEditor::import_file() {
  std::ifstream in(file_path_.data(), std::ios::binary);
  if (!in) {
    message_ = "Cannot open " + std::string(file_path_.data());
    return false;
  }
  const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  Json doc;
  try {
    doc = Json::parse(text);
  } catch (const std::exception& e) {
    message_ = e.what();
    return false;
  }
  if (!commit_source(doc)) return false;
  if (doc.contains("formula") && doc.at("formula").is_object()) formula_state_ = doc.at("formula");
  return true;
}

bool ModeTableEditor::export_file() {
  const std::string text = table_source_.dump(2) + "\n";
  std::string error;
  if (!write_file_atomic(file_path_.data(), text, error)) {
    message_ = error;
    return false;
  }
  message_.clear();
  return true;
}

void ModeTableEditor::draw_formula_tab() {
  const char* const names[] = {"series", "bar", "membrane", "rect", "chladni"};
  for (int i = 0; i < 5; ++i) {
    if (i > 0) ImGui::SameLine();
    if (ImGui::Button(names[i])) set_formula(names[i]);
    name_item((std::string("modetable/formula/") + names[i]).c_str());
  }
  const bool is_formula =
      table_source_.contains("formula") && table_source_.at("formula").is_object();
  if (is_formula) {
    const Json f = table_source_.at("formula");
    const std::string name = f.contains("name") && f.at("name").is_string()
                                 ? f.at("name").get<std::string>()
                                 : "series";
    char buf[64];
    std::snprintf(buf, sizeof buf, "%s",
                  format_number(json_number(f, "count", 32.0)).c_str());
    ImGui::TextUnformatted("Count");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(80.0f);
    if (ImGui::InputText("##count", buf, sizeof buf,
                         ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll))
      edit_formula_field("count", buf);
    name_item("modetable/formula/count");

    if (name == "bar") {
      const std::string ends = f.contains("ends") && f.at("ends").is_string()
                                   ? f.at("ends").get<std::string>()
                                   : "free";
      if (ImGui::Button(ends == "free" ? "[free]" : "free")) edit_formula_field("ends", "free");
      name_item("modetable/formula/ends/free");
      ImGui::SameLine();
      if (ImGui::Button(ends == "clamped" ? "[clamped]" : "clamped"))
        edit_formula_field("ends", "clamped");
      name_item("modetable/formula/ends/clamped");
    }
    auto numeric = [&](const char* key, const char* widget) {
      char field[64];
      std::snprintf(field, sizeof field, "%s",
                    format_number(json_number(f, key, 0.0)).c_str());
      ImGui::TextUnformatted(key);
      ImGui::SameLine();
      ImGui::SetNextItemWidth(100.0f);
      if (ImGui::InputText((std::string("##f") + key).c_str(), field, sizeof field,
                           ImGuiInputTextFlags_EnterReturnsTrue |
                               ImGuiInputTextFlags_AutoSelectAll))
        edit_formula_field(key, field);
      name_item(widget);
      ImGui::SameLine();
    };
    if (name == "series") {
      numeric("step", "modetable/formula/step");
      numeric("power", "modetable/formula/power");
      numeric("B", "modetable/formula/B");
    } else if (name == "rect") {
      numeric("aspect", "modetable/formula/aspect");
      numeric("power", "modetable/formula/power");
    } else if (name == "chladni") {
      numeric("power", "modetable/formula/power");
      numeric("b", "modetable/formula/b");
    }
    if (ImGui::Button("Convert to List")) convert_to_list();
    name_item("modetable/to_list");
  } else {
    draw_list_tab();
    return;
  }
  ImGui::Separator();
  ImGui::TextUnformatted("Preview");
  if (ImGui::BeginChild("##modetable_preview", ImVec2(0, 0), true)) {
    for (size_t i = 0; i < table_.modes.size(); ++i) {
      const modetable::Mode& m = table_.modes[i];
      char line[192];
      if (m.fixed)
        std::snprintf(line, sizeof line, "%zu  fixed %.6g Hz  gain %.6g  t60 %.6g  k %.6g", i + 1,
                      m.hz, m.gain, m.t60, m.k);
      else
        std::snprintf(line, sizeof line, "%zu  ratio %.6g  gain %.6g  t60 %.6g  k %.6g", i + 1,
                      m.ratio, m.gain, m.t60, m.k);
      ImGui::PushID(int(i));
      ImGui::TextUnformatted(line);
      name_item(("modetable/preview/" + std::to_string(i)).c_str());
      ImGui::PopID();
    }
  }
  ImGui::EndChild();
}

void ModeTableEditor::draw_list_tab() {
  if (!table_source_.contains("modes") || !table_source_.at("modes").is_array()) {
    ImGui::TextUnformatted("Convert the formula to a list to edit Modes.");
    return;
  }
  if (ImGui::Button("Add Mode")) add_mode(false);
  name_item("modetable/add_mode");
  ImGui::SameLine();
  if (ImGui::Button("Add Fixed")) add_mode(true);
  name_item("modetable/add_fixed");
  ImGui::SameLine();
  const std::string shape = table_source_.contains("shape") && table_source_.at("shape").is_string()
                                ? table_source_.at("shape").get<std::string>()
                                : "sin";
  if (ImGui::Button(shape == "sin" ? "[sin]" : "sin")) set_shape("sin");
  name_item("modetable/shape/sin");
  ImGui::SameLine();
  if (ImGui::Button(shape == "cos" ? "[cos]" : "cos")) set_shape("cos");
  name_item("modetable/shape/cos");
  ImGui::SameLine();
  if (ImGui::Button(shape == "none" ? "[none]" : "none")) set_shape("none");
  name_item("modetable/shape/none");
  if (ImGui::BeginChild("##modetable_rows", ImVec2(0, 0), true)) {
    const size_t count = table_source_.at("modes").size();
    for (size_t i = 0; i < count; ++i) {
      if (i >= table_source_.at("modes").size()) break;
      const Json item = table_source_.at("modes").at(i).is_object()
                            ? table_source_.at("modes").at(i)
                            : Json::object();
      ImGui::PushID(int(i));
      ImGui::AlignTextToFramePadding();
      ImGui::Text("%zu", i + 1);
      auto field = [&](const char* key, const char* widget, float width, double fallback) {
        char buf[64];
        if (item.contains(key) && item.at(key).is_number()) {
          const std::string formatted = format_number(item.at(key).get<double>());
          std::snprintf(buf, sizeof buf, "%s", formatted.c_str());
        } else if (key[0] == 'r' || key[0] == 'h') {
          buf[0] = '\0';
        } else {
          const std::string formatted = format_number(fallback);
          std::snprintf(buf, sizeof buf, "%s", formatted.c_str());
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(width);
        if (ImGui::InputText((std::string("##") + key).c_str(), buf, sizeof buf,
                             ImGuiInputTextFlags_EnterReturnsTrue |
                                 ImGuiInputTextFlags_AutoSelectAll))
          edit_mode_field(i, key, buf);
        name_item((std::string(widget) + std::to_string(i)).c_str());
      };
      const modetable::Mode m = i < table_.modes.size() ? table_.modes[i] : modetable::Mode{};
      field("ratio", "modetable/ratio/", 76.0f, m.ratio);
      field("hz", "modetable/hz/", 82.0f, m.hz);
      field("gain", "modetable/gain/", 70.0f, m.gain);
      field("t60", "modetable/t60/", 70.0f, m.t60);
      field("k", "modetable/k/", 64.0f, m.k);
      ImGui::SameLine();
      if (ImGui::SmallButton("x")) delete_mode(i);
      name_item(("modetable/delete/" + std::to_string(i)).c_str());
      ImGui::PopID();
    }
  }
  ImGui::EndChild();
}

void ModeTableEditor::draw_tables_tab() {
  if (ImGui::BeginChild("##modetable_shipped", ImVec2(0, 0), true)) {
    for (const ShippedEntry& entry : shipped_entries()) {
      ImGui::PushID(entry.id.c_str());
      if (ImGui::Selectable(entry.label.c_str())) {
        if (commit_source(entry.doc) && entry.doc.contains("formula") &&
            entry.doc.at("formula").is_object())
          formula_state_ = entry.doc.at("formula");
      }
      name_item(("modetable/shipped/" + entry.id).c_str());
      ImGui::PopID();
    }
  }
  ImGui::EndChild();
}

void ModeTableEditor::draw_file_tab() {
  ImGui::TextUnformatted("Mode Table JSON file");
  ImGui::SetNextItemWidth(520.0f);
  ImGui::InputText("##modetable_path", file_path_.data(), file_path_.size(),
                   ImGuiInputTextFlags_AutoSelectAll);
  name_item("modetable/file_path");
  if (ImGui::Button("Import")) import_file();
  name_item("modetable/import");
  ImGui::SameLine();
  if (ImGui::Button("Export")) export_file();
  name_item("modetable/export");
}

void ModeTableEditor::draw(const char* id) {
  if (!open_) return;
  ImGui::SetNextWindowPos(ImVec2(180, 30), ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize(ImVec2(900, 740), ImGuiCond_FirstUseEver);
  constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoSavedSettings;
  if (!ImGui::Begin(id, nullptr, kFlags)) {
    ImGui::End();
    return;
  }
  if (ImGui::Button("Close")) close();
  name_item("modetable/close");
  if (!open_) {
    ImGui::End();
    return;
  }
  ImGui::SameLine();
  if (ImGui::Button(which_ == 0 ? "[Table A]" : "Table A")) {
    if (which_ != 0) {
      which_ = 0;
      message_.clear();
      load_table();
    }
  }
  name_item("modetable/table_a");
  ImGui::SameLine();
  if (ImGui::Button(which_ == 1 ? "[Table B]" : "Table B")) {
    if (which_ != 1) {
      which_ = 1;
      message_.clear();
      load_table();
    }
  }
  name_item("modetable/table_b");
  ImGui::SameLine();
  ImGui::TextUnformatted(table_.name.empty() ? "Mode Table" : table_.name.c_str());
  if (ImGui::Button("Formula")) tab_ = 0;
  name_item("modetable/tab/formula");
  ImGui::SameLine();
  if (ImGui::Button("List")) tab_ = 1;
  name_item("modetable/tab/list");
  ImGui::SameLine();
  if (ImGui::Button("Tables")) tab_ = 2;
  name_item("modetable/tab/tables");
  ImGui::SameLine();
  if (ImGui::Button("File")) tab_ = 3;
  name_item("modetable/tab/file");
  const float footer = 30.0f;
  const ImVec2 avail = ImGui::GetContentRegionAvail();
  if (ImGui::BeginChild("##modetable_content", ImVec2(0, std::max(40.0f, avail.y - footer)),
                        false)) {
    switch (tab_) {
      case 0: draw_formula_tab(); break;
      case 1: draw_list_tab(); break;
      case 2: draw_tables_tab(); break;
      default: draw_file_tab(); break;
    }
  }
  ImGui::EndChild();
  if (!message_.empty()) {
    ImGui::TextWrapped("%s", message_.c_str());
    name_item("modetable/message");
  }
  ImGui::End();
}

}
