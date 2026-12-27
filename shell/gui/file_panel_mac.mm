// SPDX-License-Identifier: GPL-3.0-or-later
#include "file_panel.h"

#import <Cocoa/Cocoa.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include <cstdlib>
#include <memory>
#include <string_view>
#include <utility>

namespace pmo::gui {

namespace {

bool panels_disabled() {
  const char* mode = std::getenv("PMO_FILE_PANEL");
  return mode != nullptr && std::string_view(mode) == "off";
}

NSString* to_ns(const std::string& text) {
  NSString* converted = [NSString stringWithUTF8String:text.c_str()];
  return converted != nil ? converted : @"";
}

NSURL* nearest_folder(std::filesystem::path folder) {
  std::error_code ec;
  while (!folder.empty() && !std::filesystem::is_directory(folder, ec)) {
    const std::filesystem::path parent = folder.parent_path();
    if (parent == folder) break;
    folder = parent;
  }
  if (folder.empty()) return [NSURL fileURLWithPath:NSHomeDirectory() isDirectory:YES];
  return [NSURL fileURLWithPath:to_ns(folder.string()) isDirectory:YES];
}

NSSavePanel* make_panel(const ui::FileRequest& request) {
  const bool table = request.purpose == ui::FilePurpose::SaveModeTable;
  if (request.purpose == ui::FilePurpose::SavePatch || table) {
    NSSavePanel* panel = [NSSavePanel savePanel];
    panel.title = table ? @"Export Mode Table" : @"Save Patch";
    panel.message = table ? @"Save the Mode Table" : @"Save the Patch";
    panel.nameFieldStringValue = to_ns(request.name);
    panel.allowedContentTypes = @[ UTTypeJSON ];
    panel.canCreateDirectories = YES;
    return panel;
  }
  NSOpenPanel* panel = [NSOpenPanel openPanel];
  const bool folder = request.purpose == ui::FilePurpose::ChooseFolder;
  panel.canChooseFiles = !folder;
  panel.canChooseDirectories = folder;
  panel.canCreateDirectories = folder;
  panel.allowsMultipleSelection = NO;
  switch (request.purpose) {
    case ui::FilePurpose::ChooseFolder:
      panel.title = @"Choose Patch Folder";
      panel.message = @"Choose the folder for your Patches";
      panel.prompt = @"Choose";
      break;
    case ui::FilePurpose::OpenModeTable:
      panel.title = @"Import Mode Table";
      panel.message = @"Open a Mode Table";
      panel.allowedContentTypes = @[ UTTypeJSON ];
      break;
    case ui::FilePurpose::OpenWavetable: {
      panel.title = @"Import Wavetable";
      panel.message = @"Open a Wavetable (.wav or .wt)";
      UTType* wt = [UTType typeWithFilenameExtension:@"wt"];
      panel.allowedContentTypes = wt != nil ? @[ UTTypeWAV, wt ] : @[ UTTypeWAV ];
      break;
    }
    default:
      panel.title = @"Open Patch";
      panel.message = @"Open a Patch";
      panel.allowedContentTypes = @[ UTTypeJSON ];
      break;
  }
  return panel;
}

class MacFilePanel : public std::enable_shared_from_this<MacFilePanel> {
 public:
  ~MacFilePanel() { dismiss(); }

  bool open(const ui::FileRequest& request, ui::FileAnswer answer) {
    if (busy_) return false;
    busy_ = true;
    NSWindow* parent = NSApp.keyWindow;
    const std::weak_ptr<MacFilePanel> weak = weak_from_this();
    const ui::FileRequest wanted = request;
    dispatch_async(dispatch_get_main_queue(), ^{
      if (const auto self = weak.lock()) self->present(wanted, answer, parent);
    });
    return true;
  }

 private:
  void present(const ui::FileRequest& request, ui::FileAnswer answer, NSWindow* parent) {
    panel_ = make_panel(request);
    panel_.directoryURL = nearest_folder(request.folder);
    const std::weak_ptr<MacFilePanel> weak = weak_from_this();
    void (^finished)(NSModalResponse) = ^(NSModalResponse response) {
      const auto self = weak.lock();
      if (!self || self->panel_ == nil) return;
      NSURL* url = response == NSModalResponseOK ? self->panel_.URL : nil;
      self->panel_ = nil;
      self->busy_ = false;
      if (url != nil && url.fileURL)
        answer(std::filesystem::path(url.fileSystemRepresentation));
      else
        answer(std::nullopt);
    };
    if (parent != nil && parent.visible && parent.attachedSheet == nil && !parent.sheet)
      [panel_ beginSheetModalForWindow:parent completionHandler:finished];
    else
      [panel_ beginWithCompletionHandler:finished];
  }

  void dismiss() {
    NSSavePanel* panel = panel_;
    panel_ = nil;
    if (panel == nil) return;
    if (panel.sheetParent != nil) [panel.sheetParent endSheet:panel returnCode:NSModalResponseCancel];
    [panel orderOut:nil];
  }

  NSSavePanel* panel_ = nil;
  bool busy_ = false;
};

}

ui::FilePanel native_file_panel() {
  if (panels_disabled()) return {};
  const auto panel = std::make_shared<MacFilePanel>();
  return [panel](const ui::FileRequest& request, ui::FileAnswer answer) {
    return panel->open(request, std::move(answer));
  };
}

ui::TrashFile native_trash() {
  return [](const std::filesystem::path& path, std::string& error) {
    NSURL* url = [NSURL fileURLWithPath:to_ns(path.string()) isDirectory:NO];
    NSError* problem = nil;
    if ([NSFileManager.defaultManager trashItemAtURL:url resultingItemURL:nil error:&problem]) return true;
    error = problem != nil ? problem.localizedDescription.UTF8String : "Cannot move the file to the Trash";
    return false;
  };
}

}
