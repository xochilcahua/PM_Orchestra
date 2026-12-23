// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/patchbay.h>

#include <patchbay/bypass.h>
#include <patchbay/commands.h>
#include <patchbay/history.h>
#include <patchbay/menus.h>
#include <patchbay/module_box.h>
#include <patchbay/param_controls.h>

#include <imgui.h>
#include <imgui_internal.h>
#include <pmo/gui/ui.h>

#include <pmo/param_map.h>

#include <tad/popups.h>
#include <tad/tokens.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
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
  if (hz) {
    float f = float(legacy_semitones_to_hz(v));
    changed = ImGui::SliderFloat("##v", &f, float(legacy_semitones_to_hz(p.min)), float(legacy_semitones_to_hz(p.max)), "",
                                 kFlags | ImGuiSliderFlags_Logarithmic);
    nv = legacy_hz_to_semitones(std::round(double(f) * 10.0) / 10.0);
  } else if (p.taper == pmo::Taper::Fine) {
    float sl = slot_from_param(p, float(v));
    changed = ImGui::SliderFloat("##v", &sl, 0.0f, 1.0f, "", kFlags);
    nv = double(param_from_slot(p, std::round(sl * 1000.0f) / 1000.0f));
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

namespace {

void fill_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c) {
  if (x1 > x0 && y1 > y0) dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), to_u32(c));
}

void fill_border(ImDrawList* dl, const Rect& r, Color c, float t) {
  fill_rect(dl, r.x0, r.y0, r.x1, r.y0 + t, c);
  fill_rect(dl, r.x0, r.y1 - t, r.x1, r.y1, c);
  fill_rect(dl, r.x0, r.y0 + t, r.x0 + t, r.y1 - t, c);
  fill_rect(dl, r.x1 - t, r.y0 + t, r.x1, r.y1 - t, c);
}

bool point_in(const Rect& r, float x, float y) { return x >= r.x0 && x < r.x1 && y >= r.y0 && y < r.y1; }

void translate_box(CanvasBox& box, float dx, float dy) {
  box.world.x0 += dx;
  box.world.x1 += dx;
  box.world.y0 += dy;
  box.world.y1 += dy;
  auto shift = [&](std::vector<CanvasPort>& ports) {
    for (CanvasPort& p : ports) {
      p.center.x += dx;
      p.center.y += dy;
      p.pin.x0 += dx;
      p.pin.x1 += dx;
      p.pin.y0 += dy;
      p.pin.y1 += dy;
    }
  };
  shift(box.inlets);
  shift(box.outlets);
  shift(box.parameters);
}

uint32_t add_starter_module(Patch& patch, const Registry& registry, const char* type, double x, double y,
                            ModuleDensity density) {
  const RegistryEntry* entry = registry.find(type);
  if (entry == nullptr || entry->info == nullptr) return 0;
  uint32_t id = 1;
  for (const PatchModule& m : patch.modules) id = std::max(id, m.id + 1);
  PatchModule m;
  m.id = id;
  m.type = type;
  m.density = density;
  m.pos = {x, y};
  for (const ParamInfo& p : entry->info->params) m.params[p.id] = double(p.def);
  patch.modules.push_back(std::move(m));
  return id;
}

void add_starter_cable(Patch& patch, uint32_t from, const char* outlet, uint32_t to, const char* inlet,
                       const char* param = nullptr) {
  PatchCable c;
  c.from.module = from;
  c.from.outlet = outlet != nullptr ? outlet : "";
  c.to.module = to;
  c.to.inlet = inlet != nullptr ? inlet : "";
  c.to.param = param != nullptr ? param : "";
  c.amount = 1.0;
  patch.cables.push_back(std::move(c));
}

Patch make_starter_patch(StarterPatch kind, const Registry& registry) {
  Patch p;
  if (kind == StarterPatch::Synthesizer) {
    p.name = "NEW SYNTHESIZER";
    const uint32_t ni = add_starter_module(p, registry, "note_in", 60.0, 80.0, ModuleDensity::Minimal);
    const uint32_t osc = add_starter_module(p, registry, "analog_osc", 280.0, 80.0, ModuleDensity::Compact);
    const uint32_t env = add_starter_module(p, registry, "envelope", 280.0, 360.0, ModuleDensity::Compact);
    const uint32_t vca = add_starter_module(p, registry, "vca", 620.0, 140.0, ModuleDensity::Compact);
    const uint32_t mix = add_starter_module(p, registry, "voice_mix", 860.0, 160.0, ModuleDensity::Minimal);
    const uint32_t out = add_starter_module(p, registry, "audio_out", 1080.0, 160.0, ModuleDensity::Minimal);
    add_starter_cable(p, ni, "pitch", osc, "pitch");
    add_starter_cable(p, ni, "gate", env, "gate");
    add_starter_cable(p, osc, "out", vca, "in");
    add_starter_cable(p, env, "out", vca, nullptr, "gain");
    add_starter_cable(p, vca, "out", mix, "left");
    add_starter_cable(p, mix, "left", out, "left");
    add_starter_cable(p, mix, "right", out, "right");
  } else if (kind == StarterPatch::AudioEffect) {
    p.name = "NEW AUDIO EFFECT";
    const uint32_t in = add_starter_module(p, registry, "audio_in", 60.0, 120.0, ModuleDensity::Minimal);
    const uint32_t eq = add_starter_module(p, registry, "eq", 280.0, 100.0, ModuleDensity::Compact);
    const uint32_t rev = add_starter_module(p, registry, "reverb", 620.0, 100.0, ModuleDensity::Compact);
    const uint32_t out = add_starter_module(p, registry, "audio_out", 960.0, 120.0, ModuleDensity::Minimal);
    add_starter_cable(p, in, "left", eq, "left");
    add_starter_cable(p, in, "right", eq, "right");
    add_starter_cable(p, eq, "left", rev, "left");
    add_starter_cable(p, eq, "right", rev, "right");
    add_starter_cable(p, rev, "left", out, "left");
    add_starter_cable(p, rev, "right", out, "right");
  } else {
    p.name = "NEW MIDI TOOL";
    const uint32_t ni = add_starter_module(p, registry, "note_in", 60.0, 80.0, ModuleDensity::Minimal);
    const uint32_t lfo = add_starter_module(p, registry, "lfo", 60.0, 300.0, ModuleDensity::Compact);
    const uint32_t osc = add_starter_module(p, registry, "analog_osc", 280.0, 80.0, ModuleDensity::Compact);
    const uint32_t env = add_starter_module(p, registry, "envelope", 280.0, 360.0, ModuleDensity::Compact);
    const uint32_t filt = add_starter_module(p, registry, "filter", 620.0, 100.0, ModuleDensity::Compact);
    const uint32_t vca = add_starter_module(p, registry, "vca", 940.0, 140.0, ModuleDensity::Compact);
    const uint32_t mix = add_starter_module(p, registry, "voice_mix", 1180.0, 160.0, ModuleDensity::Minimal);
    const uint32_t out = add_starter_module(p, registry, "audio_out", 1400.0, 160.0, ModuleDensity::Minimal);
    add_starter_cable(p, ni, "pitch", osc, "pitch");
    add_starter_cable(p, ni, "gate", env, "gate");
    add_starter_cable(p, ni, "velocity", env, "velocity");
    add_starter_cable(p, env, "out", vca, nullptr, "gain");
    add_starter_cable(p, osc, "out", filt, "in");
    add_starter_cable(p, lfo, "out", filt, nullptr, "cutoff");
    add_starter_cable(p, filt, "out", vca, "in");
    add_starter_cable(p, vca, "out", mix, "left");
    add_starter_cable(p, mix, "left", out, "left");
    add_starter_cable(p, mix, "right", out, "right");
  }
  return p;
}

float font_width(ImFont* font, float size, std::string_view text) {
  if (font == nullptr || text.empty()) return 0.0f;
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).x;
}

std::string upper_text(std::string_view text) {
  std::string out(text);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

}

struct PatchBay::Impl {
  enum class Drag { None, Pan, Marquee, MoveSelected, GrabArmed, Wire };

  struct WireDrag {
    bool active = false;
    CableEndpoint anchor;
    CanvasPoint anchor_world{};
    bool was_detached = false;
    int attached_index = -1;
    PatchCable attached;
    bool moved = false;
    std::vector<CanvasPoint> preview;
  };

  struct Moving {
    uint32_t id = 0;
    double orig_x = 0.0;
    double orig_y = 0.0;
    Rect orig_box{};
    float applied_x = 0.0f;
    float applied_y = 0.0f;
    double target_x = 0.0;
    double target_y = 0.0;
  };

  PatchEditor& ed;
  const Theme& theme;
  const FontSet& fonts;
  std::vector<CanvasBox> boxes;
  CanvasView view;
  Rect viewport{};
  uint64_t revision = 0;
  bool synced = false;
  std::set<uint32_t> selected;
  TooltipState tooltip;
  std::function<void(StarterPatch)> on_starter;
  std::function<void(std::string_view)> on_toast;
  std::function<void(uint32_t)> on_open_editor;
  std::function<void(int)> on_select_cable;
  std::function<void(CanvasPoint, CableDragAnchor)> on_add_module_and_connect;
  PatchHistory* history = nullptr;
  PatchCommands* commands = nullptr;
  std::unique_ptr<PatchMenuController> menus;
  std::function<void(std::vector<MenuItem>&, uint32_t)> module_extension;
  bool grab_recorded = false;
  bool input_blocked = false;
  std::map<uint32_t, std::string> errors;
  ParamControlStore controls;
  bool ui_consumed = false;
  Drag drag = Drag::None;
  int button = 0;
  CanvasPoint drag_start{};
  float pan_start_x = 0.0f;
  float pan_start_y = 0.0f;
  bool marquee_active = false;
  Rect marquee{};
  bool drag_moved = false;
  std::vector<Moving> moving;
  CableRouter cable_router;
  int selected_cable = -1;
  WireDrag wire;
  double last_cable_click_time = -1.0e9;
  float last_cable_click_x = 0.0f;
  float last_cable_click_y = 0.0f;
  int last_cable_click_index = -1;
  bool last_cable_click_valid = false;

  Impl(PatchEditor& e, const Theme& t, const FontSet& f) : ed(e), theme(t), fonts(f) {}

  CanvasBox* find_box_mut(uint32_t module) {
    for (CanvasBox& b : boxes)
      if (b.module == module) return &b;
    return nullptr;
  }

  const PatchModule* find_patch_module(uint32_t module) const {
    for (const PatchModule& m : ed.patch().modules)
      if (m.id == module) return &m;
    return nullptr;
  }

  void sync() {
    boxes = layout_canvas_boxes(ed.patch(), ed.registry());
    for (CanvasBox& b : boxes) {
      const auto eit = errors.find(b.module);
      if (eit == errors.end() || eit->second.empty()) continue;
      const PatchModule* m = find_patch_module(b.module);
      const ModuleInfo* info = ed.info_of(b.module);
      if (m == nullptr || info == nullptr) continue;
      const float shift = module_box_error_shift(*m, *info, b.density, eit->second, b.world.w());
      shift_module_box_for_error(b, shift);
    }
    revision = ed.layout_revision();
    synced = true;
    std::erase_if(selected, [&](uint32_t id) {
      return std::none_of(boxes.begin(), boxes.end(), [&](const CanvasBox& b) { return b.module == id; });
    });
    if (selected_cable >= int(ed.patch().cables.size())) selected_cable = -1;
  }

  void begin_moving(CanvasPoint screen) {
    moving.clear();
    drag_start = screen;
    drag_moved = false;
    for (const CanvasBox& b : boxes) {
      if (!selected.contains(b.module)) continue;
      const PatchModule* m = find_patch_module(b.module);
      if (m == nullptr) continue;
      Moving mv;
      mv.id = b.module;
      mv.orig_x = m->pos[0];
      mv.orig_y = m->pos[1];
      mv.orig_box = b.world;
      mv.target_x = mv.orig_x;
      mv.target_y = mv.orig_y;
      moving.push_back(mv);
    }
  }

  void apply_moving(CanvasPoint mouse) {
    const float denom = view.zoom * theme.scale();
    if (denom <= 0.0f) return;
    const float dxw = (mouse.x - drag_start.x) / denom;
    const float dyw = (mouse.y - drag_start.y) / denom;
    if (!drag_moved && (std::abs(dxw) > 3.0f || std::abs(dyw) > 3.0f)) drag_moved = true;
    if (!drag_moved) return;
    bool changed = false;
    for (Moving& mv : moving) {
      const double nx = std::round(mv.orig_x + double(dxw));
      const double ny = std::round(mv.orig_y + double(dyw));
      const float shift_x = float(nx - mv.orig_x);
      const float shift_y = float(ny - mv.orig_y);
      const float ddx = shift_x - mv.applied_x;
      const float ddy = shift_y - mv.applied_y;
      if (ddx != 0.0f || ddy != 0.0f) {
        if (CanvasBox* b = find_box_mut(mv.id)) {
          translate_box(*b, ddx, ddy);
          changed = true;
        }
      }
      mv.applied_x = shift_x;
      mv.applied_y = shift_y;
      mv.target_x = nx;
      mv.target_y = ny;
    }
    if (changed) cable_router.update(ed.patch(), boxes);
  }

  void cancel_moving() {
    grab_recorded = false;
    bool changed = false;
    for (Moving& mv : moving)
      if (mv.applied_x != 0.0f || mv.applied_y != 0.0f)
        if (CanvasBox* b = find_box_mut(mv.id)) {
          translate_box(*b, -mv.applied_x, -mv.applied_y);
          changed = true;
        }
    if (changed) cable_router.update(ed.patch(), boxes);
    moving.clear();
    drag = Drag::None;
    drag_moved = false;
  }

  void commit_moving() {
    bool changed = false;
    bool will_change = false;
    for (const Moving& mv : moving)
      if (mv.target_x != mv.orig_x || mv.target_y != mv.orig_y) will_change = true;
    if (will_change && history != nullptr && !grab_recorded) history->record("MOVE MODULE(S)");
    grab_recorded = false;
    for (const Moving& mv : moving) {
      if (mv.target_x != mv.orig_x || mv.target_y != mv.orig_y) {
        ed.move_module(mv.id, mv.target_x, mv.target_y);
        changed = true;
      }
    }
    moving.clear();
    drag = Drag::None;
    drag_moved = false;
    if (changed) synced = false;
  }

  void load_starter(StarterPatch kind) {
    if (on_starter) {
      on_starter(kind);
      return;
    }
    ed.replace_patch(make_starter_patch(kind, ed.registry()));
    selected.clear();
    selected_cable = -1;
    wire = WireDrag{};
    tooltip.visible = false;
    drag = Drag::None;
    moving.clear();
    sync();
    if (viewport.w() > 0.0f && viewport.h() > 0.0f) view = fit_canvas_view(boxes, viewport, theme.scale());
    if (on_toast) on_toast("LOADED PATCH");
  }

  void select_clicked(uint32_t module, bool shift) {
    clear_cable_selection();
    if (shift) {
      if (selected.contains(module))
        selected.erase(module);
      else
        selected.insert(module);
      return;
    }
    if (!selected.contains(module)) {
      selected.clear();
      selected.insert(module);
    }
  }

  void clear_cable_selection() {
    if (selected_cable == -1) return;
    selected_cable = -1;
    if (on_select_cable) on_select_cable(-1);
  }

  void select_cable(int index) {
    if (index < -1 || (index >= 0 && size_t(index) >= ed.patch().cables.size())) index = -1;
    if (selected_cable == index) return;
    selected_cable = index;
    if (index >= 0) selected.clear();
    if (on_select_cable) on_select_cable(selected_cable);
  }

  int attached_cable_count(const CableEndpoint& endpoint) const {
    int count = 0;
    for (const PatchCable& c : ed.patch().cables) {
      if (c.to.module != endpoint.module) continue;
      if (endpoint.kind == PortKind::Inlet && c.to.param.empty() && c.to.inlet == endpoint.port) ++count;
      if (endpoint.kind == PortKind::Parameter && c.to.param == endpoint.port) ++count;
    }
    return count;
  }

  int single_attached_cable(const CableEndpoint& endpoint) const {
    int found = -1;
    for (size_t i = 0; i < ed.patch().cables.size(); ++i) {
      const PatchCable& c = ed.patch().cables[i];
      if (c.to.module != endpoint.module) continue;
      const bool matches = endpoint.kind == PortKind::Inlet
                               ? (c.to.param.empty() && c.to.inlet == endpoint.port)
                               : (endpoint.kind == PortKind::Parameter && c.to.param == endpoint.port);
      if (!matches) continue;
      if (found >= 0) return -1;
      found = int(i);
    }
    return found;
  }

  void update_wire_preview(CanvasPoint mouse) {
    if (!wire.active) return;
    const CanvasPoint world_mouse = canvas_to_world(view, viewport, theme.scale(), mouse);
    const CanvasPoint outlet = wire.anchor.kind == PortKind::Outlet ? wire.anchor_world : world_mouse;
    const CanvasPoint target = wire.anchor.kind == PortKind::Outlet ? world_mouse : wire.anchor_world;
    wire.preview = route_preview_points(outlet, target);
    if (!wire.preview.empty() && viewport.w() > 0.0f && viewport.h() > 0.0f) {
      const CanvasPoint first = canvas_to_screen(view, viewport, theme.scale(), wire.preview.front());
      Rect bounds{first.x, first.y, first.x, first.y};
      for (const CanvasPoint& p : wire.preview) {
        const CanvasPoint s = canvas_to_screen(view, viewport, theme.scale(), p);
        bounds.x0 = std::min(bounds.x0, s.x);
        bounds.y0 = std::min(bounds.y0, s.y);
        bounds.x1 = std::max(bounds.x1, s.x);
        bounds.y1 = std::max(bounds.y1, s.y);
      }
      name_rect("patchbay/cable_preview", bounds);
    }
  }

  void begin_wire(const CanvasHit& hit, CanvasPoint mouse) {
    wire = WireDrag{};
    const CableEndpoint hit_endpoint{hit.module, hit.port_kind, hit.port};
    if (hit.port_kind != PortKind::Outlet && attached_cable_count(hit_endpoint) == 1) {
      const int index = single_attached_cable(hit_endpoint);
      if (index >= 0) {
        const PatchCable& c = ed.patch().cables[size_t(index)];
        const CableEndpoint source{c.from.module, PortKind::Outlet, c.from.outlet};
        bool found = false;
        const CanvasPoint source_world = port_world_center(boxes, source, &found);
        if (found) {
          wire.anchor = source;
          wire.anchor_world = source_world;
          wire.was_detached = true;
          wire.attached_index = index;
          wire.attached = c;
        }
      }
    }
    if (!wire.was_detached) {
      bool found = false;
      const CanvasPoint world = port_world_center(boxes, hit_endpoint, &found);
      if (!found) return;
      wire.anchor = hit_endpoint;
      wire.anchor_world = world;
    }
    wire.active = true;
    drag = Drag::Wire;
    button = 0;
    drag_start = mouse;
    update_wire_preview(mouse);
  }

  bool same_ends(const PatchCable& a, const PatchCable& b) const {
    return a.from.module == b.from.module && a.from.outlet == b.from.outlet && a.to.module == b.to.module &&
           a.to.inlet == b.to.inlet && a.to.param == b.to.param;
  }

  bool find_attached_cable() {
    const std::vector<PatchCable>& cables = ed.patch().cables;
    if (wire.attached_index >= 0 && size_t(wire.attached_index) < cables.size() &&
        same_ends(cables[size_t(wire.attached_index)], wire.attached))
      return true;
    const auto at = std::ranges::find_if(cables, [&](const PatchCable& c) { return same_ends(c, wire.attached); });
    if (at == cables.end()) return false;
    wire.attached_index = int(at - cables.begin());
    return true;
  }

  bool cancel_lost_wire() {
    if (!wire.was_detached || find_attached_cable()) return false;
    wire = WireDrag{};
    drag = Drag::None;
    drag_moved = false;
    return true;
  }

  void finish_wire(CanvasPoint mouse) {
    if (!wire.active) {
      drag = Drag::None;
      return;
    }
    const CableEndpoint anchor = wire.anchor;
    const bool was_detached = wire.was_detached;
    const int attached_index = wire.attached_index;
    const double attached_amount =
        was_detached ? ed.patch().cables[size_t(attached_index)].amount : 1.0;
    const bool moved = wire.moved;
    wire.active = false;
    wire.preview.clear();
    wire.was_detached = false;
    wire.attached_index = -1;
    wire.attached = {};
    wire.moved = false;
    drag = Drag::None;
    drag_moved = false;
    if (was_detached && !moved) return;
    const CanvasHit hit = hit_test_canvas(boxes, view, viewport, theme.scale(), mouse, kCanvasPortRadius);
    if (hit.kind == HitKind::Port) {
      if (!moved && !was_detached && hit.module == anchor.module && hit.port_kind == anchor.kind &&
          hit.port == anchor.port)
        return;
      const CableEndpoint target{hit.module, hit.port_kind, hit.port};
      const CableConnection connection = resolve_cable_connection(ed, anchor, target);
      if (!connection.ok) {
        ed.set_message(connection.reason);
        if (on_toast) on_toast(upper_text(connection.reason));
        return;
      }
      if (was_detached) {
        if (history != nullptr) history->record("RE-PATCH CABLE");
        ed.remove_cable(size_t(attached_index));
      } else if (history != nullptr) {
        history->record("CONNECT CABLE");
      }
      int existing = 0;
      for (const PatchCable& c : ed.patch().cables) {
        if (c.to.module != connection.to_module) continue;
        if (!connection.to_param.empty()) {
          if (c.to.param == connection.to_param) ++existing;
        } else if (c.to.param.empty() && c.to.inlet == connection.to_inlet) {
          ++existing;
        }
      }
      if (!ed.add_cable(connection.from_module, connection.from_outlet, connection.to_module, connection.to_inlet,
                        connection.to_param)) {
        if (on_toast) on_toast(upper_text(ed.message()));
        return;
      }
      const size_t new_index = ed.patch().cables.size() - 1;
      if (was_detached) ed.set_cable_amount(new_index, attached_amount);
      const std::vector<bool> flags = cable_feedback_flags(ed.patch());
      const bool feedback = new_index < flags.size() && flags[new_index];
      synced = false;
      selected.clear();
      selected_cable = int(new_index);
      if (on_select_cable) on_select_cable(selected_cable);
      if (on_toast) {
        if (feedback)
          on_toast("CONNECTED FEEDBACK LOOP");
        else if (existing > 0)
          on_toast("SUMMED +" + std::to_string(existing + 1) + " CABLES ON PORT");
        else
          on_toast("CONNECTED CABLE");
      }
      return;
    }
    if (was_detached) {
      if (history != nullptr) history->record("RE-PATCH CABLE");
      ed.remove_cable(size_t(attached_index));
      synced = false;
      selected_cable = -1;
      if (on_select_cable) on_select_cable(-1);
      if (on_toast) on_toast("DISCONNECTED CABLE");
    } else if (moved) {
      CableDragAnchor anchor_out;
      anchor_out.kind = anchor.kind;
      anchor_out.module = anchor.module;
      anchor_out.port = anchor.port;
      if (on_add_module_and_connect) {
        on_add_module_and_connect(mouse, anchor_out);
      } else if (menus && history != nullptr && commands != nullptr) {
        menus->open_add(mouse.x, mouse.y, true, anchor_out);
      }
    }
  }

  void handle_cable_click(int cable, CanvasPoint mouse) {
    const double now = ImGui::GetTime();
    const ImGuiIO& io = ImGui::GetIO();
    const bool near = last_cable_click_valid && (now - last_cable_click_time) <= io.MouseDoubleClickTime &&
                      std::pow(mouse.x - last_cable_click_x, 2.0f) + std::pow(mouse.y - last_cable_click_y, 2.0f) <=
                          io.MouseDoubleClickMaxDist * io.MouseDoubleClickMaxDist;
    last_cable_click_valid = false;
    if (near && last_cable_click_index == cable) {
      if (history != nullptr) history->record("DISCONNECT CABLE");
      if (ed.remove_cable(size_t(cable))) {
        synced = false;
        if (selected_cable != -1) {
          selected_cable = -1;
          if (on_select_cable) on_select_cable(-1);
        }
        if (on_toast) on_toast("DISCONNECTED CABLE");
      }
      return;
    }
    select_cable(cable);
    last_cable_click_valid = true;
    last_cable_click_time = now;
    last_cable_click_x = mouse.x;
    last_cable_click_y = mouse.y;
    last_cable_click_index = cable;
  }
};

PatchBay::PatchBay(PatchEditor& editor, const Theme& theme, const FontSet& fonts)
    : impl_(std::make_unique<Impl>(editor, theme, fonts)) {
  impl_->menus = std::make_unique<PatchMenuController>(editor, *this);
  impl_->menus->set_on_status([this](std::string_view text) {
    if (impl_->on_toast) impl_->on_toast(text);
  });
  impl_->menus->set_on_open_editor([this](uint32_t id) {
    if (impl_->on_open_editor) impl_->on_open_editor(id);
  });
}

PatchBay::~PatchBay() = default;

void PatchBay::set_on_load_starter(std::function<void(StarterPatch)> f) { impl_->on_starter = std::move(f); }
void PatchBay::set_on_toast(std::function<void(std::string_view)> f) { impl_->on_toast = std::move(f); }
void PatchBay::set_on_open_editor(std::function<void(uint32_t)> f) { impl_->on_open_editor = std::move(f); }
void PatchBay::set_on_select_cable(std::function<void(int)> f) { impl_->on_select_cable = std::move(f); }

void PatchBay::set_input_blocked(bool blocked) {
  Impl& m = *impl_;
  m.input_blocked = blocked;
  if (!blocked) return;
  if (m.drag == Impl::Drag::Wire) {
    m.wire = Impl::WireDrag{};
    m.drag = Impl::Drag::None;
    m.drag_moved = false;
  } else if (m.drag == Impl::Drag::MoveSelected || m.drag == Impl::Drag::GrabArmed) {
    m.cancel_moving();
  } else if (m.drag == Impl::Drag::Marquee || m.drag == Impl::Drag::Pan) {
    m.marquee_active = false;
    m.drag = Impl::Drag::None;
  }
}
void PatchBay::set_on_add_module_and_connect(std::function<void(CanvasPoint, CableDragAnchor)> f) {
  impl_->on_add_module_and_connect = std::move(f);
}

void PatchBay::set_history(PatchHistory* history) {
  impl_->history = history;
  if (impl_->menus) impl_->menus->set_history(history);
}

void PatchBay::set_commands(PatchCommands* commands) {
  impl_->commands = commands;
  if (impl_->menus) impl_->menus->set_commands(commands);
}

void PatchBay::set_module_menu_extension(std::function<void(std::vector<MenuItem>&, uint32_t)> handler) {
  impl_->module_extension = std::move(handler);
  if (impl_->menus) {
    impl_->menus->set_module_extension([this](std::vector<MenuItem>& items, uint32_t id) {
      if (impl_->module_extension) impl_->module_extension(items, id);
    });
  }
}

const ModuleInfo* PatchBay::module_info(uint32_t module) const { return impl_->ed.info_of(module); }

void PatchBay::open_add_module_modal(CanvasPoint screen, bool connect, CableDragAnchor anchor) {
  if (impl_->menus) impl_->menus->open_add(screen.x, screen.y, connect, anchor);
}

bool PatchBay::add_module_modal_open() const { return impl_->menus && impl_->menus->add_modal_open(); }

void PatchBay::close_add_module_modal() {
  if (impl_->menus) impl_->menus->close_add();
}

bool PatchBay::context_menu_open() const { return impl_->menus && impl_->menus->context_open(); }
bool PatchBay::popup_open() const { return impl_->controls.any_open(); }

void PatchBay::close_context_menu() {
  if (impl_->menus) impl_->menus->close_context();
}

const std::vector<MenuItem>& PatchBay::context_menu_items() const {
  static const std::vector<MenuItem> empty;
  return impl_->menus ? impl_->menus->items() : empty;
}

void PatchBay::set_module_error(uint32_t module, std::string error) {
  impl_->errors[module] = std::move(error);
  impl_->synced = false;
}

void PatchBay::clear_module_error(uint32_t module) {
  impl_->errors.erase(module);
  impl_->synced = false;
}

std::string_view PatchBay::module_error(uint32_t module) const {
  const auto it = impl_->errors.find(module);
  return it == impl_->errors.end() ? std::string_view() : std::string_view(it->second);
}

CanvasView PatchBay::view() const { return impl_->view; }
void PatchBay::set_view(CanvasView view) { impl_->view = clamp_canvas_view(view); }
ZoomLevel PatchBay::zoom_level() const { return ::pmo::ui::zoom_level(impl_->view.zoom); }
const Rect& PatchBay::viewport() const { return impl_->viewport; }
const std::vector<CanvasBox>& PatchBay::boxes() const { return impl_->boxes; }

const CanvasBox* PatchBay::find_box(uint32_t module) const {
  for (const CanvasBox& b : impl_->boxes)
    if (b.module == module) return &b;
  return nullptr;
}

Rect PatchBay::box_rect_screen(uint32_t module) const {
  const CanvasBox* b = find_box(module);
  if (b == nullptr) return {};
  return canvas_rect_to_screen(b->world, impl_->view, impl_->viewport, impl_->theme.scale());
}

Rect PatchBay::port_rect_screen(uint32_t module, PortKind kind, std::string_view port) const {
  const CanvasBox* b = find_box(module);
  if (b == nullptr) return {};
  const std::vector<CanvasPort>* list = kind == PortKind::Inlet    ? &b->inlets
                                        : kind == PortKind::Outlet ? &b->outlets
                                                                   : &b->parameters;
  for (const CanvasPort& p : *list)
    if (p.id == port)
      return canvas_rect_to_screen(p.pin, impl_->view, impl_->viewport, impl_->theme.scale());
  return {};
}

CanvasPoint PatchBay::port_center_screen(uint32_t module, PortKind kind, std::string_view port) const {
  const CanvasBox* b = find_box(module);
  if (b == nullptr) return {};
  const std::vector<CanvasPort>* list = kind == PortKind::Inlet    ? &b->inlets
                                        : kind == PortKind::Outlet ? &b->outlets
                                                                   : &b->parameters;
  for (const CanvasPort& p : *list)
    if (p.id == port) return canvas_to_screen(impl_->view, impl_->viewport, impl_->theme.scale(), p.center);
  return {};
}

CanvasHit PatchBay::hit_test(CanvasPoint screen) const {
  return hit_test_canvas(impl_->boxes, impl_->view, impl_->viewport, impl_->theme.scale(), screen);
}

CanvasPoint PatchBay::client_to_world(CanvasPoint screen) const {
  return canvas_to_world(impl_->view, impl_->viewport, impl_->theme.scale(), screen);
}

CanvasPoint PatchBay::world_to_client(CanvasPoint world) const {
  return canvas_to_screen(impl_->view, impl_->viewport, impl_->theme.scale(), world);
}

void PatchBay::fit_view() {
  if (impl_->viewport.w() <= 0.0f || impl_->viewport.h() <= 0.0f) return;
  impl_->view = fit_canvas_view(impl_->boxes, impl_->viewport, impl_->theme.scale());
}

void PatchBay::reset_view() { impl_->view = {0.0f, 0.0f, 1.0f}; }

void PatchBay::select_all() {
  impl_->selected.clear();
  for (const CanvasBox& b : impl_->boxes) impl_->selected.insert(b.module);
}

void PatchBay::clear_selection() { impl_->selected.clear(); }

const std::set<uint32_t>& PatchBay::selected_modules() const { return impl_->selected; }

void PatchBay::set_selected_modules(std::set<uint32_t> selected) { impl_->selected = std::move(selected); }

void PatchBay::start_grab_selected(CanvasPoint screen) {
  if (impl_->selected.empty()) return;
  impl_->begin_moving(screen);
  impl_->grab_recorded = impl_->history != nullptr;
  impl_->drag = Impl::Drag::GrabArmed;
}

void PatchBay::load_starter(StarterPatch kind) { impl_->load_starter(kind); }

int PatchBay::selected_cable() const { return impl_->selected_cable; }

void PatchBay::set_selected_cable(int index) {
  if (index < -1 || (index >= 0 && size_t(index) >= impl_->ed.patch().cables.size())) index = -1;
  impl_->selected_cable = index;
  if (index >= 0) impl_->selected.clear();
}

const CableRouteResult& PatchBay::cable_routes() const { return impl_->cable_router.result(); }

int PatchBay::hit_test_cable(CanvasPoint screen) const {
  const CanvasPoint world = canvas_to_world(impl_->view, impl_->viewport, impl_->theme.scale(), screen);
  return hit_test_cables(impl_->cable_router.result(), world);
}

std::vector<CanvasPoint> PatchBay::cable_points_screen(size_t index) const {
  std::vector<CanvasPoint> out;
  const auto& routes = impl_->cable_router.result().routes;
  if (index >= routes.size()) return out;
  out.reserve(routes[index].points.size());
  for (const CanvasPoint& p : routes[index].points)
    out.push_back(canvas_to_screen(impl_->view, impl_->viewport, impl_->theme.scale(), p));
  return out;
}

bool PatchBay::cable_drag_active() const { return impl_->drag == Impl::Drag::Wire && impl_->wire.active; }

bool PatchBay::drag_active() const { return impl_->drag != Impl::Drag::None; }

std::vector<CanvasPoint> PatchBay::cable_preview_points() const {
  if (impl_->drag != Impl::Drag::Wire || !impl_->wire.active) return {};
  return impl_->wire.preview;
}

void PatchBay::draw(const char* id, const Rect& viewport) {
  (void)id;
  Impl& m = *impl_;
  m.viewport = viewport;
  if (!m.synced || m.revision != m.ed.layout_revision()) m.sync();
  if (m.selected_cable >= int(m.ed.patch().cables.size())) m.selected_cable = -1;
  m.cable_router.update(m.ed.patch(), m.boxes);
  const CableHighlight highlight = m.selected_cable >= 0 ? selected_cable_highlight(m.ed.patch(), m.selected_cable)
                                                         : trace_cable_highlight(m.ed.patch(), m.selected);
  const Theme& theme = m.theme;
  const FontSet& fonts = m.fonts;
  const float s = theme.scale();
  const ColorTokens& col = theme.colors().color;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  pmo::gui::name_rect("patchbay/canvas", viewport);
  pmo::gui::name_rect("patchbay/grid", viewport);
  draw_canvas_grid(theme, viewport, m.view, s);
  draw_cable_layer(m.cable_router.result(), theme, fonts, viewport, m.view, s, m.selected_cable, highlight.cables,
                   m.selected, m.drag == Impl::Drag::Wire && m.wire.active, m.wire.preview,
                   bypassed_cables(m.ed.patch()));

  const ZoomLevel level = ::pmo::ui::zoom_level(m.view.zoom);
  bool clicked_starter = false;
  bool has_card = false;
  Rect card_rect{};
  if (m.boxes.empty()) {
    has_card = true;
    const char* title_text = "EMPTY PATCH BAY";
    const float border = kTokens.stroke.border * s;
    const float pad_x = 20.0f * s;
    const float pad_y = 18.0f * s;
    const float card_w = std::min(460.0f * s, std::max(0.0f, 0.92f * (viewport.w() - 48.0f * s)));
    const float content_w = std::max(0.0f, card_w - 2.0f * border - 2.0f * pad_x);
    const float title_font = theme.font_size(FontSize::Nav);
    const float title_line = title_font * 1.35f;
    const float body_font = theme.font_size(FontSize::Body);
    const float body_line = body_font * 1.35f;
    const float button_h = 23.5f * s;
    const float gap = kTokens.space.m * s;
    struct Word {
      std::string text;
      bool bold = false;
      float width = 0.0f;
    };
    struct Line {
      std::vector<Word> words;
      float width = 0.0f;
    };
    const std::string desc = canvas_empty_description();
    const float space_w = font_width(fonts.ui, body_font, " ");
    std::vector<Line> lines;
    Line current;
    size_t pos = 0;
    while (pos < desc.size()) {
      while (pos < desc.size() && desc[pos] == ' ') ++pos;
      if (pos >= desc.size()) break;
      size_t end = pos;
      while (end < desc.size() && desc[end] != ' ') ++end;
      Word w;
      w.text = desc.substr(pos, end - pos);
      w.bold = w.text == "TAB";
      w.width = font_width(w.bold ? fonts.ui_bold : fonts.ui, body_font, w.text);
      const float candidate = current.width + (current.words.empty() ? 0.0f : space_w) + w.width;
      if (!current.words.empty() && candidate > content_w) {
        lines.push_back(current);
        current = Line{};
      }
      if (!current.words.empty()) current.width += space_w;
      current.width += w.width;
      current.words.push_back(std::move(w));
      pos = end;
    }
    if (!current.words.empty()) lines.push_back(std::move(current));
    const float desc_h = float(lines.size()) * body_line;
    const float card_h = 2.0f * border + 2.0f * pad_y + title_line + gap + desc_h + gap + button_h;
    card_rect = {viewport.x0 + (viewport.w() - card_w) * 0.5f, viewport.y0 + (viewport.h() - card_h) * 0.5f,
                 viewport.x0 + (viewport.w() + card_w) * 0.5f, viewport.y0 + (viewport.h() + card_h) * 0.5f};
    const float content_x0 = card_rect.x0 + border + pad_x;
    const float content_x1 = content_x0 + content_w;
    Rect title_rect{content_x0, card_rect.y0 + border + pad_y, content_x1,
                    card_rect.y0 + border + pad_y + title_line};
    Rect desc_rect{content_x0, title_rect.y1 + gap, content_x1, title_rect.y1 + gap + desc_h};
    Rect starters_rect{content_x0, desc_rect.y1 + gap, content_x1, desc_rect.y1 + gap + button_h};
    pmo::gui::name_rect("patchbay/empty/card", card_rect);
    pmo::gui::name_rect("patchbay/empty/title", title_rect);
    pmo::gui::name_rect("patchbay/empty/desc", desc_rect);
    pmo::gui::name_rect("patchbay/empty/starters", starters_rect);
    const float shadow_dx = kTokens.shadow.popover_flat.dx * s;
    const float shadow_dy = kTokens.shadow.popover_flat.dy * s;
    fill_rect(dl, card_rect.x0 + shadow_dx, card_rect.y0 + shadow_dy, card_rect.x1 + shadow_dx,
              card_rect.y1 + shadow_dy, col.shadow_offset);
    fill_rect(dl, card_rect.x0, card_rect.y0, card_rect.x1, card_rect.y1, col.panel);
    fill_border(dl, card_rect, col.border, border);
    if (fonts.ui_bold != nullptr) {
      const ImVec2 ts = fonts.ui_bold->CalcTextSizeA(title_font, FLT_MAX, 0.0f, title_text);
      const float ty = title_rect.y0 + (title_rect.h() - ts.y) * 0.5f;
      dl->AddText(fonts.ui_bold, title_font, ImVec2(title_rect.x0, ty), to_u32(col.ink), title_text);
    }
    float line_y = desc_rect.y0;
    for (const Line& line : lines) {
      float x = desc_rect.x0;
      for (const Word& w : line.words) {
        ImFont* font = w.bold ? fonts.ui_bold : fonts.ui;
        if (font != nullptr) {
          const ImVec2 ts = font->CalcTextSizeA(body_font, FLT_MAX, 0.0f, w.text.c_str());
          const float ty = line_y + (body_line - ts.y) * 0.5f;
          dl->AddText(font, body_font, ImVec2(x, ty), to_u32(col.ink_muted), w.text.c_str());
        }
        x += w.width + space_w;
      }
      line_y += body_line;
    }
    const float btn_gap = 8.0f * s;
    const float btn_w = (content_w - 2.0f * btn_gap) / 3.0f;
    const Rect b0{content_x0, starters_rect.y0, content_x0 + btn_w, starters_rect.y1};
    const Rect b1{b0.x1 + btn_gap, starters_rect.y0, b0.x1 + btn_gap + btn_w, starters_rect.y1};
    const Rect b2{b1.x1 + btn_gap, starters_rect.y0, content_x1, starters_rect.y1};
    ImGui::PushItemFlag(ImGuiItemFlags_NoNavDefaultFocus, true);
    if (!m.input_blocked &&
        draw_button("patchbay/starter/synth", b0, "SYNTHESIZER", ButtonVariant::Primary, theme, fonts,
                    IconCategory::Ui, "keyboard", true)) {
      m.load_starter(StarterPatch::Synthesizer);
      clicked_starter = true;
    }
    if (!m.input_blocked &&
        draw_button("patchbay/starter/effect", b1, "AUDIO EFFECT", ButtonVariant::Secondary, theme, fonts,
                    IconCategory::Ui, "audio", true)) {
      m.load_starter(StarterPatch::AudioEffect);
      clicked_starter = true;
    }
    if (!m.input_blocked &&
        draw_button("patchbay/starter/midi", b2, "MIDI TOOL", ButtonVariant::Secondary, theme, fonts,
                    IconCategory::Ui, "midi", true)) {
      m.load_starter(StarterPatch::MidiTool);
      clicked_starter = true;
    }
    ImGui::PopItemFlag();
  } else {
    bool consumed = false;
    auto module_label = [&](uint32_t module) {
      const PatchModule* mm = m.ed.find_module(module);
      if (mm != nullptr && mm->label && !mm->label->empty()) return *mm->label;
      const ModuleInfo* inf = m.ed.info_of(module);
      if (inf != nullptr && inf->label != nullptr) return std::string(inf->label);
      return mm != nullptr ? mm->type : std::to_string(module);
    };
    ModuleBoxActions actions;
    actions.on_density = [&](uint32_t module, ModuleDensity density) {
      if (m.history != nullptr) m.history->record("TOGGLE VIEW " + upper_text(module_label(module)));
      m.ed.set_density(module, density);
    };
    actions.on_param_before = [&](uint32_t module, std::string_view param) {
      if (m.history == nullptr) return;
      const ParamInfo* info = m.ed.param_info(module, param);
      const std::string name =
          info != nullptr && info->label != nullptr ? std::string(info->label) : std::string(param);
      m.history->record("EDIT " + upper_text(name));
    };
    actions.on_param = [&](uint32_t module, std::string_view param, double value) {
      m.ed.set_param(module, param, value);
    };
    actions.on_open_editor = [&](uint32_t module) {
      if (m.on_open_editor) m.on_open_editor(module);
    };
    const bool frame_popup_open = m.controls.any_open();
    for (const CanvasBox& b : m.boxes) {
      const PatchModule* mod = m.find_patch_module(b.module);
      const ModuleInfo* info = m.ed.info_of(b.module);
      if (mod == nullptr || info == nullptr) continue;
      const auto eit = m.errors.find(b.module);
      const std::string error = eit == m.errors.end() ? std::string() : eit->second;
      bool box_consumed = false;
      draw_module_box(theme, fonts, viewport, m.view, s, b, *mod, *info, m.ed.patch(), m.selected.contains(b.module),
                      error, level, m.controls, actions, &box_consumed,
                      m.input_blocked || (m.menus && (m.menus->add_modal_open() || m.menus->context_open())),
                      frame_popup_open);
      consumed = consumed || box_consumed;
    }
    m.ui_consumed = consumed;
    for (const CanvasBox& b : m.boxes)
      if (m.selected.contains(b.module))
        draw_selection_brackets(theme, canvas_rect_to_screen(b.world, m.view, viewport, s), m.view.zoom * s);
    draw_highlighted_ports(theme, m.boxes, viewport, m.view, s, highlight.ports);
  }

  if (m.boxes.empty()) m.ui_consumed = false;

  if (m.drag == Impl::Drag::Marquee && m.marquee_active) {
    draw_canvas_marquee(theme, m.marquee);
    pmo::gui::name_rect("patchbay/marquee", m.marquee);
  }

  const float pill_border = kTokens.stroke.border * s;
  const float pill_pad_x = 8.0f * s;
  const float pill_pad_y = 3.0f * s;
  const float pill_gap = 8.0f * s;
  const float pill_font = theme.font_size(FontSize::Micro);
  const float pill_line = pill_font * 1.35f;
  char zoom_label[32];
  std::snprintf(zoom_label, sizeof zoom_label, "%d%%", int(std::lround(m.view.zoom * 100.0f)));
  const float zoom_w = font_width(fonts.mono, pill_font, zoom_label);
  const float reset_w = font_width(fonts.mono_bold, pill_font, "1:1");
  const float pill_w = 2.0f * pill_border + 2.0f * pill_pad_x + zoom_w + pill_gap + reset_w;
  const float pill_h = 2.0f * pill_border + 2.0f * pill_pad_y + pill_line;
  const Rect pill{viewport.x0 + 14.0f * s, viewport.y1 - 12.0f * s - pill_h, viewport.x0 + 14.0f * s + pill_w,
                  viewport.y1 - 12.0f * s};
  const Rect zoom_text_rect{pill.x0 + pill_border + pill_pad_x, pill.y0 + pill_border + pill_pad_y,
                            pill.x0 + pill_border + pill_pad_x + zoom_w,
                            pill.y0 + pill_border + pill_pad_y + pill_line};
  const Rect reset_rect{zoom_text_rect.x1 + pill_gap, zoom_text_rect.y0, zoom_text_rect.x1 + pill_gap + reset_w,
                        zoom_text_rect.y1};
  pmo::gui::name_rect("patchbay/zoom_pill", pill);
  pmo::gui::name_rect("patchbay/zoom_text", zoom_text_rect);
  pmo::gui::name_rect("patchbay/zoom_reset", reset_rect);
  fill_rect(dl, pill.x0 + kTokens.shadow.element_flat.dx * s, pill.y0 + kTokens.shadow.element_flat.dy * s,
            pill.x1 + kTokens.shadow.element_flat.dx * s, pill.y1 + kTokens.shadow.element_flat.dy * s,
            col.shadow_offset);
  fill_rect(dl, pill.x0, pill.y0, pill.x1, pill.y1, col.panel);
  fill_border(dl, pill, col.border, pill_border);
  if (fonts.mono != nullptr)
    dl->AddText(fonts.mono, pill_font, ImVec2(zoom_text_rect.x0, zoom_text_rect.y0), to_u32(col.ink_muted),
                zoom_label);
  ImGui::PushID("patchbay_zoom_reset");
  ImGui::PushItemFlag(ImGuiItemFlags_NoNavDefaultFocus, true);
  ImGui::SetCursorScreenPos(ImVec2(reset_rect.x0, reset_rect.y0));
  const bool reset_pressed =
      ImGui::InvisibleButton("##reset", ImVec2(reset_rect.w(), reset_rect.h()), ImGuiButtonFlags_EnableNav);
  ImGui::PopItemFlag();
  const bool reset_hovered = ImGui::IsItemHovered();
  const bool reset_focused = ImGui::IsItemFocused();
  ImGui::PopID();
  if (fonts.mono_bold != nullptr)
    dl->AddText(fonts.mono_bold, pill_font, ImVec2(reset_rect.x0, reset_rect.y0),
                to_u32(reset_hovered ? col.accent : col.ink), "1:1");
  if (reset_focused) {
    const float o = 1.0f * s;
    const float t = 2.0f * s;
    fill_border(dl, {reset_rect.x0 - o - t, reset_rect.y0 - o - t, reset_rect.x1 + o + t, reset_rect.y1 + o + t},
                col.accent, t);
  }
  if (!m.input_blocked && reset_pressed) m.view = {0.0f, 0.0f, 1.0f};

  draw_tooltip("patchbay/zoom_tooltip", m.tooltip, pill, canvas_zoom_tooltip(), theme, fonts, viewport);

  const bool modal_block = m.menus && m.menus->add_modal_open();
  const bool menu_block = m.menus && m.menus->context_open();
  if (!clicked_starter && !modal_block && !menu_block && !m.input_blocked) {
    ImGuiIO& io = ImGui::GetIO();
    const CanvasPoint mouse{io.MousePos.x, io.MousePos.y};
    const bool hovered = ImGui::IsWindowHovered();
    const bool in_view = point_in(viewport, mouse.x, mouse.y);
    const bool ui_block = point_in(pill, mouse.x, mouse.y) || (has_card && point_in(card_rect, mouse.x, mouse.y));
    const bool click_block = ui_block || m.ui_consumed;
    if (m.drag == Impl::Drag::None) {
      if (hovered && !io.WantTextInput && !m.ui_consumed &&
          ImGui::IsKeyPressed(ImGuiKey_Home, ImGuiInputFlags_None, ImGuiKeyOwner_NoOwner)) {
        fit_view();
      }
      if (hovered && in_view && !ui_block && !io.WantTextInput &&
          (io.MouseWheel != 0.0f || io.MouseWheelH != 0.0f)) {
        if (io.KeyCtrl || io.KeySuper) {
          const float mx = mouse.x - viewport.x0;
          const float my = mouse.y - viewport.y0;
          const float wx = (mx - m.view.pan_x) / (m.view.zoom * s);
          const float wy = (my - m.view.pan_y) / (m.view.zoom * s);
          const float delta = std::clamp(io.MouseWheel, -40.0f, 40.0f);
          const float factor = std::exp(delta * (io.KeyCtrl ? 0.0075f : 0.0035f));
          const float nz = std::clamp(m.view.zoom * factor, kCanvasZoomMin, kCanvasZoomMax);
          m.view.pan_x = mx - wx * nz * s;
          m.view.pan_y = my - wy * nz * s;
          m.view.zoom = nz;
        } else {
          m.view.pan_x += io.MouseWheelH;
          m.view.pan_y += io.MouseWheel;
        }
      }
      if (hovered && in_view && !ui_block) {
        if (ImGui::IsMouseClicked(1) && !io.WantTextInput && m.menus) {
          const CanvasHit hit = hit_test_canvas(m.boxes, m.view, viewport, s, mouse, kCanvasPortRadius);
          if (hit.kind == HitKind::Port) {
            m.menus->open_port(hit.module, hit.port_kind, hit.port, mouse.x, mouse.y);
          } else if (hit.kind == HitKind::Box) {
            m.menus->open_module(hit.module, mouse.x, mouse.y);
          } else if (hit.kind == HitKind::Background) {
            const CanvasPoint world = canvas_to_world(m.view, viewport, s, mouse);
            const int cable = hit_test_cables(m.cable_router.result(), world);
            if (cable >= 0) m.menus->open_cable(size_t(cable), mouse.x, mouse.y);
            else m.menus->open_canvas(mouse.x, mouse.y);
          }
        }
        const bool space_down = ImGui::IsKeyDown(ImGuiKey_Space) && !io.WantTextInput;
        if (ImGui::IsMouseClicked(2)) {
          m.drag = Impl::Drag::Pan;
          m.button = 2;
          m.pan_start_x = m.view.pan_x;
          m.pan_start_y = m.view.pan_y;
          m.drag_start = mouse;
        } else if (ImGui::IsMouseClicked(0)) {
          if (space_down) {
            m.drag = Impl::Drag::Pan;
            m.button = 0;
            m.pan_start_x = m.view.pan_x;
            m.pan_start_y = m.view.pan_y;
            m.drag_start = mouse;
          } else if (!click_block) {
            const CanvasHit hit =
                hit_test_canvas(m.boxes, m.view, viewport, s, mouse, kCanvasPortRadius);
            if (hit.kind == HitKind::Port) {
              m.last_cable_click_valid = false;
              m.begin_wire(hit, mouse);
            } else if (hit.kind == HitKind::Box) {
              m.last_cable_click_valid = false;
              const CanvasBox* b = find_box(hit.module);
              if (b != nullptr) {
                if (io.KeyShift) {
                  m.select_clicked(hit.module, true);
                } else {
                  m.select_clicked(hit.module, false);
                  const Rect sr = canvas_rect_to_screen(b->world, m.view, viewport, s);
                  const float header_bottom =
                      sr.y0 + (1.0f + b->header_height) * m.view.zoom * s;
                  if (mouse.y <= header_bottom) {
                    m.begin_moving(mouse);
                    m.drag = Impl::Drag::MoveSelected;
                  }
                }
              }
            } else if (hit.kind == HitKind::Background) {
              const CanvasPoint world = canvas_to_world(m.view, viewport, s, mouse);
              const int cable = hit_test_cables(m.cable_router.result(), world);
              if (cable >= 0) {
                m.handle_cable_click(cable, mouse);
              } else {
                m.last_cable_click_valid = false;
                m.drag = Impl::Drag::Marquee;
                m.button = 0;
                m.drag_start = mouse;
                m.marquee_active = false;
                m.marquee = {mouse.x, mouse.y, mouse.x, mouse.y};
              }
            }
          }
        }
      }
    } else if (m.drag == Impl::Drag::Wire) {
      const bool lost = m.cancel_lost_wire();
      if (!lost && ImGui::IsMouseDown(0)) {
        if (!m.wire.moved &&
            (std::abs(mouse.x - m.drag_start.x) > 6.0f || std::abs(mouse.y - m.drag_start.y) > 6.0f))
          m.wire.moved = true;
        m.update_wire_preview(mouse);
      } else if (!lost) {
        if (std::abs(mouse.x - m.drag_start.x) > 6.0f || std::abs(mouse.y - m.drag_start.y) > 6.0f)
          m.wire.moved = true;
        m.finish_wire(mouse);
      }
    } else if (m.drag == Impl::Drag::Pan) {
      const bool down = ImGui::IsMouseDown(m.button);
      if (down) {
        m.view.pan_x = m.pan_start_x + (mouse.x - m.drag_start.x);
        m.view.pan_y = m.pan_start_y + (mouse.y - m.drag_start.y);
      } else {
        m.drag = Impl::Drag::None;
      }
    } else if (m.drag == Impl::Drag::Marquee) {
      if (ImGui::IsMouseDown(0)) {
        if (!m.marquee_active &&
            (std::abs(mouse.x - m.drag_start.x) > 5.0f || std::abs(mouse.y - m.drag_start.y) > 5.0f))
          m.marquee_active = true;
        if (m.marquee_active)
          m.marquee = {std::min(mouse.x, m.drag_start.x), std::min(mouse.y, m.drag_start.y),
                       std::max(mouse.x, m.drag_start.x), std::max(mouse.y, m.drag_start.y)};
      } else {
        if (m.marquee_active) {
          if (!io.KeyShift) {
            m.selected.clear();
            m.clear_cable_selection();
          }
          for (const CanvasBox& b : m.boxes) {
            const Rect br = canvas_rect_to_screen(b.world, m.view, viewport, s);
            if (br.x1 >= m.marquee.x0 && br.x0 <= m.marquee.x1 && br.y1 >= m.marquee.y0 &&
                br.y0 <= m.marquee.y1)
              m.selected.insert(b.module);
          }
        } else {
          m.selected.clear();
          m.clear_cable_selection();
        }
        m.marquee_active = false;
        m.drag = Impl::Drag::None;
      }
    } else if (m.drag == Impl::Drag::MoveSelected) {
      if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        m.cancel_moving();
      } else if (ImGui::IsMouseDown(0)) {
        m.apply_moving(mouse);
      } else {
        if (m.drag_moved)
          m.commit_moving();
        else {
          m.moving.clear();
          m.drag = Impl::Drag::None;
        }
      }
    } else if (m.drag == Impl::Drag::GrabArmed) {
      if (ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsMouseClicked(1)) {
        m.cancel_moving();
      } else if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsMouseClicked(0)) {
        if (m.drag_moved)
          m.commit_moving();
        else {
          m.moving.clear();
          m.drag = Impl::Drag::None;
        }
      } else {
        m.apply_moving(mouse);
      }
    }
  }
  if (m.menus) {
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    m.menus->draw(Rect{0.0f, 0.0f, ds.x, ds.y}, theme, fonts);
  }
}

}
