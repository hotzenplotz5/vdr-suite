#pragma once
#include <initializer_list>

namespace suitebridge {
// Keep the selection and native attach in one operation. VDR offers no
// atomic tune-and-attach reservation across plugins.
template<class Device, class Channel, class Receiver>
Device *AttachBackground(const Channel *channel, Receiver *receiver, int priority)
{
  if (channel->Ca() != 0) return nullptr; // no implicit CAM assignment
  for (bool share : {true, false}) {
    for (int i = 0; i < Device::NumDevices(); ++i) {
      auto *candidate = Device::GetDevice(i);
      if (!candidate || candidate->CamSlot() ||
          candidate->IsTunedToTransponder(channel) != share) continue;
      bool detach = false;
      if (!candidate->ProvidesChannel(channel, priority, &detach) || detach) continue;
      if (!share) {
        if (candidate == Device::PrimaryDevice() || candidate == Device::ActualDevice() ||
            candidate->Replaying() || candidate->Receiving() || candidate->Occupied() ||
            candidate->Priority() >= priority || candidate->CamSlot() ||
            !candidate->MaySwitchTransponder(channel)) continue;
        if (!candidate->SwitchChannel(channel, false)) continue;
      }
      if (!candidate->IsTunedToTransponder(channel) || candidate->CamSlot() ||
          !candidate->AttachReceiver(receiver)) continue;
      if (receiver->IsAttached() && candidate->IsTunedToTransponder(channel))
        return candidate;
      if (receiver->IsAttached()) candidate->Detach(receiver);
      return nullptr; // preempted during attach
    }
  }
  return nullptr;
}
}
