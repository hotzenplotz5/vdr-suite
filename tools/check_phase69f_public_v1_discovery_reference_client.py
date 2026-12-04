#!/usr/bin/env python3
"""Guard the eighth bounded Phase 69.F public-v1 discovery reference client."""

import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")

def require(condition: bool, message: str) -> None:
    if not condition:
        raise SystemExit(message)

client = read("clients/reference-js/public-v1-client.js")
routes = set(re.findall(r"['\"](/api/[^'\"]+)['\"]", client))
require(
    {"/api/v1", "/api/v1/capabilities", "/api/v1/backends"}.issubset(routes),
    "accepted discovery routes disappeared: " + repr(sorted(routes)),
)
require(
    all(route.startswith("/api/v1") for route in routes),
    "non-public-v1 route entered reference client: " + repr(sorted(routes)),
)
for forbidden in (
    "/api/vdr/",
    "/api/security/browser-sessions",
    "/api/epg/",
    "/api/recordings/",
    "requestJsonWithFallback",
    "requestJsonWithFallbacks",
):
    require(forbidden not in client, "private/legacy fallback surface entered reference client: " + forbidden)

for token in (
    "createClient",
    "VdrSuitePublicClientError",
    "isPublicClientError",
    "normalized.fetch",
    "X-Correlation-ID",
    "limit",
    "cursor",
    "backendId",
    "order",
):
    require(token in client, "reference client contract drifted: " + token)

runtime = read("api/rest/src/PublicApiRuntime.cpp")
for route in ("/api/v1", "/api/v1/capabilities", "/api/v1/backends"):
    require(route in runtime, "reference client route missing from public runtime: " + route)

matrix = json.loads(read("docs/development/phase-69f-client-contract-matrix.json"))
require(len(matrix.get("publicV1Resources", [])) >= 8, "Phase-69 stable public-v1 baseline disappeared")
references = matrix.get("publicClientReferences", [])
reference = next((r for r in references if r.get("id") == "reference-js-discovery"), None)
require(reference is not None, "accepted discovery reference disappeared")
require(reference.get("path") == "clients/reference-js/public-v1-client.js", "reference path drifted")
require(reference.get("status") == "accepted", "discovery reference acceptance drifted")
require(
    set(reference.get("resources", [])) == {
        "GET /api/v1",
        "GET /api/v1/capabilities",
        "GET /api/v1/backends",
    },
    "reference discovery resource set drifted",
)

browser_client = read("web/frontend/api/client-api.js")
# Browser SearchTimer CRUD and preview use only these reviewed routes.
require(browser_client.count("'/api/v1/search-timers'") == 2,
        "browser SearchTimer CREATE and LIST paths must be exact")
require(browser_client.count("'/api/v1/search-timers/' + encodeURIComponent(id)") == 1,
        "browser SearchTimer resource path must use opaque id")
for suffix in ("'/version'", "'/mutations'", "'/preview'"):
    require("publicSearchTimerPath(normalized, " + suffix + ")" in browser_client,
            "browser SearchTimer resource route missing: " + suffix)
browser_client = browser_client.replace("'/api/v1/search-timers'", "'approved-searchtimer-collection'")
browser_client = browser_client.replace("'/api/v1/search-timers/' + encodeURIComponent(id)",
                        "'approved-searchtimer-resource' + encodeURIComponent(id)")
# F5 explicitly migrates the read-only SearchTimer draft preview.
draft_preview_route = "'/api/v1/search-timers/draft-preview'"
require(browser_client.count(draft_preview_route) == 1,
        "reviewed Browser SearchTimer draft preview route missing or duplicated")
require("return requestJson(" + draft_preview_route + ", {" in browser_client,
        "browser SearchTimer draft preview must use the reviewed request")
browser_client = browser_client.replace(draft_preview_route,
                                        "'approved-searchtimer-draft-preview'")
refresh_route = "'/api/v1/search-timers/preview-cache/refresh'"
require(browser_client.count(refresh_route) == 1 and
        "return requestJson(" + refresh_route in browser_client and
        "queryMutationOptions(Object.assign({}, input, {query, method:'POST'}))" in browser_client,
        "reviewed SearchTimer cache refresh POST drifted")
browser_client = browser_client.replace(refresh_route, "'approved-searchtimer-cache-refresh'")
operation_route = "'/api/v1/operations/' + encodeURIComponent(id)"
require(browser_client.count(operation_route) == 1,
        "reviewed Browser SearchTimer Operation GET missing or duplicated")
browser_client = browser_client.replace(operation_route,
                                        "'reviewed-searchtimer-operation' + encodeURIComponent(id)")
# Explicitly reviewed EPG Timer API-v1 create, with authoritative event GET.
for route in ("'/api/v1/epg/event'", "'/api/v1/epg/timer-intents'"):
    require(browser_client.count(route) == 1,
            "reviewed Browser EPG timer route missing: " + route)
    browser_client = browser_client.replace(route, "'reviewed-epg-timer'")
# R4 explicitly migrates these bounded recording operations. Keep the
# discovery boundary and reject every other unreviewed public route.
for route in (
    "'/api/v1/backends/' + encodeURIComponent(backendId) + '/recordings/metadata/trailer'",
    "'/api/v1/recordings/actions/' +\n      (input.execute === true ? 'execute' : 'validate')",
):
    require(browser_client.count(route) == 1,
            "reviewed Browser recording route missing or duplicated: " + route)
    browser_client = browser_client.replace(route, "'reviewed-recording-route'")
# Reviewed combined-search successor; discovery itself remains unchanged.
for route in (
    "'/api/v1/search'",
    "'/api/v1/recordings/' + recordingId + '/artwork/' + artworkId",
):
    require(browser_client.count(route) == 1,
            "reviewed Browser search route missing or duplicated: " + route)
    browser_client = browser_client.replace(route, "'reviewed-global-search-route'")
# The already-reviewed EPG window adds a second artwork URL projection.
epg_artwork = "'/api/v1/epg/artwork?backendId='"
epg_window = "'/api/v1/epg/window'"
require(browser_client.count(epg_artwork) == 2 and
        "const url = item.artworkAvailable ? " + epg_artwork in browser_client and
        "if (artwork.available) artwork.url = " + epg_artwork in browser_client,
        "reviewed Browser EPG search/window artwork routes drifted")
require(browser_client.count(epg_window) == 1 and
        "data = await requestJson(" + epg_window in browser_client and
        "query:{backendId,channelId,fromTime,untilTime,limit:192,cursor}" in browser_client,
        "reviewed Browser single-channel EPG window read drifted")
browser_client = browser_client.replace(epg_artwork, "'reviewed-epg-artwork'")
browser_client = browser_client.replace(epg_window, "'reviewed-epg-window'")
# Reviewed recording-person search: one exact public route, person-only mode.
person_route = "'/api/v1/search/recordings'"
require(browser_client.count(person_route) == 1 and "match:'person'" in browser_client,
        "reviewed Browser recording-person search route or mode drifted")
browser_client = browser_client.replace(person_route, "'reviewed-recording-person-search'")
# Reviewed Home movie/new offset reads and their shared cache-evidence path.
home_route = "'/api/v1/recordings'"
require(browser_client.count(home_route) == 4,
        "reviewed Home recording route missing or duplicated")
for view in ("movies", "new", "folders"):
    require(browser_client.count("query: {backendId, view: '" + view + "', limit, offset") == 1,
            "reviewed Home recording view missing or duplicated: " + view)
browser_client = browser_client.replace(home_route, "'reviewed-home-recording-view'")
# Reviewed native Channel Move uses the existing permission and exact scope.
channel_move = "'/api/v1/channels/actions/move'"
require(browser_client.count(channel_move) == 1 and
        "return requestJson(" + channel_move in browser_client and
        "query: {backendId: payload.backendId}, body, method: 'POST'" in browser_client,
        "reviewed Channel Move transport drifted")
browser_client = browser_client.replace(channel_move, "'reviewed-channel-move'")
snapshot_route = "'/api/v1/backends/' + encodeURIComponent(id) + '/snapshot'"
require(browser_client.count(snapshot_route) == 1,
        "reviewed backend snapshot read missing or duplicated")
browser_client = browser_client.replace(snapshot_route, "'reviewed-backend-snapshot'")
selector_route = "'/api/v1/browser/backends'"
require(browser_client.count(selector_route) == 1
        and "return requestJson(" + selector_route + ", options);" in browser_client,
        "browser backend selector must use its exact versioned route")
browser_client = browser_client.replace(selector_route, "'reviewed-browser-backend-selector'")
# The versioned first-party Browser EPG routes retain the existing cache
# semantics (web-client-api-contract-snapshot.md). They are not discovery
# routes; permit only the documented exact call sites.
for suffix, call in (
    ("now-next", "return requestJson("),
    ("now-next-artwork", "return requestJson("),
    ("window", "const legacy = () => requestJson("),
    ("channel-window", "return requestJson("),
):
    route = "'/api/v1/browser/epg/" + suffix + "'"
    require(browser_client.count(route) == 1 and
            call + route + ", options);" in browser_client,
            "reviewed Browser EPG cache route drifted: " + route)
    browser_client = browser_client.replace(route, "'reviewed-browser-epg-cache'")
require("/api/v1" not in browser_client,
        "non-equivalent bundled browser was silently migrated to public-v1")

test = read("clients/reference-js/tests/test_public_v1_discovery_client.js")
for token in (
    "https://suite.example/api/v1",
    "https://suite.example/api/v1/capabilities",
    "https://suite.example/api/v1/backends?limit=25&cursor=be1_after-a&sort=backendId&order=asc",
    "backend_unavailable",
    "assert.strictEqual(requests.length, beforeInvalid + 1)",
):
    require(token in test, "reference-client regression drifted: " + token)

doc = read("docs/development/phase-69f-public-v1-discovery-reference-client.md")
for token in (
    "main=19077e7110fdb8111aead43e15b6962767ac6234",
    "PR #375",
    "GET /api/v1",
    "GET /api/v1/capabilities",
    "GET /api/v1/backends",
    "reference client",
    "No browser Web Client API migration.",
):
    require(token in doc, "reference-client documentation drifted: " + token)

link = "[Phase 69.F Public-v1 Discovery Reference Client]"
require(link + "(development/phase-69f-public-v1-discovery-reference-client.md)" in read("docs/CURRENT.md"), "CURRENT must link reference client slice")
for path in (
    "docs/development/phase-69-public-api-kickoff.md",
    "docs/development/index.md",
    "docs/development/web-client-api-contract-snapshot.md",
):
    require(link + "(phase-69f-public-v1-discovery-reference-client.md)" in read(path), path + " must link reference client slice")

phase_make = read("mk/phase69-public-api-tests.mk")
for token in (
    "test-phase69f-public-v1-discovery-reference-client:",
    "test_public_v1_discovery_client.js",
    "check_phase69f_public_v1_discovery_reference_client.py",
):
    require(token in phase_make, "reference-client Make wiring drifted: " + token)

maintenance = read("mk/maintenance-tests.mk")
require("python3 tools/check_phase69f_public_v1_discovery_reference_client.py" in maintenance, "architecture group must run reference-client guard")
require("test-phase69f-public-v1-discovery-reference-client" in maintenance, "phase group must include reference-client slice")
require("test-phase69f-public-v1-discovery-reference-client" in read("mk/test-groups.mk"), "fast CI must include reference-client slice")

print("Phase 69.F public-v1 discovery reference-client guard passed.")
print("Reference client consumes only root, capabilities and Backend discovery.")
print("Browser transition contracts and explicitly reviewed successor routes retained.")
