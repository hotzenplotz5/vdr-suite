# Music Add-on — native MP3 integration

Native VDR MP3 remains the sole owner of music metadata, playback, favorites,
playlists, artwork and scans. MusicRuntime is the internal domain facade over
the existing SuiteBridge local control transport. It is composed in the
existing BackendRuntimeContext only for the configured loopback SuiteBridge
backend. An external SVDRP backend cannot be aliased to the local Unix socket.

The constructor has no external side effects. Core owns the explicit lifecycle,
backend scoping, installed package activation and actor permissions. This
metadata-only package cannot activate itself. Development Public-v1 routes
and the optional native remote UI reuse existing authorization and change-feed
lifecycle; native capability flags are not grants.

Snapshot results are typed, with separate missing/unavailable/failed outcomes;
the private sequence/revisions are uint64 and the reported position is the
native last-change anchor, not a clock. A Music event is an invalidation hint;
the local hint revision is independent of the provider sequence. Reconnect
and coalescing require a new authoritative read. Do not clear existing client
views on transient failure or publish a stale snapshot as fresh.

The facade exposes the existing private catalog, control, play, artwork, edit
and scan result types. No second database, player, cache, source scanner,
socket server or public identifiers. A separate instance of the existing
transport isolates the optional Music subscription from status/HbbTV
subscriptions. Shutdown stops the subscription before owner teardown.

See [ROADMAP](ROADMAP.md) and [ADR-0068](../../docs/adr/ADR-0068-optional-addons-and-source-packaging.md).
The existing SuiteBridge control-plane Agent test covers the actual local
socket facade, snapshot validation, absent provider and reconnect hints.

Development HTTP contract: [API-v1.md](API-v1.md). The optional Music tab
browses native library pages and controls the native player, queue, favorites
and current-track lyrics. Stage metadata and the UI together in an isolated
root with `make stage-music-runtime DESTDIR=/isolated/root PREFIX=/usr`.
The normal base install remains independent. The admin settings card changes
existing desired intent; no automatic activation or browser audio. The complete
Debian package and real-VDR/remote Agent acceptance remain open.

The independent Browser player has its own cover, track metadata, shuffle and repeat controls. Native VDR state and artwork remain independent. Actual browser decode/gapless acceptance remains pending.

ReplayGain (Off/Track/Album) uses the native library's exact gain and peak values and Web Audio on compatible browsers. Without metadata or Web Audio, direct playback is retained. Browser and native volume/normalization settings are independent.

Optional Gapless mode uses Web Audio to decode current/next tracks and schedule adjacent PCM intervals without crossfade. It is off by default, applies from the next title, and requires compatible browser decoding and bounded local files. Direct streaming remains available for unsupported or oversized tracks. Actual audio-device continuity and codec-specific padding/priming are not yet runtime-accepted.

A late or unavailable buffered successor uses the ordinary direct player for the next track. The application does not report that transition as gapless. Browser-local Pause, Seek and volume remain available while buffered playback is active.
