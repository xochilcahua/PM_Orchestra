// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace pmo::gui {

using BoxId = int;
using PortId = int;
using CableId = int;

struct Cable {
  CableId id;
  PortId outlet;
  PortId inlet;
};

class PatchbayCanvas {
 public:
  PatchbayCanvas();
  ~PatchbayCanvas();
  PatchbayCanvas(const PatchbayCanvas&) = delete;
  PatchbayCanvas& operator=(const PatchbayCanvas&) = delete;

  BoxId add_box(std::string title, float x, float y);
  PortId add_inlet(BoxId, std::string name);
  PortId add_outlet(BoxId, std::string name);
  CableId add_cable(PortId outlet, PortId inlet);
  bool remove_cable(CableId);
  const std::vector<Cable>& cables() const;

  PortId add_param_row(BoxId, std::string name, std::function<void()> draw, bool accepts_cables,
                       std::function<void()> menu = {});
  void set_box_header(BoxId, std::function<void()> draw);
  void set_box_min_width(BoxId, float width);
  bool remove_box(BoxId);
  void clear();
  void set_on_box_moved(std::function<void(BoxId, float, float)>);
  void set_cable_menu(std::function<void(CableId)> fill);
  static std::string cable_name(size_t index);

  void set_on_cable_created(std::function<void(const Cable&)>);
  void set_on_cable_deleted(std::function<void(const Cable&)>);

  void draw(const char* id);

  static std::string box_name(const std::string& title);
  static std::string outlet_name(const std::string& title, const std::string& port);
  static std::string inlet_name(const std::string& title, const std::string& port);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}
