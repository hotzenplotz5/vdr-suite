.PHONY: install-recordings2-runtime test-recordings2-runtime test-recordings2-install-staging

install-runtime: install-recordings2-runtime

install-recordings2-runtime:
	$(INSTALL) -d $(DESTDIR)$(DATADIR)/web/frontend
	$(INSTALL) -m 0644 web/frontend/recordings2-shared.js $(DESTDIR)$(DATADIR)/web/frontend/recordings2-shared.js
	$(INSTALL) -m 0644 web/frontend/recordings2-folder-artwork.js $(DESTDIR)$(DATADIR)/web/frontend/recordings2-folder-artwork.js
	cat \
		web/frontend/recordings2-actions.js \
		web/frontend/recordings2-move-editor.js \
		> $(DESTDIR)$(DATADIR)/web/frontend/.recordings2-actions.js.tmp
	chmod 0644 $(DESTDIR)$(DATADIR)/web/frontend/.recordings2-actions.js.tmp
	mv -f \
		$(DESTDIR)$(DATADIR)/web/frontend/.recordings2-actions.js.tmp \
		$(DESTDIR)$(DATADIR)/web/frontend/recordings2-actions.js
	$(INSTALL) -m 0644 web/frontend/recordings2-playback.js $(DESTDIR)$(DATADIR)/web/frontend/recordings2-playback.js
	$(INSTALL) -m 0644 web/frontend/recording-playback-restart-choice.js $(DESTDIR)$(DATADIR)/web/frontend/recording-playback-restart-choice.js
	cat \
		web/frontend/recording-playback-restart-choice.js \
		web/frontend/recordings2-folder-page.js \
		web/frontend/recordings2-folder-refresh.js \
		web/frontend/recordings2-browser-cards.js \
		web/frontend/recordings2-folder-dom-cache.js \
		web/frontend/recordings2-browser-view.js \
		web/frontend/recordings2-hero-detail.js \
		web/frontend/recordings2-hero-prewarm.js \
		web/frontend/recordings2-hero-visibility.js \
		web/frontend/recordings2-marks-timeline.js \
		web/frontend/recordings2-marks-editor.js \
		web/frontend/recordings2-marks-detail.js \
		> $(DESTDIR)$(DATADIR)/web/frontend/.recordings2-browser-view.js.tmp
	chmod 0644 $(DESTDIR)$(DATADIR)/web/frontend/.recordings2-browser-view.js.tmp
	mv -f \
		$(DESTDIR)$(DATADIR)/web/frontend/.recordings2-browser-view.js.tmp \
		$(DESTDIR)$(DATADIR)/web/frontend/recordings2-browser-view.js
	$(INSTALL) -m 0644 web/frontend/recordings2-marks-detail.js $(DESTDIR)$(DATADIR)/web/frontend/recordings2-marks-detail.js
	$(INSTALL) -m 0644 web/frontend/recordings2-marks-timeline.js $(DESTDIR)$(DATADIR)/web/frontend/recordings2-marks-timeline.js
	$(INSTALL) -m 0644 web/frontend/recordings2-person-search-view.js $(DESTDIR)$(DATADIR)/web/frontend/recordings2-person-search-view.js
	$(INSTALL) -m 0644 web/frontend/recordings2-metadata-view.js $(DESTDIR)$(DATADIR)/web/frontend/recordings2-metadata-view.js
	cat \
		web/frontend/recordings2-metadata-assignment.js \
		web/frontend/recordings2-metadata-genre.js \
		> $(DESTDIR)$(DATADIR)/web/frontend/.recordings2-metadata-assignment.js.tmp
	chmod 0644 $(DESTDIR)$(DATADIR)/web/frontend/.recordings2-metadata-assignment.js.tmp
	mv -f \
		$(DESTDIR)$(DATADIR)/web/frontend/.recordings2-metadata-assignment.js.tmp \
		$(DESTDIR)$(DATADIR)/web/frontend/recordings2-metadata-assignment.js
	$(INSTALL) -m 0644 web/frontend/recordings2-metadata-detail.js $(DESTDIR)$(DATADIR)/web/frontend/recordings2-metadata-detail.js
	$(INSTALL) -m 0644 web/frontend/recordings2.js $(DESTDIR)$(DATADIR)/web/frontend/recordings2.js

test-frontend-i18n: test-recordings2-runtime

test-recordings2-runtime:
	node --check web/frontend/recordings2-shared.js
	node --check web/frontend/recordings2-folder-artwork.js
	node --check web/frontend/recordings2-actions.js
	node --check web/frontend/recordings2-move-editor.js
	node --check web/frontend/recordings2-playback.js
	node --check web/frontend/recording-playback-restart-choice.js
	node --check web/frontend/recordings2-folder-page.js
	node --check web/frontend/recordings2-folder-refresh.js
	node --check web/frontend/recordings2-browser-cards.js
	node --check web/frontend/recordings2-folder-dom-cache.js
	node --check web/frontend/recordings2-browser-view.js
	node --check web/frontend/recordings2-hero-detail.js
	node --check web/frontend/recordings2-hero-prewarm.js
	node --check web/frontend/recordings2-hero-visibility.js
	node --check web/frontend/recordings2-marks-editor.js
	node --check web/frontend/recordings2-marks-detail.js
	node --check web/frontend/recordings2-marks-timeline.js
	node --check web/frontend/recordings2-person-search-view.js
	node --check web/frontend/recordings2-metadata-view.js
	node --check web/frontend/recordings2-metadata-assignment.js
	node --check web/frontend/recordings2-metadata-genre.js
	node --check web/frontend/recordings2-metadata-detail.js
	node --check web/frontend/recordings2.js
	node --check web/frontend/tests/test_recordings2_auto_refresh.js
	node web/frontend/tests/test_recordings2_runtime.js
	node web/frontend/tests/test_recordings2_auto_refresh.js
	node web/frontend/tests/test_recordings2_detail_back_navigation.js
	node web/frontend/tests/test_recordings2_folder_dom_reuse.js
	node web/frontend/tests/test_recordings2_actions_genre.js
	node web/frontend/tests/test_recordings2_playback.js
	node web/frontend/tests/test_live_tv_playback.js
	node web/frontend/tests/test_channel_live_playback_runtime.js
	node web/frontend/tests/test_recordings2_marks_detail.js
	node web/frontend/tests/test_recordings2_marks_placement_contract.js
	node web/frontend/tests/test_recordings2_marks_editor.js
	node web/frontend/tests/test_recordings2_metadata_detail.js
	node web/frontend/tests/test_recordings2_hero_detail_contract.js
	node web/frontend/tests/test_recordings2_hero_playback_exit.js
	node web/frontend/tests/test_media_check_composition.js
	node web/frontend/tests/test_media_shrink_hero_flow.js
	node web/frontend/tests/test_hevc_home_activity.js
	node web/frontend/tests/test_recordings2_hero_prewarm_contract.js
	node web/frontend/tests/test_recordings2_hero_prewarm_idle_expiry.js
	node web/frontend/tests/test_recordings2_metadata_assignment.js
	node web/frontend/tests/test_recordings2_detail_addon_playback_persistence.js
	python3 tools/check_recordings2_runtime_wiring.py
	python3 tools/check_recordings2_auto_refresh_wiring.py

test-recordings2-install-staging: test-install-staging
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-shared.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-folder-artwork.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-actions.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-playback.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recording-playback-restart-choice.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-browser-view.js
	grep -F 'global.VdrSuiteRecordingPlaybackRestartChoice = Object.freeze' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-browser-view.js >/dev/null
	grep -F 'global.VdrSuiteRecordings2FolderPage = Object.freeze' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-browser-view.js >/dev/null
	grep -F 'global.VdrSuiteRecordings2FolderRefresh = Object.freeze' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-browser-view.js >/dev/null
	grep -F 'global.VdrSuiteRecordings2FolderDomCache = Object.freeze' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-browser-view.js >/dev/null
	grep -F 'global.VdrSuiteRecordings2HeroDetail = Object.freeze' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-browser-view.js >/dev/null
	grep -F '__vdrSuiteHeroPlaybackPrewarmPromise' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-browser-view.js >/dev/null
	grep -F 'recordings2-metadata-assignment' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-browser-view.js >/dev/null
	grep -F 'new global.MutationObserver' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-browser-view.js >/dev/null
	grep -F 'grid-template-columns:repeat(auto-fit,minmax(6.5rem,1fr))!important' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-browser-view.js >/dev/null
	grep -F '.recordings2-hero-page .recordings2-playback-transport>button{width:100%;min-width:0}' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-browser-view.js >/dev/null
	grep -F 'global.VdrSuiteRecordings2MarksTimeline = Object.freeze' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-browser-view.js >/dev/null
	grep -F 'global.VdrSuiteRecordings2MarksEditor = Object.freeze' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-browser-view.js >/dev/null
	grep -F 'global.VdrSuiteRecordings2MarksDetail = Object.freeze' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-browser-view.js >/dev/null
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-marks-detail.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-marks-detail.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-marks-timeline.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-marks-timeline.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/api/session-frontend-sync.js
	grep -F 'global.VdrSuiteRecordingFallbackControls = Object.freeze' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/api/session-frontend-sync.js >/dev/null
	# session-frontend-sync.js is an installed composition, not a bare source copy.
	# Keep all required Recording playback decorators in the staged runtime.
	grep -F '__vdrSuiteRecordingFallbackRestartSeekBound' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/api/session-frontend-sync.js >/dev/null
	grep -F '__vdrSuiteRecordingFallbackControlsBound' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/api/session-frontend-sync.js >/dev/null
	grep -F '__vdrSuiteRecordingTimeInputMaskBound' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/api/session-frontend-sync.js >/dev/null
	grep -F '__vdrSuiteRecordingTrackControlsBound' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/api/session-frontend-sync.js >/dev/null
	grep -F '__vdrSuitePlaybackVolumeControlsBound' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/api/session-frontend-sync.js >/dev/null
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/api/session-frontend-sync.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-person-search-view.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-metadata-view.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-metadata-assignment.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-metadata-detail.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-shared.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-folder-artwork.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-actions.js
	grep -F 'global.VdrSuiteRecordings2MoveEditor = Object.freeze' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-actions.js >/dev/null
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-playback.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recording-playback-restart-choice.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-browser-view.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-person-search-view.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-metadata-view.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-metadata-assignment.js
	grep -F 'global.VdrSuiteRecordings2MetadataGenre = Object.freeze' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-metadata-assignment.js >/dev/null
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2-metadata-detail.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recordings2.js

.PHONY: test-recording-cache-refresh-queue
test-fast: test-recording-cache-refresh-queue
test-recording-cache-refresh-queue:
	$(BUILD_CXX) $(CXXFLAGS) -pthread -Icore/daemon/include core/daemon/tests/test_recording_cache_refresh_queue.cpp -o $(BUILD_DIR)/test_recording_cache_refresh_queue
	$(BUILD_DIR)/test_recording_cache_refresh_queue
	$(BUILD_CXX) $(CXXFLAGS) -pthread -Icore/daemon/include -Icore/http/include core/daemon/tests/test_http_listener_wakeup.cpp -o $(BUILD_DIR)/test_http_listener_wakeup
	$(BUILD_DIR)/test_http_listener_wakeup
	python3 tools/check_recording_cache_failure_recovery.py
	python3 tools/check_recording_presentation_invalidation.py
