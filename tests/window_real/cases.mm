// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include "rig.h"

#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <thread>

#import <objc/runtime.h>

@interface HostMenuTarget : NSObject
@property(nonatomic) int count;
@end

@implementation HostMenuTarget
- (void)chosen:(id)sender {
  ++self.count;
}
@end

namespace {

constexpr const char* kTwoModules = R"({"format":1,"settings":{"polyphony":4,"block_size":16,"seed":3},
"modules":[{"id":1,"type":"vca","pos":[40,40]},{"id":2,"type":"audio_out","pos":[40,300]}],"cables":[],"exposed":[]})";

constexpr const char* kLoneOutput = R"({"format":1,"settings":{"polyphony":4,"block_size":16,"seed":3},
"modules":[{"id":1,"type":"audio_out","pos":[270,300]}],"cables":[],"exposed":[]})";

constexpr const char* kOneControl = R"({"format":1,"settings":{"polyphony":4,"block_size":16,"seed":3},
"modules":[{"id":1,"type":"vca","pos":[40,40]},{"id":2,"type":"audio_out","pos":[40,300]}],"cables":[],
"exposed":[{"module":1,"param":"gain","label":"Gain","slot":0}]})";

constexpr NSEventModifierFlags kCmd = NSEventModifierFlagCommand;
constexpr NSEventModifierFlags kCtrl = NSEventModifierFlagControl;
constexpr NSEventModifierFlags kShift = NSEventModifierFlagShift;

std::string evidence(const std::string& name) {
  return std::string(PMO_WINDOW_OUT) + "/" + g_format + "-" + name + ".png";
}

bool fills(const Rig& rig) {
  const Area drawn = rig.window().drawn_frame(), content = rig.window().content_frame();
  return std::abs(drawn.x0 - content.x0) < 1 && std::abs(drawn.y0 - content.y0) < 1 &&
         std::abs(drawn.x1 - content.x1) < 1 && std::abs(drawn.y1 - content.y1) < 1;
}

double loudness(const Audio& audio) {
  double sum = 0;
  for (const float v : audio.left) sum += double(v) * double(v);
  return std::sqrt(sum / double(std::max<size_t>(1, audio.left.size())));
}

Area background(Rig& rig) {
  const Area box = rig.aim("patchbay/box/1");
  return {box.x1 + 8, box.y0, box.x1 + 24, box.y0 + 16};
}

void check_same_as_fresh(Rig& rig, const std::string& name) {
  const Shot now = rig.picture();
  write_png(now, evidence(name));
  CHECK_MESSAGE(fills(rig), name, ": the drawing does not fill the window");
  const double difference = changed(rig.layout()->picture, now);
  CHECK_MESSAGE(difference < 0.02, name, ": differs from a fresh window of this size by ", difference);
}

class Replaced {
 public:
  Replaced(Class owner, SEL name, id block) : method_(class_getInstanceMethod(owner, name)) {
    before_ = method_setImplementation(method_, imp_implementationWithBlock(block));
  }
  ~Replaced() { imp_removeBlock(method_setImplementation(method_, before_)); }
  Replaced(const Replaced&) = delete;
  Replaced& operator=(const Replaced&) = delete;

 private:
  Method method_;
  IMP before_;
};

NSMenuItem* menu_item(NSString* menu, NSString* title) {
  return [[[NSApp.mainMenu itemWithTitle:menu] submenu] itemWithTitle:title];
}

void choose(NSString* menu, NSString* title) {
  NSMenuItem* item = menu_item(menu, title);
  REQUIRE_MESSAGE((item != nil), std::string(title.UTF8String));
  [item.menu update];
  CHECK_MESSAGE(item.enabled, std::string(title.UTF8String));
  [item.menu performActionForItemAtIndex:[item.menu indexOfItem:item]];
  spin(0.12);
}

struct PatchFiles {
  std::filesystem::path folder = std::filesystem::path(std::getenv("PMO_SETTINGS_DIR")) / "patches";
  PatchFiles() {
    std::filesystem::create_directories(folder);
    nlohmann::json settings{{"format", 1}, {"storage_path", folder.string()}};
    std::ofstream(folder.parent_path() / "settings.json") << settings.dump();
  }
  void write(const std::string& name, const std::string& text) const { std::ofstream(folder / name) << text; }
  std::string text(const std::string& name) const {
    std::ifstream in(folder / name, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  }
  size_t modules(const std::string& name) const {
    std::ifstream in(folder / name);
    return nlohmann::json::parse(in)["modules"].size();
  }
};

void open_typed(Rig& rig, const std::string& name) {
  rig.mouse->key(@"3", 0x14);
  spin(0.1);
  rig.mouse->click(rig.aim_preset_bay("file/path"));
  rig.mouse->key(@"a", 0x00, kCmd);
  rig.mouse->type(name);
  rig.mouse->click(rig.aim_preset_bay("file/open"));
  spin(0.1);
  rig.mouse->key(@"2", 0x13);
  spin(0.1);
}

class NoFilePanel {
 public:
  NoFilePanel() { setenv("PMO_FILE_PANEL", "off", 1); }
  ~NoFilePanel() { unsetenv("PMO_FILE_PANEL"); }
  NoFilePanel(const NoFilePanel&) = delete;
  NoFilePanel& operator=(const NoFilePanel&) = delete;
};

void save_with_keys(Rig& rig) {
  rig.mouse->click(background(rig));
  rig.mouse->key(@"s", 0x01, kCtrl);
  spin(0.1);
}

void undo_from_the_canvas(Rig& rig) {
  rig.mouse->click(background(rig));
  rig.mouse->key(@"z", 0x06, kCtrl);
  spin(0.2);
}

void add_vca(Rig& rig) {
  rig.mouse->click(background(rig));
  rig.mouse->key(@"\t", 0x30);
  rig.mouse->type("vca");
  rig.mouse->key(@"\r", 0x24);
}

void quit_and_reopen(std::unique_ptr<Rig>& rig) {
  rig->close();
  const std::string state = rig->host->save();
  rig.reset();
  rig = std::make_unique<Rig>(state);
}

}

class HostMenu {
 public:
  HostMenu() : ours_(NSApp.mainMenu) {
    NSMenu* bar = [[NSMenu alloc] initWithTitle:@"Host"];
    [bar addItemWithTitle:@"App" action:nil keyEquivalent:@""].submenu = [[NSMenu alloc] initWithTitle:@"App"];
    NSMenuItem* top = [bar addItemWithTitle:@"Host" action:nil keyEquivalent:@""];
    top.submenu = [[NSMenu alloc] initWithTitle:@"Host"];
    for (NSString* key in @[ @"z", @"Z", @"y", @"c", @"x", @"v", @"d", @"a", @"s", @"S", @"o", @"n", @"p", @"1", @"2", @"3" ])
      for (const NSEventModifierFlags held : {kCmd, kCtrl}) {
        NSMenuItem* item = [top.submenu addItemWithTitle:key action:@selector(chosen:) keyEquivalent:key];
        item.target = target_;
        item.keyEquivalentModifierMask = held;
      }
    NSApp.mainMenu = bar;
  }
  ~HostMenu() { NSApp.mainMenu = ours_; }
  HostMenu(const HostMenu&) = delete;
  HostMenu& operator=(const HostMenu&) = delete;
  int taken() {
    const int count = target_.count;
    target_.count = 0;
    return count;
  }

 private:
  NSMenu* ours_;
  HostMenuTarget* target_ = [HostMenuTarget new];
};

void chords_act_once(Rig& rig, HostMenu& menu, NSEventModifierFlags held) {
  rig.mouse->click(background(rig));
  rig.mouse->key(@"p", 0x23, held);
  CHECK(menu.taken() == 1);
  rig.mouse->key(@"a", 0x00, held);
  rig.mouse->key(@"d", 0x02, held);
  CHECK(rig.modules() == 4);
  rig.mouse->key(@"z", 0x06, held);
  CHECK(rig.modules() == 2);
  rig.mouse->key(@"y", 0x10, held);
  CHECK(rig.modules() == 4);
  rig.mouse->key(@"z", 0x06, held);
  rig.mouse->key(@"a", 0x00, held);
  rig.mouse->key(@"x", 0x07, held);
  CHECK(rig.modules() == 0);
  rig.mouse->key(@"v", 0x09, held);
  CHECK(rig.modules() == 2);
  rig.mouse->key(@"c", 0x08, held);
  rig.mouse->key(@"s", 0x01, held);
  rig.mouse->key(@"S", 0x01, held | kShift);
  rig.mouse->key(@"o", 0x1f, held);
  CHECK(rig.modules() == 2);
  rig.mouse->key(@"\x1b", 0x35);
  rig.mouse->key(@"2", 0x13);
  rig.mouse->click(background(rig));
  for (int i = 0; i < 6; ++i) rig.mouse->key(@"z", 0x06, held);
  CHECK(rig.modules() == 2);
  rig.mouse->key(@"Z", 0x06, held | kShift);
  CHECK(rig.modules() == 0);
  [rig.native() makeFirstResponder:nil];
  rig.mouse->key(@"z", 0x06, held);
  CHECK(rig.modules() == 2);
  rig.mouse->key(@"n", 0x2d, held);
  CHECK(rig.modules() == 0);
  rig.mouse->key(@"z", 0x06, held);
  CHECK(rig.modules() == 2);
  CHECK(menu.taken() == 0);
}

TEST_CASE("our Control chords act once and never reach the host's menu" * doctest::test_suite("keys")) {
  Rig rig(kTwoModules);
  HostMenu menu;
  chords_act_once(rig, menu, kCtrl);
}

TEST_CASE("the standalone takes the same chords with Command" * doctest::test_suite("keys")) {
  if (g_format != "standalone") return;
  Rig rig(kTwoModules);
  HostMenu menu;
  chords_act_once(rig, menu, kCmd);
}

TEST_CASE("every Command chord in a plugin goes to the host" * doctest::test_suite("keys")) {
  if (g_format == "standalone") return;
  Rig rig(kTwoModules);
  HostMenu menu;
  rig.mouse->click(background(rig));
  rig.mouse->key(@"a", 0x00);
  const std::string before = rig.host->save();
  const std::pair<NSString*, unsigned short> keys[] = {{@"z", 0x06}, {@"y", 0x10}, {@"c", 0x08}, {@"x", 0x07},
                                                       {@"v", 0x09}, {@"d", 0x02}, {@"a", 0x00}, {@"s", 0x01},
                                                       {@"o", 0x1f}, {@"n", 0x2d}, {@"p", 0x23}, {@"1", 0x12}, {@"3", 0x14}};
  for (const auto& [text, code] : keys) {
    rig.mouse->key(text, code, kCmd);
    CHECK_MESSAGE(menu.taken() == 1, std::string(text.UTF8String));
  }
  rig.mouse->key(@"Z", 0x06, kCmd | kShift);
  rig.mouse->key(@"S", 0x01, kCmd | kShift);
  CHECK(menu.taken() == 2);
  __block int left_over = 0;
  const Replaced window_keys(NSWindow.class, @selector(keyDown:), ^(id, NSEvent*) { ++left_over; });
  rig.mouse->key(@"j", 0x26, kCmd);
  CHECK_MESSAGE(left_over == 1, "a chord no menu takes goes up to the host's window");
  rig.mouse->key(@"j", 0x26);
  CHECK(left_over == 1);
  CHECK(rig.host->save() == before);
}

TEST_CASE("while a text field is edited, five Command chords act on its text" * doctest::test_suite("keys")) {
  if (g_format == "standalone") return;
  Rig rig(kTwoModules);
  HostMenu menu;
  rig.mouse->click(background(rig));
  rig.mouse->key(@"\t", 0x30);
  rig.mouse->type("vca");
  rig.mouse->key(@"a", 0x00, kCmd);
  rig.mouse->key(@"x", 0x07, kCmd);
  rig.mouse->key(@"v", 0x09, kCmd);
  rig.mouse->key(@"a", 0x00, kCmd);
  rig.mouse->key(@"c", 0x08, kCmd);
  rig.mouse->type("noise");
  rig.mouse->key(@"a", 0x00, kCmd);
  rig.mouse->key(@"v", 0x09, kCmd);
  CHECK(menu.taken() == 0);
  rig.mouse->key(@"s", 0x01, kCmd);
  rig.mouse->key(@"o", 0x1f, kCmd);
  rig.mouse->key(@"d", 0x02, kCmd);
  CHECK(menu.taken() == 3);
  rig.mouse->key(@"\r", 0x24);
  const auto modules = rig.state()["modules"];
  REQUIRE(modules.size() == 3);
  CHECK(modules[2]["type"] == "vca");
}

TEST_CASE("Shift+Command+Z redoes in the edited text field and nowhere else" * doctest::test_suite("keys")) {
  if (g_format == "standalone") return;
  Rig rig(kTwoModules);
  HostMenu menu;
  rig.mouse->click(background(rig));
  rig.mouse->key(@"\t", 0x30);
  rig.mouse->type("vcaz");
  rig.mouse->key(@"\x7f", 0x33);
  rig.mouse->key(@"z", 0x06, kCmd);
  rig.mouse->key(@"Z", 0x06, kCmd | kShift);
  CHECK(menu.taken() == 0);
  rig.mouse->key(@"\r", 0x24);
  REQUIRE(rig.modules() == 3);
  CHECK(rig.state()["modules"][2]["type"] == "vca");
  rig.mouse->key(@"Z", 0x06, kCmd | kShift);
  CHECK(menu.taken() == 1);
}

TEST_CASE("the host may close our window while it takes a Command chord" * doctest::test_suite("keys")) {
  if (g_format == "standalone") return;
  Rig rig(kTwoModules);
  for (int i = 0; i < 4; ++i) {
    __block int closed = 0;
    Rig* opened = &rig;
    {
      const Replaced window_keys(NSWindow.class, @selector(keyDown:), ^(id, NSEvent*) {
        ++closed;
        opened->host->close();
      });
      rig.mouse->key(@"j", 0x26, kCmd);
    }
    CHECK(closed == 1);
    rig.close();
    rig.open();
    CHECK(fills(rig));
  }
}

TEST_CASE("New stands before Open in the standalone's File menu and leaves with the window" *
          doctest::test_suite("keys")) {
  if (g_format != "standalone") return;
  Rig rig(kTwoModules);
  rig.mouse->click(background(rig));
  NSMenu* file = [NSApp.mainMenu itemWithTitle:@"File"].submenu;
  REQUIRE((file != nil));
  const NSInteger at = [file indexOfItemWithTitle:@"New"];
  REQUIRE(at >= 0);
  CHECK([[file itemAtIndex:at + 1].title hasPrefix:@"Open"]);
  choose(@"File", @"New");
  CHECK(rig.modules() == 0);
  choose(@"Edit", @"Undo");
  CHECK(rig.modules() == 2);
  rig.mouse->click(background(rig));
  rig.mouse->key(@"\t", 0x30);
  rig.mouse->type("noise");
  choose(@"File", @"New");
  CHECK(rig.modules() == 0);
  rig.mouse->key(@"\x1b", 0x35);
  choose(@"Edit", @"Undo");
  CHECK(rig.modules() == 2);
  rig.close();
  CHECK([file indexOfItemWithTitle:@"New"] == -1);
  rig.open();
}

TEST_CASE("the standalone's Edit and View menus" * doctest::test_suite("keys")) {
  if (g_format != "standalone") return;
  Rig rig(kTwoModules);
  rig.mouse->click(background(rig));
  choose(@"Edit", @"Select All");
  choose(@"Edit", @"Duplicate");
  CHECK(rig.modules() == 4);
  choose(@"Edit", @"Undo");
  CHECK(rig.modules() == 2);
  choose(@"Edit", @"Redo");
  CHECK(rig.modules() == 4);
  choose(@"Edit", @"Undo");
  choose(@"Edit", @"Select All");
  choose(@"Edit", @"Copy");
  choose(@"Edit", @"Paste");
  CHECK(rig.modules() == 4);
  choose(@"Edit", @"Cut");
  CHECK(rig.modules() == 2);
  rig.mouse->key(@"z", 0x06, kCmd);
  CHECK(rig.modules() == 4);

  rig.mouse->click(background(rig));
  rig.mouse->key(@"\t", 0x30);
  rig.mouse->type("noise");
  choose(@"Edit", @"Undo");
  CHECK(rig.modules() == 4);
  choose(@"Edit", @"Select All");
  rig.mouse->type("vca");
  rig.mouse->key(@"\r", 0x24);
  const auto modules = rig.state()["modules"];
  REQUIRE(modules.size() == 5);
  CHECK(modules[4]["type"] == "vca");

  __block int toggled = 0;
  const Replaced full_screen(NSWindow.class, @selector(toggleFullScreen:), ^(id, id) { ++toggled; });
  choose(@"View", @"Enter Full Screen");
  CHECK(toggled == 1);
  rig.mouse->key(@"f", 0x03, kCmd | kCtrl);
  CHECK(toggled == 2);
  rig.close();
  CHECK(([NSApp.mainMenu itemWithTitle:@"Edit"] == nil));
  rig.open();
  CHECK((menu_item(@"Edit", @"Undo") != nil));
  CHECK((menu_item(@"View", @"Enter Full Screen") != nil));
}

TEST_CASE("laptop keys play notes in the standalone and none hangs" * doctest::test_suite("keys")) {
  std::ifstream pad(std::string(PMO_GALLERY_DIR) + "/subtractive_pad/patch.json");
  const std::string patch{std::istreambuf_iterator<char>(pad), std::istreambuf_iterator<char>()};
  Rig rig(patch);
  const size_t modules = rig.modules();
  const std::string before = rig.host->save();
  rig.host->processing(true);
  if (g_format != "standalone") {
    rig.mouse->key(@"k", 0x28, kCtrl);
    rig.mouse->hold(@"q", 0x00);
    CHECK(loudness(rig.host->listen(24000)) == 0.0);
    rig.mouse->let_go(@"q", 0x00);
    return;
  }
  const auto sounds = [&] { return loudness(rig.host->listen(24000)) > 0.001; };
  const auto ends = [&] {
    rig.host->listen(48000 * 8);
    return loudness(rig.host->listen(4800)) < 0.0001;
  };
  rig.mouse->hold(@"z", 0x06);
  rig.mouse->let_go(@"z", 0x06);
  CHECK_FALSE(sounds());
  rig.mouse->click(rig.aim("inspector/tabs_switcher/seg/2"));
  rig.mouse->click(rig.aim_settings("settings/app/laptop_keys/seg/1"));
  write_png(rig.picture(), evidence("laptop-keys"));

  rig.mouse->hold(@"q", 0x00);
  CHECK_MESSAGE(sounds(), "a French keyboard's Q sits where A is");
  rig.mouse->let_go(@"q", 0x00);
  CHECK_MESSAGE(ends(), "release");

  rig.mouse->hold(@"a", 0x00);
  CHECK(sounds());
  pretend_key(nil);
  spin(0.1);
  CHECK_MESSAGE(ends(), "the window loses the keys");
  pretend_key(rig.native());
  spin(0.1);
  rig.mouse->let_go(@"a", 0x00);

  rig.mouse->hold(@"s", 0x01);
  CHECK(sounds());
  rig.mouse->key(@"\x1b", 0x35);
  CHECK_MESSAGE(ends(), "Escape");
  rig.mouse->let_go(@"s", 0x01);
  rig.mouse->hold(@"s", 0x01);
  CHECK_FALSE(sounds());
  rig.mouse->let_go(@"s", 0x01);

  rig.mouse->key(@"k", 0x28, kCtrl);
  rig.mouse->hold(@"d", 0x02);
  CHECK(sounds());
  rig.mouse->key(@"k", 0x28, kCtrl);
  rig.mouse->let_go(@"d", 0x02);
  CHECK_MESSAGE(ends(), "Control+K");
  CHECK(rig.host->save() == before);

  rig.mouse->key(@"k", 0x28, kCtrl);
  rig.mouse->click(50, 110);
  rig.mouse->key(@"\t", 0x30);
  rig.mouse->type("vca");
  CHECK_FALSE_MESSAGE(sounds(), "a text field takes the keys");
  rig.mouse->key(@"\r", 0x24);
  CHECK(rig.modules() == modules + 1);

  rig.mouse->hold(@"f", 0x03);
  CHECK(sounds());
  rig.close();
  CHECK_MESSAGE(ends(), "the window closes");
}

TEST_CASE("a key that was already held when it reached us does nothing" * doctest::test_suite("keys")) {
  const PatchFiles files;
  files.write("one.json", kTwoModules);
  files.write("two.json", kLoneOutput);
  Rig rig;
  open_typed(rig, "one.json");
  REQUIRE(rig.modules() == 2);
  rig.mouse->click(background(rig));
  rig.mouse->key(@"a", 0x00);
  rig.mouse->key(@"c", 0x08, kCtrl);
  rig.mouse->repeat(@"v", 0x09, kCtrl);
  CHECK_MESSAGE(rig.modules() == 2, "Control+V");
  rig.mouse->key(@"\t", 0x30);
  rig.mouse->repeat(@"x", 0x07);
  rig.mouse->type("vca");
  rig.mouse->key(@"\r", 0x24);
  CHECK_MESSAGE(rig.modules() == 3, "text");
  open_typed(rig, "two.json");
  rig.mouse->repeat(@"\r", 0x24);
  CHECK_MESSAGE(files.modules("one.json") == 2, "a load wrote a file");
  CHECK(rig.modules() == 1);
  undo_from_the_canvas(rig);
  CHECK(rig.modules() == 3);
  rig.mouse->key(@"\t", 0x30);
  rig.mouse->type("vca");
  rig.mouse->repeat(@"\r", 0x24);
  CHECK_MESSAGE(rig.modules() == 3, "an Enter held from before adds nothing");
  rig.mouse->key(@"\r", 0x24);
  CHECK_MESSAGE(rig.modules() == 4, "a new Enter still answers");
}

TEST_CASE("no code outside REAPER takes our view for a text view" * doctest::test_suite("keys")) {
  const Replaced host_name(NSBundle.class, @selector(bundleIdentifier), ^NSString*(NSBundle* bundle) {
    return bundle == NSBundle.mainBundle ? @"com.cockos.reaper" : [bundle objectForInfoDictionaryKey:@"CFBundleIdentifier"];
  });
  Rig rig(kTwoModules);
  const auto text_view_above = [&] {
    for (NSView* v = static_cast<NSView*>(rig.window().window().firstResponder);
         v != nil && v != rig.window().window().contentView; v = v.superview)
      if ([v isKindOfClass:NSTextView.class] || [v isKindOfClass:NSText.class]) return true;
    return false;
  };
  rig.mouse->click(background(rig));
  CHECK_FALSE(text_view_above());
  rig.mouse->key(@"\t", 0x30);
  spin(0.1);
  CHECK_FALSE_MESSAGE(text_view_above(), "while a field is edited");
  rig.mouse->type("vca");
  rig.mouse->key(@"\r", 0x24);
  CHECK(rig.modules() == 3);
}

TEST_CASE("every edit gives the host one undo point" * doctest::test_suite("windows")) {
  const Replaced host_name(NSBundle.class, @selector(bundleIdentifier), ^NSString*(NSBundle* bundle) {
    return bundle == NSBundle.mainBundle ? @"com.cockos.reaper" : [bundle objectForInfoDictionaryKey:@"CFBundleIdentifier"];
  });
  Rig rig(kTwoModules);
  spin(0.3);
  int before = rig.host->edits_announced();
  spin(0.3);
  CHECK(rig.host->edits_announced() == before);
  const auto one_more = [&](const char* what) {
    spin(0.3);
    CHECK_MESSAGE(rig.host->edits_announced() == before + 1, std::string(what));
    before = rig.host->edits_announced();
  };
  add_vca(rig);
  CHECK(rig.modules() == 3);
  one_more("add");
  rig.mouse->key(@"z", 0x06, kCtrl);
  CHECK(rig.modules() == 2);
  one_more("undo");
  const Area header = rig.aim("patchbay/box/2/header");
  const auto place = rig.state()["modules"][1]["pos"];
  rig.mouse->move(header.cx(), header.cy());
  spin(0.05);
  rig.mouse->down(header.cx(), header.cy());
  spin(0.05);
  for (int i = 1; i <= 20; ++i) {
    rig.mouse->drag(header.cx() + 6 * i, header.cy());
    spin(0.03);
  }
  rig.mouse->up(header.cx() + 120, header.cy());
  one_more("drag");
  CHECK(rig.state()["modules"][1]["pos"] != place);
  rig.host->load(kLoneOutput);
  spin(0.3);
  CHECK(rig.host->edits_announced() == before);
}

TEST_CASE("the standalone finds its file again after quitting" * doctest::test_suite("files")) {
  if (g_format != "standalone") return;
  const PatchFiles files;
  files.write("one.json", kTwoModules);
  files.write("two.json", kLoneOutput);
  auto rig = std::make_unique<Rig>();
  open_typed(*rig, "one.json");
  REQUIRE(rig->modules() == 2);
  add_vca(*rig);
  REQUIRE(rig->modules() == 3);
  quit_and_reopen(rig);
  write_png(rig->picture(), evidence("reopened-unsaved"));
  CHECK(rig->modules() == 3);
  open_typed(*rig, "two.json");
  CHECK_MESSAGE(rig->modules() == 1, "a question stood in the way");
  undo_from_the_canvas(*rig);
  CHECK_MESSAGE(rig->modules() == 3, "undo brings the changed Patch back");
  quit_and_reopen(rig);
  rig->mouse->click(background(*rig));
  rig->mouse->key(@"s", 0x01, kCtrl);
  spin(0.1);
  CHECK(files.modules("one.json") == 3);
  CHECK(files.modules("two.json") == 1);
  quit_and_reopen(rig);
  write_png(rig->picture(), evidence("reopened-saved"));
  open_typed(*rig, "two.json");
  CHECK_MESSAGE(rig->modules() == 1, "a saved Patch asked for nothing to be saved");
}

TEST_CASE("the standalone keeps the Patch when its file is gone" * doctest::test_suite("files")) {
  if (g_format != "standalone") return;
  const NoFilePanel no_panel;
  const PatchFiles files;
  files.write("one.json", kTwoModules);
  files.write("two.json", kLoneOutput);
  auto rig = std::make_unique<Rig>();
  open_typed(*rig, "one.json");
  REQUIRE(rig->modules() == 2);
  std::filesystem::remove(files.folder / "one.json");
  quit_and_reopen(rig);
  write_png(rig->picture(), evidence("file-gone"));
  CHECK(rig->modules() == 2);
  rig->mouse->click(background(*rig));
  rig->mouse->key(@"s", 0x01, kCtrl);
  CHECK_FALSE(std::filesystem::exists(files.folder / "one.json"));
  quit_and_reopen(rig);
  open_typed(*rig, "two.json");
  CHECK(rig->modules() == 1);
  undo_from_the_canvas(*rig);
  CHECK(rig->modules() == 2);
  CHECK_FALSE(std::filesystem::exists(files.folder / "one.json"));
}

TEST_CASE("the latency answers another thread while the instance is locked" * doctest::test_suite("audio")) {
  Rig rig(kTwoModules);
  CHECK(rig.host->latency_answers_while_locked());
}

TEST_CASE("a Patch from the host is not saved over the opened file" * doctest::test_suite("files")) {
  if (g_format == "standalone") return;
  const PatchFiles files;
  const NoFilePanel no_panel;
  for (const bool window_open : {true, false}) {
    CAPTURE(window_open);
    files.write("one.json", kTwoModules);
    Rig rig;
    open_typed(rig, "one.json");
    REQUIRE(rig.modules() == 2);
    save_with_keys(rig);
    const std::string saved = files.text("one.json");
    REQUIRE(saved != kTwoModules);
    const std::string own_state = rig.host->save();
    nlohmann::json turned;
    if (!window_open) rig.close();
    rig.host->load(own_state);
    spin(0.1);
    if (!window_open) rig.open();
    add_vca(rig);
    save_with_keys(rig);
    CHECK_MESSAGE(files.modules("one.json") == 3, "the host loaded what the file holds");
    const std::string saved_again = files.text("one.json");
    turned = nlohmann::json::parse(rig.host->save());
    turned["modules"][0]["params"]["gain"] = -12.0;
    if (!window_open) rig.close();
    rig.host->load(turned.dump());
    spin(0.1);
    if (!window_open) rig.open();
    save_with_keys(rig);
    CHECK_MESSAGE(files.text("one.json") == saved_again, "the host's Patch replaced the file");
  }
}

TEST_CASE("a file replaces a Patch from the host, and undo brings it back" * doctest::test_suite("files")) {
  if (g_format == "standalone") return;
  const PatchFiles files;
  files.write("two.json", kLoneOutput);
  Rig rig;
  rig.close();
  rig.host->load(kTwoModules);
  rig.open();
  open_typed(rig, "two.json");
  CHECK(rig.modules() == 1);
  undo_from_the_canvas(rig);
  CHECK(rig.modules() == 2);
  save_with_keys(rig);
  CHECK(files.modules("two.json") == 1);
}

TEST_CASE("the host's undo of a load brings back the Patch with its file" * doctest::test_suite("files")) {
  if (g_format == "standalone") return;
  const PatchFiles files;
  const NoFilePanel no_panel;
  for (const bool window_open : {true, false}) {
    CAPTURE(window_open);
    files.write("one.json", kTwoModules);
    files.write("two.json", kLoneOutput);
    const std::string two = files.text("two.json");
    Rig rig;
    open_typed(rig, "one.json");
    add_vca(rig);
    const std::string work = rig.host->save();
    open_typed(rig, "two.json");
    REQUIRE(rig.modules() == 1);
    const std::string loaded = rig.host->save();
    if (!window_open) rig.close();
    rig.host->load(work);
    spin(0.1);
    if (!window_open) rig.open();
    REQUIRE(rig.modules() == 3);
    save_with_keys(rig);
    CHECK(files.modules("one.json") == 3);
    CHECK(files.text("two.json") == two);
    rig.host->load(loaded);
    spin(0.1);
    CHECK(rig.modules() == 1);
    add_vca(rig);
    save_with_keys(rig);
    CHECK(files.modules("one.json") == 3);
    CHECK(files.modules("two.json") == 2);
  }
}

TEST_CASE("after a host undo, Save never writes to another file with the same Patch" * doctest::test_suite("files")) {
  if (g_format == "standalone") return;
  const PatchFiles files;
  const NoFilePanel no_panel;
  files.write("one.json", kTwoModules);
  files.write("two.json", kTwoModules);
  const std::string one = files.text("one.json"), two = files.text("two.json");
  Rig rig;
  open_typed(rig, "one.json");
  const std::string opened = rig.host->save();
  open_typed(rig, "two.json");
  REQUIRE(rig.host->save() == opened);
  add_vca(rig);
  REQUIRE(rig.modules() == 3);
  rig.host->save();
  rig.host->load(opened);
  spin(0.1);
  REQUIRE(rig.modules() == 2);
  add_vca(rig);
  save_with_keys(rig);
  CHECK(files.text("one.json") == one);
  CHECK(files.text("two.json") == two);
}

TEST_CASE("recalling a state that two open files gave names neither file" * doctest::test_suite("files")) {
  if (g_format == "standalone") return;
  const PatchFiles files;
  const NoFilePanel no_panel;
  files.write("one.json", kTwoModules);
  files.write("two.json", kTwoModules);
  const std::string one = files.text("one.json"), two = files.text("two.json");
  Rig rig;
  open_typed(rig, "one.json");
  const std::string opened = rig.host->save();
  open_typed(rig, "two.json");
  REQUIRE(rig.host->save() == opened);
  rig.host->load(opened);
  spin(0.1);
  add_vca(rig);
  REQUIRE(rig.modules() == 3);
  save_with_keys(rig);
  CHECK(files.text("one.json") == one);
  CHECK(files.text("two.json") == two);
}

TEST_CASE("the file stays known when only the window closes" * doctest::test_suite("files")) {
  const PatchFiles files;
  files.write("one.json", kTwoModules);
  files.write("two.json", kLoneOutput);
  Rig rig;
  open_typed(rig, "one.json");
  REQUIRE(rig.modules() == 2);
  add_vca(rig);
  rig.close();
  rig.open();
  open_typed(rig, "two.json");
  CHECK(rig.modules() == 1);
  undo_from_the_canvas(rig);
  CHECK(rig.modules() == 3);
  rig.close();
  rig.open();
  rig.mouse->click(background(rig));
  rig.mouse->key(@"s", 0x01, kCtrl);
  spin(0.1);
  CHECK(files.modules("one.json") == 3);
}

TEST_CASE("the view stays while the host steps through edits of one Patch" * doctest::test_suite("windows")) {
  Rig rig(kTwoModules);
  const Area box = rig.aim("patchbay/box/1");
  rig.mouse->wheel(box.cx(), box.cy(), 3, kCmd);
  spin(0.2);
  const std::string two = rig.host->save();
  const Shot zoomed = rig.picture();
  const Area seen = box.grown(20);
  const auto moved = [&] { return changed(zoomed, rig.picture(), seen); };
  add_vca(rig);
  REQUIRE(rig.modules() == 3);
  const std::string three = rig.host->save();
  rig.host->load(two);
  spin(0.2);
  CHECK(rig.modules() == 2);
  CHECK_MESSAGE(moved() < 0.02, "host undo");
  rig.host->load(three);
  spin(0.2);
  CHECK_MESSAGE(moved() < 0.02, "host redo");
  rig.host->load(two);
  add_vca(rig);
  rig.mouse->key(@"z", 0x06, kCtrl);
  spin(0.2);
  CHECK(rig.modules() == 2);
  CHECK_MESSAGE(moved() < 0.02, "our own undo");
  rig.host->load(kLoneOutput);
  spin(0.2);
  check_same_as_fresh(rig, "other-host-patch");
  rig.host->load(two);
  spin(0.2);
  check_same_as_fresh(rig, "back-to-the-first-patch");
}

TEST_CASE("Cmd and the wheel zoom around the pointer" * doctest::test_suite("pointer")) {
  Rig rig(kTwoModules);
  const Area box = rig.aim("patchbay/box/1");
  const Shot before = rig.picture();
  rig.mouse->wheel(box.cx(), box.cy(), 2, kCmd);
  const Shot after = rig.picture();
  write_png(after, evidence("cmd-wheel"));
  double best = 0, least = 2;
  for (double factor = 0.70; factor < 1.60; factor += 0.02) {
    const double mismatch = scaled_mismatch(before, after, box, box.cx(), box.cy(), factor);
    if (mismatch < least) {
      least = mismatch;
      best = factor;
    }
  }
  CHECK_MESSAGE(best > 1.05, "zoom factor seen in the picture: ", best);
  CHECK_MESSAGE(least < 0.03, "the point under the pointer moved, mismatch ", least);
}

TEST_CASE("opens filled, at 1280x800, no smaller than 900x600" * doctest::test_suite("size")) {
  Rig rig;
  write_png(rig.picture(), evidence("open"));
  CHECK(fills(rig));
  CHECK(rig.mouse->frames() > 0);
  CHECK(rig.size().w == 1280);
  CHECK(rig.size().h == 800);
  if (g_format != "auv2") {
    const ViewSize least = rig.host->allowed({200, 100});
    CHECK(least.w == 900);
    CHECK(least.h == 600);
  }
}

TEST_CASE("redraws after a click and after plain keys" * doctest::test_suite("keys")) {
  Rig rig;
  const Area handle = rig.aim("inspector/handle");
  const Shot open = rig.picture();
  rig.mouse->click(handle);
  const Shot closed = rig.picture();
  write_png(closed, evidence("clicked"));
  CHECK(changed(open, closed) > 0.02);
  rig.mouse->key(@"n", 0x2d);
  const Shot reopened = rig.picture();
  CHECK(changed(closed, reopened) > 0.02);
  rig.mouse->key(@"1", 0x12);
  const Shot control = rig.picture();
  CHECK(changed(reopened, control) > 0.02);
  rig.mouse->key(@"2", 0x13);
  CHECK(changed(control, rig.picture()) > 0.02);
}

TEST_CASE("follows the window up, down, zoomed and at full screen size" * doctest::test_suite("size")) {
  Rig rig(kTwoModules);
  rig.resize(1400, 860);
  check_same_as_fresh(rig, "resize-up");
  rig.resize(960, 640);
  check_same_as_fresh(rig, "resize-down");
  const NSSize screen = NSScreen.mainScreen.frame.size;
  rig.resize(uint32_t(screen.width), uint32_t(screen.height));
  check_same_as_fresh(rig, "full-screen-size");
  rig.resize(1100, 700);
  check_same_as_fresh(rig, "resize-back");
  [rig.native() zoom:nil];
  rig.follow_window();
  CHECK(rig.size().w > 1100);
  const bool zoomed = fills(rig);
  [rig.native() zoom:nil];
  rig.follow_window();
  CHECK(zoomed);
  CHECK(fills(rig));
}

TEST_CASE("follows a drag of the window corner step by step" * doctest::test_suite("size")) {
  Rig rig(kTwoModules);
  int filled = 0;
  for (int i = 1; i <= 20; ++i) {
    const NSSize next = NSMakeSize(1000 + 12 * i, 660 + 6 * i);
    [rig.native() setFrame:[rig.native() frameRectForContentRect:hidden_frame(next, 0)] display:YES];
    rig.host->window_resized(uint32_t(next.width), uint32_t(next.height));
    spin(0.016);
    if (fills(rig)) ++filled;
  }
  CHECK(filled == 20);
  rig.mouse->settle();
  check_same_as_fresh(rig, "dragged-corner");
}

TEST_CASE("clicks land on the right control after resizing" * doctest::test_suite("size")) {
  Rig rig(kTwoModules);
  rig.resize(1360, 840);
  const Area handle = rig.aim("inspector/handle");
  const Shot before = rig.picture();
  rig.mouse->click(handle);
  const Shot after = rig.picture();
  write_png(after, evidence("click-after-resize"));
  CHECK(changed(before, after, {handle.x1 + 4, handle.y0 - 60, before.w / before.scale - 4, handle.y1 + 60}) > 0.05);
  rig.mouse->click(rig.aim("patchbay/box/2/header"));
  rig.mouse->key(@"\x7f", 0x33);
  CHECK(rig.modules() == 1);
  CHECK(rig.state()["modules"][0]["type"] == "vca");
}

TEST_CASE("Control shortcuts copy, paste and undo twice" * doctest::test_suite("keys")) {
  Rig rig(kTwoModules);
  rig.mouse->key(@"a", 0x00);
  rig.mouse->key(@"c", 0x08, kCtrl);
  rig.mouse->key(@"v", 0x09, kCtrl);
  CHECK(rig.modules() == 4);
  rig.mouse->key(@"v", 0x09, kCtrl);
  CHECK(rig.modules() == 6);
  rig.mouse->key(@"z", 0x06, kCtrl);
  CHECK(rig.modules() == 4);
  rig.mouse->key(@"z", 0x06, kCtrl);
  CHECK(rig.modules() == 2);
}

TEST_CASE("Control+Shift+Z brings an undone paste back" * doctest::test_suite("keys")) {
  Rig rig(kTwoModules);
  rig.mouse->key(@"a", 0x00);
  rig.mouse->key(@"c", 0x08, kCtrl);
  rig.mouse->key(@"v", 0x09, kCtrl);
  rig.mouse->key(@"z", 0x06, kCtrl);
  CHECK(rig.modules() == 2);
  rig.mouse->key(@"Z", 0x06, kCtrl | kShift);
  CHECK(rig.modules() == 4);
}

TEST_CASE("Shift and Ctrl shortcuts" * doctest::test_suite("keys")) {
  Rig rig(kTwoModules);
  rig.mouse->key(@"a", 0x00);
  rig.mouse->key(@"D", 0x02, kShift);
  CHECK(rig.modules() == 4);
  rig.mouse->key(@"z", 0x06, kCtrl);
  CHECK(rig.modules() == 2);
  rig.mouse->key(@"y", 0x10, kCtrl);
  CHECK(rig.modules() == 4);
}

TEST_CASE("typing adds a Module and Cmd+A replaces the text" * doctest::test_suite("keys")) {
  Rig rig(kTwoModules);
  const Area empty = background(rig);
  rig.mouse->click(empty);
  rig.mouse->key(@"\t", 0x30);
  rig.mouse->type("noise");
  write_png(rig.picture(), evidence("typed"));
  rig.mouse->key(@"a", 0x00, kCmd);
  rig.mouse->type("vca");
  rig.mouse->key(@"\r", 0x24);
  const auto modules = rig.state()["modules"];
  REQUIRE(modules.size() == 3);
  CHECK(modules[2]["type"] == "vca");
}

TEST_CASE("a swipe moves the canvas as far as the fingers, in their direction" * doctest::test_suite("pointer")) {
  Rig rig(kTwoModules);
  const Area box = rig.aim("patchbay/box/1");
  const Area spot = background(rig);
  const Shot before = rig.picture();
  rig.mouse->swipe(spot.cx(), spot.cy(), 60, 40, 10);
  const Shot after = rig.picture();
  write_png(after, evidence("swipe"));
  double best = 0, least = 2;
  for (double times = -3; times <= 3.01; times += 0.05) {
    const double mismatch = moved_mismatch(before, after, box, 60 * times, 40 * times);
    if (mismatch < least) {
      least = mismatch;
      best = times;
    }
  }
  const double right = moved_mismatch(before, after, box, 60, 40);
  CHECK_MESSAGE(right < 0.05, "expected 1 times the finger travel, the picture shows ", best, " times");
  CHECK(moved_mismatch(before, after, box, -60, 40) > 0.1);
}

TEST_CASE("a pinch zooms around the fingers" * doctest::test_suite("pointer")) {
  Rig rig(kTwoModules);
  const Area box = rig.aim("patchbay/box/1");
  const Shot before = rig.picture();
  rig.mouse->pinch(box.cx(), box.cy(), 0.25, 8);
  const Shot after = rig.picture();
  write_png(after, evidence("pinch"));
  double best = 0, least = 2;
  for (double factor = 0.70; factor < 1.60; factor += 0.02) {
    const double mismatch = scaled_mismatch(before, after, box, box.cx(), box.cy(), factor);
    if (mismatch < least) {
      least = mismatch;
      best = factor;
    }
  }
  CHECK_MESSAGE(best > 1.18, "zoom factor seen in the picture: ", best);
  CHECK_MESSAGE(best < 1.38, "zoom factor seen in the picture: ", best);
}

TEST_CASE("a press and release between two frames is a click" * doctest::test_suite("pointer")) {
  Rig rig;
  const Area handle = rig.aim("inspector/handle");
  const Shot before = rig.picture();
  rig.mouse->quick_click(handle);
  CHECK(changed(before, rig.picture()) > 0.02);
}

TEST_CASE("what the pointer lit up goes out when it leaves" * doctest::test_suite("pointer")) {
  Rig rig(kTwoModules);
  const Area pill = rig.aim("patchbay/zoom_pill");
  const Area around = pill.grown(140);
  const Shot before = rig.picture();
  rig.mouse->move(pill.cx(), pill.cy());
  spin(0.7);
  const Shot over = rig.picture();
  write_png(over, evidence("pointer-over"));
  CHECK(changed(before, over, around) > 0.001);
  rig.mouse->leave();
  spin(0.3);
  rig.mouse->settle();
  const Shot gone = rig.picture();
  write_png(gone, evidence("pointer-gone"));
  CHECK(changed(before, gone, around) < 0.001);
  CHECK(changed(over, gone, around) > 0.001);
}

TEST_CASE("hover works when the host's frame is smaller than the view" * doctest::test_suite("pointer")) {
  Rig rig(kTwoModules);
  rig.resize(900, 600);
  const Area pill = rig.aim("patchbay/zoom_pill");
  [rig.native() setFrame:[rig.native() frameRectForContentRect:hidden_frame(NSMakeSize(700, 600), 0)] display:YES];
  rig.host->window_resized(900, 600);
  spin(0.6);
  const Shot before = rig.picture();
  rig.mouse->move(pill.cx(), pill.cy());
  spin(0.7);
  const Shot over = rig.picture();
  write_png(over, evidence("small-frame-hover"));
  CHECK(changed(before, over, pill.grown(140)) > 0.001);
}

TEST_CASE("the focus ring shows for Tab and not for a mouse click" * doctest::test_suite("keys")) {
  {
    Rig rig;
    const Area handle = rig.aim("inspector/handle");
    const Shot open = rig.picture();
    const Area whole{0, 0, open.w / open.scale, open.h / open.scale};
    rig.mouse->click(handle);
    const Shot clicked = rig.picture();
    write_png(clicked, evidence("ring-mouse"));
    CHECK(changed(open, clicked) > 0.02);
    CHECK(accent_pixels(clicked, whole) < accent_pixels(open, whole) + 20);
  }
  Rig rig(kOneControl);
  const Area content = rig.window().content_frame();
  rig.mouse->key(@"1", 0x12);
  const Shot control = rig.picture();
  const int before = accent_pixels(control, content);
  rig.mouse->key(@"\t", 0x30);
  const Shot tabbed = rig.picture();
  write_png(tabbed, evidence("ring-tab"));
  CHECK(accent_pixels(tabbed, content) > before + 60);
}

TEST_CASE("the window opens again five times" * doctest::test_suite("windows")) {
  Rig rig(kTwoModules);
  for (int i = 0; i < 5; ++i) {
    rig.close();
    rig.open();
    CAPTURE(i);
    CHECK(rig.mouse->frames() > 0);
    CHECK(fills(rig));
    const Shot before = rig.picture();
    rig.mouse->key(@"n", 0x2d);
    CHECK(changed(before, rig.picture()) > 0.02);
  }
  CHECK(rig.modules() == 2);
}

TEST_CASE("the window remembers its size" * doctest::test_suite("size")) {
  Rig rig(kTwoModules);
  rig.resize(1120, 720);
  rig.close();
  rig.open();
  CHECK(rig.size().w == 1120);
  CHECK(rig.size().h == 720);
  CHECK(fills(rig));
}

TEST_CASE("the window remembers a size given just before it closes" * doctest::test_suite("size")) {
  Rig rig(kTwoModules);
  rig.resize_and_close(1130, 730);
  rig.open();
  CHECK(rig.size().w == 1130);
  CHECK(rig.size().h == 730);
}

TEST_CASE("a size below the minimum is not remembered" * doctest::test_suite("size")) {
  Rig rig(kTwoModules);
  rig.resize_and_close(1130, 730);
  rig.open();
  rig.resize_and_close(700, 500);
  rig.open();
  CHECK(rig.size().w == 1130);
  CHECK(rig.size().h == 730);
}

TEST_CASE("an open window survives stop, start, sample rate and block size changes" * doctest::test_suite("windows")) {
  Rig rig(kTwoModules);
  size_t expected = 2;
  const auto check_alive = [&](const std::string& when) {
    CAPTURE(when);
    CHECK(fills(rig));
    rig.mouse->click(background(rig));
    const Shot before = rig.picture();
    rig.mouse->key(@"\t", 0x30);
    rig.mouse->type("vca");
    rig.mouse->key(@"\r", 0x24);
    ++expected;
    CHECK(rig.modules() == expected);
    CHECK(changed(before, rig.picture()) > 0.0003);
  };
  rig.host->processing(true);
  rig.host->processing(false);
  check_alive("stopped");
  rig.host->processing(true);
  check_alive("started again");
  rig.host->audio_setup(96000, 1024);
  check_alive("96 kHz, 1024 frames");
  rig.host->audio_setup(44100, 64);
  check_alive("44.1 kHz, 64 frames");
  for (int i = 0; i < 20; ++i) rig.host->audio_setup(i % 2 == 0 ? 48000 : 88200, 256);
  check_alive("20 changes");
  write_png(rig.picture(), evidence("after-audio-changes"));
}

TEST_CASE("window and instance end in either order and leave no view behind" * doctest::test_suite("windows")) {
  for (const bool instance_first : {false, true, false, true}) {
    CAPTURE(instance_first);
    __weak NSView* drawing = nil;
    @autoreleasepool {
      Rig rig(kTwoModules);
      rig.host->processing(true);
      rig.host->processing(false);
      drawing = rig.window().drawing_view();
      CHECK((drawing != nil));
      CHECK(rig.mouse->frames() > 0);
      if (instance_first) rig.host->end_instance_first();
    }
    spin(0.1);
    CHECK((drawing == nil));
  }
  Rig last(kTwoModules);
  CHECK(fills(last));
}

TEST_CASE("the window draws and takes input while another thread restarts the instance" * doctest::test_suite("windows")) {
  if (g_format != "auv2") return;
  Rig rig(kTwoModules);
  const Area empty = background(rig);
  std::atomic<bool> stop{false};
  std::atomic<int> restarts{0};
  std::thread host_thread([&] {
    @autoreleasepool {
      while (!stop) {
        rig.host->audio_setup(restarts % 2 == 0 ? 48000 : 96000, restarts % 3 == 0 ? 256 : 1024);
        ++restarts;
        std::this_thread::sleep_for(std::chrono::microseconds(500));
      }
    }
  });
  const uint64_t frames = rig.mouse->frames();
  const NSTimeInterval end = NSProcessInfo.processInfo.systemUptime + 4;
  for (int i = 0; NSProcessInfo.processInfo.systemUptime < end; ++i) {
    rig.mouse->move(empty.x0 + i % 40, empty.y0 + i % 20);
    if (i % 5 == 0) rig.mouse->key(@"a", 0x00);
    if (i % 5 == 2) rig.mouse->key(@"c", 0x08, kCtrl);
    if (i % 5 == 3) rig.mouse->key(@"v", 0x09, kCtrl);
    if (i % 5 == 4) rig.mouse->key(@"z", 0x06, kCtrl);
    if (i % 7 == 0) rig.resize(uint32_t(1000 + i % 200), 700);
    spin(0.01);
  }
  stop = true;
  host_thread.join();
  CHECK(restarts > 20);
  CHECK(rig.mouse->frames() > frames + 20);
  const size_t before = rig.modules();
  rig.mouse->click(background(rig));
  rig.mouse->key(@"\t", 0x30);
  rig.mouse->type("vca");
  rig.mouse->key(@"\r", 0x24);
  CHECK(rig.modules() == before + 1);
}

TEST_CASE("restarts from the main thread, also while it waits for another thread, do not hang" *
          doctest::test_suite("windows")) {
  if (g_format != "auv2") return;
  Rig rig(kTwoModules);
  __block int turns = 0;
  FormatHost* host = rig.host.get();
  NSTimer* restarts = [NSTimer timerWithTimeInterval:0.01
                                             repeats:YES
                                               block:^(NSTimer*) {
                                                 if (++turns % 2 == 0) {
                                                   host->audio_setup(48000, 256);
                                                   return;
                                                 }
                                                 std::thread([host] { host->audio_setup(96000, 512); }).join();
                                               }];
  [NSRunLoop.mainRunLoop addTimer:restarts forMode:NSRunLoopCommonModes];
  const uint64_t frames = rig.mouse->frames();
  for (int i = 0; i < 60; ++i) {
    rig.mouse->move(200 + i, 300);
    spin(0.02);
  }
  [restarts invalidate];
  CHECK(turns > 20);
  CHECK(rig.mouse->frames() > frames + 20);
}

TEST_CASE("two windows at once do not disturb each other" * doctest::test_suite("windows")) {
  Rig first(kTwoModules, 0);
  Rig second(kTwoModules, 1);
  const Area handle = first.aim("inspector/handle");
  const Shot first_before = first.picture(), second_before = second.picture();
  first.mouse->click(handle);
  const Shot first_after = first.picture();
  CHECK(changed(first_before, first_after) > 0.02);
  CHECK(changed(second_before, second.picture()) < 0.001);
  second.mouse->click(background(second));
  second.mouse->key(@"a", 0x00);
  second.mouse->key(@"\x7f", 0x33);
  CHECK(second.modules() == 0);
  CHECK(first.modules() == 2);
  CHECK(changed(second_before, second.picture()) > 0.02);
  CHECK(changed(first_after, first.picture()) < 0.001);
}

TEST_CASE("nothing is redrawn while nothing happens" * doctest::test_suite("windows")) {
  Rig rig(kTwoModules);
  rig.mouse->key(@"n", 0x2d);
  spin(0.4);
  REQUIRE(rig.mouse->frames() > 1);
  const uint64_t before = rig.mouse->frames();
  spin(1.0);
  CHECK(rig.mouse->frames() == before);
  rig.mouse->key(@"3", 0x14);
  spin(0.6);
  const uint64_t presets = rig.mouse->frames();
  REQUIRE(presets > before);
  spin(1.0);
  CHECK_MESSAGE(rig.mouse->frames() == presets, "Preset Bay");
}

TEST_CASE("a Module added and cabled in the window is heard" * doctest::test_suite("pointer")) {
  const auto silent = make_host();
  silent->load(kLoneOutput);
  CHECK(loudness(silent->play(60, 4800)) == 0.0);
  Rig rig(kLoneOutput);
  rig.mouse->click(50, 110);
  rig.mouse->key(@"\t", 0x30);
  rig.mouse->type("noise");
  rig.mouse->key(@"\r", 0x24);
  REQUIRE(rig.modules() == 2);
  const uint32_t added = rig.state()["modules"][1]["id"];
  rig.mouse->key([NSString stringWithFormat:@"%C", static_cast<unichar>(NSHomeFunctionKey)], 0x73);
  rig.mouse->settle();
  const auto layout = rig.layout();
  const std::string box = "patchbay/box/" + std::to_string(added);
  const Area from = layout->at(box + "/port/outlet/out"),
             to = layout->at("patchbay/box/1/port/inlet/left");
  rig.mouse->move(from.cx(), from.cy());
  spin(0.05);
  rig.mouse->down(from.cx(), from.cy());
  spin(0.05);
  for (int i = 1; i <= 10; ++i) {
    rig.mouse->drag(from.cx() + (to.cx() - from.cx()) * i / 10, from.cy() + (to.cy() - from.cy()) * i / 10);
    spin(0.02);
  }
  rig.mouse->up(to.cx(), to.cy());
  spin(0.05);
  rig.mouse->settle();
  write_png(rig.picture(), evidence("cabled"));
  CHECK(rig.state()["cables"].size() == 1);
  CHECK(loudness(rig.host->play(60, 4800)) > 0.001);
  rig.close();
  const auto fresh = make_host();
  fresh->load(rig.host->save());
  const bool same = fresh->play(60, 4800).left == rig.host->play(60, 4800).left;
  CHECK(same);
}
