// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "aim.h"
#include "format_host.h"
#include "mac_window.h"

#include <nlohmann/json.hpp>

#include <string>

extern std::string g_format;

std::unique_ptr<FormatHost> make_host();

class Rig {
 public:
  explicit Rig(const std::string& patch = {}, int slot = 0);
  ~Rig();
  Rig(const Rig&) = delete;
  Rig& operator=(const Rig&) = delete;

  void open();
  void close();
  void resize(uint32_t w, uint32_t h);
  void resize_and_close(uint32_t w, uint32_t h);
  void follow_window();
  ViewSize size() const;
  Area aim(const std::string& control);
  Area aim_preset_bay(const std::string& control);
  Area aim_settings(const std::string& control);
  std::shared_ptr<const Layout> layout() { return layout_of(host->save(), size()); }
  nlohmann::json state();
  size_t modules() { return state().value("modules", nlohmann::json::array()).size(); }
  Shot picture() const;
  WindowDriver window() const { return WindowDriver(window_); }
  NSWindow* native() const { return window_; }

  std::unique_ptr<FormatHost> host;
  WindowDriver* mouse = nullptr;

 private:
  int slot_;
  NSWindow* window_ = nil;
  std::unique_ptr<WindowDriver> driver_;
};
