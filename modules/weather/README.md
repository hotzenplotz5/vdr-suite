# Weather add-on metadata

This disabled scaffold follows the existing module contract. See [Weather implementation](../../addons/weather/README.md) and [roadmap](../../addons/weather/ROADMAP.md).

The native Weatherforecast plugin owns online requests, configuration and forecast data. The separate Suite runtime uses versioned native services; metadata cannot launch code, enable the add-on or grant permissions. No new provider process, secret store or cache.

`make stage-addon MODULE=weather DESTDIR=/isolated/root PREFIX=/usr` stages metadata only. The existing `build-addon-deb` target creates an inert scaffold package, not the finished Weather add-on. Runtime/UI package composition and real installation remain open.
