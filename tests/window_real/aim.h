// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "format_host.h"
#include "mac_window.h"

#include <map>
#include <memory>
#include <string>

struct Layout {
  std::map<std::string, Area> rects;
  Shot picture;
  const Area& at(const std::string& name) const;
};

std::shared_ptr<const Layout> layout_of(const std::string& patch, ViewSize size, char bay = '2');
int serve_layouts(const std::string& assets);
