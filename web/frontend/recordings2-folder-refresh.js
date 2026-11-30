// Canonical recording-folder reads, projection and background refresh lifecycle.
(function (global) {
  'use strict';
  function create(options) {
    const state = options.getState;
    let timer = null;
    let busy = null;
    let source = null;
    let pending = false, measurement = null;
    let lastSequence = 0;
    let connectionSequence = 0;

    function notifyRecordingMarksChanged() {
      if (typeof options.onRecordingMarksChanged === 'function') {
        options.onRecordingMarksChanged();
      }
    }

    function invalidatePresentation(resync) {
      pending = true;
      if (state().selectedRecording) {
        if (resync) notifyRecordingMarksChanged();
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
        // The shared stream replays its cursor or emits resync; open alone is not a change.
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
        if (data.changedDomains.includes('recordingMarks')) {
          notifyRecordingMarksChanged();
        }
        if (!data.changedDomains.includes('recordings')) return;
        const probe = global.VdrSuiteArtworkProbe;
        if (!measurement && !state().selectedRecording && probe?.beginRecordingRefresh) measurement = probe.beginRecordingRefresh();
        invalidatePresentation(false);
      });
      source.addEventListener('resync', function () {
        if (source !== currentSource || !state().active) return;
        lastSequence = connectionSequence = 0; invalidatePresentation(true);
      });
      source.onerror = function () {
        if (source !== currentSource || !state().active) return;
        if (connectionSequence > 0 && connectionSequence < lastSequence) {
          lastSequence = connectionSequence; invalidatePresentation(true);
        }
      };
    }

    const {requestFolder, applyFolderData, selectRecording} =
      global.VdrSuiteRecordings2FolderPage.create(options, {signature, updatePresentedFolderState, schedule});

    function signature(data) {
      return JSON.stringify([
        data.path, data.folderId, data.breadcrumbs, data.folderCount, data.cardCount,
        data.totalCount, data.recordingCount, data.cacheState, data.cacheReady,
        data.folders, data.recordings
      ]);
    }

    function updatePresentedFolderState() {
      const value = state();
      const folders = options.shared.folderList(value.data);
      value.recordings = value.serverRecordings.concat(value.promotedRecordings);
      value.data = Object.assign({}, value.data || {}, {
        folders: folders,
        folderCount: value.data && value.data.publicFolder === true ? value.data.folderCount : folders.length,
        recordingCount: value.serverRecordingCount + value.promotedRecordings.length,
        returnedCount: value.serverRecordings.length + value.promotedRecordings.length
      });
    }

    function sameRecordingIdentity(candidate, recording) {
      const candidateBackend = String(candidate.backendId || state().backendId || 'default');
      const recordingBackend = String(recording.backendId || state().backendId || 'default');
      if (candidateBackend !== recordingBackend) return false;
      if (typeof options.shared.publicRecordingId === 'function') {
        const a = options.shared.publicRecordingId(candidate), b = options.shared.publicRecordingId(recording);
        if (a && b) return a === b;
      }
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
      if (data && data.publicFolder === true) return Promise.resolve();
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
      lastSequence = 0;
      connectionSequence = 0;
      pending = false;
      busy = measurement = null;
    }

    function schedule(delay) {
      cancelTimer();
      if (!state().active) return;
      subscribe();
      // SSE hints and explicit lifecycle reads only; no periodic requests.
      if (delay !== undefined) pending = true;
      if (!pending || busy || state().loading || state().loadingMore ||
          state().selectedRecording || (global.document && global.document.hidden)) return;
      timer = global.setTimeout(function () { timer = null; refresh(); }, 0);
    }

    function refresh() {
      const currentState = state();
      if (!currentState.active) return;
      if (busy || currentState.loading || currentState.loadingMore ||
          currentState.selectedRecording || (global.document && global.document.hidden)) {
        pending = true;
        return;
      }
      if (!currentState.data || currentState.error) {
        options.loadFolder(currentState.folderId !== null && currentState.folderId !== undefined
          ? {folderId:currentState.folderId, legacyPath:currentState.legacyFolderPath} : currentState.path || '');
        return;
      }
      const sequence = currentState.requestSequence;
      const backendId = currentState.backendId;
      const path = currentState.path;
      const folderId = currentState.folderId;
      const opaque = currentState.data.publicFolder === true;
      const target = opaque ? {folderId, legacyPath:currentState.legacyFolderPath} : path;
      const limit = Math.max(options.pageSize, opaque ? currentState.data.nextOffset : currentState.serverRecordings.length);
      const current = function () {
        const value = state();
        return value.active && sequence === value.requestSequence &&
          value.backendId === backendId && value.path === path && value.folderId === folderId &&
          !value.loading && !value.loadingMore && !value.selectedRecording &&
          !(global.document && global.document.hidden);
      };
      const request = {}, measure = measurement;
      measurement = null; busy = request;
      pending = false;
      let applied = false;
      requestFolder(target, 0, limit, backendId)
        .then(function (data) {
          if (!current()) return null;
          if (!data || data.recordingFolder !== true ||
              (opaque ? data.publicFolder !== true || data.folderId !== folderId :
                data.publicFolder !== true && options.normalizePath(data.path) !== path)) {
            throw new Error('Der Server hat keinen gültigen Aufnahmeordner geliefert.');
          }
          if (signature(data) === state().serverSignature) return null;
          applyFolderData(data, false);
          applied = true;
          return resolveLeaves(data, current).then(function () {
            if (current()) { options.render(); if (measure) measure(current); }
          });
        })
        .catch(function (error) {
          // Keep the usable folder; retry on the next SSE hint or explicit read.
          if (current() && applied) {
            state().serverSignature = '';
            options.render();
          }
          if (current() && global.console && typeof global.console.warn === 'function') {
            global.console.warn('VDR-Suite recording folder refresh failed', error);
          }
        })
        .finally(function () {
          if (busy !== request) return;
          if (!current()) { pending = true; if (applied) state().serverSignature = ''; }
          busy = null;
          if (state().active) schedule();
        });
    }

    return Object.freeze({requestFolder, signature, applyFolderData, selectRecording, updatePresentedFolderState,
      sameRecordingIdentity, forgetRecording, resolveLeaves, stop, schedule, refresh});
  }

  global.VdrSuiteRecordings2FolderRefresh = Object.freeze({create});
}(window));
