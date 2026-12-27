// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <chrome/note_keys.h>

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>

namespace pmo {
class LiveNotes;
}

namespace pmo::gui {

enum class KeyCodes { Mac, Windows, X11 };

constexpr KeyCodes native_key_codes() {
#if defined(__APPLE__)
  return KeyCodes::Mac;
#elif defined(_WIN32)
  return KeyCodes::Windows;
#else
  return KeyCodes::X11;
#endif
}

class LaptopKeys final : public ui::NoteKeys {
 public:
  explicit LaptopKeys(LiveNotes& notes, KeyCodes codes = native_key_codes());
  ~LaptopKeys() override { release_all(); }
  LaptopKeys(const LaptopKeys&) = delete;
  LaptopKeys& operator=(const LaptopKeys&) = delete;

  bool on() const override { return on_; }
  void set_on(bool on) override;
  std::string first_note() const override;
  int velocity() const { return velocity_; }

  void set_on_message(std::function<void(const std::string&)> message) { message_ = std::move(message); }
  bool owns(uint32_t code) const { return keys_.contains(code); }
  bool press(uint32_t code, bool repeat = false);
  void release(uint32_t code);
  void release_all();

 private:
  void change(int key);
  void say(const std::string& text) const;

  LiveNotes& notes_;
  std::map<uint32_t, int> keys_;
  std::map<uint32_t, int> sounding_;
  std::set<uint32_t> down_;
  std::array<int, 128> holders_{};
  std::function<void(const std::string&)> message_;
  bool on_ = false;
  int first_note_ = 60;
  int velocity_ = 100;
};

}
