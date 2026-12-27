// SPDX-License-Identifier: GPL-3.0-or-later
#include <library/preset_bay.h>

#include <inspector/inspector.h>
#include <library/preset_spacing.h>
#include <tad/text_field.h>
#include <tad/tokens.h>

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <utility>

namespace pmo::ui {

using gui::Rect;

namespace {

std::vector<std::string> wrapped(ImFont* font, float size, std::string_view text, float width) {
  std::vector<std::string> lines;
  const char* at = text.data();
  const char* const end = at + text.size();
  while (at < end) {
    const char* newline = std::find(at, end, '\n');
    const char* stop = font->CalcWordWrapPosition(size, at, newline, width);
    if (stop == at) ++stop;
    lines.emplace_back(at, stop);
    at = stop;
    while (at < end && (*at == ' ' || *at == '\n')) ++at;
  }
  return lines;
}

std::string joined(const std::vector<std::string>& tags) {
  std::string out;
  for (const std::string& tag : tags) out += (out.empty() ? "" : ", ") + tag;
  return out;
}

std::string trimmed(std::string_view text) {
  const size_t first = text.find_first_not_of(" \t\n");
  if (first == std::string_view::npos) return {};
  return std::string(text.substr(first, text.find_last_not_of(" \t\n") - first + 1));
}

std::string lower(std::string text) {
  for (char& c : text)
    if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
  return text;
}

std::vector<std::string> split_tags(std::string_view text) {
  std::vector<std::string> tags;
  while (!text.empty()) {
    const size_t comma = std::min(text.find(','), text.size());
    const std::string tag = lower(trimmed(text.substr(0, comma)));
    if (!tag.empty() && std::ranges::find(tags, tag) == tags.end()) tags.push_back(tag);
    text.remove_prefix(std::min(comma + 1, text.size()));
  }
  return tags;
}

}

float PresetBay::draw_info(const Rect& body) {
  const float s = theme_.scale();
  const Preset* preset = library_.find(selected_);
  if (preset == nullptr) {
    const std::string_view text = "No preset is open. Click one to load it and see what is in it.";
    const float h = inspector_note_height(theme_, fonts_, text, body.w());
    inspector_draw_note("preset/info/empty", {body.x0, body.y0, body.x1, body.y0 + h}, text, theme_, fonts_);
    return h;
  }
  const PresetSpacing gaps = preset_spacing(theme_);
  const ColorTokens& c = theme_.colors().color;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  float y = body.y0;
  const float title_size = theme_.font_size(FontSize::InfoTitle);
  for (const std::string& line : wrapped(fonts_.ui_bold, title_size, inspector_upper(preset->name), body.w())) {
    const float w = inspector_text_w(fonts_.ui_bold, title_size, line);
    dl->AddText(fonts_.ui_bold, title_size, ImVec2(body.cx() - w * 0.5f, y), to_u32(c.ink), line.c_str());
    y += inspector_line_h(title_size);
  }
  pmo::gui::name_rect("preset/info/title", {body.x0, body.y0, body.x1, y});
  y += gaps.info_title;
  inspector_fill_rect(dl, body.x0, y, body.x1, y + kTokens.stroke.border * s, c.border);
  y += gaps.info_table;

  const float size = theme_.font_size(FontSize::Label);
  const float line_h = inspector_line_h(size);
  const auto row = [&](const char* name, const char* key, const std::string& value, ImFont* font, Color color) {
    if (value.empty()) return;
    const std::vector<std::string> lines = wrapped(font, size, value, body.w() - 96.0f * s);
    InspectorRowSpec spec;
    spec.base = std::string("preset/info/") + name;
    spec.key = key;
    spec.control_height = float(lines.size()) * line_h;
    spec.draw_value = [&](const Rect& r) {
      const float leading = (line_h - font->CalcTextSizeA(size, FLT_MAX, 0.0f, "Ag").y) * 0.5f;
      float line_y = r.y0;
      for (const std::string& line : lines) {
        dl->AddText(font, size, ImVec2(r.x0, line_y + leading), to_u32(color), line.c_str());
        line_y += line_h;
      }
    };
    const float h = inspector_row_height(theme_, spec.control_height);
    inspector_draw_row({body.x0, y, body.x1, y + h}, spec, theme_, fonts_, dl);
    y += h;
  };
  row("type", "TYPE:", preset->factory() ? "FACTORY" : preset->locked ? "YOUR PATCH, LOCKED" : "YOUR PATCH", fonts_.mono_bold, c.ink);
  row("problem", "PROBLEM:", preset->error, fonts_.ui, c.status_error);
  if (!preset->broken()) {
    row("category", "CATEGORY:", preset->category, fonts_.mono_bold, c.ink);
    row("author", "AUTHOR:", preset->author, fonts_.mono_bold, c.ink);
    row("graph", "GRAPH:", std::to_string(preset->modules) + " MODULES, " + std::to_string(preset->cables) + " CABLES",
        fonts_.mono_bold, c.ink);
    row("input", "INPUT:", preset->needs_audio_input ? "NEEDS AUDIO INPUT. SILENT WITHOUT IT." : "", fonts_.mono_bold,
        c.ink);
    row("tags", "TAGS:", inspector_upper(joined(preset->tags)), fonts_.mono_bold, c.ink);
    row("notes", "NOTES:", preset->notes, fonts_.ui, c.ink);
  }
  row("file", "FILE:", preset->factory() ? "" : preset->id.substr(std::string_view("file/").size()), fonts_.mono, c.ink);

  if (preset->factory()) return y + gaps.tab_end - body.y0;
  y += gaps.info_buttons;
  const float button_h = kTokens.stroke.border * s * 2.0f + 28.0f * s;
  const float gap = gaps.button_pair;
  const float half = (body.w() - gap) * 0.5f;
  const bool can_delete = !preset->locked && app_.can_trash();
  const Preset chosen = *preset;
  if (draw_button("preset/info/lock", {body.x0, y, body.x0 + half, y + button_h}, chosen.locked ? "UNLOCK" : "LOCK",
                  ButtonVariant::Secondary, theme_, fonts_, IconCategory::Ui, "lock"))
    app_.set_locked(chosen.path, !chosen.locked);
  if (draw_button("preset/info/delete", {body.x1 - half, y, body.x1, y + button_h}, "DELETE",
                  can_delete ? ButtonVariant::Secondary : ButtonVariant::Disabled, theme_, fonts_, IconCategory::Ui,
                  "delete"))
    app_.request_trash(chosen.path, chosen.path.filename().string());
  return y + button_h + gaps.tab_end - body.y0;
}

void PresetBay::start_draft() {
  const Patch& patch = ed_.patch();
  std::vector<std::string> tags = patch.tags.value_or(std::vector<std::string>());
  draft_.name = patch.name.value_or("");
  draft_.author = app_.factory_preset().empty() ? patch.author.value_or("") : "";
  draft_.notes = patch.notes.value_or("");
  draft_.category = category_of(tags);
  if (!tags.empty()) tags.erase(tags.begin());
  draft_.tags = joined(tags);
}

float PresetBay::draw_create(const Rect& body) {
  if (draft_patch_ != ed_.other_patches() + app_.load_generation()) {
    draft_patch_ = ed_.other_patches() + app_.load_generation();
    start_draft();
  }
  const float s = theme_.scale();
  const PresetSpacing gaps = preset_spacing(theme_);
  const float gap = gaps.create_rows;
  const float field_h = 26.0f * s, label_w = 68.0f * s;
  const float micro = theme_.font_size(FontSize::Micro);
  const ColorTokens& c = theme_.colors().color;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  float y = body.y0;
  const float heading = inspector_heading_height(theme_);
  inspector_draw_heading("preset/create/source", {body.x0, y, body.x1, y + heading}, "CURRENT PATCH",
                         std::to_string(ed_.patch().modules.size()) + " MODULES", theme_, fonts_);
  y += heading + gap;
  const auto field = [&](const char* label, float height) {
    const float w = inspector_text_w(fonts_.mono_bold, micro, label);
    dl->AddText(fonts_.mono_bold, micro, ImVec2(body.x0 + label_w - 8.0f * s - w, y + 7.0f * s), to_u32(c.ink_muted), label);
    const Rect r{body.x0 + label_w, y, body.x1, y + height};
    y += height + gap;
    return r;
  };
  draw_text_field("preset/create/name", field("NAME:", field_h), draft_.name, "NEW PRESET NAME", theme_, fonts_);
  draw_text_field("preset/create/author", field("AUTHOR:", field_h), draft_.author, "YOUR NAME", theme_, fonts_);
  const Rect category = field("CATEGORY:", field_h);
  draw_text_field("preset/create/tags", field("TAGS:", field_h), draft_.tags, "modal, warm", theme_, fonts_);
  draw_text_area("preset/create/notes", field("NOTES:", 84.0f * s), draft_.notes, theme_, fonts_);
  const float button_h = 30.0f * s;
  const std::string name = trimmed(draft_.name);
  const bool create =
      draw_button("preset/create/save", {body.x0, y, body.x1, y + button_h}, "CREATE PRESET",
                  name.empty() ? ButtonVariant::Disabled : ButtonVariant::Primary, theme_, fonts_, IconCategory::Ui, "save");
  y += button_h;
  std::vector<std::string> options = categories();
  if (std::ranges::find(options, draft_.category) == options.end()) options.push_back(draft_.category);
  int chosen = int(std::ranges::find(options, draft_.category) - options.begin());
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  if (draw_dropdown("preset/create/category", category, options, &chosen, category_, theme_, fonts_,
                    {0.0f, 0.0f, display.x, display.y}))
    draft_.category = options[size_t(chosen)];
  if (create) {
    PatchMetadata metadata{name, trimmed(draft_.author), split_tags(draft_.tags), trimmed(draft_.notes)};
    if (draft_.category != kNoCategory) metadata.tags.insert(metadata.tags.begin(), lower(draft_.category));
    app_.request_create(metadata, [this] {
      const std::filesystem::path folder = folder_ ? folder_() : std::filesystem::path();
      const std::u8string id = app_.current_file().lexically_relative(folder).u8string();
      selected_ = "file/" + std::string(id.begin(), id.end());
      if (show_info_) show_info_();
    });
  }
  return y + gaps.tab_end - body.y0;
}

}
