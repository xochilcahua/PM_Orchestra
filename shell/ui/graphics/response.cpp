// SPDX-License-Identifier: GPL-3.0-or-later
#include <graphics/response.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace pmo::ui {

namespace {
constexpr int kNoteSteps = int(kHighestNote);
}

float ResponseRange::height(float db) const {
  return std::clamp((db - low_db) / (high_db - low_db), 0.0f, 1.0f);
}

float svf_response_db(dsp::SvfMode mode, float note, float cutoff_note, float q, float gain_db) {
  using dsp::SvfMode;
  const double pi = std::numbers::pi;
  const double fc = std::min(double(math::note_to_freq(cutoff_note)) / kGraphicSampleRate, 0.499);
  const double f = std::min(double(math::note_to_freq(note)) / kGraphicSampleRate, 0.499);
  double k = 1.0 / std::max(double(q), 0.05);
  const bool with_gain = mode == SvfMode::Bell || mode == SvfMode::LowShelf || mode == SvfMode::HighShelf;
  const double amp = with_gain ? std::pow(10.0, double(gain_db) / 40.0) : 1.0;
  if (mode == SvfMode::Bell) k /= amp;
  const std::complex<double> s(0.0, std::tan(pi * f) / std::tan(pi * fc));
  const std::complex<double> low = 1.0 / (s * s + k * s + 1.0);
  const std::complex<double> band = s * low;
  std::complex<double> h;
  switch (mode) {
    case SvfMode::Lowpass: h = low; break;
    case SvfMode::Bandpass: h = band; break;
    case SvfMode::Highpass: h = 1.0 - k * band - low; break;
    case SvfMode::Notch: h = 1.0 - k * band; break;
    case SvfMode::Peak: h = 1.0 - k * band - 2.0 * low; break;
    case SvfMode::Allpass: h = 1.0 - 2.0 * k * band; break;
    case SvfMode::Bell: h = 1.0 + k * (amp * amp - 1.0) * band; break;
    case SvfMode::LowShelf: h = 1.0 + k * (amp - 1.0) * band + (amp * amp - 1.0) * low; break;
    case SvfMode::HighShelf: h = amp * amp + k * (1.0 - amp) * amp * band + (1.0 - amp * amp) * low; break;
  }
  return float(20.0 * std::log10(std::max(std::abs(h), 1e-6)));
}

GraphicLine response_line(const ResponseRange& range, const std::vector<float>& extra_notes,
                          const std::function<float(float)>& db_at) {
  std::vector<float> notes = extra_notes;
  for (int i = 0; i <= kNoteSteps; ++i) notes.push_back(float(i));
  std::sort(notes.begin(), notes.end());
  GraphicLine line;
  for (float note : notes) line.points.push_back({note / kHighestNote, range.height(db_at(note))});
  return line;
}

std::vector<float> response_columns() {
  std::vector<float> columns;
  for (float hz : {100.0f, 1000.0f, 10000.0f}) columns.push_back((69.0f + 12.0f * std::log2(hz / 440.0f)) / kHighestNote);
  return columns;
}

}
