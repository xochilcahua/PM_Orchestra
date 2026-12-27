// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/patchbay.h>

#include <patchbay/param_controls.h>

#include <imgui.h>
#include <pmo/gui/ui.h>
#include <pmo/param_map.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pmo::ui {

using pmo::gui::name_item;
using pmo::gui::name_rect;
using pmo::gui::PatchbayCanvas;

namespace {
double round4(double v) { return std::round(v * 1e4) / 1e4; }
double legacy_semitones_to_hz(double s) { return 440.0 * std::pow(2.0, (s - 69.0) / 12.0); }
double legacy_hz_to_semitones(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0); }
}

Patchbay::Patchbay(PatchEditor& editor) : ed_(editor) {
  canvas_.set_on_cable_created([this](const pmo::gui::Cable& c) {
    const bool in_sync = synced_ == ed_.structure_revision();
    auto o = outlets_.find(c.outlet);
    auto i = inlets_.find(c.inlet);
    if (o == outlets_.end() || i == inlets_.end()) return;
    const PortRef& to = i->second;
    const bool ok = to.param ? ed_.add_cable(o->second.module, o->second.id, to.module, "", to.id)
                             : ed_.add_cable(o->second.module, o->second.id, to.module, to.id, "");
    if (ok) {
      cable_ids_.push_back(c.id);
      if (in_sync) synced_ = ed_.structure_revision();
    }
  });
  canvas_.set_on_cable_deleted([this](const pmo::gui::Cable& c) {
    const bool in_sync = synced_ == ed_.structure_revision();
    for (size_t k = 0; k < cable_ids_.size(); ++k)
      if (cable_ids_[k] == c.id) {
        ed_.remove_cable(k);
        cable_ids_.erase(cable_ids_.begin() + std::ptrdiff_t(k));
        break;
      }
    if (in_sync) synced_ = ed_.structure_revision();
  });
  canvas_.set_on_box_moved([this](pmo::gui::BoxId b, float x, float y) {
    auto it = boxes_.find(b);
    if (it != boxes_.end()) ed_.move_module(it->second, double(x), double(y));
  });
  canvas_.set_cable_menu([this](pmo::gui::CableId cid) {
    size_t index = cable_ids_.size();
    for (size_t k = 0; k < cable_ids_.size(); ++k)
      if (cable_ids_[k] == cid) index = k;
    if (index >= ed_.patch().cables.size()) return;
    if (!ed_.patch().cables[index].to.param.empty()) {
      ImGui::TextUnformatted("Cable Amount");
      float a = float(ed_.patch().cables[index].amount);
      ImGui::SetNextItemWidth(90.0f);
      if (ImGui::InputFloat("##amount", &a, 0.0f, 0.0f, "%.3f",
                            ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll)) {
        ed_.set_cable_amount(index, double(a));
        ImGui::CloseCurrentPopup();
      }
      name_item("menu/amount");
    }
    if (ImGui::MenuItem("Delete Cable")) {
      const bool in_sync = synced_ == ed_.structure_revision();
      canvas_.remove_cable(cid);
      (void)in_sync;
    }
    name_item("menu/delete");
  });
}

Patchbay::~Patchbay() = default;

void Patchbay::rebuild() {
  canvas_.clear();
  outlets_.clear();
  inlets_.clear();
  boxes_.clear();
  cable_ids_.clear();
  std::map<std::pair<uint32_t, std::string>, pmo::gui::PortId> out_port, in_port;
  for (const PatchModule& m : ed_.patch().modules) {
    const ModuleInfo* info = ed_.info_of(m.id);
    if (!info) continue;
    const uint32_t id = m.id;
    const std::string title = std::string(info->label) + "#" + std::to_string(id);
    const auto box = canvas_.add_box(title, float(m.pos[0]), float(m.pos[1]));
    boxes_[box] = id;
    for (const PortInfo& p : info->inlets) {
      const auto pid = canvas_.add_inlet(box, p.label);
      inlets_[pid] = {id, p.id, false};
      in_port[{id, p.id}] = pid;
    }
    for (const PortInfo& p : info->outlets) {
      const auto pid = canvas_.add_outlet(box, p.label);
      outlets_[pid] = {id, p.id, false};
      out_port[{id, p.id}] = pid;
    }
    for (const ParamInfo& p : info->params) {
      const std::string pin = std::string("param:") + p.id;
      const ParamInfo* pp = &p;
      auto menu = [this, id, pp] {
        if (!ed_.is_exposed(id, pp->id)) {
          if (ImGui::MenuItem("Expose")) ed_.expose(id, pp->id);
          name_item("menu/expose");
        } else {
          if (ImGui::MenuItem("Unexpose")) ed_.unexpose(id, pp->id);
          name_item("menu/unexpose");
        }
      };
      const auto pid = canvas_.add_param_row(box, pin, [this, id, title, pp] { param_widget(id, title, *pp); },
                                             p.unit != Unit::Choice, menu);
      if (pid) {
        inlets_[pid] = {id, p.id, true};
        in_port[{id, pin}] = pid;
      }
    }
    const bool is_modal = std::string_view(info->type) == "modal";
    const bool is_wavetable = std::string_view(info->type) == "wavetable";
    const bool is_curve = std::string_view(info->type) == "curve";
    const bool is_sequencer = std::string_view(info->type) == "sequencer";
    const bool is_segments = std::string_view(info->type) == "segments";
    const bool is_expression = std::string_view(info->type) == "expression";
    if (is_modal) {
      canvas_.add_param_row(
          box, "editor",
          [this, id, title] {
            if (ImGui::Button("Table A...") && on_open_modetable_) on_open_modetable_(id);
            name_item(("data/open/" + title).c_str());
            ImGui::SameLine();
            if (ImGui::Button("Table B...") && on_open_modetable_b_) on_open_modetable_b_(id);
            name_item(("data/open_b/" + title).c_str());
          },
          false, {});
    } else if (is_wavetable) {
      canvas_.add_param_row(
          box, "editor",
          [this, id, title] {
            if (ImGui::Button("Wavetable...") && on_open_wavetable_) on_open_wavetable_(id);
            name_item(("data/open/" + title).c_str());
          },
          false, {});
    } else if (is_curve || is_sequencer || is_segments || is_expression) {
      const char* button_label = is_curve       ? "Curve..."
                                 : is_sequencer ? "Sequencer..."
                                 : is_segments  ? "Segments..."
                                                : "Expression...";
      canvas_.add_param_row(
          box, "editor",
          [this, id, title, button_label, is_curve, is_sequencer, is_segments] {
            if (ImGui::Button(button_label)) {
              if (is_curve && on_open_curve_) on_open_curve_(id);
              else if (is_sequencer && on_open_sequencer_) on_open_sequencer_(id);
              else if (is_segments && on_open_segments_) on_open_segments_(id);
              else if (!is_curve && !is_sequencer && !is_segments && on_open_expression_) on_open_expression_(id);
            }
            name_item(("data/open/" + title).c_str());
          },
          false, {});
    }
    float need = 0.0f;
    if (is_modal) need = 230.0f;
    for (const ParamInfo& p : info->params) need = std::max(need, row_width_needed(p));
    canvas_.set_box_min_width(box, need + 20.0f);
    canvas_.set_box_header(box, [this, id, title] {
      ImGui::SmallButton("x");
      const ImGuiIO& io = ImGui::GetIO();
      const ImVec2 lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
      const ImVec2 c = io.MouseClickedPos[0];
      const bool clicked = ImGui::IsItemHovered() && ImGui::IsMouseReleased(0) && c.x >= lo.x && c.x < hi.x &&
                           c.y >= lo.y && c.y < hi.y;
      if (clicked) ed_.delete_module(id);
      name_item(("delete/" + title).c_str());
    });
  }
  for (const PatchCable& c : ed_.patch().cables) {
    pmo::gui::CableId made = 0;
    auto o = out_port.find({c.from.module, c.from.outlet});
    auto i = in_port.find({c.to.module, c.to.param.empty() ? c.to.inlet : "param:" + c.to.param});
    if (o != out_port.end() && i != in_port.end()) {
      try {
        made = canvas_.add_cable(o->second, i->second);
      } catch (const std::invalid_argument&) {
      }
    }
    cable_ids_.push_back(made);
  }
  synced_ = ed_.structure_revision();
}

namespace {
void draw_row_text(const std::string& key, const ParamInfo& p, const std::string& value, float right_inset) {
  const ImVec2 lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
  const float pad = ImGui::GetStyle().FramePadding.x;
  const float th = ImGui::GetTextLineHeight();
  const float y = lo.y + 0.5f * (hi.y - lo.y - th);
  const float nw = ImGui::CalcTextSize(p.label).x, vw = ImGui::CalcTextSize(value.c_str()).x;
  const ImU32 col = ImGui::GetColorU32(ImGuiCol_Text);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddText(ImVec2(lo.x + pad, y), col, p.label);
  dl->AddText(ImVec2(hi.x - right_inset - pad - vw, y), col, value.c_str());
  name_rect(("paramname/" + key).c_str(), {lo.x + pad, y, lo.x + pad + nw, y + th});
  name_rect(("paramvalue/" + key).c_str(), {hi.x - right_inset - pad - vw, y, hi.x - right_inset - pad, y + th});
}
}

float Patchbay::row_width_needed(const ParamInfo& p) {
  const float pad = ImGui::GetStyle().FramePadding.x;
  float value_w = 0.0f;
  if (p.unit == Unit::Choice) {
    for (const char* o : p.options) value_w = std::max(value_w, ImGui::CalcTextSize(o).x);
    value_w += ImGui::GetFrameHeight();
  } else {
    for (double v : {double(p.min), double(p.max), double(p.def)})
      value_w = std::max(value_w, ImGui::CalcTextSize(format_param(p, v).c_str()).x);
  }
  return ImGui::CalcTextSize(p.label).x + value_w + 3.0f * pad + 12.0f;
}

void Patchbay::param_widget(uint32_t id, const std::string& title, const ParamInfo& p) {
  const PatchModule* m = ed_.find_module(id);
  if (!m) return;
  auto it = m->params.find(p.id);
  const double v = it == m->params.end() ? double(p.def) : it->second;
  const std::string key = title + "/" + p.id;
  const std::string row = "param/" + key;
  if (p.unit == Unit::Choice) {
    const int cur = int(v + 0.5);
    const bool open = ImGui::BeginCombo("##v", "");
    name_item(row.c_str());
    draw_row_text(key, p, format_param(p, v), ImGui::GetFrameHeight());
    if (open) {
      for (size_t i = 0; i < p.options.size(); ++i) {
        if (ImGui::Selectable(p.options[i], int(i) == cur)) ed_.set_param(id, p.id, double(i));
        name_item((("choice/" + title + "/") + p.id + "/" + std::to_string(i)).c_str());
      }
      ImGui::EndCombo();
    }
    return;
  }
  const bool hz = p.unit == Unit::Semitones;
  if (typing_ == key) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%g", hz ? legacy_semitones_to_hz(v) : v);
    if (typing_grace_ == 3) ImGui::SetKeyboardFocusHere();
    if (ImGui::InputText("##typed", buf, sizeof buf,
                         ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll |
                             ImGuiInputTextFlags_CharsScientific)) {
      const double typed = std::atof(buf);
      ed_.set_param(id, p.id, round4(hz ? legacy_hz_to_semitones(std::max(typed, 1e-3)) : typed));
      typing_.clear();
    } else if (typing_grace_ > 0) {
      --typing_grace_;
    } else if (!ImGui::IsItemActive()) {
      typing_.clear();
    }
    name_item(row.c_str());
    return;
  }
  constexpr ImGuiSliderFlags kFlags = ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput;
  bool changed = false;
  double nv = v;
  if (p.curve.kind != Curve::Kind::Linear) {
    float sl = slot_from_param(p, float(v));
    changed = ImGui::SliderFloat("##v", &sl, 0.0f, 1.0f, "", kFlags);
    nv = six_digits(double(param_from_slot(p, sl)));
  } else {
    float f = float(v);
    changed = ImGui::SliderFloat("##v", &f, p.min, p.max, "", kFlags);
    const double step = p.unit == Unit::Decibels ? 10.0 : 1000.0;
    nv = std::round(double(f) * step) / step;
  }
  name_item(row.c_str());
  draw_row_text(key, p, format_param(p, v), 0.0f);
  if (ImGui::IsItemClicked(0) && ImGui::GetIO().KeyCtrl) {
    typing_ = key;
    typing_grace_ = 3;
  } else if (changed) {
    ed_.set_param(id, p.id, round4(nv));
  }
}

void Patchbay::draw_chrome() {
  const ImVec2 size = ImGui::GetIO().DisplaySize;
  constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                                      ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav |
                                      ImGuiWindowFlags_NoFocusOnAppearing;
  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(ImVec2(170, 28));
  if (ImGui::Begin("##toolbar", nullptr, kFlags)) {
    if (ImGui::Button("Palette")) palette_open_ = !palette_open_;
    name_item("toolbar/palette");
    ImGui::SameLine();
    if (ImGui::Button("Save") && on_save_) on_save_(ed_.save());
    name_item("toolbar/save");
  }
  ImGui::End();

  if (palette_open_) {
    ImGui::SetNextWindowPos(ImVec2(0, 30));
    ImGui::SetNextWindowSize(ImVec2(170, size.y - 60));
    if (ImGui::Begin("##palette", nullptr, kFlags)) {
      for (const char* group : palette_group_order()) {
        bool header = false;
        for (const RegistryEntry& e : ed_.registry().entries()) {
          if (std::string_view(palette_group_of(e.info->type)) != group) continue;
          if (!header) {
            ImGui::TextDisabled("%s", group);
            name_item((std::string("palette/group/") + group).c_str());
            header = true;
          }
          ImGui::PushID(e.info->type);
          if (ImGui::Selectable(e.info->label)) {
            const size_t n = ed_.patch().modules.size();
            ed_.add_module(e.info->type, 190.0 + 240.0 * double(n % 3), 40.0 + 240.0 * double(n / 3));
          }
          name_item((std::string("palette/item/") + e.info->type).c_str());
          ImGui::PopID();
        }
      }
    }
    ImGui::End();
  }

  if (!ed_.message().empty()) {
    ImGui::SetNextWindowPos(ImVec2(0, size.y - 24));
    ImGui::SetNextWindowSize(ImVec2(size.x, 24));
    if (ImGui::Begin("##message", nullptr, kFlags)) {
      ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.45f, 1.0f), "%s", ed_.message().c_str());
      name_item("message");
    }
    ImGui::End();
  }
}

void Patchbay::draw(const char* id) {
  if (synced_ != ed_.structure_revision()) rebuild();
  canvas_.draw(id);
  draw_chrome();
}

}
