# IPTV add-on metadata

This disabled source scaffold follows ADR-0069. Implementation, evidence and roadmap live in [addons/iptv](../../addons/iptv/README.md). The optional package identity is `vdr-suite-addon-iptv`; it is distinct from the native VDR `vdr-plugin-iptv` provider.

`make stage-addon MODULE=iptv DESTDIR=/isolated/root PREFIX=/usr` stages only the three metadata files. The existing `build-addon-deb` creates an inert scaffold package, not a playable add-on. The installed/runtime catalog and handlers are unchanged; no automatic activation, provider install, base-install dependency or service restart. Runtime packaging and real acceptance remain open.
