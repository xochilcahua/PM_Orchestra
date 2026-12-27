// SPDX-License-Identifier: GPL-3.0-or-later
#include "laptop_keys.h"

#include <pmo/live_notes.h>

#include <algorithm>
#include <utility>

namespace pmo::gui {

namespace {

constexpr int kOctaveDown = -1;
constexpr int kOctaveUp = -2;
constexpr int kSofter = -3;
constexpr int kLouder = -4;
constexpr int kHighestFirstNote = 108;
constexpr int kVelocityStep = 20;

struct PhysicalKey {
  int means;
  uint32_t mac;
  uint32_t scan;
};

constexpr PhysicalKey kKeys[] = {
    {0, 0x00, 0x1E},  {1, 0x0D, 0x11},  {2, 0x01, 0x1F},  {3, 0x0E, 0x12},  {4, 0x02, 0x20},  {5, 0x03, 0x21},
    {6, 0x11, 0x14},  {7, 0x05, 0x22},  {8, 0x10, 0x15},  {9, 0x04, 0x23},  {10, 0x20, 0x16}, {11, 0x26, 0x24},
    {12, 0x28, 0x25}, {13, 0x1F, 0x18}, {14, 0x25, 0x26}, {15, 0x23, 0x19}, {16, 0x29, 0x27}, {17, 0x27, 0x28},
    {18, 0x1E, 0x1B}, {kOctaveDown, 0x06, 0x2C}, {kOctaveUp, 0x07, 0x2D}, {kSofter, 0x08, 0x2E},
    {kLouder, 0x09, 0x2F}};

}

LaptopKeys::LaptopKeys(LiveNotes& notes, KeyCodes codes) : notes_(notes) {
  constexpr uint32_t kX11Offset = 8;
  for (const PhysicalKey& key : kKeys)
    keys_[codes == KeyCodes::Mac ? key.mac : codes == KeyCodes::X11 ? key.scan + kX11Offset : key.scan] = key.means;
}

void LaptopKeys::set_on(bool on) {
  if (on == on_) return;
  release_all();
  on_ = on;
  say(on_ ? "KEYS PLAY NOTES, LETTER SHORTCUTS REST" : "KEYS OFF, LETTER SHORTCUTS WORK");
}

std::string LaptopKeys::first_note() const { return "C" + std::to_string(first_note_ / 12 - 1); }

bool LaptopKeys::press(uint32_t code, bool repeat) {
  if (!on_) return false;
  const auto key = keys_.find(code);
  if (key == keys_.end()) return false;
  if (repeat || !down_.insert(code).second) return true;
  if (key->second < 0) {
    change(key->second);
    return true;
  }
  const int note = first_note_ + key->second;
  if (note > 127) return true;
  sounding_[code] = note;
  if (holders_[size_t(note)]++ == 0) notes_.note_on(note, velocity_);
  return true;
}

void LaptopKeys::release(uint32_t code) {
  down_.erase(code);
  const auto held = sounding_.find(code);
  if (held == sounding_.end()) return;
  const int note = held->second;
  sounding_.erase(held);
  if (--holders_[size_t(note)] == 0) notes_.note_off(note);
}

void LaptopKeys::release_all() {
  while (!sounding_.empty()) release(sounding_.begin()->first);
  down_.clear();
}

void LaptopKeys::change(int key) {
  if (key == kOctaveDown || key == kOctaveUp) {
    first_note_ = std::clamp(first_note_ + (key == kOctaveUp ? 12 : -12), 0, kHighestFirstNote);
    say("KEYS FROM " + first_note());
    return;
  }
  velocity_ = key == kLouder ? std::min(127, (velocity_ / kVelocityStep + 1) * kVelocityStep)
                             : std::max(1, (velocity_ - 1) / kVelocityStep * kVelocityStep);
  say("KEY VELOCITY " + std::to_string(velocity_));
}

void LaptopKeys::say(const std::string& text) const {
  if (message_) message_(text);
}

}
