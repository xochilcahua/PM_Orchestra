// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <settings/app_settings.h>

#include <memory>

struct clap_host;

namespace pmo::ui {

std::unique_ptr<AudioMidiHost> make_standalone_audio_midi_host(const clap_host* host);

}
