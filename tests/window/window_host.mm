// SPDX-License-Identifier: GPL-3.0-or-later
#include "window_host.h"

#import <AppKit/AppKit.h>
#import <objc/runtime.h>

#include <cstdlib>
#include <cstring>
#include <vector>

namespace {
std::vector<NSWindow*>& windows() {
  static std::vector<NSWindow*> w;
  return w;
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

}
