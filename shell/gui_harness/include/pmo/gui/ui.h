// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <imgui.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace pmo::gui {

struct Rect {
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  float w() const { return x1 - x0; }
  float h() const { return y1 - y0; }
  float cx() const { return 0.5f * (x0 + x1); }
  float cy() const { return 0.5f * (y0 + y1); }
  bool contains(float x, float y) const { return x >= x0 && x < x1 && y >= y0 && y < y1; }
};

struct Rgba {
  uint8_t r = 0, g = 0, b = 0, a = 0;
  friend bool operator==(const Rgba& l, const Rgba& rr) {
    return l.r == rr.r && l.g == rr.g && l.b == rr.b && l.a == rr.a;
  }
  friend bool operator!=(const Rgba& l, const Rgba& rr) { return !(l == rr); }
};

struct Image {
  int width = 0, height = 0;
  std::vector<uint8_t> rgba;
  Rgba at(int x, int y) const {
    const uint8_t* p = &rgba[(size_t(y) * size_t(width) + size_t(x)) * 4];
    return {p[0], p[1], p[2], p[3]};
  }
};

struct UiConfig {
  int width = 800;
  int height = 600;
  float dpi_scale = 1.0f;
  Rgba clear{32, 32, 32, 255};
  bool rasterize = true;
};

class WidgetRegistry {
 public:
  bool has(const std::string& name) const;
  Rect rect(const std::string& name) const;
  std::vector<std::string> names() const;

 private:
  friend class Ui;
  friend void name_rect(const char*, Rect);
  std::vector<std::pair<std::string, Rect>> items_;
  void set(const std::string& name, Rect r);
};

void name_item(const char* name);
void name_rect(const char* name, Rect r);

class Ui {
 public:
  explicit Ui(UiConfig = {});
  ~Ui();
  Ui(const Ui&) = delete;
  Ui& operator=(const Ui&) = delete;

  void set_scene(std::function<void()>);
  void step();
  int settle();

  uint64_t frame_count() const;
  uint64_t draw_hash() const;
  uint64_t previous_draw_hash() const;

  const Image& image() const;
  std::vector<uint8_t> png_bytes() const;
  bool write_png(const std::string& path) const;
  const WidgetRegistry& widgets() const;

  void mouse_move(float x, float y);
  void mouse_button(int button, bool down);
  void key(ImGuiKey, bool down);
  void type_text(const std::string& utf8);

  void click(float x, float y);
  void click(const std::string& widget);
  void right_click(float x, float y);
  void right_click(const std::string& widget);
  void drag(float x0, float y0, float x1, float y1, int move_frames = 10);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}
