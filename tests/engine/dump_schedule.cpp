// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/engine.h>
#include <pmo/patch.h>

#include <fstream>
#include <iostream>
#include <iterator>

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  std::ifstream f(argv[1], std::ios::binary);
  const std::string text{std::istreambuf_iterator<char>(f), {}};
  pmo::Patch patch;
  const pmo::LoadResult r = pmo::load_patch(text, pmo::Registry::global(), patch);
  if (!r.ok) { std::cerr << r.error << "\n"; return 1; }
  const pmo::CompileResult c = pmo::compile(patch, pmo::Registry::global(), 48000.0);
  if (!c.schedule) { std::cerr << c.error << "\n"; return 1; }
  std::cout << pmo::dump(*c.schedule);
  return 0;
}
