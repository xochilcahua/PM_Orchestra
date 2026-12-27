// SPDX-License-Identifier: GPL-3.0-or-later
#include <modetable/mode_table_editor.h>

#include <file_write.h>
#include <file_request.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <patchbay/bypass.h>
#include <patchbay/history.h>
#include <pmo/gui/ui.h>
#include <tad/editor_window.h>
#include <tad/fill.h>
#include <tad/focus.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace pmo::ui {

namespace {

constexpr size_t kMaxImportBytes = 4u * 1024u * 1024u;
constexpr float kGrab = 12.0f;
constexpr float kAxisSlack = 3.0f;
constexpr float kSideWidth = 196.0f;
constexpr float kWideEnough = 540.0f;
constexpr float kTallEnough = 330.0f;
constexpr float kSmallestGraph = 150.0f;
constexpr float kStackedGraph = 190.0f;
constexpr float kRow = 22.0f;

std::string format_number(double v) {
  char buf[64];
  for (int digits = 6; digits <= 17; ++digits) {
    std::snprintf(buf, sizeof buf, "%.*g", digits, v);
    if (std::strtod(buf, nullptr) == v) break;
  }
  return buf;
}

std::string format_rounded(double v) {
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.4g", v);
  return buf;
}

std::string number_that_fits(const std::string& full, float width) {
  if (full.empty() || ImGui::CalcTextSize(full.c_str()).x <= width) return full;
  const double v = std::strtod(full.c_str(), nullptr);
  char buf[64];
  for (int digits = 16; digits >= 1; --digits) {
    std::snprintf(buf, sizeof buf, "%.*g", digits, v);
    if (ImGui::CalcTextSize(buf).x <= width) return buf;
  }
  return "...";
}

std::string file_name_for(const std::string& table) {
  std::string name = table.empty() ? "Mode Table" : table;
  for (char& c : name)
    if (c == '/' || c == ':' || c == '\\') c = '-';
  return name + ".json";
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

std::string json_text(const Json& object, const char* key) {
  if (!object.contains(key) || !object.at(key).is_string()) return {};
  return object.at(key).get<std::string>();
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

bool is_empty_table(const Json& source) {
  if (!source.is_object() || source.empty()) return true;
  return !source.contains("formula") && source.contains("modes") && source.at("modes").is_array() &&
         source.at("modes").empty();
}

Json get_table_source(const Json& data, int table) {
  if (!data.is_object() || data.empty()) return Json();
  const char* key = table == 0 ? "table_a" : "table_b";
  if (data.contains("table_a") || table != 0) return data.contains(key) ? data.at(key) : Json();
  Json own = data;
  own.erase("table_b");
  return own;
}

struct ShippedEntry {
  std::string id;
  std::string label;
  Json doc;
};

const std::vector<ShippedEntry>& shipped_entries() {
  static const std::vector<ShippedEntry> entries = [] {
    std::vector<ShippedEntry> out;
    out.push_back({"harmonic", "Harmonic", harmonic_doc()});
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
  view_ = Graph;
  open_ = true;
  file_path_.fill('\0');
  scroll_ = {};
  body_scroll_ = {};
  load_table();
}

void ModeTableEditor::close() {
  open_ = false;
  drag_ = {};
  message_.clear();
}

Json ModeTableEditor::current_data() const {
  const Json* data = ed_.data_of(module_);
  return data != nullptr ? *data : Json::object();
}

bool ModeTableEditor::sync() {
  const PatchModule* module = ed_.find_module(module_);
  if (module == nullptr || module->type != "modal") {
    close();
    return false;
  }
  if (seen_revision_ == ed_.edit_revision()) return true;
  seen_revision_ = ed_.edit_revision();
  Json source = get_table_source(current_data(), which_);
  if (which_ == 0 && is_empty_table(source)) source = harmonic_doc();
  const bool same = is_empty_table(source) ? empty_ : !empty_ && source == table_source_;
  if (!same) load_table();
  return true;
}

void ModeTableEditor::load_table() {
  drag_ = {};
  message_.clear();
  seen_revision_ = ed_.edit_revision();
  table_source_ = get_table_source(current_data(), which_);
  empty_ = which_ != 0 && is_empty_table(table_source_);
  if (empty_) {
    table_source_ = Json::object();
    table_ = {};
  } else {
    if (is_empty_table(table_source_)) table_source_ = harmonic_doc();
    std::string error;
    if (!parse_table(table_source_, table_, error)) {
      message_ = error;
      table_source_ = harmonic_doc();
      parse_table(table_source_, table_, error);
    }
  }
  changed();
}

void ModeTableEditor::changed() {
  matched_ = -1;
  const std::vector<ShippedEntry>& entries = shipped_entries();
  for (size_t i = 0; i < entries.size() && matched_ < 0; ++i)
    if (entries[i].doc == table_source_) matched_ = int(i);
}

Json ModeTableEditor::stored_data(const Json& current, const Json& source) const {
  if (current.is_object() && current.contains("table_a")) {
    Json data = current;
    data[which_ == 0 ? "table_a" : "table_b"] = source;
    return data;
  }
  Json data = which_ == 0 ? source : current.is_object() ? current : Json::object();
  if (which_ == 0) {
    if (current.is_object() && current.contains("table_b")) data["table_b"] = current.at("table_b");
    return data;
  }
  if (!data.contains("modes") && !data.contains("formula")) data = harmonic_doc();
  data["table_b"] = source;
  return data;
}

bool ModeTableEditor::commit_source(const Json& candidate, bool new_step) {
  modetable::Table parsed;
  std::string error;
  if (!parse_table(candidate, parsed, error)) {
    message_ = error;
    return false;
  }
  const Json current = current_data();
  const Json stored = stored_data(current, candidate);
  if (ed_.find_module(module_) == nullptr) {
    message_ = "The Modal Module is no longer in the Patch.";
    return false;
  }
  const bool shown_already = !empty_ && candidate == table_source_;
  if (stored != current && !shown_already) {
    if (new_step && history_ != nullptr) history_->record("EDIT MODE TABLE");
    ed_.set_data(module_, stored);
  }
  seen_revision_ = ed_.edit_revision();
  table_source_ = candidate;
  table_ = std::move(parsed);
  empty_ = false;
  message_.clear();
  changed();
  return true;
}

bool ModeTableEditor::clear_table_b() {
  Json data = current_data();
  if (!data.is_object() || !data.contains("table_b")) return false;
  data.erase("table_b");
  if (history_ != nullptr) history_->record("EDIT MODE TABLE");
  ed_.set_data(module_, data);
  load_table();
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
  if (!table_source_.contains("modes") || table_.shape == shape) return false;
  Json candidate = table_source_;
  candidate["shape"] = shape;
  return commit_source(candidate);
}

bool ModeTableEditor::set_formula(const std::string& name) {
  return commit_source(Json{{"format", 1}, {"formula", formula_defaults(name)}});
}

bool ModeTableEditor::edit_formula_field(const std::string& key, const std::string& text) {
  if (!table_source_.contains("formula") || !table_source_.at("formula").is_object()) return false;
  Json candidate = table_source_;
  if (key == "ends")
    candidate["formula"][key] = text;
  else
    candidate["formula"][key] = parse_number(text);
  return commit_source(candidate);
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

void ModeTableEditor::ask_file(FilePurpose purpose) {
  const bool saves = purpose == FilePurpose::SaveModeTable;
  std::string name;
  if (saves) name = file_name_for(table_.name);
  ask_file_(purpose, std::move(name), [this, saves, module = module_, which = which_](const std::filesystem::path& path) {
    if (!open_ || module_ != module || which_ != which) return;
    if (saves) export_file(path);
    else import_file(path);
  });
}

bool ModeTableEditor::import_file(const std::filesystem::path& path) {
  std::string text;
  const ReadStatus read = read_file_capped(path, kMaxImportBytes, text, message_);
  if (read == ReadStatus::TooLarge) message_ = "Mode Table file is larger than 4 MiB";
  if (read != ReadStatus::Read) return false;
  Json doc;
  try {
    doc = Json::parse(text);
  } catch (const std::exception& e) {
    message_ = e.what();
    return false;
  }
  return commit_source(doc);
}

bool ModeTableEditor::export_file(const std::filesystem::path& path) {
  const std::string text = table_source_.dump(2) + "\n";
  std::string error;
  if (!write_file_atomic(path, text, error)) {
    message_ = error;
    return false;
  }
  message_.clear();
  return true;
}

bool ModeTableEditor::has_formula() const {
  return table_source_.contains("formula") && table_source_.at("formula").is_object();
}

void ModeTableEditor::switch_table(int table) {
  which_ = table;
  count_state_ = {};
  scroll_ = {};
  load_table();
}

void ModeTableEditor::drag_mode(const Rect& plot) {
  const ImGuiIO& io = ImGui::GetIO();
  if ((io.MouseDelta.x == 0.0f && io.MouseDelta.y == 0.0f) || plot.w() < 1.0f || plot.h() < 1.0f) return;
  const float speed = io.KeyShift ? 0.1f : 1.0f;
  drag_.moved = {drag_.moved.x + io.MouseDelta.x * speed, drag_.moved.y + io.MouseDelta.y * speed};
  const float slack = kAxisSlack * look_.tokens().scale() * speed;
  if (drag_.axis == 0) {
    if (std::max(std::abs(drag_.moved.x), std::abs(drag_.moved.y)) < slack) return;
    drag_.axis = std::abs(drag_.moved.x) > std::abs(drag_.moved.y) ? 1 : 2;
  }
  const auto rounded = [](double v) { return std::strtod(format_rounded(v).c_str(), nullptr); };
  const modetable::Mode& start = drag_.start;
  std::string key = "gain";
  double value = 0.0;
  if (drag_.axis == 1) {
    const double factor = std::pow(drag_.range.high / drag_.range.low, double(drag_.moved.x / plot.w()));
    key = start.fixed ? "hz" : "ratio";
    value = rounded(start.fixed ? std::clamp(start.hz * factor, 10.0, 20000.0)
                                : std::clamp(start.ratio * factor, 0.01, 1000.0));
  } else {
    const double floor_db = drag_.range.top_db - kModeGraphDb;
    const double from = std::max(floor_db, 20.0 * std::log10(std::max(std::abs(start.gain), 1e-12)));
    const double db = std::clamp(from - double(drag_.moved.y / plot.h()) * kModeGraphDb, floor_db, drag_.range.top_db);
    value = rounded(std::copysign(std::pow(10.0, db / 20.0), start.gain));
  }
  Json candidate = table_source_;
  if (has_formula()) {
    const auto listed = modetable::to_list(table_);
    if (!listed) return;
    candidate = modetable::save(*listed);
  }
  Json& mode = candidate["modes"][size_t(drag_.mode)];
  if (mode.contains(key) && mode.at(key) == value) return;
  mode[key] = value;
  if (commit_source(candidate, !drag_.recorded)) drag_.recorded = true;
}

int ModeTableEditor::sounding_modes() const {
  const PatchModule* module = ed_.find_module(module_);
  const ParamInfo* info = ed_.param_info(module_, "modes");
  if (module == nullptr || info == nullptr) return int(table_.modes.size());
  const auto it = module->params.find("modes");
  return 1 + int(std::lround(it != module->params.end() ? it->second : double(info->def)));
}

void ModeTableEditor::draw_graph(const Rect& frame) {
  const float s = look_.tokens().scale();
  const ModeGraphRange range = drag_.mode >= 0 ? drag_.range : mode_graph_range(table_);
  const Rect plot = graphic_plot_area(frame, s);
  const auto graphic = [&] {
    return mode_table_graphic(table_, range, sounding_modes(), drag_.mode >= 0 ? drag_.mode : hovered_mode_);
  };
  if (hovered_mode_ >= int(table_.modes.size())) hovered_mode_ = -1;
  ModuleGraphic g = graphic();
  ImGui::SetCursorScreenPos({frame.x0, frame.y0});
  ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
  ImGui::InvisibleButton("##modes", {frame.w(), frame.h()});
  ImGui::PopItemFlag();
  if (drag_.mode < 0) {
    hovered_mode_ = -1;
    float nearest = kGrab * s;
    const ImVec2 pointer = ImGui::GetIO().MousePos;
    if (ImGui::IsItemHovered())
      for (size_t i = 0; i < g.bars.size(); ++i) {
        const float away = std::abs(plot.x0 + g.bars[i].x * plot.w() - pointer.x);
        if (away >= nearest) continue;
        nearest = away;
        hovered_mode_ = int(i);
      }
    if (ImGui::IsItemActivated() && hovered_mode_ >= 0) {
      drag_ = {};
      drag_.mode = hovered_mode_;
      drag_.range = range;
      drag_.start = table_.modes[size_t(hovered_mode_)];
    }
  } else if (!ImGui::IsItemActive()) {
    drag_ = {};
  } else {
    drag_mode(plot);
  }
  if (hovered_mode_ >= 0 || drag_.mode >= 0) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
  g = graphic();
  draw_module_graphic(ImGui::GetWindowDrawList(), look_.tokens(), look_.type(), frame, s, g, GraphicDetail::Full);
  for (size_t i = 0; i < g.bars.size(); ++i) {
    const float x = plot.x0 + g.bars[i].x * plot.w();
    pmo::gui::name_rect(("modetable/mode/" + std::to_string(i)).c_str(),
                        {x - s, plot.y1 - g.bars[i].to * plot.h(), x + s, plot.y1});
  }
  pmo::gui::name_rect("modetable/graph", frame);
}

void ModeTableEditor::draw_formula_fields(EditorDraw& ui) {
  const float s = ui.s();
  const Json f = table_source_.at("formula");
  const std::string name =
      f.contains("name") && f.at("name").is_string() ? f.at("name").get<std::string>() : "series";
  ui.label("COUNT");
  int count = int(std::lround(json_number(f, "count", 32.0)));
  const Rect stepper = ui.place(104.0f * s);
  if (draw_stepper("modetable/formula/count", stepper, &count, 1, 64, count_state_, ui.theme(), ui.fonts()))
    edit_formula_field("count", std::to_string(count));
  if (name == "bar") {
    const bool free = !f.contains("ends") || !f.at("ends").is_string() || f.at("ends").get<std::string>() == "free";
    ui.label("ENDS");
    const int picked = ui.choice("modetable/formula/ends", {"FREE", "CLAMPED"},
                                 {"modetable/formula/ends/free", "modetable/formula/ends/clamped"}, free ? 0 : 1);
    if (picked >= 0) edit_formula_field("ends", picked == 0 ? "free" : "clamped");
  }
  const auto number = [&](const char* key, const char* label, const char* widget) {
    char field[64];
    std::snprintf(field, sizeof field, "%s", format_number(json_number(f, key, 0.0)).c_str());
    const float label_w = ui.text_width(label);
    const Rect both = ui.place(label_w + 8.0f * s + 72.0f * s);
    ui.text({both.x0, both.y0, both.x0 + label_w, both.y1}, label, ui.colors().ink_muted);
    if (ui.input({both.x0 + label_w + 8.0f * s, both.y0, both.x1, both.y1}, (std::string("##f") + key).c_str(), widget,
                 field, sizeof field, true, number_that_fits))
      edit_formula_field(key, field);
  };
  if (name == "series") {
    number("step", "STEP", "modetable/formula/step");
    number("power", "POWER", "modetable/formula/power");
    number("B", "STIFFNESS B", "modetable/formula/B");
  } else if (name == "rect") {
    number("aspect", "ASPECT", "modetable/formula/aspect");
    number("power", "POWER", "modetable/formula/power");
  } else if (name == "chladni") {
    number("power", "POWER", "modetable/formula/power");
    number("b", "B", "modetable/formula/b");
  }
}

void ModeTableEditor::draw_graph_footer(EditorDraw& ui) {
  const int shown = drag_.mode >= 0 ? drag_.mode : hovered_mode_;
  if (shown >= 0 && shown < int(table_.modes.size())) {
    const modetable::Mode& m = table_.modes[size_t(shown)];
    char text[160];
    std::snprintf(text, sizeof text, "MODE %d   %s %.4g%s   LEVEL %.1f DB   RINGS %.3g S", shown + 1,
                  m.fixed ? "PITCH" : "RATIO", m.fixed ? m.hz : m.ratio, m.fixed ? " HZ" : "",
                  20.0 * std::log10(std::max(std::abs(m.gain), 1e-6)), m.t60);
    ui.hint("modetable/readout", std::string(text) + (shown >= sounding_modes() ? "   NOT PLAYED: SEE MODES" : ""));
  } else {
    ui.hint("modetable/readout", "DRAG A MODE UP OR DOWN FOR ITS LEVEL, SIDEWAYS FOR ITS PITCH.");
  }
  if (has_formula()) {
    draw_formula_fields(ui);
  } else {
    constexpr std::array<const char*, 3> kShapes{"sin", "cos", "none"};
    int active = -1;
    for (size_t i = 0; i < kShapes.size(); ++i)
      if (table_.shape == kShapes[i]) active = int(i);
    ui.label("POSITION SHAPE");
    const int picked =
        ui.choice("modetable/shape", {"SIN", "COS", "NONE"},
                  {"modetable/shape/sin", "modetable/shape/cos", "modetable/shape/none"}, active);
    if (picked >= 0) set_shape(kShapes[size_t(picked)]);
  }
  ui.next_row();
}

float ModeTableEditor::draw_table_list(const Rect& view) {
  EditorDraw list(look_, view);
  const float h = kRow * list.s();
  float y = view.y0;
  const auto row = [&](const std::string& name, const std::string& label, bool active) {
    const Rect r{view.x0, y, view.x1, y + h};
    y += h;
    return list.row(r, name.c_str(), label, active);
  };
  if (which_ != 0 && row("modetable/none", "None", empty_)) clear_table_b();
  const std::vector<ShippedEntry>& entries = shipped_entries();
  for (size_t i = 0; i < entries.size(); ++i)
    if (row("modetable/shipped/" + entries[i].id, entries[i].label, !empty_ && matched_ == int(i)))
      commit_source(entries[i].doc);
  list.set_y(y);
  list.section("FROM A FORMULA");
  y = list.y();
  const std::string formula = has_formula() ? json_text(table_source_.at("formula"), "name") : std::string();
  constexpr std::array<std::pair<const char*, const char*>, 5> kFormulas{
      {{"series", "Series"}, {"bar", "Bar"}, {"membrane", "Membrane"}, {"rect", "Rectangular plate"},
       {"chladni", "Chladni plate"}}};
  for (const auto& [id, label] : kFormulas)
    if (row(std::string("modetable/formula/") + id, label, formula == id && matched_ < 0) && formula != id)
      set_formula(id);
  return y;
}

void ModeTableEditor::draw_graph_view(EditorDraw& ui) {
  const float s = ui.s();
  const Rect all = ui.rest();
  const bool beside = all.w() >= kWideEnough * s && all.h() >= kTallEnough * s;
  const float side = beside ? kSideWidth * s : all.w();
  const float graph_x1 = beside ? all.x1 - side - 2.0f * ui.gap() : all.x1;
  const float graph_h =
      beside ? std::max(kSmallestGraph * s, all.h() - footer_height_ - ui.gap()) : kStackedGraph * s;
  const Rect graph{all.x0, all.y0, graph_x1, all.y0 + graph_h};
  EditorDraw footer(look_, {graph.x0, graph.y1 + ui.gap(), graph.x1, all.y1});
  if (empty_) {
    draw_module_graphic(ImGui::GetWindowDrawList(), ui.theme(), ui.fonts(), graph, s, {}, GraphicDetail::Full);
    footer.hint("modetable/empty", "TABLE B IS EMPTY. CHOOSE A TABLE TO COUPLE A SECOND BODY TO THE FIRST.");
  } else {
    draw_graph(graph);
    draw_graph_footer(footer);
  }
  footer_height_ = footer.y() - graph.y1 - 2.0f * ui.gap();
  if (beside) {
    const Rect column{all.x1 - side, all.y0, all.x1, all.y1};
    const Rect box{column.x0, column.y0, column.x1, column.y1 - files_height_ - ui.gap()};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float line = kTokens.stroke.border * s;
    fill::rect(dl, box.x0, box.y0, box.x1, box.y1, ui.colors().panel);
    ui.scroll("##modetable_tables", {box.x0 + line, box.y0 + line, box.x1 - line, box.y1 - line}, scroll_,
              [this](const Rect& view) { return draw_table_list(view); });
    fill::outline(dl, box, ui.colors().border, line);
    EditorDraw files(look_, {column.x0, box.y1 + ui.gap(), column.x1, column.y1});
    draw_file_row(files);
    files_height_ = files.y() - box.y1 - 2.0f * ui.gap();
    ui.set_y(all.y1);
    return;
  }
  const float bottom = draw_table_list({all.x0, footer.y() + ui.gap(), all.x1, all.y1});
  EditorDraw files(look_, {all.x0, bottom + ui.gap(), all.x1, all.y1});
  draw_file_row(files);
  ui.set_y(files.y());
}

void ModeTableEditor::draw_numbers_view(EditorDraw& ui) {
  if (empty_) {
    ui.hint("modetable/empty", "TABLE B IS EMPTY. CHOOSE A TABLE IN THE GRAPH VIEW FIRST.");
    return;
  }
  if (has_formula()) {
    if (ui.button("modetable/to_list", "EDIT AS A LIST", ButtonVariant::Primary)) convert_to_list();
    ui.next_row();
    draw_modes_table(ui, false);
    return;
  }
  if (ui.button("modetable/add_mode", "ADD MODE", ButtonVariant::Secondary, "add")) show_added_ = add_mode(false);
  if (ui.button("modetable/add_fixed", "ADD MODE IN HZ", ButtonVariant::Secondary, "add")) show_added_ = add_mode(true);
  ui.next_row();
  draw_modes_table(ui, true);
}

namespace {

struct ModeColumns {
  float number = 0.0f;
  float field = 0.0f;
  float remove = 0.0f;
};

ModeColumns mode_columns(float width, float s) {
  ModeColumns out;
  out.number = 28.0f * s;
  out.remove = 30.0f * s;
  out.field = std::max(1.0f, (width - out.number - out.remove) / 5.0f);
  return out;
}

}

void ModeTableEditor::draw_modes_table(EditorDraw& ui, bool editable) {
  const float s = ui.s();
  const Rect all = ui.rest_or_whole(140.0f, scroll_.height + 24.0f * s);
  const ColorTokens& c = ui.colors();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const Rect header{all.x0, all.y0, all.x1, all.y0 + 22.0f * s};
  pmo::gui::name_rect("modetable/table", all);
  fill::rect(dl, all.x0, all.y0, all.x1, all.y1, c.panel);
  fill::rect(dl, header.x0, header.y0, header.x1, header.y1, c.module_header_bg);
  const float border = kTokens.stroke.border * s;
  const Rect rows{all.x0 + border, header.y1, all.x1 - border, all.y1 - border};
  const bool scrolls = scroll_.height > rows.h() + 0.5f;
  const ModeColumns col = mode_columns(rows.w() - (scrolls ? 14.0f * s : 0.0f), s);
  ui.text({header.x0 + 8.0f * s, header.y0, header.x0 + col.number, header.y1}, "#", c.module_header_text);
  constexpr std::array<const char*, 5> kHeadings{"RATIO", "FIXED HZ", "GAIN", "T60 (S)", "K"};
  for (size_t i = 0; i < kHeadings.size(); ++i) {
    const float x = rows.x0 + col.number + col.field * float(i);
    ui.text({x + 6.0f * s, header.y0, x + col.field - 2.0f * s, header.y1}, kHeadings[i], c.module_header_text);
  }
  ui.scroll("##modetable_rows", rows, scroll_,
            [&](const Rect& view) { return draw_mode_rows(ui, view, editable); });
  if (show_added_) scroll_.wanted = scroll_.height;
  show_added_ = false;
  fill::outline(ImGui::GetWindowDrawList(), all, c.border, border);
  ui.set_y(all.y1);
}

float ModeTableEditor::draw_mode_rows(EditorDraw& ui, const Rect& view, bool editable) {
  const float s = ui.s();
  const float row_h = 26.0f * s;
  const ModeColumns col = mode_columns(view.w(), s);
  const ColorTokens& c = ui.colors();
  const size_t count = table_.modes.size();
  float y = view.y0;
  for (size_t i = 0; i < count && i < table_.modes.size(); ++i, y += row_h) {
    const modetable::Mode m = table_.modes[i];
    const Rect row{view.x0, y, view.x1, y + row_h};
    ImGui::PushID(int(i));
    fill::rect(ImGui::GetWindowDrawList(), row.x0, row.y1 - s, row.x1, row.y1, c.border_subtle);
    ui.text({row.x0 + 7.0f * s, row.y0, row.x0 + col.number, row.y1}, (i < 9 ? "0" : "") + std::to_string(i + 1),
            c.ink_muted, false);
    const Json item = editable && i < table_source_.at("modes").size() && table_source_.at("modes").at(i).is_object()
                          ? table_source_.at("modes").at(i)
                          : Json::object();
    float x = row.x0 + col.number;
    const auto field = [&](const char* key, const char* widget, double fallback, bool blank) {
      const Rect cell{x + 1.0f * s, row.y0 + 2.0f * s, x + col.field - 1.0f * s, row.y1 - 3.0f * s};
      x += col.field;
      fill::rect(ImGui::GetWindowDrawList(), cell.x0 - s, row.y0, cell.x0, row.y1, c.border_subtle);
      const bool own = item.contains(key) && item.at(key).is_number();
      const std::string full = own ? format_number(item.at(key).get<double>()) : blank ? "" : format_number(fallback);
      if (!editable) {
        ImGui::PushFont(ui.fonts().mono, ui.theme().font_size(FontSize::Label));
        const std::string shown = number_that_fits(full, cell.w() - 12.0f * s);
        ImGui::GetWindowDrawList()->AddText(
            ImVec2(cell.x0 + 6.0f * s, cell.y0 + (cell.h() - ImGui::CalcTextSize("0").y) * 0.5f), to_u32(c.ink),
            shown.c_str());
        ImGui::PopFont();
        return;
      }
      char buf[64];
      std::snprintf(buf, sizeof buf, "%s", full.c_str());
      const std::string name = std::string(widget) + std::to_string(i);
      if (ui.input(cell, (std::string("##") + key).c_str(), name.c_str(), buf, sizeof buf, false, number_that_fits))
        edit_mode_field(i, key, buf);
    };
    field("ratio", "modetable/ratio/", m.ratio, editable || m.fixed);
    field("hz", "modetable/hz/", m.hz, editable || !m.fixed);
    field("gain", "modetable/gain/", m.gain, false);
    field("t60", "modetable/t60/", m.t60, false);
    field("k", "modetable/k/", m.k, false);
    fill::rect(ImGui::GetWindowDrawList(), x, row.y0, x + s, row.y1, c.border_subtle);
    if (editable) {
      const Rect remove{x + 5.0f * s, row.y0 + 3.0f * s, x + 23.0f * s, row.y1 - 5.0f * s};
      ImGui::SetCursorScreenPos({remove.x0, remove.y0});
      const bool pressed = ImGui::InvisibleButton("##delete", {remove.w(), remove.h()}, ImGuiButtonFlags_EnableNav);
      const Color cross = ImGui::IsItemHovered() ? c.accent : c.ink_muted;
      if (keyboard_focused()) draw_focus_ring(ImGui::GetWindowDrawList(), remove, ui.theme());
      pmo::gui::name_rect(("modetable/delete/" + std::to_string(i)).c_str(), remove);
      if (pressed) delete_mode(i);
      const float arm = 3.0f * s;
      ImDrawList* dl = ImGui::GetWindowDrawList();
      dl->AddLine(ImVec2(remove.cx() - arm, remove.cy() - arm), ImVec2(remove.cx() + arm, remove.cy() + arm),
                  to_u32(cross), 1.5f * s);
      dl->AddLine(ImVec2(remove.cx() - arm, remove.cy() + arm), ImVec2(remove.cx() + arm, remove.cy() - arm),
                  to_u32(cross), 1.5f * s);
    } else {
      pmo::gui::name_rect(("modetable/preview/" + std::to_string(i)).c_str(), row);
    }
    ImGui::PopID();
  }
  return y;
}

void ModeTableEditor::draw_file_row(EditorDraw& ui) {
  if (!ask_file_) {
    ui.input(ui.place(ui.area().w()), "##modetable_path", "modetable/file_path", file_path_.data(), file_path_.size(),
             true);
    ui.next_row();
  }
  const std::filesystem::path typed = expand_home(file_path_.data());
  if (ui.button("modetable/import", "IMPORT", ButtonVariant::Secondary, "import")) {
    if (ask_file_) ask_file(FilePurpose::OpenModeTable);
    else import_file(typed);
  }
  if (!empty_ && ui.button("modetable/export", "EXPORT", ButtonVariant::Secondary, "export")) {
    if (ask_file_) ask_file(FilePurpose::SaveModeTable);
    else export_file(typed);
  }
  ui.next_row();
}

std::string ModeTableEditor::title() const {
  if (empty_) return "Empty";
  if (matched_ >= 0) return shipped_entries()[size_t(matched_)].label;
  if (has_formula()) return json_text(table_source_.at("formula"), "name") + " formula";
  if (table_.name.empty()) return "Own table";
  for (const ShippedEntry& entry : shipped_entries())
    if (entry.label == table_.name) return table_.name + ", changed";
  return table_.name;
}

float ModeTableEditor::draw_body(const Rect& view) {
  EditorDraw ui(look_, view);
  if (!message_.empty()) ui.note("modetable/message", message_, true);
  const int table = ui.choice("modetable/table", {"TABLE A", "TABLE B"}, {"modetable/table_a", "modetable/table_b"},
                              which_);
  if (table >= 0) switch_table(table);
  ui.heading(title(), "modetable/name");
  const int wanted = ui.choice("modetable/view", {"GRAPH", "ALL NUMBERS"}, {"modetable/tab/tables", "modetable/tab/list"},
                               view_, true);
  if (wanted >= 0 && wanted != view_) {
    view_ = wanted;
    scroll_ = {};
  }
  ui.next_row();
  if (view_ == Graph) draw_graph_view(ui);
  else draw_numbers_view(ui);
  ui.next_row();
  return ui.y();
}

void ModeTableEditor::draw(const char* id) {
  if (!open_ || !sync()) return;
  const EditorFrame frame = begin_editor_window(id, "modetable", bypass_module_label(ed_, module_) + " / MODES", 960.0f,
                                                640.0f, place_, look_);
  if (!frame.visible) {
    end_editor_window();
    return;
  }
  EditorDraw(look_, frame.body).scroll("##modetable_body", frame.body, body_scroll_,
                                      [this](const Rect& view) { return draw_body(view); });
  if (frame.close) close();
  end_editor_window();
}

}
