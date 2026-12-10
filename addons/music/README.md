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
existing desired intent; no automatic activation. Browser audio uses existing
MediaSessions and the common Gateway, without native playback mutation. The
complete Debian package and real-VDR/remote Agent acceptance remain open.

The independent Browser player has its own cover, track metadata, shuffle and repeat controls. Native VDR state and artwork remain independent.

ReplayGain (Off/Track/Album) uses the native library's exact gain and peak values and Web Audio on compatible browsers. Without metadata or Web Audio, direct playback is retained. Browser and native volume/normalization settings are independent.

Optional Gapless mode uses Web Audio to decode current/next tracks and schedule adjacent PCM intervals without crossfade. It is off by default, applies from the next title, and requires compatible browser decoding and bounded local files. Direct streaming remains available for unsupported or oversized tracks. Local Chromium offline PCM tests decoded and joined generated WAV, FLAC, MP3, Opus and AAC/M4A fixtures with exact frame placement. Actual real-VDR/network, physical audio-device continuity and general codec-specific padding/priming acceptance remain open.

A late or unavailable buffered successor uses the ordinary direct player for the next track. The application does not report that transition as gapless. Browser-local Pause, Seek and volume remain available while buffered playback is active.

Optional offline PCM regression (not a mandatory CI gate): from the repository root, `python3 web/frontend/tests/test_music_gapless_pcm.py --chromium /usr/bin/chromium`. Requires locally available Playwright and ffmpeg; generates disposable fixtures, no VDR or server required. Run with `--no-sandbox` only in an isolated disposable environment when necessary.


Development MUSIC.H: Media Home exposes optional genre, favorite-track and playlist rails above the image gallery. Native catalog pages are bounded and loaded separately from the core Home; playback actions use the existing Music view and its native/local playback commands. Genre expansion currently opens tracks; grouped genre browsing, random album discovery, persistent playback and history are still pending. Runtime acceptance is pending.

Development MUSIC.H4: the existing local audio/Gapless/ReplayGain queue has one independent browser owner. The production shell retains the same media element on navigation and presents a bottom player; the full Music view exposes advanced controls. Logout, backend reset and add-on revocation dispose the owner. Cross-player arbitration and real browser acceptance remain to be verified.


Development MUSIC.H1/H2: Media Home shows the Music library shortcut and up to nine distinct randomly sampled albums when the native provider advertises sample/identity support. The sample is retained across navigation for the selected backend and refreshed on an observed library revision change. Genre tiles open native genre-filtered album, artist and track pages; exact album expansion remains a full release. Older providers retain their existing library and genre-track navigation. The required native MP3 extension is commit da52013c9bb1b2ac6fe8d97f038ef09a53524556; CI and runtime acceptance pending.


Development MUSIC.H5: local listening activity persistence uses the existing Core MediaSession repository and retains at most 100 current track identities per actor/backend. No new catalog or client-supplied metadata is stored. Session issuance/prefetch alone is not listening evidence. API/owner observation wiring and exact album projection are implemented.


Development H5: Media Home shows confirmed local listening history as track and album cards, using existing native identities and artwork. Direct playback reports only actual media playing; Gapless reports the current audible clock interval or its natural end, not prefetch. User/backend-scoped server persistence is refreshed on local owner observations and Home entry. Shared native VDR state is not falsely assigned to a user. Real browser and CI acceptance pending.

Local music survives navigation. Explicit local Live-TV or recording playback replaces it; background Live preview does not. Starting local music releases the existing video owner. Native VDR playback is independent of this browser-local arbitration.

Local Home playback actions start the existing global player directly, without opening the full Music view. Album and playlist queue expansion, Home catalog/history reads and Music-view catalog reads share per-backend client-side serialization to respect the native single-request worker. Obsolete queued reads are skipped. Native VDR playback and local listening history remain distinct; physical acceptance remains open.

The development candidate for local browser playback uses optional native `MP3-CatalogSourceReadSubmit-v1` (MP3 commit `fb81421f5b0bf5ea3309e0cc6c6725266034ab49`) in an updated SuiteBridge. This removes MainThreadHook scheduling from exact private source/ReplayGain reads while retaining media admission and the legacy fallback for older plugins. Real playback acceptance is still pending; update both compatible plugins for the direct path.

Development UI: album pages use a responsive per-release cover grid, exact album detail header and explicit Here/TV actions. Track rows distinguish title and metadata. The browser owner remains persistent; the dock is compact in both library and Home. Visible cover demand uses the existing artwork lane/service-worker capability, with bounded native catalog pages. No new API or playback owner.
