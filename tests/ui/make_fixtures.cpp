// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/patch_editor.h>

#include <cstdio>
#include <fstream>
#include <string>

static void write(const std::string& dir, const char* name, const pmo::ui::PatchEditor& ed) {
  std::ofstream(dir + "/" + name, std::ios::binary) << ed.save();
}

int main(int argc, char** argv) {
  if (argc != 2) {
    std::fprintf(stderr, "usage: make_fixtures <output dir>\n");
    return 2;
  }
  const std::string dir = argv[1];
  {
    pmo::ui::PatchEditor ed(pmo::Registry::global());
    ed.add_module("t_osc", 190, 40);
    ed.add_module("t_filter", 430, 40);
    ed.add_module("t_amp", 670, 40);
    write(dir, "controlbay.json", ed);
  }
  {
    pmo::ui::PatchEditor ed(pmo::Registry::global());
    ed.add_module("t_osc", 190, 40);
    ed.add_module("t_filter", 430, 40);
    ed.add_module("t_amp", 670, 40);
    ed.set_param(2, "cutoff", 84.0);
    ed.set_param(2, "model", 1.0);
    ed.add_cable(1, "out", 2, "in", "");
    ed.add_cable(2, "out", 3, "in", "");
    ed.add_cable(1, "out", 2, "", "res");
    ed.set_cable_amount(2, 0.5);
    write(dir, "three.json", ed);
  }
  return 0;
}
