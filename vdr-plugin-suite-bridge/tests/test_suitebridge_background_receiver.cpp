#include "suitebridge_background_receiver.h"
#include <cassert>

namespace {
struct Channel {
  int ca = 0;
  int Ca() const { return ca; }
};
struct Receiver {
  bool attached = false;
  bool IsAttached() const { return attached; }
};
struct Device {
  static Device devices[4];
  static int NumDevices() { return 4; }
  static Device *GetDevice(int index) { return devices + index; }
  static Device *PrimaryDevice() { return devices; }
  static Device *ActualDevice() { return devices + 1; }

  bool tuned = false, receiving = false, occupied = false, replay = false;
  bool compatible = true, detach = false, maySwitch = true, cam = false;
  bool tuneOk = true, attachOk = true, lostMux = false, preempted = false;
  int switches = 0, releases = 0, priority = -100;
  bool IsTunedToTransponder(const Channel *) const { return tuned; }
  bool Receiving() const { return receiving; }
  bool Replaying() const { return replay; }
  bool Occupied() const { return occupied; }
  bool CamSlot() const { return cam; }
  int Priority() const { return priority; }
  bool ProvidesChannel(const Channel *, int p, bool *needsDetach) const {
    assert(p == -2);
    *needsDetach = detach;
    return compatible;
  }
  bool MaySwitchTransponder(const Channel *) const { return maySwitch; }
  bool SwitchChannel(const Channel *, bool live) {
    assert(!live && this != PrimaryDevice() && this != ActualDevice());
    ++switches;
    tuned = tuneOk;
    return tuned;
  }
  bool AttachReceiver(Receiver *r) {
    assert(tuned && !detach && !r->attached);
    if (lostMux) tuned = false;
    r->attached = attachOk && !preempted;
    return attachOk;
  }
  void Detach(Receiver *r) {
    assert(r->attached);
    r->attached = false;
    ++releases;
  }
};
Device Device::devices[4];
}

int main()
{
  Channel channel;
  Receiver receiver;
  auto open = [&] { return suitebridge::AttachBackground<Device>(&channel, &receiver, -2); };
  auto &free = Device::devices[2];
  auto &recording = Device::devices[3];
  recording.receiving = recording.tuned = true;
  recording.priority = 50;
  assert(open() == &recording && free.switches == 0 && recording.switches == 0);
  recording.Detach(&receiver);
  recording.tuned = false;
  assert(open() == &free && free.switches == 1 && recording.switches == 0);
  free.Detach(&receiver);
  for (auto flag : {&Device::occupied, &Device::replay, &Device::receiving,
                    &Device::cam, &Device::detach}) {
    free = {};
    free.*flag = true;
    assert(!open() && !free.switches);
  }
  for (auto flag : {&Device::compatible, &Device::maySwitch}) {
    free = {};
    free.*flag = false;
    assert(!open() && !free.switches);
  }
  free = {};
  free.priority = -1;
  assert(!open() && !free.switches);
  free = {};
  channel.ca = 100;
  assert(!open() && !free.switches);
  channel.ca = 0;
  free.tuneOk = false;
  assert(!open() && !receiver.attached);
  free = {};
  free.attachOk = false;
  assert(!open() && !receiver.attached);
  free = {};
  free.lostMux = true;
  assert(!open() && !receiver.attached && free.releases == 1);
  free = {};
  free.preempted = true;
  assert(!open() && !receiver.attached && !free.releases);
}
