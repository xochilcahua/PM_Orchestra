// SPDX-License-Identifier: GPL-3.0-or-later
#include <settings/app_settings.h>

#include <chrome/note_keys.h>

#include <file_write.h>
#include <nlohmann/json.hpp>
#include <pmo/registry.h>
#include <tad/popup_layer.h>
#include <tad/icons.h>
#include <tad/shadow.h>
#include <tad/tokens.h>
#include <tad/fill.h>

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <vector>

namespace pmo::ui {

namespace {

using Json = nlohmann::json;

std::string trim(std::string_view s) {
  size_t a = 0, b = s.size();
  while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
  return std::string(s.substr(a, b - a));
}

bool normalize_hex(std::string_view in, std::string& out) {
  std::string s = trim(in);
  if (!s.empty() && s.front() == '#') s.erase(s.begin());
  if (s.size() != 6) return false;
  for (char c : s)
    if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
  out = normalize_accent(s);
  return true;
}

bool read_string(const Json& j, const char* key, std::string& out, std::string& error) {
  if (!j.contains(key)) return true;
  const Json& v = j.at(key);
  if (!v.is_string()) {
    error = std::string(key) + " must be a string";
    return false;
  }
  out = v.get<std::string>();
  return true;
}

AppSettingsLoad damaged_result(std::string error) {
  AppSettingsLoad out;
  out.loaded = false;
  out.damaged = true;
  out.error = std::move(error);
  return out;
}

void enable_nav() {
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
}

float line_h(float size, float mult = 1.35f) { return size * mult; }

ImVec2 text_size(ImFont* font, float size, std::string_view text) {
  if (text.empty()) return ImVec2(0.0f, size);
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size());
}

float text_w(ImFont* font, float size, std::string_view text) { return text_size(font, size, text).x; }

std::string upper(std::string_view s) {
  std::string out(s);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

std::vector<std::string> wrap_lines(ImFont* font, float size, std::string_view text, float max_w) {
  std::vector<std::string> lines;
  size_t i = 0;
  std::string line;
  while (i < text.size()) {
    while (i < text.size() && text[i] == ' ') ++i;
    if (i >= text.size()) break;
    size_t j = i;
    while (j < text.size() && text[j] != ' ') ++j;
    const std::string word(text.substr(i, j - i));
    const std::string candidate = line.empty() ? word : line + " " + word;
    if (!line.empty() && text_w(font, size, candidate) > max_w) {
      lines.push_back(line);
      line = word;
    } else {
      line = candidate;
    }
    i = j;
  }
  if (!line.empty()) lines.push_back(line);
  if (lines.empty()) lines.push_back("");
  return lines;
}

void fill_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c) {
  fill::rect(dl, x0, y0, x1, y1, c);
}

void fill_border(ImDrawList* dl, const Rect& r, Color c, float t) {
  fill::outline(dl, r, c, t);
}

void fill_border_solid(ImDrawList* dl, const Rect& r, Color c, float t) { fill_border(dl, r, c, t); }

void draw_icon(ImDrawList* dl, const char* name, float x, float y, float size, Color c) {
  const float density = ImGui::GetIO().DisplayFramebufferScale.x >= 1.5f ? 2.0f : 1.0f;
  IconAtlas::instance().draw(dl, IconCategory::Ui, name, ImVec2(x, y), size, to_u32(c), density);
}

float draw_heading(ImDrawList* dl, const char* id, const char* key, std::string_view title, float x0, float y,
                   float width, const Theme& theme, const FontSet& fonts) {
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const float sz = theme.font_size(FontSize::Label);
  const float text_h = line_h(sz);
  const float total = text_h + 4.0f * s + border;
  const std::string text = upper(title);
  const ImVec2 ts = text_size(fonts.ui_bold, sz, text);
  dl->AddText(fonts.ui_bold, sz, ImVec2(x0, y + (text_h - ts.y) * 0.5f), to_u32(c.ink), text.c_str());
  fill_rect(dl, x0, y + text_h + 4.0f * s, x0 + width, y + total, c.border);
  pmo::gui::name_rect((std::string(id) + "/heading/" + key).c_str(), {x0, y, x0 + width, y + total});
  return total;
}

float draw_note_box(ImDrawList* dl, const char* id, std::string_view text, float x0, float y, float width,
                    Color fg, Color border_color, const Theme& theme, const FontSet& fonts) {
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const float pad_x = 8.0f * s;
  const float pad_y = 6.0f * s;
  const float icon_sz = 13.0f * s;
  const float gap = 6.0f * s;
  const float sz = theme.font_size(FontSize::Micro);
  const float lh = line_h(sz, 1.4f);
  const float text_max = std::max(1.0f, width - 2.0f * pad_x - 2.0f * border - icon_sz - gap);
  const std::vector<std::string> lines = wrap_lines(fonts.mono, sz, text, text_max);
  const float text_h = float(lines.size()) * lh;
  const float height = std::max(icon_sz, text_h) + 2.0f * pad_y + 2.0f * border;
  const Rect box{x0, y, x0 + width, y + height};
  pmo::gui::name_rect(id, box);
  fill_rect(dl, box.x0, box.y0, box.x1, box.y1, c.bg);
  fill_border(dl, box, border_color, border);
  const Rect icon{box.x0 + border + pad_x, box.y0 + border + pad_y, box.x0 + border + pad_x + icon_sz,
                  box.y0 + border + pad_y + icon_sz};
  pmo::gui::name_rect((std::string(id) + "/icon").c_str(), icon);
  const std::string base(id);
  const char* icon_name = border_color == c.status_error ? "error"
                          : border_color == c.status_warning ? "warning"
                                                              : "info";
  draw_icon(dl, icon_name, icon.x0, box.y0 + border + pad_y, icon_sz, fg);
  float ty = box.y0 + border + pad_y;
  const Rect text_rect{icon.x1 + gap, ty, box.x1 - border - pad_x, ty + text_h};
  pmo::gui::name_rect((base + "/text").c_str(), text_rect);
  dl->PushClipRect(ImVec2(text_rect.x0, box.y0 + border), ImVec2(text_rect.x1, box.y1 - border), true);
  for (const auto& line : lines) {
    dl->AddText(fonts.mono, sz, ImVec2(text_rect.x0, ty), to_u32(fg), line.c_str());
    ty += lh;
  }
  dl->PopClipRect();
  return height;
}

float label_column_width(const Theme& theme) { return 84.0f * theme.scale(); }
float label_gap(const Theme& theme) { return 8.0f * theme.scale(); }
float control_height(const Theme& theme) { return 24.0f * theme.scale(); }

void draw_row_label(ImDrawList* dl, const char* id, const char* key, std::string_view label, float x0, float row_y,
                    float row_h, const Theme& theme, const FontSet& fonts) {
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float sz = theme.font_size(FontSize::Micro);
  const std::string text = upper(label);
  const ImVec2 ts = text_size(fonts.mono_bold, sz, text);
  const float col_w = label_column_width(theme);
  const float tx = x0 + col_w - ts.x;
  const float ty = row_y + (row_h - ts.y) * 0.5f;
  dl->AddText(fonts.mono_bold, sz, ImVec2(tx, ty), to_u32(c.ink_muted), text.c_str());
  pmo::gui::name_rect((std::string(id) + "/label/" + key).c_str(), {tx, ty, tx + ts.x, ty + ts.y});
  (void)s;
}

float draw_readonly_row(ImDrawList* dl, const char* id, const char* key, const char* value_key, const char* label,
                        std::string_view value, float x0, float y, float width, const Theme& theme,
                        const FontSet& fonts) {
  const ColorTokens& c = theme.colors().color;
  const float sz = theme.font_size(FontSize::Micro);
  const float label_h = line_h(sz);
  const float row_h = label_h;
  const Rect row{x0, y, x0 + width, y + row_h};
  pmo::gui::name_rect((std::string(id) + "/row/" + key).c_str(), row);
  draw_row_label(dl, id, key, label, x0, y, row_h, theme, fonts);
  const float cx = x0 + label_column_width(theme) + label_gap(theme);
  const std::string text = upper(value);
  const ImVec2 ts = text_size(fonts.mono_bold, sz, text);
  const float ty = y + (row_h - ts.y) * 0.5f;
  dl->PushClipRect(ImVec2(cx, y), ImVec2(x0 + width, y + row_h), true);
  dl->AddText(fonts.mono_bold, sz, ImVec2(cx, ty), to_u32(c.ink), text.c_str());
  dl->PopClipRect();
  pmo::gui::name_rect((std::string(id) + "/" + value_key).c_str(),
                      {cx, ty, std::min(x0 + width, cx + ts.x), ty + ts.y});
  return row_h;
}

constexpr int kUiScaleMin = 75;
constexpr int kUiScaleMax = 200;
constexpr int kUiScales[] = {75, 90, 100, 110, 125, 150, 175, 200};

std::string percent_text(int percent) { return std::to_string(percent) + " %"; }

void open_custom_scale(AppSettingsPanelState& state, int current) {
  state.ui_scale_custom = {};
  state.ui_scale_custom.editing = true;
  state.ui_scale_custom.focus_edit = true;
  std::snprintf(state.ui_scale_custom.edit_text, sizeof(state.ui_scale_custom.edit_text), "%d", current);
}

int draw_ui_scale(const char* id, const Rect& rect, int current, AppSettingsPanelState& state, const Theme& theme,
                  const FontSet& fonts, const Rect& viewport, bool disabled) {
  if (state.ui_scale_custom.editing) {
    ValueSpec spec;
    spec.min = kUiScaleMin;
    spec.max = kUiScaleMax;
    spec.default_value = 100.0;
    spec.type = "int";
    double value = current;
    draw_value_inline_edit(ValueUi{theme, fonts}, id, id, spec, value, {}, state.ui_scale_custom, rect.x0, rect.y0,
                           rect.w());
    if (state.ui_scale_custom.invalid) {
      state.ui_scale_custom = {};
      state.ui_scale_refused = true;
    }
    return int(std::lround(value));
  }
  std::vector<int> sizes(std::begin(kUiScales), std::end(kUiScales));
  if (std::find(sizes.begin(), sizes.end(), current) == sizes.end()) sizes.push_back(current);
  std::vector<std::string> labels;
  for (const int size : sizes) labels.push_back(percent_text(size));
  labels.push_back("CUSTOM...");
  int selected = int(std::find(sizes.begin(), sizes.end(), current) - sizes.begin());
  draw_dropdown(id, rect, labels, &selected, state.ui_scale, theme, fonts, viewport, disabled);
  if (state.ui_scale.open) state.ui_scale_refused = false;
  if (selected < int(sizes.size())) return sizes[size_t(selected)];
  open_custom_scale(state, current);
  return current;
}

struct ChangeTracker {
  AppSettings& settings;
  Theme& theme;
  const AppSettingsCallbacks& callbacks;
  bool changed = false;
  bool theme_changed = false;
  bool committed = false;

  void mark(bool theme_dirty) {
    changed = true;
    theme_changed = theme_changed || theme_dirty;
  }

  void request_commit() { committed = true; }
};

void finish_changes(ChangeTracker& t) {
  if (t.theme_changed) apply_app_settings(t.settings, t.theme);
  if (t.changed && t.callbacks.on_change) t.callbacks.on_change();
  if (t.committed && t.callbacks.on_commit) t.callbacks.on_commit();
}

}

std::string AppSettings::accent() const { return theme_mode == ThemeMode::Dark ? accent_dark : accent_light; }

void AppSettings::set_accent(std::string_view hex) {
  const std::string norm = normalize_accent(hex);
  if (theme_mode == ThemeMode::Dark)
    accent_dark = norm;
  else
    accent_light = norm;
}

std::string app_version_string() {
  ensure_builtin_modules();
  return "v" PMO_VERSION " (" + std::to_string(Registry::global().entries().size()) + " MODULES)";
}

void apply_app_settings(const AppSettings& settings, Theme& theme) {
  theme.set_mode(settings.theme_mode);
  theme.set_accent(settings.accent());
  theme.set_scale_percent(settings.ui_scale);
}

std::filesystem::path user_settings_path() {
  const char* isolated = std::getenv("PMO_SETTINGS_DIR");
  if (isolated != nullptr && isolated[0] != '\0') return std::filesystem::path(isolated) / "settings.json";
  const char* guard = std::getenv("PMO_SETTINGS_GUARD");
  if (guard != nullptr && guard[0] != '\0' && guard[0] != '0') {
    std::fputs("PMO_SETTINGS_DIR must be set when PMO_SETTINGS_GUARD is active\n", stderr);
    std::abort();
  }
#if defined(__APPLE__)
  const char* home = std::getenv("HOME");
  return std::filesystem::path(home != nullptr ? home : ".") / "Library" / "Application Support" / "PM Orchestra" /
         "settings.json";
#elif defined(_WIN32)
  const char* appdata = std::getenv("APPDATA");
  return std::filesystem::path(appdata != nullptr ? appdata : ".") / "PM Orchestra" / "settings.json";
#else
  const char* xdg = std::getenv("XDG_CONFIG_HOME");
  if (xdg != nullptr && xdg[0] == '/')
    return std::filesystem::path(xdg) / "pmo-orchestra" / "settings.json";
  const char* home = std::getenv("HOME");
  return std::filesystem::path(home != nullptr ? home : ".") / ".config" / "pmo-orchestra" / "settings.json";
#endif
}

AppSettingsLoad load_app_settings(const std::filesystem::path& path) {
  AppSettingsLoad out;
  std::error_code ec;
  const bool exists = std::filesystem::exists(path, ec);
  if (ec) return damaged_result("Cannot inspect " + path.string());
  if (!exists) return out;
  if (!std::filesystem::is_regular_file(path, ec) || ec) return damaged_result("Settings path is not a file");
  std::ifstream in(path, std::ios::binary);
  if (!in) return damaged_result("Cannot read " + path.string());
  const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  Json j = Json::parse(text, nullptr, false);
  if (j.is_discarded() || !j.is_object()) return damaged_result("Settings file is not valid JSON");
  if (j.contains("format")) {
    const Json& f = j.at("format");
    if (!f.is_number_integer() || f.get<long long>() != 1) return damaged_result("Unsupported settings format");
  }
  AppSettings s;
  std::string error;
  if (j.contains("theme_mode")) {
    const Json& v = j.at("theme_mode");
    if (!v.is_string()) return damaged_result("theme_mode must be a string");
    const std::string m = v.get<std::string>();
    if (m == "light")
      s.theme_mode = ThemeMode::Light;
    else if (m == "dark")
      s.theme_mode = ThemeMode::Dark;
    else
      return damaged_result("theme_mode is not light or dark");
  }
  if (j.contains("accent_light")) {
    const Json& v = j.at("accent_light");
    if (!v.is_string()) return damaged_result("accent_light must be a string");
    std::string norm;
    if (!normalize_hex(v.get<std::string>(), norm)) return damaged_result("accent_light is not a colour");
    s.accent_light = norm;
  }
  if (j.contains("accent_dark")) {
    const Json& v = j.at("accent_dark");
    if (!v.is_string()) return damaged_result("accent_dark must be a string");
    std::string norm;
    if (!normalize_hex(v.get<std::string>(), norm)) return damaged_result("accent_dark is not a colour");
    s.accent_dark = norm;
  }
  if (j.contains("ui_scale")) {
    const Json& v = j.at("ui_scale");
    if (!v.is_number_integer()) return damaged_result("ui_scale must be a whole number");
    const long long scale = v.get<long long>();
    if (scale < 75 || scale > 200) return damaged_result("ui_scale must be 75 to 200");
    s.ui_scale = int(scale);
  }
  if (j.contains("layout_spacing")) {
    const Json& v = j.at("layout_spacing");
    if (!v.is_number_integer()) return damaged_result("layout_spacing must be a whole number");
    const auto spacing = v.get<int64_t>();
    if (spacing < 0 || spacing > 100) return damaged_result("layout_spacing must be 0 to 100");
    s.layout_spacing = int(spacing);
  }
  if (j.contains("snap_to_grid")) {
    const Json& v = j.at("snap_to_grid");
    if (!v.is_boolean()) return damaged_result("snap_to_grid must be true or false");
    s.snap_to_grid = v.get<bool>();
  }
  if (!read_string(j, "storage_path", s.storage_path, error)) return damaged_result(error);
  if (trim(s.storage_path).empty()) return damaged_result("storage_path must not be empty");
  out.settings = std::move(s);
  out.loaded = true;
  return out;
}

std::filesystem::path settings_backup_path(const std::filesystem::path& path, int index) {
  if (index <= 1) return std::filesystem::path(path.string() + ".backup");
  return std::filesystem::path(path.string() + ".backup" + std::to_string(index));
}

bool backup_damaged_settings(const std::filesystem::path& path, std::filesystem::path& backup_out,
                             std::string& error) {
  for (int index = 1; index <= 10000; ++index) {
    const std::filesystem::path candidate = settings_backup_path(path, index);
    std::string copy_error;
    const CopyStatus status = copy_file_no_replace(path, candidate, copy_error);
    if (status == CopyStatus::Copied) {
      backup_out = candidate;
      return true;
    }
    if (status == CopyStatus::Failed) {
      error = std::move(copy_error);
      return false;
    }
  }
  error = "Cannot back up " + path.string() + ": too many backup files";
  return false;
}

bool save_app_settings(const std::filesystem::path& path, const AppSettings& settings, std::string* error,
                       std::filesystem::path* backup_path) {
  if (backup_path != nullptr) backup_path->clear();
  std::filesystem::path created_backup;
  auto fail = [&](std::string message) {
    if (!created_backup.empty()) {
      std::error_code remove_ec;
      std::filesystem::remove(created_backup, remove_ec);
    }
    if (error != nullptr) *error = std::move(message);
    return false;
  };
  if (!path.empty()) {
    const AppSettingsLoad existing = load_app_settings(path);
    if (existing.damaged) {
      std::string backup_error;
      if (!backup_damaged_settings(path, created_backup, backup_error))
        return fail(backup_error.empty() ? existing.error : std::move(backup_error));
    }
  }
  std::error_code ec;
  if (path.has_parent_path()) {
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) return fail("Cannot create " + path.parent_path().string());
  }
  Json j = Json::object();
  j["format"] = 1;
  j["theme_mode"] = settings.theme_mode == ThemeMode::Dark ? "dark" : "light";
  j["accent_light"] = normalize_accent(settings.accent_light);
  j["accent_dark"] = normalize_accent(settings.accent_dark);
  j["ui_scale"] = std::clamp(settings.ui_scale, 75, 200);
  j["layout_spacing"] = std::clamp(settings.layout_spacing, 0, 100);
  j["snap_to_grid"] = settings.snap_to_grid;
  j["storage_path"] = settings.storage_path;
  const std::string text = j.dump(2, ' ', false, Json::error_handler_t::replace) + "\n";
  std::string write_error;
  if (!write_file_atomic(path, text, write_error)) return fail(write_error);
  if (backup_path != nullptr) *backup_path = std::move(created_backup);
  if (error != nullptr) error->clear();
  return true;
}

AppSettingsLoad load_user_settings() { return load_app_settings(user_settings_path()); }

bool save_user_settings(const AppSettings& settings, std::string* error, std::filesystem::path* backup_path) {
  return save_app_settings(user_settings_path(), settings, error, backup_path);
}

namespace {

float draw_laptop_keys(ImDrawList* dl, const std::string& prefix, NoteKeys& keys, float x0, float y, float width,
                       const Theme& theme, const FontSet& fonts, bool disabled) {
  const ColorTokens& c = theme.colors().color;
  const float rh = control_height(theme);
  const float ctrl_x = x0 + label_column_width(theme) + label_gap(theme);
  pmo::gui::name_rect((prefix + "/row/laptop_keys").c_str(), {x0, y, x0 + width, y + rh});
  draw_row_label(dl, prefix.c_str(), "laptop_keys", "LAPTOP KEYS:", x0, y, rh, theme, fonts);
  int on = keys.on() ? 1 : 0;
  if (draw_switcher((prefix + "/laptop_keys").c_str(), {ctrl_x, y, x0 + width, y + rh}, {"OFF", "PLAY NOTES"}, &on,
                    theme, fonts, true, disabled))
    keys.set_on(on == 1);
  const float gap = 8.0f * theme.scale();
  return rh + gap +
         draw_note_box(dl, (prefix + "/laptop_keys_help").c_str(),
                       keys.on() ? kNoteKeysHelp : "Play notes with the letter keys. Control+K turns this on and off.", x0,
                       y + rh + gap, width, c.ink_muted, c.border_subtle, theme, fonts);
}

}

AppSettingsPanelResult draw_app_settings(const char* id, const Rect& rect, const Rect& viewport, HostMode host,
                                         AppSettings& settings, AudioMidiHost* audio_midi,
                                         AppSettingsPanelState& state, Theme& theme, const FontSet& fonts,
                                         const AppSettingsCallbacks& callbacks) {
  enable_nav();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const float group_gap = 8.0f * s;
  const float section_gap = 14.0f * s;
  const float x0 = rect.x0;
  const float width = rect.w();
  const char* base = id;
  const std::string prefix = std::string(id);
  float y = rect.y0;
  ChangeTracker track{settings, theme, callbacks, false, false};
  const bool folder_blocked = state.folder.open;
  if (folder_blocked) ImGui::BeginDisabled();
  Rect folder_target{};

  const float heading_h = draw_heading(dl, base, "host", "RUNTIME HOST", x0, y, width, theme, fonts);
  y += heading_h + group_gap;
  y += draw_readonly_row(dl, base, "host", "host_mode", "HOST:",
                         host == HostMode::Standalone ? "STANDALONE" : "PLUGIN", x0, y, width, theme, fonts);
  y += section_gap;

  if (host == HostMode::Plugin) {
    state.audio_midi_error.clear();
    y += draw_note_box(dl, (prefix + "/host_note").c_str(),
                       "Running as DAW Plugin — Audio I/O and MIDI routing are managed by the host.", x0, y, width,
                       c.ink_muted, c.border_subtle, theme, fonts);
    y += section_gap;
  } else if (audio_midi != nullptr || callbacks.note_keys != nullptr) {
    const std::vector<AudioMidiRow> rows = audio_midi != nullptr ? audio_midi->rows() : std::vector<AudioMidiRow>{};
    const std::string host_error = audio_midi != nullptr ? audio_midi->error() : std::string();
    const std::string shown_error = !host_error.empty() ? host_error : state.audio_midi_error;
    bool has_rows = false;
    for (const AudioMidiRow& row : rows)
      if (!row.options.empty()) has_rows = true;
    if (has_rows || !shown_error.empty() || callbacks.note_keys != nullptr) {
      const float heading_audio = draw_heading(dl, base, "audio", "AUDIO & MIDI", x0, y, width, theme, fonts);
      y += heading_audio + group_gap;
      const float ctrl_x = x0 + label_column_width(theme) + label_gap(theme);
      const float ctrl_w = x0 + width - ctrl_x;
      const float rh = control_height(theme);
      for (const AudioMidiRow& row : rows) {
        if (row.options.empty()) continue;
        const Rect row_rect{x0, y, x0 + width, y + rh};
        pmo::gui::name_rect((prefix + "/row/" + row.key).c_str(), row_rect);
        draw_row_label(dl, base, row.key.c_str(), row.label, x0, y, rh, theme, fonts);
        std::vector<std::string> labels;
        labels.reserve(row.options.size());
        int selected = 0;
        for (size_t i = 0; i < row.options.size(); ++i) {
          labels.push_back(row.options[i].label);
          if (row.options[i].id == row.selected) selected = int(i);
        }
        DropdownState& ds = state.audio_midi_dropdowns[row.key];
        const Rect ctrl{ctrl_x, y, ctrl_x + ctrl_w, y + rh};
        const std::string ctrl_id = prefix + "/" + row.key;
        const bool dropdown_changed =
            draw_dropdown(ctrl_id.c_str(), ctrl, labels, &selected, ds, theme, fonts, viewport, folder_blocked);
        if (dropdown_changed || ds.activated) {
          if (selected >= 0 && selected < int(row.options.size())) {
            std::string error;
            if (!audio_midi->select(row, row.options[size_t(selected)], error))
              state.audio_midi_error = error.empty() ? "Selection failed" : error;
            else
              state.audio_midi_error.clear();
          }
        }
        y += rh + group_gap;
      }
      if (!shown_error.empty()) {
        y += draw_note_box(dl, (prefix + "/audio_error").c_str(), shown_error, x0, y, width, c.status_error,
                           c.status_error, theme, fonts);
        y += group_gap;
      }
      if (callbacks.note_keys != nullptr)
        y += draw_laptop_keys(dl, prefix, *callbacks.note_keys, x0, y, width, theme, fonts, folder_blocked) + group_gap;
      y += section_gap - group_gap;
    } else {
      state.audio_midi_error.clear();
    }
  } else {
    state.audio_midi_error.clear();
  }

  draw_heading(dl, base, "interface", "INTERFACE & THEME", x0, y, width, theme, fonts);
  y += heading_h + group_gap;
  {
    const float rh = control_height(theme);
    const float ctrl_x = x0 + label_column_width(theme) + label_gap(theme);
    const float ctrl_w = x0 + width - ctrl_x;

    {
      const Rect row{x0, y, x0 + width, y + rh};
      pmo::gui::name_rect((prefix + "/row/mode").c_str(), row);
      draw_row_label(dl, base, "mode", "MODE:", x0, y, rh, theme, fonts);
      int mode_idx = settings.theme_mode == ThemeMode::Dark ? 1 : 0;
      const std::vector<std::string> opts{"LIGHT", "DARK"};
      const Rect ctrl{ctrl_x, y, ctrl_x + ctrl_w, y + rh};
      const bool changed = draw_switcher((prefix + "/mode").c_str(), ctrl, opts, &mode_idx, theme, fonts, true,
                                         folder_blocked);
      if (changed) {
        const ThemeMode next = mode_idx == 1 ? ThemeMode::Dark : ThemeMode::Light;
        if (next != settings.theme_mode) {
          settings.theme_mode = next;
          track.mark(true);
          track.request_commit();
        }
      }
      y += rh + group_gap;
    }

    {
      const Rect row{x0, y, x0 + width, y + rh};
      pmo::gui::name_rect((prefix + "/row/accent").c_str(), row);
      draw_row_label(dl, base, "accent", "ACCENT:", x0, y, rh, theme, fonts);
      const Rect ctrl{ctrl_x, y, ctrl_x + ctrl_w, y + rh};
      draw_accent_trigger((prefix + "/accent").c_str(), ctrl, state.accent, settings.accent(), theme, fonts);
      y += rh + group_gap;
    }

    {
      const Rect row{x0, y, x0 + width, y + rh};
      pmo::gui::name_rect((prefix + "/row/ui_scale").c_str(), row);
      draw_row_label(dl, base, "ui_scale", "UI SCALE:", x0, y, rh, theme, fonts);
      const Rect ctrl{ctrl_x, y, ctrl_x + ctrl_w, y + rh};
      const int chosen = draw_ui_scale((prefix + "/ui_scale").c_str(), ctrl, settings.ui_scale, state, theme, fonts,
                                       viewport, folder_blocked);
      y += rh + group_gap;
      if (state.ui_scale_refused)
        y += draw_note_box(dl, (prefix + "/ui_scale_error").c_str(), "Type a whole number from 75 to 200.", x0, y,
                           width, c.status_error, c.status_error, theme, fonts) +
             group_gap;
      if (chosen != settings.ui_scale) {
        settings.ui_scale = chosen;
        track.mark(true);
        track.request_commit();
      }
    }

    {
      const Rect row{x0, y, x0 + width, y + rh};
      pmo::gui::name_rect((prefix + "/row/snap_to_grid").c_str(), row);
      draw_row_label(dl, base, "snap_to_grid", "SNAP TO GRID:", x0, y, rh, theme, fonts);
      int snap = settings.snap_to_grid ? 1 : 0;
      const Rect ctrl{ctrl_x, y, ctrl_x + ctrl_w, y + rh};
      if (draw_switcher((prefix + "/snap_to_grid").c_str(), ctrl, {"OFF", "ON"}, &snap, theme, fonts, true,
                        folder_blocked) &&
          (snap == 1) != settings.snap_to_grid) {
        settings.snap_to_grid = snap == 1;
        track.mark(false);
        track.request_commit();
      }
      y += rh + group_gap;
    }
    y += section_gap - group_gap;
  }

  draw_heading(dl, base, "system", "SYSTEM & STORAGE", x0, y, width, theme, fonts);
  y += heading_h + group_gap;
  {
    const float sz = theme.font_size(FontSize::Micro);
    const float label_h = line_h(sz);
    const float ctrl_h = control_height(theme);

    {
      const Rect row{x0, y, x0 + width, y + label_h};
      pmo::gui::name_rect((prefix + "/row/mpe").c_str(), row);
      draw_row_label(dl, base, "mpe", "MPE:", x0, y, label_h, theme, fonts);
      const float cx = x0 + label_column_width(theme) + label_gap(theme);
      const std::string val = upper(kTokens.settings_rules.mpe_mode_default != nullptr
                                        ? kTokens.settings_rules.mpe_mode_default
                                        : "auto");
      const ImVec2 ts = text_size(fonts.mono_bold, sz, val);
      const float ty = y + (label_h - ts.y) * 0.5f;
      dl->AddText(fonts.mono_bold, sz, ImVec2(cx, ty), to_u32(c.ink), val.c_str());
      pmo::gui::name_rect((prefix + "/mpe").c_str(), {cx, ty, cx + ts.x, ty + ts.y});
      y += label_h + group_gap;
    }

    {
      const Rect row{x0, y, x0 + width, y + ctrl_h};
      pmo::gui::name_rect((prefix + "/row/path").c_str(), row);
      draw_row_label(dl, base, "path", "PATH:", x0, y, ctrl_h, theme, fonts);
      const float ctrl_x = x0 + label_column_width(theme) + label_gap(theme);
      const float btn_w = 28.0f * s;
      const float gap = 4.0f * s;
      const Rect path_rect{ctrl_x, y, x0 + width - btn_w - gap, y + ctrl_h};
      pmo::gui::name_rect((prefix + "/path").c_str(), path_rect);
      draw_shadow(dl, path_rect, kTokens.shadow.element_flat, theme);
      fill_rect(dl, path_rect.x0, path_rect.y0, path_rect.x1, path_rect.y1, c.panel);
      fill_border_solid(dl, path_rect, c.border, border);
      const std::string path_text = settings.storage_path;
      const ImVec2 pts = text_size(fonts.mono, sz, path_text);
      const float tx = path_rect.x0 + 6.0f * s;
      const float ty = path_rect.y0 + (path_rect.h() - pts.y) * 0.5f;
      dl->PushClipRect(ImVec2(path_rect.x0 + border, path_rect.y0 + border),
                       ImVec2(path_rect.x1 - border, path_rect.y1 - border), true);
      dl->AddText(fonts.mono, sz, ImVec2(tx, ty), to_u32(c.ink), path_text.c_str());
      dl->PopClipRect();
      const Rect btn{path_rect.x1 + gap, y, path_rect.x1 + gap + btn_w, y + ctrl_h};
      folder_target = btn;
      const bool folder_pressed =
          draw_button((prefix + "/folder_button").c_str(), btn, "", ButtonVariant::Secondary, theme, fonts,
                      IconCategory::Ui, "folder", true);
      if (folder_pressed && !folder_blocked) {
        close_accent_picker(state.accent);
        if (!callbacks.choose_folder || !callbacks.choose_folder())
          open_folder_dialog(state.folder, settings.storage_path);
      }
      y += ctrl_h + group_gap;
    }

    {
      const std::string ver = app_version_string();
      const Rect row{x0, y, x0 + width, y + label_h};
      pmo::gui::name_rect((prefix + "/row/version").c_str(), row);
      draw_row_label(dl, base, "version", "VERSION:", x0, y, label_h, theme, fonts);
      const float cx = x0 + label_column_width(theme) + label_gap(theme);
      const ImVec2 ts = text_size(fonts.mono_bold, sz, ver);
      const float ty = y + (label_h - ts.y) * 0.5f;
      dl->AddText(fonts.mono_bold, sz, ImVec2(cx, ty), to_u32(c.ink), ver.c_str());
      pmo::gui::name_rect((prefix + "/version").c_str(), {cx, ty, std::min(x0 + width, cx + ts.x), ty + ts.y});
      y += label_h;
    }
  }

  const float content_height = y - rect.y0;
  pmo::gui::name_rect(base, {x0, rect.y0, x0 + width, y});
  if (folder_blocked) ImGui::EndDisabled();

  if (state.accent.open) {
    const std::string picker_id = prefix + "/accent/picker";
    const AccentPickerResult res =
        draw_accent_popover(picker_id.c_str(), state.accent, settings.accent(), theme, fonts, viewport);
    const bool dragging = state.accent.picker.drag_sv || state.accent.picker.drag_hue;
    if (res.changed && res.hex != settings.accent()) {
      settings.set_accent(res.hex);
      track.mark(true);
      if (dragging) {
        state.accent_drag_changed = true;
      } else {
        state.accent_drag_changed = false;
        track.request_commit();
      }
    } else if (state.accent_drag_changed && !dragging) {
      state.accent_drag_changed = false;
      track.request_commit();
    }
  } else if (state.accent_drag_changed) {
    state.accent_drag_changed = false;
    track.request_commit();
  }
  if (state.folder.open) {
    const std::string dialog_id = prefix + "/folder_dialog";
    const PopupLayer layer(dialog_id.c_str(), viewport, PopupKeys::Take);
    const FolderDialogResult res = draw_folder_dialog(dialog_id.c_str(), state.folder, theme, fonts, viewport);
    if (res.result == DialogResult::Confirm) {
      settings.storage_path = res.path;
      track.mark(false);
      track.request_commit();
    }
  }

  if (!folder_blocked && folder_target.x1 > folder_target.x0) {
    draw_tooltip((prefix + "/folder_tooltip").c_str(), state.folder_tooltip, folder_target,
                 "Choose library storage folder", theme, fonts, viewport);
  } else {
    hide_tooltip(state.folder_tooltip);
  }

  finish_changes(track);

  AppSettingsPanelResult out;
  out.changed = track.changed;
  out.height = content_height;
  return out;
}

}
