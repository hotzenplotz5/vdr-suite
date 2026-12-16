#pragma once
#include <initializer_list>
#include <cstring>
#include <string>
#include "vdrsuite_hbbtv_receiver.h"

namespace suitebridge {
// The writer owns the binding after startup. Stop() only touches it after
// joining, including the case where thread creation failed.
class BackgroundHbbtv final {
  bool bound = false;
public:
  BackgroundHbbtv() = default;
  BackgroundHbbtv(const BackgroundHbbtv &) = delete;
  BackgroundHbbtv &operator=(const BackgroundHbbtv &) = delete;

  template<class Provider>
  void Update(bool attach, int index, const std::string &channelId, Provider call)
  {
    if (attach == bound) return;
    VdrWebHbbtvReceiverV1 binding{};
    binding.size = sizeof(binding);
    binding.lease = this;
    binding.deviceIndex = attach ? index : -1;
    if (attach) {
      if (index < 0 || channelId.empty() || channelId.size() >= sizeof(binding.channelId)) return;
      std::memcpy(binding.channelId, channelId.data(), channelId.size());
    }
    // Discovery is optional. A missing provider never fails Live OPEN.
    bound = call(binding) && attach;
  }
};

// Keep the selection and native attach in one operation. VDR offers no
// atomic tune-and-attach reservation across plugins.
template<class Device, class Channel, class Receiver>
Device *AttachBackground(const Channel *channel, Receiver *receiver, int priority,
                         bool *attachAttempted = nullptr)
{
  if (attachAttempted) *attachAttempted = false;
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
      if (!candidate->IsTunedToTransponder(channel) || candidate->CamSlot()) continue;
      if (attachAttempted) *attachAttempted = true;
      if (!candidate->AttachReceiver(receiver)) continue;
      if (receiver->IsAttached() && candidate->IsTunedToTransponder(channel))
        return candidate;
      if (receiver->IsAttached()) candidate->Detach(receiver);
      return nullptr; // preempted during attach
    }
  }
  return nullptr;
}

// Only nominate a compatible nonlocal device held at the exact
// speculative priority. This is a query, not permission to detach it.
// The optional provider must identify and release its own receiver;
// AttachBackground must then repeat all native checks.
template<class Device, class Channel>
int FindSpeculativeYieldDevice(const Channel *channel, int priority,
                               int speculativePriority)
{
  if (channel->Ca() != 0) return -1;
  for (int i = 0; i < Device::NumDevices(); ++i) {
    auto *candidate = Device::GetDevice(i);
    if (!candidate || candidate == Device::PrimaryDevice() ||
        candidate == Device::ActualDevice() || candidate->CamSlot() ||
        candidate->Replaying() || candidate->Occupied() || !candidate->Receiving() ||
        candidate->Priority() != speculativePriority ||
        candidate->IsTunedToTransponder(channel)) continue;
    bool detach = false;
    if (candidate->ProvidesChannel(channel, priority, &detach) && detach)
      return i;
  }
  return -1;
}
}
