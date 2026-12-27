// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>
#include <tad/font.h>
#include <tad/popups.h>
#include <tad/scroll.h>
#include <tad/theme.h>

#include <functional>
#include <string>
#include <vector>

namespace pmo::ui {

struct EditorPlace {
  Rect area{};
  bool blocked = false;
};

struct EditorLook {
  const Theme* theme = nullptr;
  const FontSet* fonts = nullptr;

  const Theme& tokens() const;
  const FontSet& type() const;
};

struct EditorScroll {
  float height = 0.0f;
  float wanted = -1.0f;
  ScrollbarDrag drag;
};

struct EditorFrame {
  bool visible = false;
  bool close = false;
  Rect body{};
};

EditorFrame begin_editor_window(const char* id, const std::string& prefix, const std::string& title, float width,
                                float height, const EditorPlace& place, const EditorLook& look);
void end_editor_window();

class EditorDraw {
 public:
  EditorDraw(const EditorLook& look, const Rect& area);

  float s() const { return s_; }
  float row_height() const { return 24.0f * s_; }
  float gap() const { return 8.0f * s_; }
  const Rect& area() const { return area_; }
  float y() const { return y_; }
  void set_y(float y) { y_ = y; }
  void set_area(const Rect& area);
  Rect rest() const { return {area_.x0, y_, area_.x1, area_.y1}; }
  Rect rest_or_whole(float smallest, float whole) const;

  Rect place(float width);
  Rect place_right(float width);
  float choice_width(const std::vector<std::string>& options) const;
  void next_row();
  void skip(float logical) { y_ += logical * s_; }

  float text_width(const std::string& text, bool bold = true) const;
  void text(const Rect& r, const std::string& text, Color color, bool bold = true) const;
  void label(const std::string& text);
  void heading(const std::string& text, const char* name);
  bool button(const char* name, const char* text, ButtonVariant variant, const char* icon = nullptr);
  int choice(const char* id, const std::vector<std::string>& options, const std::vector<std::string>& names,
             int active, bool right = false);
  bool item(const Rect& r, const char* name, const std::string& text, bool active) const;
  bool row(const Rect& r, const char* name, const std::string& text, bool active, float text_width = 0.0f) const;
  void section(const std::string& text);
  void hint(const char* name, const std::string& text);
  float hint_height(const std::string& text) const;
  bool input(const Rect& r, const char* id, const char* name, char* buf, size_t size, bool framed,
             const std::function<std::string(const std::string&, float)>& shorten = {}) const;
  void note(const char* name, const std::string& text, bool error);
  Rect panel(const char* name, float height);
  void scroll(const char* id, const Rect& r, EditorScroll& state,
              const std::function<float(const Rect& view)>& content) const;

  const ColorTokens& colors() const { return look_.tokens().colors().color; }
  const Theme& theme() const { return look_.tokens(); }
  const FontSet& fonts() const { return look_.type(); }

 private:
  const EditorLook& look_;
  Rect area_{};
  float s_ = 1.0f;
  float x_ = 0.0f;
  float right_ = 0.0f;
  float y_ = 0.0f;
};

}
