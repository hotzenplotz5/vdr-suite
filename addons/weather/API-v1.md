# Weather development Public API v1

The existing authenticated HTTP and backend owners serve the optional local native provider. This development API is not yet a released/frozen OpenAPI contract. Existing backend read grant (as for Image Gallery/Music) applies to forecast; existing administrator browser session, CSRF, audit and backend write policy apply to settings mutation. No new grant vocabulary.

| Method | Route |
| --- | --- |
| GET | /api/v1/addons/weather/forecast?backendId=ID |
| GET | /api/v1/addons/weather/settings?backendId=ID |
| POST | /api/v1/addons/weather/settings?backendId=ID |
| GET | /api/v1/addons/weather/activation?backendId=ID |
| POST | /api/v1/addons/weather/activation |

Activation uses the existing desiredEnabled/revision contract. The runtime requires the local backend, existing administrator intent and optional UI payload (same composition as Music). Metadata alone cannot activate it. The optional weather.js payload is still pending.

Forecast: backendId, enabled, providerAvailable, city (nullable on old native provider), refreshPending (nullable), currentIsForecast, current (nullable), hourly (up to 16) and daily (up to 7, display only five). Metric units; precipitation probability/humidity/cloud cover are fractions, timestamps are Unix seconds. Settings reads return non-secret config and configurationAvailable; 0.3.2 read-only provider is supported. Weather API responses are no-store.

POST settings JSON has the fixed fields location (null or object with city, latitude, longitude), updateInterval (null or integer minutes), apiKey (null, empty unchanged, or replacement). No key appears in response. Applied means native settings were persisted, not that the provider accepted the new key; refreshPending remains distinct. An uncertain native write is never retried automatically.

Existing native provider and weather UI/SSE integration still require real acceptance. No host configuration or installation is performed by this source change.
