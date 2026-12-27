// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <AudioToolbox/AudioToolbox.h>

class PmoHostLoadsState {
 public:
  PmoHostLoadsState();
  ~PmoHostLoadsState();
  PmoHostLoadsState(const PmoHostLoadsState&) = delete;
  PmoHostLoadsState& operator=(const PmoHostLoadsState&) = delete;
};

bool pmo_host_knows_the_values();
void pmo_add_host_undo_point(AudioUnit unit);
