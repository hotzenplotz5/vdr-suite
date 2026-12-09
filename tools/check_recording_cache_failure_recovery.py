#!/usr/bin/env python3
"""Keep failed inventory reads outstanding until a successful cache commit."""
from pathlib import Path
root = Path(__file__).resolve().parents[1]
worker = (root / "core/daemon/src/DaemonRuntimeRecordingCache.cpp").read_text()
polling = (root / "core/daemon/src/DaemonRuntimePolling.cpp").read_text()
runtime = (root / "core/daemon/src/DaemonRuntime.cpp").read_text()
refresh = worker[worker.index("void DaemonRuntime::refreshRecordingCacheForAllBackends("):
                 worker.index("void DaemonRuntime::publishCompletedRecordingRefreshes()")]
assert refresh.count("recordingCacheRefreshQueue_.failed(backendRuntimeContext->backendId)") == 4, \
    "partial inventory, repository rejection and both exception paths must retain dirty work"
partial = refresh[refresh.index("if (incomplete) {"):
                  refresh.index("backendRuntimeContext->recordingInventoryDeferred = false;")]
assert "recordingCacheRefreshQueue_.failed(" in partial and "continue;" in partial
assert "markRefreshFailed(" not in partial and "markRefreshFinished(" not in partial
assert "replaceRecordingsForBackend(" not in partial and "completed(" not in partial
assert refresh.index("recordingInventoryMissingExistingLocalPath(") < refresh.index("if (incomplete) {")
for marker in ("else {", "catch (const std::exception& error)", "catch (...)"):
    section = refresh[refresh.index(marker):]
    assert section.index("recordingCacheRefreshQueue_.failed(") < section.index("markRefreshFailed(")
assert refresh.index("if (stored)") < refresh.index("recordingCacheRefreshQueue_.completed(")
assert refresh.index("runOutsideLease(") < refresh.index("getRecordingsForRefresh()") < refresh.index("replaceRecordingsForBackend(")
assert "service->getRecordings();" not in refresh
# Both startup and accepted worker completions use the same routing helper.
# A recording change requests the existing durable cache refresh, never
# the immediate snapshot change feed; other domains keep their normal path.
routing = polling[polling.index("std::vector<VdrChangeEvent> DaemonRuntime::collectVdrPollingChanges("):
                  polling.index("void DaemonRuntime::publishCompletedVdrPolls()")]
assert "context.pollingService->changeEvents()" in routing
recordings = routing[routing.index("if (change.type() == VdrChangeType::RecordingsChanged)"):
                     routing.index("} else {")]
assert "recordingCacheRefreshQueue_.request(context.backendId);" in recordings
assert "readyChanges.push_back(" not in recordings
assert "appendChanges(" not in routing and "publishChangeFeedEntry(" not in routing
assert "readyChanges.push_back(change);" in routing[routing.index("} else {"):]

# Only completions accepted by the coordinator may reach that helper.
completion = polling[polling.index("void DaemonRuntime::publishCompletedVdrPolls()"):
                     polling.index("void DaemonRuntime::pollVdrAndUpdateChangeFeed()")]
assert completion.index("backendPollingCoordinator_->publishCompleted(") < completion.index(
    "std::find(completed.begin(), completed.end(),")
assert completion.index("std::find(completed.begin(), completed.end(),") < completion.index(
    "collectVdrPollingChanges(*context)")
assert completion.index("collectVdrPollingChanges(*context)") < completion.index("appendChanges(")
assert "changes, context->backendId" in completion
startup = polling[polling.index("void DaemonRuntime::pollVdrAndUpdateChangeFeed()"):]
assert "if (!providerPollingAsync_)\n            readyChanges = collectVdrPollingChanges(*backendRuntimeContext);" in startup
assert "publishCompletedRecordingRefreshes();" in runtime
assert runtime.index("publishCompletedVdrPolls();") < runtime.index(
    "const bool externalHint = externalVdrChangeHint_.exchange(false);")
publication = worker[worker.index("void DaemonRuntime::publishCompletedRecordingRefreshes()"):]
assert "takeCompleted()" in publication and "publishChangeFeedEntry(" in publication
print("Recording cache failure recovery and commit-before-feed wiring: PASS")
