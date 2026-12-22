// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/gui/patchbay_canvas.h>

#include <imgui.h>
#include <imgui_node_editor.h>
#include <pmo/gui/ui.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ed = ax::NodeEditor;

namespace pmo::gui {

namespace {
constexpr float kTitleHeight = 22.0f;
constexpr float kRowHeight = 20.0f;
constexpr float kPinSize = 12.0f;
constexpr float kParamRowHeight = 24.0f;
constexpr float kPlainBoxWidth = 112.0f;
constexpr float kRowBoxWidth = 176.0f;

template <class T>
T make_id(int v) {
  return T(static_cast<uintptr_t>(v));
}
}

struct PatchbayCanvas::Impl {
  struct Port {
    PortId id;
    std::string name;
    bool outlet;
  };
  struct Row {
    std::string name;
    PortId pin;
    std::function<void()> draw, menu;
  };
  struct Box {
    BoxId id;
    std::string title;
    float x, y;
    float seen_x = 0, seen_y = 0;
    bool placed = false;
    std::vector<Port> inlets, outlets;
    std::vector<Row> rows;
    std::function<void()> header;
    float min_width = 0.0f;
  };
  struct PortInfo {
    BoxId box;
    bool outlet;
  };

  std::vector<Box> boxes;
  std::vector<Cable> cables;
  std::vector<std::pair<PortId, PortInfo>> ports;
  int next_id = 1;
  std::function<void(const Cable&)> on_created, on_deleted;
  std::function<void(BoxId, float, float)> on_moved;
  std::function<void(CableId)> cable_menu;
  std::vector<std::pair<PortId, ImVec2>> pin_centres;
  CableId menu_cable = 0;

  ed::EditorContext* editor = nullptr;
  ImGuiContext* owner = nullptr;

  const PortInfo* find_port(PortId p) const {
    for (const auto& kv : ports)
      if (kv.first == p) return &kv.second;
    return nullptr;
  }
  bool has_pair(PortId o, PortId i) const {
    return std::any_of(cables.begin(), cables.end(), [&](const Cable& c) { return c.outlet == o && c.inlet == i; });
  }
  const Cable* push_cable(PortId outlet, PortId inlet) {
    const PortInfo* po = find_port(outlet);
    const PortInfo* pi = find_port(inlet);
    if (!po || !pi || !po->outlet || pi->outlet || has_pair(outlet, inlet)) return nullptr;
    cables.push_back({next_id++, outlet, inlet});
    return &cables.back();
  }

  ImVec2 centre_of(PortId p) const {
    for (const auto& kv : pin_centres)
      if (kv.first == p) return kv.second;
    return ImVec2(0, 0);
  }

  void draw_box(Box& b) {
    if (!b.placed) {
      ed::SetNodePosition(make_id<ed::NodeId>(b.id), ImVec2(b.x, b.y));
      b.placed = true;
      b.seen_x = b.x;
      b.seen_y = b.y;
    }
    const float width = b.rows.empty() ? kPlainBoxWidth : std::max(kRowBoxWidth, b.min_width);
    ed::BeginNode(make_id<ed::NodeId>(b.id));
    ImGui::PushID(b.id);
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const size_t port_rows = std::max(b.inlets.size(), b.outlets.size());
    const float ports_h = float(port_rows) * kRowHeight;
    const float rows_h = b.rows.empty() ? 0.0f : 4.0f + float(b.rows.size()) * kParamRowHeight;
    ImGui::Dummy(ImVec2(width, kTitleHeight + ports_h + rows_h));
    ImGui::SetCursorScreenPos(ImVec2(o.x, o.y + 2.0f));
    ImGui::TextUnformatted(b.title.c_str());
    if (b.header) {
      ImGui::SetCursorScreenPos(ImVec2(o.x + width - 22.0f, o.y + 1.0f));
      b.header();
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float text_h = ImGui::GetTextLineHeight();
    auto pin = [&](PortId id, bool is_outlet, const std::string& name, float x, float y) {
      ImGui::SetCursorScreenPos(ImVec2(x, y));
      ed::BeginPin(make_id<ed::PinId>(id), is_outlet ? ed::PinKind::Output : ed::PinKind::Input);
      ImGui::Dummy(ImVec2(kPinSize, kPinSize));
      ed::EndPin();
      const ImVec2 a = ImGui::GetItemRectMin(), c = ImGui::GetItemRectMax();
      const ImVec2 mid(0.5f * (a.x + c.x), 0.5f * (a.y + c.y));
      dl->AddCircleFilled(mid, 4.5f, IM_COL32(220, 220, 220, 255), 12);
      const ImVec2 s0 = ed::CanvasToScreen(a), s1 = ed::CanvasToScreen(c);
      const std::string n = is_outlet ? outlet_name(b.title, name) : inlet_name(b.title, name);
      name_rect(n.c_str(), {s0.x, s0.y, s1.x, s1.y});
      const ImVec2 sm = ed::CanvasToScreen(mid);
      for (auto& kv : pin_centres)
        if (kv.first == id) {
          kv.second = sm;
          return;
        }
      pin_centres.push_back({id, sm});
    };
    for (size_t i = 0; i < b.inlets.size(); ++i) {
      const float y = o.y + kTitleHeight + float(i) * kRowHeight;
      pin(b.inlets[i].id, false, b.inlets[i].name, o.x, y + 0.5f * (kRowHeight - kPinSize));
      ImGui::SetCursorScreenPos(ImVec2(o.x + kPinSize + 4.0f, y + 0.5f * (kRowHeight - text_h)));
      ImGui::TextUnformatted(b.inlets[i].name.c_str());
    }
    for (size_t i = 0; i < b.outlets.size(); ++i) {
      const float y = o.y + kTitleHeight + float(i) * kRowHeight;
      pin(b.outlets[i].id, true, b.outlets[i].name, o.x + width - kPinSize, y + 0.5f * (kRowHeight - kPinSize));
      const float tw = ImGui::CalcTextSize(b.outlets[i].name.c_str()).x;
      ImGui::SetCursorScreenPos(ImVec2(o.x + width - kPinSize - 4.0f - tw, y + 0.5f * (kRowHeight - text_h)));
      ImGui::TextUnformatted(b.outlets[i].name.c_str());
    }
    for (size_t i = 0; i < b.rows.size(); ++i) {
      Row& r = b.rows[i];
      const float y = o.y + kTitleHeight + ports_h + 4.0f + float(i) * kParamRowHeight;
      if (r.pin) pin(r.pin, false, r.name, o.x, y + 0.5f * (kParamRowHeight - kPinSize));
      ImGui::SetCursorScreenPos(ImVec2(o.x + kPinSize + 4.0f, y + 1.0f));
      ImGui::SetNextItemWidth(width - kPinSize - 8.0f);
      ImGui::PushID(r.name.c_str());
      if (r.draw) r.draw();
      if (r.menu && ImGui::BeginPopupContextItem("row_menu")) {
        r.menu();
        ImGui::EndPopup();
      }
      ImGui::PopID();
    }
    ed::EndNode();
    ImGui::PopID();

    const ImVec2 p = ed::CanvasToScreen(ed::GetNodePosition(make_id<ed::NodeId>(b.id)));
    const ImVec2 sz = ed::GetNodeSize(make_id<ed::NodeId>(b.id));
    const std::string n = box_name(b.title);
    name_rect(n.c_str(), {p.x, p.y, p.x + sz.x, p.y + sz.y});
    const ImVec2 cp = ed::GetNodePosition(make_id<ed::NodeId>(b.id));
    if (std::abs(cp.x - b.seen_x) > 0.01f || std::abs(cp.y - b.seen_y) > 0.01f) {
      b.seen_x = cp.x;
      b.seen_y = cp.y;
      if (on_moved) on_moved(b.id, cp.x, cp.y);
    }
  }

  void name_cables() {
    for (size_t i = 0; i < cables.size(); ++i) {
      const ImVec2 a = centre_of(cables[i].outlet), c = centre_of(cables[i].inlet);
      const float mx = 0.5f * (a.x + c.x), my = 0.5f * (a.y + c.y);
      const std::string n = cable_name(i);
      name_rect(n.c_str(), {mx - 4.0f, my - 4.0f, mx + 4.0f, my + 4.0f});
    }
  }

  void handle_cable_menu() {
    ed::Suspend();
    ed::LinkId lid;
    if (ed::ShowLinkContextMenu(&lid)) {
      menu_cable = CableId(lid.Get());
      ImGui::OpenPopup("cable_menu");
    }
    if (ImGui::BeginPopup("cable_menu")) {
      if (cable_menu) cable_menu(menu_cable);
      ImGui::EndPopup();
    }
    ed::Resume();
  }

  void handle_create() {
    if (!ed::BeginCreate()) {
      ed::EndCreate();
      return;
    }
    ed::PinId a, b;
    if (ed::QueryNewLink(&a, &b) && a.Get() != 0 && b.Get() != 0) {
      PortId pa = int(a.Get()), pb = int(b.Get());
      const PortInfo* ia = find_port(pa);
      const PortInfo* ib = find_port(pb);
      if (ia && ib && ia->outlet != ib->outlet) {
        if (!ia->outlet) std::swap(pa, pb);
        if (has_pair(pa, pb)) {
          ed::RejectNewItem();
        } else if (ed::AcceptNewItem()) {
          if (const Cable* c = push_cable(pa, pb)) {
            const Cable made = *c;
            if (on_created) on_created(made);
          }
        }
      } else {
        ed::RejectNewItem();
      }
    }
    ed::EndCreate();
  }

  void handle_delete() {
    if (ed::BeginDelete()) {
      ed::LinkId lid;
      while (ed::QueryDeletedLink(&lid)) {
        if (ed::AcceptDeletedItem()) remove(CableId(lid.Get()));
      }
      ed::NodeId nid;
      while (ed::QueryDeletedNode(&nid)) ed::RejectDeletedItem();
    }
    ed::EndDelete();
  }

  bool remove(CableId id) {
    auto it = std::find_if(cables.begin(), cables.end(), [&](const Cable& c) { return c.id == id; });
    if (it == cables.end()) return false;
    const Cable gone = *it;
    cables.erase(it);
    if (on_deleted) on_deleted(gone);
    return true;
  }
};

PatchbayCanvas::PatchbayCanvas() : impl_(std::make_unique<Impl>()) {}

PatchbayCanvas::~PatchbayCanvas() {
  if (impl_ && impl_->editor) {
    ImGuiContext* prev = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(impl_->owner);
    ed::SetCurrentEditor(nullptr);
    ed::DestroyEditor(impl_->editor);
    ImGui::SetCurrentContext(prev);
  }
}

BoxId PatchbayCanvas::add_box(std::string title, float x, float y) {
  for (const auto& b : impl_->boxes)
    if (b.title == title) throw std::invalid_argument("duplicate box title: " + title);
  Impl::Box b;
  b.id = impl_->next_id++;
  b.title = std::move(title);
  b.x = x;
  b.y = y;
  impl_->boxes.push_back(std::move(b));
  return impl_->boxes.back().id;
}

namespace {
template <class Boxes>
auto find_box(Boxes& boxes, BoxId id) -> decltype(&boxes[0]) {
  for (auto& b : boxes)
    if (b.id == id) return &b;
  throw std::invalid_argument("unknown box id");
}
}

PortId PatchbayCanvas::add_inlet(BoxId box, std::string name) {
  auto* b = find_box(impl_->boxes, box);
  for (const auto& p : b->inlets)
    if (p.name == name) throw std::invalid_argument("duplicate inlet name: " + name);
  const PortId id = impl_->next_id++;
  b->inlets.push_back({id, std::move(name), false});
  impl_->ports.push_back({id, {b->id, false}});
  return id;
}

PortId PatchbayCanvas::add_outlet(BoxId box, std::string name) {
  auto* b = find_box(impl_->boxes, box);
  for (const auto& p : b->outlets)
    if (p.name == name) throw std::invalid_argument("duplicate outlet name: " + name);
  const PortId id = impl_->next_id++;
  b->outlets.push_back({id, std::move(name), true});
  impl_->ports.push_back({id, {b->id, true}});
  return id;
}

CableId PatchbayCanvas::add_cable(PortId outlet, PortId inlet) {
  const Cable* c = impl_->push_cable(outlet, inlet);
  if (!c) throw std::invalid_argument("a Cable runs from an Outlet to an Inlet, once per pair");
  return c->id;
}

PortId PatchbayCanvas::add_param_row(BoxId box, std::string name, std::function<void()> draw, bool accepts_cables,
                                     std::function<void()> menu) {
  auto* b = find_box(impl_->boxes, box);
  PortId pin = 0;
  if (accepts_cables) {
    for (const auto& p : b->inlets)
      if (p.name == name) throw std::invalid_argument("duplicate inlet name: " + name);
    pin = impl_->next_id++;
    impl_->ports.push_back({pin, {b->id, false}});
  }
  b->rows.push_back({std::move(name), pin, std::move(draw), std::move(menu)});
  return pin;
}

void PatchbayCanvas::set_box_header(BoxId box, std::function<void()> draw) {
  find_box(impl_->boxes, box)->header = std::move(draw);
}

void PatchbayCanvas::set_box_min_width(BoxId box, float width) { find_box(impl_->boxes, box)->min_width = width; }

bool PatchbayCanvas::remove_box(BoxId box) {
  Impl& m = *impl_;
  auto it = std::find_if(m.boxes.begin(), m.boxes.end(), [&](const Impl::Box& b) { return b.id == box; });
  if (it == m.boxes.end()) return false;
  auto mine = [&](PortId p) {
    const auto* pi = m.find_port(p);
    return pi && pi->box == box;
  };
  for (size_t i = m.cables.size(); i-- > 0;)
    if (mine(m.cables[i].outlet) || mine(m.cables[i].inlet)) m.remove(m.cables[i].id);
  m.ports.erase(std::remove_if(m.ports.begin(), m.ports.end(), [&](const auto& kv) { return kv.second.box == box; }),
                m.ports.end());
  m.boxes.erase(it);
  return true;
}

void PatchbayCanvas::clear() {
  impl_->boxes.clear();
  impl_->cables.clear();
  impl_->ports.clear();
  impl_->pin_centres.clear();
}

void PatchbayCanvas::set_on_box_moved(std::function<void(BoxId, float, float)> f) { impl_->on_moved = std::move(f); }
void PatchbayCanvas::set_cable_menu(std::function<void(CableId)> f) { impl_->cable_menu = std::move(f); }
std::string PatchbayCanvas::cable_name(size_t index) { return "cable/" + std::to_string(index); }

bool PatchbayCanvas::remove_cable(CableId id) { return impl_->remove(id); }
const std::vector<Cable>& PatchbayCanvas::cables() const { return impl_->cables; }
void PatchbayCanvas::set_on_cable_created(std::function<void(const Cable&)> f) { impl_->on_created = std::move(f); }
void PatchbayCanvas::set_on_cable_deleted(std::function<void(const Cable&)> f) { impl_->on_deleted = std::move(f); }

void PatchbayCanvas::draw(const char* id) {
  Impl& m = *impl_;
  if (!m.editor) {
    ed::Config cfg;
    cfg.SettingsFile = nullptr;
    m.editor = ed::CreateEditor(&cfg);
    m.owner = ImGui::GetCurrentContext();
  }
  ImGuiIO& io = ImGui::GetIO();
  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(io.DisplaySize);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::Begin(id, nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBackground |
                   ImGuiWindowFlags_NoScrollWithMouse);
  ed::SetCurrentEditor(m.editor);
  ed::EnableShortcuts(!io.WantTextInput);
  ed::Begin("canvas", ImVec2(0, 0));
  for (auto& b : m.boxes) m.draw_box(b);
  for (const Cable& c : m.cables) ed::Link(make_id<ed::LinkId>(c.id), make_id<ed::PinId>(c.outlet), make_id<ed::PinId>(c.inlet));
  m.handle_create();
  m.handle_delete();
  m.name_cables();
  m.handle_cable_menu();
  ed::End();
  ed::SetCurrentEditor(nullptr);
  ImGui::End();
  ImGui::PopStyleVar(2);
}

std::string PatchbayCanvas::box_name(const std::string& title) { return "box/" + title; }
std::string PatchbayCanvas::outlet_name(const std::string& title, const std::string& port) {
  return "outlet/" + title + "/" + port;
}
std::string PatchbayCanvas::inlet_name(const std::string& title, const std::string& port) {
  return "inlet/" + title + "/" + port;
}

}
