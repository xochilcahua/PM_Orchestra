// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/analyze/measure.h>
#include <pmo/analyze/wav.h>

#include <string>

namespace pmo::analyze {

std::string report_json(const Audio& audio, const PeakOptions& peaks, double silence_db = -90.0,
                        double f0_given = 0.0);
bool write_report_spectrogram(const std::string& path, const Audio& audio, const SpectrogramOptions& options = {},
                              std::string* err = nullptr);

}
