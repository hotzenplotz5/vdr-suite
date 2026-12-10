DAEMON_SRC += \
	api/rest/src/RecordingMediaSessionTrackSelectionRequestParser.cpp \
	api/rest/src/RecordingMediaSessionTrackSelection.cpp \
	api/rest/src/RecordingMediaSessionAudioTrackPreference.cpp \
	core/media/src/RecordingMediaTrackContract.cpp \
	core/media/src/RecordingSubtitleSidecar.cpp \
	core/media/src/RecordingSubtitleWebVtt.cpp \
	core/media/src/RecordingMediaSessionSubtitle.cpp \
	core/media/src/RecordingMediaSessionAudioTrackSelection.cpp \
	core/media/src/RecordingMediaSessionTrackState.cpp

.PHONY: install-phase65d-recording-track-controls \
	test-phase65d-recording-media-track-contract \
	test-phase65d-recording-subtitle-sidecar \
	test-phase65d-recording-subtitle-webvtt \
	test-phase65d-recording-bitmap-subtitle \
	test-phase65d-recording-audio-track-selection-request-parser \
	test-phase65d-recording-subtitle-track-selection-request-parser \
	test-phase65d-recording-audio-track-preference-parser \
	test-phase65d-recording-audio-track-selection-runtime \
	test-phase65d-recording-track-controls \
	test-phase65d-recording-hls-audio-replacement

install-runtime: install-phase65d-recording-track-controls

install-phase65d-recording-track-controls: install-live-remote-frontend
	cat \
		$(DESTDIR)$(DATADIR)/web/frontend/api/session-frontend-sync.js \
		web/frontend/api/recording-track-controls.js \
		> $(DESTDIR)$(DATADIR)/web/frontend/api/.session-frontend-sync-tracks.js.tmp
	chmod 0644 $(DESTDIR)$(DATADIR)/web/frontend/api/.session-frontend-sync-tracks.js.tmp
	mv -f \
		$(DESTDIR)$(DATADIR)/web/frontend/api/.session-frontend-sync-tracks.js.tmp \
		$(DESTDIR)$(DATADIR)/web/frontend/api/session-frontend-sync.js

test-phase65d-recording-media-track-contract:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include \
		core/media/src/RecordingSubtitleWebVtt.cpp \
		core/media/src/RecordingMediaTrackContract.cpp \
		core/media/tests/test_recording_media_track_contract.cpp \
		-o $(BUILD_DIR)/test_phase65d_recording_media_track_contract
	$(BUILD_DIR)/test_phase65d_recording_media_track_contract

test-phase65d-recording-subtitle-sidecar:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include \
		core/media/src/RecordingSubtitleSidecar.cpp \
		core/media/tests/test_recording_subtitle_sidecar.cpp \
		-o $(BUILD_DIR)/test_phase65d_recording_subtitle_sidecar
	$(BUILD_DIR)/test_phase65d_recording_subtitle_sidecar

test-phase65d-recording-bitmap-subtitle:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include \
		core/media/tests/test_recording_bitmap_subtitle.cpp \
		-o $(BUILD_DIR)/test_phase65d_recording_bitmap_subtitle
	$(BUILD_DIR)/test_phase65d_recording_bitmap_subtitle
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include \
		core/media/tests/test_recording_bitmap_subtitle_cache.cpp \
		-o $(BUILD_DIR)/test_phase65d_recording_bitmap_subtitle_cache
	$(BUILD_DIR)/test_phase65d_recording_bitmap_subtitle_cache

# Native decoder coverage is run by Recording R2 CI with Libav headers.
# Minimal source builds may omit the helper; packages that ship it must request
# bitmap-subtitle-worker explicitly and use the target sysroot's pkg-config.
.PHONY: bitmap-subtitle-worker test-phase65d-recording-bitmap-subtitle-decoder
ifneq ($(shell $(PKG_CONFIG) --exists libavcodec libavformat libavutil 2>/dev/null && printf yes),)
build-runtime-binaries: bitmap-subtitle-worker
else
build-runtime-binaries:
	@printf '%s\n' 'Bitmap subtitle helper omitted: target pkg-config cannot find libavcodec, libavformat and libavutil. Request bitmap-subtitle-worker for full packaging.'
endif

bitmap-subtitle-worker: $(BUILD_DIR)/vdr-suite-bitmap-subtitle-decode

$(BUILD_DIR)/vdr-suite-bitmap-subtitle-decode: core/media/src/RecordingBitmapSubtitleDecoder.cpp core/media/src/RecordingBitmapSubtitleWorker.cpp core/media/include/RecordingBitmapSubtitleDecoder.h core/media/include/RecordingBitmapSubtitleCache.h core/media/include/RecordingBitmapSubtitle.h
	@$(PKG_CONFIG) --exists libavcodec libavformat libavutil || { \
		printf '%s\n' 'Bitmap subtitle worker requires target development files for libavcodec libavformat libavutil (pkg-config).' >&2; exit 1; }
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include \
		$(shell $(PKG_CONFIG) --cflags libavcodec libavformat libavutil) \
		core/media/src/RecordingBitmapSubtitleDecoder.cpp \
		core/media/src/RecordingBitmapSubtitleWorker.cpp \
		$(shell $(PKG_CONFIG) --libs libavcodec libavformat libavutil) \
		$(LDFLAGS) -o "$(BUILD_DIR)/vdr-suite-bitmap-subtitle-decode"

test-phase65d-recording-bitmap-subtitle-decoder: bitmap-subtitle-worker
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include \
		$(shell $(PKG_CONFIG) --cflags libavcodec libavformat libavutil) \
		core/media/src/RecordingBitmapSubtitleDecoder.cpp \
		core/media/tests/test_recording_bitmap_subtitle_decoder.cpp \
		$(shell $(PKG_CONFIG) --libs libavcodec libavformat libavutil) \
		-o $(BUILD_DIR)/test_phase65d_recording_bitmap_subtitle_decoder
	python3 core/media/tests/test_recording_bitmap_subtitle_fixtures.py $(BUILD_DIR)/test_phase65d_recording_bitmap_subtitle_decoder $(BUILD_DIR)/vdr-suite-bitmap-subtitle-decode

test-phase65d-recording-subtitle-webvtt:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include \
		core/media/src/RecordingSubtitleWebVtt.cpp \
		core/media/tests/test_recording_subtitle_webvtt.cpp \
		-o $(BUILD_DIR)/test_phase65d_recording_subtitle_webvtt
	$(BUILD_DIR)/test_phase65d_recording_subtitle_webvtt

test-phase65d-recording-audio-track-selection-request-parser:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include -Iapi/rest/include \
		api/rest/src/RecordingMediaSessionRequestParser.cpp \
		api/rest/src/RecordingMediaSessionTrackSelectionRequestParser.cpp \
		api/rest/tests/test_recording_media_session_audio_track_selection_request_parser.cpp \
		-o $(BUILD_DIR)/test_phase65d_recording_audio_track_selection_request_parser
	$(BUILD_DIR)/test_phase65d_recording_audio_track_selection_request_parser

test-phase65d-recording-subtitle-track-selection-request-parser:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/media/include -Iapi/rest/include \
		api/rest/src/RecordingMediaSessionRequestParser.cpp \
		api/rest/src/RecordingMediaSessionTrackSelectionRequestParser.cpp \
		api/rest/tests/test_recording_media_session_subtitle_track_selection_request_parser.cpp \
		-o $(BUILD_DIR)/test_phase65d_recording_subtitle_track_selection_request_parser
	$(BUILD_DIR)/test_phase65d_recording_subtitle_track_selection_request_parser

test-phase65d-recording-audio-track-preference-parser:
	$(BUILD_CXX) $(CXXFLAGS) -Iapi/rest/include \
		api/rest/src/RecordingMediaSessionAudioTrackPreference.cpp \
		api/rest/tests/test_recording_media_session_audio_track_preference.cpp \
		-o $(BUILD_DIR)/test_phase65d_recording_audio_track_preference_parser
	$(BUILD_DIR)/test_phase65d_recording_audio_track_preference_parser

test-phase65d-recording-audio-track-selection-runtime:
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
		core/media/src/RecordingMediaSessionSeekTimeline.cpp \
		core/media/src/RecordingMediaSessionAudioTrackSelection.cpp \
		core/media/src/RecordingMediaSessionTrackState.cpp \
		core/media/tests/test_recording_media_session_audio_track_selection.cpp \
		-lsqlite3 -lcrypt \
		-o $(BUILD_DIR)/test_phase65d_recording_audio_track_selection_runtime
	$(BUILD_DIR)/test_phase65d_recording_audio_track_selection_runtime

test-phase65d-recording-track-controls:
	python3 tools/check_playback_frontend_integration_contract.py
	node --check web/frontend/api/recording-track-controls.js
	node web/frontend/tests/test_phase65d_recording_track_controls.js
	node web/frontend/tests/test_phase65d_recording_hls_track_controls.js
	node web/frontend/tests/test_phase65d_recording_progressive_hls_track_owner.js
	node web/frontend/tests/test_phase65d_recording_subtitle_track_controls.js

test-phase65d-recording-hls-audio-replacement:
	node --check web/frontend/api/recording-fallback-controls.js
	node web/frontend/tests/test_phase65d_recording_hls_audio_replacement.js

test-fast: test-phase65d-recording-bitmap-subtitle test-phase65d-recording-media-track-contract test-phase65d-recording-subtitle-sidecar test-phase65d-recording-subtitle-webvtt test-phase65d-recording-audio-track-selection-request-parser test-phase65d-recording-subtitle-track-selection-request-parser test-phase65d-recording-audio-track-preference-parser test-phase65d-recording-audio-track-selection-runtime
test-frontend-i18n: test-phase65d-recording-track-controls test-phase65d-recording-hls-audio-replacement
