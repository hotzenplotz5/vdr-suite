# Music – optional VDR-Suite add-on

**State:** metadata remains a scaffold; a separate experimental native-remote runtime is in development.

Development is now tracked in [MUSIC.0–MUSIC.6](../../addons/music/ROADMAP.md). Native VDR MP3 owns the catalog, scanner, metadata and native playback; Suite consumes versioned services. Implementation belongs in `addons/music/`, not this metadata directory. The local runtime, development Public-v1 routes, and optional web UI exist in source. No remote Agent or independent browser audio is claimed.

Scope: music discovery, library identity and metadata, playlists and playback through a stable Suite client API. Music tracks/albums/artists are not VDR recordings; do not inherit recording-destructive operations or create a separate authentication/session owner.

Scanning, metadata parsing, embedded cover art and playlist input are untrusted. Bound file sizes, parse time, source paths and resource consumption; protect per-actor visibility; reuse the existing Suite media session boundary when a later design justifies it.

`addon.json` advertises no runtime capability or entrypoint. Stage metadata only via `make stage-addon MODULE=music DESTDIR=/isolated/root PREFIX=/usr`. See [AGENTS.md](AGENTS.md) and [ADR-0068](../../docs/adr/ADR-0068-optional-addons-and-source-packaging.md).

To build a distinct, **inactive** metadata-only `.deb` from sources, use the explicit `make build-addon-deb MODULE=music OUTPUT_DIR=/isolated/output ADDON_MAINTAINER='Name <valid@example.org>'` target from the repository root. This does not install or enable any runtime functionality.

The installed catalog recognizes this module metadata only through the [read-only registry](../../docs/development/addon-installed-registry-contract.md). Metadata alone never activates it or grants privileges. The separate `make stage-music-runtime DESTDIR=/isolated/root PREFIX=/usr` stages the known optional UI asset plus this metadata. It neither installs on a host nor changes administrator intent. A runnable Debian package, real-VDR test and final activation acceptance remain open.
