# Weather add-on metadata

This disabled scaffold follows the existing module contract. See [Weather implementation](../../addons/weather/README.md) and [roadmap](../../addons/weather/ROADMAP.md).

The native Weatherforecast plugin owns online requests, configuration and forecast data. The separate Suite runtime uses versioned native services; metadata cannot launch code, enable the add-on or grant permissions. No new provider process, secret store or cache.

`make stage-addon MODULE=weather DESTDIR=/isolated/root PREFIX=/usr` stages metadata only. The existing `build-addon-deb` target creates an inert scaffold package, not the finished Weather add-on. The separate `make stage-weather-runtime DESTDIR=/isolated/root PREFIX=/usr` stages the three metadata files and the optional weather.js asset. The full Debian build supplies `vdr-suite-addon-weather`, with the Suite daemon as a dependency and the native Weatherforecast provider only suggested. No automatic activation, provider install or service restart. Build and live lifecycle acceptance remain pending.
