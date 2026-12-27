// SPDX-License-Identifier: GPL-3.0-or-later
#include <editors/curve_editor.h>

#include <graphics/compressor.h>
#include <inspector/expose.h>
#include <pmo/registry.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>

namespace pmo::ui {

namespace {

constexpr float kFieldWidth = 92.0f;
constexpr float kSideWidth = 250.0f;
constexpr float kWideEnough = 600.0f;
constexpr float kTallEnough = 400.0f;
constexpr float kSmallestGraph = 150.0f;
constexpr float kStackedGraph = 190.0f;
constexpr float kFourColumns = 640.0f;
constexpr float kLabelAway = 10.0f;
constexpr double kWheelPause = 0.6;
constexpr double kWheelStep = 0.12;
constexpr const char* kEqHint =
    "DRAG A POINT FOR ITS PITCH AND GAIN. TURN THE WHEEL OVER A BELL FOR ITS Q.";
constexpr const char* kCompressorHint =
    "DRAG A POINT SIDEWAYS FOR ITS THRESHOLD, UP OR DOWN FOR THE GAIN. TURN THE WHEEL OVER IT FOR ITS RATIO.";
constexpr std::array<const char*, 3> kBands{"low", "mid", "high"};

std::string upper_case(std::string text) {
  for (char& c : text) c = c >= 'a' && c <= 'z' ? char(c - 'a' + 'A') : c;
  return text;
}

}

void CurveEditor::open(uint32_t module) {
  module_ = module;
  open_ = target() != nullptr;
  band_ = 1;
  scroll_ = {};
  drag_ = {};
  typed_.clear();
  wheel_param_.clear();
}

void CurveEditor::close() {
  open_ = false;
  drag_ = {};
  typed_.clear();
}

const PatchModule* CurveEditor::target() const {
  const PatchModule* module = ed_.find_module(module_);
  return module != nullptr && edits(module->type) ? module : nullptr;
}

bool CurveEditor::is_eq() const { return target()->type == "eq"; }

double CurveEditor::value(std::string_view param) const {
  const auto& params = target()->params;
  const auto it = params.find(std::string(param));
  return it != params.end() ? it->second : double(ed_.param_info(module_, param)->def);
}

void CurveEditor::record(std::string_view param) {
  if (history_ != nullptr) history_->record("EDIT " + upper_case(ed_.param_info(module_, param)->label));
}

void CurveEditor::change(const std::string& param, double wanted) {
  if (wanted == value(param)) return;
  record(param);
  ed_.set_param(module_, param, wanted);
}

void CurveEditor::turn_wheel(const std::string& param) {
  ImGuiIO& io = ImGui::GetIO();
  if (param.empty()) return;
  ImGui::SetKeyOwner(ImGuiKey_MouseWheelY, ImGui::GetID("##wheel"));
  if (io.MouseWheel == 0.0f) return;
  const ParamInfo& info = *ed_.param_info(module_, param);
  const double now = value(param);
  const double wanted = std::clamp(now * std::exp(kWheelStep * double(io.MouseWheel) * (io.KeyShift ? 0.1 : 1.0)),
                                   double(info.min), double(info.max));
  if (wanted == now) return;
  const bool same_turn = param == wheel_param_ && ed_.edit_revision() == wheel_revision_ &&
                         ImGui::GetTime() - wheel_time_ <= kWheelPause;
  if (!same_turn) record(param);
  wheel_param_ = param;
  wheel_time_ = ImGui::GetTime();
  ed_.set_param(module_, param, wanted);
  wheel_revision_ = ed_.edit_revision();
}

void CurveEditor::field(const Rect& r, const std::string& param) {
  const ParamInfo& info = *ed_.param_info(module_, param);
  const std::string shown = format_param_value(info, value(param));
  std::array<char, 48>& typed = typed_[param];
  const std::string id = "##" + param;
  if (ImGui::GetActiveID() != ImGui::GetID(id.c_str())) std::snprintf(typed.data(), typed.size(), "%s", shown.c_str());
  const EditorDraw draw(look_, r);
  if (!draw.input(r, id.c_str(), ("curve/field/" + param).c_str(), typed.data(), typed.size(), true)) return;
  double wanted = 0.0;
  if (typed.data() == shown || !parse_param_value(info, typed.data(), wanted) || !std::isfinite(wanted)) return;
  change(param, std::clamp(wanted, double(info.min), double(info.max)));
}

void CurveEditor::labelled_field(EditorDraw& ui, const std::string& label, const std::string& param) {
  const float s = ui.s();
  const Rect row{ui.area().x0, ui.y(), ui.area().x1, ui.y() + ui.row_height()};
  const float split = row.x1 - kFieldWidth * s;
  ui.text({row.x0, row.y0, split - ui.gap(), row.y1}, label, ui.colors().ink_muted, false);
  field({split, row.y0, row.x1, row.y1}, param);
  ui.set_y(row.y1 + 0.5f * ui.gap());
}

void CurveEditor::draw_curve(const Rect& frame, const ModuleGraphic& graphic, const std::vector<Point>& points) {
  const Theme& theme = look_.tokens();
  const float s = theme.scale();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  draw_module_graphic(dl, theme, look_.type(), frame, s, graphic, GraphicDetail::Full);
  pmo::gui::name_rect("curve/graph", frame);
  GraphicEdit edit;
  edit.value = [this](std::string_view param) { return value(param); };
  edit.info = [this](std::string_view param) { return ed_.param_info(module_, param); };
  edit.before = [this](std::string_view param) { record(param); };
  edit.change = [this](std::string_view param, double wanted) { ed_.set_param(module_, std::string(param), wanted); };
  ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
  drag_graphic_handles("curve/graph", module_, frame, s, graphic, drag_, edit);
  ImGui::PopItemFlag();
  const Rect plot = graphic_plot_area(frame, s);
  const float size = theme.font_size(FontSize::Micro);
  const float away = kLabelAway * s;
  const ImVec2 pointer = ImGui::GetIO().MousePos;
  float nearest = away;
  int over = -1;
  for (size_t i = 0; i < points.size(); ++i) {
    const ImVec2 at{plot.x0 + graphic.handles[i].at.x * plot.w(), plot.y1 - graphic.handles[i].at.y * plot.h()};
    const char* label = points[i].label.c_str();
    const ImVec2 text = look_.type().mono->CalcTextSizeA(size, FLT_MAX, 0.0f, label);
    const float x = std::max(plot.x0, std::min(at.x - 0.5f * text.x, plot.x1 - text.x));
    const float y = at.y - away - text.y >= plot.y0 ? at.y - away - text.y : at.y + away;
    dl->AddText(look_.type().mono, size, {x, y}, to_u32(theme.colors().color.ink_muted), label);
    pmo::gui::name_rect(("curve/point/" + points[i].label).c_str(), {x, y, x + text.x, y + text.y});
    const float distance = std::hypot(at.x - pointer.x, at.y - pointer.y);
    if (distance >= nearest) continue;
    nearest = distance;
    over = int(i);
  }
  if (over >= 0 && ImGui::IsWindowHovered()) turn_wheel(points[size_t(over)].wheel_param);
}

float CurveEditor::draw_eq(EditorDraw& ui, const GraphicSource& source) {
  struct Band {
    const char* title;
    const char* param;
    bool bell;
  };
  constexpr std::array<Band, 4> kEqBands{
      {{"LOW SHELF", "low", false}, {"BELL 1", "bell1", true}, {"BELL 2", "bell2", true}, {"HIGH SHELF", "high", false}}};
  const float s = ui.s();
  const Rect all = ui.rest();
  const bool roomy = all.h() >= kTallEnough * s;
  const int across = all.w() >= kFourColumns * s ? 4 : 2;
  const float band_height = ui.row_height() + 3.0f * (ui.row_height() + 0.5f * ui.gap());
  const float below = ui.hint_height(kEqHint) + ui.gap() + band_height * float(4 / across);
  const Rect graph{all.x0, all.y0, all.x1,
                   all.y0 + (roomy ? std::max(kSmallestGraph * s, all.h() - below - ui.gap()) : kStackedGraph * s)};
  std::vector<Point> points;
  for (const Band& band : kEqBands) points.push_back({band.title, band.bell ? std::string(band.param) + "_q" : ""});
  draw_curve(graph, build_module_graphic(source), points);
  ui.set_y(graph.y1 + ui.gap());
  ui.hint("curve/hint", kEqHint);
  const float space = 3.0f * ui.gap();
  const float width = (all.w() - space * float(across - 1)) / float(across);
  float top = ui.y();
  float bottom = top;
  for (size_t i = 0; i < kEqBands.size(); ++i) {
    const int column = int(i) % across;
    if (column == 0) top = bottom;
    const float x = all.x0 + float(column) * (width + space);
    EditorDraw part(look_, {x, top, x + width, all.y1});
    const std::string param = kEqBands[i].param;
    part.text({x, top, x + width, top + part.row_height()}, kEqBands[i].title, ui.colors().ink);
    part.set_y(top + part.row_height());
    labelled_field(part, "FREQ", param + "_freq");
    labelled_field(part, "GAIN", param + "_gain");
    if (kEqBands[i].bell) labelled_field(part, "Q", param + "_q");
    bottom = std::max(bottom, part.y());
  }
  return bottom;
}

void CurveEditor::draw_band_fields(EditorDraw& ui, const std::string& band) {
  labelled_field(ui, "THRESHOLD ABOVE", band + "_upper_threshold");
  labelled_field(ui, "RATIO ABOVE", band + "_upper_ratio");
  labelled_field(ui, "THRESHOLD BELOW", band + "_lower_threshold");
  labelled_field(ui, "RATIO BELOW", band + "_lower_ratio");
  labelled_field(ui, "GAIN", band + "_gain");
}

void CurveEditor::draw_whole_fields(EditorDraw& ui) {
  labelled_field(ui, "ATTACK", "attack");
  labelled_field(ui, "RELEASE", "release");
  labelled_field(ui, "INPUT GAIN", "input_gain");
  labelled_field(ui, "OUTPUT GAIN", "output_gain");
  labelled_field(ui, "MIX", "mix");
}

float CurveEditor::draw_compressor(EditorDraw& ui, const GraphicSource& source) {
  const float s = ui.s();
  const bool three = value("bands") >= 0.5;
  ui.label("BANDS");
  const int count = ui.choice("curve/bands", {"1", "3"}, {"curve/bands/1", "curve/bands/3"}, three ? 1 : 0);
  if (count >= 0) change("bands", double(count));
  if (three) {
    const int picked = ui.choice("curve/band", {"LOW", "MID", "HIGH"},
                                 {"curve/band/low", "curve/band/mid", "curve/band/high"}, band_);
    if (picked >= 0) band_ = picked;
  }
  ui.next_row();
  const std::string band = three ? kBands[size_t(band_)] : "mid";
  const Rect all = ui.rest();
  const bool beside = all.w() >= kWideEnough * s && all.h() >= kTallEnough * s;
  const std::vector<Point> points{{"ABOVE", band + "_upper_ratio"}, {"BELOW", band + "_lower_ratio"}};
  const float side = beside ? kSideWidth * s : 0.0f;
  const float right = beside ? all.x1 - side - 2.0f * ui.gap() : all.x1;
  const float below = EditorDraw(look_, {all.x0, all.y0, right, all.y1}).hint_height(kCompressorHint);
  const Rect graph{all.x0, all.y0, right,
                   all.y0 + (beside ? std::max(kSmallestGraph * s, all.h() - below - ui.gap()) : kStackedGraph * s)};
  draw_curve(graph, compressor_band_graphic(source, band), points);
  EditorDraw footer(look_, {graph.x0, graph.y1 + ui.gap(), graph.x1, all.y1});
  footer.hint("curve/hint", kCompressorHint);
  EditorDraw fields(look_, beside ? Rect{all.x1 - side, all.y0, all.x1, all.y1}
                                  : Rect{all.x0, footer.y(), all.x1, all.y1});
  const auto title = [&](const std::string& text) {
    fields.text({fields.area().x0, fields.y(), fields.area().x1, fields.y() + fields.row_height()}, text, ui.colors().ink);
    fields.set_y(fields.y() + fields.row_height());
  };
  title(three ? upper_case(band) + " BAND" : "CURVE");
  draw_band_fields(fields, band);
  fields.skip(12.0f);
  title(three ? "ALL BANDS" : "TIME AND LEVEL");
  draw_whole_fields(fields);
  return beside ? all.y1 : fields.y();
}

float CurveEditor::draw_body(const Rect& view) {
  EditorDraw ui(look_, view);
  const PatchModule& module = *target();
  const GraphicSource source{module, *ed_.registry().find(module.type), 0, nullptr};
  return is_eq() ? draw_eq(ui, source) : draw_compressor(ui, source);
}

void CurveEditor::draw(const char* id) {
  if (!open_) return;
  if (target() == nullptr) {
    close();
    return;
  }
  const std::string title = module_effective_label(ed_, module_) + (is_eq() ? " / CURVE" : " / BANDS");
  const EditorFrame frame = begin_editor_window(id, "curve", title, 960.0f, 640.0f, place_, look_);
  if (!frame.visible) {
    end_editor_window();
    return;
  }
  EditorDraw(look_, frame.body).scroll("##curve_body", frame.body, scroll_,
                                      [this](const Rect& view) { return draw_body(view); });
  if (frame.close) close();
  end_editor_window();
}

}
