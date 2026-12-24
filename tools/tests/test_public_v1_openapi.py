#!/usr/bin/env python3
"""Regression tests: a damaged audited spec/source MUST fail the checker."""

import copy
import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import check_public_v1_openapi as guard


class OpenApiDriftTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.document = json.loads((ROOT / "api/openapi.json").read_text(encoding="utf-8"))
        cls.source = (ROOT / "api/rest/src/PublicApiRuntime.cpp").read_text(encoding="utf-8")
        cls.device_source = (ROOT / "core/daemon/src/RecordingMediaHttpRuntime.cpp").read_text(encoding="utf-8")
        cls.security_source = (ROOT / "core/security/include/SecurityHttpGate.h").read_text(encoding="utf-8")
        cls.recording_router = (ROOT / "api/rest/src/ApiRouter.cpp").read_text(encoding="utf-8")

    def errors_for(self, document=None, source=None, device_source=None,
                   security_source=None, recording_router=None):
        return guard.validate(
            self.document if document is None else document,
            self.source if source is None else source,
            self.device_source if device_source is None else device_source,
            self.security_source if security_source is None else security_source,
            self.recording_router if recording_router is None else recording_router,
        )

    def assert_rejected(self, document=None, source=None, reason="", device_source=None, security_source=None):
        errors = self.errors_for(document, source, device_source, security_source)
        self.assertTrue(any(reason in e for e in errors), errors)

    def test_current_audited_contract_and_handlers(self):
        self.assertEqual([], self.errors_for())

    def test_public_candidate_artwork_scope(self):
        changed = copy.deepcopy(self.document)
        del changed["paths"][guard.METADATA_CANDIDATE_ARTWORK_PATH]
        self.assert_rejected(changed, reason="audited path inventory changed")
        self.assert_rejected(
            security_source=self.security_source.replace(
                'artworkRequest.permission = "recordings.view"', 'artworkRequest.permission = "epg.view"'),
            reason="public candidate artwork owner/scope missing")
        router = (ROOT / "api/rest/include/ApiRouter.h").read_text(encoding="utf-8")
        errors = guard.validate(
            self.document, self.source, self.device_source, self.security_source,
            self.recording_router, native_router_source=router.replace(
                "authorizedBackendRefs.front() == backendId", "authorizedBackendRefs.front() != backendId"))
        self.assertTrue(any("public candidate artwork owner/scope missing" in e for e in errors), errors)

    def test_media_import_contract_and_idempotency(self):
        path = "/api/v1/backends/{backendId}/media-imports"
        changed = copy.deepcopy(self.document)
        changed["paths"][path]["post"]["parameters"] = [
            p for p in changed["paths"][path]["post"]["parameters"]
            if p["name"] != "Idempotency-Key"
        ]
        self.assert_rejected(changed, reason="Idempotency-Key requirement drifted")
        changed = copy.deepcopy(self.document)
        del changed["paths"]["/api/v1/backends/{backendId}/media-import-sources/{sourceId}/preview"]
        self.assert_rejected(changed, reason="audited path inventory changed")

    def test_media_processing_contract_and_security(self):
        changed = copy.deepcopy(self.document)
        del changed["paths"]["/api/v1/backends/{backendId}/media-checks/{checkId}"]
        self.assert_rejected(changed, reason="audited path inventory changed")
        changed_security = self.security_source.replace("isPublicMediaShrinkStageCreate", "obsoleteStageCreate")
        self.assert_rejected(security_source=changed_security,
                             reason="Media Tools route/owner/security anchor missing")

    def test_media_transport_does_not_use_control_plane_authentication(self):
        changed = copy.deepcopy(self.document)
        path = "/api/v1/media/sessions/{sessionId}/hls/{artifact}"
        changed["paths"][path]["get"]["security"] = [{"deviceCredential": []}]
        self.assert_rejected(changed, reason="session-bound media authentication drifted")

    def test_addon_admin_existing_browser_csrf_boundary(self):
        changed = copy.deepcopy(self.document)
        path = "/api/v1/addons/rectools/activation"
        changed["paths"][path]["post"]["security"] = [{"browserSession": []}]
        self.assert_rejected(changed, reason="existing administrator Browser authentication drifted")

    def test_image_gallery_existing_contracts(self):
        changed = copy.deepcopy(self.document)
        del changed["paths"]["/api/v1/addons/image/preview"]
        self.assert_rejected(changed, reason="audited path inventory changed")
        changed = copy.deepcopy(self.document)
        changed["paths"]["/api/v1/addons/image/sources"]["post"]["security"] = [{"browserSession": []}]
        self.assert_rejected(changed, reason="existing administrator Browser authentication drifted")
        changed = copy.deepcopy(self.document)
        changed["paths"]["/api/v1/addons/image/photo"]["get"]["security"] = []
        self.assert_rejected(changed, reason="Image Gallery actor authentication drifted")

    def test_missing_path(self):
        changed = copy.deepcopy(self.document)
        del changed["paths"]["/api/v1/backends"]
        self.assert_rejected(changed, reason="audited path inventory changed")

    def test_manual_metadata_public_route_inventory(self):
        changed = copy.deepcopy(self.document)
        del changed["paths"]["/api/v1/backends/{backendId}/recordings/metadata/assign"]
        self.assert_rejected(changed, reason="audited path inventory changed")

    def test_public_preview_cache_refresh_contract_and_existing_grant(self):
        path = guard.SEARCH_TIMER_PREVIEW_CACHE_REFRESH_PATH
        changed = copy.deepcopy(self.document)
        del changed["paths"][path]
        self.assert_rejected(changed, reason="audited path inventory changed")
        changed_security = self.security_source.replace(
            "isPublicSearchTimerPreviewCacheRefresh", "obsoleteRefresh")
        self.assert_rejected(security_source=changed_security,
                             reason="preview cache refresh owner or existing grant missing")

    def test_public_series_hierarchy_contract_and_existing_grant(self):
        changed = copy.deepcopy(self.document)
        del changed["paths"][guard.SERIES_HIERARCHY_PATH]
        self.assert_rejected(changed, reason="audited path inventory changed")
        changed_security = self.security_source.replace(
            'requestToAuthorize.action = "metadata.recording.hierarchy"',
            'requestToAuthorize.action = "obsolete.hierarchy"')
        self.assert_rejected(security_source=changed_security,
                             reason="existing series hierarchy authorization missing")
        changed = copy.deepcopy(self.document)
        changed["paths"][guard.SERIES_HIERARCHY_PATH]["post"]["security"] = [
            {"browserSession": []}]
        self.assert_rejected(changed, reason="series hierarchy actor/CSRF contract drifted")

    def test_public_trailer_contract_and_read_scope(self):
        changed = copy.deepcopy(self.document)
        del changed["paths"]["/api/v1/backends/{backendId}/recordings/metadata/trailer"]
        self.assert_rejected(changed, reason="audited path inventory changed")
        changed_security = self.security_source.replace(
            ' || manualMetadataOperation == "trailer"', "", 1)
        self.assert_rejected(security_source=changed_security,
                             reason="public metadata read scope or routing missing")

    def test_missing_native_timer_aux_contract(self):
        changed = copy.deepcopy(self.document)
        del changed["paths"]["/api/v1/native-timers/{timerId}/aux"]
        self.assert_rejected(changed, reason="audited path inventory changed")

    def test_missing_native_timer_aux_dispatch(self):
        # Only the public GET dispatcher proves routing to the dedicated
        # read owner; removing that route must invalidate the audit.
        marker = "publicNativeTimerAuxPath(path, nativeTimerId))"
        start = self.source.index("bool PublicApiRuntime::tryHandleGet(")
        end = self.source.index("bool PublicApiRuntime::tryHandlePost(", start)
        dispatch = self.source[start:end]
        self.assertIn(marker, dispatch)
        changed_source = (self.source[:start] +
            dispatch.replace(marker,
                "obsoleteNativeTimerAuxPath(path, nativeTimerId))", 1) +
            self.source[end:])
        self.assert_rejected(source=changed_source,
            reason="source route handler anchor disappeared")

    def test_missing_post(self):
        changed = copy.deepcopy(self.document)
        del changed["paths"]["/api/v1/devices/{deviceId}/grants"]["post"]
        self.assert_rejected(changed, reason="documented methods changed")

    def test_wrong_handler(self):
        source = self.source.replace(
            "if (publicDeviceCredentialRotationPath(",
            "if (obsoleteDeviceCredentialRotationPath(",
            1,
        )
        self.assert_rejected(source=source, reason="source route handler anchor disappeared")

    def test_missing_post_domain_delegate_rejected(self):
        source = self.source.replace(
            "if (tryHandleDevicePairingPost(",
            "if (obsoleteDevicePairingPost(",
            1,
        )
        self.assert_rejected(
            source=source, reason="cannot isolate actual GET and POST"
        )

    def test_reordered_post_domain_delegates_rejected(self):
        start = self.source.index("bool PublicApiRuntime::tryHandlePost(")
        end = self.source.index("bool PublicApiRuntime::tryHandleDelete(", start)
        dispatch = self.source[start:end]
        first = "if (tryHandleDevicePairingPost("
        second = "if (tryHandleNativeTimerMutationPost("
        self.assertIn(first, dispatch)
        self.assertIn(second, dispatch)
        altered = dispatch.replace(first, "if (TEMP_SWAP(", 1)
        altered = altered.replace(second, first, 1)
        altered = altered.replace("if (TEMP_SWAP(", second, 1)
        self.assert_rejected(
            source=self.source[:start] + altered + self.source[end:],
            reason="cannot isolate actual GET and POST",
        )

    def test_recording_action_route_is_audited(self):
        changed = copy.deepcopy(self.document)
        del changed["paths"]["/api/v1/recordings/actions/execute"]
        self.assert_rejected(changed, reason="audited path inventory changed")

    def test_recording_action_router_anchor_is_audited(self):
        modified = self.recording_router.replace(
            'if (path == "/api/v1/recordings/actions/execute")',
            'if (path == "/api/v1/obsolete/actions/execute")',
            1,
        )
        errors = self.errors_for(recording_router=modified)
        self.assertTrue(any(
            "Recording ApiRouter route handler anchor disappeared" in error
            for error in errors
        ), errors)

    def test_recording_action_wrong_permission_scope(self):
        changed = copy.deepcopy(self.document)
        changed["paths"]["/api/v1/recordings/actions/validate"]["post"][
            "x-vdr-suite-authentication"]["actorRequired"] = False
        self.assert_rejected(changed, reason="actorRequired does not match")

    def test_missing_recording_browse_route(self):
        changed = copy.deepcopy(self.document)
        del changed["paths"]["/api/v1/recordings"]
        self.assert_rejected(changed, reason="audited path inventory changed")

    def test_missing_epg_handler(self):
        # ADR-0068 keeps audited route markers in tryHandleGet while the
        # actual EPG body lives in the private tryHandleEpgReadGet helper.
        # Mutate the dispatcher, not the identical marker in that helper.
        start = self.source.index("bool PublicApiRuntime::tryHandleGet(")
        end = self.source.index("bool PublicApiRuntime::tryHandlePost(", start)
        dispatch = self.source[start:end]
        marker = "if (path == PublicEpgNowNextPath)"
        self.assertIn(marker, dispatch)
        changed_source = (
            self.source[:start] +
            dispatch.replace(marker, "if (path == ObsoleteEpgNowNextPath)", 1) +
            self.source[end:]
        )
        self.assert_rejected(source=changed_source, reason="source route handler anchor disappeared")

    def test_dangling_schema(self):
        changed = copy.deepcopy(self.document)
        changed["paths"]["/api/v1/accounts"]["get"]["responses"]["200"]["content"]["application/json"]["schema"] = {
            "$ref": "#/components/schemas/DeletedAccountCollection",
        }
        self.assert_rejected(changed, reason="missing referenced schema")

    def test_wrong_path_parameter(self):
        changed = copy.deepcopy(self.document)
        changed["paths"]["/api/v1/accounts/{accountId}"]["get"]["parameters"][0]["name"] = "actorId"
        self.assert_rejected(changed, reason="path variable mismatch")

    def test_missing_if_match(self):
        changed = copy.deepcopy(self.document)
        parameters = changed["paths"]["/api/v1/devices/{deviceId}/credentials/{credentialId}/rotate"]["post"]["parameters"]
        for param in parameters:
            if param.get("name") == "If-Match":
                param["required"] = False
        self.assert_rejected(changed, reason="strong If-Match requirement drifted")

    def test_missing_idempotency(self):
        changed = copy.deepcopy(self.document)
        del changed["paths"]["/api/v1/accounts"]["post"]["parameters"][0]["required"]
        self.assert_rejected(changed, reason="Idempotency-Key requirement drifted")

    def test_security_scope_weakened(self):
        changed = copy.deepcopy(self.document)
        changed["paths"]["/api/v1/accounts/{accountId}/grants"]["post"]["x-vdr-suite-authentication"]["actorRequired"] = False
        self.assert_rejected(changed, reason="actorRequired does not match")

    def test_missing_device_tracks_route(self):
        changed = copy.deepcopy(self.document)
        del changed["paths"]["/api/v1/recording-playback-sessions/{sessionId}/tracks"]
        self.assert_rejected(changed, reason="audited path inventory changed")

    def test_missing_device_stop_body(self):
        changed = copy.deepcopy(self.document)
        del changed["paths"]["/api/v1/recording-playback-sessions/{sessionId}/stop"]["post"]["requestBody"]
        self.assert_rejected(changed, reason="required POST body missing")

    def test_device_source_handler_removed(self):
        removed = self.device_source.replace(
            'const std::string tracksSuffix = "/tracks";',
            'const std::string obsoleteTracksSuffix = "/tracks";',
            1,
        )
        self.assert_rejected(device_source=removed, reason="Device source route handler anchor disappeared")

    def test_device_composition_missing(self):
        removed = self.device_source.replace(
            "apiRouter.setDeviceRecordingPlaybackHandler(",
            "apiRouter.setObsoleteDeviceRecordingPlaybackHandler(",
            1,
        )
        self.assert_rejected(device_source=removed, reason="Device Recording playback composition handler disappeared")

    def test_device_security_gate_removed(self):
        removed = self.security_source.replace(
            "isPublicDeviceRecordingSubtitleSelection",
            "isObsoleteDeviceRecordingSubtitleSelection",
        )
        self.assert_rejected(security_source=removed, reason="Device SecurityHttpGate admission marker disappeared")

    def test_device_grant_documentation_weakened(self):
        changed = copy.deepcopy(self.document)
        changed["paths"]["/api/v1/recording-playback-sessions"]["post"]["x-vdr-suite-authentication"]["authorization"] = "Browser allowed"
        self.assert_rejected(changed, reason="Device playback ownership/play grant boundary missing")

    def test_device_subtitle_no_request_body(self):
        changed = copy.deepcopy(self.document)
        del changed["paths"]["/api/v1/recording-playback-sessions/{sessionId}/subtitles"]["post"]["requestBody"]
        self.assert_rejected(changed, reason="required POST body missing")

    def test_trickplay_missing_route_is_rejected(self):
        changed = copy.deepcopy(self.document)
        del changed["paths"]["/api/v1/recording-playback-sessions/{sessionId}/trickplay"]
        self.assert_rejected(changed, reason="audited path inventory changed")

    def test_trickplay_missing_device_gate_is_rejected(self):
        altered = self.security_source.replace("isPublicDeviceRecordingSessionRead",
                                               "unmappedDeviceRead")
        self.assert_rejected(security_source=altered,
                             reason="Device SecurityHttpGate admission marker")

    def test_partial_coverage_cannot_claim_complete(self):
        changed = copy.deepcopy(self.document)
        changed["x-vdr-suite-coverage"] = "complete"
        self.assert_rejected(changed, reason="partial coverage")


if __name__ == "__main__":
    unittest.main()
