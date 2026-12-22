// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/moduleref/format.h>
#include <pmo/registry.h>

#include <fstream>
#include <iostream>
#include <string>
#include <vector>

int main(int argc, char** argv) {
  pmo::ensure_builtin_modules();
  if (argc > 2) {
    std::cerr << "usage: pmo-moduleref [output]\n";
    return 2;
  }
  const std::string path = argc == 2 ? argv[1] : "docs/modules.md";
  const std::vector<std::string> problems = pmo::Registry::global().check();
  if (!problems.empty()) {
    for (const std::string& problem : problems) std::cerr << problem << "\n";
    return 1;
  }
  std::vector<pmo::ModuleInfo> modules;
  for (const pmo::RegistryEntry& entry : pmo::Registry::global().entries()) modules.push_back(*entry.info);
  const std::string text = pmo::moduleref::format_markdown(modules);
  std::ofstream out(path, std::ios::binary);
  if (!out) {
    std::cerr << "cannot write " << path << "\n";
    return 1;
  }
  out << text;
  if (!out) {
    std::cerr << "cannot write " << path << "\n";
    return 1;
  }
  return 0;
}
