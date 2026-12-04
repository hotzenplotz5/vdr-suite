// Preserve Recording playback controls when the fast continuous-fMP4 path
// falls back to the legacy HLS/MSE transport. The Recording index remains
// source-owned, so this shell also consumes the server playback/resume contract
// without pretending that the rolling HLS transport supports arbitrary seek.
(function (global) {
  'use strict';

  const marker = '__vdrSuiteRecordingFallbackControlsBound';
  const INDEX_STATUS_MAX_FAILURES = 5;
  if (!global || !global.document || global[marker] === true) return;

  const descriptor = Object.getOwnPropertyDescriptor(global, 'VdrSuiteRecordings2Playback');
  if (!descriptor || typeof descriptor.get !== 'function' || typeof descriptor.set !== 'function') return;

  function text(value) {
    return value === undefined || value === null ? '' : String(value);
  }

  function safeSessionId(value) {
    const id = text(value).trim();
    return id && id.length <= 128 && /^[A-Za-z0-9._:-]+$/.test(id) ? id : '';
  }

  function safeAudioTrackId(value) {
    const id = text(value).trim();
    return /^audio-[1-9][0-9]{0,9}$/.test(id) && id.length <= 16 ? id : '';
  }

  function formatTime(value) {
    const seconds = Math.max(0, Math.floor(Number(value) || 0));
    const hours = Math.floor(seconds / 3600);
    const minutes = Math.floor((seconds % 3600) / 60);
    const remaining = seconds % 60;
    return String(hours).padStart(2, '0') + ':' +
      String(minutes).padStart(2, '0') + ':' +
      String(remaining).padStart(2, '0');
  }

  function csrfHeaders() {
    const session = global.VdrSuiteBrowserSession;
    if (!session || typeof session.csrfHeaders !== 'function') return {};
    const headers = session.csrfHeaders();
    return headers && typeof headers === 'object' ? headers : {};
  }

  function capabilities() {
    return {
      protocols: ['hls'],
      containers: ['fmp4'],
      videoCodecs: ['h264'],
      audioCodecs: ['aac'],
      supportsByteRanges: false,
      maxVideoWidth: 1920,
      maxVideoHeight: 1080,
      maxAudioChannels: 2
    };
  }

  function createSession(backendId, recording, startPositionSeconds, audioTrackId) {
    const api = global.VdrSuiteClientApi;
    const shared = global.VdrSuiteRecordings2Shared;
    const start = Math.max(0, Math.floor(Number(startPositionSeconds) || 0));
    const selectedAudioTrackId = safeAudioTrackId(audioTrackId);
    if (!api || typeof api.requestJson !== 'function') {
      return Promise.reject(new Error('Client API für Aufnahme-Wiedergabe ist nicht verfügbar.'));
    }
    if (!shared || typeof shared.resolvePublicRecordingId !== 'function') {
      return Promise.reject(new Error('Die öffentliche Recording-ID ist nicht verfügbar.'));
    }
    if (audioTrackId && !selectedAudioTrackId) {
      return Promise.reject(new Error('Ungültige normalisierte Tonspur-ID.'));
    }

    return shared.resolvePublicRecordingId(recording, backendId, api, function (id) {
      const body = {
        backendId: text(backendId || 'default'),
        recordingId: id,
        capabilities: capabilities()
      };
      if (start > 0) body.startPositionSeconds = start;
      if (selectedAudioTrackId) body.audioTrackId = selectedAudioTrackId;
      return api.requestJson('/api/v1/browser/recording-playback-sessions', {
        method: 'POST',
        headers: Object.assign({'Content-Type': 'application/json'}, csrfHeaders()),
        body: JSON.stringify(body),
        cache: 'no-store',
        credentials: 'same-origin'
      });
    });
  }

  function playbackStatus(backendId, sessionId) {
    const api = global.VdrSuiteClientApi;
    const id = safeSessionId(sessionId);
    if (!api || typeof api.requestJson !== 'function' || !id) {
      return Promise.reject(new Error('Recording-Indexstatus ist nicht verfügbar.'));
    }
    return api.requestJson('/api/v1/browser/recording-playback-sessions/control', {
      method: 'POST',
      headers: Object.assign({'Content-Type': 'application/json'}, csrfHeaders()),
      body: JSON.stringify({
        operation: 'playback-status',
        backendId: text(backendId || 'default'),
        sessionId: id
      }),
      cache: 'no-store',
      credentials: 'same-origin'
    });
  }

  function find(root, selector) {
    return root && typeof root.querySelector === 'function'
      ? root.querySelector(selector)
      : null;
  }

  function createButton(label, title) {
    const button = global.document.createElement('button');
    button.type = 'button';
    button.textContent = label;
    button.title = title;
    button.setAttribute('aria-label', title);
    return button;
  }

  function bindRestartChoice(playback) {
    if (!playback || !playback.element) return;

    function installReadyHelper() {
      const helper = global.VdrSuiteRecordingPlaybackRestartChoice;
      if (!helper || typeof helper.install !== 'function') return false;
      helper.install(playback);
      return true;
    }

    if (installReadyHelper()) return;
    if (typeof global.loadVdrSuiteDeferredRuntime !== 'function') return;

    Promise.resolve(global.loadVdrSuiteDeferredRuntime(
      'vdr-suite-recording-playback-restart-choice-runtime',
      '/frontend/recording-playback-restart-choice.js',
      function () {
        return Boolean(
          global.VdrSuiteRecordingPlaybackRestartChoice &&
          typeof global.VdrSuiteRecordingPlaybackRestartChoice.install === 'function'
        );
      }
    )).then(function () {
      installReadyHelper();
    }).catch(function (error) {
      if (global.console && typeof global.console.error === 'function') {
        global.console.error('VDR-Suite Recording fallback restart choice binding failed', error);
      }
    });
  }

  function decoratePanel(factory, recording, backendId) {
    const host = global.document.createElement('div');
    host.className = 'recordings2-recording-fallback-shell';

    // A direct primary button gives the shared Stop/restart-choice owner a
    // stable anchor even though the real HLS start button lives inside the
    // replaceable legacy transport panel.
    const restartAnchor = createButton('▶ Aufnahme abspielen', 'Aufnahme abspielen');
    restartAnchor.className = 'recordings2-primary';
    restartAnchor.hidden = true;
    host.appendChild(restartAnchor);

    const transportHost = global.document.createElement('div');
    transportHost.className = 'recordings2-recording-fallback-transport';
    host.appendChild(transportHost);

    const notice = global.document.createElement('p');
    notice.className = 'recordings2-playback-status recordings2-fallback-contract-status';
    notice.setAttribute('role', 'status');
    notice.textContent = 'Kompatibilitätsmodus · Zeit-Sprung ist für diesen Wiedergabepfad nicht verfügbar.';
    host.appendChild(notice);
    const controls = global.document.createElement('div');
    controls.className = 'recordings2-playback-controls';
    controls.style.display = 'grid';
    controls.style.gap = '0.65rem';
    controls.style.marginTop = '0.75rem';

    const transportRow = global.document.createElement('div');
    transportRow.className = 'recordings2-playback-transport';
    transportRow.style.display = 'flex';
    transportRow.style.flexWrap = 'wrap';
    transportRow.style.gap = '0.5rem';

    const back60Button = createButton('−60', '60 Sekunden zurück');
    const back10Button = createButton('−10', '10 Sekunden zurück');
    const playPauseButton = createButton('Pause', 'Wiedergabe pausieren oder fortsetzen');
    const forward10Button = createButton('+10', '10 Sekunden vor');
    const forward60Button = createButton('+60', '60 Sekunden vor');
    const stopButton = createButton('Stop', 'Wiedergabe stoppen');
    [back60Button, back10Button, playPauseButton, forward10Button, forward60Button, stopButton]
      .forEach(function (button) { transportRow.appendChild(button); });
    controls.appendChild(transportRow);

    const positionLabel = global.document.createElement('div');
    positionLabel.className = 'recordings2-playback-position';
    positionLabel.setAttribute('aria-live', 'polite');
    positionLabel.textContent = '00:00:00 / --:--:--';
    controls.appendChild(positionLabel);

    const timeline = global.document.createElement('input');
    timeline.type = 'range';
    timeline.min = '0';
    timeline.max = '0';
    timeline.step = '1';
    timeline.value = '0';
    timeline.disabled = true;
    timeline.setAttribute('aria-label', 'Wiedergabeposition');
    timeline.style.width = '100%';
    controls.appendChild(timeline);

    const directRow = global.document.createElement('div');
    directRow.className = 'recordings2-playback-direct-seek';
    directRow.style.display = 'flex';
    directRow.style.flexWrap = 'wrap';
    directRow.style.gap = '0.5rem';
    const directTime = global.document.createElement('input');
    directTime.type = 'text';
    directTime.inputMode = 'numeric';
    directTime.placeholder = 'HH:MM:SS';
    directTime.disabled = true;
    directTime.setAttribute('aria-label', 'Direkte Wiedergabezeit');
    const directButton = createButton('Springen', 'Zur eingegebenen Wiedergabezeit springen');
    directButton.disabled = true;
    directRow.appendChild(directTime);
    directRow.appendChild(directButton);
    controls.appendChild(directRow);
    host.appendChild(controls);

    let inner = null;
    let destroyed = false;
    let started = false;
    let stopped = false;
    let activeSessionId = '';
    let playbackBaseSeconds = 0;
    let durationSeconds = 0;
    let resumeSupported = false;
    let resumePreparing = false;
    let stoppedPosition = 0;
    let stoppedDuration = 0;
    let stoppedResumeSupported = false;
    let indexStatusOwner = null;
    let preferredAudioTrackId = '';
    let audioSelectionInFlight = false;
    let publishedSessionCount = 0;

    const lifecycleApi = global.VdrSuitePlaybackOwnerLifecycle;
    const lifecycle = lifecycleApi && typeof lifecycleApi.create === 'function'
      ? lifecycleApi.create({state: 'idle', sessionId: null, transport: 'hls-compatibility'})
      : null;

    function lifecycleSnapshot() {
      if (lifecycle) return lifecycle.snapshot();
      return Object.freeze({
        lifecycleVersion: 1,
        lifecycleRevision: 0,
        state: state(),
        sessionId: safeSessionId(activeSessionId) || null,
        transport: 'hls-compatibility',
        transition: 'snapshot'
      });
    }

    function publishLifecycle(transition, change) {
      if (!lifecycle) return lifecycleSnapshot();
      return lifecycle.publish(Object.assign({transition: transition}, change || {}));
    }

    function subscribeLifecycle(listener) {
      if (lifecycle) return lifecycle.subscribe(listener);
      if (typeof listener === 'function') {
        try { listener(lifecycleSnapshot()); } catch (error) {}
      }
      return function () {};
    }

    function publishSession(sessionId) {
      const id = safeSessionId(sessionId);
      if (!id) return;
      activeSessionId = id;
      const transition = publishedSessionCount === 0 ? 'session-started' : 'session-replaced';
      publishedSessionCount += 1;
      publishLifecycle(transition, {
        state: state(),
        sessionId: id,
        transport: 'hls-compatibility'
      });
    }

    function currentVideo() {
      return inner && inner.element ? find(inner.element, 'video') : null;
    }

    function position() {
      if (stopped) return stoppedPosition;
      const video = currentVideo();
      const local = Number(video && video.currentTime);
      return playbackBaseSeconds + (Number.isFinite(local) && local > 0 ? Math.floor(local) : 0);
    }

    function duration() {
      const value = stopped ? stoppedDuration : durationSeconds;
      return value > 0 ? value : null;
    }

    function updatePosition() {
      positionLabel.textContent = formatTime(position()) + ' / ' +
        (duration() ? formatTime(duration()) : '--:--:--');
    }

    function setContractNotice() {
      if (stopped) return;
      if (resumePreparing) {
        notice.textContent = 'Kompatibilitätsmodus · Aufnahmeindex wird erstellt …';
      }
      else if (resumeSupported) {
        notice.textContent = 'Kompatibilitätsmodus · Fortsetzen verfügbar · freier Zeit-Sprung bleibt deaktiviert.';
      }
      else {
        notice.textContent = 'Kompatibilitätsmodus · Zeit-Sprung ist für diesen Wiedergabepfad nicht verfügbar.';
      }
    }

    function updateControls() {
      const video = currentVideo();
      const active = started && !stopped && !destroyed && Boolean(video);
      if (host.__vdrSuiteFallbackRestartSeekControlsOwned !== true) {
        [back60Button, back10Button, forward10Button, forward60Button, timeline, directTime, directButton]
          .forEach(function (control) { control.disabled = true; });
      }
      playPauseButton.disabled = !active;
      stopButton.disabled = !active;
      playPauseButton.textContent = video && video.paused ? 'Play' : 'Pause';
      updatePosition();
    }

    function clearIndexStatusEvents() {
      const owner = indexStatusOwner;
      indexStatusOwner = null;
      if (owner && owner.source) owner.source.close();
    }

    function indexStatusCurrent(owner) {
      return indexStatusOwner === owner && resumePreparing && !stopped &&
        !destroyed && owner.sessionId === activeSessionId;
    }

    function kickIndexStatus(owner) {
      if (!indexStatusCurrent(owner)) return;
      owner.pending = true;
      if (owner.reading || owner.scheduled) return;
      owner.scheduled = true;
      Promise.resolve().then(function () {
        owner.scheduled = false;
        if (!indexStatusCurrent(owner) || !owner.pending || owner.reading) return;
        owner.pending = false;
        owner.reading = true;
        return playbackStatus(owner.backendId, owner.sessionId).then(function (session) {
          if (!indexStatusCurrent(owner)) return;
          const mediaSession = session && session.mediaSession;
          if (safeSessionId(mediaSession && mediaSession.id) !== owner.sessionId) {
            throw new Error('Recording-Indexstatus gehört zu einer anderen MediaSession.');
          }
          owner.failures = 0;
          const previousResume = resumeSupported;
          applyPlaybackContract(mediaSession, false);
          if (resumeSupported !== previousResume) {
            publishLifecycle('state-changed', {state: state(), sessionId: activeSessionId});
          }
        }).catch(function () {
          if (!indexStatusCurrent(owner)) return;
          owner.failures += 1;
          if (owner.failures >= INDEX_STATUS_MAX_FAILURES) {
            resumePreparing = false;
            clearIndexStatusEvents();
            setContractNotice();
            updateControls();
          } else {
            notice.textContent = 'Kompatibilitätsmodus · Indexstatus vorübergehend nicht verfügbar.';
          }
        }).finally(function () {
          owner.reading = false;
          if (owner.pending && indexStatusCurrent(owner)) kickIndexStatus(owner);
        });
      });
    }

    function startIndexStatusEvents() {
      if (!resumePreparing || stopped || destroyed || !activeSessionId) return;
      if (indexStatusOwner && indexStatusCurrent(indexStatusOwner)) return;
      clearIndexStatusEvents();
      const owner = {sessionId: activeSessionId, backendId: text(backendId || 'default'),
        source: null, reading: false, pending: false, scheduled: false, failures: 0};
      indexStatusOwner = owner;
      const api = global.VdrSuiteClientApi;
      const source = api && typeof api.createClientLiveUpdateSource === 'function'
        ? api.createClientLiveUpdateSource() : null;
      if (source && typeof source.addEventListener === 'function') {
        owner.source = source;
        source.onopen = function () { kickIndexStatus(owner); };
        source.addEventListener('resync', function () { kickIndexStatus(owner); });
        source.addEventListener('update', function (event) {
          if (!indexStatusCurrent(owner)) return;
          let data;
          try { data = JSON.parse(event.data); } catch (_) { return; }
          if (data && data.backendId === owner.backendId && Array.isArray(data.changedDomains) &&
              data.changedDomains.includes('recordingIndex')) kickIndexStatus(owner);
        });
      } else {
        notice.textContent = 'Kompatibilitätsmodus · Aufnahmeindex wird erstellt · Live-Status nicht verfügbar.';
      }
      // Subscribe before the one canonical read; the shared socket may already be open.
      kickIndexStatus(owner);
    }

    function applyPlaybackContract(mediaSession, updateBase) {
      const id = safeSessionId(mediaSession && mediaSession.id);
      if (id) activeSessionId = id;
      const playback = mediaSession && mediaSession.playback;
      const serverDuration = Number(playback && playback.durationSeconds);
      durationSeconds = Number.isFinite(serverDuration) && serverDuration > 0
        ? Math.floor(serverDuration)
        : 0;
      const resume = playback && playback.resume;
      resumeSupported = Boolean(resume && resume.supported === true && durationSeconds > 0);
      resumePreparing = Boolean(resume && resume.preparing === true && !resumeSupported);
      if (updateBase) {
        const serverPosition = Number(playback && playback.positionSeconds);
        playbackBaseSeconds = Number.isFinite(serverPosition) && serverPosition >= 0
          ? Math.floor(serverPosition)
          : 0;
      }
      setContractNotice();
      updateControls();
      if (resumePreparing) {
        startIndexStatusEvents();
        if (indexStatusOwner && !indexStatusOwner.source)
          notice.textContent = 'Kompatibilitätsmodus · Aufnahmeindex wird erstellt · Live-Status nicht verfügbar.';
      } else clearIndexStatusEvents();
    }

    function bindVideo() {
      const video = currentVideo();
      if (!video || video.__vdrSuiteFallbackControlsBound === true) return;
      video.__vdrSuiteFallbackControlsBound = true;
      video.controls = false;
      ['timeupdate', 'loadedmetadata'].forEach(function (name) {
        video.addEventListener(name, updateControls);
      });
      video.addEventListener('play', function () {
        updateControls();
        if (!destroyed && !stopped) {
          publishLifecycle('play', {state: 'playing', sessionId: activeSessionId});
        }
      });
      video.addEventListener('pause', function () {
        updateControls();
        if (!destroyed && !stopped) {
          publishLifecycle('pause', {state: 'paused', sessionId: activeSessionId});
        }
      });
      video.addEventListener('playing', updateControls);
      video.addEventListener('ended', function () {
        if (destroyed) return;
        stoppedPosition = position();
        stoppedDuration = durationSeconds;
        // A finite HLS/MSE transport can end before the whole Recording.
        stoppedResumeSupported = stoppedDuration > 0 && stoppedPosition < stoppedDuration &&
          Boolean(resumeSupported && stoppedPosition > 0);
        started = false;
        stopped = true;
        clearIndexStatusEvents();
        notice.textContent = 'Wiedergabe beendet · Wiedergabe von vorn möglich.';
        updateControls();
        publishLifecycle('stopped', {state: 'stopped', sessionId: null});
      });
    }

    function mountInner(startPositionSeconds) {
      const target = Math.max(0, Math.floor(Number(startPositionSeconds) || 0));
      const next = factory(recording, backendId, {
        createSession: function () {
          return createSession(
            backendId,
            recording,
            target,
            preferredAudioTrackId
          ).then(function (session) {
            applyPlaybackContract(session && session.mediaSession, true);
            return session;
          });
        }
      });
      if (!next || !next.element || typeof next.start !== 'function') return null;
      inner = next;
      if (typeof transportHost.replaceChildren === 'function') transportHost.replaceChildren(inner.element);
      else {
        while (transportHost.firstChild && typeof transportHost.removeChild === 'function') {
          transportHost.removeChild(transportHost.firstChild);
        }
        transportHost.appendChild(inner.element);
      }
      const innerStart = find(inner.element, 'button.recordings2-primary');
      if (innerStart) innerStart.hidden = true;
      bindVideo();
      publishLifecycle('transport-replaced', {
        state: 'starting',
        sessionId: null,
        transport: 'hls-compatibility'
      });
      return inner;
    }

    function startAt(startPositionSeconds, startOptions) {
      if (destroyed) return Promise.resolve('');
      const target = Math.max(0, Math.floor(Number(startPositionSeconds) || 0));
      if (!inner || stopped) {
        if (!mountInner(target)) return Promise.resolve('');
      }
      started = true;
      stopped = false;
      activeSessionId = '';
      playbackBaseSeconds = target;
      durationSeconds = stoppedDuration || durationSeconds;
      resumeSupported = false;
      resumePreparing = false;
      clearIndexStatusEvents();
      stoppedPosition = 0;
      stoppedDuration = 0;
      stoppedResumeSupported = false;
      setContractNotice();
      bindVideo();
      updateControls();
      publishLifecycle('start-requested', {
        state: 'starting',
        sessionId: null,
        transport: 'hls-compatibility'
      });
      return Promise.resolve(inner.start(startOptions)).then(function (sessionId) {
        bindVideo();
        updateControls();
        publishSession(sessionId || activeSessionId);
        return sessionId;
      }).catch(function (error) {
        started = false;
        stopped = true;
        clearIndexStatusEvents();
        stoppedPosition = target;
        stoppedDuration = durationSeconds;
        notice.textContent = error && error.message
          ? 'Fortsetzen fehlgeschlagen: ' + error.message
          : 'Fortsetzen fehlgeschlagen.';
        updateControls();
        publishLifecycle('stopped', {state: 'stopped', sessionId: null});
        throw error;
      });
    }

    function start(startOptions) {
      return startAt(0, startOptions);
    }

    function resume(positionSeconds) {
      const target = Math.max(0, Math.floor(Number(positionSeconds) || 0));
      if (!stopped || !stoppedResumeSupported || target <= 0) {
        return Promise.reject(new Error('Fortsetzen ist im Recording-Kompatibilitätspfad nicht verfügbar.'));
      }
      return startAt(target);
    }

    function play() {
      const video = currentVideo();
      if (!video || destroyed || stopped) return Promise.resolve(false);
      const request = video.play();
      updateControls();
      return request && typeof request.then === 'function'
        ? request.then(function () { return true; })
        : Promise.resolve(true);
    }

    function pause() {
      const video = currentVideo();
      if (!video || destroyed || stopped) return false;
      try { video.pause(); } catch (error) { return false; }
      updateControls();
      publishLifecycle('pause', {state: 'paused', sessionId: activeSessionId});
      return true;
    }

    function stop() {
      if (destroyed || stopped || !inner) return Promise.resolve(false);
      stoppedPosition = position();
      stoppedDuration = durationSeconds;
      stoppedResumeSupported = Boolean(resumeSupported);
      clearIndexStatusEvents();
      publishLifecycle('stop-requested', {state: 'stopping', sessionId: activeSessionId});
      if (typeof inner.destroy === 'function') inner.destroy();
      started = false;
      stopped = true;
      activeSessionId = '';
      notice.textContent = stoppedResumeSupported
        ? 'Wiedergabe gestoppt · ab ' + formatTime(stoppedPosition) + ' fortsetzen oder von vorn.'
        : 'Wiedergabe gestoppt · Wiedergabe von vorn möglich.';
      updateControls();
      publishLifecycle('stopped', {state: 'stopped', sessionId: null});
      return Promise.resolve(true);
    }

    function selectAudioTrack(audioTrackId) {
      const targetTrackId = safeAudioTrackId(audioTrackId);
      if (!targetTrackId) {
        return Promise.reject(new Error('Ungültige normalisierte Tonspur-ID.'));
      }
      if (destroyed || stopped || !started || audioSelectionInFlight || !resumeSupported) {
        return Promise.reject(new Error('Tonspurwechsel ist für diesen HLS-Wiedergabestand nicht verfügbar.'));
      }
      if (targetTrackId === preferredAudioTrackId) {
        return Promise.resolve(activeSessionId);
      }

      const currentState = state();
      const targetPosition = position();
      const wasPaused = currentState === 'paused';
      if ((currentState !== 'playing' && currentState !== 'paused') || targetPosition < 0) {
        return Promise.reject(new Error('Tonspurwechsel benötigt aktive Recording-Wiedergabe.'));
      }

      const previousTrackId = preferredAudioTrackId;
      audioSelectionInFlight = true;
      publishLifecycle('session-replacing', {state: 'replacing', sessionId: activeSessionId});
      return Promise.resolve(stop()).then(function (stoppedCleanly) {
        if (stoppedCleanly === false || state() !== 'stopped') {
          throw new Error('Der bisherige HLS-Stream konnte nicht sauber gestoppt werden.');
        }
        preferredAudioTrackId = targetTrackId;
        if (targetPosition > 0) return resume(targetPosition);
        return startAt(0);
      }).then(function (sessionId) {
        if (!safeSessionId(sessionId)) {
          throw new Error('Die HLS-Replacement-MediaSession wurde nicht gestartet.');
        }
        if (wasPaused && !pause()) {
          throw new Error('Pause-Zustand konnte nach dem Tonspurwechsel nicht erhalten werden.');
        }
        audioSelectionInFlight = false;
        return sessionId;
      }).catch(function (error) {
        preferredAudioTrackId = previousTrackId;
        audioSelectionInFlight = false;
        throw error;
      });
    }

    function unsupportedSeek() {
      return Promise.reject(new Error('Zeit-Sprung ist im Recording-Kompatibilitätspfad nicht verfügbar.'));
    }

    function pageHide() {
      if (destroyed) return;
      clearIndexStatusEvents();
      publishLifecycle('page-teardown', {state: 'stopping', sessionId: activeSessionId});
    }

    function destroy() {
      if (destroyed) return;
      destroyed = true;
      clearIndexStatusEvents();
      if (typeof global.removeEventListener === 'function') {
        global.removeEventListener('pagehide', pageHide);
      }
      if (inner && typeof inner.destroy === 'function') inner.destroy();
      started = false;
      updateControls();
      publishLifecycle('destroyed', {state: 'destroyed', sessionId: null});
      if (lifecycle) lifecycle.clear();
    }

    function state() {
      if (destroyed) return 'destroyed';
      if (stopped) return 'stopped';
      if (!started) return 'idle';
      const video = currentVideo();
      return video && video.paused ? 'paused' : 'playing';
    }

    playPauseButton.addEventListener('click', function () {
      const video = currentVideo();
      if (!video || stopped) return;
      if (video.paused) play().catch(function () {});
      else pause();
    });
    stopButton.addEventListener('click', function () { stop().catch(function () {}); });
    if (typeof global.addEventListener === 'function') {
      global.addEventListener('pagehide', pageHide);
    }

    if (!mountInner(0)) return null;
    updateControls();

    const playback = Object.freeze({
      element: host,
      start: start,
      startAtAbsolute: startAt,
      resume: resume,
      canResume: function () { return stopped ? stoppedResumeSupported : resumeSupported; },
      play: play,
      pause: pause,
      stop: stop,
      destroy: destroy,
      position: position,
      duration: duration,
      state: state,
      snapshot: lifecycleSnapshot,
      subscribe: subscribeLifecycle,
      selectAudioTrack: selectAudioTrack,
      canSelectAudioTrack: function () {
        return !destroyed && !stopped && started && !audioSelectionInFlight && resumeSupported;
      },
      seekAbsolute: unsupportedSeek,
      seekRelative: unsupportedSeek,
      sessionId: function () {
        return inner && typeof inner.sessionId === 'function' ? inner.sessionId() : activeSessionId;
      },
      relinquishForReplacement: function () {
        clearIndexStatusEvents();
        publishLifecycle('relinquishing', {state: 'replacing', sessionId: activeSessionId});
        if (inner && typeof inner.relinquishForReplacement === 'function') {
          return Promise.resolve(inner.relinquishForReplacement()).then(function (sessionId) {
            destroyed = true;
            if (typeof global.removeEventListener === 'function') {
              global.removeEventListener('pagehide', pageHide);
            }
            publishLifecycle('relinquished', {state: 'destroyed', sessionId: null});
            if (lifecycle) lifecycle.clear();
            return sessionId;
          });
        }
        destroy();
        return Promise.resolve('');
      }
    });
    host.__vdrSuiteRecordingFallbackOwner = playback;
    return playback;
  }

  function decoratePlayback(value) {
    const source = value && typeof value === 'object' ? value : {};
    if (typeof source.createPanel !== 'function' || source.__vdrSuiteFallbackControlsDecorated === true) return source;
    const decorated = {};
    Object.keys(source).forEach(function (key) { decorated[key] = source[key]; });
    const factory = source.createPanel;
    decorated.createPanel = function (recording, backendId) {
      const playback = decoratePanel(factory, recording, backendId);
      bindRestartChoice(playback);
      return playback;
    };
    decorated.__vdrSuiteFallbackControlsDecorated = true;
    return Object.freeze(decorated);
  }

  Object.defineProperty(global, 'VdrSuiteRecordings2Playback', {
    configurable: descriptor.configurable !== false,
    enumerable: descriptor.enumerable !== false,
    get: function () { return descriptor.get.call(global); },
    set: function (value) { descriptor.set.call(global, decoratePlayback(value)); }
  });

  global[marker] = true;
  global.VdrSuiteRecordingFallbackControls = Object.freeze({
    __test: Object.freeze({formatTime: formatTime, safeAudioTrackId: safeAudioTrackId})
  });
}(window));