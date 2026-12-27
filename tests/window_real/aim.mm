// SPDX-License-Identifier: GPL-3.0-or-later
#include "aim.h"
#include "rig.h"

#include <clap/clap.h>
#include <pmo_window_probe.h>
#include <spawn.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>

extern char** environ;
const clap_plugin_t* clap_plugin_of(FormatHost& host);

namespace {

struct Child {
  FILE* to = nullptr;
  FILE* from = nullptr;
  std::string settings;

  Child() {
    int in[2], out[2];
    if (pipe(in) != 0 || pipe(out) != 0) throw std::runtime_error("pipe failed");
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, in[0], 0);
    posix_spawn_file_actions_adddup2(&actions, out[1], 3);
    for (const int fd : {in[0], in[1], out[0], out[1]})
      if (fd != 3) posix_spawn_file_actions_addclose(&actions, fd);
    std::string exe = NSBundle.mainBundle.executablePath.UTF8String;
    std::string flag = "--aim";
    std::string format = "--format=" + g_format;
    char* argv[] = {exe.data(), format.data(), flag.data(), nullptr};
    pid_t pid = 0;
    if (posix_spawn(&pid, exe.c_str(), &actions, nullptr, argv, environ) != 0) throw std::runtime_error("spawn failed");
    ::close(in[0]);
    ::close(out[1]);
    to = fdopen(in[1], "wb");
    from = fdopen(out[0], "rb");
  }
  ~Child() {
    fclose(to);
    fclose(from);
  }
};

}

const Area& Layout::at(const std::string& name) const {
  const auto found = rects.find(name);
  if (found == rects.end()) throw std::runtime_error("no control named " + name);
  return found->second;
}

std::shared_ptr<const Layout> layout_of(const std::string& patch, ViewSize size, char bay) {
  static Child child;
  static std::map<std::string, std::shared_ptr<const Layout>> known;
  const std::string key = bay + std::to_string(size.w) + "x" + std::to_string(size.h) + patch;
  auto& slot = known[key];
  if (slot) return slot;
  std::fprintf(child.to, "%u %u %zu %c\n", size.w, size.h, patch.size(), bay);
  std::fwrite(patch.data(), 1, patch.size(), child.to);
  std::fflush(child.to);
  auto layout = std::make_shared<Layout>();
  size_t count = 0;
  if (std::fscanf(child.from, "%zu", &count) != 1) throw std::runtime_error("layout helper stopped");
  for (size_t i = 0; i < count; ++i) {
    char name[256];
    Area r;
    if (std::fscanf(child.from, " %255[^\t]\t%lf %lf %lf %lf", name, &r.x0, &r.y0, &r.x1, &r.y1) != 5)
      throw std::runtime_error("layout helper sent bad data");
    layout->rects[name] = r;
  }
  Shot& p = layout->picture;
  if (std::fscanf(child.from, "%d %d %lf", &p.w, &p.h, &p.scale) != 3) throw std::runtime_error("no reference picture");
  std::fgetc(child.from);
  p.rgba.resize(size_t(p.w) * size_t(p.h) * 4);
  if (std::fread(p.rgba.data(), 1, p.rgba.size(), child.from) != p.rgba.size())
    throw std::runtime_error("short reference picture");
  slot = layout;
  return slot;
}

int serve_layouts(const std::string& assets) {
  const std::string settings =
      (std::filesystem::temp_directory_path() / ("pmo-window-aim-" + std::to_string(getpid()))).string();
  std::filesystem::create_directories(settings);
  setenv("PMO_SETTINGS_DIR", settings.c_str(), 1);
  setenv("PMO_SETTINGS_GUARD", "1", 1);
  setenv("HOME", settings.c_str(), 1);
  start_app();
  FILE* out = fdopen(3, "wb");
  ViewSize size;
  size_t length = 0;
  char bay = 0;
  while (std::scanf("%u %u %zu %c", &size.w, &size.h, &length, &bay) == 4) {
    std::getchar();
    std::string patch(length, '\0');
    if (std::fread(patch.data(), 1, length, stdin) != length) break;
    @autoreleasepool {
      auto host = make_clap_host(assets, true, g_format == "standalone");
      if (!patch.empty()) host->load(patch);
      host->prefer(size);
      NSWindow* window = (__bridge_transfer NSWindow*)host->make_window(3);
      [window setFrame:[window frameRectForContentRect:hidden_frame(NSMakeSize(size.w, size.h), 3)] display:NO];
      host->open((__bridge void*)window);
      [window orderFrontRegardless];
      WindowDriver driver(window);
      spin_until(1.0, [&] { return driver.frames() > 0; });
      driver.settle();
      if (bay == '3') {
        pretend_key(window);
        driver.key(@"3", 0x14);
        driver.settle();
      }
      const clap_plugin_t* plugin = clap_plugin_of(*host);
      const auto* probe = static_cast<const pmo_window_probe_t*>(plugin->get_extension(plugin, PMO_WINDOW_PROBE_EXT));
      if (bay == 's') {
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        probe->widget_rect(plugin, "inspector/tabs_switcher/seg/2", &x0, &y0, &x1, &y1);
        driver.click(Area{x0, y0, x1, y1});
        driver.settle();
      }
      const uint32_t count = probe->widget_count(plugin);
      std::fprintf(out, "%u\n", count);
      for (uint32_t i = 0; i < count; ++i) {
        const char* name = probe->widget_name(plugin, i);
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        probe->widget_rect(plugin, name, &x0, &y0, &x1, &y1);
        std::fprintf(out, "%s\t%f %f %f %f\n", name, x0, y0, x1, y1);
      }
      const Shot p = driver.picture();
      std::fprintf(out, "%d %d %f\n", p.w, p.h, p.scale);
      std::fwrite(p.rgba.data(), 1, p.rgba.size(), out);
      std::fflush(out);
      host->close();
      [window close];
      host.reset();
    }
  }
  std::error_code ignored;
  std::filesystem::remove_all(settings, ignored);
  return 0;
}
