// SPDX-License-Identifier: GPL-3.0-or-later
#include "pmo_mac_view.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string_view>
#include <utility>

#import <AppKit/AppKit.h>
#include <dlfcn.h>
#include <mach-o/loader.h>
#include <objc/runtime.h>

@interface PMO_HOST_VIEW_CLASS : NSView {
 @public
  pmo::gui::MacViewCallbacks callbacks;
  NSView* child;
  NSTimer* timer;
  NSMenuItem* newItem;
  NSMenuItem* openItem;
  NSMenuItem* saveItem;
  NSMenuItem* saveAsItem;
  NSMenuItem* editMenu;
  NSMenuItem* viewMenu;
  id openTarget;
  id saveAsTarget;
  SEL openAction;
  SEL saveAsAction;
  BOOL ownsWindow;
  BOOL fullScreen;
  BOOL passingOn;
  NSSize minimumSize;
}
- (void)tick;
- (void)fillParent;
- (void)placeWithSize:(NSSize)size;
- (void)adoptWindow;
- (void)takeFileMenu;
- (BOOL)isFullScreen;
- (void)returnFileMenu;
- (void)addEditAndViewMenus;
- (void)removeEditAndViewMenus;
- (BOOL)hasTheKeys;
- (BOOL)passCommandOn:(NSEvent*)event;
@end

namespace {

NSMenuItem* find_menu_item(NSMenu* menu, SEL action) {
  for (NSMenuItem* item in [menu itemArray]) {
    if ([item action] == action) return item;
    if (NSMenuItem* found = [item hasSubmenu] ? find_menu_item([item submenu], action) : nil) return found;
  }
  return nil;
}

struct EditCommand {
  NSString* title;
  SEL action;
  NSString* key;
  pmo::gui::MacCommand command;
};

const EditCommand* edit_commands(size_t* count) {
  using pmo::gui::MacCommand;
  static const EditCommand commands[] = {
      {@"Undo", @selector(undo:), @"z", MacCommand::Undo},
      {@"Redo", @selector(redo:), @"Z", MacCommand::Redo},
      {@"Cut", @selector(cut:), @"x", MacCommand::Cut},
      {@"Copy", @selector(copy:), @"c", MacCommand::Copy},
      {@"Paste", @selector(paste:), @"v", MacCommand::Paste},
      {@"Duplicate", @selector(duplicate:), @"d", MacCommand::Duplicate},
      {@"Select All", @selector(selectAll:), @"a", MacCommand::SelectAll},
  };
  *count = std::size(commands);
  return commands;
}

bool is_edit_action(SEL action) {
  size_t count = 0;
  const EditCommand* commands = edit_commands(&count);
  return std::any_of(commands, commands + count, [action](const EditCommand& c) { return c.action == action; });
}

NSMenuItem* new_menu(NSString* title) {
  NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:title action:nil keyEquivalent:@""];
  NSMenu* menu = [[NSMenu alloc] initWithTitle:title];
  [item setSubmenu:menu];
  [menu release];
  return item;
}

bool is_reapers_text_field_question(const void* address) {
  Dl_info image{};
  if (dladdr(address, &image) == 0 || image.dli_fbase == nullptr || image.dli_fname == nullptr ||
      image.dli_sname == nullptr)
    return false;
  if (static_cast<const mach_header*>(image.dli_fbase)->filetype != MH_EXECUTE) return false;
  const std::string_view path = image.dli_fname;
  return path.substr(path.rfind('/') + 1) == "REAPER" &&
         std::string_view(image.dli_sname).find("Mac_IsWindowTextField") != std::string_view::npos &&
         [[[NSBundle mainBundle] bundleIdentifier] isEqualToString:@"com.cockos.reaper"];
}

bool window_uses_key(NSEvent* event, bool standalone, bool edits_text) {
  const NSEventModifierFlags flags = [event modifierFlags];
  const bool command = (flags & NSEventModifierFlagCommand) != 0;
  const bool control = (flags & NSEventModifierFlagControl) != 0;
  if (command == control || (flags & NSEventModifierFlagOption) != 0) return false;
  const bool shift = (flags & NSEventModifierFlagShift) != 0;
  const bool only_text = command && !standalone;
  if (only_text && !edits_text) return false;
  NSString* key = [[event charactersIgnoringModifiers] lowercaseString];
  if ([key length] != 1) return false;
  NSString* used = only_text ? (shift ? @"z" : @"acvxz") : shift ? @"zs" : standalone ? @"zycvxdasonk" : @"zycvxdason";
  return [used rangeOfString:key].location != NSNotFound;
}

}

@implementation PMO_HOST_VIEW_CLASS

- (BOOL)isFlipped {
  return YES;
}

- (BOOL)isKindOfClass:(Class)asked {
  if ([super isKindOfClass:asked]) return YES;
  return asked == [NSTextView class] && callbacks.edits_text && callbacks.edits_text() &&
         is_reapers_text_field_question(__builtin_return_address(0));
}

- (void)tick {
  if (callbacks.tick) callbacks.tick();
}

- (void)setFrameSize:(NSSize)size {
  [super setFrameSize:size];
  [child updateTrackingAreas];
}

- (void)placeWithSize:(NSSize)size {
  NSView* parent = [self superview];
  const NSRect bounds = parent != nil ? [parent bounds] : NSZeroRect;
  if (std::fabs(bounds.size.width - size.width) < 1.0 && std::fabs(bounds.size.height - size.height) < 1.0) {
    [self setFrame:bounds];
    return;
  }
  const CGFloat y = parent == nil || [parent isFlipped] ? 0.0 : bounds.size.height - size.height;
  [self setFrame:NSMakeRect(0.0, y, size.width, size.height)];
}

- (void)fillParent {
  const NSRect bounds = [[self superview] bounds];
  if (bounds.size.width >= 1.0 && bounds.size.height >= 1.0) [self setFrame:bounds];
}

- (void)parentFrameChanged:(NSNotification*)notification {
  (void)notification;
  [self fillParent];
}

- (void)leaving:(NSNotification*)notification {
  if ([notification object] != NSApp && [notification object] != [self window]) return;
  if (callbacks.before_leaving) callbacks.before_leaving();
}

- (BOOL)isFullScreen {
  NSWindow* window = [self window];
  if (window != nil) fullScreen = ([window styleMask] & NSWindowStyleMaskFullScreen) != 0;
  return fullScreen;
}

- (void)viewWillMoveToWindow:(NSWindow*)window {
  [self isFullScreen];
  [super viewWillMoveToWindow:window];
}

- (void)viewDidMoveToWindow {
  [super viewDidMoveToWindow];
  NSWindow* window = [self window];
  if (window == nil) return;
  if (ownsWindow) [self adoptWindow];
  if (child != nil && [window firstResponder] == window) [window makeFirstResponder:child];
  [child updateTrackingAreas];
  if (callbacks.screen_changed) callbacks.screen_changed();
}

- (void)viewDidChangeBackingProperties {
  [super viewDidChangeBackingProperties];
  if (callbacks.screen_changed) callbacks.screen_changed();
}

- (void)magnifyWithEvent:(NSEvent*)event {
  const NSPoint at = [self convertPoint:[event locationInWindow] fromView:nil];
  if (callbacks.pinch) callbacks.pinch(float(at.x), float(at.y), float(std::max(0.1, 1.0 + [event magnification])));
}

- (BOOL)hasTheKeys {
  if (child == nil || [self isHiddenOrHasHiddenAncestor]) return NO;
  NSResponder* focused = [[self window] firstResponder];
  if (focused == child || focused == [self window]) return YES;
  return [focused isKindOfClass:[NSView class]] && [self isDescendantOf:static_cast<NSView*>(focused)];
}

- (BOOL)performKeyEquivalent:(NSEvent*)event {
  if (window_uses_key(event, ownsWindow, callbacks.edits_text && callbacks.edits_text()) && [self hasTheKeys]) {
    if ([[self window] firstResponder] != child) [[self window] makeFirstResponder:child];
    [child keyDown:event];
    return YES;
  }
  return [super performKeyEquivalent:event];
}

- (BOOL)passCommandOn:(NSEvent*)event {
  if (ownsWindow || [event type] != NSEventTypeKeyDown) return NO;
  if (([event modifierFlags] & NSEventModifierFlagCommand) == 0) return NO;
  if (window_uses_key(event, NO, callbacks.edits_text && callbacks.edits_text())) return NO;
  if (passingOn) return YES;
  passingOn = YES;
  [[self retain] autorelease];
  [[self nextResponder] keyDown:event];
  passingOn = NO;
  return YES;
}

- (void)newPatch:(id)sender {
  (void)sender;
  if (callbacks.command) callbacks.command(pmo::gui::MacCommand::New);
}

- (void)openPatch:(id)sender {
  (void)sender;
  if (callbacks.command) callbacks.command(pmo::gui::MacCommand::Open);
}

- (void)savePatch:(id)sender {
  (void)sender;
  if (callbacks.command) callbacks.command(pmo::gui::MacCommand::Save);
}

- (void)savePatchAs:(id)sender {
  (void)sender;
  if (callbacks.command) callbacks.command(pmo::gui::MacCommand::SaveAs);
}

- (BOOL)respondsToSelector:(SEL)action {
  return (ownsWindow || !is_edit_action(action)) && [super respondsToSelector:action];
}

- (void)runEditCommand:(SEL)action {
  size_t count = 0;
  const EditCommand* commands = edit_commands(&count);
  for (size_t i = 0; i < count; ++i)
    if (commands[i].action == action && callbacks.command) callbacks.command(commands[i].command);
}

- (void)undo:(id)sender {
  (void)sender;
  [self runEditCommand:_cmd];
}

- (void)redo:(id)sender {
  (void)sender;
  [self runEditCommand:_cmd];
}

- (void)cut:(id)sender {
  (void)sender;
  [self runEditCommand:_cmd];
}

- (void)copy:(id)sender {
  (void)sender;
  [self runEditCommand:_cmd];
}

- (void)paste:(id)sender {
  (void)sender;
  [self runEditCommand:_cmd];
}

- (void)duplicate:(id)sender {
  (void)sender;
  [self runEditCommand:_cmd];
}

- (void)selectAll:(id)sender {
  (void)sender;
  [self runEditCommand:_cmd];
}

- (void)adoptWindow {
  NSWindow* window = [self window];
  [window setContentMinSize:minimumSize];
  [window setCollectionBehavior:[window collectionBehavior] | NSWindowCollectionBehaviorFullScreenPrimary];
  [self takeFileMenu];
  [self addEditAndViewMenus];
}

- (void)addEditAndViewMenus {
  NSMenu* bar = [NSApp mainMenu];
  if (bar == nil || editMenu != nil) return;
  editMenu = new_menu(@"Edit");
  size_t count = 0;
  const EditCommand* commands = edit_commands(&count);
  for (size_t i = 0; i < count; ++i) {
    if (commands[i].action == @selector(cut:)) [[editMenu submenu] addItem:[NSMenuItem separatorItem]];
    [[editMenu submenu] addItemWithTitle:commands[i].title action:commands[i].action keyEquivalent:commands[i].key];
  }
  viewMenu = new_menu(@"View");
  NSMenuItem* fullScreenItem = [[viewMenu submenu] addItemWithTitle:@"Enter Full Screen"
                                                             action:@selector(toggleFullScreen:)
                                                      keyEquivalent:@"f"];
  [fullScreenItem setKeyEquivalentModifierMask:NSEventModifierFlagControl | NSEventModifierFlagCommand];
  const NSInteger file = [bar indexOfItemWithTitle:@"File"];
  const NSInteger at = file < 0 ? std::min<NSInteger>(1, [bar numberOfItems]) : file + 1;
  [bar insertItem:editMenu atIndex:at];
  [bar insertItem:viewMenu atIndex:at + 1];
}

- (void)removeEditAndViewMenus {
  for (NSMenuItem* item : {editMenu, viewMenu}) {
    if (item == nil) continue;
    [[item menu] removeItem:item];
    [item release];
  }
  editMenu = viewMenu = nil;
}

- (void)takeFileMenu {
  if (openItem != nil || saveAsItem != nil) return;
  openItem = [find_menu_item([NSApp mainMenu], NSSelectorFromString(@"openWrapperFile:")) retain];
  saveAsItem = [find_menu_item([NSApp mainMenu], NSSelectorFromString(@"streamWrapperFileAs:")) retain];
  if (openItem != nil) {
    openTarget = [openItem target];
    openAction = [openItem action];
    [openItem setTarget:self];
    [openItem setAction:@selector(openPatch:)];
    NSMenu* menu = [openItem menu];
    newItem = [[NSMenuItem alloc] initWithTitle:@"New" action:@selector(newPatch:) keyEquivalent:@"n"];
    [newItem setTarget:self];
    [menu insertItem:newItem atIndex:[menu indexOfItem:openItem]];
  }
  if (saveAsItem == nil) return;
  saveAsTarget = [saveAsItem target];
  saveAsAction = [saveAsItem action];
  [saveAsItem setTarget:self];
  [saveAsItem setAction:@selector(savePatchAs:)];
  NSMenu* menu = [saveAsItem menu];
  saveItem = [[NSMenuItem alloc] initWithTitle:@"Save" action:@selector(savePatch:) keyEquivalent:@"s"];
  [saveItem setTarget:self];
  [menu insertItem:saveItem atIndex:[menu indexOfItem:saveAsItem]];
}

- (void)returnFileMenu {
  [openItem setTarget:openTarget];
  [openItem setAction:openAction];
  [saveAsItem setTarget:saveAsTarget];
  [saveAsItem setAction:saveAsAction];
  for (NSMenuItem* item : {newItem, saveItem})
    if (item != nil) [[item menu] removeItem:item];
  [newItem release];
  [openItem release];
  [saveItem release];
  [saveAsItem release];
  newItem = openItem = saveItem = saveAsItem = nil;
}

@end

namespace pmo::gui {

namespace {

PMO_HOST_VIEW_CLASS* host_view(const MacView* view) {
  return reinterpret_cast<PMO_HOST_VIEW_CLASS*>(const_cast<MacView*>(view));
}

using KeyDown = void (*)(id, SEL, NSEvent*);
KeyDown g_drawing_view_key_down = nullptr;

void key_down_after_host_chords(id view, SEL name, NSEvent* event) {
  NSView* parent = [static_cast<NSView*>(view) superview];
  if ([parent isMemberOfClass:[PMO_HOST_VIEW_CLASS class]] &&
      [static_cast<PMO_HOST_VIEW_CLASS*>(parent) passCommandOn:event])
    return;
  g_drawing_view_key_down(view, name, event);
}

void offer_chords_to_host_first(Class drawing_view) {
  if (g_drawing_view_key_down != nullptr) return;
  Method method = class_getInstanceMethod(drawing_view, @selector(keyDown:));
  g_drawing_view_key_down = reinterpret_cast<KeyDown>(method_getImplementation(method));
  method_setImplementation(method, reinterpret_cast<IMP>(&key_down_after_host_chords));
}

}

MacView* mac_view_create(uintptr_t parent, uint32_t width, uint32_t height, MacViewCallbacks callbacks) {
  NSView* owner = reinterpret_cast<NSView*>(parent);
  if (owner == nil) return nullptr;
  PMO_HOST_VIEW_CLASS* view =
      [[PMO_HOST_VIEW_CLASS alloc] initWithFrame:NSMakeRect(0.0, 0.0, double(width), double(height))];
  if (view == nil) return nullptr;
  view->callbacks = std::move(callbacks);
  [view setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
  [owner addSubview:view];
  [view fillParent];
  [owner setPostsFrameChangedNotifications:YES];
  [[NSNotificationCenter defaultCenter] addObserver:view
                                           selector:@selector(parentFrameChanged:)
                                               name:NSViewFrameDidChangeNotification
                                             object:owner];
  for (NSNotificationName name in @[ NSApplicationWillTerminateNotification, NSWindowWillEnterFullScreenNotification ])
    [[NSNotificationCenter defaultCenter] addObserver:view selector:@selector(leaving:) name:name object:nil];
  return reinterpret_cast<MacView*>(view);
}

void mac_view_stop(MacView* handle) {
  if (handle == nullptr) return;
  PMO_HOST_VIEW_CLASS* view = host_view(handle);
  [view->timer invalidate];
  view->timer = nil;
  view->child = nil;
  view->callbacks = {};
  [[NSNotificationCenter defaultCenter] removeObserver:view];
}

void mac_view_destroy(MacView* handle) {
  if (handle == nullptr) return;
  PMO_HOST_VIEW_CLASS* view = host_view(handle);
  mac_view_stop(handle);
  [view returnFileMenu];
  [view removeEditAndViewMenus];
  [view removeFromSuperview];
  [view release];
}

uintptr_t mac_view_native(const MacView* view) { return reinterpret_cast<uintptr_t>(view); }

void mac_stop_notifications(uintptr_t view) {
  if (view != 0) [[NSNotificationCenter defaultCenter] removeObserver:reinterpret_cast<NSView*>(view)];
}

void mac_view_embed(MacView* handle, uintptr_t child) {
  PMO_HOST_VIEW_CLASS* view = host_view(handle);
  view->child = reinterpret_cast<NSView*>(child);
  offer_chords_to_host_first([view->child class]);
  [view->child setTranslatesAutoresizingMaskIntoConstraints:YES];
  [view->child setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
  [view->child setFrame:[view bounds]];
  [view->child updateTrackingAreas];
}

void mac_view_start_timer(MacView* handle, double seconds) {
  PMO_HOST_VIEW_CLASS* view = host_view(handle);
  [view->timer invalidate];
  view->timer = [NSTimer timerWithTimeInterval:seconds
                                       repeats:YES
                                         block:^(NSTimer*) {
                                           [host_view(handle) tick];
                                         }];
  [[NSRunLoop mainRunLoop] addTimer:view->timer forMode:NSRunLoopCommonModes];
}

void mac_view_set_size(MacView* view, uint32_t width, uint32_t height) {
  [host_view(view) placeWithSize:NSMakeSize(double(width), double(height))];
}

void mac_view_get_size(const MacView* view, uint32_t* width, uint32_t* height) {
  const NSSize size = [host_view(view) bounds].size;
  *width = uint32_t(std::max(1.0, std::round(size.width)));
  *height = uint32_t(std::max(1.0, std::round(size.height)));
}

void mac_view_set_hidden(MacView* view, bool hidden) { [host_view(view) setHidden:hidden]; }

void mac_view_refresh_surface(MacView* view) {
  for (NSView* drawing in [host_view(view)->child subviews]) {
    if ([drawing isKindOfClass:[NSOpenGLView class]]) [static_cast<NSOpenGLView*>(drawing) reshape];
    [drawing setNeedsDisplay:YES];
  }
}

void mac_view_own_window(MacView* handle, uint32_t min_width, uint32_t min_height) {
  PMO_HOST_VIEW_CLASS* view = host_view(handle);
  view->ownsWindow = YES;
  view->minimumSize = NSMakeSize(double(min_width), double(min_height));
  if ([view window] != nil) [view adoptWindow];
}

bool mac_view_full_screen(const MacView* view) { return [host_view(view) isFullScreen]; }

bool mac_view_exceeds_parent(const MacView* view) {
  const NSSize size = [host_view(view) frame].size;
  const NSSize parent = [[host_view(view) superview] bounds].size;
  if (parent.width < 1.0 || parent.height < 1.0) return false;
  return size.width >= parent.width + 1.0 || size.height >= parent.height + 1.0;
}

void mac_screen_limit(uint32_t* width, uint32_t* height) {
  NSScreen* screen = [NSScreen mainScreen];
  if (screen == nil) return;
  const NSRect content = [NSWindow contentRectForFrameRect:[screen visibleFrame] styleMask:NSWindowStyleMaskTitled];
  *width = std::min(*width, uint32_t(std::max(1.0, content.size.width)));
  *height = std::min(*height, uint32_t(std::max(1.0, content.size.height)));
}

bool mac_key_repeats() {
  NSEvent* event = [NSApp currentEvent];
  return [event type] == NSEventTypeKeyDown && [event isARepeat];
}

bool mac_tracks_menu_or_window() {
  return [[[NSRunLoop currentRunLoop] currentMode] isEqualToString:NSEventTrackingRunLoopMode];
}

std::string mac_clipboard_text() {
  @autoreleasepool {
    NSString* text = [[NSPasteboard generalPasteboard] stringForType:NSPasteboardTypeString];
    return text != nil ? std::string([text UTF8String]) : std::string();
  }
}

void mac_set_clipboard_text(const char* text) {
  @autoreleasepool {
    NSString* value = text != nullptr ? [NSString stringWithUTF8String:text] : nil;
    if (value == nil) return;
    NSPasteboard* board = [NSPasteboard generalPasteboard];
    [board clearContents];
    [board setString:value forType:NSPasteboardTypeString];
  }
}

}
