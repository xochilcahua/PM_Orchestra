// SPDX-License-Identifier: GPL-3.0-or-later
#include "wavetable/wavetable.h"

#include <filesystem>
#include <string>

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::filesystem::path dir = argv[1];
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  if (ec) return 1;
  bool ok = true;
  for (int kind = 0; kind < 7; ++kind) {
    const auto frames = pmo::wavetable::generated_frames(kind);
    const bool wrote = pmo::wavetable::write_wt_file((dir / pmo::wavetable::generated_filename(kind)).string(), frames) &&
                       pmo::wavetable::make_wavetable(frames) != nullptr;
    ok = wrote && ok;
  }
  return ok ? 0 : 1;
}
