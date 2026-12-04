(function (global) {
  'use strict';

  const playbackDescriptor = Object.getOwnPropertyDescriptor(global, 'VdrSuiteRecordings2Playback');
  if (!playbackDescriptor || typeof playbackDescriptor.get !== 'function' || typeof playbackDescriptor.set !== 'function') {
    return;
  }

  const RESUME_READY_DEADLINE_MS = 30000;
  const PUBLIC_PROGRESS_ENDPOINT = '/api/v1/browser/recording-playback-sessions/progress';
  const PUBLIC_ACTIVITY_ENDPOINT = '/api/v1/browser/recording-playback-sessions/activity';
  const pending = {backendId: '', recordingId: '', positionSeconds: 0, autoStart: false};
  let operationCounter = 0;
  let historyOperationCounter = 0;
  let mutationQueue = Promise.resolve();
  let historyMutationQueue = Promise.resolve();

  function text(value) { return value == null ? '' : String(value); }
  function recordingId(recording) { return text(recording && (recording.id || recording.recordingId)); }
  function canonicalId(id) {
    return /^rec_[0-9a-f]{32}$/.test(text(id));
  }
  function persistenceRecordingId(recording, backendId) {
    if (recording && recording.backendId && recording.backendId !== backendId) return '';
    const shared = global.VdrSuiteRecordings2Shared;
    const canonical = shared && typeof shared.publicRecordingId === 'function'
      ? shared.publicRecordingId(recording, backendId) : recordingId(recording);
    return canonicalId(canonical) ? canonical : '';
  }
  function nextOperationId(prefix) {
    operationCounter += 1;
    return 'cw-' + prefix + '-' + Date.now().toString(36) + '-' + operationCounter.toString(36);
  }
  function nextHistoryOperationId(prefix) {
    historyOperationCounter += 1;
    return 'rw-' + prefix + '-' + Date.now().toString(36) + '-' + historyOperationCounter.toString(36);
  }
  function csrfHeaders() {
    const session = global.VdrSuiteBrowserSession;
    if (!session || typeof session.csrfHeaders !== 'function') return {};
    const headers = session.csrfHeaders();
    return headers && typeof headers === 'object' ? headers : {};
  }
  function postTo(endpoint, body, errorText) {
    if (!body || !canonicalId(body.recordingId)) return Promise.reject(new Error(errorText));
    const fetcher = global.fetch || fetch;
    return fetcher(endpoint, {
      method: 'POST',
      credentials: 'same-origin',
      headers: Object.assign({'Content-Type': 'application/json'}, csrfHeaders()),
      body: JSON.stringify(body)
    }).then(function (response) {
      if (!response || !response.ok) throw new Error(errorText);
      return true;
    });
  }
  function post(body) {
    return postTo(PUBLIC_PROGRESS_ENDPOINT, body, 'continue watching sync failed');
  }
  function postHistory(body) {
    return postTo(PUBLIC_ACTIVITY_ENDPOINT, body, 'recently watched sync failed');
  }

  // Browser and Device checkpoints must share the SQLite CAS fence. Acquire
  // the baseline once for this playback owner, not immediately before every
  // position update (that would let a stale session overwrite a newer TV).
  function loadRevision(state, backendId, currentRecordingId) {
    if (!canonicalId(currentRecordingId)) return Promise.resolve(null);
    if (state.loading) return state.loading;
    const fetcher = global.fetch || fetch;
    state.loading = fetcher(PUBLIC_PROGRESS_ENDPOINT, {
      method: 'POST',
      credentials: 'same-origin',
      headers: Object.assign({'Content-Type': 'application/json'}, csrfHeaders()),
      body: JSON.stringify({
        operation: 'revision', backendId, recordingId: currentRecordingId
      })
    }).then(function (response) {
      if (!response || !response.ok || typeof response.json !== 'function') {
        throw new Error('Resume revision unavailable');
      }
      return response.json();
    }).then(function (data) {
      if (!data || !Number.isSafeInteger(data.revision) || data.revision < 0) {
        throw new Error('Invalid resume revision');
      }
      state.revision = data.revision;
      return data.revision;
    }).catch(function () {
      state.blocked = true;
      return null;
    });
    return state.loading;
  }

  function enqueueVersioned(body, state) {
    if (!body || !canonicalId(body.recordingId)) return Promise.resolve(false);
    const operation = mutationQueue.catch(function () {}).then(function () {
      return loadRevision(state, body.backendId, body.recordingId);
    }).then(function () {
      if (state.blocked || !Number.isSafeInteger(state.revision)) return false;
      const fetcher = global.fetch || fetch;
      const request = Object.assign({}, body, {expectedRevision: state.revision});
      return fetcher(PUBLIC_PROGRESS_ENDPOINT, {
        method: 'POST', credentials: 'same-origin',
        headers: Object.assign({'Content-Type': 'application/json'}, csrfHeaders()),
        body: JSON.stringify(request)
      }).then(function (response) {
        if (!response || response.status === 409) {
          // Never take a new revision and silently resubmit a stale position.
          state.blocked = true;
          return false;
        }
        if (!response.ok || typeof response.json !== 'function') {
          state.blocked = true;
          return false;
        }
        return response.json().then(function (data) {
          if (!data || data.ok !== true ||
              !Number.isSafeInteger(data.revision) ||
              data.revision !== state.revision + 1 &&
              data.revision !== state.revision) {
            state.blocked = true;
            return false;
          }
          state.revision = data.revision;
          return true;
        }, function () {
          state.blocked = true;
          return false;
        });
      }, function () {
        state.blocked = true;
        return false;
      });
    });
    mutationQueue = operation.catch(function () {});
    return operation;
  }

  function enqueue(body) {
    const operation = mutationQueue.catch(function () {}).then(function () { return post(body); });
    mutationQueue = operation.catch(function () {});
    return operation;
  }
  function enqueueHistory(body) {
    const operation = historyMutationQueue.catch(function () {}).then(function () { return postHistory(body); });
    historyMutationQueue = operation.catch(function () {});
    return operation;
  }
  function flushPending() {
    return Promise.all([
      mutationQueue.catch(function () {}),
      historyMutationQueue.catch(function () {})
    ]).then(function () { return true; });
  }
  function clearCurrent(backendId, currentRecordingId, expectedRevision) {
    const id = text(currentRecordingId);
    if (!canonicalId(id)) return Promise.resolve(false);
    const pinned = expectedRevision !== undefined;
    if (pinned && (!Number.isSafeInteger(expectedRevision) || expectedRevision < 0)) {
      return Promise.resolve(false);
    }
    const scope = text(backendId) || 'default';
    // Home passes the revision of the displayed card. Do not rebase it on a
    // newer Device write just before clearing.
    const state = {
      revision: pinned ? expectedRevision : null,
      loading: pinned ? Promise.resolve(expectedRevision) : null,
      blocked: false
    };
    return enqueueVersioned({
      operation: 'clear', backendId: scope,
      recordingId: id, operationId: nextOperationId('clear')
    }, state).then(function (success) { return success === true; }, function () { return false; });
  }
  function rememberOpen(recording, options) {
    const settings = options && typeof options === 'object' ? options : {};
    if (settings.continueWatching !== true || settings.autoStartPlayback !== true) return;
    pending.backendId = text(recording && recording.backendId) || 'default';
    pending.recordingId = recordingId(recording);
    pending.positionSeconds = Math.max(0, Math.floor(Number(settings.playbackStartPositionSeconds) || 0));
    pending.autoStart = Boolean(pending.recordingId);
  }

  let cachedRecordingsSource = null;
  let cachedRecordingsDecorated = null;
  function decorateRecordings2(value) {
    if (!value || typeof value.openRecording !== 'function' || value.__vdrSuiteContinueWatchingOpenDecorated) return value;
    if (value === cachedRecordingsSource && cachedRecordingsDecorated) return cachedRecordingsDecorated;
    const copy = {};
    Object.keys(value).forEach(function (key) { copy[key] = value[key]; });
    const open = value.openRecording;
    copy.openRecording = function (recording, options) {
      rememberOpen(recording, options);
      return open.call(value, recording, options);
    };
    copy.__vdrSuiteContinueWatchingOpenDecorated = true;
    cachedRecordingsSource = value;
    cachedRecordingsDecorated = Object.freeze(copy);
    return cachedRecordingsDecorated;
  }

  const recordingsDescriptor = Object.getOwnPropertyDescriptor(global, 'VdrSuiteRecordings2') || {
    configurable: true,
    enumerable: true,
    value: global.VdrSuiteRecordings2
  };
  let recordingsValue = recordingsDescriptor.get ? null : recordingsDescriptor.value;
  Object.defineProperty(global, 'VdrSuiteRecordings2', {
    configurable: recordingsDescriptor.configurable !== false,
    enumerable: recordingsDescriptor.enumerable !== false,
    get: function () {
      const value = recordingsDescriptor.get ? recordingsDescriptor.get.call(global) : recordingsValue;
      return decorateRecordings2(value);
    },
    set: function (value) {
      cachedRecordingsSource = null;
      cachedRecordingsDecorated = null;
      if (recordingsDescriptor.set) recordingsDescriptor.set.call(global, value);
      else recordingsValue = value;
    }
  });

  function ownerState(owner) {
    if (!owner || typeof owner.state !== 'function') return '';
    try { return text(owner.state()); } catch (error) { return ''; }
  }

  function waitForResumeReady(owner) {
    if (!owner || typeof owner.canResume !== 'function') return Promise.resolve(true);
    function stopped(snapshot) {
      const state = ownerState(owner);
      return ['stopped', 'destroyed', 'relinquished'].includes(state) ||
        Boolean(snapshot && ['stopped', 'destroyed', 'relinquished'].includes(snapshot.state)) ||
        Boolean(snapshot && ['destroyed', 'relinquished', 'page-teardown'].includes(snapshot.transition));
    }
    function ready() {
      try { return owner.canResume() === true; } catch (error) { return false; }
    }
    if (stopped()) return Promise.reject(new Error('Canonical Recording owner stopped before resume became ready.'));
    if (ready()) return Promise.resolve(true);
    if (typeof owner.subscribe !== 'function' || typeof global.setTimeout !== 'function') {
      return Promise.reject(new Error('Canonical Recording resume readiness events are unavailable.'));
    }
    return new Promise(function (resolve, reject) {
      let settled = false, unsubscribe = null, deadline = null;
      function finish(error) {
        if (settled) return;
        settled = true;
        if (deadline !== null && typeof global.clearTimeout === 'function') global.clearTimeout(deadline);
        if (typeof unsubscribe === 'function') unsubscribe();
        if (error) reject(error); else resolve(true);
      }
      deadline = global.setTimeout(function () {
        finish(new Error('Canonical Recording resume did not become ready in time.'));
      }, RESUME_READY_DEADLINE_MS);
      try {
        unsubscribe = owner.subscribe(function (snapshot) {
          if (stopped(snapshot)) {
            finish(new Error('Canonical Recording owner stopped before resume became ready.'));
          } else if (ready()) finish(null);
        });
        // Canonical subscribe delivers its current snapshot synchronously.
        if (settled && typeof unsubscribe === 'function') unsubscribe();
      } catch (error) { finish(error); }
    });
  }

  function startAtAbsolute(owner, positionSeconds) {
    const target = Math.max(0, Math.floor(Number(positionSeconds) || 0));
    if (!owner) return Promise.reject(new Error('Canonical Recording owner is unavailable.'));
    if (target === 0) {
      if (typeof owner.start !== 'function') return Promise.reject(new Error('Canonical Recording start is unavailable.'));
      return Promise.resolve(owner.start());
    }
    if (typeof owner.startAtAbsolute === 'function') return Promise.resolve(owner.startAtAbsolute(target));
    if (typeof owner.start === 'function' && typeof owner.seekAbsolute === 'function' &&
        typeof owner.play === 'function') {
      // Progressive-fMP4 cannot start at an absolute position on session CREATE.
      // Prepare without autoplay, seek through the existing owner, then play.
      // Otherwise the browser briefly renders the first frames from zero.
      return Promise.resolve(owner.start({autoPlay: false})).then(function (sessionId) {
        if (!sessionId) throw new Error('Canonical Recording session did not start.');
        return waitForResumeReady(owner);
      }).then(function () {
        return owner.seekAbsolute(target);
      }).then(function (seeked) {
        if (seeked !== true) throw new Error('Canonical Recording resume seek failed.');
        return owner.play();
      }).then(function (played) {
        if (played === false) throw new Error('Canonical Recording resume playback failed.');
        return true;
      });
    }
    return Promise.reject(new Error('Canonical Recording absolute start is unavailable.'));
  }

  function decorateOwner(owner, recording, backendId) {
    if (!owner || owner.__vdrSuiteContinueWatchingOwner) return owner;
    if (typeof owner.snapshot !== 'function' || typeof owner.subscribe !== 'function') return owner;

    let sampleTimer = null;
    let disposed = false;
    let latestSnapshot = owner.snapshot();
    let lastPosition = -1;
    let lastHistoryPosition = -1;
    let historyObserved = false;
    let historyStartTimer = null;
    let unsubscribeLifecycle = null;
    let mediaObserver = null;
    const boundMedia = [];
    const revisionState = {revision: null, loading: null, blocked: false};
    // Do not emit a progress read for a prewarmed session that has not
    // entered actual playback; acquire the baseline on active admission.

    function snapshotActive(snapshot) {
      const state = snapshot && text(snapshot.state);
      return Boolean(snapshot && snapshot.sessionId) &&
        state !== 'idle' && state !== 'starting' &&
        state !== 'stopped' && state !== 'destroyed' && state !== 'relinquished';
    }
    function canResume() {
      return typeof owner.canResume === 'function' && owner.canResume() === true;
    }
    function readPosition() {
      return typeof owner.position === 'function'
        ? Math.max(0, Math.floor(Number(owner.position()) || 0)) : 0;
    }
    function readDuration() {
      return typeof owner.duration === 'function'
        ? Math.max(0, Math.floor(Number(owner.duration()) || 0)) : 0;
    }
    function syncProgress(forceClear, allowInactive) {
      if (disposed && !forceClear) return Promise.resolve(false);
      if (!forceClear && !allowInactive && !snapshotActive(latestSnapshot)) return Promise.resolve(false);
      const id = persistenceRecordingId(recording, backendId);
      if (!id) return Promise.resolve(false);
      const position = readPosition();
      const duration = readDuration();
      const complete = forceClear || (duration > 0 && position >= duration);
      if (!complete && (!position || !canResume() || position === lastPosition)) return Promise.resolve(false);
      // Notify Home promptly on the first observed playback checkpoint and
      // final pause/stop. Routine five-second samples remain persisted but
      // do not each inflate the finite SSE event history.
      const notifyLive = lastPosition < 0 || allowInactive === true;
      lastPosition = position;
      return enqueueVersioned(complete ? {
        operation: 'clear', backendId, recordingId: id, operationId: nextOperationId('clear')
      } : {
        operation: 'progress', backendId, recordingId: id, positionSeconds: position,
        resumeSupported: true, notifyLive: notifyLive, operationId: nextOperationId('progress')
      }, revisionState).then(function (success) { return success === true; }, function () { return false; });
    }
    function syncHistory(ended, allowInactive) {
      if (disposed && !ended) return Promise.resolve(false);
      if (!ended && !allowInactive && !snapshotActive(latestSnapshot)) return Promise.resolve(false);
      const id = persistenceRecordingId(recording, backendId);
      if (!id) return Promise.resolve(false);
      const positionKnown = typeof owner.position === 'function';
      const position = readPosition();
      if (!ended && positionKnown && historyObserved && position === lastHistoryPosition) return Promise.resolve(false);
      if (!ended && !positionKnown && historyObserved) return Promise.resolve(false);
      historyObserved = true;
      lastHistoryPosition = position;
      const resumeSupportKnown = typeof owner.canResume === 'function';
      let resumeSupported = false;
      if (resumeSupportKnown) {
        try { resumeSupported = owner.canResume() === true; } catch (error) {}
      }
      const body = {
        operation: 'activity', backendId, recordingId: id,
        resumeSupportKnown, resumeSupported, ended: ended === true,
        operationId: nextHistoryOperationId(ended ? 'ended' : 'activity')
      };
      if (positionKnown) body.positionSeconds = position;
      return enqueueHistory(body).then(function () { return true; }, function () { return false; });
    }
    function stopSampling() {
      if (sampleTimer !== null && typeof global.clearTimeout === 'function') global.clearTimeout(sampleTimer);
      sampleTimer = null;
    }
    function stopHistoryStart() {
      if (historyStartTimer !== null && typeof global.clearTimeout === 'function') global.clearTimeout(historyStartTimer);
      historyStartTimer = null;
    }
    function sample() {
      sampleTimer = null;
      if (disposed || !snapshotActive(latestSnapshot)) return;
      Promise.all([syncProgress(false, false), syncHistory(false, false)]).then(function () {
        if (!disposed && snapshotActive(latestSnapshot) && typeof global.setTimeout === 'function') {
          sampleTimer = global.setTimeout(sample, 5000);
        }
      });
    }
    function ensureSampling() {
      if (sampleTimer === null && !disposed && snapshotActive(latestSnapshot) && typeof global.setTimeout === 'function') {
        sampleTimer = global.setTimeout(sample, 5000);
      }
    }
    function ensureInitialHistory() {
      if (historyObserved || historyStartTimer !== null || disposed || !snapshotActive(latestSnapshot) ||
          typeof global.setTimeout !== 'function') return;
      historyStartTimer = global.setTimeout(function () {
        historyStartTimer = null;
        syncHistory(false, false);
      }, 0);
    }
    function bindEnded() {
      const root = owner.element;
      if (!root || typeof root.querySelectorAll !== 'function') return;
      const media = root.querySelectorAll('video, audio');
      Array.prototype.forEach.call(media || [], function (element) {
        if (!element || boundMedia.indexOf(element) >= 0 || typeof element.addEventListener !== 'function') return;
        boundMedia.push(element);
        element.addEventListener('ended', function () {
          stopSampling();
          stopHistoryStart();
          // A media transport may reach EOF before the full Recording does.
          // Preserve resumable truth unless completion is actually observed.
          const duration = readDuration();
          const position = readPosition();
          const prematureEnd = duration > 0 && position < duration;
          syncProgress(!prematureEnd, true);
          syncHistory(!prematureEnd, true);
        });
      });
      if (mediaObserver || typeof global.MutationObserver !== 'function') return;
      mediaObserver = new global.MutationObserver(bindEnded);
      mediaObserver.observe(root, {childList: true, subtree: true});
    }
    function disposeTracking() {
      if (disposed) return;
      disposed = true;
      stopSampling();
      stopHistoryStart();
      if (mediaObserver && typeof mediaObserver.disconnect === 'function') mediaObserver.disconnect();
      mediaObserver = null;
      if (unsubscribeLifecycle) unsubscribeLifecycle();
      unsubscribeLifecycle = null;
    }
    function lifecycleChanged(snapshot) {
      const previous = latestSnapshot;
      const wasActive = snapshotActive(previous);
      latestSnapshot = snapshot || {};
      const active = snapshotActive(latestSnapshot);
      bindEnded();

      if (wasActive && !active) {
        stopHistoryStart();
        syncProgress(false, true);
        if (historyObserved) syncHistory(false, true);
      }
      if (active) {
        loadRevision(revisionState, backendId, persistenceRecordingId(recording, backendId));
        ensureInitialHistory();
        ensureSampling();
      } else stopSampling();

      const transition = text(latestSnapshot.transition);
      if (transition === 'destroyed' || transition === 'relinquished') disposeTracking();
    }

    const decorated = {};
    Object.keys(owner).forEach(function (key) { decorated[key] = owner[key]; });
    decorated.startAtAbsolute = function (positionSeconds) { return startAtAbsolute(owner, positionSeconds); };
    decorated.__vdrSuiteContinueWatchingOwner = true;
    const result = Object.freeze(decorated);

    bindEnded();
    unsubscribeLifecycle = owner.subscribe(lifecycleChanged);

    if (pending.autoStart && pending.backendId === backendId && pending.recordingId === recordingId(recording)) {
      const position = pending.positionSeconds;
      pending.autoStart = false;
      if (typeof global.setTimeout === 'function') {
        global.setTimeout(function () {
          const panel = result.element;
          const root = panel && typeof panel.closest === 'function'
            ? panel.closest('.recordings2-detail') : null;
          const hero = global.VdrSuiteRecordings2HeroDetail;
          // A failed or still-unmounted Hero is NOT permission to play
          // invisibly behind Details. Never start until the Player is visible.
          if (!root || root.isConnected === false || !hero ||
              typeof hero.enterPlaybackMode !== 'function' ||
              hero.enterPlaybackMode(root) !== true) {
            if (global.console && typeof global.console.error === 'function') {
              global.console.error('Continue Watching: sichtbare Player-Ansicht nicht verfügbar');
            }
            return;
          }
          result.startAtAbsolute(position).catch(function (error) {
            if (global.console && typeof global.console.error === 'function') {
              global.console.error('Continue Watching: Fortsetzen fehlgeschlagen', error);
            }
          });
        }, 0);
      }
    }
    return result;
  }

  let cachedPlaybackSource = null;
  let cachedPlaybackDecorated = null;
  function decoratePlayback(value) {
    const source = value && typeof value === 'object' ? value : {};
    if (source === cachedPlaybackSource && cachedPlaybackDecorated) return cachedPlaybackDecorated;
    if (typeof source.createPanel !== 'function' || source.__vdrSuiteContinueWatchingDecorated) {
      cachedPlaybackSource = source;
      cachedPlaybackDecorated = source;
      return source;
    }
    const decorated = {};
    Object.keys(source).forEach(function (key) { decorated[key] = source[key]; });
    const factory = source.createPanel;
    decorated.createPanel = function (recording, backendId) {
      return decorateOwner(factory.apply(source, arguments), recording, backendId);
    };
    decorated.__vdrSuiteContinueWatchingDecorated = true;
    cachedPlaybackSource = source;
    cachedPlaybackDecorated = Object.freeze(decorated);
    return cachedPlaybackDecorated;
  }

  Object.defineProperty(global, 'VdrSuiteRecordings2Playback', {
    configurable: playbackDescriptor.configurable !== false,
    enumerable: playbackDescriptor.enumerable !== false,
    get: function () { return decoratePlayback(playbackDescriptor.get.call(global)); },
    set: function (value) {
      cachedPlaybackSource = null;
      cachedPlaybackDecorated = null;
      playbackDescriptor.set.call(global, value);
    }
  });

  global.VdrSuiteContinueWatchingSync = Object.freeze({
    clear: clearCurrent,
    flush: flushPending,
    __test: Object.freeze({
      startAtAbsolute,
      waitForResumeReady,
      rememberOpen,
      decorateOwner,
      post,
      postHistory,
      enqueue,
      enqueueVersioned,
      loadRevision,
      enqueueHistory,
      flushPending,
      clearCurrent
    })
  });
}(window));
