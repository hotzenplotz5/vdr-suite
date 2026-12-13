#!/usr/bin/env python3
"""Bounded structural regression: an actor-owned HEVC operation GET is never an FFprobe worker."""

from pathlib import Path

init = Path("core/daemon/src/DaemonRuntimeInitialization.cpp").read_text()
worker = Path("core/daemon/src/DaemonRuntimeMediaTools.cpp").read_text()
lifecycle = Path("core/daemon/src/DaemonRuntime.cpp").read_text()
hero = Path("web/frontend/recordings2-hero-detail.js").read_text()

anchor = '503, "HEVC operation readback unavailable."'
start = init.find(anchor)
assert start >= 0, "HEVC operation GET registration missing"
end = init.find("const auto& op = found.operation;", start)
assert end > start, "operation GET response boundary missing"
get_handler = init[start:end]

assert "tryReconcileMediaShrinkStage(" not in get_handler, (
    "HTTP GET must not execute full private Stage readback"
)
assert "NativeProcessRunner" not in get_handler, (
    "HTTP GET must not start a potentially long FFprobe"
)
assert "mutationOperationReadService_->findForActor" in get_handler, (
    "actor-owned status must remain the authoritative read"
)
assert "recordingCacheRefreshQueue_.request(backend)" in get_handler, (
    "unknown Publish status must retain reconciliation hints"
)
assert "void DaemonRuntime::runMediaShrinkRecoveryWorker()" in worker
assert "mediaShrinkRecoveryChanged_.wait_for(" in worker
assert "mediaShrinkRecoveryChanged_.notify_all();" in lifecycle
assert lifecycle.count("stopMediaShrinkRecovery();") == 2
assert "if (waitForStop(2)) return;" in worker
assert "if (waitForStop(60)) break;" in worker
assert "std::this_thread::sleep_for" not in worker
assert "tryReconcileMediaShrinkStage(" in worker, (
    "private readback must remain Core-owned, in the background"
)
assert "HEVC_STAGE_RECOVERY=BLOCKED" in worker, (
    "failed readbacks need actionable bounded diagnostics"
)
assert "deviceLiveEventHub_->publishOperation(op.operationId)" in init, (
    "verified recovery must notify actor-owned SSE"
)
assert "watchOperation('stage')" in hero, (
    "Recordings detail must retain actor-owned operation SSE"
)
# VDR RESTfulAPI carries both paths: relative_file_name for folders and
# absolute file_name for native operations. Publish readback MUST use the latter
# or a genuine native .shrink recording can never complete its Operation.
mapper = Path("core/vdr/src/RestfulApiRecordingMapper.cpp").read_text()
reconciliation = Path(
    "core/daemon/src/DaemonRuntimeRecordingCache.cpp"
).read_text()
assert "recording.path = relativePath.empty() ? fileName : relativePath;" in mapper
assert "recording.backendNativeId = fileName;" in mapper
# An empty pending queue, another backend, or invalid operation evidence
# must not cause a redundant complete catalog read. The first eligible
# operation loads the committed native inventory once per refresh.
pending_start = reconciliation.index(
    '"media.shrink.publish", {State::outcomeUnknown}, 128'
)
pending_end = reconciliation.index("const fs::path publishedRelative =", pending_start)
pending_lookup = reconciliation[pending_start:pending_end]
assert "std::optional<std::vector<VdrRecording>> nativeRecordings;" in pending_lookup
assert pending_lookup.count("findAllForBackend(") == 1
assert pending_lookup.index("for (const auto& op : pending.operations)") < (
    pending_lookup.index("if (!source)")
) < pending_lookup.index("if (!nativeRecordings)") < (
    pending_lookup.index("findAllForBackend(")
)
assert "nativeRecordings.emplace(" in pending_lookup
assert "for (const auto& recording : *nativeRecordings)" in reconciliation
start = reconciliation.index("const fs::path publishedRelative =")
end = reconciliation.index("const auto published = vdrsuite::mediatools::", start)
lookup = reconciliation[start:end]
assert "if (matchedNative.empty())" in lookup, (
    "HEVC Publish must require an actual native inventory match"
)
assert "const fs::path native(recording.backendNativeId)" in lookup and \
       "fs::equivalent(native, publishedNative" in lookup, (
    "HEVC Publish must recognize the absolute native VDR directory or its mount alias"
)
assert "fs::path(recording.path) == publishedNative" not in lookup, (
    "relative_file_name cannot match the absolute published directory"
)
assert "unsigned matches = 0;" not in lookup
assert "fs::path(matchedNative) != publishedNative" in lookup, (
    "multiple provider aliases of one native directory must not strand HEVC"
)
assert "fs::path(source->relativeRecording.parent_path()" in lookup
assert 'string() + ".shrink")' in lookup
assert 'string() + "_HEVC")' in lookup, (
    "pre-rename HEVC publications must still reconcile"
)
assert "matchedRelative = candidateRelative;" in lookup, (
    "Core must inspect the actual matched legacy or current target"
)
assert "inspectShrink(source->videoRoot," in reconciliation and (
    "matchedRelative);" in reconciliation
), "Core must inspect the selected native recording, not just the current path"
# The read-only external process must release the cache refresh lease, then
# revalidate the existing native evidence before the durable transition.
probe_start = reconciliation.index("runOutsideLease(refreshLease,")
probe_end = reconciliation.index("const auto publicId =", probe_start)
probe = reconciliation[probe_start:probe_end]
assert "return probe.run({" in probe
assert "findByBackendNativeId(" in probe
assert "inspectShrink(source->videoRoot, matchedRelative)" in probe
assert "before.inode != after.inode" in probe
assert "before.nanoseconds != after.nanoseconds" in probe
# A crash after the durable operation transitions to succeeded but before
# the review advances must not strand "publishing" indefinitely.
assert '"media.shrink.publish", {State::succeeded}, 128' in reconciliation
assert "completePublication(" in reconciliation, (
    "Core must recover a stranded published review from succeeded evidence"
)
shrink = Path("addons/media-tools/src/MediaShrink.cpp").read_text()
assert "notifyVdrAfterShrinkPublish(checked.videoRoot);" in shrink
assert 'videoRoot / ".update"' in shrink, (
    "Native VDR recordings must be rescanned after a completed Publish"
)
# The HEVC core and the normal recording mutation path must use the same
# backend-owned root contract on every supported distribution.
roots = Path("core/daemon/src/DaemonRuntimeInitialization.cpp").read_text()
request_builder = Path(
    "core/recordings/include/RestfulApiRecordingActionRequestBuilder.h"
).read_text()
backend_config = Path(
    "core/recordings/include/RestfulApiRecordingActionBackendConfig.h"
).read_text()
recording_cache = Path("core/vdr/src/VdrRecordingCacheRepository.cpp").read_text()
recording_mapper = Path("core/vdr/src/RestfulApiRecordingMapper.cpp").read_text()
assert "recordingActionConfig.allowExecution =" in roots
assert "rootAvailable &&" not in roots, (
    "RESTfulAPI recording actions must remain available without optional VPATH"
)
assert "configuredRootAvailable" in roots and "nativeRoot.videoDirectory" in roots
assert "recordingVideoDirectory(config, payload)" in request_builder
assert "config.videoDirectory" in request_builder
assert 'findParameter(payload.parameters, "backendNativeId")' in request_builder
assert 'findParameter(payload.parameters, "recordingPath")' in request_builder
assert "native.compare(native.size() - relative.size()" in request_builder
for production in (
    roots, request_builder, backend_config, recording_cache,
    recording_mapper, reconciliation
):
    assert '"/srv/vdr/video"' not in production
    assert '"/srv/vdr/video/"' not in production
    assert '"Recordings_on_yavdr(nfs)"' not in production
assert 'selection.autoPublish' in worker
assert 'MediaShrinkPublishAdmission request;' in worker
# Maintenance moved to the existing Media Tools lifecycle owner. Verify
# both the actual tick wiring and the bounded progression call, not merely
# the presence of the function definition in its new translation unit.
assert 'runMediaToolsMaintenance(now, lastDurableBatchProgress, lastMediaImportPoll, reportPhase);' in lifecycle
maintenance_start = worker.index("void DaemonRuntime::runMediaToolsMaintenance(")
maintenance_end = worker.index("void DaemonRuntime::progressDurableMediaShrinkAutoPublish()", maintenance_start)
maintenance = worker[maintenance_start:maintenance_end]
assert 'if (now - lastDurableBatchProgress >= std::chrono::seconds(2))' in maintenance
assert 'progressDurableMediaShrinkAutoPublish();' in maintenance
assert 'reportPhase("hevc_auto_publish");' in maintenance
assert 'deviceLiveEventHub_->publishOperation(stage.operationId)' in worker
assert 'review.review.stageOperationId' in reconciliation
assert 'autoPublish: true' in hero
print("HEVC_ONE_CLICK_DURABLE_PUBLICATION=PASS")
print("HEVC_DISTRIBUTION_INDEPENDENT_ROOT=PASS")

print("HEVC_PUBLISH_NATIVE_READBACK=PASS")

# Staged review readback must preserve its full verifier while allowing
# the authorized HTTP transport to defer only the body, not the router.
plan = Path("core/daemon/include/DaemonMediaShrinkPlanRuntime.h").read_text()
review = plan[plan.index("ApiResponse reviewStatus("):]
assert review.index("reviews_->find(actor, backend, reviewId)") < review.index("auto body =")
assert review.index("auto body =") < review.index("verifyStagedCandidate(") < review.index("*deferredReview =")
assert 'deferredReview && review.state == "staged"' in review
listener = Path("core/http/src/SimpleHttpListener.cpp").read_text()
assert "response.deferredMediaShrinkReviewBody" in listener
assert "reviewWriters->enqueue(" in listener
assert "writeClientResponse(deferredMediaShrinkReview())" in listener
assert "reviewWriters->shutdown()" in listener
print("HEVC_NONBLOCKING_GET_BACKGROUND_SSE=PASS")
