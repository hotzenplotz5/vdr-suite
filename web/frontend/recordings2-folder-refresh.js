// Canonical recording-folder reads, projection and background refresh lifecycle.
(function (global) {
  'use strict';
  function create(options) {
    const state = options.getState;
    let timer = null;
    let busy = null;
    let retry = false;
    let source = null, disconnected = false;
    let pending = false, measurement = null;
    let lastSequence = 0;
    let connectionSequence = 0;
    function notifyRecordingMarksChanged(reason) {
      if (typeof options.onRecordingMarksChanged === 'function') options.onRecordingMarksChanged(reason);
    }
    function invalidatePresentation(resync) {
      pending = true;
      if (state().selectedRecording) {
        if (resync) notifyRecordingMarksChanged('resync');
        if (typeof options.onRecordingPresentationChanged === 'function') options.onRecordingPresentationChanged();
      }
      schedule();
    }
    function subscribe() {
      const client = options.shared.clientApi();
      if (source || !client || typeof client.createClientLiveUpdateSource !== 'function') return;
      source = client.createClientLiveUpdateSource();
      if (!source) return;
      const currentSource = source;
      source.onopen = function () {
        if (source !== currentSource || !state().active) return;
        connectionSequence = 0;
        // Healthy reconnects replay their cursor; recover unresolved reads only.
        const value = state();
        if (disconnected && (retry || value.error || !value.data || value.data.cacheReady === false)) schedule(0);
        if (disconnected && value.selectedRecording) notifyRecordingMarksChanged('reconnect');
        disconnected = false;
      };
      source.addEventListener('update', function (event) {
        if (source !== currentSource || !state().active) return;
        let data;
        try { data = JSON.parse(event.data); } catch (_) { return; }
        const sequence = Number(data && data.sequenceNumber);
        if (!Number.isSafeInteger(sequence) || sequence < 1) return;
        connectionSequence = Math.max(connectionSequence, sequence);
        if (sequence <= lastSequence) return;
        lastSequence = sequence;
        if (String(data.backendId || 'default') !== state().backendId ||
            !Array.isArray(data.changedDomains)) return;
        if (data.changedDomains.includes('recordingMarks')) notifyRecordingMarksChanged('marks');
        if (state().selectedRecording && data.changedDomains.includes('recordingCut')) notifyRecordingMarksChanged('cut');
        if (data.changedDomains.includes('recordings')) {
          if (state().selectedRecording) notifyRecordingMarksChanged('recordings');
          const probe = global.VdrSuiteArtworkProbe;
          if (!measurement && !state().selectedRecording && probe?.beginRecordingRefresh) measurement = probe.beginRecordingRefresh();
          invalidatePresentation(false);
        }
      });
      source.addEventListener('resync', function () {
        if (source !== currentSource || !state().active) return;
        lastSequence = connectionSequence = 0; invalidatePresentation(true);
      });
      source.onerror = function () {
        if (source !== currentSource || !state().active) return;
        disconnected = true;
        if (connectionSequence > 0 && connectionSequence < lastSequence) {
          lastSequence = connectionSequence; invalidatePresentation(true);
        }
      };
    }
    function requestFolder(path, offset, limit, backendId) {
      return options.fetchClientRecordingFolder({
        query: {
          backend: backendId || state().backendId,
          path: options.normalizePath(path),
          limit: limit === undefined ? options.pageSize : limit,
          offset: Math.max(0, options.number(offset, 0)),
          _: String(Date.now())
        },
        cache: 'no-store',
        credentials: 'same-origin'
      });
    }
    function signature(data) {
      return JSON.stringify([
        data.path, data.totalCount, data.recordingCount, data.cacheState, data.cacheReady,
        data.folders, data.recordings
      ]);
    }
    function updatePresentedFolderState() {
      const value = state();
      const folders = options.shared.folderList(value.data);
      value.recordings = value.serverRecordings.concat(value.promotedRecordings);
      value.data = Object.assign({}, value.data || {}, {
        folders: folders,
        folderCount: folders.length,
        recordingCount: value.serverRecordingCount + value.promotedRecordings.length,
        returnedCount: value.serverRecordings.length + value.promotedRecordings.length
      });
    }
    function sameRecordingIdentity(candidate, recording) {
      const candidateBackend = String(candidate.backendId || state().backendId || 'default');
      const recordingBackend = String(recording.backendId || state().backendId || 'default');
      if (candidateBackend !== recordingBackend) return false;
      const candidateNative = String(options.shared.first(candidate, ['backendNativeId', 'nativePath', 'path'], ''));
      const recordingNative = String(options.shared.first(recording, ['backendNativeId', 'nativePath', 'path'], ''));
      if (candidateNative || recordingNative) return Boolean(candidateNative && recordingNative && candidateNative === recordingNative);
      const candidateId = String(options.shared.first(candidate, ['recordingId', 'id', 'nativeId'], ''));
      const recordingId = String(options.shared.first(recording, ['recordingId', 'id', 'nativeId'], ''));
      return Boolean(candidateId && recordingId && candidateId === recordingId);
    }
    function forgetRecording(recording) {
      const value = state();
      const beforeServer = value.serverRecordings.length;
      const beforePromoted = value.promotedRecordings.length;
      value.serverRecordings = value.serverRecordings.filter(function (candidate) {
        return !sameRecordingIdentity(candidate, recording);
      });
      value.promotedRecordings = value.promotedRecordings.filter(function (candidate) {
        return !sameRecordingIdentity(candidate, recording);
      });
      const removedServer = beforeServer - value.serverRecordings.length;
      const removedPromoted = beforePromoted - value.promotedRecordings.length;
      if (removedServer > 0) {
        value.serverRecordingCount = Math.max(
          0, value.serverRecordingCount - removedServer
        );
      }
      if (value.data) {
        value.data = Object.assign({}, value.data, {
          recordings: options.shared.recordingList(value.data).filter(function (candidate) {
            return !sameRecordingIdentity(candidate, recording);
          })
        });
      }
      updatePresentedFolderState();
      return removedServer > 0 || removedPromoted > 0;
    }
    function resolveLeaves(data, guard) {
      const resolver = options.folderArtwork;
      if (!resolver || typeof resolver.resolveLeaves !== 'function') {
        return Promise.resolve();
      }
      const backendId = state().backendId;
      const current = () => state().backendId === backendId && (!guard || guard());
      return resolver.resolveLeaves(data, (path, offset) => requestFolder(path, offset, undefined, backendId), current).then(function (result) {
        if (!current()) return;
        const value = state();
        value.promotedRecordings = result && Array.isArray(result.recordings)
          ? options.normalizeRecordings(result.recordings) : [];
        value.data = Object.assign({}, value.data || {}, {
          folders: result && Array.isArray(result.folders)
            ? result.folders.slice() : options.shared.folderList(value.data).slice()
        });
        updatePresentedFolderState();
      });
    }
    function cancelTimer() {
      if (timer !== null) {
        global.clearTimeout(timer);
        timer = null;
      }
    }
    function stop() {
      cancelTimer();
      if (source) { source.close(); source = null; }
      lastSequence = connectionSequence = 0;
      pending = retry = disconnected = false;
      busy = measurement = null;
    }

    function schedule(delay) {
      cancelTimer();
      const value = state();
      if (!value.active) return;
      if (delay === 0) pending = true;
      subscribe();
      // Readback is owned by explicit refresh/visibility and SSE, not retry timers.
      if (blocked(value) || !pending) return;
      timer = global.setTimeout(function () { timer = null; refresh(); }, 0);
    }
    function blocked(value) {
      return busy || value.loading || value.loadingMore || value.selectedRecording ||
        (global.document && global.document.hidden);
    }
    function refresh() {
      const currentState = state();
      if (!currentState.active || blocked(currentState)) return;
      if (!currentState.data || currentState.error) {
        options.loadFolder(currentState.path || '');
        return;
      }
      const sequence = currentState.requestSequence;
      const backendId = currentState.backendId;
      const path = currentState.path;
      const limit = Math.max(options.pageSize, currentState.serverRecordings.length);
      const current = function () {
        const value = state();
        return value.active && sequence === value.requestSequence &&
          value.backendId === backendId && value.path === path &&
          !value.loading && !value.loadingMore && !value.selectedRecording &&
          !(global.document && global.document.hidden);
      };
      const request = {}, measure = measurement;
      measurement = null; busy = request;
      pending = retry = false;
      let applied = false;
      requestFolder(path, 0, limit, backendId)
        .then(function (data) {
          if (!current()) return null;
          if (!data || data.recordingFolder !== true ||
              options.normalizePath(data.path) !== path) {
            throw new Error('Der Server hat keinen gültigen Aufnahmeordner geliefert.');
          }
          if (signature(data) === state().serverSignature) return null;
          options.applyFolderData(data, false);
          applied = true;
          return resolveLeaves(data, current).then(function () {
            if (current()) { options.render(); if (measure) measure(current); }
          });
        })
        .catch(function (error) {
          if (!current()) return;
          retry = true;
          if (applied) { state().serverSignature = ''; options.render(); }
          if (global.console && typeof global.console.warn === 'function')
            global.console.warn('VDR-Suite recording folder refresh failed', error);
        })
        .finally(function () {
          if (busy !== request) return;
          if (!current()) { pending = true; if (applied) state().serverSignature = ''; }
          busy = null;
          schedule();
        });
    }

    return Object.freeze({requestFolder, signature, updatePresentedFolderState,
      sameRecordingIdentity, forgetRecording, resolveLeaves, stop, schedule, refresh});
  }

  global.VdrSuiteRecordings2FolderRefresh = Object.freeze({create});
}(window));
