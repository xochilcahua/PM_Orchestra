// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/module.h>

#include <nlohmann/json.hpp>

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace pmo::modetable {

struct Mode {
  double ratio = 1.0;
  double hz = 0.0;
  double gain = 1.0;
  double t60 = 1.0;
  double k = 1.0;
  bool fixed = false;
};

struct Table {
  int format = 1;
  std::string name;
  std::string shape = "sin";
  std::vector<Mode> modes;
  Json source;
  std::shared_ptr<const Table> table_b;
  uint64_t revision = 0;
};

struct ShippedTable {
  const char* id;
  const char* json;
};

std::span<const ShippedTable> shipped_tables();
std::shared_ptr<const Table> parse(const Json& data);
Json save(const Table& table);
std::shared_ptr<const Table> to_list(const Table& table);
double position_weight(std::string_view shape, double k, double x);

}
