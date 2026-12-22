// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/module.h>

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace pmo {

class Registry {
 public:
  static Registry& global();

  const RegistryEntry* find(std::string_view type) const;
  std::span<const RegistryEntry> entries() const { return entries_; }

  std::vector<std::string> check() const;

  void add(const RegistryEntry& entry);

 private:
  std::vector<RegistryEntry> entries_;
};

template <class Info>
int index_of(std::span<const Info> infos, std::string_view id) {
  for (size_t i = 0; i < infos.size(); ++i)
    if (id == infos[i].id) return int(i);
  return -1;
}

std::shared_ptr<const void> load_data(const RegistryEntry& entry, const Json& data, const Setup& setup,
                                      std::string& error);

void ensure_builtin_modules();

}
