// SPDX-License-Identifier: GPL-3.0-or-later
#include "au_host_undo.h"

#import <Foundation/Foundation.h>

#include <vector>

namespace {

thread_local int host_loads = 0;

bool host_is_reaper() {
  @autoreleasepool {
    return [[[NSBundle mainBundle] bundleIdentifier] isEqualToString:@"com.cockos.reaper"];
  }
}

}

PmoHostLoadsState::PmoHostLoadsState() { ++host_loads; }
PmoHostLoadsState::~PmoHostLoadsState() { --host_loads; }

bool pmo_host_knows_the_values() { return host_loads > 0 && host_is_reaper(); }

void pmo_add_host_undo_point(AudioUnit unit) {
  if (!host_is_reaper()) return;
  UInt32 size = 0;
  if (AudioUnitGetPropertyInfo(unit, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, &size, nullptr) !=
          noErr ||
      size < sizeof(AudioUnitParameterID))
    return;
  std::vector<AudioUnitParameterID> ids(size / sizeof(AudioUnitParameterID));
  if (AudioUnitGetProperty(unit, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, ids.data(), &size) !=
      noErr)
    return;
  AudioUnitEvent event{};
  event.mArgument.mParameter = {unit, ids.front(), kAudioUnitScope_Global, 0};
  for (const AudioUnitEventType type :
       {kAudioUnitEvent_BeginParameterChangeGesture, kAudioUnitEvent_EndParameterChangeGesture}) {
    event.mEventType = type;
    AUEventListenerNotify(nullptr, nullptr, &event);
  }
}
