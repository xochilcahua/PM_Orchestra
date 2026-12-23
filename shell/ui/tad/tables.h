// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>
#include <tad/font.h>
#include <tad/theme.h>

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace pmo::ui {

using gui::Rect;

struct TableColumn {
  std::string label;
  float weight = 1.0f;
};

struct TableData {
  std::vector<TableColumn> columns;
  std::vector<std::vector<std::string>> rows;
  std::vector<std::vector<bool>> editable;
};

struct TableEditCallback {
  std::function<bool(int row, int col, std::string_view input, std::string& normalized)> apply;
};

struct TableState {
  int focus_row = -1;
  int focus_col = -1;
  int edit_row = -1;
  int edit_col = -1;
  bool invalid = false;
  std::string buffer;
  float scroll_y = 0.0f;
  bool request_focus = false;
};

bool draw_table(const char* id, const Rect& rect, TableData& data, const TableEditCallback& callback,
                TableState& state, const Theme& theme, const FontSet& fonts, bool read_only = false);

}
