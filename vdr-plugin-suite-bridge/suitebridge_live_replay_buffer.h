#ifndef VDR_SUITE_BRIDGE_LIVE_REPLAY_BUFFER_H
#define VDR_SUITE_BRIDGE_LIVE_REPLAY_BUFFER_H

#include "suitebridge_live_transport_buffer.h"

#include <array>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

class SuiteBridgeTsReplayBuffer final {
public:
  using Packet = SuiteBridgeTsPacketBuffer::Packet;
  using Sequence = std::uint64_t;

  enum class PushResult {
    Accepted,
    InvalidPacket,
    StartWindowExhausted,
  };

  enum class ReadResult {
    Available,
    NotYetAvailable,
    Overrun,
  };

  explicit SuiteBridgeTsReplayBuffer(std::size_t capacityPackets)
      : slots_(capacityPackets == 0 ? 1 : capacityPackets) {}

  PushResult Push(
      const std::uint8_t *data,
      std::size_t length,
      bool cleanStart) noexcept
  {
    if (data == nullptr || length != SuiteBridgeTsPacketBuffer::PacketSize ||
        data[0] != SuiteBridgeTsPacketBuffer::SyncByte) {
      return PushResult::InvalidPacket;
    }

    if (size_ == slots_.size()) {
      if (haveStart_ && oldestSequence_ == startSequence_ && !cleanStart) {
        return PushResult::StartWindowExhausted;
      }
      ++oldestSequence_;
      --size_;
    }

    const Sequence sequence = nextSequence_;
    std::memcpy(
        slots_[static_cast<std::size_t>(sequence % slots_.size())].data(),
        data,
        SuiteBridgeTsPacketBuffer::PacketSize);
    ++nextSequence_;
    ++size_;

    if (cleanStart) {
      startSequence_ = sequence;
      haveStart_ = true;
    }
    return PushResult::Accepted;
  }

  PushResult Push(const Packet &packet, bool cleanStart) noexcept
  {
    return Push(packet.data(), packet.size(), cleanStart);
  }

  bool StartCursor(Sequence &sequence) const noexcept
  {
    if (!haveStart_ || startSequence_ < oldestSequence_ ||
        startSequence_ >= nextSequence_) {
      return false;
    }
    sequence = startSequence_;
    return true;
  }

  ReadResult Read(Sequence sequence, Packet &packet) const noexcept
  {
    if (sequence < oldestSequence_) return ReadResult::Overrun;
    if (sequence >= nextSequence_) return ReadResult::NotYetAvailable;
    packet = slots_[static_cast<std::size_t>(sequence % slots_.size())];
    return ReadResult::Available;
  }

  // Copy a bounded contiguous sequence of already available packets, without
  // waiting for more data or advancing the caller's cursor.
  ReadResult ReadBatch(Sequence sequence, std::uint8_t *output,
                       std::size_t maximumPackets, std::size_t &count) const noexcept
  {
    count = 0;
    if (sequence < oldestSequence_) return ReadResult::Overrun;
    if (sequence >= nextSequence_ || maximumPackets == 0)
      return ReadResult::NotYetAvailable;
    while (count < maximumPackets && sequence < nextSequence_) {
      const auto &packet = slots_[static_cast<std::size_t>(sequence % slots_.size())];
      std::memcpy(output + count * packet.size(), packet.data(), packet.size());
      ++sequence;
      ++count;
    }
    return ReadResult::Available;
  }

  // Only used by the writer before publishing its first cursor.
  void Reset() noexcept
  {
    oldestSequence_ = nextSequence_ = startSequence_ = 0;
    size_ = 0;
    haveStart_ = false;
  }

  std::size_t CapacityPackets() const noexcept { return slots_.size(); }
  std::size_t Size() const noexcept { return size_; }
  Sequence OldestSequence() const noexcept { return oldestSequence_; }
  Sequence NextSequence() const noexcept { return nextSequence_; }

private:
  std::vector<Packet> slots_;
  Sequence oldestSequence_ = 0;
  Sequence nextSequence_ = 0;
  Sequence startSequence_ = 0;
  std::size_t size_ = 0;
  bool haveStart_ = false;
};

// Return only bytes strictly before an unambiguous exact overlap with the
// beginning of this receiver's live stream. The caller has already matched
// the channel/device and PID view. A miss does not change either stream.
inline std::size_t SuiteBridgeSnapshotPrefix(
    const std::uint8_t *cached, std::size_t cachedSize,
    const std::uint8_t *live, std::size_t liveSize) noexcept
{
  constexpr std::size_t packetSize = SuiteBridgeTsPacketBuffer::PacketSize;
  constexpr std::size_t evidence = 8 * packetSize;
  if (!cached || !live || cachedSize % packetSize || liveSize % packetSize ||
      cachedSize < evidence || liveSize < evidence) return 0;

  std::size_t match = cachedSize;
  for (std::size_t pos = 0; pos <= cachedSize - evidence; pos += packetSize) {
    if (std::memcmp(cached + pos, live, evidence) != 0) continue;
    if (match != cachedSize) return 0; // ambiguous
    match = pos;
  }
  if (match == cachedSize || match == 0) return 0;
  const std::size_t overlap = std::min(cachedSize - match, liveSize);
  if (std::memcmp(cached + match, live, overlap) != 0) return 0;

  // Reject discontinuities, corrupt/scrambled packets and unexpected CC
  // changes in the candidate prefix and its matched continuation. A valid
  // duplicate or unusual adaptation sequence can conservatively miss.
  std::array<int, 8192> last;
  last.fill(-1);
  for (std::size_t pos = 0; pos < match + overlap; pos += packetSize) {
    const auto *p = cached + pos;
    if (p[0] != SuiteBridgeTsPacketBuffer::SyncByte ||
        (p[1] & 0x80) || (p[3] & 0xC0)) return 0;
    const unsigned pid = ((p[1] & 0x1F) << 8) | p[2];
    const unsigned control = (p[3] >> 4) & 3;
    const int cc = p[3] & 15;
    if (!control || pid == 0x1FFF) return 0;
    if (control & 2) {
      if ((control == 2 && p[4] != 183) ||
          (control == 3 && p[4] > 182) ||
          (p[4] && (p[5] & 0x80))) return 0;
    }
    if (last[pid] >= 0 &&
        cc != ((last[pid] + ((control & 1) ? 1 : 0)) & 15)) return 0;
    last[pid] = cc;
  }
  return match;
}

#endif
