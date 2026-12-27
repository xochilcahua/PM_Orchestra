// SPDX-License-Identifier: GPL-3.0-or-later
#include "window_host.h"

#import <AppKit/AppKit.h>
#import <objc/runtime.h>

#include <cstdlib>
#include <cstring>
#include <vector>

@protocol PmoTicking
- (void)tick;
@end

@protocol PmoShutdownProbes
- (void)leaving:(NSNotification*)notification;
- (void)savePatch:(id)sender;
@end

namespace {
std::vector<NSWindow*>& windows() {
  static std::vector<NSWindow*> w;
  return w;
}
using RemoveFromSuperviewFn = void (*)(id, SEL);
RemoveFromSuperviewFn g_orig_remove_from_superview = nullptr;
bool g_fire_callbacks_on_removal = false;

void probed_remove_from_superview(id self, SEL cmd) {
  if (g_fire_callbacks_on_removal) {
    NSView* parent = [static_cast<NSView*>(self) superview];
    if (parent != nil) {
      if ([parent respondsToSelector:@selector(tick)])
        [static_cast<id<PmoTicking>>(parent) tick];
      if ([parent respondsToSelector:@selector(leaving:)])
        [static_cast<id<PmoShutdownProbes>>(parent) leaving:[NSNotification notificationWithName:NSApplicationWillTerminateNotification object:NSApp]];
      [parent viewDidChangeBackingProperties];
      if ([parent respondsToSelector:@selector(savePatch:)])
        [static_cast<id<PmoShutdownProbes>>(parent) savePatch:nil];
    }
  }
  g_orig_remove_from_superview(self, cmd);
}
}

extern "C" {

void* pmo_test_window_create(uint32_t width, uint32_t height) {
  @autoreleasepool {
    [NSApplication sharedApplication];
    NSWindow* window = [[NSWindow alloc]
        initWithContentRect:NSMakeRect(0, 0, double(width), double(height))
                  styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable)
                    backing:NSBackingStoreBuffered
                      defer:NO];
    NSView* view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, double(width), double(height))];
    window.contentView = view;
    [window setReleasedWhenClosed:NO];
    [window makeKeyAndOrderFront:nil];
    windows().push_back(window);
    return (__bridge void*)view;
  }
}

void pmo_test_window_destroy(void* p) {
  @autoreleasepool {
    NSView* view = (__bridge NSView*)p;
    NSWindow* window = view.window;
    if (window != nil) {
      [window orderOut:nil];
      [window close];
      auto& all = windows();
      for (auto it = all.begin(); it != all.end(); ++it) {
        if (*it == window) {
          all.erase(it);
          break;
        }
      }
    }
  }
}

static void pmo_display_tree(NSView* view) {
  for (NSView* sub in view.subviews) pmo_display_tree(sub);
  view.needsDisplay = YES;
  [view display];
}

void pmo_test_window_pump(void* p) {
  @autoreleasepool {
    NSView* view = (__bridge NSView*)p;
    NSWindow* window = view.window;
    if (window != nil) {
      pmo_display_tree(window.contentView);
      [window displayIfNeeded];
    }
  }
}

static void pmo_fire_tree(NSView* view) {
  for (NSView* sub in [view.subviews copy]) pmo_fire_tree(sub);
  if ([view respondsToSelector:@selector(tick)]) [static_cast<id<PmoTicking>>(view) tick];
}

void pmo_test_window_fire_timers(void) {
  @autoreleasepool {
    for (NSWindow* window : windows()) pmo_fire_tree(window.contentView);
  }
}

void pmo_test_window_resize(void* p, uint32_t width, uint32_t height) {
  @autoreleasepool {
    NSView* view = (__bridge NSView*)p;
    [view.window setContentSize:NSMakeSize(double(width), double(height))];
  }
}

void pmo_test_announce_quit(void) {
  [NSNotificationCenter.defaultCenter postNotificationName:NSApplicationWillTerminateNotification object:NSApp];
}

static NSView* pmo_find_drawing_view(NSView* view) {
  if ([NSStringFromClass(view.class) hasSuffix:@"PuglWrapperView"]) return view;
  for (NSView* sub in view.subviews)
    if (NSView* found = pmo_find_drawing_view(sub)) return found;
  return nil;
}

void* pmo_test_keep_drawing_view(void* view) {
  return const_cast<void*>(CFBridgingRetain(pmo_find_drawing_view((__bridge NSView*)view)));
}

void pmo_test_let_go(void* kept) { CFRelease(kept); }

void pmo_test_announce_screen_change(void) {
  @autoreleasepool {
    NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
    NSWindow* other = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 40, 40)
                                                  styleMask:NSWindowStyleMaskBorderless
                                                    backing:NSBackingStoreBuffered
                                                      defer:YES];
    [other setReleasedWhenClosed:NO];
    [center postNotificationName:NSWindowDidChangeScreenNotification object:other];
    [center postNotificationName:NSApplicationDidChangeScreenParametersNotification object:NSApp];
  }
}

bool pmo_test_window_leave_screen(void* p) {
  NSWindow* window = ((__bridge NSView*)p).window;
  [window orderOut:nil];
  [window setFrameOrigin:NSMakePoint(-30000.0, -30000.0)];
  return window != nil && window.screen == nil;
}

void pmo_test_run_loop(double seconds) {
  NSDate* end = [NSDate dateWithTimeIntervalSinceNow:seconds];
  while (end.timeIntervalSinceNow > 0.0) {
    @autoreleasepool {
      NSEvent* event = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:end inMode:NSDefaultRunLoopMode dequeue:YES];
      if (event != nil) [NSApp sendEvent:event];
      [NSApp updateWindows];
    }
  }
}

bool pmo_test_objc_class_exists(const char* name) {
  return objc_getClass(name) != nullptr;
}

bool pmo_test_objc_prefixed_class_exists(const char* suffix) {
  const int count = objc_getClassList(nullptr, 0);
  if (count <= 0) return false;
  __unsafe_unretained Class* classes =
      static_cast<__unsafe_unretained Class*>(std::malloc(sizeof(Class) * size_t(count)));
  if (classes == nullptr) return false;
  const int got = objc_getClassList(classes, count);
  const size_t n = strlen(suffix);
  bool found = false;
  for (int i = 0; i < got; ++i) {
    const char* name = class_getName(classes[size_t(i)]);
    if (name == nullptr) continue;
    const size_t len = strlen(name);
    if (len < n + 4) continue;
    if (strncmp(name, "PMO_", 4) != 0) continue;
    if (strcmp(name + len - n, suffix) == 0) {
      found = true;
      break;
    }
  }
  std::free(classes);
  return found;
}

void pmo_test_fire_mac_callbacks_on_pugl_removal(bool on) {
  if (on && g_orig_remove_from_superview == nullptr) {
    Class cls = objc_getClass("PMO_pmorchestra_PuglWrapperView");
    if (cls != nullptr) {
      Method method = class_getInstanceMethod(cls, @selector(removeFromSuperview));
      if (method != nullptr) {
        g_orig_remove_from_superview =
            reinterpret_cast<RemoveFromSuperviewFn>(method_getImplementation(method));
        method_setImplementation(method, reinterpret_cast<IMP>(&probed_remove_from_superview));
      }
    }
  }
  g_fire_callbacks_on_removal = on;
}

}
