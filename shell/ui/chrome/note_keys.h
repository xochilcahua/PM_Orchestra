// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>

namespace pmo::ui {

inline constexpr const char* kNoteKeysHelp =
    "A to ' play notes, W to ] the black keys. Z X: octave. C V: velocity. Escape: off";

class NoteKeys {
 public:
  virtual ~NoteKeys() = default;
  virtual bool on() const = 0;
  virtual void set_on(bool on) = 0;
  virtual std::string first_note() const = 0;
};

}
