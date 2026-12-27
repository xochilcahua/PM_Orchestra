// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#import <AppKit/AppKit.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

struct Area {
  double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  double cx() const { return 0.5 * (x0 + x1); }
  double cy() const { return 0.5 * (y0 + y1); }
  double w() const { return x1 - x0; }
  double h() const { return y1 - y0; }
  Area grown(double d) const { return {x0 - d, y0 - d, x1 + d, y1 + d}; }
  Area moved(double dx, double dy) const { return {x0 + dx, y0 + dy, x1 + dx, y1 + dy}; }
};

struct Shot {
  int w = 0, h = 0;
  double scale = 1;
  std::vector<uint8_t> rgba;
  const uint8_t* at(int x, int y) const { return &rgba[(size_t(y) * size_t(w) + size_t(x)) * 4]; }
};

double changed(const Shot& a, const Shot& b, const Area& where);
double changed(const Shot& a, const Shot& b);
double moved_mismatch(const Shot& before, const Shot& after, const Area& where, double dx, double dy);
double scaled_mismatch(const Shot& before, const Shot& after, const Area& where, double ax, double ay,
                       double factor);
int accent_pixels(const Shot& p, const Area& where);
void write_png(const Shot& p, const std::string& path);

@interface ClapWrapperAppDelegate : NSObject <NSApplicationDelegate, NSWindowDelegate>
@property(nonatomic, strong) IBOutlet NSWindow* window;
@end

void start_app();
void pretend_key(NSWindow* window);
void spin(double seconds);
bool spin_until(double limit, const std::function<bool()>& done);
NSRect hidden_frame(NSSize content, int slot);
NSRect zoomed_frame(NSWindow* window, NSRect screen);
NSWindow* plain_window(NSSize content, int slot);

class WindowDriver {
 public:
  explicit WindowDriver(NSWindow* window) : window_(window) {}
  NSWindow* window() const { return window_; }
  NSView* drawing_view() const;
  Area drawn_frame() const;
  Area content_frame() const;
  uint64_t frames() const;
  Shot picture() const;
  void settle(double limit = 0.8);

  void move(double x, double y);
  void leave();
  void down(double x, double y);
  void drag(double x, double y);
  void up(double x, double y);
  void click(double x, double y);
  void click(const Area& r) { click(r.cx(), r.cy()); }
  void quick_click(const Area& r);
  void swipe(double x, double y, double dx, double dy, int steps);
  void pinch(double x, double y, double magnification, int steps);
  void wheel(double x, double y, int lines, NSEventModifierFlags flags);
  void key(NSString* text, unsigned short code, NSEventModifierFlags flags = 0);
  void type(const std::string& text);
  void hold(NSString* text, unsigned short code);
  void let_go(NSString* text, unsigned short code);
  void repeat(NSString* text, unsigned short code, NSEventModifierFlags flags = 0, int times = 3);

 private:
  NSPoint in_window(double x, double y) const;
  void post_mouse(NSEventType type, double x, double y);
  void post_key(NSEventType type, NSString* text, unsigned short code);
  void post_flags(NSEventModifierFlags flags, unsigned short code);
  NSWindow* window_;
  NSEventModifierFlags held_ = 0;
  bool inside_ = false;
};
