# IPTV add-on

Optional IPTV domain implementation for VDR-Suite. See [roadmap](ROADMAP.md), [evaluation](EVALUATION.md) and [Suite improvement candidates](SUITE-IDEAS.md). The M3U parser and source catalog are currently backend-internal; `make test-addon-iptv-m3u` exercises them without network or VDR access. The bounded HTTP/authorized stream refresh path is tested against a disposable loopback HTTP fixture through the same focused target. The Core SQLite repository now persists source metadata and staged catalog generations with indexed paging; the actual source-owner connection, protected input/stream locators, public API and shared MediaSession remain in development.

Package metadata is maintained separately in [modules/iptv](../../modules/iptv/README.md), as for existing optional add-ons. The native `vdr-plugin-iptv` is a separate optional VDR provider, not the Suite add-on. No new player or native recording/EPG owner is intended.
