// SPDX-License-Identifier: GPL-3.0-or-later
#include "format_host.h"
#include "mac_window.h"

#include <clap/clap.h>
#include <clapwrapper/wrapper_host.h>
#include <dlfcn.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <stdexcept>

@interface StandaloneWindowDelegate : NSObject <NSWindowDelegate>
@property(nonatomic) const clap_plugin_t* plugin;
@property(nonatomic) const clap_plugin_gui_t* gui;
@property(nonatomic, weak) NSWindow* window;
@end

@implementation StandaloneWindowDelegate
- (void)windowDidResize:(NSNotification*)notification {
  if (!self.gui->can_resize(self.plugin)) return;
  const NSRect content = [self.window contentRectForFrameRect:self.window.frame];
  self.gui->set_size(self.plugin, uint32_t(content.size.width), uint32_t(content.size.height));
}
- (NSSize)windowWillResize:(NSWindow*)sender toSize:(NSSize)size {
  NSRect frame = self.window.frame;
  frame.size = size;
  NSRect content = [self.window contentRectForFrameRect:frame];
  uint32_t w = uint32_t(content.size.width), h = uint32_t(content.size.height);
  self.gui->adjust_size(self.plugin, &w, &h);
  content.size = NSMakeSize(w, h);
  return [self.window frameRectForContentRect:content].size;
}
- (NSRect)windowWillUseStandardFrame:(NSWindow*)window defaultFrame:(NSRect)frame {
  return zoomed_frame(window, frame);
}
@end

namespace {

const clap_plugin_entry_t* load_entry(const std::string& assets) {
  static const clap_plugin_entry_t* entry = nullptr;
  if (entry != nullptr) return entry;
  const std::string bundle = assets + "/PM Orchestra.clap";
  void* library = dlopen((bundle + "/Contents/MacOS/PM Orchestra").c_str(), RTLD_NOW | RTLD_LOCAL);
  if (library == nullptr) throw std::runtime_error(dlerror());
  entry = static_cast<const clap_plugin_entry_t*>(dlsym(library, "clap_entry"));
  if (entry == nullptr || !entry->init(bundle.c_str())) throw std::runtime_error("CLAP entry failed");
  return entry;
}

class ClapHost final : public FormatHost {
 public:
  ClapHost(const std::string& assets, bool timer, bool standalone)
      : assets_(assets), gives_timer_(timer), standalone_(standalone) {
    timer_ext_ = {register_timer, unregister_timer};
    state_ext_ = {[](const clap_host_t* h) { ++of(h)->announced_; }};
    info_ext_.get_wrapper_flavor = [](const clap_host_t*) -> const char* {
      return CLAP_WRAPPER_HOST_FLAVOR_STANDALONE;
    };
    host_ = {CLAP_VERSION_INIT, this,  "PM Orchestra window test", "", "", "1", get_extension,
             [](const clap_host_t*) {}, [](const clap_host_t*) {},
             [](const clap_host_t* h) { of(h)->callback_wanted_ = true; }};
    const auto* entry = load_entry(assets);
    const auto* factory = static_cast<const clap_plugin_factory_t*>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
    plugin_ = factory->create_plugin(factory, &host_, factory->get_plugin_descriptor(factory, 0)->id);
    if (plugin_ == nullptr || !plugin_->init(plugin_)) throw std::runtime_error("CLAP plugin failed");
    gui_ = static_cast<const clap_plugin_gui_t*>(plugin_->get_extension(plugin_, CLAP_EXT_GUI));
    state_ = static_cast<const clap_plugin_state_t*>(plugin_->get_extension(plugin_, CLAP_EXT_STATE));
    idle_ = [NSTimer timerWithTimeInterval:0.08
                                   repeats:YES
                                     block:^(NSTimer*) {
                                       if (!callback_wanted_) return;
                                       callback_wanted_ = false;
                                       plugin_->on_main_thread(plugin_);
                                     }];
    [NSRunLoop.mainRunLoop addTimer:idle_ forMode:NSRunLoopCommonModes];
    if (standalone_) save_defaults_like_clap_wrapper();
  }

  ~ClapHost() override {
    close();
    end_plugin();
  }

  void load(const std::string& patch) override {
    std::pair<const std::string*, size_t> in{&patch, 0};
    clap_istream_t stream{&in, [](const clap_istream_t* s, void* out, uint64_t size) -> int64_t {
                            auto* from = static_cast<std::pair<const std::string*, size_t>*>(s->ctx);
                            const size_t n = std::min<size_t>(size_t(size), from->first->size() - from->second);
                            std::memcpy(out, from->first->data() + from->second, n);
                            from->second += n;
                            return int64_t(n);
                          }};
    if (!state_->load(plugin_, &stream)) throw std::runtime_error("CLAP state load failed");
  }

  void save_defaults_like_clap_wrapper() { save(); }

  std::string save() override {
    std::string out;
    clap_ostream_t stream{&out, [](const clap_ostream_t* s, const void* data, uint64_t size) -> int64_t {
                            static_cast<std::string*>(s->ctx)->append(static_cast<const char*>(data), size_t(size));
                            return int64_t(size);
                          }};
    state_->save(plugin_, &stream);
    return out;
  }

  void* make_window(int slot) override {
    if (!standalone_) return (__bridge_retained void*)plain_window(NSMakeSize(480, 360), slot);
    NSURL* nib_url = [NSURL
        fileURLWithPath:[NSString stringWithUTF8String:(assets_ + "/PM Orchestra.app/Contents/Resources/MainMenu.nib")
                                                           .c_str()]];
    NSNib* nib = [[NSNib alloc] initWithNibData:[NSData dataWithContentsOfURL:nib_url] bundle:nil];
    NSArray* objects = nil;
    if (![nib instantiateWithOwner:NSApp topLevelObjects:&objects]) throw std::runtime_error("app menu missing");
    nib_objects_ = objects;
    NSWindow* window = nil;
    for (id object in objects) {
      if ([object isKindOfClass:[NSWindow class]]) window = object;
      if ([object isKindOfClass:[NSMenu class]]) NSApp.mainMenu = object;
    }
    window.releasedWhenClosed = NO;
    window.ignoresMouseEvents = YES;
    [window setFrame:hidden_frame(window.frame.size, slot) display:NO];
    return (__bridge_retained void*)window;
  }

  void prefer(ViewSize size) override { preferred_ = size; }

  ViewSize open(void* raw) override {
    NSWindow* window = (__bridge NSWindow*)raw;
    if (standalone_) {
      delegate_ = [StandaloneWindowDelegate new];
      delegate_.plugin = plugin_;
      delegate_.gui = gui_;
      delegate_.window = window;
      window.delegate = delegate_;
    }
    if (!gui_->create(plugin_, CLAP_WINDOW_API_COCOA, false)) throw std::runtime_error("CLAP gui create failed");
    open_ = true;
    if (standalone_) gui_->set_scale(plugin_, 1);
    if (preferred_.w != 0) gui_->set_size(plugin_, preferred_.w, preferred_.h);
    ViewSize size;
    gui_->get_size(plugin_, &size.w, &size.h);
    gui_->adjust_size(plugin_, &size.w, &size.h);
    [window setContentSize:NSMakeSize(size.w, size.h)];
    clap_window_t parent{};
    parent.api = CLAP_WINDOW_API_COCOA;
    parent.cocoa = (__bridge void*)window.contentView;
    if (!gui_->set_parent(plugin_, &parent)) throw std::runtime_error("CLAP set_parent failed");
    if (!standalone_) gui_->set_size(plugin_, size.w, size.h);
    gui_->show(plugin_);
    return size;
  }

  void close() override {
    if (!open_) return;
    delegate_.window.delegate = nil;
    delegate_ = nil;
    gui_->hide(plugin_);
    gui_->destroy(plugin_);
    open_ = false;
  }

  void window_resized(uint32_t w, uint32_t h) override {
    if (!standalone_) gui_->set_size(plugin_, w, h);
  }

  void processing(bool on) override {
    if (on == running_) return;
    if (on) {
      if (!plugin_->activate(plugin_, rate_, 1, max_frames_) || !plugin_->start_processing(plugin_))
        throw std::runtime_error("CLAP activate failed");
    } else {
      plugin_->stop_processing(plugin_);
      plugin_->deactivate(plugin_);
    }
    running_ = on;
  }

  void audio_setup(double rate, uint32_t max_frames) override {
    processing(false);
    rate_ = rate;
    max_frames_ = max_frames;
    processing(true);
  }

  void end_instance_first() override {
    processing(false);
    close();
    end_plugin();
  }

  ViewSize allowed(ViewSize wanted) override {
    gui_->adjust_size(plugin_, &wanted.w, &wanted.h);
    return wanted;
  }

  Audio play(int key, int frames) override {
    processing(false);
    processing(true);
    const Audio audio = run(key, frames);
    processing(false);
    return audio;
  }

  Audio listen(int frames) override { return run(-1, frames); }

  const clap_plugin_t* plugin() const { return plugin_; }

 private:
  Audio run(int key, int frames) {
    constexpr uint32_t kBlock = 256;
    Audio audio;
    for (int done = 0; done < frames; done += int(kBlock)) {
      float silence[2][kBlock] = {}, out[2][kBlock] = {};
      float* in_channels[2] = {silence[0], silence[1]};
      float* out_channels[2] = {out[0], out[1]};
      clap_audio_buffer_t in_buffer{}, out_buffer{};
      in_buffer.data32 = in_channels;
      out_buffer.data32 = out_channels;
      in_buffer.channel_count = out_buffer.channel_count = 2;
      clap_event_note_t note{};
      note.header = {sizeof(note), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_ON, 0};
      note.note_id = -1;
      note.key = int16_t(key);
      note.velocity = 0.8;
      const clap_event_note_t* first = done == 0 && key >= 0 ? &note : nullptr;
      clap_input_events_t in_events{
          &first,
          [](const clap_input_events_t* l) { return *static_cast<const clap_event_note_t**>(l->ctx) ? 1u : 0u; },
          [](const clap_input_events_t* l, uint32_t) {
            return &(*static_cast<const clap_event_note_t**>(l->ctx))->header;
          }};
      clap_output_events_t out_events{nullptr,
                                      [](const clap_output_events_t*, const clap_event_header_t*) { return true; }};
      clap_process_t process{};
      process.steady_time = done;
      process.frames_count = kBlock;
      process.audio_inputs = &in_buffer;
      process.audio_outputs = &out_buffer;
      process.audio_inputs_count = process.audio_outputs_count = 1;
      process.in_events = &in_events;
      process.out_events = &out_events;
      plugin_->process(plugin_, &process);
      audio.left.insert(audio.left.end(), out[0], out[0] + kBlock);
      audio.right.insert(audio.right.end(), out[1], out[1] + kBlock);
    }
    return audio;
  }

  void end_plugin() {
    if (plugin_ == nullptr) return;
    processing(false);
    [idle_ invalidate];
    plugin_->destroy(plugin_);
    plugin_ = nullptr;
  }

  static ClapHost* of(const clap_host_t* h) { return static_cast<ClapHost*>(h->host_data); }

  static const void* get_extension(const clap_host_t* h, const char* id) {
    if (std::strcmp(id, CLAP_EXT_TIMER_SUPPORT) == 0) return &of(h)->timer_ext_;
    if (std::strcmp(id, CLAP_EXT_STATE) == 0) return &of(h)->state_ext_;
    if (of(h)->standalone_ && std::strcmp(id, CLAP_WRAPPER_HOST_INFORMATION) == 0) return &of(h)->info_ext_;
    return nullptr;
  }

  static bool register_timer(const clap_host_t* h, uint32_t period, clap_id* id) {
    ClapHost* self = of(h);
    if (!self->gives_timer_) return false;
    const clap_id mine = *id = ++self->last_timer_;
    const auto* timers = static_cast<const clap_plugin_timer_support_t*>(
        self->plugin_->get_extension(self->plugin_, CLAP_EXT_TIMER_SUPPORT));
    NSTimer* timer = [NSTimer timerWithTimeInterval:period / 1000.0
                                            repeats:YES
                                              block:^(NSTimer*) {
                                                timers->on_timer(self->plugin_, mine);
                                              }];
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSRunLoopCommonModes];
    self->timers_[mine] = timer;
    return true;
  }

  static bool unregister_timer(const clap_host_t* h, clap_id id) {
    ClapHost* self = of(h);
    [self->timers_[id] invalidate];
    return self->timers_.erase(id) != 0;
  }

  std::string assets_;
  double rate_ = 48000;
  uint32_t max_frames_ = 256;
  bool running_ = false;
  ViewSize preferred_;
  bool gives_timer_, standalone_, open_ = false, callback_wanted_ = false;
  clap_host_t host_{};
  clap_host_timer_support_t timer_ext_{};
  clap_host_state_t state_ext_{};
  clap_wrapper_host_information_t info_ext_{};
  const clap_plugin_t* plugin_ = nullptr;
  const clap_plugin_gui_t* gui_ = nullptr;
  const clap_plugin_state_t* state_ = nullptr;
  std::map<clap_id, NSTimer*> timers_;
  clap_id last_timer_ = 0;
  NSTimer* idle_ = nil;
  NSArray* nib_objects_ = nil;
  StandaloneWindowDelegate* delegate_ = nil;
};

}

std::unique_ptr<FormatHost> make_clap_host(const std::string& assets, bool timer, bool standalone) {
  return std::make_unique<ClapHost>(assets, timer, standalone);
}

const clap_plugin_t* clap_plugin_of(FormatHost& host) { return static_cast<ClapHost&>(host).plugin(); }
