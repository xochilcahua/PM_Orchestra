// SPDX-License-Identifier: GPL-3.0-or-later
#include "rig.h"

#include <cmath>
#include <stdexcept>

std::unique_ptr<FormatHost> make_host() {
  const std::string assets = PMO_WINDOW_ASSETS;
  if (g_format == "clap") return make_clap_host(assets, true, false);
  if (g_format == "clap_no_timer") return make_clap_host(assets, false, false);
  if (g_format == "standalone") return make_clap_host(assets, false, true);
  if (g_format == "vst3") return make_vst3_host(assets, true);
  if (g_format == "vst3_inactive") return make_vst3_host(assets, false);
  if (g_format == "auv2") return make_au_host(assets);
  throw std::runtime_error("--format=clap|clap_no_timer|standalone|vst3|vst3_inactive|auv2");
}

Rig::Rig(const std::string& patch, int slot) : host(make_host()), slot_(slot) {
  if (!patch.empty()) host->load(patch);
  open();
}

Rig::~Rig() { close(); }

void Rig::open() {
  @autoreleasepool {
    window_ = (__bridge_transfer NSWindow*)host->make_window(slot_);
    host->open((__bridge void*)window_);
    const NSSize content = window_.contentView.bounds.size;
    [window_ setFrame:[window_ frameRectForContentRect:hidden_frame(content, slot_)] display:YES];
    [window_ makeKeyAndOrderFront:nil];
    pretend_key(window_);
    [window_ orderFrontRegardless];
    driver_ = std::make_unique<WindowDriver>(window_);
    mouse = driver_.get();
    spin_until(0.6, [&] { return mouse->frames() > 0; });
    mouse->settle();
  }
}

void Rig::close() {
  if (window_ == nil) return;
  @autoreleasepool {
    host->close();
    [window_ close];
    window_ = nil;
    driver_.reset();
    mouse = nullptr;
  }
  spin(0.02);
}

void Rig::follow_window() {
  const ViewSize now = size();
  host->window_resized(now.w, now.h);
  spin(0.03);
  mouse->settle();
}

void Rig::resize(uint32_t w, uint32_t h) {
  [window_ setFrame:[window_ frameRectForContentRect:hidden_frame(NSMakeSize(w, h), slot_)] display:YES];
  follow_window();
}

void Rig::resize_and_close(uint32_t w, uint32_t h) {
  [window_ setFrame:[window_ frameRectForContentRect:hidden_frame(NSMakeSize(w, h), slot_)] display:NO];
  host->window_resized(w, h);
  close();
}

ViewSize Rig::size() const {
  const NSSize s = window_.contentView.bounds.size;
  return {uint32_t(std::lround(s.width)), uint32_t(std::lround(s.height))};
}

Area Rig::aim(const std::string& control) { return layout()->at(control); }

Area Rig::aim_preset_bay(const std::string& control) { return layout_of({}, size(), '3')->at(control); }

Area Rig::aim_settings(const std::string& control) { return layout_of(host->save(), size(), 's')->at(control); }

Shot Rig::picture() const {
  driver_->settle(0.5);
  return driver_->picture();
}

nlohmann::json Rig::state() {
  spin(0.05);
  return nlohmann::json::parse(host->save());
}
