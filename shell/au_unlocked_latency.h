// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "host_lock.h"

#include <AudioUnitSDK/AudioUnitSDK.h>
#include <clap/clap.h>
#include <pthread.h>

#include <atomic>

class PmoInstanceMutex final : public ausdk::AUMutex {
 public:
  explicit PmoInstanceMutex(const clap_plugin_t* plugin)
      : plugin_(plugin),
        latency_(static_cast<const pmo_plugin_active_latency_t*>(
            plugin->get_extension(plugin, PMO_ACTIVE_LATENCY_EXT))) {}

  double active_latency() const { return latency_ == nullptr ? -1.0 : latency_->seconds(plugin_); }

 private:
  const clap_plugin_t* plugin_;
  const pmo_plugin_active_latency_t* latency_;
};

using PmoLookupFn = AudioComponentMethod (*)(SInt16);
inline std::atomic<PmoLookupFn> pmo_sdk_lookup{nullptr};

inline OSStatus pmo_get_property(void* self, AudioUnitPropertyID id, AudioUnitScope scope, AudioUnitElement element,
                                 void* data, UInt32* size) {
  if (id == kAudioUnitProperty_Latency && scope == kAudioUnitScope_Global && data != nullptr && size != nullptr &&
      *size >= sizeof(Float64) && pthread_main_np() == 0) {
    auto* unit = reinterpret_cast<ausdk::AUBase*>(
        &static_cast<ausdk::AudioComponentPlugInInstance*>(self)->mInstanceStorage);
    const auto* instance = dynamic_cast<const PmoInstanceMutex*>(unit->GetMutex());
    const double seconds = instance == nullptr ? -1.0 : instance->active_latency();
    if (seconds >= 0.0) {
      *static_cast<Float64*>(data) = seconds;
      *size = sizeof(Float64);
      return noErr;
    }
  }
  const PmoLookupFn lookup = pmo_sdk_lookup.load(std::memory_order_acquire);
  const auto locked = lookup == nullptr ? nullptr
                                        : reinterpret_cast<AudioUnitGetPropertyProc>(lookup(kAudioUnitGetPropertySelect));
  if (locked == nullptr) return kAudioUnitErr_Uninitialized;
  return locked(self, id, scope, element, data, size);
}

inline AudioComponentMethod pmo_lookup(SInt16 selector) {
  if (selector == kAudioUnitGetPropertySelect) return reinterpret_cast<AudioComponentMethod>(pmo_get_property);
  const PmoLookupFn lookup = pmo_sdk_lookup.load(std::memory_order_acquire);
  return lookup == nullptr ? nullptr : lookup(selector);
}

inline void pmo_store_sdk_lookup(PmoLookupFn candidate) {
  if (candidate == nullptr || candidate == pmo_lookup) return;
  PmoLookupFn expected = nullptr;
  pmo_sdk_lookup.compare_exchange_strong(expected, candidate, std::memory_order_acq_rel,
                                         std::memory_order_acquire);
}

template <class Implementor>
struct PmoMusicDeviceFactory {
  static AudioComponentPlugInInterface* Factory(const AudioComponentDescription* description) {
    AudioComponentPlugInInterface* made = ausdk::AUMusicDeviceFactory<Implementor>::Factory(description);
    if (made == nullptr) return nullptr;
    if (made->Lookup != nullptr && made->Lookup != pmo_lookup) {
      pmo_store_sdk_lookup(made->Lookup);
      made->Lookup = pmo_lookup;
    }
    return made;
  }
};

#undef AUSDK_COMPONENT_ENTRY
#define AUSDK_COMPONENT_ENTRY(FactoryType, Class)                                                      \
  extern "C" AUSDK_EXPORT void* Class##Factory(const AudioComponentDescription* description);          \
  extern "C" void* Class##Factory(const AudioComponentDescription* description) {                     \
    return PmoMusicDeviceFactory<Class>::Factory(description);                                         \
  }
