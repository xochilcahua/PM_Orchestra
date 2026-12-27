// SPDX-License-Identifier: GPL-3.0-or-later
#include <wavetable/wavetable_picker.h>

#include <file_request.h>
#include <file_write.h>
#include <graphics/table_names.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <tad/editor_window.h>
#include <tad/fill.h>
#include <patchbay/bypass.h>
#include <patchbay/history.h>
#include <pmo/gui/ui.h>
#include <wavetable/wavetable.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <string>
#include <vector>

namespace pmo::ui {

namespace {

constexpr size_t kMaxImportBytes = 40u * 1024u * 1024u;
constexpr float kSideWidth = 300.0f;
constexpr float kCategoryWidth = 88.0f;
constexpr float kPreviewWidth = 44.0f;
constexpr float kWideEnough = 600.0f;
constexpr float kTallEnough = 330.0f;
constexpr float kSmallestGraph = 150.0f;
constexpr float kStackedGraph = 190.0f;
constexpr float kRow = 22.0f;
constexpr int kMostTicks = 64;

const GraphicLine& preview_of(size_t table) {
  static std::vector<GraphicLine> known(wavetable::factory_tables().size());
  if (known[table].points.empty()) known[table] = table_preview(wavetable::factory_tables()[table]);
  return known[table];
}

const std::vector<std::string>& categories() {
  static const std::vector<std::string> all = [] {
    std::vector<std::string> out{"all"};
    for (const wavetable::FactoryTable& table : wavetable::factory_tables())
      if (std::find(out.begin(), out.end(), table.category) == out.end()) out.push_back(table.category);
    return out;
  }();
  return all;
}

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
  scroll_ = {};
  body_scroll_ = {};
  reveal_ = true;
  seen_revision_ = 0;
  seen_data_.reset();
  loaded_.reset();
}

void WavetablePicker::close() {
  open_ = false;
  message_.clear();
}

bool WavetablePicker::sync() {
  const PatchModule* module = ed_.find_module(module_);
  if (module == nullptr || module->type != "wavetable") {
    close();
    return false;
  }
  if (seen_revision_ != ed_.edit_revision()) refresh();
  return true;
}

void WavetablePicker::refresh() {
  seen_revision_ = ed_.edit_revision();
  const PatchModule& module = *ed_.find_module(module_);
  const RegistryEntry* entry = ed_.registry().find(module.type);
  if (loaded_ == nullptr || seen_data_ != module.data) {
    seen_data_ = module.data;
    loaded_ = load_graphic_data(module, *entry);
  }
  const auto* data = static_cast<const wavetable::WavetableData*>(loaded_.get());
  const GraphicSource source{module, *entry, 0, loaded_.get()};
  frames_ = data != nullptr ? data->frames : 0;
  frame_ = std::clamp(source.value("frame"), 0.0f, float(std::max(0, frames_ - 1)));
  graphic_ = build_module_graphic(source);
  graphic_.caption.clear();
}

void WavetablePicker::pick(const std::string& name) {
  for (const wavetable::FactoryTable& table : wavetable::factory_tables()) {
    if (name != table.name) continue;
    const Json doc{{"factory", name}};
    const Json* now = ed_.data_of(module_);
    if (now == nullptr || *now != doc) {
      if (history_ != nullptr) history_->record("SELECT WAVETABLE");
      ed_.set_data(module_, doc);
    }
    message_.clear();
    return;
  }
}

void WavetablePicker::ask_file() {
  ask_file_(FilePurpose::OpenWavetable, {}, [this, module = module_](const std::filesystem::path& path) {
    if (open_ && module_ == module) import_file(path);
  });
}

bool WavetablePicker::import_file(const std::filesystem::path& file) {
  const std::string path = file.string();
  std::string text;
  const ReadStatus read = read_file_capped(file, kMaxImportBytes, text, message_);
  if (read == ReadStatus::TooLarge) message_ = "Wavetable file is larger than 40 MiB";
  if (read != ReadStatus::Read) return false;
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
    if (ed_.find_module(module_) == nullptr) return false;
    if (history_ != nullptr) history_->record("IMPORT WAVETABLE");
    ed_.set_data(module_, doc);
    message_.clear();
    return true;
  } catch (const std::exception& e) {
    message_ = e.what();
    return false;
  }
}

std::string WavetablePicker::picked() const {
  const Json* data = ed_.data_of(module_);
  if (data == nullptr || !data->is_object() || !data->contains("factory") || !data->at("factory").is_string()) return {};
  return data->at("factory").get<std::string>();
}

void WavetablePicker::scrub(float frame) {
  const double wanted = std::round(100.0 * std::clamp(double(frame), 0.0, double(frames_ - 1))) / 100.0;
  frame_ = float(wanted);
  const PatchModule* module = ed_.find_module(module_);
  const auto it = module->params.find("frame");
  if (it != module->params.end() && it->second == wanted) return;
  if (!recorded_ && history_ != nullptr) history_->record("EDIT FRAME");
  recorded_ = true;
  ed_.set_param(module_, "frame", wanted);
  refresh();
}

void WavetablePicker::draw_wave(const Rect& frame) {
  const float s = look_.tokens().scale();
  ImGui::SetCursorScreenPos({frame.x0, frame.y0});
  ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
  ImGui::InvisibleButton("##wave", {frame.w(), frame.h()});
  ImGui::PopItemFlag();
  if (frames_ > 1) {
    if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    if (ImGui::IsItemActivated()) {
      recorded_ = false;
      scrubbed_ = frame_;
    }
    const float moved = ImGui::GetIO().MouseDelta.x * (ImGui::GetIO().KeyShift ? 0.1f : 1.0f);
    const float across = graphic_plot_area(frame, s).w();
    if (ImGui::IsItemActive() && moved != 0.0f && across >= 1.0f) {
      scrubbed_ = std::clamp(scrubbed_ + moved / across * float(frames_ - 1), 0.0f,
                             float(frames_ - 1));
      scrub(scrubbed_);
    }
  }
  draw_module_graphic(ImGui::GetWindowDrawList(), look_.tokens(), look_.type(), frame, s, graphic_, GraphicDetail::Full);
  pmo::gui::name_rect("wavetable/graph", frame);
}

void WavetablePicker::draw_strip(EditorDraw& ui) {
  if (frames_ <= 1) {
    ui.hint("wavetable/readout", frames_ == 1 ? "THIS TABLE HAS ONE FRAME." : "NO TABLE YET. CHOOSE ONE FROM THE LIST.");
    return;
  }
  const float s = ui.s();
  char text[96];
  std::snprintf(text, sizeof text, "FRAME %.4g OF %d. DRAG ACROSS THE WAVE OR THE BAR TO MOVE THROUGH THEM.",
                double(frame_) + 1.0, frames_);
  ui.hint("wavetable/readout", text);
  const Rect r{ui.area().x0, ui.y(), ui.area().x1, ui.y() + 16.0f * s};
  const ColorTokens& c = ui.colors();
  ImGui::SetCursorScreenPos({r.x0, r.y0});
  ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
  ImGui::InvisibleButton("##frames", {r.w(), r.h()});
  ImGui::PopItemFlag();
  if (ImGui::IsItemActivated()) recorded_ = false;
  const float thumb = 8.0f * s;
  const Rect track{r.x0 + 0.5f * thumb, r.y0, r.x1 - 0.5f * thumb, r.y1};
  const ImGuiIO& io = ImGui::GetIO();
  if (track.w() >= 1.0f && ImGui::IsItemActive() && (ImGui::IsItemActivated() || io.MouseDelta.x != 0.0f))
    scrub((io.MousePos.x - track.x0) / track.w() * float(frames_ - 1));
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float middle = r.cy();
  fill::rect(dl, track.x0, middle, track.x1, middle + s, c.border_subtle);
  if (frames_ <= kMostTicks)
    for (int i = 0; i < frames_; ++i) {
      const float x = track.x0 + track.w() * float(i) / float(frames_ - 1);
      fill::rect(dl, x, middle - 3.0f * s, x + s, middle + 4.0f * s, c.border_subtle);
    }
  const float at = track.x0 + track.w() * frame_ / float(frames_ - 1);
  fill::rect(dl, at - 0.5f * thumb, r.y0, at + 0.5f * thumb, r.y1, c.ink);
  pmo::gui::name_rect("wavetable/frames", r);
  ui.set_y(r.y1 + ui.gap());
}

float WavetablePicker::draw_categories(const Rect& view) {
  const EditorDraw list(look_, view);
  float y = view.y0;
  for (const std::string& category : categories()) {
    const Rect r{view.x0, y, view.x1, y + kRow * list.s()};
    y = r.y1;
    if (!list.row(r, ("wavetable/category/" + category).c_str(), category, category == category_)) continue;
    category_ = category;
    scroll_ = {};
    scroll_.wanted = 0.0f;
    reveal_ = true;
  }
  return y;
}

float WavetablePicker::draw_tables(const Rect& view) {
  const EditorDraw list(look_, view);
  const float s = list.s();
  const std::string current = picked();
  const auto tables = wavetable::factory_tables();
  float y = view.y0;
  for (size_t i = 0; i < tables.size(); ++i) {
    if (category_ != "all" && category_ != tables[i].category) continue;
    const std::string id = tables[i].name;
    const std::string name = "wavetable/item/" + id;
    const Rect r{view.x0, y, view.x1, y + kRow * s};
    y = r.y1;
    const bool active = id == current;
    if (list.row(r, name.c_str(), table_name(id), active, r.w() - (kPreviewWidth + 22.0f) * s)) pick(id);
    if (active && reveal_) scroll_.wanted = std::max(0.0f, r.y0 - view.y0 - 4.0f * kRow * s);
    if (!ImGui::IsRectVisible({r.x0, r.y0}, {r.x1, r.y1})) continue;
    const Rect wave{r.x1 - (kPreviewWidth + 8.0f) * s, r.y0 + 4.0f * s, r.x1 - 8.0f * s, r.y1 - 4.0f * s};
    std::vector<ImVec2> points;
    for (const ImVec2& p : preview_of(i).points) points.push_back({wave.x0 + p.x * wave.w(), wave.y1 - p.y * wave.h()});
    const Color ink = active ? list.colors().button_primary_text : list.colors().ink_muted;
    ImGui::GetWindowDrawList()->AddPolyline(points.data(), int(points.size()), to_u32(ink), ImDrawFlags_None, s);
    pmo::gui::name_rect((name + "/preview").c_str(), wave);
  }
  reveal_ = false;
  return y;
}

void WavetablePicker::draw_import(EditorDraw& ui) {
  if (!ask_file_) {
    ui.input(ui.place(ui.area().w()), "##wavetable_import_path", "wavetable/import_path", import_path_.data(),
             import_path_.size(), true);
    ui.next_row();
  }
  if (ui.button("wavetable/import", "IMPORT .WAV / .WT", ButtonVariant::Secondary, "import")) {
    if (ask_file_) ask_file();
    else import_file(expand_home(import_path_.data()));
  }
  ui.next_row();
}

float WavetablePicker::draw_body(const Rect& view) {
  EditorDraw ui(look_, view);
  if (!message_.empty()) ui.note("wavetable/message", message_, true);
  const std::string current = picked();
  ui.heading(!current.empty() ? table_name(current) : frames_ > 0 ? "Imported table" : "No table", "wavetable/name");
  ui.next_row();
  const float s = ui.s();
  const Rect all = ui.rest();
  const bool beside = all.w() >= kWideEnough * s && all.h() >= kTallEnough * s;
  const float side = beside ? kSideWidth * s : all.w();
  const float graph_h = beside ? std::max(kSmallestGraph * s, all.h() - footer_height_ - ui.gap()) : kStackedGraph * s;
  const Rect graph{all.x0, all.y0, beside ? all.x1 - side - 2.0f * ui.gap() : all.x1, all.y0 + graph_h};
  draw_wave(graph);
  EditorDraw footer(look_, {graph.x0, graph.y1 + ui.gap(), graph.x1, all.y1});
  draw_strip(footer);
  footer_height_ = footer.y() - graph.y1 - 2.0f * ui.gap();
  const float line = kTokens.stroke.border * s;
  const float split = kCategoryWidth * s;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  Rect box{all.x1 - side, all.y0, all.x1, all.y1 - import_height_ - ui.gap()};
  if (beside) {
    fill::rect(dl, box.x0, box.y0, box.x1, box.y1, ui.colors().panel);
    draw_categories({box.x0 + line, box.y0 + line, box.x0 + split, box.y1 - line});
    const Rect list{box.x0 + split + line, box.y0 + line, box.x1 - line, box.y1 - line};
    pmo::gui::name_rect("wavetable/list", list);
    ui.scroll("##wavetable_list", list, scroll_, [this](const Rect& rows) { return draw_tables(rows); });
  } else {
    box.y0 = footer.y() + ui.gap();
    const float left = draw_categories({box.x0, box.y0, box.x0 + split, box.y0});
    const float right = draw_tables({box.x0 + split + line, box.y0, box.x1, box.y0});
    box.y1 = std::max(left, right);
    pmo::gui::name_rect("wavetable/list", {box.x0 + split + line, box.y0, box.x1, box.y1});
  }
  fill::rect(dl, box.x0 + split, box.y0, box.x0 + split + line, box.y1, ui.colors().border_subtle);
  fill::outline(dl, box, ui.colors().border, line);
  EditorDraw files(look_, {box.x0, box.y1 + ui.gap(), box.x1, all.y1});
  draw_import(files);
  import_height_ = files.y() - box.y1 - 2.0f * ui.gap();
  return beside ? all.y1 : files.y();
}

void WavetablePicker::draw(const char* id) {
  if (!open_ || !sync()) return;
  const EditorFrame frame = begin_editor_window(id, "wavetable", bypass_module_label(ed_, module_) + " / TABLE", 960.0f,
                                                640.0f, place_, look_);
  if (!frame.visible) {
    end_editor_window();
    return;
  }
  EditorDraw(look_, frame.body).scroll("##wavetable_body", frame.body, body_scroll_,
                                      [this](const Rect& view) { return draw_body(view); });
  if (frame.close) close();
  end_editor_window();
}

}
