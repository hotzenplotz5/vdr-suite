#include "RecordingCutApiRuntime.h"

#include "VdrRecordingNativeIdentity.h"

#include <cassert>
#include <string>
#include <utility>
#include <vector>

namespace
{
class FakeCutStateResolver final : public IVdrRecordingNativeCutStateResolver
{
public:
    VdrRecordingNativeCutState state;
    int calls = 0;

    VdrRecordingNativeCutState resolve(const std::string& recordingKey) override
    {
        ++calls;
        VdrRecordingNativeCutState result = state;
        result.recordingKey = recordingKey;
        return result;
    }
};

VdrRecording recording()
{
    VdrRecording value;
    value.id = "recording-1";
    value.backendId = "default";
    value.title = "Original";
    value.path = "Test/Original";
    value.backendNativeId = "/srv/vdr/video/Test/2026-09-06.12.00.00-0.rec";
    return value;
}

VdrRecording editedRecording()
{
    VdrRecording value;
    value.id = "recording-cut-1";
    value.backendId = "default";
    value.title = "Original (geschnitten)";
    value.path = "Test/Original (geschnitten)";
    value.backendNativeId =
        "/srv/vdr/video/Test/%Original/2026-09-06.12.00.00-0.rec";
    value.startTime = "1788696000";
    value.durationSeconds = 1800;
    value.recordingDurationKnown = true;
    value.sizeMb = 1400;
    return value;
}

VdrRecordingNativeCutState readyState()
{
    VdrRecordingNativeCutState state;
    state.availability = VdrRecordingNativeCutStateAvailability::Available;
    state.found = true;
    state.reason = "ready";
    state.ready = true;
    state.marksReadable = true;
    state.marksRevision = "0123456789abcdef0123456789abcdef";
    state.marksFilePresent = true;
    state.markCount = 4;
    state.sequenceCount = 2;
    state.editedRecordingKey =
        VdrRecordingNativeIdentity::keyForNativeId(
            editedRecording().backendNativeId);
    return state;
}

std::string body(const std::string& revision =
    "0123456789abcdef0123456789abcdef")
{
    return
        "{\"backendId\":\"default\","
        "\"recordingId\":\"recording-1\","
        "\"operationId\":\"cut-op-1\","
        "\"operationRevision\":\"1\","
        "\"expectedMarksRevision\":\"" + revision + "\"}";
}
}

int main()
{
    RecordingCutApiRuntime& runtime = RecordingCutApiRuntime::instance();
    runtime.reset();

    FakeCutStateResolver resolver;
    resolver.state = readyState();

    std::vector<RecordingCutStartRequest> dispatched;
    const bool configured = runtime.configure(
        [](const std::string& backendId) {
            return backendId == "default"
                ? std::vector<VdrRecording>{recording()}
                : std::vector<VdrRecording>{};
        },
        [&resolver](const std::string& backendId) {
            return backendId == "default"
                ? RecordingCutBackendAccess{
                    RecordingCutBackendAvailability::Available, &resolver}
                : RecordingCutBackendAccess{
                    RecordingCutBackendAvailability::BackendNotFound, nullptr};
        },
        [](const std::string& backendId) {
            RecordingCutBackendWriteAccess access;
            access.allowed = backendId == "default";
            access.statusCode = access.allowed ? 200 : 404;
            access.reasonCode = access.allowed
                ? "recording_cut_backend_write_allowed"
                : "backend_not_found";
            return access;
        },
        [&dispatched](const RecordingCutStartRequest& request) {
            dispatched.push_back(request);
            RecordingCutDispatchResult result;
            if (request.replayOnly)
            {
                result.reasonCode = "recording_cut_assignment_not_found";
                return result;
            }
            result.accepted = true;
            result.commandId = "cmd_cut_1";
            result.requestFingerprint = "fp1:cut";
            result.reasonCode = "recording_cut_assigned";
            return result;
        },
        [](const std::string& backendId, const std::string& recordingKey) {
            assert(backendId == "default");
            assert(VdrRecordingNativeIdentity::isValidKey(recordingKey));
            return std::string("accepted");
        },
        [](const std::string& backendId, const std::string& recordingKey, const std::string& operationId) {
            assert(backendId == "default");
            assert(VdrRecordingNativeIdentity::isValidKey(recordingKey));
            RecordingCutDispatchResult result;
            if (operationId != "known-cut") {
                result.reasonCode = "recording_cut_assignment_not_found";
                return result;
            }
            result.accepted = result.replayed = true;
            result.commandId = "cmd_cut_1";
            result.requestFingerprint = "fp1:cut";
            return result;
        });
    assert(configured);
    assert(runtime.configured());
    assert(runtime.mutationConfigured());

    ApiResponse response;
    const std::string publicRecId = "rec_0123456789abcdef0123456789abcdef";
    const std::string publicTarget =
        "/api/v1/recordings/" + publicRecId + "/cut?backendId=default";

    // GET must recognize the public path and preserve the native owner.
    assert(runtime.tryHandleGet(publicTarget, response));
    assert(response.statusCode == 503);
    assert(runtime.tryHandleGet(
        "/api/v1/recordings/not-a-rec-id/cut?backendId=default", response));
    assert(response.statusCode == 400);
    assert(runtime.tryHandleGet(
        "/api/v1/recordings/" + publicRecId + "/cut?backendId=other&backendId=default",
        response));
    assert(response.statusCode == 400);

    // A public POST with a Recording in the body different from the URL
    // must be rejected before native dispatch, even if otherwise valid.
    assert(runtime.tryHandlePost(publicTarget, body(), response));
    assert(response.statusCode == 400);
    assert(response.body.find("recording_cut_start_request_invalid") != std::string::npos);


    assert(runtime.tryHandleGet(
        "/api/vdr/recordings/cut?backend=default&recordingId=recording-1",
        response));
    assert(response.statusCode == 200);
    assert(response.body.find("\"ready\":true") != std::string::npos);
    assert(response.body.find("\"sequenceCount\":2") != std::string::npos);
    assert(response.body.find(
        "\"marksRevision\":\"0123456789abcdef0123456789abcdef\"") !=
        std::string::npos);
    assert(response.body.find("\"editedRecording\":") == std::string::npos);
    assert(response.body.find("\"operationState\":\"accepted\"") !=
        std::string::npos);
    assert(response.body.find("\"operationPending\":true") !=
        std::string::npos);
    assert(response.body.find("\"operationVerified\":false") !=
        std::string::npos);

    assert(runtime.tryHandleGet(
        "/api/vdr/recordings/cut?backend=default&recordingId=recording-1&operationId=known-cut",
        response));
    assert(response.statusCode == 202);
    assert(response.body.find("\"operationId\":\"known-cut\"") != std::string::npos);
    assert(dispatched.empty());
    assert(runtime.tryHandleGet(
        "/api/vdr/recordings/cut?backend=default&recordingId=recording-1&operationId=known-cut&operationId=other",
        response));
    assert(response.statusCode == 400 && dispatched.empty());

    resolver.state = readyState();
    resolver.state.ready = false;
    resolver.state.reason = "edited-destination-exists";
    resolver.state.editedDestinationExists = true;
    resolver.state.editedRecordingFound = true;
    runtime.reset();
    assert(runtime.configure(
        [](const std::string&) {
            return std::vector<VdrRecording>{recording(), editedRecording()};
        },
        [&resolver](const std::string&) {
            return RecordingCutBackendAccess{
                RecordingCutBackendAvailability::Available, &resolver};
        },
        [](const std::string&) {
            RecordingCutBackendWriteAccess access;
            access.allowed = true;
            access.statusCode = 200;
            return access;
        },
        [](const RecordingCutStartRequest&) {
            return RecordingCutDispatchResult{};
        },
        [](const std::string&, const std::string&) {
            return std::string("verified");
        }));
    response = {};
    assert(runtime.tryHandleGet(
        "/api/vdr/recordings/cut?backend=default&recordingId=recording-1",
        response));
    assert(response.statusCode == 200);
    assert(response.body.find("\"editedRecordingFound\":true") !=
        std::string::npos);
    assert(response.body.find("\"editedRecording\":{") != std::string::npos);
    assert(response.body.find("\"recordingId\":\"recording-cut-1\"") !=
        std::string::npos);
    assert(response.body.find(
        "\"title\":\"Original (geschnitten)\"") != std::string::npos);
    assert(response.body.find("\"durationSeconds\":1800") !=
        std::string::npos);
    assert(response.body.find("\"operationState\":\"verified\"") !=
        std::string::npos);
    assert(response.body.find("\"operationPending\":false") !=
        std::string::npos);
    assert(response.body.find("\"operationVerified\":true") !=
        std::string::npos);

    runtime.reset();
    resolver.state = readyState();
    assert(runtime.configure(
        [](const std::string& backendId) {
            return backendId == "default"
                ? std::vector<VdrRecording>{recording()}
                : std::vector<VdrRecording>{};
        },
        [&resolver](const std::string& backendId) {
            return backendId == "default"
                ? RecordingCutBackendAccess{
                    RecordingCutBackendAvailability::Available, &resolver}
                : RecordingCutBackendAccess{
                    RecordingCutBackendAvailability::BackendNotFound, nullptr};
        },
        [](const std::string& backendId) {
            RecordingCutBackendWriteAccess access;
            access.allowed = backendId == "default";
            access.statusCode = access.allowed ? 200 : 404;
            access.reasonCode = access.allowed
                ? "recording_cut_backend_write_allowed"
                : "backend_not_found";
            return access;
        },
        [&dispatched](const RecordingCutStartRequest& request) {
            dispatched.push_back(request);
            RecordingCutDispatchResult result;
            if (request.replayOnly)
            {
                result.reasonCode = "recording_cut_assignment_not_found";
                return result;
            }
            result.accepted = true;
            result.commandId = "cmd_cut_1";
            result.requestFingerprint = "fp1:cut";
            result.reasonCode = "recording_cut_assigned";
            return result;
        }));

    response = {};
    assert(runtime.tryHandlePost(
        "/api/vdr/recordings/cut", body(), response));
    assert(response.statusCode == 202);
    assert(dispatched.size() == 1U);
    assert(!dispatched.back().replayOnly);
    assert(dispatched.back().backendId == "default");
    assert(dispatched.back().expectedMarksRevision ==
        "0123456789abcdef0123456789abcdef");
    assert(VdrRecordingNativeIdentity::isValidKey(
        dispatched.back().recordingKey));
    assert(response.body.find("\"state\":\"queued\"") != std::string::npos);

    response = {};
    assert(runtime.tryHandlePost(
        "/api/vdr/recordings/cut",
        body("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"),
        response));
    assert(response.statusCode == 409);
    assert(dispatched.size() == 2U);
    assert(dispatched.back().replayOnly);
    assert(response.body.find(
        "recording_cut_marks_revision_conflict") != std::string::npos);

    resolver.state = readyState();
    resolver.state.ready = false;
    resolver.state.reason = "recording-handler-busy";
    resolver.state.handlerUsage = 4;
    response = {};
    assert(runtime.tryHandlePost(
        "/api/vdr/recordings/cut", body(), response));
    assert(response.statusCode == 409);
    assert(dispatched.size() == 3U);
    assert(dispatched.back().replayOnly);
    assert(response.body.find(
        "recording_cut_precondition_recording_handler_busy") !=
        std::string::npos);

    runtime.reset();
    dispatched.clear();
    resolver.state = readyState();
    assert(runtime.configure(
        [](const std::string&) {
            return std::vector<VdrRecording>{recording()};
        },
        [&resolver](const std::string&) {
            return RecordingCutBackendAccess{
                RecordingCutBackendAvailability::Available, &resolver};
        },
        [](const std::string&) {
            RecordingCutBackendWriteAccess access;
            access.allowed = false;
            access.statusCode = 403;
            access.reasonCode = "backend_read_only";
            return access;
        },
        [&dispatched](const RecordingCutStartRequest& request) {
            dispatched.push_back(request);
            RecordingCutDispatchResult result;
            result.accepted = true;
            result.commandId = "must-not-dispatch";
            result.requestFingerprint = "must-not-dispatch";
            return result;
        }));

    response = {};
    assert(runtime.tryHandlePost(
        "/api/vdr/recordings/cut", body(), response));
    assert(response.statusCode == 403);
    assert(dispatched.empty());
    assert(response.body.find("backend_read_only") != std::string::npos);

    runtime.reset();
    dispatched.clear();
    resolver.state = readyState();
    resolver.state.ready = false;
    resolver.state.reason = "edited-destination-exists";
    resolver.state.editedDestinationExists = true;
    resolver.state.editedRecordingFound = true;
    const std::string editedKey = resolver.state.editedRecordingKey;

    assert(runtime.configure(
        [](const std::string&) {
            return std::vector<VdrRecording>{recording()};
        },
        [&resolver](const std::string&) {
            return RecordingCutBackendAccess{
                RecordingCutBackendAvailability::Available, &resolver};
        },
        [](const std::string&) {
            RecordingCutBackendWriteAccess access;
            access.allowed = true;
            access.statusCode = 200;
            return access;
        },
        [editedKey, &dispatched](const RecordingCutStartRequest& request) {
            dispatched.push_back(request);
            RecordingCutDispatchResult result;
            assert(request.replayOnly);
            result.accepted = true;
            result.replayed = true;
            result.verified = true;
            result.commandId = "cmd_cut_1";
            result.requestFingerprint = "fp1:cut";
            result.editedRecordingKey = editedKey;
            result.reasonCode = "recording_cut_verified_replayed";
            return result;
        }));

    response = {};
    assert(runtime.tryHandlePost(
        "/api/vdr/recordings/cut", body(), response));
    assert(response.statusCode == 200);
    assert(dispatched.size() == 1U);
    assert(dispatched.front().replayOnly);
    assert(response.body.find("\"state\":\"verified\"") != std::string::npos);
    assert(response.body.find("\"replayed\":true") != std::string::npos);
    assert(response.body.find(editedKey) != std::string::npos);

    response = {};
    assert(runtime.tryHandlePost(
        "/api/vdr/recordings/cut",
        body("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"),
        response));
    assert(response.statusCode == 200);
    assert(dispatched.size() == 2U);
    assert(dispatched.back().replayOnly);

    response = {};
    assert(runtime.tryHandlePost(
        "/api/vdr/recordings/cut",
        "{\"backendId\":\"default\",\"recordingId\":\"recording-1\","
        "\"operationId\":\"bad op\",\"operationRevision\":\"1\","
        "\"expectedMarksRevision\":\"0123456789abcdef0123456789abcdef\"}",
        response));
    assert(response.statusCode == 400);

    runtime.reset();
    // F6: use the same canonical public rec_ resolver as Recording actions,
    // retaining public identity on both read and accepted native write.
    FakeCutStateResolver publicCut;
    publicCut.state = readyState();
    int publicCutDispatches = 0;
    assert(runtime.configure(
        [](const std::string&) {
            return std::vector<VdrRecording>{recording(), editedRecording()};
        },
        [&publicCut](const std::string&) {
            return RecordingCutBackendAccess{
                RecordingCutBackendAvailability::Available, &publicCut};
        },
        [](const std::string&) {
            RecordingCutBackendWriteAccess access;
            access.allowed = true;
            access.statusCode = 200;
            return access;
        },
        [&publicCutDispatches](const RecordingCutStartRequest& start) {
            ++publicCutDispatches;
            assert(start.recordingKey ==
                VdrRecordingNativeIdentity::keyForNativeId(
                    recording().backendNativeId));
            RecordingCutDispatchResult result;
            result.accepted = true;
            result.commandId = "cmd-public-cut";
            result.requestFingerprint = "fp-public-cut";
            if (start.replayOnly)
            {
                result.replayed = true;
                result.verified = true;
                result.editedRecordingKey =
                    VdrRecordingNativeIdentity::keyForNativeId(
                        editedRecording().backendNativeId);
            }
            return result;
        }, {},
        [](const std::string& backend, const std::string& key, const std::string& operationId) {
            assert(backend == "default");
            assert(key == VdrRecordingNativeIdentity::keyForNativeId(recording().backendNativeId));
            assert(operationId == "known-public-cut" || operationId == "verified-public-cut");
            RecordingCutDispatchResult result;
            result.accepted = result.replayed = true;
            result.commandId = "cmd-public-read";
            result.requestFingerprint = "fp-public-read";
            if (operationId == "verified-public-cut") {
                result.verified = true;
                result.editedRecordingKey = VdrRecordingNativeIdentity::keyForNativeId(
                    editedRecording().backendNativeId);
            }
            return result;
        }));
    runtime.setPublicRecordingResolver(
        [](const std::string& backend,
           const std::string& publicId, VdrRecording& out) {
            if (backend != "default" || publicId != "rec_0123456789abcdef0123456789abcdef")
                return false;
            out = recording();
            return true;
        });
    runtime.setPublicEditedRecordingIdResolver(
        [](const std::string& backend,
           const std::string& nativeId) {
            return backend == "default" &&
                nativeId == editedRecording().backendNativeId
                ? std::string("rec_fedcba9876543210fedcba9876543210")
                : std::string();
        });
    response = {};
    assert(runtime.tryHandleGet(publicTarget, response));
    assert(response.statusCode == 200);
    assert(response.body.find("\"recordingId\":\"rec_0123456789abcdef0123456789abcdef\"") !=
        std::string::npos);
    std::string publicCutBody = body();
    const std::string nativeIdToken = "\"recordingId\":\"recording-1\"";
    const std::size_t nativeIdAt = publicCutBody.find(nativeIdToken);
    assert(nativeIdAt != std::string::npos);
    publicCutBody.replace(nativeIdAt, nativeIdToken.size(),
        "\"recordingId\":\"rec_0123456789abcdef0123456789abcdef\"");
    response = {};
    assert(runtime.tryHandlePost(publicTarget, publicCutBody, response));
    assert(response.statusCode == 202);
    assert(publicCutDispatches == 1);
    assert(response.body.find("\"recordingId\":\"rec_0123456789abcdef0123456789abcdef\"") !=
        std::string::npos);

    // After native readback, public Cut results use the same persistent
    // rec_ mapping as the Recording collection, with no legacy path leak.
    publicCut.state.ready = false;
    publicCut.state.reason = "edited-destination-exists";
    publicCut.state.editedDestinationExists = true;
    publicCut.state.editedRecordingFound = true;
    response = {};
    assert(runtime.tryHandleGet(publicTarget, response));
    assert(response.statusCode == 200);
    assert(response.body.find(
        "\"editedRecording\":{\"id\":\"rec_fedcba9876543210fedcba9876543210\"") !=
        std::string::npos);
    assert(response.body.find("\"recordingId\":\"recording-cut-1\"") ==
        std::string::npos);
    assert(response.body.find("\"editedRecordingKey\"") ==
        std::string::npos);
    assert(response.body.find("\"backendNativeId\"") ==
        std::string::npos);
    assert(response.body.find("/srv/vdr/") == std::string::npos);
    response = {};
    assert(runtime.tryHandlePost(publicTarget, publicCutBody, response));
    assert(response.statusCode == 200);
    assert(publicCutDispatches == 2);
    assert(response.body.find(
        "\"editedRecordingId\":\"rec_fedcba9876543210fedcba9876543210\"") !=
        std::string::npos);
    assert(response.body.find("\"editedRecordingKey\"") ==
        std::string::npos);

    assert(runtime.tryHandleGet(publicTarget + "&operationId=known-public-cut", response));
    assert(response.statusCode == 202);
    assert(response.body.find("\"operationId\":\"known-public-cut\"") != std::string::npos);
    assert(response.body.find("\"recordingId\":\"" + publicRecId + "\"") != std::string::npos);
    assert(runtime.tryHandleGet(publicTarget + "&operationId=verified-public-cut", response));
    assert(response.statusCode == 200);
    assert(response.body.find(
        "\"editedRecordingId\":\"rec_fedcba9876543210fedcba9876543210\"") !=
        std::string::npos);
    assert(response.body.find("\"editedRecordingKey\"") == std::string::npos);
    assert(response.body.find("\"backendNativeId\"") == std::string::npos);
    assert(runtime.tryHandleGet(publicTarget + "&operationId=known-public-cut&operationId=other", response));
    assert(response.statusCode == 400);
    assert(publicCutDispatches == 2);

    runtime.reset();
    return 0;
}
