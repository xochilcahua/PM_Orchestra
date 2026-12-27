// SPDX-License-Identifier: GPL-3.0-or-later
#include "format_host.h"
#include "mac_window.h"

#include <pluginterfaces/base/ibstream.h>
#include <pluginterfaces/base/ipluginbase.h>
#include <pluginterfaces/gui/iplugview.h>
#include <pluginterfaces/vst/ivstaudioprocessor.h>
#include <pluginterfaces/vst/ivstcomponent.h>
#include <pluginterfaces/vst/ivsteditcontroller.h>
#include <pluginterfaces/vst/ivstevents.h>
#include <pluginterfaces/vst/ivsthostapplication.h>

#include <algorithm>
#include <cstring>
#include <stdexcept>

using namespace Steinberg;

DEF_CLASS_IID(IPlugFrame)

namespace {

template <class Interface>
class Stationary : public Interface {
 public:
  tresult PLUGIN_API queryInterface(const TUID iid, void** out) override {
    if (FUnknownPrivate::iidEqual(iid, Interface::iid) || FUnknownPrivate::iidEqual(iid, FUnknown::iid)) {
      *out = this;
      return kResultOk;
    }
    *out = nullptr;
    return kNoInterface;
  }
  uint32 PLUGIN_API addRef() override { return 1; }
  uint32 PLUGIN_API release() override { return 1; }
};

class Application final : public Stationary<Vst::IHostApplication> {
 public:
  tresult PLUGIN_API getName(Vst::String128 name) override {
    name[0] = 'T';
    name[1] = 0;
    return kResultOk;
  }
  tresult PLUGIN_API createInstance(TUID, TUID, void** out) override {
    *out = nullptr;
    return kNoInterface;
  }
};

class Stream final : public Stationary<IBStream> {
 public:
  std::string bytes;
  size_t at = 0;
  tresult PLUGIN_API read(void* out, int32 size, int32* got) override {
    const size_t n = std::min(size_t(size), bytes.size() - at);
    std::memcpy(out, bytes.data() + at, n);
    at += n;
    if (got != nullptr) *got = int32(n);
    return kResultOk;
  }
  tresult PLUGIN_API write(void* data, int32 size, int32* put) override {
    bytes.append(static_cast<const char*>(data), size_t(size));
    if (put != nullptr) *put = size;
    return kResultOk;
  }
  tresult PLUGIN_API seek(int64 to, int32 mode, int64* result) override {
    at = size_t(std::clamp<int64>(mode == kIBSeekSet ? to : mode == kIBSeekCur ? int64(at) + to : int64(bytes.size()) + to,
                                  0, int64(bytes.size())));
    if (result != nullptr) *result = int64(at);
    return kResultOk;
  }
  tresult PLUGIN_API tell(int64* result) override {
    *result = int64(at);
    return kResultOk;
  }
};

class NoteList final : public Stationary<Vst::IEventList> {
 public:
  std::vector<Vst::Event> events;
  int32 PLUGIN_API getEventCount() override { return int32(events.size()); }
  tresult PLUGIN_API getEvent(int32 index, Vst::Event& e) override {
    if (index < 0 || size_t(index) >= events.size()) return kResultFalse;
    e = events[size_t(index)];
    return kResultOk;
  }
  tresult PLUGIN_API addEvent(Vst::Event&) override { return kResultOk; }
};

class Frame final : public Stationary<IPlugFrame> {
 public:
  tresult PLUGIN_API resizeView(IPlugView* view, ViewRect* size) override { return view->onSize(size); }
};

class Handler final : public Vst::IComponentHandler, public Vst::IComponentHandler2 {
 public:
  explicit Handler(int& dirty) : dirty_(dirty) {}
  tresult PLUGIN_API queryInterface(const TUID iid, void** out) override {
    if (FUnknownPrivate::iidEqual(iid, Vst::IComponentHandler2::iid)) {
      *out = static_cast<Vst::IComponentHandler2*>(this);
      return kResultOk;
    }
    if (FUnknownPrivate::iidEqual(iid, Vst::IComponentHandler::iid) || FUnknownPrivate::iidEqual(iid, FUnknown::iid)) {
      *out = static_cast<Vst::IComponentHandler*>(this);
      return kResultOk;
    }
    *out = nullptr;
    return kNoInterface;
  }
  uint32 PLUGIN_API addRef() override { return 1; }
  uint32 PLUGIN_API release() override { return 1; }
  tresult PLUGIN_API beginEdit(Vst::ParamID) override { return kResultOk; }
  tresult PLUGIN_API performEdit(Vst::ParamID, Vst::ParamValue) override { return kResultOk; }
  tresult PLUGIN_API endEdit(Vst::ParamID) override { return kResultOk; }
  tresult PLUGIN_API restartComponent(int32) override { return kResultOk; }
  tresult PLUGIN_API setDirty(TBool state) override {
    if (state) ++dirty_;
    return kResultOk;
  }
  tresult PLUGIN_API requestOpenEditor(FIDString) override { return kResultFalse; }
  tresult PLUGIN_API startGroupEdit() override { return kResultOk; }
  tresult PLUGIN_API finishGroupEdit() override { return kResultOk; }

 private:
  int& dirty_;
};

IPluginFactory* load_factory(const std::string& path) {
  static IPluginFactory* factory = nullptr;
  if (factory != nullptr) return factory;
  CFURLRef url =
      CFURLCreateFromFileSystemRepresentation(nullptr, reinterpret_cast<const UInt8*>(path.data()), CFIndex(path.size()), true);
  CFBundleRef bundle = CFBundleCreate(nullptr, url);
  CFRelease(url);
  if (bundle == nullptr || !CFBundleLoadExecutable(bundle)) throw std::runtime_error("VST3 bundle failed");
  reinterpret_cast<bool (*)(CFBundleRef)>(CFBundleGetFunctionPointerForName(bundle, CFSTR("bundleEntry")))(bundle);
  factory = reinterpret_cast<IPluginFactory* (*)()>(
      CFBundleGetFunctionPointerForName(bundle, CFSTR("GetPluginFactory")))();
  return factory;
}

class Vst3Host final : public FormatHost {
 public:
  Vst3Host(const std::string& assets, bool active) : active_(active) {
    IPluginFactory* factory = load_factory(assets + "/PM Orchestra.vst3");
    for (int32 i = 0; i < factory->countClasses() && component_ == nullptr; ++i) {
      PClassInfo info;
      factory->getClassInfo(i, &info);
      if (std::strcmp(info.category, kVstAudioEffectClass) == 0)
        factory->createInstance(info.cid, Vst::IComponent::iid, reinterpret_cast<void**>(&component_));
    }
    if (component_ == nullptr || component_->initialize(&application_) != kResultOk)
      throw std::runtime_error("VST3 component failed");
    component_->queryInterface(Vst::IEditController::iid, reinterpret_cast<void**>(&controller_));
    controller_->setComponentHandler(&handler_);
    component_->queryInterface(Vst::IAudioProcessor::iid, reinterpret_cast<void**>(&processor_));
    component_->activateBus(Vst::kAudio, Vst::kOutput, 0, true);
    component_->activateBus(Vst::kAudio, Vst::kInput, 0, true);
    component_->activateBus(Vst::kEvent, Vst::kInput, 0, true);
    Vst::ProcessSetup setup{Vst::kRealtime, Vst::kSample32, 256, 48000};
    processor_->setupProcessing(setup);
    run(active_);
  }

  ~Vst3Host() override {
    close();
    end_component();
  }

  void load(const std::string& patch) override {
    Stream stream;
    stream.bytes = patch;
    if (component_->setState(&stream) != kResultOk) throw std::runtime_error("VST3 state load failed");
  }

  std::string save() override {
    Stream stream;
    component_->getState(&stream);
    return stream.bytes;
  }

  void* make_window(int slot) override {
    return (__bridge_retained void*)plain_window(NSMakeSize(480, 360), slot);
  }

  ViewSize open(void* raw) override {
    NSWindow* window = (__bridge NSWindow*)raw;
    view_ = controller_->createView(Vst::ViewType::kEditor);
    if (view_ == nullptr) throw std::runtime_error("VST3 view failed");
    ViewRect rect;
    view_->getSize(&rect);
    [window setContentSize:NSMakeSize(rect.getWidth(), rect.getHeight())];
    view_->setFrame(&frame_);
    if (view_->attached((__bridge void*)window.contentView, kPlatformTypeNSView) != kResultOk)
      throw std::runtime_error("VST3 attach failed");
    return {uint32_t(rect.getWidth()), uint32_t(rect.getHeight())};
  }

  void close() override {
    if (view_ == nullptr) return;
    view_->setFrame(nullptr);
    view_->removed();
    view_->release();
    view_ = nullptr;
  }

  void window_resized(uint32_t w, uint32_t h) override {
    ViewRect rect(0, 0, int32(w), int32(h));
    view_->onSize(&rect);
  }

  void processing(bool on) override { run(on); }

  void audio_setup(double rate, uint32_t max_frames) override {
    run(false);
    Vst::ProcessSetup setup{Vst::kRealtime, Vst::kSample32, int32(max_frames), rate};
    if (processor_->setupProcessing(setup) != kResultOk) throw std::runtime_error("VST3 refused the audio setup");
    run(true);
  }

  void end_instance_first() override {
    run(false);
    close();
    end_component();
  }

  ViewSize allowed(ViewSize wanted) override {
    ViewRect rect(0, 0, int32(wanted.w), int32(wanted.h));
    view_->checkSizeConstraint(&rect);
    return {uint32_t(rect.getWidth()), uint32_t(rect.getHeight())};
  }

  Audio play(int key, int frames) override {
    constexpr int32 kBlock = 256;
    run(false);
    run(true);
    Audio audio;
    for (int done = 0; done < frames; done += kBlock) {
      float silence[2][kBlock] = {}, out[2][kBlock] = {};
      float* in_channels[2] = {silence[0], silence[1]};
      float* out_channels[2] = {out[0], out[1]};
      Vst::AudioBusBuffers in_bus, out_bus;
      in_bus.numChannels = out_bus.numChannels = 2;
      in_bus.channelBuffers32 = in_channels;
      out_bus.channelBuffers32 = out_channels;
      NoteList notes;
      if (done == 0) {
        Vst::Event on{};
        on.type = Vst::Event::kNoteOnEvent;
        on.noteOn.pitch = int16(key);
        on.noteOn.velocity = 0.8f;
        on.noteOn.noteId = -1;
        notes.events.push_back(on);
      }
      Vst::ProcessData data;
      data.processMode = Vst::kRealtime;
      data.symbolicSampleSize = Vst::kSample32;
      data.numSamples = kBlock;
      data.numInputs = data.numOutputs = 1;
      data.inputs = &in_bus;
      data.outputs = &out_bus;
      data.inputEvents = &notes;
      processor_->process(data);
      audio.left.insert(audio.left.end(), out[0], out[0] + kBlock);
      audio.right.insert(audio.right.end(), out[1], out[1] + kBlock);
    }
    if (!active_) run(false);
    return audio;
  }

 private:
  void end_component() {
    if (component_ == nullptr) return;
    run(false);
    processor_->release();
    controller_->release();
    component_->terminate();
    component_->release();
    component_ = nullptr;
  }

  void run(bool on) {
    if (on == running_) return;
    if (!on) processor_->setProcessing(false);
    component_->setActive(on);
    if (on) processor_->setProcessing(true);
    running_ = on;
  }

  bool active_, running_ = false;
  Application application_;
  Handler handler_{announced_};
  Frame frame_;
  Vst::IComponent* component_ = nullptr;
  Vst::IEditController* controller_ = nullptr;
  Vst::IAudioProcessor* processor_ = nullptr;
  IPlugView* view_ = nullptr;
};

}

std::unique_ptr<FormatHost> make_vst3_host(const std::string& assets, bool active) {
  return std::make_unique<Vst3Host>(assets, active);
}
