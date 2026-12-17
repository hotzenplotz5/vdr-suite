// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef VDR_SUITE_BRIDGE_MUSIC_SNAPSHOT_H
#define VDR_SUITE_BRIDGE_MUSIC_SNAPSHOT_H

#include "suitebridge_command_result.h"
#include "suitebridge_json_text.h"
#include <stdint.h>
#include <cstring>
#include <sstream>
#include <string>

// Read-only ABI mirror of the MP3 service.h at 1374958cfa98de1f64d274d5c1eee9bb22b3bd1a.
// Keep layout and native alignment byte-compatible. MP3 remains optional;
// these declarations do not link to, load or activate the plugin.
struct MP3CapabilitiesV1 {
  uint32_t size, flags;
};
struct MP3PlaybackStateV1 {
  uint32_t size, mode;
  uint64_t sequence, queueRevision, libraryRevision;
  int64_t trackId;
  int32_t positionMs, durationMs;
  int32_t selected, count;
  uint32_t loop, shuffle, stream, scan;
  char title[256], artist[256], filename[1024];
};

struct MP3EventV1 {
  uint32_t size, kind;
  MP3PlaybackStateV1 state;
};

inline bool IsSuiteBridgeMusicEvent(const MP3EventV1 &event)
{
  return event.size == sizeof(event) && event.state.size == sizeof(event.state) &&
      event.state.sequence != 0 && event.kind >= 1 && event.kind <= 7;
}

// Native event owner calls this on the VDR thread. First events, sequence
// gaps/restarts, changed library revisions and scan/library events are broad.
class SuiteBridgeMusicChangeClassifier {
  uint64_t sequence_=0, libraryRevision_=0;
public:
  bool CatalogMayHaveChanged(const MP3EventV1 &event) {
    const bool broad=!sequence_ || event.state.sequence!=sequence_+1 ||
        event.state.libraryRevision!=libraryRevision_ || event.kind==5 || event.kind==6;
    sequence_=event.state.sequence;libraryRevision_=event.state.libraryRevision;
    return broad;
  }
  void Reset(){sequence_=libraryRevision_=0;}
};

namespace suitebridge_music {
// Text may be truncated by fixed-size provider fields or use legacy charset.
// Preserve valid UTF-8, replace invalid bytes, and never leak JSON control bytes.
template<std::size_t N>
void AppendText(std::ostringstream &out, const char (&field)[N])
{
  const char *end = static_cast<const char *>(std::memchr(field, 0, N));
  suitebridge_json::AppendText(out, std::string_view(field, end ? end - field : N));
}
} // namespace suitebridge_music

// Called on the existing external-plugin lane. Provider capability settings
// are established at startup and PlaybackState is an in-memory snapshot.
template<class ServiceCaller>
SuiteBridgeCommandResult ReadSuiteBridgeMusicSnapshot(
    const std::string &payload, ServiceCaller call)
{
  if (!payload.empty()) return {true, 501, "music_snapshot_payload_invalid"};
  MP3CapabilitiesV1 caps{};
  caps.size = sizeof(caps);
  if (!call("MP3-Capabilities-v1", &caps))
    return {false, 0, "music_provider_unavailable"};
  if (caps.size != sizeof(caps))
    return {true, 451, "music_provider_schema_incompatible"};
  std::ostringstream out;
  out << "{\"schema\":1,\"flags\":" << caps.flags << ",\"playback\":";
  if (!(caps.flags & 1U)) {
    out << "null}";
    return {true, 900, out.str()};
  }
  MP3PlaybackStateV1 state{};
  state.size = sizeof(state);
  if (!call("MP3-PlaybackState-v1", &state) ||
      state.size != sizeof(state) || state.mode > 3)
    return {true, 451, "music_playback_snapshot_unavailable"};
  out << "{\"mode\":" << state.mode
      << ",\"sequence\":" << state.sequence
      << ",\"queueRevision\":" << state.queueRevision
      << ",\"libraryRevision\":" << state.libraryRevision
      << ",\"trackId\":" << state.trackId
      << ",\"positionMs\":" << state.positionMs
      << ",\"durationMs\":" << state.durationMs
      << ",\"selected\":" << state.selected
      << ",\"count\":" << state.count
      << ",\"loop\":" << state.loop
      << ",\"shuffle\":" << state.shuffle
      << ",\"stream\":" << state.stream
      << ",\"scan\":" << state.scan
      << ",\"title\":";
  suitebridge_music::AppendText(out, state.title);
  out << ",\"artist\":";
  suitebridge_music::AppendText(out, state.artist);
  // filename can contain a native path or private stream URL. Never forward.
  out << "}}";
  return {true, 900, out.str()};
}
#endif
