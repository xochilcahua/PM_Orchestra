// SPDX-License-Identifier: GPL-3.0-or-later
#include "preset_rig.h"

#include <laptop_keys.h>
#include <pmo/live_notes.h>

#include <atomic>

using namespace t15test;
using pmo::LiveNote;
using pmo::LiveNotes;
using pmo::gui::KeyCodes;
using pmo::gui::LaptopKeys;

namespace {

struct Played {
  std::vector<std::pair<int, int>> notes;
  int release_all = 0;
};

Played take(LiveNotes& notes) {
  Played out;
  notes.take([&](LiveNote n) { out.notes.emplace_back(n.key, n.velocity); }, [&] { ++out.release_all; });
  return out;
}

using Notes = std::vector<std::pair<int, int>>;

constexpr uint32_t kA = 0x00, kW = 0x0D, kS = 0x01, kK = 0x28, kQuote = 0x27, kBracket = 0x1E, kZ = 0x06, kX = 0x07,
                   kC = 0x08, kV = 0x09;

struct Laptop {
  LiveNotes notes;
  LaptopKeys keys{notes, KeyCodes::Mac};
  Laptop() {
    notes.start();
    keys.set_on(true);
  }
  void quiet_tap(uint32_t code) {
    keys.press(code);
    keys.release(code);
  }
  Notes tap(uint32_t code) {
    CHECK(keys.press(code));
    keys.release(code);
    return take(notes).notes;
  }
};

WindowRig standalone_rig(int width = 1280, int height = 800, float dpi = 1.0f, ThemeMode mode = ThemeMode::Light,
                         bool rasterize = false) {
  return WindowRig(width, height, dpi, mode, "#C93B2B", 60, rasterize, nullptr, HostMode::Standalone);
}

}

TEST_CASE("the A row plays white keys, the row above black keys, from middle C") {
  Laptop l;
  CHECK(l.tap(kA) == Notes{{60, 100}, {60, 0}});
  CHECK(l.tap(kW) == Notes{{61, 100}, {61, 0}});
  CHECK(l.tap(kS) == Notes{{62, 100}, {62, 0}});
  CHECK(l.tap(kK) == Notes{{72, 100}, {72, 0}});
  CHECK(l.tap(kQuote) == Notes{{77, 100}, {77, 0}});
  CHECK(l.tap(kBracket) == Notes{{78, 100}, {78, 0}});
  CHECK_FALSE(l.keys.press(0x0B));
}

TEST_CASE("the same places on the keyboard play on Windows and X11") {
  for (const auto& [codes, a, w, z] : {std::tuple{KeyCodes::Windows, 0x1Eu, 0x11u, 0x2Cu},
                                       std::tuple{KeyCodes::X11, 38u, 25u, 52u}}) {
    LiveNotes notes;
    notes.start();
    LaptopKeys keys(notes, codes);
    keys.set_on(true);
    CHECK(keys.press(z));
    CHECK(keys.press(a));
    CHECK(keys.press(w));
    CHECK(take(notes).notes == Notes{{48, 100}, {49, 100}});
  }
}

TEST_CASE("Z and X change the octave, C and V the velocity, inside MIDI's range") {
  Laptop l;
  CHECK(l.tap(kX).empty());
  CHECK(l.keys.first_note() == "C5");
  CHECK(l.tap(kA) == Notes{{72, 100}, {72, 0}});
  for (int i = 0; i < 20; ++i) l.tap(kX);
  CHECK(l.tap(kA).front().first == 108);
  CHECK(l.tap(kBracket).front().first == 126);
  for (int i = 0; i < 20; ++i) l.tap(kZ);
  CHECK(l.tap(kA).front().first == 0);
  CHECK(l.keys.first_note() == "C-1");
  std::vector<int> louder;
  for (int i = 0; i < 3; ++i) {
    l.tap(kV);
    louder.push_back(l.keys.velocity());
  }
  CHECK(louder == std::vector<int>{120, 127, 127});
  for (int i = 0; i < 20; ++i) l.tap(kC);
  CHECK(l.keys.velocity() == 1);
  CHECK(l.tap(kA).front() == std::pair{0, 1});
}

TEST_CASE("a key that is held ends its own note, whatever changes meanwhile") {
  Laptop l;
  l.keys.press(kA);
  l.keys.press(kA);
  l.keys.press(kA, true);
  CHECK(take(l.notes).notes == Notes{{60, 100}});
  l.quiet_tap(kX);
  l.keys.release(kA);
  CHECK(take(l.notes).notes == Notes{{60, 0}});
  l.quiet_tap(kZ);
  l.keys.press(kK);
  l.quiet_tap(kX);
  l.keys.press(kA);
  CHECK(take(l.notes).notes == Notes{{72, 100}});
  l.keys.release(kK);
  CHECK(take(l.notes).notes.empty());
  l.keys.release(kA);
  CHECK(take(l.notes).notes == Notes{{72, 0}});
}

TEST_CASE("turning off, losing the keys and a full queue leave no note hanging") {
  Laptop l;
  l.keys.press(kA);
  l.keys.press(kS);
  take(l.notes);
  l.keys.set_on(false);
  CHECK(take(l.notes).notes.size() == 2);
  CHECK_FALSE(l.keys.press(kA));
  CHECK(take(l.notes).notes.empty());
  l.keys.set_on(true);
  l.keys.press(kA);
  l.keys.release_all();
  CHECK(take(l.notes).notes == Notes{{60, 100}, {60, 0}});
  l.keys.press(kA, true);
  CHECK(take(l.notes).notes.empty());

  for (uint32_t i = 0; i < LiveNotes::kCapacity; ++i) l.notes.note_on(1, 100);
  l.notes.note_off(60);
  l.notes.note_on(61, 100);
  const Played full = take(l.notes);
  CHECK(full.notes.size() == LiveNotes::kCapacity);
  CHECK(full.release_all == 1);
  CHECK(l.tap(kA) == Notes{{60, 100}, {60, 0}});
}

TEST_CASE("notes played while no audio runs are not heard later") {
  Laptop l;
  l.notes.stop();
  l.keys.press(kA);
  l.notes.start();
  CHECK(take(l.notes).notes.empty());
  l.keys.release(kA);
  CHECK(take(l.notes).notes == Notes{{60, 0}});
}

TEST_CASE("live notes cross threads in order and every note ends") {
  LiveNotes notes;
  notes.start();
  std::atomic<bool> done{false};
  std::thread keys([&] {
    for (int i = 0; i < 200000; ++i) {
      notes.note_on(i % 128, 1 + i % 127);
      notes.note_off(i % 128);
    }
    done.store(true);
  });
  std::array<bool, 128> sounding{};
  int unknown = 0;
  const auto drain = [&] {
    notes.take(
        [&](LiveNote n) {
          if (n.velocity == 0 && !sounding[n.key]) ++unknown;
          sounding[n.key] = n.velocity > 0;
        },
        [&] { sounding.fill(false); });
  };
  while (!done.load()) drain();
  keys.join();
  drain();
  drain();
  CHECK(std::ranges::none_of(sounding, [](bool on) { return on; }));
}

TEST_CASE("Settings turns the keys on, and the header then shows the octave and nothing before") {
  LiveNotes notes;
  notes.start();
  LaptopKeys keys(notes, KeyCodes::Mac);
  WindowRig rig = standalone_rig();
  rig.app().set_note_keys(&keys);
  rig.settle();
  CHECK_FALSE(rig.has("topbar/keys"));
  rig.click("inspector/tabs_switcher/seg/2");
  CHECK(rig.has("settings/app/heading/audio"));
  rig.click("settings/app/laptop_keys/seg/1");
  CHECK(keys.on());
  REQUIRE(rig.has("topbar/keys"));
  CHECK(rig.rect("topbar/keys").h() <= rig.rect("topbar/bay").h());
  rig.click("topbar/keys");
  CHECK_MESSAGE(keys.on(), "the mark only shows");
  rig.click("settings/app/laptop_keys/seg/0");
  CHECK_FALSE(keys.on());
  CHECK_FALSE(rig.has("topbar/keys"));
}

TEST_CASE("a plugin has no laptop keys, neither in Settings nor in the header") {
  WindowRig plugin(1280, 800);
  plugin.click("inspector/tabs_switcher/seg/2");
  CHECK_FALSE(plugin.has("settings/app/laptop_keys/seg/1"));
  CHECK_FALSE(plugin.has("topbar/keys"));
}

TEST_CASE("Control+K turns the keys on and off, but not in a text field") {
  LiveNotes notes;
  notes.start();
  LaptopKeys keys(notes, KeyCodes::Mac);
  WindowRig rig = standalone_rig();
  rig.app().set_note_keys(&keys);
  rig.settle();
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_K);
  CHECK(keys.on());
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_K);
  CHECK_FALSE(keys.on());
  rig.tap(ImGuiKey_3);
  rig.settle();
  rig.click("preset/search");
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_K);
  CHECK_FALSE(keys.on());
}

TEST_CASE("Escape first closes what is open, then turns the keys off, then clears the selection") {
  LiveNotes notes;
  notes.start();
  LaptopKeys keys(notes, KeyCodes::Mac);
  WindowRig rig = standalone_rig();
  load_synth(rig);
  rig.app().set_note_keys(&keys);
  rig.select_module(id_of(rig, "vca"));
  keys.set_on(true);
  rig.tap(ImGuiKey_Tab);
  REQUIRE(rig.bay().add_module_modal_open());
  rig.tap(ImGuiKey_Escape);
  CHECK_FALSE(rig.bay().add_module_modal_open());
  CHECK(keys.on());
  REQUIRE(rig.ed().set_bypass(id_of(rig, "vca"), true));
  const std::filesystem::path taken = fresh_folder("laptop_keys") / "taken.json";
  std::ofstream(taken) << "{}";
  rig.app().set_file_path(taken.string());
  rig.app().request_save();
  rig.settle();
  REQUIRE(rig.app().file_question_open());
  rig.tap(ImGuiKey_Escape);
  CHECK_FALSE(rig.app().file_question_open());
  CHECK(keys.on());
  CHECK_FALSE(rig.bay().selected_modules().empty());
  rig.tap(ImGuiKey_Escape);
  CHECK_FALSE(keys.on());
  CHECK_FALSE(rig.bay().selected_modules().empty());
  rig.tap(ImGuiKey_Escape);
  CHECK(rig.bay().selected_modules().empty());
}

TEST_CASE("the header keeps its parts apart with the octave mark, in every width and scale") {
  LiveNotes notes;
  LaptopKeys keys(notes, KeyCodes::Mac);
  for (const int width : {900, 1280})
    for (const int scale : {75, 100, 150, 200})
      for (const bool on : {false, true}) {
        CAPTURE(width);
        CAPTURE(scale);
        CAPTURE(on);
        WindowRig rig = standalone_rig(width, 600);
        rig.app().set_note_keys(&keys);
        set_scale(rig, scale);
        keys.set_on(on);
        rig.app().show_toast("A MESSAGE THAT IS LONGER THAN THE SPACE BESIDE THE MARK");
        rig.settle();
        std::vector<std::string> names{"topbar/brand", "topbar/name", "topbar/bay"};
        CHECK(rig.has("topbar/keys") == on);
        if (on) names.push_back("topbar/keys");
        if (rig.has("topbar/toast")) names.push_back("topbar/toast");
        for (size_t i = 0; i < names.size(); ++i) {
          CAPTURE(names[i]);
          CHECK(inside(rig.rect(names[i]), rig.rect("topbar")));
          for (size_t j = i + 1; j < names.size(); ++j)
            CHECK_FALSE(overlaps(rig.rect(names[i]), rig.rect(names[j])));
        }
      }
}

TEST_CASE("Laptop Keys pictures") {
  LiveNotes notes;
  LaptopKeys keys(notes, KeyCodes::Mac);
  for (const ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark})
    for (const bool on : {false, true}) {
      WindowRig rig = standalone_rig(900, 600, 1.0f, mode, true);
      load_synth(rig);
      rig.app().set_note_keys(&keys);
      keys.set_on(on);
      rig.move(2.0f, 590.0f);
      rig.app().clear_toast();
      rig.settle();
      const std::string name =
          std::string("keys_") + (on ? "on_" : "off_") + (mode == ThemeMode::Light ? "light" : "dark");
      const auto result = pmo::gui::check_golden(rig.ui().image(), std::string(PMO_GOLDEN_DIR) + "/" + name + ".png",
                                                 std::string(PMO_EVIDENCE_DIR) + "/" + name + "_diff.png");
      CHECK_MESSAGE(result.ok, result.message);
    }
}
