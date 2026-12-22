// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/testing/module_rig.h>

#include <string>

#include "note_in/note_in.h"

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  pmo::testing::ModuleRig rig = pmo::testing::ModuleRig::of<pmo::note_in::NoteIn>(
      pmo::testing::RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  const auto r = rig.run(4800);
  if (!r.write_wav(std::string(argv[1]) + "/note_in_pitch.wav", pmo::note_in::NoteIn::kPitch)) return 1;
  return 0;
}
