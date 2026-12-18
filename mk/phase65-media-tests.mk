.PHONY: test-phase65-media-capability-negotiation test-phase65-media-transcode-policy test-phase65-local-recording-source test-phase65-segmented-recording-byte-source test-phase65-recording-direct-source test-phase65-ffmpeg-hls-command-builder test-phase65-ffprobe-recording-source test-phase65-media-session-workspace test-phase65-media-process-runner test-phase65-media-session-persistence test-phase65-media-hls-artifact-reader test-phase65-media-gateway-http test-phase65-api-response-headers test-phase65-recording-playback-authorization test-phase65-media-access-credential-http test-phase65-recording-media-session-request-parser test-phase65-recording-media-session-runtime test-phase65-live-provider-authority test-phase65-live-media-adaptation test-phase65-live-media-session-issuance test-phase65-live-media-session-runtime

CXXFLAGS += -Icore/media/include

test-phase65-media-capability-negotiation:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include \
		core/media/src/MediaCapabilityEvidence.cpp \
		core/media/src/MediaPlannedOutput.cpp \
		core/media/src/MediaPresentationSelector.cpp \
		core/media/tests/test_media_presentation_selector.cpp \
		-o $(BUILD_DIR)/test_phase65_media_capability_negotiation
	$(BUILD_DIR)/test_phase65_media_capability_negotiation
	$(BUILD_CXX) $(CXXFLAGS) -pthread -Icore/media/include \
		core/media/src/MediaProcessRunner.cpp \
		core/media/src/MediaPresentationSelector.cpp \
		core/media/src/MediaPlannedOutput.cpp \
		core/media/src/MediaEmittedFmp4Probe.cpp \
		core/media/tests/test_media_emitted_fmp4_probe.cpp \
		-o $(BUILD_DIR)/test_phase65_media_emitted_fmp4_probe
	$(BUILD_DIR)/test_phase65_media_emitted_fmp4_probe
	@set -eu; d="$$(mktemp -d)"; trap 'rm -rf "$$d"' EXIT; \
		(cd "$$d" && /usr/bin/ffmpeg -nostdin -hide_banner -loglevel error \
		-f lavfi -i testsrc2=size=320x180:rate=25 \
		-f lavfi -i sine=frequency=440:sample_rate=48000 \
		-t 1 -c:v libx264 -preset ultrafast -pix_fmt yuv420p \
		-c:a aac -ac 2 -f hls -hls_segment_type fmp4 \
		-hls_fmp4_init_filename init.mp4 \
		-hls_segment_filename "segment-%06d.m4s" \
		-hls_time 1 master.m3u8); \
		$(BUILD_DIR)/test_phase65_media_emitted_fmp4_probe "$$d"
# Pure, device-independent evidence filter; no running MediaSession or API.
.PHONY: test-phase65-media-capability-evidence
test-phase65-media-capability-evidence:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include \
		core/media/src/MediaCapabilityEvidence.cpp \
		core/media/tests/test_media_capability_evidence.cpp \
		-o $(BUILD_DIR)/test_phase65_media_capability_evidence
	$(BUILD_DIR)/test_phase65_media_capability_evidence

test-phase65-media-transcode-policy:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include \
		core/media/src/MediaTranscodePolicy.cpp \
		core/media/tests/test_media_transcode_policy.cpp \
		-o $(BUILD_DIR)/test_phase65_media_transcode_policy
	$(BUILD_DIR)/test_phase65_media_transcode_policy

test-phase65-local-recording-source:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include \
		core/media/src/RecordingSourceFingerprint.cpp \
		core/media/src/LocalVdrRecordingSourceResolver.cpp \
		core/media/tests/test_local_vdr_recording_source_resolver.cpp \
		-o $(BUILD_DIR)/test_phase65_local_recording_source
	$(BUILD_DIR)/test_phase65_local_recording_source

test-phase65-segmented-recording-byte-source:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include \
		core/media/src/SegmentedRecordingByteSource.cpp \
		core/media/tests/test_segmented_recording_byte_source.cpp \
		-o $(BUILD_DIR)/test_phase65_segmented_recording_byte_source
	$(BUILD_DIR)/test_phase65_segmented_recording_byte_source

test-phase65-recording-direct-source:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include \
		core/media/src/RecordingSourceFingerprint.cpp \
		core/media/src/SegmentedRecordingByteSource.cpp \
		core/media/src/RecordingDirectSourceRegistry.cpp \
		core/media/tests/test_recording_direct_source_registry.cpp \
		-o $(BUILD_DIR)/test_phase65_recording_direct_source
	$(BUILD_DIR)/test_phase65_recording_direct_source

test-phase65-ffmpeg-hls-command-builder:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include \
		core/media/src/FfmpegHlsCommandBuilder.cpp \
		core/media/tests/test_ffmpeg_hls_command_builder.cpp \
		-o $(BUILD_DIR)/test_phase65_ffmpeg_hls_command_builder
	$(BUILD_DIR)/test_phase65_ffmpeg_hls_command_builder

.PHONY: test-phase65-recording-trickplay-preview-plan
test-phase65-recording-trickplay-preview-plan:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include \
		core/media/src/RecordingTrickplayPreviewPlan.cpp \
		core/media/tests/test_recording_trickplay_preview_plan.cpp \
		-o $(BUILD_DIR)/test_phase65_recording_trickplay_preview_plan
	$(BUILD_DIR)/test_phase65_recording_trickplay_preview_plan

.PHONY: test-phase65-recording-trickplay-preview-renderer
test-phase65-recording-trickplay-preview-renderer:
	$(BUILD_CXX) $(CXXFLAGS) -pthread -Icore/media/include \
		core/media/src/RecordingTrickplayPreviewPlan.cpp \
		core/media/src/RecordingTrickplayPreviewRenderer.cpp \
		core/media/src/MediaProcessRunner.cpp \
		core/media/src/MediaSessionWorkspace.cpp \
		core/media/tests/test_recording_trickplay_preview_renderer.cpp \
		-o $(BUILD_DIR)/test_phase65_recording_trickplay_preview_renderer
	$(BUILD_DIR)/test_phase65_recording_trickplay_preview_renderer

.PHONY: test-phase65-recording-trickplay-device-request
test-phase65-recording-trickplay-device-request:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include \
		core/media/src/RecordingTrickplayDeviceRequest.cpp \
		core/media/tests/test_recording_trickplay_device_request.cpp \
		-o $(BUILD_DIR)/test_phase65_recording_trickplay_device_request
	$(BUILD_DIR)/test_phase65_recording_trickplay_device_request

test-phase65-ffprobe-recording-source:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include \
		core/media/src/FfprobeRecordingSource.cpp \
		core/media/tests/test_ffprobe_recording_source.cpp \
		-o $(BUILD_DIR)/test_phase65_ffprobe_recording_source
	$(BUILD_DIR)/test_phase65_ffprobe_recording_source

test-phase65-media-session-workspace:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include \
		core/media/src/MediaSessionWorkspace.cpp \
		core/media/tests/test_media_session_workspace.cpp \
		-o $(BUILD_DIR)/test_phase65_media_session_workspace
	$(BUILD_DIR)/test_phase65_media_session_workspace

test-phase65-media-process-runner:
	$(BUILD_CXX) $(CXXFLAGS) -pthread -Icore/media/include \
		core/media/src/MediaProcessRunner.cpp \
		core/media/tests/test_media_process_runner.cpp \
		-o $(BUILD_DIR)/test_phase65_media_process_runner
	$(BUILD_DIR)/test_phase65_media_process_runner

test-phase65-media-session-persistence:
	$(BUILD_CXX) $(CXXFLAGS) -pthread -Icore/media/include -Icore/sqlite/include \
		core/sqlite/src/Database.cpp \
		core/media/src/MediaSessionRepository.cpp \
		core/media/src/MediaRouteLeaseRepository.cpp \
		core/media/src/MediaSessionIssuanceService.cpp \
		core/media/src/MediaAccessGrantAuthenticator.cpp \
		core/media/tests/test_media_session_persistence.cpp \
		-lsqlite3 -lcrypt \
		-o $(BUILD_DIR)/test_phase65_media_session_persistence
	$(BUILD_DIR)/test_phase65_media_session_persistence

test-phase65-media-hls-artifact-reader:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include \
		core/media/src/MediaHlsArtifactReader.cpp \
		core/media/tests/test_media_hls_artifact_reader.cpp \
		-o $(BUILD_DIR)/test_phase65_media_hls_artifact_reader
	$(BUILD_DIR)/test_phase65_media_hls_artifact_reader

test-phase65-media-gateway-http:
	$(BUILD_CXX) $(CXXFLAGS) -pthread \
		-Icore/http/include -Icore/media/include -Icore/sqlite/include \
		core/sqlite/src/Database.cpp \
		core/media/src/MediaSessionRepository.cpp \
		core/media/src/MediaRouteLeaseRepository.cpp \
		core/media/src/MediaSessionIssuanceService.cpp \
		core/media/src/MediaAccessGrantAuthenticator.cpp \
		core/media/src/MediaHlsArtifactReader.cpp \
		core/media/src/RecordingSourceFingerprint.cpp \
		core/media/src/SegmentedRecordingByteSource.cpp \
		core/media/src/RecordingDirectSourceRegistry.cpp \
		core/http/src/MediaGatewayHttpServer.cpp \
		core/http/tests/test_media_gateway_http_server.cpp \
		-lsqlite3 -lcrypt \
		-o $(BUILD_DIR)/test_phase65_media_gateway_http
	$(BUILD_DIR)/test_phase65_media_gateway_http

test-phase65-api-response-headers:
	python3 tools/check_phase65_api_response_headers.py

test-phase65-recording-playback-authorization:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/security/include \
		core/security/tests/test_recording_playback_authorization.cpp \
		-o $(BUILD_DIR)/test_phase65_recording_playback_authorization
	$(BUILD_DIR)/test_phase65_recording_playback_authorization

.PHONY: test-public-recording-device-media-session-response
test-public-recording-device-media-session-response:
	$(BUILD_CXX) $(CXXFLAGS) -Iapi/rest/include -Icore/http/include \
		api/rest/src/PublicRecordingDeviceMediaSessionResponse.cpp \
		api/rest/tests/test_public_recording_device_media_session_response.cpp \
		-o $(BUILD_DIR)/test_public_recording_device_media_session_response
	$(BUILD_DIR)/test_public_recording_device_media_session_response

test-phase65-media-access-credential-http:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/http/include \
		core/http/tests/test_media_access_credential_http.cpp \
		-o $(BUILD_DIR)/test_phase65_media_access_credential_http
	$(BUILD_DIR)/test_phase65_media_access_credential_http

test-phase65-recording-media-session-request-parser:
	$(BUILD_CXX) $(CXXFLAGS) -Iapi/rest/include -Icore/media/include \
		api/rest/src/RecordingMediaSessionRequestParser.cpp \
		api/rest/tests/test_recording_media_session_request_parser.cpp \
		-o $(BUILD_DIR)/test_phase65_recording_media_session_request_parser
	$(BUILD_DIR)/test_phase65_recording_media_session_request_parser

test-phase65-recording-media-session-runtime:
	$(BUILD_CXX) $(CXXFLAGS) -pthread -Icore/media/include -Icore/sqlite/include \
		core/sqlite/src/Database.cpp \
		core/media/src/MediaTranscodePolicy.cpp \
		core/media/src/FfmpegHlsCommandBuilder.cpp \
		core/media/src/MediaProcessRunner.cpp \
		core/media/src/MediaSessionWorkspace.cpp \
		core/media/src/MediaSessionRepository.cpp \
		core/media/src/MediaSessionIssuanceService.cpp \
		core/media/src/RecordingSourceFingerprint.cpp \
		core/media/src/SegmentedRecordingByteSource.cpp \
		core/media/src/RecordingDirectSourceRegistry.cpp \
		core/media/src/RecordingMediaSessionRuntime.cpp \
		core/media/tests/test_recording_media_session_runtime.cpp \
		-lsqlite3 -lcrypt \
		-o $(BUILD_DIR)/test_phase65_recording_media_session_runtime
	$(BUILD_DIR)/test_phase65_recording_media_session_runtime

test-phase65-live-provider-authority:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/agent/include \
		core/agent/src/BackendAgentLocalProvider.cpp \
		core/agent/src/BackendAgentLiveProviderAuthority.cpp \
		core/agent/tests/test_backend_agent_live_provider_authority.cpp \
		-o $(BUILD_DIR)/test_phase65_live_provider_authority
	$(BUILD_DIR)/test_phase65_live_provider_authority

test-phase65-live-media-adaptation:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include \
		core/media/src/FfmpegHlsCommandBuilder.cpp \
		core/media/src/FfprobeRecordingSource.cpp \
		core/media/src/FfprobeLiveSource.cpp \
		core/media/tests/test_live_media_adaptation.cpp \
		-o $(BUILD_DIR)/test_phase65_live_media_adaptation
	$(BUILD_DIR)/test_phase65_live_media_adaptation

test-phase65-live-media-session-issuance:
	$(BUILD_CXX) $(CXXFLAGS) -pthread -Icore/media/include -Icore/sqlite/include \
		core/sqlite/src/Database.cpp \
		core/media/src/MediaSessionRepository.cpp \
		core/media/src/MediaSessionIssuanceService.cpp \
		core/media/tests/test_live_media_session_issuance.cpp \
		-lsqlite3 -lcrypt \
		-o $(BUILD_DIR)/test_phase65_live_media_session_issuance
	$(BUILD_DIR)/test_phase65_live_media_session_issuance

test-phase65-live-media-session-runtime:
	$(BUILD_CXX) $(CXXFLAGS) -pthread \
		-Icore/daemon/include -Icore/media/include -Icore/agent/include \
		-Icore/security/include -Icore/sqlite/include -Icore/vdr/include -Iaddons/iptv/include \
		$($(PKG_CONFIG) --cflags libcurl) \
		$(SQLITE_SRC) \
		core/security/src/AccountabilityEventRepository.cpp \
		core/security/src/CredentialVerifierRepository.cpp \
		core/security/src/SecurityIdentityRepository.cpp \
		core/security/src/SecurityIdentityProvisioningRepository.cpp \
		core/vdr/src/VdrConfig.cpp \
		core/vdr/src/BackendRegistry.cpp \
		core/vdr/src/BackendRegistryService.cpp \
		$(AGENT_CONTROL_PLANE_DOMAIN_SRC) \
		core/media/src/MediaPresentationSelector.cpp \
		core/media/src/MediaTranscodePolicy.cpp \
		core/media/src/FfmpegHlsCommandBuilder.cpp \
		core/media/src/FfprobeRecordingSource.cpp \
		core/media/src/FfprobeLiveSource.cpp \
		core/media/src/MediaProcessRunner.cpp \
		core/media/src/MediaSessionWorkspace.cpp \
		core/media/src/MediaSessionRepository.cpp \
		core/media/src/MediaSessionRepositoryLive.cpp \
		core/media/src/MediaSessionIssuanceService.cpp \
		core/media/src/MediaTranscodeBackendSettingsRepository.cpp \
		core/daemon/src/MediaTranscodeBackendSettingsService.cpp \
		api/rest/src/MediaTranscodeSettingsApiRuntime.cpp \
		addons/iptv/src/IptvLiveHttpInput.cpp \
		core/daemon/src/LiveMediaSessionRuntime.cpp \
		api/rest/src/LiveMediaSessionController.cpp \
		api/rest/src/LiveMediaSessionRequestParser.cpp \
		api/rest/src/RecordingMediaSessionRequestParser.cpp \
		core/daemon/tests/test_live_media_session_runtime.cpp \
		$(LDFLAGS) -lsqlite3 -lcrypt $($(PKG_CONFIG) --libs libcurl) \
		-o $(BUILD_DIR)/test_phase65_live_media_session_runtime
	$(BUILD_DIR)/test_phase65_live_media_session_runtime

# test-ci-fast already owns test-fast in the canonical group file. Extend that
# existing public group instead of defining a second canonical group target.
test-fast: test-phase65-recording-trickplay-device-request test-phase65-recording-trickplay-preview-renderer test-phase65-recording-trickplay-preview-plan test-phase65-media-capability-evidence test-phase65-media-capability-negotiation test-phase65-media-transcode-policy test-phase65-media-transcode-calibrator-install test-phase65-local-recording-source test-phase65-segmented-recording-byte-source test-phase65-recording-direct-source test-phase65-ffmpeg-hls-command-builder test-phase65-ffprobe-recording-source test-phase65-media-session-workspace test-phase65-media-process-runner test-phase65-media-session-persistence test-phase65-media-hls-artifact-reader test-phase65-media-gateway-http test-phase65-api-response-headers test-phase65-recording-playback-authorization test-phase65-media-access-credential-http test-phase65-recording-media-session-request-parser test-phase65-recording-media-session-runtime test-phase65-live-provider-authority test-phase65-live-media-adaptation test-phase65-live-media-session-issuance test-phase65-live-media-session-runtime

.PHONY: install-phase65-live-socket-runtime test-phase65-live-socket-runtime-install

TMPFILESDIR ?= /usr/lib/tmpfiles.d

# The SuiteBridge plugin runs inside VDR as the unprivileged vdr user. Its
# private Live-TV and HbbTV transports cannot create directories below
# root-owned /run/vdr. Provision their roots at boot and on direct installs;
# staged package installs must only install the tmpfiles configuration.
install-systemd: install-phase65-live-socket-runtime

install-phase65-live-socket-runtime:
	$(INSTALL) -d $(DESTDIR)$(TMPFILESDIR)
	$(INSTALL) -m 0644 packaging/systemd/vdr-suite-live.conf \
		$(DESTDIR)$(TMPFILESDIR)/vdr-suite-live.conf
	if test -z "$(DESTDIR)"; then \
		systemd-tmpfiles --create "$(TMPFILESDIR)/vdr-suite-live.conf"; \
	fi

test-phase65-live-socket-runtime-install:
	python3 -c 'import shutil; shutil.rmtree("/tmp/vdr-suite-live-runtime-install", ignore_errors=True)'
	$(MAKE) install-phase65-live-socket-runtime \
		DESTDIR=/tmp/vdr-suite-live-runtime-install
	test -f /tmp/vdr-suite-live-runtime-install/usr/lib/tmpfiles.d/vdr-suite-live.conf
	grep -Fx 'd /run/vdr/vdr-suite-live 0700 vdr vdr -' \
		/tmp/vdr-suite-live-runtime-install/usr/lib/tmpfiles.d/vdr-suite-live.conf >/dev/null
	grep -Fx 'd /run/vdr/vdr-suite-hbbtv-media 0700 vdr vdr -' \
		/tmp/vdr-suite-live-runtime-install/usr/lib/tmpfiles.d/vdr-suite-live.conf >/dev/null
	test ! -e /tmp/vdr-suite-live-runtime-install/run
	python3 -c 'import shutil; shutil.rmtree("/tmp/vdr-suite-live-runtime-install", ignore_errors=True)'

# Keep both the fast Phase-65 graph and the packaging staging graph aware of
# this runtime dependency so the live source cannot regress back to ENOENT.
test-fast: test-phase65-live-socket-runtime-install
test-install-staging: test-phase65-live-socket-runtime-install

.PHONY: test-phase65-live-ts-transport-buffer

test-phase65-live-ts-transport-buffer:
	$(BUILD_CXX) $(CXXFLAGS) -Ivdr-plugin-suite-bridge \
		vdr-plugin-suite-bridge/tests/test_suitebridge_background_receiver.cpp \
		-o $(BUILD_DIR)/test_suitebridge_background_receiver
	$(BUILD_DIR)/test_suitebridge_background_receiver
	$(BUILD_CXX) $(CXXFLAGS) -pthread -Ivdr-plugin-suite-bridge \
		vdr-plugin-suite-bridge/tests/test_suitebridge_live_transport_buffer.cpp \
		-o $(BUILD_DIR)/test_phase65_live_ts_transport_buffer
	$(BUILD_DIR)/test_phase65_live_ts_transport_buffer

test-fast: test-phase65-live-ts-transport-buffer

.PHONY: test-phase65d1-live-tv-view-dom-stability

test-phase65d1-live-tv-view-dom-stability:
	node web/frontend/tests/test_live_tv_view_dom_stability.js

test-frontend-i18n: test-phase65d1-live-tv-view-dom-stability

.PHONY: test-device-media-profile-selector
test-device-media-profile-selector:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include \
		core/media/src/MediaCapabilityEvidence.cpp \
		core/media/src/MediaPresentationSelector.cpp \
		core/media/src/DeviceMediaCapabilityProfile.cpp \
		core/media/tests/test_device_media_capability_profile.cpp \
		-o $(BUILD_DIR)/test_device_media_capability_profile
	$(BUILD_DIR)/test_device_media_capability_profile

test-fast: test-device-media-profile-selector


.PHONY: test-device-media-profile-persistence
test-device-media-profile-persistence:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include -Icore/sqlite/include \
		core/sqlite/src/Database.cpp \
		core/media/src/DeviceMediaCapabilityProfile.cpp \
		core/media/src/DeviceMediaProfileRepository.cpp \
		core/media/src/MediaCapabilityEvidence.cpp \
		core/media/src/MediaPresentationSelector.cpp \
		core/media/tests/test_device_media_profile_repository.cpp \
		-lsqlite3 -o $(BUILD_DIR)/test_device_media_profile_repository
	$(BUILD_DIR)/test_device_media_profile_repository

test-fast: test-device-media-profile-persistence

.PHONY: test-device-media-profile-query
test-device-media-profile-query:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include \
		core/media/src/DeviceMediaCapabilityProfile.cpp \
		core/media/src/DeviceMediaProfileQuery.cpp \
		core/media/src/MediaCapabilityEvidence.cpp \
		core/media/src/MediaPresentationSelector.cpp \
		core/media/tests/test_device_media_profile_query.cpp \
		-o $(BUILD_DIR)/test_device_media_profile_query
	$(BUILD_DIR)/test_device_media_profile_query

test-fast: test-device-media-profile-query
