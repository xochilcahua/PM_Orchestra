// SPDX-License-Identifier: GPL-3.0-or-later
#include "mac_window.h"

#import <OpenGL/gl3.h>
#import <objc/runtime.h>
#include <stb_image_write.h>

#include <dlfcn.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>

namespace {

struct Surface {
  uint64_t frames = 0;
  int w = 0, h = 0;
  std::vector<uint8_t> rgba;
};

std::map<const void*, Surface>& surfaces() {
  static std::map<const void*, Surface> all;
  return all;
}

IMP original_flush = nullptr;

void recording_flush(NSOpenGLContext* self, SEL selector) {
  NSView* view = self.view;
  if (view != nil) {
    const NSSize size = [view convertRectToBacking:view.bounds].size;
    Surface& s = surfaces()[(__bridge const void*)view];
    s.w = std::max(1, int(std::lround(size.width)));
    s.h = std::max(1, int(std::lround(size.height)));
    s.rgba.assign(size_t(s.w) * size_t(s.h) * 4, 0);
    GLint read = 0;
    glGetIntegerv(GL_READ_BUFFER, &read);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, s.w, s.h, GL_RGBA, GL_UNSIGNED_BYTE, s.rgba.data());
    glReadBuffer(GLenum(read));
    ++s.frames;
  }
  reinterpret_cast<void (*)(id, SEL)>(original_flush)(self, selector);
}

NSView* find_opengl(NSView* view) {
  if ([view isKindOfClass:[NSOpenGLView class]]) return view;
  for (NSView* sub in view.subviews)
    if (NSView* found = find_opengl(sub)) return found;
  return nil;
}

struct Box {
  int x0, y0, x1, y1;
};

Box pixels_of(const Shot& p, const Area& r) {
  return {std::clamp(int(std::floor(r.x0 * p.scale)), 0, p.w), std::clamp(int(std::floor(r.y0 * p.scale)), 0, p.h),
          std::clamp(int(std::ceil(r.x1 * p.scale)), 0, p.w), std::clamp(int(std::ceil(r.y1 * p.scale)), 0, p.h)};
}

bool differs(const uint8_t* a, const uint8_t* b, int limit) {
  return std::abs(int(a[0]) - int(b[0])) > limit || std::abs(int(a[1]) - int(b[1])) > limit ||
         std::abs(int(a[2]) - int(b[2])) > limit;
}

double now() { return NSProcessInfo.processInfo.systemUptime; }

}

double changed(const Shot& a, const Shot& b, const Area& where) {
  if (a.w != b.w || a.h != b.h) return 1.0;
  const Box box = pixels_of(a, where);
  long different = 0, total = 0;
  for (int y = box.y0; y < box.y1; ++y)
    for (int x = box.x0; x < box.x1; ++x) {
      ++total;
      if (differs(a.at(x, y), b.at(x, y), 12)) ++different;
    }
  return total == 0 ? 1.0 : double(different) / double(total);
}

double changed(const Shot& a, const Shot& b) { return changed(a, b, {0, 0, a.w / a.scale, a.h / a.scale}); }

double moved_mismatch(const Shot& before, const Shot& after, const Area& where, double dx, double dy) {
  const Box box = pixels_of(before, where);
  const int ox = int(std::lround(dx * before.scale)), oy = int(std::lround(dy * before.scale));
  long different = 0, total = 0;
  for (int y = box.y0; y < box.y1; ++y)
    for (int x = box.x0; x < box.x1; ++x) {
      ++total;
      const int tx = x + ox, ty = y + oy;
      if (tx < 0 || ty < 0 || tx >= after.w || ty >= after.h || differs(before.at(x, y), after.at(tx, ty), 24))
        ++different;
    }
  return total == 0 ? 1.0 : double(different) / double(total);
}

double scaled_mismatch(const Shot& before, const Shot& after, const Area& where, double ax, double ay,
                       double factor) {
  const Box box = pixels_of(before, where);
  const double px = ax * before.scale, py = ay * before.scale;
  double sum = 0;
  long total = 0;
  for (int y = box.y0; y < box.y1; y += 2)
    for (int x = box.x0; x < box.x1; x += 2) {
      const int tx = int(std::lround(px + (x - px) * factor)), ty = int(std::lround(py + (y - py) * factor));
      ++total;
      if (tx < 0 || ty < 0 || tx >= after.w || ty >= after.h) {
        sum += 1;
        continue;
      }
      const uint8_t* a = before.at(x, y);
      const uint8_t* b = after.at(tx, ty);
      sum += (std::abs(int(a[0]) - int(b[0])) + std::abs(int(a[1]) - int(b[1])) + std::abs(int(a[2]) - int(b[2]))) /
             765.0;
    }
  return total == 0 ? 1.0 : sum / double(total);
}

int accent_pixels(const Shot& p, const Area& where) {
  const Box box = pixels_of(p, where);
  int count = 0;
  for (int y = box.y0; y < box.y1; ++y)
    for (int x = box.x0; x < box.x1; ++x) {
      const uint8_t* c = p.at(x, y);
      if (std::abs(int(c[0]) - 201) < 14 && std::abs(int(c[1]) - 59) < 14 && std::abs(int(c[2]) - 43) < 14) ++count;
    }
  return count;
}

void write_png(const Shot& p, const std::string& path) {
  if (!p.rgba.empty()) stbi_write_png(path.c_str(), p.w, p.h, 4, p.rgba.data(), p.w * 4);
}

static __weak NSWindow* pretended_key_window = nil;

static void answer(Class owner, SEL question, id block) {
  Method method = class_getInstanceMethod(owner, question);
  if (method != nullptr) method_setImplementation(method, imp_implementationWithBlock(block));
}

static NSRect keep_frame(id, SEL, NSRect frame, NSScreen*) { return frame; }

@interface PlainWindowDelegate : NSObject <NSWindowDelegate>
@end

@implementation PlainWindowDelegate
- (NSRect)windowWillUseStandardFrame:(NSWindow*)window defaultFrame:(NSRect)frame {
  return zoomed_frame(window, frame);
}
@end

@implementation ClapWrapperAppDelegate
- (IBAction)openWrapperFile:(id)sender {
}
- (IBAction)streamWrapperFileAs:(id)sender {
}
- (IBAction)resetState:(id)sender {
}
- (IBAction)toggleRestoreLastSession:(id)sender {
}
- (IBAction)openAudioSettingsWindow:(id)sender {
}
@end

void start_app() {
  [NSApplication sharedApplication];
  [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
  [NSApp finishLaunching];
  Method flush = class_getInstanceMethod([NSOpenGLContext class], @selector(flushBuffer));
  original_flush = method_setImplementation(flush, reinterpret_cast<IMP>(recording_flush));
  method_setImplementation(class_getInstanceMethod([NSWindow class], @selector(constrainFrameRect:toScreen:)),
                           reinterpret_cast<IMP>(keep_frame));
  answer([NSApplication class], @selector(isActive), ^BOOL(id) { return YES; });
  for (NSString* question in @[ @"keyWindow", @"mainWindow", @"_keyWindow" ])
    answer([NSApplication class], NSSelectorFromString(question), ^NSWindow*(id) { return pretended_key_window; });
  for (NSString* question in @[ @"isKeyWindow", @"_isKeyWindow", @"_containedMenusAreEligibleForKeyEquivalents" ])
    answer([NSWindow class], NSSelectorFromString(question), ^BOOL(NSWindow* window) {
      return window == pretended_key_window;
    });
}

void pretend_key(NSWindow* window) { pretended_key_window = window; }

bool spin_until(double limit, const std::function<bool()>& done) {
  const double end = now() + limit;
  while (now() < end) {
    @autoreleasepool {
      NSEvent* event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                          untilDate:[NSDate dateWithTimeIntervalSinceNow:0.008]
                                             inMode:NSDefaultRunLoopMode
                                            dequeue:YES];
      if (event != nil) [NSApp sendEvent:event];
      [NSApp updateWindows];
    }
    if (done && done()) return true;
  }
  return false;
}

void spin(double seconds) { spin_until(seconds, nullptr); }

NSRect hidden_frame(NSSize content, int slot) {
  const NSRect screen = NSScreen.mainScreen.frame;
  return NSMakeRect(NSMaxX(screen) - 6 - 3 * slot, NSMinY(screen) + 6 - content.height, content.width, content.height);
}

NSRect zoomed_frame(NSWindow* window, NSRect screen) {
  const NSSize content = [window contentRectForFrameRect:screen].size;
  return [window frameRectForContentRect:hidden_frame(content, 0)];
}

NSWindow* plain_window(NSSize content, int slot) {
  static PlainWindowDelegate* delegate = [PlainWindowDelegate new];
  NSWindow* window = [[NSWindow alloc]
      initWithContentRect:hidden_frame(content, slot)
                styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable
                  backing:NSBackingStoreBuffered
                    defer:NO];
  window.releasedWhenClosed = NO;
  window.ignoresMouseEvents = YES;
  window.delegate = delegate;
  return window;
}

NSView* WindowDriver::drawing_view() const { return find_opengl(window_.contentView); }

Area WindowDriver::content_frame() const {
  const NSSize s = window_.contentView.bounds.size;
  return {0, 0, s.width, s.height};
}

Area WindowDriver::drawn_frame() const {
  NSView* view = drawing_view();
  if (view == nil) return {};
  const NSRect r = [view convertRect:view.bounds toView:nil];
  const double top = window_.contentView.bounds.size.height;
  return {NSMinX(r), top - NSMaxY(r), NSMaxX(r), top - NSMinY(r)};
}

uint64_t WindowDriver::frames() const {
  const auto at = surfaces().find((__bridge const void*)drawing_view());
  return at == surfaces().end() ? 0 : at->second.frames;
}

Shot WindowDriver::picture() const {
  Shot p;
  p.scale = window_.backingScaleFactor;
  const Area content = content_frame();
  p.w = int(std::lround(content.x1 * p.scale));
  p.h = int(std::lround(content.y1 * p.scale));
  p.rgba.assign(size_t(p.w) * size_t(p.h) * 4, 255);
  const auto at = surfaces().find((__bridge const void*)drawing_view());
  if (at == surfaces().end()) return p;
  const Surface& s = at->second;
  const Area frame = drawn_frame();
  const int ox = int(std::lround(frame.x0 * p.scale)), oy = int(std::lround(frame.y0 * p.scale));
  for (int y = 0; y < s.h; ++y)
    for (int x = 0; x < s.w; ++x) {
      const int tx = ox + x, ty = oy + y;
      if (tx < 0 || ty < 0 || tx >= p.w || ty >= p.h) continue;
      std::copy_n(&s.rgba[(size_t(s.h - 1 - y) * size_t(s.w) + size_t(x)) * 4], 3,
                  &p.rgba[(size_t(ty) * size_t(p.w) + size_t(tx)) * 4]);
    }
  return p;
}

void WindowDriver::settle(double limit) {
  uint64_t seen = frames();
  double quiet_since = now();
  spin_until(limit, [&] {
    if (frames() != seen) {
      seen = frames();
      quiet_since = now();
    }
    return now() - quiet_since > 0.12;
  });
}

NSPoint WindowDriver::in_window(double x, double y) const {
  return NSMakePoint(x, window_.contentView.bounds.size.height - y);
}

void WindowDriver::post_mouse(NSEventType type, double x, double y) {
  NSEvent* event = [NSEvent mouseEventWithType:type
                                      location:in_window(x, y)
                                 modifierFlags:held_
                                     timestamp:now()
                                  windowNumber:window_.windowNumber
                                       context:nil
                                   eventNumber:0
                                    clickCount:type == NSEventTypeMouseMoved ? 0 : 1
                                      pressure:type == NSEventTypeLeftMouseUp ? 0 : 1];
  [NSApp postEvent:event atStart:NO];
}

static NSTrackingArea* tracking_area(NSView* view, NSPoint at, NSTrackingAreaOptions option) {
  for (; view != nil; view = view.superview)
    for (NSTrackingArea* area in view.trackingAreas) {
      const bool whole = (area.options & NSTrackingInVisibleRect) != 0;
      const NSRect tracked = whole ? view.visibleRect : NSIntersectionRect(area.rect, view.visibleRect);
      if ((area.options & option) && NSPointInRect([view convertPoint:at fromView:nil], tracked)) return area;
    }
  return nil;
}

static NSEvent* crossing(NSEventType type, NSPoint at, NSWindow* window) {
  return [NSEvent enterExitEventWithType:type
                                location:at
                           modifierFlags:0
                               timestamp:now()
                            windowNumber:window.windowNumber
                                 context:nil
                             eventNumber:0
                          trackingNumber:0
                                userData:nullptr];
}

void WindowDriver::move(double x, double y) {
  const NSPoint at = in_window(x, y);
  NSView* hit = [window_.contentView hitTest:at];
  if (!inside_) {
    [tracking_area(hit, at, NSTrackingMouseEnteredAndExited).owner mouseEntered:crossing(NSEventTypeMouseEntered, at,
                                                                                    window_)];
    inside_ = true;
  }
  NSEvent* event = [NSEvent mouseEventWithType:NSEventTypeMouseMoved
                                      location:at
                                 modifierFlags:held_
                                     timestamp:now()
                                  windowNumber:window_.windowNumber
                                       context:nil
                                   eventNumber:0
                                    clickCount:0
                                      pressure:0];
  [tracking_area(hit, at, NSTrackingMouseMoved).owner mouseMoved:event];
}

void WindowDriver::leave() {
  const NSPoint outside = NSMakePoint(-40, -40), inside = NSMakePoint(4, 4);
  [tracking_area(drawing_view(), inside, NSTrackingMouseEnteredAndExited).owner mouseExited:crossing(NSEventTypeMouseExited,
                                                                                             outside, window_)];
  inside_ = false;
}

void WindowDriver::down(double x, double y) {
  pretend_key(window_);
  post_mouse(NSEventTypeLeftMouseDown, x, y);
}
void WindowDriver::drag(double x, double y) { post_mouse(NSEventTypeLeftMouseDragged, x, y); }
void WindowDriver::up(double x, double y) { post_mouse(NSEventTypeLeftMouseUp, x, y); }

void WindowDriver::click(double x, double y) {
  move(x, y);
  spin(0.05);
  down(x, y);
  spin(0.05);
  up(x, y);
  spin(0.05);
}

void WindowDriver::quick_click(const Area& r) {
  move(r.cx(), r.cy());
  settle();
  down(r.cx(), r.cy());
  up(r.cx(), r.cy());
  spin(0.05);
}

@interface GestureEvent : NSEvent
@property(nonatomic) NSEventType kind;
@property(nonatomic) NSPoint place;
@property(nonatomic, strong) NSWindow* target;
@property(nonatomic) double dx, dy, zoom, stamp;
@property(nonatomic) NSEventPhase step;
@end

@implementation GestureEvent
- (NSEventType)type {
  return self.kind;
}
- (NSPoint)locationInWindow {
  return self.place;
}
- (NSWindow*)window {
  return self.target;
}
- (NSInteger)windowNumber {
  return self.target.windowNumber;
}
- (NSEventModifierFlags)modifierFlags {
  return 0;
}
- (NSTimeInterval)timestamp {
  return self.stamp;
}
- (CGFloat)scrollingDeltaX {
  return self.dx;
}
- (CGFloat)scrollingDeltaY {
  return self.dy;
}
- (CGFloat)deltaX {
  return self.dx / 10;
}
- (CGFloat)deltaY {
  return self.dy / 10;
}
- (BOOL)hasPreciseScrollingDeltas {
  return YES;
}
- (BOOL)isDirectionInvertedFromDevice {
  return YES;
}
- (CGFloat)magnification {
  return self.zoom;
}
- (NSEventPhase)phase {
  return self.step;
}
- (NSEventPhase)momentumPhase {
  return NSEventPhaseNone;
}
@end

static GestureEvent* gesture(NSEventType kind, NSPoint at, NSWindow* window, int i, int steps) {
  GestureEvent* event = [[GestureEvent alloc] init];
  event.kind = kind;
  event.place = at;
  event.target = window;
  event.stamp = now();
  event.step = i == 0 ? NSEventPhaseBegan : i + 1 == steps ? NSEventPhaseEnded : NSEventPhaseChanged;
  return event;
}

void WindowDriver::swipe(double x, double y, double dx, double dy, int steps) {
  move(x, y);
  spin(0.05);
  const NSPoint at = in_window(x, y);
  for (int i = 0; i < steps; ++i) {
    GestureEvent* event = gesture(NSEventTypeScrollWheel, at, window_, i, steps);
    event.dx = dx / steps;
    event.dy = dy / steps;
    [[window_.contentView hitTest:at] scrollWheel:event];
    spin(0.017);
  }
  spin(0.05);
}

void WindowDriver::pinch(double x, double y, double magnification, int steps) {
  move(x, y);
  spin(0.05);
  const NSPoint at = in_window(x, y);
  for (int i = 0; i < steps; ++i) {
    GestureEvent* event = gesture(NSEventTypeMagnify, at, window_, i, steps);
    event.zoom = magnification / steps;
    [[window_.contentView hitTest:at] magnifyWithEvent:event];
    spin(0.017);
  }
  spin(0.05);
}

void WindowDriver::wheel(double x, double y, int lines, NSEventModifierFlags flags) {
  move(x, y);
  spin(0.05);
  constexpr CGEventField kWindowField = static_cast<CGEventField>(51);
  const NSPoint at = in_window(x, y);
  const NSPoint on_screen = [window_ convertPointToScreen:at];
  CGEventRef raw = CGEventCreateScrollWheelEvent(nullptr, kCGScrollEventUnitLine, 1, lines);
  CGEventSetFlags(raw, CGEventFlags(flags));
  CGEventSetLocation(raw, CGPointMake(on_screen.x, NSMaxY(NSScreen.screens[0].frame) - on_screen.y));
  CGEventSetIntegerValueField(raw, kWindowField, window_.windowNumber);
  const auto set_window_location =
      reinterpret_cast<void (*)(CGEventRef, CGPoint)>(dlsym(RTLD_DEFAULT, "CGEventSetWindowLocation"));
  if (set_window_location == nullptr) throw std::runtime_error("cannot place a wheel event");
  set_window_location(raw, CGPointMake(at.x, window_.frame.size.height - at.y));
  NSEvent* event = [NSEvent eventWithCGEvent:raw];
  CFRelease(raw);
  if (event.window != window_ || event.type != NSEventTypeScrollWheel) throw std::runtime_error("no wheel event for the window");
  if (std::abs(event.locationInWindow.x - at.x) > 1 || std::abs(event.locationInWindow.y - at.y) > 1)
    throw std::runtime_error("the wheel event is in the wrong place");
  [NSApp sendEvent:event];
  spin(0.05);
}

void WindowDriver::post_flags(NSEventModifierFlags flags, unsigned short code) {
  held_ = flags;
  [NSApp postEvent:[NSEvent keyEventWithType:NSEventTypeFlagsChanged
                                    location:NSZeroPoint
                               modifierFlags:flags
                                   timestamp:now()
                                windowNumber:window_.windowNumber
                                     context:nil
                                  characters:@""
                 charactersIgnoringModifiers:@""
                                   isARepeat:NO
                                     keyCode:code]
           atStart:NO];
}

void WindowDriver::key(NSString* text, unsigned short code, NSEventModifierFlags flags) {
  pretend_key(window_);
  const std::array<std::pair<NSEventModifierFlags, unsigned short>, 4> modifiers{{{NSEventModifierFlagControl, 0x3B},
                                                                                  {NSEventModifierFlagOption, 0x3A},
                                                                                  {NSEventModifierFlagShift, 0x38},
                                                                                  {NSEventModifierFlagCommand, 0x37}}};
  NSEventModifierFlags down = 0;
  for (const auto& [flag, modifier_code] : modifiers)
    if (flags & flag) post_flags(down |= flag, modifier_code);
  for (const NSEventType type : {NSEventTypeKeyDown, NSEventTypeKeyUp}) {
    [NSApp postEvent:[NSEvent keyEventWithType:type
                                      location:NSZeroPoint
                                 modifierFlags:flags
                                     timestamp:now()
                                  windowNumber:window_.windowNumber
                                       context:nil
                                    characters:text
                   charactersIgnoringModifiers:text
                                     isARepeat:NO
                                       keyCode:code]
             atStart:NO];
    spin(0.04);
  }
  for (const auto& [flag, modifier_code] : modifiers)
    if (flags & flag) post_flags(down &= ~flag, modifier_code);
  spin(0.03);
}

void WindowDriver::repeat(NSString* text, unsigned short code, NSEventModifierFlags flags, int times) {
  pretend_key(window_);
  for (int i = 0; i <= times; ++i) {
    [NSApp postEvent:[NSEvent keyEventWithType:i < times ? NSEventTypeKeyDown : NSEventTypeKeyUp
                                      location:NSZeroPoint
                                 modifierFlags:flags
                                     timestamp:now()
                                  windowNumber:window_.windowNumber
                                       context:nil
                                    characters:text
                   charactersIgnoringModifiers:text
                                     isARepeat:i < times
                                       keyCode:code]
             atStart:NO];
    spin(0.04);
  }
}

void WindowDriver::post_key(NSEventType type, NSString* text, unsigned short code) {
  [NSApp postEvent:[NSEvent keyEventWithType:type
                                    location:NSZeroPoint
                               modifierFlags:0
                                   timestamp:now()
                                windowNumber:window_.windowNumber
                                     context:nil
                                  characters:text
                 charactersIgnoringModifiers:text
                                   isARepeat:NO
                                     keyCode:code]
           atStart:NO];
  spin(0.04);
}

void WindowDriver::hold(NSString* text, unsigned short code) {
  pretend_key(window_);
  post_key(NSEventTypeKeyDown, text, code);
}

void WindowDriver::let_go(NSString* text, unsigned short code) { post_key(NSEventTypeKeyUp, text, code); }

void WindowDriver::type(const std::string& text) {
  static const std::map<char, unsigned short> codes{{'a', 0x00}, {'c', 0x08}, {'e', 0x0e}, {'i', 0x22}, {'l', 0x25},
                                                    {'n', 0x2d}, {'o', 0x1f}, {'s', 0x01}, {'t', 0x11}, {'v', 0x09}};
  for (const char c : text) {
    const auto code = codes.find(c);
    key([NSString stringWithFormat:@"%c", c], code == codes.end() ? 0x32 : code->second);
  }
}
