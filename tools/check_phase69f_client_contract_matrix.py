#!/usr/bin/env python3
"""Guard the fourth bounded Phase 69.F client-contract matrix slice."""

import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MATRIX_PATH = ROOT / "docs/development/phase-69f-client-contract-matrix.json"

def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")

def require(condition: bool, message: str) -> None:
    if not condition:
        raise SystemExit(message)

matrix = json.loads(MATRIX_PATH.read_text(encoding="utf-8"))
require(matrix.get("schemaVersion") == 1, "client-contract matrix schemaVersion drifted")
require(matrix.get("phase") == "69.F", "client-contract matrix phase drifted")
require(
    matrix.get("baselineMain") == "83bd7c3522d4cdaef6d24b529fc46c44994275b9",
    "client-contract matrix baseline drifted",
)

required_families = {"browser", "tv", "mobile", "desktop", "kodi", "automation"}
require(set(matrix.get("clientFamilies", [])) == required_families, "client family coverage drifted")

allowed_classifications = {
    "pre-v1-transition",
    "first-party-private",
    "bounded-domain-plane",
}

base_client = read("web/frontend/api/client-api.js")
genre_client = read("web/frontend/api/genre-client-api.js")
remote_client = read("web/frontend/api/live-remote-client-api.js")

base_operations = set(re.findall(r"function\s+((?:fetchClient|fetchPublicNativeTimer|fetchPublicManualTimer|fetchPublicSearchTimer|mutatePublicSearchTimer|fetchPublicRecordingAction|fetchPublicHomeMovies|fetchPublicHomeNew|fetchPublicRecordingFolder)[A-Za-z0-9_]*)\s*\(", base_client))
genre_operations = set(re.findall(r"function\s+((?:fetchClient|fetchPublicRecordingGenres|fetchPublicGenreRecordings)[A-Za-z0-9_]*)\s*\(", genre_client))
remote_operations = set(re.findall(r"function\s+(fetchClient[A-Za-z0-9_]+)\s*\(", remote_client))
require("function createClientLiveUpdateSource()" in remote_client, "Live Remote update-source operation disappeared")
remote_operations.add("createClientLiveUpdateSource")
require("function createClientOperationUpdateSource(operationId)" in remote_client,
        "Media-Tools Operation SSE client disappeared")
remote_operations.add("createClientOperationUpdateSource")

require(len(base_operations) == 53, f"expected 53 base client operations, found {len(base_operations)}")
require(len(genre_operations) == 5, f"expected 5 Genre client operations, found {len(genre_operations)}")
require(len(remote_operations) == 4, f"expected 4 Live Remote operations, found {len(remote_operations)}")

discovered_operations = base_operations | genre_operations | remote_operations
require(len(discovered_operations) == 62, f"expected 62 classified browser Client API operations, found {len(discovered_operations)}")

classified = []
groups = matrix.get("browserClientGroups", [])
require(groups, "client-contract matrix has no browserClientGroups")
for group in groups:
    classification = group.get("classification")
    require(classification in allowed_classifications, f"unknown client classification: {classification}")
    exports = group.get("exports", [])
    require(exports, f"empty client group: {group.get('domain')}")
    classified.extend(exports)

require(len(classified) == len(set(classified)), "client-contract matrix classifies at least one operation more than once")
require(
    set(classified) == discovered_operations,
    "client-contract matrix operation coverage drifted: "
    f"missing={sorted(discovered_operations - set(classified))} "
    f"unknown={sorted(set(classified) - discovered_operations)}",
)

for source_name, source in (
    ("base", base_client),
    ("genre", genre_client),
    ("live-remote", remote_client),
):
    if source_name == "base":
        # Browser SearchTimer CRUD and preview use only these reviewed routes.
        require(source.count("'/api/v1/search-timers'") == 2,
                "browser SearchTimer CREATE and LIST paths must be exact")
        require(source.count("'/api/v1/search-timers/' + encodeURIComponent(id)") == 1,
                "browser SearchTimer resource path must use opaque id")
        for suffix in ("'/version'", "'/mutations'", "'/preview'"):
            require("publicSearchTimerPath(normalized, " + suffix + ")" in source,
                    "browser SearchTimer resource route missing: " + suffix)
        source = source.replace("'/api/v1/search-timers'", "'approved-searchtimer-collection'")
        source = source.replace("'/api/v1/search-timers/' + encodeURIComponent(id)",
                                "'approved-searchtimer-resource' + encodeURIComponent(id)")
        draft_route = "'/api/v1/search-timers/draft-preview'"
        require(source.count(draft_route) == 1,
                "browser SearchTimer draft preview GET must be exact")
        source = source.replace(draft_route, "'approved-searchtimer-draft-preview'")
        refresh_route = "'/api/v1/search-timers/preview-cache/refresh'"
        require(source.count(refresh_route) == 1 and
                "return requestJson(" + refresh_route in source and
                "queryMutationOptions(Object.assign({}, input, {query, method:'POST'}))" in source,
                "reviewed SearchTimer cache refresh POST drifted")
        source = source.replace(refresh_route, "'approved-searchtimer-cache-refresh'")
        operation_route = "'/api/v1/operations/' + encodeURIComponent(id)"
        require(source.count(operation_route) == 1,
                "browser SearchTimer Operation GET must be exact")
        source = source.replace(operation_route,
                                "'reviewed-searchtimer-operation' + encodeURIComponent(id)")
        # Explicitly audited API-v1 EPG CREATE read/write pair. Both routes
        # are required together; unknown public-v1 browser uses still fail.
        for route in ("'/api/v1/epg/event'", "'/api/v1/epg/timer-intents'"):
            require(source.count(route) == 1,
                    "browser EPG timer v1 route must be exact: " + route)
            source = source.replace(route, "'approved-epg-timer'")
        # Scoped recording action and trailer wrappers, not broad route prefixes.
        for route in (
            "'/api/v1/backends/' + encodeURIComponent(backendId) + '/recordings/metadata/trailer'",
            "'/api/v1/recordings/actions/' +\n      (input.execute === true ? 'execute' : 'validate')",
        ):
            require(source.count(route) == 1, "reviewed recording route drifted: " + route)
            source = source.replace(route, "'approved-recording-route'")
        # Reviewed combined-search successor: one exact read and its existing
        # public artwork resources, never a general public prefix allowance.
        for route in (
            "'/api/v1/search'",
            "'/api/v1/recordings/' + recordingId + '/artwork/' + artworkId",
        ):
            require(source.count(route) == 1, "reviewed search route drifted: " + route)
            source = source.replace(route, "'approved-global-search-route'")
        # The existing single-channel paginated EPG window also projects the
        # same public artwork resource. Keep both exact callers and the
        # bounded, scoped read; do not allow arbitrary public EPG routes.
        epg_artwork = "'/api/v1/epg/artwork?backendId='"
        epg_window = "'/api/v1/epg/window'"
        require(source.count(epg_artwork) == 2 and
                "const url = item.artworkAvailable ? " + epg_artwork in source and
                "if (artwork.available) artwork.url = " + epg_artwork in source,
                "reviewed EPG search/window artwork routes drifted")
        require(source.count(epg_window) == 1 and
                "data = await requestJson(" + epg_window in source and
                "query:{backendId,channelId,fromTime,untilTime,limit:192,cursor}" in source,
                "reviewed single-channel EPG window read drifted")
        source = source.replace(epg_artwork, "'approved-epg-artwork'")
        source = source.replace(epg_window, "'approved-epg-window'")
        # Cast search uses the same reviewed Recording search resource.
        person_route = "'/api/v1/search/recordings'"
        require(source.count(person_route) == 1,
                "browser person search route must be exact")
        require("match:'person'" in source,
                "browser cast search must select only person matches")
        source = source.replace(person_route, "'approved-recording-person-search'")
        # Reviewed Home offset reads: exactly one dispatch for each view;
        # the fourth literal is the cache proof restriction, not a dispatch.
        home_route = "'/api/v1/recordings'"
        require(source.count(home_route) == 4,
                "Home movie/new read/cache evidence route drifted")
        for view in ("movies", "new", "folders"):
            require(source.count("query: {backendId, view: '" + view + "', limit, offset") == 1,
                    "Home recording view must be exact: " + view)
        source = source.replace(home_route, "'approved-home-recording-view'")
        # Channel move and cached backend summary are exact reviewed routes.
        move_route = "'/api/v1/channels/actions/move'"
        require(source.count(move_route) == 1 and
                "return requestJson(" + move_route in source and
                "query: {backendId: payload.backendId}, body, method: 'POST'" in source,
                "reviewed channel move transport drifted")
        source = source.replace(move_route, "'approved-channel-move'")
        snapshot_route = "'/api/v1/backends/' + encodeURIComponent(id) + '/snapshot'"
        require(source.count(snapshot_route) == 1,
                "reviewed backend snapshot transport drifted")
        source = source.replace(snapshot_route, "'approved-backend-snapshot'")
        selector_route = "'/api/v1/browser/backends'"
        require(source.count(selector_route) == 1
                and "return requestJson(" + selector_route + ", options);" in source,
                "browser backend selector must use its exact versioned route")
        source = source.replace(selector_route, "'approved-browser-backend-selector'")
        for route in ("'/api/v1/browser/epg/now-next'", "'/api/v1/browser/epg/now-next-artwork'",
                      "'/api/v1/browser/epg/channel-window'"):
            require(source.count(route) == 1 and
                    "return requestJson(" + route + ", options);" in source,
                    "browser EPG batch contract drifted: " + route)
            source = source.replace(route, "'approved-browser-epg-cache'")
        browser_window = "'/api/v1/browser/epg/window'"
        require(source.count(browser_window) == 1 and
                "const legacy = () => requestJson(" + browser_window + ", options);" in source,
                "browser EPG window compatibility owner drifted")
        source = source.replace(browser_window, "'approved-browser-epg-window'")

    if source_name == "genre":
        require("fetchClientRecordingForPublicId" not in source,
                "retired opaque-to-private browser detail bridge returned")
        # Reviewed recording facet/membership and EPG overview/card reads.
        for route in ("'/api/v1/genres/epg/events'", "'/api/v1/epg/artwork'", "'/api/v1/epg/preferred-artwork'"):
            require(source.count(route) == 1, "EPG Genre result/artwork route must be exact: " + route)
            source = source.replace(route, "'approved-epg-genre-result'")
        epg_overview = "'/api/v1/genres/epg'"
        require(source.count(epg_overview) == 1, "EPG Genre overview route must be exact")
        require("return fetchPublicEpgGenreOverview(normalized);" in source,
                "EPG Genre overview must use the reviewed public route")
        source = source.replace(epg_overview, "'approved-epg-genre-overview'")
        route = "'/api/v1/genres'"
        require(source.count(route) == 1, "recording Genre overview route must be exact")
        require("return fetchPublicRecordingGenres(normalized);" in source,
                "recording Genre overview must use the reviewed public route")
        source = source.replace(route, "'approved-recording-genre-overview'")
        membership_route = "'/api/v1/genres/recordings'"
        require(source.count(membership_route) == 1,
                "recording Genre membership route must be exact")
        source = source.replace(membership_route, "'approved-recording-genre-membership'")
    if source_name == "live-remote":
        browser_events = "'/api/v1/browser/events'"
        require(source.count(browser_events) == 1 and
                "new global.EventSource(" + browser_events + ", {withCredentials: true})" in source and
                "'/api/vdr/live'" not in source,
                "versioned first-party SSE must retain one physical EventSource")
        source = source.replace(browser_events, "'approved-browser-events'")
        # MT.EVENT: explicitly reviewed actor-owned, read-only Operation SSE.
        # Does not add a general browser public-v1 client migration.
        route = "'/api/v1/operations/' + encodeURIComponent(operationId) + '/events'"
        require(source.count(route) == 1,
                "Media Tools SSE must subscribe only to one exact Operation")
        source = source.replace(route, "'approved-media-operation-event'")
    require("/api/v1" not in source,
            f"{source_name} browser Client API started consuming unreviewed /api/v1 resources")

resources = matrix.get("publicV1Resources", [])
resource_pairs = {(item.get("method"), item.get("template")) for item in resources}
expected_resource_pairs = {
    ("GET", "/api/v1"),
    ("GET", "/api/v1/capabilities"),
    ("GET", "/api/v1/backends"),
    ("GET", "/api/v1/accounts"),
    ("GET", "/api/v1/operations/{operationId}"),
    ("GET", "/api/v1/timer-assignments?backend={backendId}"),
    ("GET", "/api/v1/search-timers?backend={backendId}"),
    ("GET", "/api/v1/timer-assignments/{timerAssignmentId}?backend={backendId}"),
    ("POST", "/api/v1/timer-assignments/{timerAssignmentId}?backend={backendId}"),
    ("GET", "/api/v1/channels?backendId={backendId}"),
    ("GET", "/api/v1/recordings?backendId={backendId}"),
}
require(resource_pairs == expected_resource_pairs, "declared stable public-v1 resource/method set drifted")

public_runtime = read("api/rest/src/PublicApiRuntime.cpp")
for token in (
    'constexpr const char* PublicApiV1Root = "/api/v1";',
    'constexpr const char* PublicOperationPrefix = "/api/v1/operations/";',
    '"/api/v1/timer-assignments"',
    '"/api/v1/search-timers"',
    '"/api/v1/backends"',
    '"/api/v1/accounts"',
    '"/api/v1/channels"',
    '"/api/v1/recordings"',
    'if (path == "/api/v1/capabilities")',
):
    require(token in public_runtime, "accepted public-v1 runtime token drifted: " + token)

for absent in (
    "/api/v1/program-events",
):
    require(absent not in public_runtime, f"new public resource requires an intentional matrix successor slice: {absent}")

api_router = read("api/rest/src/ApiRouter.cpp")
require('if (path == "/api/backends")' in api_router, "pre-v1 backend discovery route disappeared")
require('if (path == "/api/backends/default")' in api_router, "pre-v1 default-backend route disappeared")

references = matrix.get("publicClientReferences", [])
require(len(references) == 9, "expected nine public client reference slices including Recording and SearchTimer candidates")
searchtimer_reference = next((r for r in references if r.get("id") == "reference-js-search-timer-collection"), None)
require(searchtimer_reference is not None, "Public SearchTimer reference missing")
require(searchtimer_reference.get("status") == "candidate", "SearchTimer reference must stay a candidate before acceptance")
require(searchtimer_reference.get("resources") == [
    "GET /api/v1/search-timers?backend={backendId}"
], "SearchTimer reference method/scope drift")
require("getSearchTimers(options)" in read("clients/reference-js/public-v1-client.js"), "SearchTimer reference method missing")

recording_reference = next((r for r in references if r.get("id") == "reference-js-recording-collection"), None)
require(recording_reference is not None, "R2 Recording collection reference not inventoried")
require(recording_reference.get("status") == "candidate", "Recording collection must remain candidate before acceptance")
require(recording_reference.get("resources") == ["GET /api/v1/recordings?backendId={backendId}"], "Recording reference drift")
require("getRecordings(options)" in read("clients/reference-js/public-v1-client.js"), "Recording reference client missing")

discovery_reference = next((r for r in references if r.get("id") == "reference-js-discovery"), None)
require(discovery_reference is not None, "public discovery reference disappeared")
require(discovery_reference.get("path") == "clients/reference-js/public-v1-client.js", "public discovery reference path drifted")
require(discovery_reference.get("status") == "accepted", "public discovery reference must remain accepted")
require(
    set(discovery_reference.get("resources", [])) == {
        "GET /api/v1",
        "GET /api/v1/capabilities",
        "GET /api/v1/backends",
    },
    "public discovery reference resource set drifted",
)
channel_reference = next((r for r in references if r.get("id") == "reference-js-channel-collection"), None)
require(channel_reference is not None, "public Channel reference slice disappeared")
require(channel_reference.get("path") == "clients/reference-js/public-v1-client.js", "public Channel reference path drifted")
require(
    channel_reference.get("resources") == ["GET /api/v1/channels?backendId={backendId}"],
    "public Channel reference resource drifted",
)
require(channel_reference.get("status") == "accepted", "public Channel reference must remain accepted")
timer_collection_reference = next(
    (r for r in references if r.get("id") == "reference-js-timer-assignment-collection"),
    None,
)
require(timer_collection_reference is not None, "public TimerAssignment collection reference disappeared")
require(
    timer_collection_reference.get("resources") == ["GET /api/v1/timer-assignments?backend={backendId}"],
    "public TimerAssignment collection reference drifted",
)
require(
    timer_collection_reference.get("status") == "accepted",
    "public TimerAssignment collection reference must remain accepted",
)
timer_item_reference = next(
    (r for r in references if r.get("id") == "reference-js-timer-assignment-item"),
    None,
)
require(timer_item_reference is not None, "public TimerAssignment item reference disappeared")
require(
    timer_item_reference.get("resources") == [
        "GET /api/v1/timer-assignments/{timerAssignmentId}?backend={backendId}"
    ],
    "public TimerAssignment item reference drifted",
)
require(
    timer_item_reference.get("status") == "accepted",
    "public TimerAssignment item reference must remain accepted",
)
timer_create_reference = next(
    (r for r in references if r.get("id") == "reference-js-timer-create-admission"),
    None,
)
require(timer_create_reference is not None, "public Timer CREATE reference disappeared")
require(
    timer_create_reference.get("resources") == [
        "POST /api/v1/timer-assignments/{timerAssignmentId}?backend={backendId}"
    ],
    "public Timer CREATE reference resource drifted",
)
require(
    timer_create_reference.get("status") == "accepted",
    "public Timer CREATE reference must remain accepted",
)
operation_reference = next(
    (r for r in references if r.get("id") == "reference-js-operation-item"),
    None,
)
require(operation_reference is not None, "public Operation reference disappeared")
require(
    operation_reference.get("resources") == ["GET /api/v1/operations/{operationId}"],
    "public Operation reference resource drifted",
)
require(
    operation_reference.get("status") == "accepted",
    "public Operation reference must remain accepted",
)
account_reference = next(
    (r for r in references if r.get("id") == "reference-js-account-collection"),
    None,
)
require(account_reference is not None, "public Account reference disappeared")
require(
    account_reference.get("resources") == ["GET /api/v1/accounts"],
    "public Account reference resource drifted",
)
require(
    account_reference.get("status") == "accepted",
    "public Account reference must remain accepted",
)

public_contracts = {
    resource["method"] + " " + resource["template"]
    for resource in matrix.get("publicV1Resources", [])
}
reference_contracts = {
    contract
    for reference in references
    for contract in reference.get("resources", [])
}
require(
    reference_contracts == public_contracts,
    "reference client must cover exactly the stable public-v1 contract set",
)

candidate = matrix.get("derivedNextRuntimeCandidate", {})
require(
    candidate.get("domain") == "phase69-complete",
    "accepted exact public-v1 coverage must leave Phase 69 complete",
)
require(candidate.get("proposedTemplate") is None, "Phase-69 closeout must not preselect another public route")

backend_group = next((g for g in groups if g.get("domain") == "backends"), None)
require(
    backend_group and backend_group.get("publicV1Relation") == "partial-non-equivalent",
    "Backend browser/public non-equivalence classification drifted",
)

timer_group = next((g for g in groups if g.get("domain") == "timers"), None)
channel_group = next((g for g in groups if g.get("domain") == "channels"), None)
require(timer_group and timer_group.get("publicV1Relation") == "scoped-public-v1"
        and timer_group.get("timerAssignmentRelation") == "non-equivalent",
        "Native Timer Public-v1 classification or TimerAssignment separation drifted")
require(channel_group and channel_group.get("publicV1Relation") == "partial-non-equivalent", "Channel non-equivalence classification drifted")

require(base_client.count("return requestJsonWithFallback(") == 0, "matrix expects all browser wrapper fallbacks to be retired")
timer_start = base_client.find("function fetchClientTimers(options)")
timer_end = base_client.find("function fetchClientTimerConflicts(options)", timer_start)
timer_body = base_client[timer_start:timer_end]
require(
    "/api/vdr/timers/live" not in timer_body
    and "publicNativeTimerClient().getLiveNativeTimers(" in timer_body,
    "Timer live route drifted after dedicated successor",
)
require(
    "requestJsonWithFallback" not in timer_body
    and "'/api/vdr/timers'" not in timer_body,
    "retired Timer snapshot fallback returned",
)

epg_cache = read("web/frontend/epg-cache.js")
epg_start = epg_cache.find("function loadLiveNowNextEvents()")
epg_end = epg_cache.find("function loadCachedNowNextEvents", epg_start)
require(epg_start >= 0 and epg_end > epg_start, "cannot bound Home EPG fallback")
epg_body = epg_cache[epg_start:epg_end]
require(
    "fetchJsonOrThrow('/api/epg/now-next?from=-1')" in epg_body,
    "Home EPG canonical route drifted",
)
require(
    "/api/vdr/events" not in epg_body,
    "retired Home EPG fallback returned",
)
require(
    ".catch(() => ({ events: [] }))" in epg_body,
    "Home EPG fail-soft behavior drifted",
)
deferred_fallback_ids = {
    item.get("id")
    for item in matrix.get("explicitDeferredFallbacks", [])
}
require(
    deferred_fallback_ids == set(),
    "all explicitly deferred browser fallbacks must be retired after the Timer successor",
)

for route in (
    "/api/security/browser-sessions",
    "/api/security/browser-sessions/current",
    "/api/security/browser-sessions/logout",
):
    require(route in remote_client, "browser-session private route drifted: " + route)

doc = read("docs/development/phase-69f-client-contract-matrix.md")
for token in (
    "53 base ",
    "fetchClient*",
    "Browser, TV, mobile, desktop and Kodi",
    "GET /api/v1/backends",
    "stabilized by the successor Backend collection slice",
    "fresh live audit",
    "Home/LiveTV-sensitive",
):
    require(token in doc, "client-contract matrix documentation drifted: " + token)

snapshot = read("docs/development/web-client-api-contract-snapshot.md")
require(
    "[Phase 69.F Client Contract Matrix](phase-69f-client-contract-matrix.md)" in snapshot,
    "Web Client API snapshot must link the 69.F client-contract matrix",
)

current = read("docs/CURRENT.md")
require(
    "[Phase 69.F Client Contract Matrix](development/phase-69f-client-contract-matrix.md)" in current,
    "CURRENT must link the fourth 69.F slice",
)

kickoff = read("docs/development/phase-69-public-api-kickoff.md")
require(
    "[Phase 69.F Client Contract Matrix](phase-69f-client-contract-matrix.md)" in kickoff,
    "Phase-69 kickoff must link the fourth 69.F slice",
)

development_index = read("docs/development/index.md")
require(
    "[Phase 69.F Client Contract Matrix](phase-69f-client-contract-matrix.md)" in development_index,
    "development index must link the client-contract matrix",
)

roadmap = read("docs/planning/roadmap.md")
for token in (
    "client wrappers consume stable v1 contracts",
    "browser, TV, mobile, desktop and Kodi integrations receive a documented stable boundary",
):
    require(token in roadmap, "roadmap 69.F acceptance direction drifted: " + token)

phase_make = read("mk/phase69-public-api-tests.mk")
for token in (
    "test-phase69f-client-contract-matrix:",
    "python3 tools/check_phase69f_client_contract_matrix.py",
):
    require(token in phase_make, "matrix Make wiring drifted: " + token)

maintenance = read("mk/maintenance-tests.mk")
require("python3 tools/check_phase69f_client_contract_matrix.py" in maintenance, "architecture group must run client-contract matrix guard")
require("test-phase69f-client-contract-matrix" in maintenance, "phase group must include client-contract matrix")

test_groups = read("mk/test-groups.mk")
require("test-phase69f-client-contract-matrix" in test_groups, "fast CI must include client-contract matrix")

print("Phase 69.F client-contract matrix guard passed.")
print("Classified browser Client API operations: 62 exactly once (including native Timer reads/writers, recording actions, trailer, Genre membership and public folder/movies/new reads).")
print("Public-v1 method/resource contracts: 9 accepted, 2 scoped read-only candidates (Recording R2 and SearchTimer).")
print("Nine accepted reference-client contracts retained; Recording R2 and SearchTimer post-69 candidates explicitly inventoried.")
