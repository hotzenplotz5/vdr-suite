# Music Add-on — private backend runtime

Native VDR MP3 remains the sole owner of music metadata, playback, favorites,
playlists, artwork and scans. MusicRuntime is the internal domain facade over
the existing SuiteBridge local control transport. It is composed in the
existing BackendRuntimeContext only for the configured loopback SuiteBridge
backend. An external SVDRP backend cannot be aliased to the local Unix socket.

The constructor has no external side effects. Core owns the explicit lifecycle,
backend scoping, installed package activation and actor permissions. This
slice does not activate the metadata-only package, expose any API or subscribe
automatically. Future API composition must use existing authorization and
change-feed lifecycle, not treat native capability flags as grants.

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

First development HTTP read contract: [API-v1.md](API-v1.md). Route wiring
is present; the package and activation remain inactive, as above.
