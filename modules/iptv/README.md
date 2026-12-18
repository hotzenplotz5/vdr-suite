# IPTV add-on metadata

This disabled source scaffold follows ADR-0069. Implementation, evidence and roadmap live in [addons/iptv](../../addons/iptv/README.md). The optional package identity is `vdr-suite-addon-iptv`; it is distinct from the native VDR `vdr-plugin-iptv` provider.

`make stage-addon MODULE=iptv DESTDIR=/isolated/root PREFIX=/usr` stages only the three metadata files. The existing `build-addon-deb` creates an inert scaffold package, not a playable add-on. The source metadata remains a disabled scaffold, not runtime authority. `make stage-iptv-runtime DESTDIR=/isolated/root PREFIX=/usr` stages the metadata and the optional Webfrontend module `modules/iptv.js` in the same binary package owner as the existing Debian add-on layout. No automatic activation, provider install, base-install dependency or service restart. Actual package/daemon/browser acceptance remains open.
