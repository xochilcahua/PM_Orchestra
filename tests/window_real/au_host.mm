// SPDX-License-Identifier: GPL-3.0-or-later
#include "format_host.h"
#include "mac_window.h"

#import <AudioToolbox/AudioToolbox.h>
#import <AudioUnit/AUCocoaUIView.h>

#include <cstring>
#include <stdexcept>

namespace {

AudioComponent load_component(const std::string& assets) {
  static AudioComponent component = nullptr;
  if (component != nullptr) return component;
  NSBundle* bundle =
      [NSBundle bundleWithPath:[NSString stringWithUTF8String:(assets + "/PM Orchestra.component").c_str()]];
  if (![bundle load]) throw std::runtime_error("Audio Unit bundle failed");
  NSDictionary* entry = [bundle objectForInfoDictionaryKey:@"AudioComponents"][0];
  CFBundleRef raw = CFBundleGetBundleWithIdentifier((__bridge CFStringRef)bundle.bundleIdentifier);
  auto factory = reinterpret_cast<AudioComponentFactoryFunction>(
      CFBundleGetFunctionPointerForName(raw, (__bridge CFStringRef)entry[@"factoryFunction"]));
  AudioComponentDescription description{'aumu', 'Pmor', 'PmOA', 0, 0};
  component = AudioComponentRegister(&description, CFSTR("PM Orchestra: window test"), 0x10000, factory);
  if (component == nullptr) throw std::runtime_error("Audio Unit registration failed");
  return component;
}

class AuHost final : public FormatHost {
 public:
  explicit AuHost(const std::string& assets) {
    if (AudioComponentInstanceNew(load_component(assets), &unit_) != noErr || AudioUnitInitialize(unit_) != noErr)
      throw std::runtime_error("Audio Unit failed");
    AUEventListenerCreateWithDispatchQueue(&listener_, 0, 0, dispatch_get_main_queue(),
                                           ^(void*, const AudioUnitEvent* event, UInt64, Float32) {
                                             (void)event;
                                             ++announced_;
                                           });
    AudioUnitEvent wanted{};
    wanted.mArgument.mParameter = {unit_, first_parameter(), kAudioUnitScope_Global, 0};
    for (const AudioUnitEventType type :
         {kAudioUnitEvent_ParameterValueChange, kAudioUnitEvent_EndParameterChangeGesture}) {
      wanted.mEventType = type;
      AUEventListenerAddEventType(listener_, nullptr, &wanted);
    }
  }

  ~AuHost() override {
    close();
    dispose();
  }

  void load(const std::string& patch) override {
    NSMutableDictionary* state = [class_info() mutableCopy];
    state[@"data"] = [NSData dataWithBytes:patch.data() length:patch.size()];
    CFPropertyListRef raw = (__bridge CFPropertyListRef)state;
    if (AudioUnitSetProperty(unit_, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0, &raw, sizeof(raw)) != noErr)
      throw std::runtime_error("Audio Unit state load failed");
  }

  std::string save() override {
    NSData* data = class_info()[@"data"];
    return {static_cast<const char*>(data.bytes), size_t(data.length)};
  }

  void* make_window(int slot) override {
    return (__bridge_retained void*)plain_window(NSMakeSize(480, 360), slot);
  }

  ViewSize open(void* raw) override {
    NSWindow* window = (__bridge NSWindow*)raw;
    AudioUnitCocoaViewInfo info{};
    UInt32 size = sizeof(info);
    if (AudioUnitGetProperty(unit_, kAudioUnitProperty_CocoaUI, kAudioUnitScope_Global, 0, &info, &size) != noErr)
      throw std::runtime_error("Audio Unit has no Cocoa view");
    NSString* name = (__bridge_transfer NSString*)info.mCocoaAUViewClass[0];
    NSURL* location = (__bridge_transfer NSURL*)info.mCocoaAUViewBundleLocation;
    (void)location;
    @autoreleasepool {
      id<AUCocoaUIBase> maker = [NSClassFromString(name) new];
      view_ = [maker uiViewForAudioUnit:unit_ withSize:NSMakeSize(800, 600)];
      const NSSize content = view_.frame.size;
      [window setContentSize:content];
      [window.contentView addSubview:view_];
      return {uint32_t(content.width), uint32_t(content.height)};
    }
  }

  void close() override {
    @autoreleasepool {
      [view_ removeFromSuperview];
      view_ = nil;
    }
  }

  void window_resized(uint32_t, uint32_t) override {}

  bool latency_answers_while_locked() override {
    struct Question {
      AudioUnit unit;
      double wanted = 0;
      bool answered = false;
    } question{unit_};
    UInt32 size = sizeof(question.wanted);
    AudioUnitGetProperty(unit_, kAudioUnitProperty_Latency, kAudioUnitScope_Global, 0, &question.wanted, &size);
    const AudioUnitPropertyListenerProc ask = [](void* context, AudioUnit, AudioUnitPropertyID, AudioUnitScope,
                                                 AudioUnitElement) {
      auto& q = *static_cast<Question*>(context);
      const AudioUnit unit = q.unit;
      __block double seconds = -1;
      __block OSStatus result = -1;
      dispatch_semaphore_t done = dispatch_semaphore_create(0);
      dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), ^{
        UInt32 bytes = sizeof(seconds);
        result = AudioUnitGetProperty(unit, kAudioUnitProperty_Latency, kAudioUnitScope_Global, 0, &seconds, &bytes);
        dispatch_semaphore_signal(done);
      });
      const bool in_time = dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC)) == 0;
      q.answered = in_time && result == noErr && seconds > 0 && seconds == q.wanted;
    };
    AudioUnitAddPropertyListener(unit_, kAudioUnitProperty_PresentPreset, ask, &question);
    load(save());
    AudioUnitRemovePropertyListenerWithUserData(unit_, kAudioUnitProperty_PresentPreset, ask, &question);
    return question.answered;
  }

  void processing(bool on) override {
    if ((on ? AudioUnitInitialize(unit_) : AudioUnitUninitialize(unit_)) != noErr)
      throw std::runtime_error("Audio Unit lifecycle call failed");
    position_ = 0;
  }

  void audio_setup(double rate, uint32_t max_frames) override {
    processing(false);
    AudioStreamBasicDescription format{};
    UInt32 size = sizeof(format);
    AudioUnitGetProperty(unit_, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0, &format, &size);
    format.mSampleRate = rate;
    const UInt32 frames = max_frames;
    if (AudioUnitSetProperty(unit_, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0, &format, size) != noErr ||
        AudioUnitSetProperty(unit_, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &format, size) != noErr ||
        AudioUnitSetProperty(unit_, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0, &frames,
                             sizeof(frames)) != noErr)
      throw std::runtime_error("Audio Unit refused the audio setup");
    processing(true);
  }

  void end_instance_first() override {
    dispose();
    close();
  }
  ViewSize allowed(ViewSize wanted) override { return wanted; }

  Audio play(int key, int frames) override {
    constexpr UInt32 kBlock = 256;
    AudioUnitReset(unit_, kAudioUnitScope_Global, 0);
    if (view_ == nil) {
      AudioUnitUninitialize(unit_);
      if (AudioUnitInitialize(unit_) != noErr) throw std::runtime_error("Audio Unit restart failed");
      position_ = 0;
    }
    MusicDeviceMIDIEvent(unit_, 0x90, UInt32(key), 102, 0);
    AURenderCallbackStruct silence{[](void*, AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32, UInt32,
                                      AudioBufferList* list) -> OSStatus {
                                     for (UInt32 i = 0; i < list->mNumberBuffers; ++i)
                                       std::memset(list->mBuffers[i].mData, 0, list->mBuffers[i].mDataByteSize);
                                     return noErr;
                                   },
                                   nullptr};
    AudioUnitSetProperty(unit_, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &silence,
                         sizeof(silence));
    Audio audio;
    for (int done = 0; done < frames; done += int(kBlock)) {
      float out[2][kBlock] = {};
      struct {
        AudioBufferList list;
        AudioBuffer second;
      } buffers;
      buffers.list.mNumberBuffers = 2;
      for (UInt32 i = 0; i < 2; ++i) buffers.list.mBuffers[i] = {1, sizeof(out[i]), out[i]};
      AudioTimeStamp stamp{};
      stamp.mFlags = kAudioTimeStampSampleTimeValid;
      stamp.mSampleTime = position_;
      position_ += kBlock;
      AudioUnitRenderActionFlags flags = 0;
      if (AudioUnitRender(unit_, &flags, &stamp, 0, kBlock, &buffers.list) != noErr)
        throw std::runtime_error("Audio Unit render failed");
      audio.left.insert(audio.left.end(), out[0], out[0] + kBlock);
      audio.right.insert(audio.right.end(), out[1], out[1] + kBlock);
    }
    MusicDeviceMIDIEvent(unit_, 0x80, UInt32(key), 0, 0);
    return audio;
  }

 private:
  AudioUnitParameterID first_parameter() const {
    UInt32 size = 0;
    AudioUnitGetPropertyInfo(unit_, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, &size, nullptr);
    std::vector<AudioUnitParameterID> ids(size / sizeof(AudioUnitParameterID));
    if (ids.empty() || AudioUnitGetProperty(unit_, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0,
                                            ids.data(), &size) != noErr)
      throw std::runtime_error("Audio Unit has no parameters");
    return ids.front();
  }

  void dispose() {
    if (unit_ == nullptr) return;
    AUListenerDispose(listener_);
    AudioUnitUninitialize(unit_);
    AudioComponentInstanceDispose(unit_);
    unit_ = nullptr;
  }

  NSDictionary* class_info() {
    CFPropertyListRef raw = nullptr;
    UInt32 size = sizeof(raw);
    if (AudioUnitGetProperty(unit_, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0, &raw, &size) != noErr)
      throw std::runtime_error("Audio Unit state save failed");
    return (__bridge_transfer NSDictionary*)raw;
  }

  AudioUnit unit_ = nullptr;
  AUEventListenerRef listener_ = nullptr;
  NSView* view_ = nil;
  double position_ = 0;
};

}

std::unique_ptr<FormatHost> make_au_host(const std::string& assets) { return std::make_unique<AuHost>(assets); }
