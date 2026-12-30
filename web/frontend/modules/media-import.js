(function (global) {
  'use strict';

  // Media Tools is a view of Core-owned capabilities and Operations, never a job queue.
  const activeAttempts = Object.create(null);
  // Keep an uncertain operation pinned to its original source, not to the
  // entire backend media browser. No unknown command is re-dispatched.
  const unresolvedAttempts = Object.create(null);
  const activeBatches = Object.create(null);
  // Browser-session HISTORY of a Core 'succeeded' recording readback, keyed
  // by the operation's source ID. A pinned inventory ID may survive a file
  // replacement: do not claim a newly scanned file is the verified original.
  // No source mutation, media identity or durable ledger follows from it.
  const confirmedImports = Object.create(null);
  // Latest Core-confirmed outcome per backend, during this authenticated
  // browser session. Display receipt only; never treat it as source identity.
  const completedOperations = Object.create(null);
  // Keep titles for Core-confirmed import receipts while this browser session
  // is open, even if a source cleanup removes the file from the next scan.
  const recentImportLabels = Object.create(null);
  // Last successfully verified source inventory per backend, memory-only
  // within the current authenticated browser session. Never persisted.
  const lastGoodSourceInventories = Object.create(null);
  // Keep successful read-only technical checks when the Media Import view is
  // unmounted. Source IDs include path/device/inode/size/mtime, and every
  // refreshed inventory reconciles this cache against those exact IDs.
  // Core/Agent still revalidate sources for any actual import or deletion.
  const checkedPreviewsByBackend = Object.create(null);
  // A Core-confirmed delete can precede the Agent's next published inventory.
  // Hide ONLY that confirmed source while the older read-only snapshot catches up.
  // Presentation-only; never grants or denies a server-side action.
  const confirmedDeletedSources = Object.create(null);
  // Avoid repeated automatic duplicate operations for a single source observation.
  const automaticDuplicates = Object.create(null);
  const MAX_IMPORT_FILMS = 100;
  const BACKGROUND_PREVIEW_WAIT_MS = 56000;
  // Sort human-readable labels naturally (S01E02 before S01E10);
  // opaque source IDs remain the authoritative selection identities.
  const sourceCollator = new Intl.Collator('de', {numeric: true, sensitivity: 'base'});
  // Presentation only: source IDs, paths and native NFO/write targets remain
  // byte-for-byte unchanged. No provider request or metadata assignment.
  function readableMediaTitle(value) {
    if (typeof value !== 'string' || !value.trim()) return 'Film';
    const tidy = function (part) {
      return part.trim().replace(/_+$/, '')
        .replace(/^(?:DE|EN|FR|ES|IT|PT)\s*-\s*/i, '')
        .replace(/_+\s+/g, ': ')
        .replace(/_+/g, ' ')
        .replace(/\s+/g, ' ').trim();
    };
    const raw = value.trim().replace(/\.(?:mkv|mp4|ts|avi|mov|webm|m4v|php)$/i, '');
    // An opaque backend token is NOT a filename; never prettify it into a
    // fictional movie title. Keep source identity readable in diagnostics.
    if (/(?:^|\s)(?:source|scan)_[A-Za-z0-9_-]{8,}(?=$|\s)/.test(raw)) return raw;
    const episode = /^(.+?)\s+-\s+(S\d{1,2}E\d{1,3})\s+-\s+(.+)$/i.exec(raw);
    if (episode) {
      const prefix = episode[1] + ' - ' + episode[2] + ' - ';
      const subtitle = episode[3].startsWith(prefix)
        ? episode[3].slice(prefix.length) : episode[3];
      const series = tidy(episode[1]);
      const name = tidy(subtitle);
      if (series && name)
        return series + ' · ' + episode[2].toUpperCase() + ' · ' + name;
    }
    return tidy(raw) || 'Film';
  }

  // Display only: source IDs must never masquerade as film titles.
  function readableImportLabel(value) {
    if (typeof value !== 'string' || !value.trim() ||
        value.length > 240 || /[\r\n\x00-\x1f\x7f]/.test(value) ||
        /^(?:scan|source)_[A-Za-z0-9_-]{8,}$/.test(value.trim())) return '';
    return readableMediaTitle(value);
  }

  function compareSources(left, right) {
    return sourceCollator.compare(left.folder || '', right.folder || '') ||
      sourceCollator.compare(left.label || '', right.label || '') ||
      sourceCollator.compare(left.sourceId, right.sourceId);
  }
  let owner = 0;
  let current = null;
  let client = null;

  function publicClient() {
    if (!client) {
      const factory = global.VdrSuitePublicV1Client;
      if (!factory || typeof factory.createClient !== 'function') {
        throw new Error('Public API v1 ist nicht verfügbar.');
      }
      client = factory.createClient({
        baseUrl: global.location && global.location.origin ? global.location.origin : '',
        credentials: 'same-origin'
      });
    }
    return client;
  }

  function readOptions(backendId) {
    return {backendId: backendId, credentials: 'same-origin', cache: 'no-store'};
  }

  // Advisory observation for the shell tab; NEVER an import/delete gate.
  // Core alone authorizes an explicitly confirmed action on its POST route.
  function readCapabilityState(backendId) {
    return publicClient().getMediaImportCapability(readOptions(backendId))
      .then(function (result) {
        const valid = result && result.backendId === backendId &&
          result.capability === 'addons.media.import';
        return {
          available: Boolean(valid && result.available === true),
          explicitlyDisabled: Boolean(valid && result.explicitlyDisabled === true)
        };
      });
  }

  function checkCapability(backendId) {
    return readCapabilityState(backendId).then(function (state) {
      return state.available;
    });
  }

  function makeKey() {
    if (!global.crypto || typeof global.crypto.getRandomValues !== 'function') {
      throw new Error('Sichere Zufallsquelle für Idempotency-Key nicht verfügbar.');
    }
    const bytes = new Uint8Array(16);
    global.crypto.getRandomValues(bytes);
    return 'media-import-' + Array.from(bytes, function (byte) {
      return byte.toString(16).padStart(2, '0');
    }).join('');
  }

  function makeBatchId() {
    return 'mb1_' + makeKey().slice('media-import-'.length);
  }

  function element(tag, className, text) {
    const node = global.document.createElement(tag);
    if (className) node.className = className;
    if (text !== undefined) node.textContent = text;
    return node;
  }

  function isCurrent(view) {
    return current === view && view.owner === owner;
  }

  function report(view, message, error) {
    if (!isCurrent(view)) return;
    view.message.textContent = message;
    view.message.className = error ? 'status error' : 'status';
  }

  function clearSelectedPreviewWait(view) {
    if (view.previewTimer !== null) global.clearTimeout(view.previewTimer);
    view.previewTimer = null;
    view.previewWake = null;
    view.selectedPreviewPending = false;
    const resolve = view.selectedPreviewResolve;
    view.selectedPreviewResolve = null;
    view.selectedPreviewSettled = null;
    if (resolve) resolve();
  }

  // Pending preview readers wait for a backend event or a terminal
  // deadline. The deadline never schedules a GET or starts another check.
  function cancelPreviewWait(view, slot) {
    if (view[slot]) view[slot].finish(false);
  }

  function waitForPreviewChange(view, slot, revision, deadline, valid) {
    if (!valid() || Date.now() >= deadline) return Promise.resolve(false);
    if (view.previewEventRevision !== revision) return Promise.resolve(true);
    cancelPreviewWait(view, slot);
    return new Promise(function (resolve) {
      let timer = null;
      const wait = {
        finish: function (changed) {
          if (view[slot] !== wait) return;
          view[slot] = null;
          if (timer !== null) global.clearTimeout(timer);
          resolve(changed && valid());
        }
      };
      view[slot] = wait;
      timer = global.setTimeout(function () { wait.finish(false); },
        Math.max(0, deadline - Date.now()));
    });
  }

  function cancelMetadataPreview(view) {
    const request = view.metadataPreviewOwner;
    view.metadataPreviewOwner = null;
    cancelPreviewWait(view, 'metadataPreviewWait');
    if (request) request.resolve();
  }

  function signalPreviewChange(view) {
    if (!isCurrent(view)) return;
    ++view.previewEventRevision;
    const wake = view.previewWake;
    if (wake) wake();
    if (view.batchPreviewWait) view.batchPreviewWait.finish(true);
    if (view.metadataPreviewWait) view.metadataPreviewWait.finish(true);
    if (view.backgroundPreviewWait) view.backgroundPreviewWait.finish(true);
    resumeBackgroundChecks(view);
  }

  function closeSourceEvents(view) {
    if (view.sourceEventSource &&
        typeof view.sourceEventSource.close === 'function')
      view.sourceEventSource.close();
    view.sourceEventSource = null;
    view.sourceRefreshPending = false;
  }

  // Agent inventory changes already flow through the existing Core/SSE
  // transport. One event invalidates this backend's read-only source list;
  // the event contains no filenames, paths or untrusted selectable IDs.
  // On resync/reconnect read the canonical list once, never poll for it.
  function queueSourceRefresh(view) {
    if (!isCurrent(view)) return;
    if (global.document && global.document.visibilityState === 'hidden') {
      view.sourceRefreshPending = true;
      return;
    }
    if (view.sourceRefreshBusy) {
      view.sourceRefreshPending = true;
      return;
    }
    if (view.batch || view.submitting ||
        (view.attempt && !mayBrowseDuringOperation(view))) {
      view.sourceRefreshPending = true;
      return;
    }
    view.sourceRefreshBusy = true;
    view.sourceRefreshPending = false;
    return Promise.resolve(loadSources(view, true)).catch(function () {
      // A failed read leaves the last valid inventory visible. Reconnect or
      // another genuine change can retry without any scheduled GET.
    }).finally(function () {
      if (!isCurrent(view)) return;
      view.sourceRefreshBusy = false;
      if (view.sourceRefreshPending) queueSourceRefresh(view);
    });
  }

  function ensureSourceEvents(view) {
    if (!isCurrent(view) || view.sourceEventSource) return;
    const api = global.VdrSuiteClientApi;
    const source = api &&
      typeof api.createClientLiveUpdateSource === 'function'
      ? api.createClientLiveUpdateSource() : null;
    if (!source) return;
    view.sourceEventSource = source;
    source.onopen = function () {
      if (!isCurrent(view) || view.sourceEventSource !== source) return;
      if (view.sourceEventsOpened) {
        queueSourceRefresh(view);
        refreshUnresolvedImports(view);
      }
      view.sourceEventsOpened = true;
      signalPreviewChange(view);
    };
    source.addEventListener('update', function (event) {
      if (!isCurrent(view) || view.sourceEventSource !== source) return;
      let data;
      try { data = JSON.parse(event.data); } catch (_) { return; }
      if (!data || data.backendId !== view.backendId ||
          !Array.isArray(data.changedDomains)) return;
      if (data.changedDomains.includes('mediaImportSources'))
        queueSourceRefresh(view);
      if (data.changedDomains.includes('mediaImportPreview'))
        signalPreviewChange(view);
      // Cache completion publishes recordings only after native reconciliation.
      // Reuse this existing backend-scoped SSE, not a second poller or job.
      if (data.changedDomains.includes('recordings'))
        refreshUnresolvedImports(view);
    });
    source.addEventListener('resync', function () {
      if (isCurrent(view) && view.sourceEventSource === source) {
        queueSourceRefresh(view);
        signalPreviewChange(view);
        refreshUnresolvedImports(view);
      }
    });
  }

  function closeOperationEvents(view) {
    if (view.operationEventSource &&
        typeof view.operationEventSource.close === 'function')
      view.operationEventSource.close();
    view.operationEventSource = null;
    view.operationEventId = '';
    view.operationReadQueued = false;
  }

  // SSE is a continuous push connection; only an event or reconnect reads
  // the existing Core Operation. Never schedule a status GET.
  function ensureOperationEvents(view) {
    if (!isCurrent(view) || !view.attempt || !view.attempt.operationId) return;
    const operationId = view.attempt.operationId;
    if (view.operationEventSource && view.operationEventId === operationId) return;
    closeOperationEvents(view);
    const client = global.VdrSuiteClientApi;
    const source = client && typeof client.createClientOperationUpdateSource ===
      'function' ? client.createClientOperationUpdateSource(operationId) : null;
    if (!source) {
      view.operationDetail.textContent =
        'Automatische Ereignismeldung nicht verfügbar. ' +
        'Der bestehende Auftrag läuft unabhängig vom Browser weiter.';
      return;
    }
    view.operationEventSource = source;
    view.operationEventId = operationId;
    source.onopen = function () {
      if (isCurrent(view) && view.attempt &&
          view.attempt.operationId === operationId &&
          view.operationEventSource === source)
        void readOperation(view);
    };
    source.addEventListener('operation', function (event) {
      if (!isCurrent(view) || view.operationEventSource !== source ||
          !view.attempt || view.attempt.operationId !== operationId) return;
      let payload;
      try { payload = JSON.parse(event.data); } catch (_) { return; }
      if (payload && payload.operationId === operationId)
        void readOperation(view);
    });
    source.addEventListener('resync', function () {
      if (isCurrent(view) && view.operationEventSource === source &&
          view.attempt && view.attempt.operationId === operationId)
        void readOperation(view);
    });
  }

  // Browser restart loses activeAttempts. Rejoin this actor's existing
  // durable Core Operation with SSE; never submit a replacement job.
  // Browser restart loses activeAttempts, not the durable actor-owned Core
  // Operation. A succeeded import may still have pending source cleanup.
  function restoreDurableAttempt(view) {
    if (!isCurrent(view) || view.attempt) return Promise.resolve();
    const api = publicClient();
    if (typeof api.getRecentMediaImports !== 'function') return Promise.resolve();
    function reattach(item) {
      if (!isCurrent(view) || view.attempt) return;
      const attempt = {
        sourceId: item.sourceId,
        sourceLabel: readableImportLabel(item.title) ||
          readableImportLabel(view.sourceTitles[item.sourceId]) || item.sourceId,
        videoDecision: item.videoDecision,
        historicalRetryOf: item.historicalRetryOf || '',
        key: '', operationId: item.operationId, state: item.state,
        startedAt: Number.isFinite(item.requestedAt) && item.requestedAt > 0
          ? item.requestedAt * 1000 : Date.now(),
        pending: false, metadataSelection: null, frozenMetadata: '',
        metadataStarted: false, metadataFeedback: '', recovered: true
      };
      activeAttempts[view.backendId] = attempt;
      view.attempt = attempt;
      showAttempt(view);
    }
    function showCompleted(item, sourceCleanup) {
      if (!isCurrent(view) || view.attempt) return;
      const extra = typeof sourceCleanup === 'string'
        ? cleanupLabel(sourceCleanup) : '';
      const message = (isRecordingImport(item) ? 'Letzter Media-Import: ' :
        item.videoDecision === 'duplicate' ? 'Dubletten-Markierung: ' : 'Letzte Dateiaktion: ') +
        operationLabel(item.state, item.videoDecision) +
        (extra ? ' ' + extra : '');
      completedOperations[view.backendId] = message;
      view.completedNotice.textContent = message;
      const technical = element('details', 'media-import-completed-technical');
      technical.appendChild(element('summary', '', 'Auftragskennung'));
      technical.appendChild(element('span', 'media-import-completed-operation-id',
        item.operationId));
      view.completedNotice.appendChild(technical);
      view.completedNotice.classList.toggle('is-failed', item.state !== 'succeeded');
      if (!isRecordingImport(item))
        appendReceiptCheck(view, view.completedNotice, item,
          readableImportLabel(item.title) || item.sourceId);
      view.completedNotice.hidden = false;
    }

    function rejoinDurableBatch(items) {
      const groups = new Map();
      items.forEach(function (item) {
        if (typeof item.batchId !== 'string' ||
            !/^mb1_[0-9a-f]{32}$/.test(item.batchId) ||
            !Number.isSafeInteger(item.batchIndex) ||
            item.batchIndex < 0 || item.batchIndex >= MAX_IMPORT_FILMS) return;
        if (!groups.has(item.batchId)) groups.set(item.batchId, []);
        groups.get(item.batchId).push(item);
      });
      const candidates = Array.from(groups.entries()).sort(function (a, b) {
        return (Math.max.apply(null, b[1].map(x => x.requestedAt)) -
          Math.max.apply(null, a[1].map(x => x.requestedAt)));
      });
      for (const entry of candidates) {
        const ordered = entry[1].sort(function (a, b) {
          return a.batchIndex - b.batchIndex;
        });
        if (!ordered.length || ordered[0].batchIndex !== 0 ||
            ordered.some(function (item, index) {
              return item.batchIndex !== index;
            })) continue;
        const nextIndex = ordered.findIndex(function (item) {
          return item.state !== 'succeeded';
        });
        if (nextIndex < 0) continue;
        const blocked = ordered.slice(0, nextIndex + 1).find(function (item) {
          return terminalState(item.state) && item.state !== 'succeeded';
        });
        if (blocked) {
          view.completedNotice.textContent =
            'Sammelimport nach ' + nextIndex +
            ' bestätigten Aufnahmen angehalten: ' + blocked.state +
            '. Keine Quelldatei erneut importiert.';
          view.completedNotice.hidden = false;
          return true;
        }
        const currentItem = ordered[nextIndex];
        const review = {rows: ordered.map(function (item) {
          return {sourceId: item.sourceId,
            title: readableImportLabel(item.title) ||
              readableImportLabel(view.sourceTitles[item.sourceId]) ||
              'Filmname nicht mehr verfügbar',
            state: item.state === 'succeeded' ? 'succeeded' :
              item.state === 'accepted' || item.state === 'queued'
                ? 'queued' : 'running'};
        })};
        const operations = ordered.map(function (item) {
          return {sourceId: item.sourceId, operationId: item.operationId,
            state: item.state};
        });
        const batch = {durable: true, id: entry[0], kind: 'import',
          remaining: ordered.slice(nextIndex).map(function (item) {
            return item.sourceId;
          }), total: ordered.length, completed: nextIndex,
          waiting: currentItem.operationId, operations: operations,
          review: review};
        activeBatches[view.backendId] = batch;
        view.batch = batch;
        view.batchReview = review;
        view.batchStopButton.hidden = true;
        reattach(currentItem);
        return true;
      }
      return false;
    }
    return api.getRecentMediaImports(readOptions(view.backendId))
      .then(function (response) {
        if (!isCurrent(view) || view.attempt) return;
        // Public-v1 collection GET returns its JSON document directly.
        // Unlike revisioned getOperation(), it has no {data} wrapper.
        const items = response && response.items;
        if (!Array.isArray(items)) return;
        const valid = items.filter(function (item) {
          return item && item.backendId === view.backendId &&
            typeof item.operationId === 'string' &&
            /^op_[A-Za-z0-9_-]+$/.test(item.operationId) &&
            typeof item.sourceId === 'string' &&
            /^[A-Za-z0-9_-]{16,64}$/.test(item.sourceId) &&
            typeof item.state === 'string' &&
            ['','local','desktop','skip','release','duplicate',
              'delete_duplicate'].includes(item.videoDecision);
        });
        if (!valid.length) return;
        view.recentImportRecords = valid;
        renderRecentImportResults(view);
        // An old outcome_unknown is durable but NOT a running job. Keep
        // its exact Operation ID available for a GET-only status check, and
        // lock just its source. It must not take over the import preview or
        // hide a newer, genuinely running operation after browser restart.
        valid.filter(function (item) {
          return item.state === 'outcome_unknown';
        }).forEach(function (item) {
          const key = unresolvedKey(view, item.sourceId);
          // An uncertain deletion (or marker) must not be hidden behind an
          // uncertain import of the same source: it keeps delete locked.
          const known = unresolvedAttempts[key];
          if (known && !(isRecordingImport(known) && !isRecordingImport(item)))
            return;
          unresolvedAttempts[key] = {
            sourceId: item.sourceId,
            sourceLabel: readableImportLabel(item.title) ||
          readableImportLabel(view.sourceTitles[item.sourceId]) || item.sourceId,
            videoDecision: item.videoDecision,
            key: '', operationId: item.operationId,
            state: item.state, recovered: true
          };
        });
        renderUnresolvedAttempts(view);
        updatePreview(view);
        if (rejoinDurableBatch(valid)) return;
        const running = valid.find(function (item) {
          return ['accepted','queued','dispatching',
            'executed_unverified'].includes(item.state);
        });
        if (running) {
          reattach(running);
          return;
        }
        // Old unconfirmed operations do not eclipse the latest completed
        // operation, including any sourceCleanup that is still pending.
        const completed = valid.find(function (item) {
          return terminalState(item.state);
        });
        if (!completed) return;
        return api.getOperation({
          operationId: completed.operationId,
          credentials: 'same-origin', cache: 'no-store'
        }).then(function (observed) {
          if (!isCurrent(view) || view.attempt) return;
          const item = observed && observed.data;
          if (!item || item.operationId !== completed.operationId ||
              item.backendId !== view.backendId) return;
          if (item.state === 'succeeded' && item.sourceCleanup === 'pending') {
            reattach(completed); // Follow the later cleanup SSE hint.
          } else {
            showCompleted(completed, item.sourceCleanup);
          }
        }, function () {
          // The durable listing still shows a historical state without
          // inventing cleanup success; never send a recovery POST.
          showCompleted(completed, '');
        });
      }).catch(function (error) {
        if (isCurrent(view) && !view.attempt)
          view.operationDetail.textContent =
            'Frühere Importaufträge derzeit nicht abrufbar: ' +
            operationError(error);
      });
  }

  function deactivate() {
    ++owner;
    if (current) {
      closeSourceEvents(current);
      closeOperationEvents(current);
      clearSelectedPreviewWait(current);
      cancelMetadataPreview(current);
      cancelPreviewWait(current, 'batchPreviewWait');
      suspendBackgroundPreview(current);
      if (current.backgroundTimer !== null) global.clearTimeout(current.backgroundTimer);
      current.backgroundTimer = null;
      ++current.backgroundGeneration;
      ++current.previewGeneration;
      resetOnline(current);
      ++current.reviewGeneration;
      if (current.resumeStatusOnVisibility &&
          typeof global.document.removeEventListener === 'function')
        global.document.removeEventListener(
          'visibilitychange', current.resumeStatusOnVisibility);
    }
    current = null;
  }

  function clearSession() {
    deactivate();
    Object.keys(activeAttempts).forEach(function (id) {
      delete activeAttempts[id];
    });
    Object.keys(unresolvedAttempts).forEach(function (id) {
      delete unresolvedAttempts[id];
    });
    Object.keys(activeBatches).forEach(function (id) {
      delete activeBatches[id];
    });
    Object.keys(automaticDuplicates).forEach(function (id) {
      delete automaticDuplicates[id];
    });
    Object.keys(confirmedImports).forEach(function (id) {
      delete confirmedImports[id];
    });
    Object.keys(completedOperations).forEach(function (id) {
      delete completedOperations[id];
    });
    Object.keys(recentImportLabels).forEach(function (id) {
      delete recentImportLabels[id];
    });
    Object.keys(lastGoodSourceInventories).forEach(function (id) {
      delete lastGoodSourceInventories[id];
    });
    Object.keys(checkedPreviewsByBackend).forEach(function (id) {
      delete checkedPreviewsByBackend[id];
    });
    Object.keys(confirmedDeletedSources).forEach(function (id) {
      delete confirmedDeletedSources[id];
    });
  }

  function markerSuffix(item) {
    if (!item || typeof item.label !== 'string') return '';
    const match = /\.(pc_encode|skipped|duplicate)$/i.exec(item.label);
    return match ? match[1].toLowerCase() : '';
  }

  // Rectools-compatible PC handoff: the unmarked PC output and the parked
  // .pc_encode file remain separate source IDs. This is a read-only name/folder
  // hint, never a media identity, import approval or cleanup instruction.
  // The backend owns codec checks and the Core owns VDR recording readback.
  function pcEncodeCandidates(view, marked) {
    if (markerSuffix(marked) !== 'pc_encode') return [];
    const expected = marked.label.slice(0, -'.pc_encode'.length);
    return view.allOrdinary.filter(function (item) {
      return item.folder === marked.folder && item.label === expected;
    });
  }

  function parkedPcEncodeMatches(view, candidate) {
    if (!candidate) return [];
    return view.allMarked.filter(function (marked) {
      return markerSuffix(marked) === 'pc_encode' &&
        marked.folder === candidate.folder &&
        marked.label.slice(0, -'.pc_encode'.length) === candidate.label;
    });
  }

  function possiblePcReturn(view, candidate) {
    const parked = parkedPcEncodeMatches(view, candidate);
    // Two returned file extensions or two parked originals are ambiguous.
    // No arbitrary "first matching file" association is ever made.
    return parked.length === 1 && pcEncodeCandidates(view, parked[0]).length === 1
      ? parked[0] : null;
  }

  function confirmedImport(view, sourceId) {
    return confirmedImports[view.backendId + '|' + sourceId] || null;
  }

  function operationLabel(state, decision) {
    const marker = decision === 'desktop' || decision === 'skip' ||
      decision === 'duplicate' || decision === 'release' ||
      decision === 'delete_duplicate';
    const labels = {
      accepted: 'Angenommen – Ausführung noch nicht bestätigt.',
      queued: 'Wartet auf den Start.',
      dispatching: marker ? 'Dateiaktion läuft.' :
        'Import läuft.',
      executed_unverified: marker
        ? 'Dateimarkierung ausgeführt – Bestätigung steht noch aus.'
        : 'Datei verarbeitet – die Aufnahme wird noch überprüft.',
      succeeded: decision === 'delete_duplicate'
        ? 'Doppelte Quelldatei gelöscht – VDR-Aufnahme bleibt erhalten.'
        : decision === 'desktop'
        ? 'Für PC/HandBrake markiert – Dateimarkierung vom Core bestätigt, keine VDR-Aufnahme.'
        : decision === 'skip'
          ? 'Übersprungen – Dateimarkierung vom Core bestätigt, keine VDR-Aufnahme.'
          : decision === 'duplicate'
            ? 'Als Duplikat markiert (.duplicate) – keine neue VDR-Aufnahme.'
          : decision === 'release'
            ? 'Datei ausdrücklich freigegeben – vom Core bestätigt, noch nicht importiert.'
            : 'Importiert – neue VDR-Aufnahme wurde unabhängig bestätigt.',
      rejected: 'Abgelehnt.',
      conflict: 'Konflikt, keine bestätigte Ausführung.',
      failed_before_dispatch: 'Vor der Ausführung fehlgeschlagen.',
      failed_verified: 'Fehlgeschlagen (bestätigt).',
      cancelled: 'Abgebrochen.',
      outcome_unknown: 'Ergebnis ungewiss – nicht erneut als neuen Import starten.'
    };
    return Object.prototype.hasOwnProperty.call(labels, state)
      ? labels[state] : 'Status unbekannt – bitte Status prüfen.';
  }

  // Only Core-owned, journal-backed Operation results may assert cleanup.
  function cleanupLabel(status) {
    const labels = {
      pending: 'Ob die Originaldatei entfernt wurde, wird noch geprüft.',
      removed: 'Importierte Quelldatei erfolgreich entfernt.',
      already_absent: 'Importierte Quelldatei bereits nicht mehr vorhanden.',
      not_performed: 'Die Originaldatei wurde nicht automatisch entfernt.',
      failed: 'Quellenbereinigung fehlgeschlagen; die VDR-Aufnahme bleibt bestätigt.',
      outcome_unknown: 'Quellenbereinigung nach Agent-Unterbrechung unbestätigt; Original prüfen, keine automatische Wiederholung.'
    };
    return Object.prototype.hasOwnProperty.call(labels, status)
      ? labels[status] : '';
  }

  // A single mutation or an uncertain durable import batch does not own
  // read-only film navigation. Keep the durable batch and its SSE owner intact.
  function mayBrowseDuringOperation(view) {
    return Boolean(view && view.attempt && (!view.batch ||
      (view.batch.durable && view.batch.kind === 'import' &&
        view.attempt.state === 'outcome_unknown' && !view.submitting)));
  }

  // An unknown Core outcome must not lock unrelated read-only source browsing.
  // The pinned operation blocks its own source, not an independent review.
  function mayBrowseWithUnknownOutcome(view) {
    return Boolean(view && view.attempt && view.attempt.operationId &&
      view.attempt.state === 'outcome_unknown' && !view.batch && !view.submitting);
  }

  function enableOperationBrowsing(view) {
    if (!mayBrowseDuringOperation(view)) return;
    // The original operation stays pinned until a different source is chosen.
    view.operationBrowsingEnabled = true;
    view.select.disabled = view.sources.length === 0;
    view.reloadButton.disabled = false;
    view.searchInput.disabled = false;
    view.statusFilter.disabled = false;
    view.seasonFilter.disabled = false;
    view.startButton.disabled = true;
    refreshSelectionAvailability(view);
    if (!view.sources.length && !view.allMarked.length)
      void loadSources(view);
  }

  function unresolvedKey(view, sourceId) {
    return view.backendId + '|' + sourceId;
  }

  function sourceUnresolved(view, sourceId) {
    return Boolean(sourceId &&
      (unresolvedAttempts[unresolvedKey(view, sourceId)] ||
       (view.attempt && view.attempt.sourceId === sourceId &&
        view.attempt.state === 'outcome_unknown')));
  }

  // Core confirmed that this deletion ended without removing the source.
  // A new explicit click may submit again; Core revalidates it. Never automatic.
  function deleteFailedWithoutEffect(attempt) {
    return Boolean(attempt && attempt.videoDecision === 'delete_duplicate' &&
      ['failed_verified', 'failed_before_dispatch'].includes(attempt.state));
  }

  // Core verified that this import published nothing. Only a new explicit
  // click imports again; nothing is replayed automatically.
  function releaseFailedImport(view, sourceId) {
    const attempt = view.attempt;
    if (!attempt || !sourceId || attempt.sourceId !== sourceId ||
        !['', 'import', 'local'].includes(attempt.videoDecision || '') ||
        !['failed_verified', 'failed_before_dispatch'].includes(attempt.state) ||
        view.batch || view.reading) return false;
    if (activeAttempts[view.backendId] === attempt)
      delete activeAttempts[view.backendId];
    view.attempt = null;
    view.reads = 0;
    view.refreshButton.hidden = true;
    view.newButton.hidden = true;
    view.operationDetail.textContent = '';
    renderImportFeedback(view);
    updateOperationDiagnostics(view);
    return true;
  }

  function canRetryImport(view, sourceId) {
    const attempt = view.attempt;
    return Boolean(attempt && attempt.sourceId === sourceId &&
      ['', 'import', 'local'].includes(attempt.videoDecision || '') &&
      ['failed_verified', 'failed_before_dispatch'].includes(attempt.state) &&
      !view.batch);
  }

  function importActionWaitReason(view, sourceId) {
    if (sourceUnresolved(view, sourceId))
      return 'Ein früherer Auftrag für diesen Film ist noch ungeklärt.';
    if (view.batch) return 'Ein Sammelauftrag läuft noch.';
    if (view.submitting) return 'Eine Importanfrage wird gerade übermittelt.';
    if (view.attempt && !canRetryImport(view, sourceId))
      return view.attempt.sourceId === sourceId
        ? 'Der bestehende Auftrag wird im Vorgangsstatus angezeigt.'
        : 'Ein anderer Auftrag ist noch geöffnet. Sein Status wird im Vorgangsbereich angezeigt.';
    return '';
  }

  // Lock reason and the existing GET-only status read, next to the button.
  function importLockNotice(view, sourceId) {
    const notice = element('div', 'media-import-lock');
    notice.appendChild(element('p', 'media-import-lock-reason',
      'Der frühere Import für diese Datei ist noch ungeklärt. ' +
      'Andere Filme können unabhängig importiert werden. Bitte den vorhandenen Vorgang prüfen; ' +
      'eine kontrollierte Wiederholung wird angeboten, sobald Core sie zulässt.'));
    const check = element('button', 'media-import-lock-check',
      'Diesen Vorgang prüfen');
    check.type = 'button';
    check.addEventListener('click', function () {
      const key = unresolvedKey(view, sourceId);
      if (unresolvedAttempts[key])
        return readUnresolvedAttempt(view, key, unresolvedAttempts[key], true);
      return readOperation(view, true);
    });
    notice.appendChild(check);
    const attempt = view.attempt && view.attempt.sourceId === sourceId
      ? view.attempt : unresolvedAttempts[unresolvedKey(view, sourceId)];
    if (eligibleHistoricalReference(view, attempt) && !view.batch &&
        !view.submitting && !view.inspectingBatch &&
        (!view.attempt || view.attempt === attempt) &&
        view.allOrdinary.some(item => item.sourceId === sourceId && !item.recordingPresent)) {
      const retry = element('button', 'media-import-lock-retry', 'Import kontrolliert wiederholen');
      retry.type = 'button';
      retry.addEventListener('click', function () {
        if (!isCurrent(view) || !eligibleHistoricalReference(view, attempt) ||
            view.submitting || view.batch || (view.attempt && view.attempt !== attempt)) return;
        if (view.attempt === attempt) pinUnknownOnSourceChange(view, '');
        return startImport(view, false, 'import', false, attempt);
      });
      notice.appendChild(retry);
    }
    return notice;
  }

  // A failed or uncertain deletion is source-scoped. Do not disable every
  // other episode's cleanup button merely because view.attempt is populated.
  // The original source remains locked to its exact durable Operation.
  function duplicateDeleteUnresolved(view, sourceId) {
    if (!sourceUnresolved(view, sourceId)) return false;

    const pending = [
      unresolvedAttempts[unresolvedKey(view, sourceId)],
      view.attempt && view.attempt.sourceId === sourceId &&
        view.attempt.state === 'outcome_unknown' ? view.attempt : null
    ].filter(Boolean);

    const confirmedDuplicate = visibleDuplicateIds(view).includes(sourceId);

    return !confirmedDuplicate || !pending.length ||
      pending.some(function (item) {
        return !['', 'import', 'local'].includes(item.videoDecision);
      });
  }

  function deleteBlockReason(view, sourceId) {
    if (duplicateDeleteUnresolved(view, sourceId))
      return 'Löschen gesperrt: Die vorherige Dateiaktion für diese Quelle ist ' +
        'ungeklärt. Ihr Ergebnis muss über „Diesen Vorgang prüfen“ geklärt ' +
        'werden. Kein zweiter Löschauftrag.';
    if (view.submitting)
      return 'Löschen gesperrt: Eine Dateiaktion wird gerade übermittelt.';
    if (view.batch || view.inspectingBatch)
      return 'Löschen gesperrt: Eine Stapelprüfung läuft.';
    const attempt = view.attempt;
    if (!attempt) return '';
    if (attempt.state === 'outcome_unknown') return '';
    if (terminalState(attempt.state)) {
      // A verified import is no longer a same-source UI lock after its
      // automatic fresh inventory read. Core revalidates any later delete.
      if (deleteFailedWithoutEffect(attempt)) return '';
      if (attempt.sourceId === sourceId &&
          attempt.state === 'succeeded' &&
          (!attempt.videoDecision || attempt.videoDecision === 'local') &&
          attempt.sourceCleanup !== 'pending' &&
          attempt.inventoryRefreshCompleted) return '';
      return attempt.sourceId === sourceId
        ? 'Löschen gesperrt: Der Quellenabgleich nach dem Import läuft noch.'
        : '';
    }
    return 'Löschen gesperrt: Der vorherige Auftrag läuft noch.';
  }

  function updateInlineDeleteAvailability(view) {
    if (!view || !view.selectionRows) return;
    resumeBackgroundChecks(view);
    Array.from(view.selectionRows.children).forEach(function (row) {
      const rowId = row.dataset.sourceId;
      const rowDelete = Array.from(row.children).find(function (child) {
        return (child.className || '').includes('media-import-delete-duplicate-inline');
      });
      if (!rowDelete) return;
      const reason = deleteBlockReason(view, rowId);
      rowDelete.disabled = Boolean(reason);
      rowDelete.title = reason;
      const blocked = Array.from(row.children).find(function (child) {
        return (child.className || '').includes('media-import-delete-blocked');
      });
      if (blocked) {
        blocked.textContent = reason;
        blocked.hidden = !reason;
      }
    });
  }

  function prepareIndependentDelete(view, sourceId) {
    if (!isCurrent(view) || deleteBlockReason(view, sourceId)) return false;
    const attempt = view.attempt;
    if (attempt && attempt.state === 'outcome_unknown')
      // Pin it even for the same source: deleteBlockReason() already allowed
      // this deletion, and the old import stays recorded as unresolved.
      pinUnknownOnSourceChange(view, '');
    else if (attempt && terminalState(attempt.state) &&
             (attempt.sourceId !== sourceId ||
              deleteFailedWithoutEffect(attempt) ||
              (attempt.state === 'succeeded' &&
               (!attempt.videoDecision || attempt.videoDecision === 'local') &&
               attempt.inventoryRefreshCompleted &&
               attempt.sourceCleanup !== 'pending'))) {
      // Finished receipt remains visible in completedOperations. Releasing
      // the transient view is not a retry and never changes Core state.
      if (activeAttempts[view.backendId] === attempt)
        delete activeAttempts[view.backendId];
      view.attempt = null;
      view.reads = 0;
      view.refreshButton.hidden = true;
      view.newButton.hidden = true;
      view.operationDetail.textContent = '';
      renderImportFeedback(view);
      updateOperationDiagnostics(view);
    }
    return !view.attempt;
  }

  // An unknown result is still an existing Core Operation. The separate
  // status control performs GET only. A different, freshly verified source
  // must not inherit this source's mutation lock.
  function knownRecoveryTitle(view, attempt) {
    const source = view.allOrdinary.concat(view.allMarked).find(function (item) {
      return item.sourceId === attempt.sourceId;
    });
    const label = source && source.label ||
      view.sourceTitles[attempt.sourceId] ||
      (attempt.sourceLabel !== attempt.sourceId ? attempt.sourceLabel : '');
    // Recovery can have only an opaque source ID, not a movie title.
    if (!label || /(?:^|\s)(?:source|scan)_[A-Za-z0-9_-]{8,}(?=$|\s)/.test(label))
      return '';
    return readableMediaTitle(label);
  }

  // The historical Core ledger can retain an old source long after the
  // Agent's verified inventory stops listing that exact source identity.
  // Do not keep re-displaying its unrelated historical warning.
  function unresolvedInCurrentCatalog(view, attempt) {
    return view.allOrdinary.some(function (item) {
      return item.sourceId === attempt.sourceId;
    }) || view.allMarked.some(function (item) {
      return item.sourceId === attempt.sourceId;
    });
  }

  // Update the visible history from the same verified Core Operation GET
  // already used for progress/SSE. No second POST and no status polling.
  function rememberRecentImportResult(view, attempt, operation) {
    if (!isCurrent(view) || !attempt || !operation ||
        (attempt.videoDecision !== '' && attempt.videoDecision !== 'local'))
      return;
    const label = attempt.sourceLabel;
    if (typeof label === 'string' && label &&
        !/(?:^|\s)(?:source|scan)_[A-Za-z0-9_-]{8,}(?=$|\s)/.test(label))
      recentImportLabels[view.backendId + '|' + operation.operationId] = label;
    const records = view.recentImportRecords || [];
    const previous = records.find(function (item) {
      return item.operationId === operation.operationId;
    });
    const receipt = view.receiptChecks.get(operation.operationId);
    if (receipt && !receipt.pending && previous && previous.state !== operation.state)
      view.receiptChecks.delete(operation.operationId);
    const item = Object.assign({}, previous || {}, {
      operationId: operation.operationId,
      backendId: view.backendId,
      sourceId: attempt.sourceId,
      videoDecision: attempt.videoDecision,
      state: operation.state,
      failureCode: typeof operation.failureCode === 'string' ? operation.failureCode : '',
      requestedAt: previous && Number.isFinite(previous.requestedAt)
        ? previous.requestedAt : Math.floor(attempt.startedAt / 1000)
    });
    if (attempt.historicalRetryOf) item.historicalRetryOf = attempt.historicalRetryOf;
    view.recentImportRecords = [item].concat(records.filter(function (entry) {
      return entry.operationId !== item.operationId;
    }));
    renderRecentImportResults(view);
  }

  // Read a receipt by its own ID, independently of film selection. Never
  // reattach it as an active attempt or invoke the preview/submit paths.
  function appendReceiptCheck(view, parent, item, label) {
    const button = element('button', 'media-import-receipt-check', 'Vorgang prüfen');
    button.type = 'button';
    button.setAttribute('aria-label', 'Vorgang prüfen: ' + label + ' · ' + item.operationId);
    const details = element('pre', 'media-import-receipt-details');
    details.setAttribute('role', 'status');
    function render() {
      const check = view.receiptChecks.get(item.operationId);
      details.hidden = !check;
      details.textContent = check ? check.text : '';
      button.disabled = !!(check && check.pending);
    }
    button.addEventListener('click', async function () {
      if (!isCurrent(view) || button.disabled) return;
      const check = {pending: true, text: 'Status wird abgefragt …'};
      view.receiptChecks.set(item.operationId, check);
      render();
      const key = unresolvedKey(view, item.sourceId);
      const pinned = unresolvedAttempts[key];
      try {
        if (pinned && pinned.operationId === item.operationId && !view.unresolvedReading[key]) {
          // Reuse reconciliation so a confirmed result also releases its source.
          await readUnresolvedAttempt(view, key, pinned, true);
          if (!isCurrent(view)) return;
          check.text = operationDiagnosticText(view, pinned);
        } else {
          const response = await publicClient().getOperation({
            operationId: item.operationId, credentials: 'same-origin', cache: 'no-store'
          });
          if (!isCurrent(view)) return;
          const op = response && response.data;
          if (!op || op.operationId !== item.operationId ||
              op.backendId !== view.backendId || typeof op.state !== 'string' || !op.state)
            throw new Error('Ungültige Operationsantwort');
          const latest = view.recentImportRecords.find(function (record) {
            return record.operationId === item.operationId;
          });
          if (isRecordingImport(item) && latest !== item && latest && latest.state !== op.state) {
            check.text = 'Status inzwischen geändert. Bitte erneut prüfen.';
            return;
          }
          check.text = operationDiagnosticText(view, {
            operationId: item.operationId, videoDecision: item.videoDecision,
            sourceId: item.sourceId, sourceLabel: label, state: op.state,
            lastStatusRead: new Date().toLocaleTimeString('de-DE'),
            failureCode: op.failureCode, sourceCleanup: op.sourceCleanup
          });
          // A newer SSE read may already have replaced this exact snapshot.
          if (view.recentImportRecords.includes(item) && item.state !== op.state)
            rememberRecentImportResult(view, item, op);
        }
      } catch (error) {
        check.text = item.operationId + ' · ' + operationError(error);
      } finally {
        check.pending = false;
        if (isCurrent(view)) {
          render();
          if (isRecordingImport(item)) renderRecentImportResults(view);
        }
      }
    });
    render();
    parent.appendChild(button);
    parent.appendChild(details);
  }

  function renderRecentImportResults(view) {
    if (!isCurrent(view) || !view.recentResults) return;
    const imports = (view.recentImportRecords || []).filter(function (item) {
      return item && item.backendId === view.backendId &&
        (item.videoDecision === '' || item.videoDecision === 'local');
    }).sort(function (a, b) {
      return (b.requestedAt || 0) - (a.requestedAt || 0);
    }).slice(0, 20);
    view.recentResults.replaceChildren();
    view.recentResults.hidden = imports.length === 0;
    if (!imports.length) return;
    const confirmed = imports.filter(function (item) {
      return item.state === 'succeeded';
    }).length;
    const failed = imports.filter(function (item) {
      return ['rejected', 'conflict', 'failed_before_dispatch',
        'failed_verified', 'cancelled'].includes(item.state);
    }).length;
    const open = imports.length - confirmed - failed;
    view.recentResults.appendChild(element('summary', 'media-import-recent-summary',
      'Importprotokoll: ' + confirmed + ' bestätigt, ' + failed +
      ' ohne Erfolg, ' + open + ' offen (' + imports.length + ' Aufträge)'));
    view.recentResults.appendChild(element('p', 'media-import-recent-hint',
      'Zeigt die letzten gestarteten Einzelimporte, nicht nur geprüfte Filme.'));
    imports.forEach(function (item) {
      const source = view.allOrdinary.find(function (entry) {
        return entry.sourceId === item.sourceId;
      });
      const display = readableImportLabel(item.title) ||
        readableImportLabel(source && source.label) ||
        readableImportLabel(view.sourceTitles[item.sourceId]) ||
        readableImportLabel(recentImportLabels[
          view.backendId + '|' + item.operationId]) ||
        'Filmname nicht mehr verfügbar';
      const outcome = item.state === 'succeeded' ? 'VDR-Aufnahme bestätigt' :
        ['rejected','conflict','failed_before_dispatch','failed_verified',
          'cancelled'].includes(item.state) ? 'Nicht erfolgreich' :
        item.state === 'outcome_unknown' ? 'Ergebnis ungeklärt' :
        'Bestätigung ausstehend';
      const date = Number.isFinite(item.requestedAt) && item.requestedAt > 0
        ? new Date(item.requestedAt * 1000).toLocaleString('de-DE') + ' · '
        : '';
      const row = element('div', 'media-import-recent-row',
        date + display + ' – ' + outcome +
        (importFailureLabel(item.failureCode) ? ' · ' + importFailureLabel(item.failureCode) : ''));
      appendReceiptCheck(view, row, item, display);
      view.recentResults.appendChild(row);
    });
  }

  function isRecordingImport(attempt) {
    return attempt.videoDecision === '' || attempt.videoDecision === 'local';
  }

  function refreshUnresolvedImports(view) {
    if (!isCurrent(view)) return;
    Object.keys(unresolvedAttempts).forEach(function (key) {
      const attempt = unresolvedAttempts[key];
      if (key.startsWith(view.backendId + '|') && isRecordingImport(attempt))
        void readUnresolvedAttempt(view, key, attempt, false);
    });
  }

  // Explicit status checks and recording-change events share the same exact
  // actor/backend-scoped GET. A late event never resubmits the import.
  function readUnresolvedAttempt(view, key, attempt, manual) {
    if (!isCurrent(view) || unresolvedAttempts[key] !== attempt)
      return Promise.resolve();
    if (view.unresolvedReading[key]) {
      if (!manual) view.unresolvedReadQueued[key] = true;
      return Promise.resolve();
    }
    view.unresolvedReading[key] = true;
    return publicClient().getOperation({
      operationId: attempt.operationId,
      credentials: 'same-origin', cache: 'no-store'
    }).then(function (response) {
      if (!isCurrent(view) || unresolvedAttempts[key] !== attempt) return;
      const operation = response && response.data;
      if (!operation || operation.operationId !== attempt.operationId ||
          operation.backendId !== view.backendId ||
          typeof operation.state !== 'string')
        throw new Error('Ungültige Operationsantwort');
      attempt.state = operation.state;
      rememberRecentImportResult(view, attempt, operation);
      attempt.lastStatusRead = new Date().toLocaleTimeString('de-DE');
      attempt.lastStatusError = '';
      attempt.sourceCleanup = typeof operation.sourceCleanup === 'string'
        ? operation.sourceCleanup : '';
      attempt.failureCode = typeof operation.failureCode === 'string'
        ? operation.failureCode : '';
      if (terminalState(operation.state)) {
        delete unresolvedAttempts[key];
        const text = 'Früherer Auftrag ' +
          (knownRecoveryTitle(view, attempt)
            ? '„' + knownRecoveryTitle(view, attempt) + '“' : 'für diese Quelldatei') +
          ': ' + operationLabel(operation.state, attempt.videoDecision) +
          '. Aktuelle Quelldateien werden getrennt neu gelesen.' +
          (importFailureLabel(attempt.failureCode) ? ' Ursache: ' + importFailureLabel(attempt.failureCode) : '');
        completedOperations[view.backendId] = text;
        view.completedNotice.textContent = text;
        view.completedNotice.classList.toggle('is-failed', operation.state !== 'succeeded');
        view.completedNotice.hidden = false;
        if (!isRecordingImport(attempt))
          appendReceiptCheck(view, view.completedNotice, attempt,
            attempt.sourceLabel || attempt.sourceId);
        if (manual || (!view.attempt && !view.batch && !view.submitting))
          report(view, text);
        if (!view.attempt && !view.batch && !view.submitting && !view.inspectingBatch)
          return loadSources(view, !manual || isRecordingImport(attempt));
      } else if (manual) {
        report(view, 'Früherer Auftrag weiterhin ' +
          operationLabel(operation.state, attempt.videoDecision) +
          '. Kein erneuter Auftrag für diese Quelle.');
        return refreshHistoricalRetryOffer(view, attempt);
      }
    }).catch(function (error) {
      if (isCurrent(view) && unresolvedAttempts[key] === attempt) {
        attempt.lastStatusError = operationError(error) +
          (error && Number.isInteger(error.status)
            ? ' (HTTP ' + error.status + ')' : '');
        if (manual) report(view, attempt.lastStatusError, true);
      }
    }).finally(function () {
      delete view.unresolvedReading[key];
      const queued = view.unresolvedReadQueued[key];
      delete view.unresolvedReadQueued[key];
      if (isCurrent(view)) {
        renderUnresolvedAttempts(view);
        updatePreview(view);
        if (queued && unresolvedAttempts[key] === attempt)
          return readUnresolvedAttempt(view, key, attempt, false);
      }
    });
  }

  // The operation GET reports the result, while the existing actor-scoped
  // ledger carries Core's historical retry revision. Refresh only on an
  // explicit status check or first transition to unknown.
  function refreshHistoricalRetryOffer(view, attempt) {
    if (!isRecordingImport(attempt) || attempt.state !== 'outcome_unknown' ||
        typeof publicClient().getRecentMediaImports !== 'function') return Promise.resolve();
    return publicClient().getRecentMediaImports(readOptions(view.backendId)).then(function (response) {
      if (!isCurrent(view) || attempt.state !== 'outcome_unknown' ||
          (view.attempt !== attempt &&
           unresolvedAttempts[unresolvedKey(view, attempt.sourceId)] !== attempt) ||
          !response || !Array.isArray(response.items)) return;
      const records = response.items.filter(item => item &&
        item.backendId === view.backendId && item.sourceId === attempt.sourceId &&
        (item.operationId === attempt.operationId || item.historicalRetryOf === attempt.operationId));
      if (!records.some(item => item.operationId === attempt.operationId &&
          item.state === 'outcome_unknown')) return;
      view.recentImportRecords = (view.recentImportRecords || []).filter(item =>
        !records.some(fresh => fresh.operationId === item.operationId)).concat(records);
      renderUnresolvedAttempts(view);
      updatePreview(view);
    }).catch(function () {}); // Retry admission remains Core-authoritative.
  }

  function eligibleHistoricalReference(view, attempt) {
    if (!attempt || attempt.state !== 'outcome_unknown' ||
        !isRecordingImport(attempt)) return '';
    const records = view.recentImportRecords || [];
    const original = records.find(function (item) {
      return item.operationId === attempt.operationId && item.sourceId === attempt.sourceId &&
        item.state === 'outcome_unknown';
    });
    if (!original || typeof original.historicalRetry !== 'string' ||
        !/^op_[0-9a-f]{32}:[1-9][0-9]{0,18}$/.test(original.historicalRetry) ||
        original.historicalRetry.split(':')[0] !== attempt.operationId ||
        records.some(function (item) {
          return item.historicalRetryOf === attempt.operationId &&
            (!terminalState(item.state) || item.state === 'succeeded');
        })) return '';
    return original.historicalRetry;
  }

  function renderUnresolvedAttempts(view) {
    if (!isCurrent(view)) return;
    view.unresolvedList.replaceChildren();
    Object.keys(unresolvedAttempts).filter(function (key) {
      return key.startsWith(view.backendId + '|') &&
        (isRecordingImport(unresolvedAttempts[key]) ||
          unresolvedInCurrentCatalog(view, unresolvedAttempts[key]));
    }).forEach(function (key) {
      const attempt = unresolvedAttempts[key];
      const row = element('div', 'media-import-unresolved-item');
      const isDelete = attempt.videoDecision === 'delete_duplicate';
      const humanTitle = knownRecoveryTitle(view, attempt);
      row.appendChild(element('strong', 'media-import-unresolved-label',
        isDelete ? 'Früherer Löschauftrag – Ergebnis ungeklärt' :
          'Früherer Media-Import-Auftrag – Ergebnis ungeklärt'));
      row.appendChild(element('p', 'media-import-unresolved-summary',
        (humanTitle ? 'Betroffen: „' + humanTitle + '“. ' :
          'Der Dateiname ist derzeit nicht verfügbar. ') +
        (isDelete ? 'Die Löschung ist nicht bestätigt. ' :
          'Die endgültige Auswirkung auf das Aufnahmeverzeichnis ist nicht bestätigt. ') +
        'Nur diese Quelle bleibt für neue Dateiaktionen gesperrt. ' +
        'Andere Filme können unabhängig importiert werden.'));
      const check = element('button', 'media-import-unresolved-check',
        'Diesen Vorgang prüfen');
      check.type = 'button';
      check.disabled = Boolean(view.unresolvedReading[key]);
      check.addEventListener('click', function () {
        check.disabled = true;
        return readUnresolvedAttempt(view, key, attempt, true);
      });
      row.appendChild(check);
      const reference = eligibleHistoricalReference(view, attempt);
      const retrySucceeded = (view.recentImportRecords || []).some(function (item) {
        return item.historicalRetryOf === attempt.operationId && item.state === 'succeeded';
      });
      if (reference && view.allOrdinary.some(function (item) {
            return item.sourceId === attempt.sourceId && !item.recordingPresent;
          })) {
        const retry = element('button', 'media-import-historical-retry',
          'Historischen Import kontrolliert wiederholen');
        retry.type = 'button';
        retry.disabled = Boolean(view.attempt || view.submitting || view.batch || view.inspectingBatch);
        retry.addEventListener('click', function () {
          return startImport(view, false, 'import', false, attempt);
        });
        row.appendChild(retry);
      }
      const diag = element('p', 'media-import-unresolved-diagnostic',
        attempt.lastStatusError
          ? 'Statusabfrage fehlgeschlagen: ' + attempt.lastStatusError
          : isDelete
            ? 'Die Quelldatei kann noch vorhanden oder bereits entfernt sein. ' +
              'Nicht erneut löschen.'
            : retrySucceeded
              ? 'Die neue Wiederholung wurde bestätigt. Der historische Ausgang bleibt ungeklärt.'
              : reference
                ? 'Das frühere Zielarchiv ist nicht nachweisbar. Nur eine ausdrücklich ' +
                  'bestätigte Wiederholung nach Prüfung aller früheren Archive ist möglich.'
                : 'Ergebnis noch nicht bestätigt. Nicht erneut starten.');
      const failure = importFailureLabel(attempt.failureCode);
      if (failure) diag.textContent += ' Ursache: ' + failure;
      row.appendChild(diag);
      const technical = element('details', 'media-import-unresolved-technical');
      technical.appendChild(element('summary', '',
        'Technische Angaben zum bisherigen Auftrag'));
      technical.appendChild(element('pre', 'media-import-unresolved-technical-text',
        operationDiagnosticText(view, attempt)));
      row.appendChild(technical);
      view.unresolvedList.appendChild(row);
    });
    view.unresolvedList.hidden = view.unresolvedList.children.length === 0;
    refreshSelectionAvailability(view);
    updateInlineDeleteAvailability(view);
    updateOperationDiagnostics(view);
  }

  function pinUnknownOnSourceChange(view, selectedSourceId) {
    const attempt = view.attempt;
    if (!attempt || !attempt.operationId || view.batch ||
        attempt.state !== 'outcome_unknown' ||
        attempt.sourceId === selectedSourceId) return;
    // Preserve the exact operation ID and idempotency identity for manual
    // GET readback. Never retry its source or silently clear its status.
    unresolvedAttempts[unresolvedKey(view, attempt.sourceId)] = attempt;
    closeOperationEvents(view);
    if (activeAttempts[view.backendId] === attempt)
      delete activeAttempts[view.backendId];
    view.attempt = null;
    view.reads = 0;
    view.reading = false;
    view.manualCheckQueued = false;
    view.operationBrowsingEnabled = false;
    view.refreshButton.hidden = true;
    view.newButton.hidden = true;
    view.operationDetail.textContent = '';
    renderImportFeedback(view);
    renderUnresolvedAttempts(view);
    // Cover a completion racing with the transition away from operation SSE.
    if (isRecordingImport(attempt))
      void readUnresolvedAttempt(view, unresolvedKey(view, attempt.sourceId), attempt, false);
  }

  function terminalState(state) {
    return ['rejected', 'conflict', 'succeeded', 'failed_before_dispatch',
      'failed_verified', 'cancelled'].includes(state);
  }

  // Selecting the next film retires a confirmed, finished operation without
  // requiring "Neuen Import vorbereiten" or a redundant status check.
  // The completed receipt stays visible; running/unknown operations stay pinned.
  function releaseCompletedAttemptForNextSource(view, sourceId) {
    const attempt = view && view.attempt;
    if (!isCurrent(view) || !attempt || view.batch || view.reading ||
        !terminalState(attempt.state) ||
        (attempt.state === 'succeeded' && attempt.sourceCleanup === 'pending') ||
        !sourceId || sourceId === attempt.sourceId ||
        !view.sources.includes(sourceId)) return false;
    if (activeAttempts[view.backendId] === attempt)
      delete activeAttempts[view.backendId];
    view.attempt = null;
    view.reads = 0;
    view.newButton.hidden = true;
    view.refreshButton.hidden = true;
    view.operationDetail.textContent = '';
    view.lastManualCheck = '';
    renderImportFeedback(view);
    updateOperationDiagnostics(view);
    updateInlineDeleteAvailability(view);
    return true;
  }

  // Diagnostic projection of already public, actor-scoped Operation facts.
  // The public GET does NOT expose Agent errno, command receipt or result
  // evidence. Never invent a "file deleted" or "worker failed" cause here.
  function operationDiagnosticText(view, attempt) {
    if (!attempt) return 'Kein aktueller Media-Import-Auftrag.';
    const action = attempt.videoDecision === 'delete_duplicate'
      ? 'Dublette aus Importquelle löschen'
      : attempt.videoDecision === 'duplicate' ? 'Als Dublette markieren'
        : attempt.videoDecision === 'release' ? 'Markierung freigeben'
          : attempt.videoDecision === 'skip' ? 'Überspringen'
            : attempt.videoDecision === 'desktop' ? 'Für PC markieren'
              : 'VDR-Import';
    const lines = [
      'Backend: ' + view.backendId,
      'Aktion: ' + action,
      'Quelle: ' + (attempt.sourceLabel || attempt.sourceId),
      'Quellenkennung: ' + attempt.sourceId,
      'Operation: ' + (attempt.operationId || 'Nicht bestätigt (HTTP-Antwort fehlt)'),
      'Core-Status: ' + (attempt.state || 'Nicht abgefragt')
    ];
    const history = (view.recentImportRecords || []).find(function (item) {
      return item.operationId === attempt.operationId;
    });
    if (history && !terminalState(attempt.state)) {
      if (history.agentOrigin === 'previous_agent')
        lines.push('Herkunft: früherer Backend-Agent (laut Auftragshistorie)');
      else if (history.agentOrigin === 'previous_session')
        lines.push('Herkunft: frühere Agent-Sitzung (laut Auftragshistorie)');
    }
    if (attempt.lastStatusRead)
      lines.push('Letzte erfolgreiche Core-Abfrage: ' + attempt.lastStatusRead);
    if (attempt.lastStatusError)
      lines.push('Letzter Statusabruf: ' + attempt.lastStatusError);
    if (attempt.failureCode && importFailureLabel(attempt.failureCode))
      lines.push('Nachgewiesene Ausführungsdiagnose: ' +
        importFailureLabel(attempt.failureCode));
    if (attempt.sourceCleanup)
      lines.push('Core-Quellenbereinigung: ' +
        (cleanupLabel(attempt.sourceCleanup) || 'Unbekannter Wert'));
    if (attempt.state === 'outcome_unknown') {
      lines.push(attempt.videoDecision === 'delete_duplicate'
        ? 'Befund: Die Quelldatei-Löschung ist NICHT bestätigt. Sie kann ' +
          'noch vorhanden oder bereits entfernt sein; kein zweiter Löschauftrag.'
        : 'Befund: Die Ausführung ist NICHT bestätigt.');
      lines.push('Offen: Agent-Ausführungsstufe, Dateisystemfehler und ' +
        'Quittung sind in dieser Public-API-Antwort nicht enthalten. ' +
        'Zur Ursachenprüfung das bestehende Agent-Journal und ' +
        'Core-Command-Ergebnis zur obigen Operation lesen.');
    } else if (!attempt.operationId) {
      lines.push('Befund: Keine eindeutige Operations-ID aus der Antwort. ' +
        'Dies beweist weder Ausführung noch Nichtausführung.');
    } else if (attempt.state === 'succeeded') {
      lines.push('Befund: Core hat diese Operation als erfolgreich bestätigt.');
    } else if (attempt.state === 'failed_verified') {
      lines.push('Befund: Core hat einen verifizierten Fehlschlag protokolliert.');
    } else if (attempt.state === 'rejected' ||
               attempt.state === 'failed_before_dispatch') {
      lines.push('Befund: Core meldet keine bestätigte Ausführung.');
    } else {
      lines.push('Befund: Noch keine abschließende Core-Bestätigung.');
    }
    return lines.join('\n');
  }

  function updateOperationDiagnostics(view) {
    if (!isCurrent(view) || !view.operationDiagnostics) return;
    const attempts = Object.keys(unresolvedAttempts).filter(function (key) {
      return key.startsWith(view.backendId + '|') &&
        (isRecordingImport(unresolvedAttempts[key]) ||
          unresolvedInCurrentCatalog(view, unresolvedAttempts[key]));
    }).map(function (key) { return unresolvedAttempts[key]; });
    const active = view.attempt || (attempts.length === 1 ? attempts[0] : null);
    view.operationDiagnostics.textContent = active
      ? operationDiagnosticText(view, active)
      : attempts.length
        ? attempts.map(function (attempt) {
          return operationDiagnosticText(view, attempt);
        }).join('\n\n')
        : 'Frühere Aufträge lassen sich direkt beim Ergebnis oder im Importprotokoll prüfen.';
  }

  function operationError(error) {
    if (error && error.status === 401) return 'Anmeldung abgelaufen. Bitte erneut anmelden.';
    if (error && error.status === 403) return 'Media-Import-Berechtigung wurde entzogen.';
    if (error && error.status === 404) return 'Vorgang nicht sichtbar oder nicht mehr vorhanden.';
    if (error && error.status === 503) return 'Backend oder Operationsdienst derzeit nicht erreichbar.';
    return 'Operationsstatus derzeit nicht abrufbar. Bitte später erneut prüfen.';
  }

  // If the POST reply was lost after Core admission, inspect the existing
  // actor-scoped journal. A delete batch may get one delayed READ-ONLY second
  // look, because the new Operation can appear just after the first GET.
  // Only a unique same-source, same-action item may be reattached.
  // No automatic POST replay, polling loop or new Core operation.
  function recoverBatchAdmission(view, attempt, retryDelayedRead) {
    if (!attempt || !attempt.sourceId ||
        !Number.isFinite(attempt.startedAt)) return Promise.resolve(false);
    const startSecond = Math.floor(attempt.startedAt / 1000);
    function inspect() {
      if (!isCurrent(view) || activeAttempts[view.backendId] !== attempt ||
          attempt.operationId) return Promise.resolve(false);
      const endSecond = Math.floor(Date.now() / 1000) + 10;
      return publicClient().getRecentMediaImports(readOptions(view.backendId))
        .then(function (response) {
          if (!isCurrent(view) ||
              activeAttempts[view.backendId] !== attempt ||
              !response || !Array.isArray(response.items)) return false;
          const matches = response.items.filter(function (item) {
            return item && item.backendId === view.backendId &&
              item.sourceId === attempt.sourceId &&
              item.videoDecision === attempt.videoDecision &&
              (!attempt.historicalRetryOf || item.historicalRetryOf === attempt.historicalRetryOf) &&
              /^op_[A-Za-z0-9_-]+$/.test(item.operationId) &&
              Number.isFinite(item.requestedAt) &&
              item.requestedAt >= startSecond - 10 &&
              item.requestedAt <= endSecond;
          });
          if (matches.length !== 1) return false;
          attempt.operationId = matches[0].operationId;
          attempt.state = matches[0].state;
          const batch = activeBatches[view.backendId];
          if (batch && batch.remaining[0] === attempt.sourceId)
            batch.waiting = attempt.operationId;
          return true;
        }).catch(function () { return false; });
    }
    return inspect().then(function (found) {
      if (found || !retryDelayedRead || !isCurrent(view) ||
          activeAttempts[view.backendId] !== attempt ||
          attempt.operationId) return found;
      // One follow-up after a lost response, not recurring polling.
      // Even if no Operation becomes visible, the original same-key manual
      // confirmation remains available and no further deletion is launched.
      return new Promise(function (resolve) {
        global.setTimeout(resolve, 750);
      }).then(inspect);
    });
  }

  function visibleDuplicateIds(view) {
    return view.allOrdinary.filter(function (item) {
      return item.recordingPresent && view.sources.includes(item.sourceId);
    }).map(function (item) { return item.sourceId; }).concat(
      view.allMarked.filter(function (item) {
        return markerSuffix(item) === 'duplicate' &&
          view.markedSources.includes(item.sourceId);
      }).map(function (item) { return item.sourceId; })
    );
  }

  function renderDeleteBatch(view, batch) {
    if (!isCurrent(view) || !view.deleteBatchResults || !batch || !batch.review) return;
    view.deleteBatchReview = batch.review;
    view.deleteBatchResults.replaceChildren();
    const rows = batch.review.rows;
    const done = rows.filter(function (row) { return row.state === 'succeeded'; }).length;
    view.deleteBatchResults.appendChild(element('strong', 'media-import-delete-batch-summary',
      'Dublettenbereinigung: ' + done + ' von ' + rows.length +
      ' Quelldateien bestätigt gelöscht. VDR-Aufnahmen bleiben erhalten.'));
    const statuses = {
      queued: 'Wartet auf vorherigen Löschauftrag',
      running: 'Löschung läuft / Bestätigung ausstehend',
      awaiting_confirmation: 'Ergebnis ungewiss – Core-Bestätigung abwarten',
      admission_unknown: 'Auftragsannahme ungewiss – gleicher Auftrag prüfen',
      succeeded: 'Quelldatei bestätigt gelöscht',
      stopped: 'Nicht gelöscht – Stapel angehalten'
    };
    rows.forEach(function (row) {
      view.deleteBatchResults.appendChild(element('p', 'media-import-delete-batch-row',
        readableMediaTitle(row.title) + ' – ' +
        (statuses[row.state] || 'Status ausstehend')));
    });
  }

  // The browser coordinates only an explicitly requested sequence. Core owns
  // each durable Operation; unknown outcomes must never start a second action.
  function stopBatch(view, reason) {
    if (!isCurrent(view) || !view.batch) return;
    const batch = view.batch;
    const completed = batch.completed;
    delete activeBatches[view.backendId];
    view.batch = null;
    resumeBackgroundChecks(view);
    view.batchStopButton.hidden = true;
    if (batch.kind === 'delete') renderDeleteBatch(view, batch);
    else if (view.batchReview) renderBatchReview(view);
    view.batchButton.disabled = true;
    view.newButton.hidden = !view.attempt ||
      !terminalState(view.attempt.state);
    if (reason) report(view, (batch.kind === 'delete'
      ? 'Sammellöschung nach ' + completed + ' bestätigten Quelldateien'
      : 'Mehrfachimport nach ' + completed + ' bestätigten Aufnahmen') +
      ' angehalten: ' + reason, true);
  }

  function advanceBatch(view, operation) {
    const batch = view.batch;
    if (!batch || batch.waiting !== operation.operationId) return;
    const row = batch.review && batch.review.rows.find(function (entry) {
      return entry.sourceId === batch.remaining[0];
    });
    if (row) {
      row.state = operation.state === 'succeeded' ? 'succeeded' :
        terminalState(operation.state) ? 'stopped' :
          operation.state === 'outcome_unknown' ? 'awaiting_confirmation' : 'running';
      if (batch.kind === 'delete') renderDeleteBatch(view, batch);
      else {
        view.batchReview = batch.review;
        renderBatchReview(view);
      }
    }
    if (operation.state !== 'succeeded') {
      // outcome_unknown is not a terminal failure: Core may still reconcile
      // this SAME Operation to succeeded. Keep the batch waiting and the
      // SSE subscription open. Do not import the next episode prematurely.
      if (terminalState(operation.state))
        stopBatch(view, operationLabel(operation.state, view.attempt && view.attempt.videoDecision) + ' Kein Folgeimport.');
      return;
    }
    if (batch.kind === 'delete') {
      // The Core already confirmed deletion. Keep the source hidden even if
      // the Agent serves its previous inventory for one more scan cycle.
      if (!confirmedDeletedSources[view.backendId])
        confirmedDeletedSources[view.backendId] = new Set();
      confirmedDeletedSources[view.backendId].add(batch.remaining[0]);
    }
    batch.waiting = '';
    ++batch.completed;
    batch.remaining.shift();
    if (!batch.remaining.length) {
      const done = batch.completed;
      const deleting = batch.kind === 'delete';
      stopBatch(view);
      if (deleting) {
        view.deleteBatchRefreshPending = true;
        report(view, done + ' doppelte Quelldateien bestätigt gelöscht. ' +
          'Die fertigen VDR-Aufnahmen bleiben unverändert.');
      } else {
        report(view, done + ' Aufnahmen unabhängig bestätigt. Mehrfachimport abgeschlossen.');
      }
      return;
    }
    // A navigation away from the tab cannot lose an already authorized
    // sequence: the pending next step remains in this session's batch state.
    batch.resumeNext = true;
  }

  // TMDb identity is resolved once by the existing Metadata Core, exposed
  // through Public API v1. The browser only freezes the exact returned
  // episode/movie candidate into the existing import Operation payload.
  // The franchise name is a lookup hint; the year is a distinct, source-
  // derived identity hint (e.g. Foundation (2021)), not episode air date.
  function seriesPremiereYearFromSource(source) {
    return sourceMetadataIdentity(source).year;
  }

  function batchMetadataSnapshot(view, source, plan, cache) {
    if (!source || !plan || plan.state !== 'ready' ||
        !validRelativeFolder(plan.targetFolder)) return Promise.resolve('');
    const api = global.VdrSuiteClientApi;
    if (!isCurrent(view) || !api || typeof api.requestJson !== 'function')
      return Promise.resolve('');
    const session = global.VdrSuiteBrowserSession;
    const csrf = session && typeof session.csrfHeaders === 'function'
      ? session.csrfHeaders() : {};
    const resolve = function (title, kind, season, episode, year, episodeTitle) {
      // The candidate identity includes the optional episode-title evidence:
      // two sources with identical SxxExx but different descriptive titles
      // must not reuse an unrelated resolution result during batch review.
      const key = 'v1-resolve:' + kind + ':' +
        normalizedSeriesName(title) + ':' + season + ':' + episode +
        ':' + (year || 0) + ':' + normalizedSeriesName(episodeTitle);
      if (!cache.has(key)) cache.set(key, Promise.resolve().then(function () {
        return api.requestJson(
          '/api/v1/backends/' + encodeURIComponent(view.backendId) +
          '/metadata/resolve', {
            method: 'POST',
            headers: Object.assign({'Content-Type':'application/json'},
              csrf && typeof csrf === 'object' ? csrf : {}),
            body: JSON.stringify({
              title: title, kind: kind,
              ...(kind === 'series'
                ? {seasonNumber: season, episodeNumber: episode,
                    ...(episodeTitle ? {episodeTitle: episodeTitle} : {}),
                    ...(year ? {year: year} : {})}
                : year ? {year: year} : {})
            }),
            cache: 'no-store', credentials: 'same-origin'
          });
      }).catch(function () { return null; }));
      return cache.get(key);
    };
    const identity = sourceMetadataIdentity(source, plan);
    const coords = identity;
    if (coords.episode !== null) {
      const year = identity.year;
      const titles = identity.titleHints.map(function (hint) {
        return hint.title;
      });
      // MT.META7.3: a named series directory is stronger than a generic
      // import root. Reuse a Core-confirmed series identity ONLY inside this
      // one batch review and only for the same named folder/title/year.
      // Every subsequent episode must still be read and verified by the
      // existing Core metadata episodes endpoint before snapshot freezing.
      const seriesFolder = episodeCoordinates(source).seriesPath || '';
      const folderTail = seriesFolder.split('/').filter(Boolean).pop() || '';
      const namedFolder = folderTail &&
        !/^(?:Doku|Dokumentation|Horror|Oskar|SciFi|Serien|Series|TV|Shows|Filme|Movies|Import|Eingang|Unsortiert|Medien|Downloads|Video)$/i.test(folderTail) &&
        !/^(?:Staffel|Season)[ ._-]*\d{1,2}$/i.test(folderTail);
      const groupTitle = normalizedSeriesName(titles[0] || '');
      // A named folder alone cannot disambiguate same-titled productions
      // without a year; keep those on the full per-episode resolver path.
      const seriesKey = namedFolder && groupTitle && year > 0
        ? 'v1-series:' + view.backendId + ':' +
          normalizedSeriesName(seriesFolder) + ':' + groupTitle + ':' +
          (year || 0) : '';
      const cachedSeries = seriesKey ? cache.get(seriesKey) : null;
      const tryTitle = function (index) {
        if (index >= titles.length) return Promise.resolve('');
        return resolve(titles[index], 'series', coords.season,
          coords.episode, year, identity.episodeTitle).then(function (data) {
            if (!isCurrent(view) || !data) return '';
          if (data.status === 'not_found')
              return tryTitle(index + 1);
          // A provider error, ambiguous result or malformed matched payload
          // cannot authorize searching another identity as a silent fallback.
          if (data.status !== 'matched' ||
              data.mediaType !== 'episode' || !data.series ||
              !data.episode || data.series.kind !== 'series' ||
              data.episode.kind !== 'episode' ||
              data.episode.parentExternalId !== data.series.externalId ||
              data.episode.seasonNumber !== coords.season ||
              data.episode.episodeNumber !== coords.episode)
              return '';
            if (seriesKey && onlineValid(data.series, 'series') &&
                !cache.has(seriesKey))
              cache.set(seriesKey, data.series);
            return frozenImportMetadata(view, {candidate:
              Object.assign({}, data.episode, {mediaType: 'episode'})
            }, data.series);
          });
      };
      if (cachedSeries) {
        return Promise.resolve(api.requestJson(
          '/api/v1/backends/' + encodeURIComponent(view.backendId) +
          '/recordings/metadata/episodes', {
            method: 'POST',
            headers: Object.assign({'Content-Type':'application/json'},
              csrf && typeof csrf === 'object' ? csrf : {}),
            body: JSON.stringify({
              seriesExternalId: cachedSeries.externalId,
              seasonNumber: coords.season, limit: 100
            }),
            cache: 'no-store', credentials: 'same-origin'
          })).then(function (page) {
            if (!isCurrent(view) || !page || !page.providerAvailable ||
                page.truncated || !Array.isArray(page.candidates)) return '';
            const matches = page.candidates.filter(function (episode) {
              return onlineValid(episode, 'episode', cachedSeries,
                {seasonNumber: coords.season}) &&
                episode.episodeNumber === coords.episode;
            });
            if (matches.length !== 1) return '';
            const episode = matches[0];
            // If the source supplies a descriptive episode title, a bare
            // coordinate is not enough to reuse a same-titled show's ID.
            // Different localized names go through the original Core
            // resolver rather than becoming a guessed metadata assignment.
            if (identity.episodeTitle &&
                normalizedSeriesName(identity.episodeTitle) !==
                  normalizedSeriesName(episode.title) &&
                normalizedSeriesName(identity.episodeTitle) !==
                  normalizedSeriesName(episode.originalTitle)) return '';
            return frozenImportMetadata(view, {candidate:
              Object.assign({}, episode, {mediaType: 'episode'})
            }, cachedSeries);
          }).catch(function () { return ''; }).then(function (snapshot) {
            return snapshot || tryTitle(0);
          });
      }
      return tryTitle(0).catch(function () { return ''; });
    }
    const title = identity.fileTitle ||
      (identity.titleHints[0] && identity.titleHints[0].title) || '';
    if (title.length < 2 || title.length > 160) return Promise.resolve('');
    const year = identity.year;
    return resolve(title, 'movie', 0, 0, year).then(function (data) {
      return data && data.status === 'matched' &&
        data.mediaType === 'movie' && data.movie &&
        data.movie.kind === 'movie'
        ? frozenImportMetadata(view, {candidate: Object.assign({},
          data.movie, {mediaType: 'movie'})}) : '';
    }).catch(function () { return ''; });
  }

  // Local, read-only preflight. It is an ephemeral review of the existing
  // Public-v1 source catalogue, NOT an operation reservation or a job queue.
  function resetBatchReview(view) {
    ++view.reviewGeneration;
    cancelPreviewWait(view, 'batchPreviewWait');
    view.inspectingBatch = false;
    view.batchReview = null;
    view.duplicateQueue = [];
    view.duplicateReviewPending = false;
    view.batchReviewList.replaceChildren();
    view.batchSummary.textContent = '';
    view.batchButton.textContent = 'Alle sichtbaren Importfilme vorbereiten';
    view.selectedBatchButton.textContent = 'Ausgewählte Filme vorbereiten';
    view.batchConfirmButton.hidden = true;
    view.batchConfirmButton.disabled = true;
  }

  function openDeferredFilm(view, sourceId) {
    if (!isCurrent(view) || view.batch || view.inspectingBatch ||
        (view.attempt && !terminalState(view.attempt.state))) return Promise.resolve();
    // The previous operation is complete; opening a deferred film starts a
    // new explicit review, never a retry of an uncertain admission.
    if (view.attempt) {
      delete activeAttempts[view.backendId];
      view.attempt = null;
      view.reads = 0;
      view.refreshButton.hidden = true;
      view.newButton.hidden = true;
      view.reloadButton.disabled = false;
      view.operationDetail.textContent = '';
    }
    return loadSources(view).then(function () {
      if (!isCurrent(view) || view.attempt || view.batch) return;
      const item = view.allOrdinary.find(function (entry) {
        return entry.sourceId === sourceId;
      });
      if (!item) {
        report(view, 'Die zurückgestellte Quelle ist nicht mehr aktuell. Bitte neu scannen.', true);
        return;
      }
      view.searchInput.value = '';
      view.folderPath = item.folder || '';
      view.seasonKey = '';
      filterVisibleSources(view);
      if (!view.sources.includes(sourceId)) {
        report(view, 'Film in der aktuellen Ansicht nicht verfügbar.', true);
        return;
      }
      view.select.value = sourceId;
      view.sourceDetails.textContent = 'Auswahl-ID: ' + sourceId;
      refreshSelectedPreview(view);
      setMobilePane(view, 'details');
    });
  }

  // Reuse the already implemented single-source preview and Core marker
  // operation for each batch-discovered duplicate, one at a time.
  function nextConfirmedDuplicate(view) {
    if (!isCurrent(view) || view.attempt || view.batch ||
        view.submitting || view.inspectingBatch) return;
    while (view.duplicateQueue.length) {
      const sourceId = view.duplicateQueue.shift();
      if (!view.sources.includes(sourceId)) continue;
      view.duplicateReviewPending = true;
      view.select.value = sourceId;
      view.sourceDetails.textContent = 'Auswahl-ID: ' + sourceId;
      // Batch-discovered duplicates must be independently rechecked before
      // the existing marker operation, even if a previous read was ready.
      refreshSelectedPreview(view, true);
      return;
    }
    view.duplicateReviewPending = false;
    if (view.batchReview) renderBatchReview(view);
  }

  function renderBatchReview(view) {
    const review = view.batchReview;
    if (!review) return;
    view.batchReviewList.replaceChildren();
    const labels = {
      ready: 'Für VDR-Import geeignet',
      encode: 'Zurückgestellt: Video-Umkodierung nötig',
      duplicate: 'VDR-Aufnahme vorhanden – automatische .duplicate-Markierung läuft',
      marked: 'Als .duplicate markiert – Core-Bestätigung liegt vor',
      insufficient: 'Zurückgestellt: Speicherplatz fehlt',
      unavailable: 'Zurückgestellt: Backend nicht verfügbar',
      pending: 'Zurückgestellt: Prüfung noch ausstehend',
      failed: 'Zurückgestellt: Prüfung fehlgeschlagen',
      running: 'Import läuft / Bestätigung ausstehend',
      awaiting_confirmation: 'Ergebnis ungewiss – Bestätigung abwarten',
      admission_unknown: 'Antwort fehlt – Status prüfen',
      succeeded: 'VDR-Aufnahme unabhängig bestätigt',
      stopped: 'Import angehalten'
    };
    review.rows.forEach(function (row) {
      const line = element('p', 'media-import-batch-row',
        readableMediaTitle(row.title) + ' – ' +
        (labels[row.state] || 'Prüfung ausstehend') +
        (row.state === 'unavailable' && row.failureLabel ? ' · ' + row.failureLabel : '') +
        (row.state === 'ready'
          ? row.frozenMetadata
            ? ' · TMDb-Metadaten vorbereitet'
            : ' · lokale Metadaten'
          : ''));
      if (['encode', 'insufficient', 'unavailable', 'pending', 'failed'].includes(row.state)) {
        const action = element('button', 'media-import-batch-deferred',
          'Einzeln prüfen');
        action.type = 'button';
        action.disabled = Boolean(view.batch) || view.inspectingBatch ||
          Boolean(view.attempt && !terminalState(view.attempt.state));
        action.addEventListener('click', function () {
          return openDeferredFilm(view, row.sourceId);
        });
        line.appendChild(action);
      }
      view.batchReviewList.appendChild(line);
    });
    const ready = review.rows.filter(function (row) {
      return row.state === 'ready';
    }).length;
    const deferred = review.rows.filter(function (row) {
      return ['encode', 'insufficient', 'unavailable', 'pending', 'failed'].includes(row.state);
    }).length;
    const duplicates = review.rows.filter(function (row) {
      return row.state === 'duplicate' || row.state === 'marked';
    }).length;
    const confirmed = review.rows.filter(function (row) {
      return row.state === 'succeeded';
    }).length;
    const durable = view.batch && view.batch.durable;
    const running = review.rows.filter(function (row) {
      return row.state === 'running';
    }).length;
    const queued = review.rows.filter(function (row) {
      return row.state === 'queued';
    }).length;
    const uncertain = review.rows.filter(function (row) {
      return row.state === 'awaiting_confirmation';
    }).length;
    const coreProgress = durable
      ? view.batch.total + ' Filme zur Verarbeitung angenommen, ' +
        confirmed + ' bestätigt, ' + running + ' in Bearbeitung, ' +
        queued + ' wartend' +
        (uncertain ? ', ' + uncertain + ' Ergebnis ungewiss' : '') +
        '. '
      : '';
    view.batchSummary.textContent = coreProgress +
      ready + ' direkt importierbar, ' +
      deferred + ' zurückgestellt, ' + duplicates + ' Dubletten, ' +
      confirmed + ' bereits bestätigt.' +
      (view.duplicateReviewPending ? ' Bestätigte Dubletten werden automatisch markiert.' : '') +
      ' Andere Filme bleiben unverändert. ' +
      'Zurückgestellte Filme lassen sich über „Einzeln prüfen“ neu untersuchen; ' +
      'PC/HandBrake und Überspringen erfordern weiterhin eine Einzelentscheidung.';
    view.batchConfirmButton.textContent = ready === 1
      ? '1 Film importieren' : ready + ' Filme importieren';
    view.batchConfirmButton.hidden = Boolean(view.batch) || !ready;
    view.batchConfirmButton.disabled = view.inspectingBatch ||
      Boolean(view.attempt) || Boolean(view.duplicateReviewPending) || !ready;
  }

  function inspectBatchPreview(view, sourceId, generation) {
    const valid = function () {
      return isCurrent(view) && generation === view.reviewGeneration;
    };
    // A user-selected preview retains the single Core slot until it
    // settles. An explicit new selection cancels this ephemeral review.
    function awaitSelectedIdle() {
      if (!valid()) return Promise.resolve(false);
      if (view.selectedPreviewPending)
        return view.selectedPreviewSettled.then(awaitSelectedIdle);
      if (view.metadataPreviewOwner)
        return view.metadataPreviewOwner.settled.then(awaitSelectedIdle);
      return Promise.resolve(true);
    }
    function read(deadline) {
      if (!valid()) return Promise.resolve({state: 'pending'});
      const revision = view.previewEventRevision;
      return publicClient().getMediaImportSourcePreview({
        backendId: view.backendId, sourceId: sourceId,
        credentials: 'same-origin', cache: 'no-store'
      }).then(function (data) {
        if (!data || data.backendId !== view.backendId ||
            data.sourceId !== sourceId) throw new Error('Fremde Vorschauantwort');
        if (!valid()) return {state: 'pending'};
        if (data.state === 'pending') {
          return waitForPreviewChange(view, 'batchPreviewWait', revision, deadline, valid)
            .then(function (changed) {
              return changed ? read(deadline) : {state: 'pending'};
            });
        }
        if (!validMediaImportPreview(data, view.backendId, sourceId))
          throw new Error('Ungültige Importdiagnose');
        // Ordinary GET reuses the authorized Core observation (no force).
        // Keep completed results for the background reader, too, so it
        // does not request the same already reviewed film again.
        if (data.status === 'ready' || data.status === 'insufficient') {
          view.previewCache.set(sourceId, data);
          view.backgroundStates.delete(sourceId);
        } else {
          view.previewCache.delete(sourceId);
        }
        if (data.status === 'duplicate') return {state: 'duplicate', title: data.title};
        if (data.status === 'unavailable') return {state: 'unavailable', title: data.title,
          failureLabel: previewFailureLabel(data)};
        if (data.videoReencodeRequired)
          return {state: 'encode', title: data.title};
        if (data.status === 'insufficient')
          return {state: 'insufficient', title: data.title};
        return {state: 'ready', title: data.title,
          targetFolder: data.targetFolder, nfoYear: data.nfoYear || ''};
      });
    }
    return awaitSelectedIdle().then(function (idle) {
      return idle ? read(Date.now() + 24000) : {state: 'pending'};
    });
  }

  function importableSourceIds(view) {
    return view.sources.filter(function (id) {
      return !sourceUnresolved(view, id) && !view.allOrdinary.some(function (item) {
        return item.sourceId === id && item.recordingPresent;
      });
    });
  }

  function startBatch(view, selectedOnly) {
    if (!isCurrent(view) || batchSelectionBlocked(view)) return Promise.resolve();
    const candidates = importableSourceIds(view);
    const ids = selectedOnly
      ? candidates.filter(function (id) { return view.checkedSourceIds.has(id); })
      : candidates;
    if (selectedOnly && ids.length === 1) {
      // Use the existing individual preview, never a one-film batch POST.
      // Discard the previous unconfirmed batch review, as for a new batch.
      resetBatchReview(view);
      view.select.value = ids[0];
      view.markedSelect.value = '';
      view.releaseButton.disabled = true;
      view.releaseButton.hidden = true;
      view.sourceDetails.textContent = 'Auswahl-ID: ' + ids[0];
      refreshSelectedPreview(view);
      setMobilePane(view, 'details');
      return Promise.resolve();
    }
    if (ids.length < 2 || ids.length > MAX_IMPORT_FILMS) {
      if (ids.length > MAX_IMPORT_FILMS)
        report(view, 'Höchstens 100 Filme pro Importdurchlauf erlaubt.', true);
      return Promise.resolve();
    }
    pinUnknownOnSourceChange(view, ids[0]);
    resetBatchReview(view);
    const generation = view.reviewGeneration;
    const sourceGeneration = view.sourcesGeneration;
    view.inspectingBatch = true;
    suspendBackgroundPreview(view);
    view.batchButton.disabled = true;
    view.selectedBatchButton.disabled = true;
    view.batchConfirmButton.hidden = true;
    view.seasonFilter.disabled = true;
    const reviewButton = selectedOnly ? view.selectedBatchButton : view.batchButton;
    reviewButton.textContent = 'Technische Prüfung läuft (0 von ' + ids.length + ')';
    view.batchSummary.textContent = 'Technische Prüfung läuft: 0 von ' +
      ids.length + ' Filmen abgeschlossen. Noch kein Import gestartet.';
    const rows = [];
    const metadataCache = new Map();
    let chain = Promise.resolve();
    ids.forEach(function (sourceId) {
      chain = chain.then(function () {
        if (!isCurrent(view) || generation !== view.reviewGeneration) return;
        return inspectBatchPreview(view, sourceId, generation).catch(function (error) {
          if (error && (error.status === 401 || error.status === 403)) throw error;
          return {state: 'failed'};
        }).then(function (result) {
          if (!isCurrent(view) || generation !== view.reviewGeneration) return;
          const row = {sourceId: sourceId,
            title: result.title || view.sourceTitles[sourceId] || 'Film',
            state: result.state, frozenMetadata: '', failureLabel: result.failureLabel || ''};
          rows.push(row);
          const source = view.allOrdinary.find(function (item) {
            return item.sourceId === sourceId;
          });
          return (row.state === 'ready'
            ? batchMetadataSnapshot(view, source, result, metadataCache)
            : Promise.resolve('')).then(function (snapshot) {
              if (!isCurrent(view) || generation !== view.reviewGeneration) return;
              row.frozenMetadata = snapshot || '';
              reviewButton.textContent = 'Technische Prüfung läuft (' +
                rows.length + ' von ' + ids.length + ')';
              view.batchSummary.textContent =
                'Technische Prüfung läuft: ' + rows.length + ' von ' + ids.length +
                ' Filmen abgeschlossen (einschließlich optionaler TMDb-Daten). Noch kein Import gestartet.';
            });
        });
      });
    });
    return chain.then(function () {
      if (!isCurrent(view) || generation !== view.reviewGeneration ||
          sourceGeneration !== view.sourcesGeneration) return;
      view.batchReview = {rows: rows, ids: ids, sourceGeneration: sourceGeneration};
      view.duplicateQueue = rows.filter(function (row) {
        return row.state === 'duplicate';
      }).map(function (row) { return row.sourceId; });
      view.duplicateReviewPending = view.duplicateQueue.length > 0;
      view.inspectingBatch = false;
      renderBatchReview(view);
      const ready = rows.filter(function (row) { return row.state === 'ready'; }).length;
      report(view, ready ? ready + ' geeignete Filme geprüft. Erst die separate ' +
        'Bestätigung startet den Import.' :
        'Kein Film für einen direkten Import freigegeben. ' +
        'Zurückgestellte Filme bitte einzeln prüfen.', !ready);
    }).catch(function (error) {
      if (!isCurrent(view) || generation !== view.reviewGeneration) return;
      resetBatchReview(view);
      view.batchButton.disabled = importableSourceIds(view).length < 2;
      updateSelectionCount(view);
      report(view, operationError(error) + ' Keine Importaufträge erstellt.', true);
    }).finally(function () {
      if (!isCurrent(view) || generation !== view.reviewGeneration) return;
      view.inspectingBatch = false;
      view.batchButton.textContent = 'Alle sichtbaren Importfilme vorbereiten';
      view.selectedBatchButton.textContent = 'Ausgewählte Filme vorbereiten';
      view.seasonFilter.disabled = Boolean(view.batch) || Boolean(view.attempt);
      view.batchButton.disabled = importableSourceIds(view).length < 2;
      updateSelectionCount(view);
      updateBackgroundDisplay(view);
      if (view.duplicateReviewPending) nextConfirmedDuplicate(view);
      resumeBackgroundChecks(view);
    });
  }

  function startDeleteBatch(view) {
    if (!isCurrent(view) || view.batch || view.submitting || view.inspectingBatch)
      return Promise.resolve();
    const ids = visibleDuplicateIds(view).filter(function (id) {
      return view.checkedDuplicateIds.has(id) && !duplicateDeleteUnresolved(view, id);
    });
    if (!ids.length) return Promise.resolve();
    if (typeof global.confirm !== 'function' ||
        !global.confirm(ids.length + ' doppelte Quelldateien endgültig aus den ' +
          'Importquellen löschen? Die fertigen VDR-Aufnahmen bleiben erhalten. ' +
          'Jede Löschung wird vom bestehenden Backend einzeln geprüft.'))
      return Promise.resolve();
    if (!prepareIndependentDelete(view, ids[0])) {
      report(view, 'Der vorherige Auftrag muss zuerst abgeschlossen werden.', true);
      return Promise.resolve();
    }
    resetBatchReview(view);
    const review = {rows: ids.map(function (id) {
      const source = view.allOrdinary.concat(view.allMarked).find(function (item) {
        return item.sourceId === id;
      });
      return {sourceId: id, title: source && source.label || id, state: 'queued'};
    })};
    const batch = {kind: 'delete', remaining: ids.slice(), total: ids.length,
      completed: 0, waiting: '', review: review};
    view.batch = batch;
    activeBatches[view.backendId] = batch;
    view.checkedDuplicateIds.clear();
    view.deleteBatchRefreshPending = false;
    view.selectedDeleteButton.disabled = true;
    view.batchStopButton.hidden = false;
    view.batchButton.disabled = true;
    view.selectedBatchButton.disabled = true;
    view.selectAllVisibleButton.disabled = true;
    renderDeleteBatch(view, batch);
    return startImport(view);
  }


  // The complete, individually prechecked selection is committed by Core
  // before this one POST returns. Afterwards only Core dispatches jobs.
  // Browser closing, tab deactivation and SSE loss cannot strand successors.
  function submitDurableBatch(view, batch, ids) {
    const session = global.VdrSuiteBrowserSession;
    const api = publicClient();
    const body = ids.map(function (sourceId) {
      const row = batch.review.rows.find(function (entry) {
        return entry.sourceId === sourceId;
      });
      return {sourceId: sourceId,
        ...(row && row.frozenMetadata
          ? {metadata: row.frozenMetadata} : {})};
    });
    view.submitting = true;
    if (!session || typeof session.restore !== 'function' ||
        typeof session.csrfHeaders !== 'function') {
      report(view, 'Anmeldung für Sammelimport nicht verfügbar.', true);
      view.submitting = false;
      return Promise.resolve();
    }
    report(view, 'Der vollständige Stapel wird im Core gespeichert …');
    return Promise.resolve(session.restore()).then(function () {
      if (!isCurrent(view)) return null;
      return api.submitMediaImportBatch({
        backendId: view.backendId, idempotencyKey: batch.id,
        batch: body, credentials: 'same-origin',
        headers: session.csrfHeaders()
      });
    }).then(function (response) {
      if (!isCurrent(view) || !response) return;
      const data = response.data;
      const operations = data && data.batchOperations;
      if (!data || data.batchId !== batch.id ||
          !Array.isArray(operations) || operations.length !== ids.length ||
          operations.some(function (item, index) {
            return !item || item.sourceId !== ids[index] ||
              typeof item.operationId !== 'string' ||
              !/^op_[A-Za-z0-9_-]+$/.test(item.operationId);
          }))
        throw new Error('Unvollständige Core-Stapelbestätigung');
      batch.operations = operations;
      batch.waiting = operations[0].operationId;
      const first = operations[0];
      const row = batch.review.rows.find(function (item) {
        return item.sourceId === first.sourceId;
      });
      if (row) row.state = 'running';
      view.attempt = {sourceId: first.sourceId,
        sourceLabel: view.sourceTitles[first.sourceId] || first.sourceId,
        key: '', operationId: first.operationId,
        state: first.state || 'accepted', videoDecision: '',
        pending: false, recovered: true, metadataStarted: false};
      activeAttempts[view.backendId] = view.attempt;
      view.submitting = false;
      report(view, ids.length +
        ' Aufträge dauerhaft angenommen. Import läuft ohne Browser weiter.');
      showAttempt(view);
    }).catch(function (error) {
      if (!isCurrent(view)) return;
      // A lost reply is not proof that Core rejected the batch. Never
      // regenerate the idempotency key or replay imports automatically.
      const definite = error && [400, 401, 403, 404, 422].includes(error.status);
      if (definite) {
        delete activeBatches[view.backendId];
        view.batch = null;
        view.batchStopButton.hidden = true;
      }
      report(view, definite
        ? 'Sammelimport abgelehnt: ' + operationError(error)
        : 'Stapelannahme nicht bestätigt. Der Core kann bereits alle Aufträge ' +
          'gespeichert haben. Browser neu öffnen und Aufträge lesen; nicht erneut starten.',
        true);
    }).finally(function () {
      view.submitting = false;
      if (isCurrent(view)) updateInlineDeleteAvailability(view);
    });
  }

  function confirmBatch(view) {
    if (!isCurrent(view) || !view.batchReview || view.inspectingBatch ||
        view.duplicateReviewPending || view.attempt || view.batch ||
        view.batchReview.sourceGeneration !== view.sourcesGeneration) return;
    const review = view.batchReview;
    const ids = review.rows.filter(function (row) {
      return row.state === 'ready' && view.sources.includes(row.sourceId) &&
        !sourceUnresolved(view, row.sourceId);
    }).map(function (row) { return row.sourceId; });
    if (!ids.length) return;
    const deferred = review.rows.length - ids.length;
    if (typeof global.confirm !== 'function' ||
        !global.confirm(ids.length + ' technisch geeignete Filme nacheinander ' +
          'in VDR importieren? ' + deferred + ' bleiben zurückgestellt oder ' +
          'werden wegen einer Dublette übersprungen. ' +
          'Die Originaldateien können nach bestätigter Aufnahme automatisch entfernt werden. ' +
          'Jeder Auftrag wird separat geprüft. Keine Videoumkodierung freigegeben.')) return;
    const batch = {kind: 'import', remaining: ids.slice(), total: ids.length, completed: 0,
      waiting: '', review: review, durable: true, id: makeBatchId(),
      operations: []};
    view.batch = batch;
    activeBatches[view.backendId] = batch;
    view.batchConfirmButton.hidden = true;
    view.batchButton.disabled = true;
    view.selectedBatchButton.disabled = true;
    view.selectAllVisibleButton.disabled = true;
    view.searchInput.disabled = true;
    view.statusFilter.disabled = true;
    view.seasonFilter.disabled = true;
    // After Core commits the whole batch there is no local "stop after
    // current": hiding this old button avoids claiming to cancel durable
    // commands. A server cancellation action requires its own contract.
    view.batchStopButton.hidden = true;
    view.select.value = ids[0];
    renderBatchReview(view);
    return submitDurableBatch(view, batch, ids);
  }

  // A lost submit response has no Operation ID. Manual confirmation first
  // inspects Core's journal, then reuses the exact original idempotency key,
  // source, action and frozen metadata. Core replays an existing Operation.
  function confirmMissingAdmission(view) {
    const attempt = view.attempt;
    if (!isCurrent(view) || !attempt || attempt.operationId ||
        attempt.pending || view.admissionConfirming || !attempt.key)
      return Promise.resolve();
    view.admissionConfirming = true;
    view.refreshButton.disabled = true;
    view.lastManualCheck = '';
    view.importFeedbackText.textContent =
      'Core-Auftragsprotokoll wird geprüft. Falls keine Zuordnung vorliegt, ' +
      'wird die ursprüngliche Anfrage mit derselben Kennung bestätigt …';
    return recoverBatchAdmission(view, attempt).then(function (found) {
      if (found || !isCurrent(view) || view.attempt !== attempt) return null;
      const session = global.VdrSuiteBrowserSession;
      if (!session || typeof session.restore !== 'function' ||
          typeof session.csrfHeaders !== 'function') throw {status: 401};
      return Promise.resolve(session.restore()).then(function () {
        if (!isCurrent(view) || view.attempt !== attempt) return null;
        return publicClient().submitMediaImport({
          backendId: view.backendId, sourceId: attempt.sourceId,
          idempotencyKey: attempt.key,
          ...(attempt.videoDecision ? {videoDecision: attempt.videoDecision} : {}),
          ...(attempt.frozenMetadata ? {metadata: attempt.frozenMetadata} : {}),
          ...(attempt.historicalReference ? {historicalRetry: attempt.historicalReference} : {}),
          credentials: 'same-origin', headers: session.csrfHeaders()
        });
      });
    }).then(function (response) {
      if (!isCurrent(view) || view.attempt !== attempt ||
          attempt.operationId || !response) return;
      const operation = response.data;
      if (!operation ||
          !/^op_[A-Za-z0-9_-]+$/.test(operation.operationId) ||
          operation.backendId !== view.backendId)
        throw new Error('Ungültige Auftragsbestätigung');
      attempt.operationId = operation.operationId;
      attempt.state = operation.state || 'accepted';
      attempt.lastStatusError = '';
      const batch = view.batch;
      if (batch && batch.remaining[0] === attempt.sourceId) {
        batch.waiting = attempt.operationId;
        const row = batch.review && batch.review.rows.find(function (item) {
          return item.sourceId === attempt.sourceId;
        });
        if (row) {
          row.state = 'running';
          if (batch.kind === 'delete') renderDeleteBatch(view, batch);
          else view.batchReview = batch.review;
        }
      }
    }).catch(function (error) {
      if (!isCurrent(view) || view.attempt !== attempt) return;
      const reason = error && Number.isInteger(error.status)
        ? 'HTTP ' + error.status : 'Verbindung oder Antwort nicht bestätigt';
      attempt.lastStatusError = 'Auftragsannahme nicht bestätigt: ' + reason;
      view.lastManualCheck = 'Bestätigung nicht möglich (' + reason +
        '). Derselbe Auftrag kann erneut bestätigt werden.';
    }).finally(function () {
      view.admissionConfirming = false;
      if (isCurrent(view) && view.attempt === attempt) showAttempt(view);
    });
  }

  function readOperation(view, manual) {
    if (!isCurrent(view) || !view.attempt) return Promise.resolve();
    if (!view.attempt.operationId)
      return manual && !view.attempt.pending
        ? confirmMissingAdmission(view) : Promise.resolve();
    if (view.reading) {
      // Merge hints arriving during a GET into one additional read.
      view.operationReadQueued = true;
      if (manual) {
        view.manualCheckQueued = true;
        view.importFeedbackText.textContent =
          'Status wird nach der laufenden Abfrage erneut geprüft …';
      }
      return Promise.resolve();
    }
    const checkedAttempt = view.attempt;
    view.reading = true;
    if (manual) {
      view.manualCheckQueued = false;
      view.importFeedbackText.textContent = 'Vorgangsstatus wird abgefragt …';
    }
    return publicClient().getOperation({
      operationId: view.attempt.operationId,
      credentials: 'same-origin', cache: 'no-store'
    }).then(function (response) {
      if (!isCurrent(view) || view.attempt !== checkedAttempt) return;
      const operation = response && response.data;
      if (!operation || operation.operationId !== view.attempt.operationId ||
          operation.backendId !== view.backendId ||
          typeof operation.state !== 'string') {
        throw new Error('Ungültige Operationsantwort');
      }
      const previousState = view.attempt.state;
      view.attempt.state = operation.state;
      rememberRecentImportResult(view, checkedAttempt, operation);
      updateInlineDeleteAvailability(view);
      view.attempt.lastStatusRead = new Date().toLocaleTimeString('de-DE');
      view.attempt.lastStatusError = '';
      view.attempt.sourceCleanup = typeof operation.sourceCleanup === 'string'
        ? operation.sourceCleanup : '';
      view.attempt.failureCode = typeof operation.failureCode === 'string'
        ? operation.failureCode : '';
      enableOperationBrowsing(view);
      if (manual) {
        view.lastManualCheck = 'Zuletzt geprüft: ' +
          new Date().toLocaleTimeString('de-DE') + ' – ' +
          operationLabel(operation.state, view.attempt.videoDecision);
      }
      renderImportFeedback(view);
      // Lock reason, status check and button follow an unresolved or
      // verified-failed result immediately.
      if (operation.state === 'outcome_unknown' ||
          ['failed_verified', 'failed_before_dispatch'].includes(operation.state)) updatePreview(view);
      const recordingConfirmed = operation.state === 'succeeded' &&
        (!view.attempt.videoDecision || view.attempt.videoDecision === 'local');
      if (recordingConfirmed && !view.batch &&
          view.attempt.metadataSelection && !view.attempt.metadataStarted) {
        view.attempt.metadataStarted = true;
        if (view.attempt.frozenMetadata &&
            view.attempt.frozenMetadata.startsWith('v2|')) {
          // One writer: Core's existing Recording readback now applies
          // the frozen metadata from its durable import operation.
          // Never create a competing second browser-side assignment POST.
          view.attempt.metadataFeedback =
            'TMDb-Daten im Importauftrag gespeichert. ' +
            'Die Suite-Zuordnung wird nach dem VDR-Readback serverseitig abgeschlossen.';
          renderImportFeedback(view);
        } else {
          // Legacy/browser-only selections keep the previous behavior.
          void applyImportedMetadata(view, view.attempt);
        }
      }
      if (operation.state === 'succeeded') {
        const markerAction = view.attempt.videoDecision;
        const confirmedText = recordingConfirmed
          ? 'Import abgeschlossen ✓ – VDR-Aufnahme bestätigt'
          : markerAction === 'delete_duplicate'
            ? 'Aufgeräumt ✓ – „' + view.attempt.sourceLabel + '“ gelöscht; VDR-Aufnahme bleibt'
          : markerAction === 'duplicate'
            ? 'Dublette erkannt ✓ – Quelle als .duplicate markiert'
          : 'Dateiaktion abgeschlossen ✓ – ' +
              operationLabel(operation.state, markerAction);
        completedOperations[view.backendId] = confirmedText;
        view.completedNotice.textContent = confirmedText;
        view.completedNotice.classList.toggle('is-failed', false);
        view.completedNotice.hidden = false;
      }
      if (recordingConfirmed) {
        // Core only reaches 'succeeded' for a recording after committed
        // recording-cache readback. Keep a historical operation reference
        // only: a fixed inventory source ID may later refer to new bytes.
        confirmedImports[view.backendId + '|' + view.attempt.sourceId] = {
          operationId: operation.operationId,
          possiblePcReturn: view.attempt.pcReturn === true
        };
      }
      const possibleReturnCompleted = recordingConfirmed && view.attempt.pcReturn === true;
      const cleanup = recordingConfirmed && typeof operation.sourceCleanup === 'string'
        ? cleanupLabel(operation.sourceCleanup) : '';
      const failure = importFailureLabel(view.attempt.failureCode);
      report(view, operationLabel(operation.state, view.attempt.videoDecision) +
        (failure ? ' Ursache: ' + failure : '') +
        (possibleReturnCompleted
          ? ' Möglicher PC-Rücklauf: VDR-Readback bestätigt den Import ' +
            'der neuen Datei, nicht ihre Medienidentität mit dem geparkten Original.'
          : '') + (cleanup ? ' ' + cleanup : ''), false);
      view.operationDetail.textContent =
        'Vorgang ' + operation.operationId + ' · ' + operation.state +
        (cleanup ? ' · ' + cleanup : '') +
        (failure ? ' · Ursache: ' + failure : '');
      // A failed automatic duplicate marker is a completed file action,
      // not an ongoing film import. Do not freeze the entire media browser.
      // Keep the outcome visible; never retry this source automatically.
      if (!view.batch && view.attempt.videoDecision === 'duplicate' &&
          ['rejected', 'conflict', 'failed_before_dispatch',
           'failed_verified', 'cancelled'].includes(operation.state)) {
        const failureText = 'Dubletten-Markierung fehlgeschlagen (' +
          operation.state + '). Die vorhandene VDR-Aufnahme bleibt erhalten. ' +
          'Filmauswahl und Quellenaktionen sind wieder freigegeben.';
        completedOperations[view.backendId] = failureText;
        view.completedNotice.textContent = failureText;
        view.completedNotice.classList.toggle('is-failed', true);
        appendReceiptCheck(view, view.completedNotice, view.attempt,
          view.attempt.sourceLabel || view.attempt.sourceId);
        view.operationDetail.textContent = '';
        view.completedNotice.hidden = false;
        delete activeAttempts[view.backendId];
        view.attempt = null;
        view.refreshButton.hidden = true;
        view.newButton.hidden = true;
        view.reloadButton.disabled = false;
        return loadSources(view).then(function () {
          if (isCurrent(view) && !view.searchInput.disabled)
            report(view, failureText, true);
        });
      }
      if (terminalState(operation.state) && !view.batch) {
        view.newButton.hidden = false;
      }
      // Preserve the initiating batch context: advanceBatch() may finish
      // the final item and set view.batch to null. A single-import source
      // refresh at that moment would clear the completed batch review.
      const wasBatchOperation = Boolean(view.batch);
      if (view.batch) advanceBatch(view, operation);
      // A successful explicit release must be reflected in the source list.
      // For a parked .pc_encode original, open ONLY its uniquely matched,
      // newly unmarked source for the usual independent codec preview.
      // No local encoding or second operation starts automatically.
      if (!view.batch && operation.state === 'succeeded' &&
          view.attempt.videoDecision === 'release') {
        const releasedId = view.attempt.sourceId;
        const original = view.allMarked.find(function (item) {
          return item.sourceId === releasedId;
        });
        const pcOriginal = original && markerSuffix(original) === 'pc_encode'
          ? {folder: original.folder,
             label: original.label.slice(0, -'.pc_encode'.length)}
          : null;
        delete activeAttempts[view.backendId];
        view.attempt = null;
        view.refreshButton.hidden = true;
        view.newButton.hidden = true;
        view.reloadButton.disabled = false;
        return loadSources(view).then(function () {
          if (!isCurrent(view)) return;
          if (!pcOriginal) {
            report(view, 'Markierung ausdrücklich freigegeben – noch nicht importiert. ' +
              'Die aktuelle Importliste wurde neu geladen.');
            return;
          }
          const matches = view.allOrdinary.filter(function (item) {
            return item.folder === pcOriginal.folder &&
              item.label === pcOriginal.label;
          });
          if (matches.length !== 1) {
            report(view, 'PC-Markierung ausdrücklich freigegeben – noch nicht importiert. ' +
              'Die Datei bitte in der ' +
              'aktualisierten Liste auswählen und auf Importfähigkeit prüfen.');
            return;
          }
          view.select.value = matches[0].sourceId;
          refreshSelectedPreview(view, true);
          setMobilePane(view, 'details');
          report(view, 'PC-Markierung ausdrücklich freigegeben – noch nicht importiert. ' +
            'Die Datei wird erneut ' +
            'technisch geprüft. Danach kannst du die lokale H.264-Umkodierung ' +
            'auswählen und ausdrücklich bestätigen; es wurde noch nicht importiert.');
        });
      }
      if (!wasBatchOperation && !view.batch && operation.state === 'succeeded' &&
          (view.attempt.videoDecision === 'duplicate' ||
           view.attempt.videoDecision === 'delete_duplicate')) {
        // Core has verified the marker operation; refresh the source inventory
        // to show the actual Rectools filename, not an imagined local status.
        const finishedId = view.attempt.sourceId;
        const deletedDuplicate = view.attempt.videoDecision === 'delete_duplicate';
        const previousReview = view.batchReview;
        const remaining = view.duplicateQueue.slice();
        delete activeAttempts[view.backendId];
        view.attempt = null;
        view.refreshButton.hidden = true;
        view.newButton.hidden = true;
        view.reloadButton.disabled = false;
        if (deletedDuplicate) hideConfirmedDeletedSource(view, finishedId);
        return loadSources(view).then(function () {
          if (!isCurrent(view)) return;
          if (deletedDuplicate)
            report(view, 'Doppelte Quelldatei gelöscht. Die VDR-Aufnahme bleibt erhalten.');
          if (previousReview) {
            const row = previousReview.rows.find(function (entry) {
              return entry.sourceId === finishedId;
            });
            if (row && row.state === 'duplicate') row.state = 'marked';
            previousReview.sourceGeneration = view.sourcesGeneration;
            view.batchReview = previousReview;
            view.duplicateQueue = remaining;
            view.duplicateReviewPending = remaining.length > 0;
            renderBatchReview(view);
            view.resumeDuplicateReview = remaining.length > 0;
          }
        });
      }
      // Readback-confirmed import: refresh the list once, without a page reload.
      const refreshImportedSources = recordingConfirmed && !wasBatchOperation &&
        operation.sourceCleanup !== 'pending' &&
        !view.attempt.inventoryRefreshStarted;
      if (refreshImportedSources) view.attempt.inventoryRefreshStarted = true;
      const awaitingCleanup = recordingConfirmed &&
        operation.sourceCleanup === 'pending';
      // The verified Core readback is final, even after a six-hour encode.
      if (terminalState(operation.state) && !awaitingCleanup)
        closeOperationEvents(view);
      if (operation.state === 'outcome_unknown' && !view.batch &&
          (manual || previousState !== 'outcome_unknown'))
        return refreshHistoricalRetryOffer(view, checkedAttempt);
      if (refreshImportedSources) {
        checkedAttempt.inventoryRefreshReport = view.message.textContent;
        // The Agent catalog may lag Core success. Use its already established
        // change event and one initial readback, not a second retry loop.
        return queueSourceRefresh(view);
      }
    }).catch(function (error) {
      if (!isCurrent(view) || view.attempt !== checkedAttempt) return;
      checkedAttempt.lastStatusError = operationError(error) +
        (error && Number.isInteger(error.status)
          ? ' (HTTP ' + error.status + ')' : '');
      updateOperationDiagnostics(view);
      if (view.batch) {
        // One transient GET error is not a failed import. Keep the exact
        // batch/Operation pinned: SSE or a manual read can still confirm it.
        // Never dispatch the following episode without Core success readback.
        report(view, 'Statusabfrage vorübergehend fehlgeschlagen. ' +
          (view.batch.kind === 'delete'
            ? 'Die Sammellöschung wartet auf die Bestätigung der aktuellen Datei. '
            : 'Der Sammelimport wartet auf die Bestätigung der aktuellen Folge. ') +
          'Keine neue Dateiaktion gestartet.', true);
      } else {
        report(view, operationError(error), true);
      }
      if (manual) {
        view.lastManualCheck = 'Letzte Abfrage fehlgeschlagen: ' +
          operationError(error) + ' Kein neuer Import gestartet.';
        renderImportFeedback(view);
      }
    }).finally(function () {
      // A confirmed marker may replace/remove the attempt while its read
      // finishes. Always release this view's read state before comparing
      // attempt identity; otherwise subsequent imports never get polled.
      view.reading = false;
      // If film B was selected while A finished, unblock B automatically.
      if (isCurrent(view) && view.attempt === checkedAttempt) {
        if (releaseCompletedAttemptForNextSource(view, view.select.value)) {
          updatePreview(view);
        } else if (mayBrowseWithUnknownOutcome(view) &&
            view.select.value && view.select.value !== checkedAttempt.sourceId) {
          pinUnknownOnSourceChange(view, view.select.value);
          updatePreview(view);
        }
      }
      // Refresh existing source-specific buttons on every status-read
      // completion. Never leave an outdated disabled state in the DOM.
      if (isCurrent(view)) updateInlineDeleteAvailability(view);
      // A successful marker deliberately clears the completed attempt after
      // its inventory readback. Resume the NEXT independently verified
      // duplicate before the old-attempt identity guard; that guard only
      // protects the previous operation's manual reads and batch continuation.
      if (isCurrent(view) && view.resumeDuplicateReview && !view.attempt) {
        view.resumeDuplicateReview = false;
        nextConfirmedDuplicate(view);
      }
      if (isCurrent(view) && view.attempt === checkedAttempt &&
          view.deleteBatchRefreshPending && checkedAttempt.state === 'succeeded') {
        view.deleteBatchRefreshPending = false;
        delete activeAttempts[view.backendId];
        view.attempt = null;
        view.refreshButton.hidden = true;
        view.newButton.hidden = true;
        return loadSources(view).then(function () {
          if (!isCurrent(view)) return;
          renderDeleteBatch(view, {review: view.deleteBatchReview});
          report(view, 'Sammellöschung abgeschlossen. ' +
            'Die gelöschten Quellen wurden erneut eingelesen. ' +
            'Alle VDR-Aufnahmen bleiben erhalten.');
        });
      }
      if (view.attempt !== checkedAttempt) return;
      if (isCurrent(view) && view.manualCheckQueued && view.attempt &&
          view.attempt.operationId) {
        view.manualCheckQueued = false;
        view.operationReadQueued = false;
        return readOperation(view, true);
      }
      if (isCurrent(view) && view.operationReadQueued &&
          !(view.batch && view.batch.resumeNext)) {
        view.operationReadQueued = false;
        return readOperation(view);
      }
      view.operationReadQueued = false;
      const batch = view.batch;
      if (!isCurrent(view) || !batch || !batch.resumeNext ||
          !view.attempt || view.attempt.state !== 'succeeded')
        return;
      batch.resumeNext = false;
      delete activeAttempts[view.backendId];
      view.attempt = null;
      view.reads = 0;
      view.refreshButton.hidden = true;
      view.newButton.hidden = true;
      view.select.value = batch.remaining[0];
      report(view, batch.completed + ' von ' + batch.total +
        ' bestätigt. Nächste Quelle wird geprüft …');
      if (batch.durable) {
        const next = batch.operations[batch.completed];
        if (!next || next.sourceId !== batch.remaining[0]) {
          stopBatch(view, 'Core-Auftrag für nächste Quelle nicht bestätigt.');
          return;
        }
        view.attempt = {sourceId: next.sourceId,
          sourceLabel: view.sourceTitles[next.sourceId] || next.sourceId,
          key: '', operationId: next.operationId,
          state: next.state || 'accepted', videoDecision: '',
          pending: false, recovered: true, metadataStarted: false};
        activeAttempts[view.backendId] = view.attempt;
        batch.waiting = next.operationId;
        showAttempt(view); // GET + SSE only; never another POST.
        return;
      }
      return startImport(view);
    });
  }

  function currentAttemptView(view, attempt) {
    if (isCurrent(view) && view.attempt === attempt) return view;
    if (current && isCurrent(current) && current.backendId === view.backendId &&
        current.attempt === attempt) return current;
    return null;
  }

  // Use only an exact provider selection and the already verified target
  // folder. The existing Recording metadata API remains the sole writer.
  // No browser-generated native file path, new metadata database or replayed
  // import is introduced.
  function importMetadataSelection(view, plan, source) {
    const candidate = view.onlineSelected;
    if (!plan || !source || !candidate ||
        typeof plan.targetFolder !== 'string' || !plan.targetFolder ||
        !validRelativeFolder(plan.targetFolder) ||
        candidate.providerId !== 'tmdb' || typeof candidate.externalId !== 'string' ||
        !/^[0-9]{1,16}$/.test(candidate.externalId)) return null;
    const coordinates = episodeCoordinates(source);
    const episode = candidate.kind === 'episode' && view.onlineSeries &&
      view.onlineSeries.kind === 'series' &&
      view.onlineSeries.providerId === 'tmdb' &&
      candidate.externalNamespace === 'tv-episode' &&
      candidate.parentExternalId === view.onlineSeries.externalId &&
      coordinates.episode !== null &&
      candidate.seasonNumber === coordinates.season &&
      candidate.episodeNumber === coordinates.episode;
    const movie = candidate.kind === 'movie' && view.onlineKind === 'movie' &&
      candidate.externalNamespace === 'movie';
    if (!episode && !movie) return null;
    return {
      folder: plan.targetFolder, title: plan.title,
      candidate: {
        providerId: candidate.providerId,
        externalNamespace: candidate.externalNamespace,
        externalId: candidate.externalId,
        mediaType: episode ? 'episode' : 'movie',
        title: candidate.title,
        seriesTitle: episode ? view.onlineSeries.title : '',
        originalTitle: candidate.originalTitle || '',
        overview: candidate.overview || '',
        releaseDate: candidate.releaseDate || '',
        posterReference: episode && view.onlineSeries.posterReference
          ? view.onlineSeries.posterReference : candidate.posterReference || '',
        seasonNumber: episode ? candidate.seasonNumber : 0,
        episodeNumber: episode ? candidate.episodeNumber : 0,
        expectedRevision: 0
      }
    };
  }

  // Freeze the already-found, exact TMDb episode/movie at admission.
  // No second TMDb request and no mandatory metadata step: offline import
  // uses the existing NFO/filename path without changing import availability.
  // ASCII percent encoding carries UTF-8 across the existing immutable
  // Core command and into the local worker without a new provider service.
  function frozenImportMetadata(view, selection) {
    if (!selection || !selection.candidate) return '';
    const candidate = selection.candidate;
    const episode = candidate.mediaType === 'episode';
    const movie = candidate.mediaType === 'movie';
    const series = episode && (arguments[2] || view.onlineSeries);
    if ((!episode && !movie) ||
        (episode && (!series || series.kind !== 'series' ||
          series.providerId !== 'tmdb' || !series.title)))
      return '';
    try {
      const enc = function (value) {
        return encodeURIComponent(String(value || '')).replace(/~/g, '%7E');
      };
      // v2 keeps the SAME pre-import TMDb response and adds its identity
      // and artwork reference for server-side assignment after readback.
      // A bad artwork reference is simply omitted, never a video import gate.
      // Existing v1 snapshots remain supported by the Core/Agent.
      const suppliedPoster = String(
        episode && series && series.posterReference
          ? series.posterReference : candidate.posterReference || '');
      const safePoster = /^\/[A-Za-z0-9_.-]{5,255}$/.test(suppliedPoster) &&
        !suppliedPoster.includes('..') ? suppliedPoster : '';
      const raw = ['v2', episode ? 'episode' : 'movie',
        enc(episode ? series.title : ''),
        enc(candidate.title),
        enc(String(candidate.overview || '').slice(0, 1100)),
        String(episode ? candidate.seasonNumber : 0),
        String(episode ? candidate.episodeNumber : 0),
        episode ? 'tv-episode' : 'movie',
        String(candidate.externalId),
        enc(safePoster)
      ].join('|');
      return raw.length <= 4096 ? raw : '';
    } catch (_) {
      return '';
    }
  }

  // Resolve the exact import target only when the operator explicitly
  // assigns TMDb data to an existing recording. A confirmed duplicate is
  // inspected read-only by the existing Agent: its duplicate branch returns
  // before ffprobe, without starting another import or marker operation.
  function resolveExistingRecordingMetadataSelection(view, plan, source) {
    if (!source || !plan || plan.status !== 'duplicate')
      return Promise.reject(new Error('Keine bestätigte Aufnahme'));
    if (plan.targetFolder)
      return Promise.resolve(importMetadataSelection(view, plan, source));
    const sourceId = source.sourceId;
    const generation = view.previewGeneration;
    const candidate = view.onlineSelected;
    const selectionCurrent = function () {
      return isCurrent(view) && view.previewGeneration === generation &&
        view.select.value === sourceId && view.onlineSelected === candidate;
    };
    if (!selectionCurrent())
      return Promise.reject(new Error('Die Medienauswahl hat sich geändert'));
    cancelReviewForManualPreview(view);
    suspendBackgroundPreview(view);
    cancelMetadataPreview(view);
    const request = {};
    request.settled = new Promise(function (resolve) { request.resolve = resolve; });
    view.metadataPreviewOwner = request;
    const valid = function () {
      return selectionCurrent() && view.metadataPreviewOwner === request;
    };
    const deadline = Date.now() + 80000;
    function read() {
      if (!valid())
        return Promise.reject(new Error('Die Medienauswahl hat sich geändert'));
      const revision = view.previewEventRevision;
      return Promise.resolve(publicClient().getMediaImportSourcePreview({
        backendId: view.backendId, sourceId: sourceId,
        credentials: 'same-origin', cache: 'no-store'
      })).then(function (response) {
        if (!valid()) throw new Error('Die Medienauswahl hat sich geändert');
        if (!response || response.backendId !== view.backendId ||
            response.sourceId !== sourceId)
          throw new Error('Aufnahmeziel nicht eindeutig bestätigt');
        if (response.state === 'pending')
          return waitForPreviewChange(view, 'metadataPreviewWait', revision, deadline, valid)
            .then(function (changed) {
              if (!changed) throw new Error('Aufnahmeziel nicht eindeutig bestätigt');
              return read();
            });
        if (!validMediaImportPreview(response, view.backendId, sourceId) ||
            response.status !== 'duplicate' || !response.targetFolder)
          throw new Error('Aufnahmeziel nicht eindeutig bestätigt');
        const selection = importMetadataSelection(view, response, source);
        if (!selection) throw new Error('TMDb-Auswahl passt nicht zur Episode');
        return selection;
      });
    }
    function awaitSelectedIdle() {
      if (!valid())
        return Promise.reject(new Error('Die Medienauswahl hat sich geändert'));
      if (view.selectedPreviewPending)
        return view.selectedPreviewSettled.then(awaitSelectedIdle);
      return read();
    }
    return awaitSelectedIdle().finally(function () {
      if (view.metadataPreviewOwner === request) {
        cancelMetadataPreview(view);
        resumeBackgroundChecks(view);
      }
    });
  }

  // The import has already succeeded in the native Recording readback.
  // This optional second step updates only Suite-owned descriptive metadata;
  // failed/offline metadata never changes the proven import outcome.
  function applyImportedMetadata(view, attempt) {
    const api = global.VdrSuiteClientApi;
    const selection = attempt.metadataSelection;
    if (!selection) return Promise.resolve();
    if (!api || typeof api.fetchClientRecordingFolder !== 'function' ||
        typeof api.requestJson !== 'function') {
      attempt.metadataFeedback = 'TMDb-Übernahme nicht verfügbar. ' +
        'Die VDR-Aufnahme bleibt erhalten.';
      if (isCurrent(view) && view.attempt === attempt)
        renderImportFeedback(view);
      return Promise.resolve();
    }
    const fail = function () {
      attempt.metadataFeedback = 'TMDb-Metadaten nicht übernommen. ' +
        'Die Aufnahme ist vorhanden; Zuordnung unter „Aufnahmen“ möglich.';
      if (isCurrent(view) && view.attempt === attempt)
        renderImportFeedback(view);
    };
    return Promise.resolve(api.fetchClientRecordingFolder({
      query: {
        backend: view.backendId, path: selection.folder,
        offset: 0, limit: 3, _: String(Date.now())
      },
      cache: 'no-store', credentials: 'same-origin'
    })).then(function (folder) {
      // The authoritative Recording cache must resolve this exact imported
      // folder to ONE recording. No fuzzy title or newest-date matching.
      const entries = folder && folder.recordings;
      if (!folder || folder.path !== selection.folder ||
          folder.cacheReady !== true || folder.recordingCount !== 1 ||
          !Array.isArray(entries) || entries.length !== 1)
        throw new Error('Recording target not uniquely resolved');
      const recording = entries[0];
      // The exact backend folder and one native .rec identity are stronger
      // than its mutable display title: T may have been corrected in VDR info.
      if (!recording ||
          typeof recording.backendNativeId !== 'string' ||
          !recording.backendNativeId.endsWith('.rec'))
        throw new Error('Recording identity did not match import');
      const browser = global.VdrSuiteBrowserSession;
      if (!browser || typeof browser.csrfHeaders !== 'function')
        throw new Error('Missing existing browser session');
      // The current folder projection already supplies the opaque identity.
      // Historical native-only rows use the existing exact indexed resolver,
      // never an inventory scan or a guessed title match.
      const canonical = /^rec_[0-9a-f]{32}$/;
      if ((folder.backendId && folder.backendId !== view.backendId) ||
          (recording.backendId && recording.backendId !== view.backendId))
        throw new Error('Recording backend did not match import');
      const direct = [recording.publicRecordingId, recording.recordingId, recording.id]
        .find(function (id) { return typeof id === 'string' && canonical.test(id); });
      const identity = direct || (typeof api.fetchClientRecordingIdentity === 'function'
        ? api.fetchClientRecordingIdentity({
          backendId: view.backendId, nativeId: recording.backendNativeId
        }) : null);
      const endpoint = '/api/v1/backends/' + encodeURIComponent(view.backendId) +
        '/recordings/metadata/';
      return Promise.resolve(identity).then(function (recordingId) {
        if (typeof recordingId !== 'string' || !canonical.test(recordingId))
          throw new Error('Canonical recording identity unavailable');
        return api.requestJson(endpoint + 'manual?recordingId=' + recordingId, {
          method: 'GET', cache: 'no-store', credentials: 'same-origin'
        }).then(function (current) {
          if (!current || current.backendId !== view.backendId ||
              current.recordingId !== recordingId ||
              (current.found !== true && current.found !== false) ||
              (current.found && (!Number.isSafeInteger(current.revision) || current.revision < 1)))
            throw new Error('Recording metadata revision unavailable');
          return api.requestJson(endpoint + 'assign', {
            method: 'POST',
            headers: Object.assign({'Content-Type': 'application/json'},
              browser.csrfHeaders()),
            body: JSON.stringify(Object.assign({}, selection.candidate, {
              recordingId: recordingId, expectedRevision: current.found ? current.revision : 0
            })),
            cache: 'no-store', credentials: 'same-origin'
          });
        });
      });
    }).then(function (response) {
      attempt.metadataFeedback = response && response.nativeInfoUpdated === true
        ? 'TMDb-Zuordnung und native VDR-info aktualisiert ✓.'
        : 'TMDb-Zuordnung in VDR-Suite gespeichert ✓. ' +
          'Native VDR-info noch nicht bestätigt.';
      if (isCurrent(view) && view.attempt === attempt)
        renderImportFeedback(view);
    }).catch(fail);
  }

  // Only fixed, actor-scoped codes from the durable Core/Agent result.
  // Shutdown vs crash cannot be determined from a lost FFmpeg process alone.
  function importFailureLabel(code) {
    const reasons = {
      execution_interrupted: 'Verarbeitung nach Agent- oder Systemunterbrechung nicht bestätigt. Ob Herunterfahren oder Absturz die Ursache war, ist nicht feststellbar.',
      expired_before_start: 'Auftrag vor Beginn der Verarbeitung abgelaufen.',
      worker_launch_failed: 'Der Import-/Encoder-Prozess konnte nicht gestartet werden.',
      worker_signaled: 'Der Import-/Encoder-Prozess wurde durch ein Signal beendet.',
      source_removal_uncertain: 'Das Dateisystem hat das Löschen nicht bestätigt. Quelle und Datenträger prüfen; es wird nicht erneut gelöscht.',
      worker_failed: 'Der Importprozess ist mit einem Fehler beendet worden; die genaue Fehlerursache ist nicht übermittelt worden.',
      pre_publication_failed: 'Der Worker meldet einen Fehler vor der Veröffentlichung. Eine automatische Freigabe erfordert einen gültigen Archiv- und Quellenbeleg.',
      publication_uncertain: 'Die Veröffentlichung wurde versucht; ihr Ergebnis ist nicht bestätigt.',
      historical_retry_preflight_refused: 'Kontrollierte Wiederholung gestoppt: Quelle oder Archiv konnten nicht vollständig geprüft werden. Der frühere Auftrag bleibt ungeklärt.',
      historical_retry_staging: 'Kontrollierte Wiederholung gestoppt: verbliebene Import-Arbeitsverzeichnisse gefunden. Nichts davon wurde gelöscht.',
      historical_retry_archive_changed: 'Kontrollierte Wiederholung gestoppt: das aktuelle Zielarchiv hat sich geändert.',
      historical_retry_source_changed: 'Kontrollierte Wiederholung gestoppt: die Quelldatei hat sich geändert.',
      historical_retry_recording_or_source: 'Kontrollierte Wiederholung gestoppt: möglicherweise passende Aufnahme gefunden oder Quelle geändert. Bitte prüfen.',
      historical_retry_lock_busy: 'Kontrollierte Wiederholung gestoppt: Import-Lock nicht verfügbar (anderer Worker oder Zugriffsproblem).',
      vdr_incompatible_video_profile: 'Das erzeugte Video entspricht nicht dem erforderlichen VDR-Profil.',
      invalid_media_encoding_settings: 'Die lokalen Encoder-Einstellungen sind ungültig.',
      worker_interrupted: 'Die Überwachung des Import-/Encoder-Prozesses wurde unerwartet unterbrochen.',
      worker_time_limit: 'Die maximale Verarbeitungszeit wurde erreicht (24 Stunden).',
      ffmpeg_timeout: 'FFmpeg hat die maximale Laufzeit überschritten.',
      ffmpeg_failed: 'FFmpeg konnte die Datei nicht verarbeiten (Remux oder Umkodierung).',
      ffmpeg_no_space: 'FFmpeg meldet fehlenden Speicherplatz.',
      ffmpeg_permission_denied: 'FFmpeg meldet fehlende Zugriffsrechte.',
      ffmpeg_read_only: 'FFmpeg meldet ein schreibgeschütztes Dateisystem.',
      ffmpeg_io_error: 'FFmpeg meldet einen Ein-/Ausgabefehler.',
      ffmpeg_audio_channel_layout: 'FFmpeg unterstützt die Audiokanalbelegung nicht.',
      ffmpeg_encoder_open_failed: 'FFmpeg konnte den Encoder nicht öffnen.',
      ffmpeg_mux_header_failed: 'FFmpeg konnte den Container-Header nicht schreiben.',
      ffmpeg_invalid_data: 'FFmpeg meldet ungültige Mediendaten.',
      index_missing_or_empty: 'Der erzeugte VDR-Aufnahmeindex fehlt oder ist leer.',
      source_changed: 'Die Quelldatei hat sich während des Imports geändert.',
      snapshot_remove_failed: 'Die private Arbeitskopie konnte nicht entfernt werden.',
      title_directory_create_failed: 'Der VDR-Zielordner konnte nicht angelegt werden.',
      destination_duplicate: 'Eine passende Zielaufnahme existiert bereits.',
      promotion_failed: 'Die Veröffentlichung im VDR-Aufnahmeordner ist fehlgeschlagen.',
      promotion_unsupported_or_invalid: 'Das Dateisystem hat die Aufnahme-Veröffentlichung nicht unterstützt oder abgelehnt.',
      promotion_permission_denied: 'Fehlende Rechte beim Veröffentlichen der Aufnahme.',
      promotion_destination_exists: 'Das Ziel der Veröffentlichung existiert bereits.',
      promotion_cross_device: 'Die Veröffentlichung würde Dateisystemgrenzen überschreiten.',
      promotion_read_only: 'Das Zieldateisystem ist schreibgeschützt.',
      promotion_no_space: 'Zu wenig Speicherplatz für die Veröffentlichung.',
      filesystem_permission_denied: 'Das Dateisystem meldet fehlende Rechte.',
      filesystem_read_only: 'Das Dateisystem ist schreibgeschützt.',
      filesystem_error: 'Das Dateisystem meldet einen Fehler.',
      filesystem_no_space: 'Das Dateisystem meldet fehlenden Speicherplatz.',
      destination_symlink: 'Der Zielordner enthält einen symbolischen Link.',
      destination_not_directory: 'Das Aufnahmeziel ist kein Ordner.',
      output_missing: 'Die verarbeitete Mediendatei fehlt oder ist leer.',
      output_size_limit: 'Die Ausgabedatei hat die Größenbegrenzung erreicht.',
      output_duration_mismatch: 'Die Laufzeit der Ausgabedatei stimmt nicht mit der Quelle überein.',
      output_video_codec_mismatch: 'Der Video-Codec der Ausgabedatei stimmt nicht.',
      output_video_profile_mismatch: 'Das Videoprofil der Ausgabe ist nicht VDR-kompatibel.',
      output_transport_audio_invalid: 'Der MPEG-TS-Container oder die Tonspur ist nicht VDR-kompatibel.',
      subtitle_budget_exhausted: 'Für die Untertitel-Arbeitsdatei reicht der Platz nicht.',
      subtitle_track_count_mismatch: 'Die Anzahl der Untertitelspuren stimmt nicht.',
      destination_hierarchy_invalid: 'Die Zielordnerstruktur ist ungültig.',
      destination_component_invalid: 'Ein Bestandteil des Zielpfads ist ungültig.',
      subtitle_inventory_failed: 'Die Bitmap-Untertitel konnten nicht geprüft werden.',
      subtitle_output_invalid: 'Die Untertitel-Ausgabedatei fehlt oder ist unvollständig.',
      source_probe_failed: 'FFprobe konnte die Quelldatei oder ihre Spuren nicht prüfen.',
      duration_probe_failed: 'Die Medienlaufzeit konnte nicht verifiziert werden.',
      import_lock_busy: 'Der Backend-Import-Lock wird bereits verwendet. Bei älteren Workern kann auch ein Zugriffsproblem vorliegen.',
      import_lock_permission_denied: 'Der Import-Lock im Aufnahmeverzeichnis kann wegen fehlender Rechte nicht geöffnet werden.',
      import_lock_read_only: 'Der Import-Lock liegt auf einem schreibgeschützten Dateisystem.',
      import_lock_open_failed: 'Die Import-Lock-Datei im Aufnahmeverzeichnis konnte nicht geöffnet werden.',
      import_lock_acquire_failed: 'Der Import-Lock konnte nicht erworben werden (kein bestätigter konkurrierender Auftrag).',
      source_extension_unsupported: 'Die Dateiendung der Quelle wird nicht unterstützt.',
      subtitle_readback_mismatch: 'Die verarbeiteten Untertitel stimmen nicht mit der Quelle überein.',
      source_outside_root: 'Die Quelldatei liegt außerhalb des Importordners.',
      metadata_changed: 'Die Metadaten der Quelle wurden während des Imports geändert.',
      staging_create_failed: 'Das private Import-Arbeitsverzeichnis konnte nicht erstellt werden.',
      vdr_index_failed: 'Die Verarbeitung scheiterte beim Erzeugen des VDR-Aufnahmeindex.'
    };
    return Object.prototype.hasOwnProperty.call(reasons, code)
      ? reasons[code] : '';
  }

  // Native indeterminate progress: the existing public Operation API reports
  // phases but no byte count, percentage or ETA. Elapsed time is factual.
  function renderOperationProgress(view) {
    if (!view.operationProgress) return;
    const attempt = view.attempt;
    view.operationProgress.hidden = !attempt && !view.submitting;
    if (view.operationProgress.hidden) return;
    const state = attempt ? attempt.state : '';
    const completed = Boolean(attempt && terminalState(state));
    // outcome_unknown may later reconcile to succeeded, but it is NOT a
    // running progress phase. Keep SSE/GET alive without animating forever.
    const uncertain = state === 'outcome_unknown' ||
      Boolean(attempt && !attempt.pending && !attempt.operationId);
    view.operationProgressBar.hidden = completed || uncertain;
    const elapsed = attempt && attempt.startedAt
      ? Math.max(0, Math.floor((Date.now() - attempt.startedAt) / 1000)) : 0;
    const duration = Math.floor(elapsed / 60) + ':' +
      String(elapsed % 60).padStart(2, '0');
    const kind = attempt && attempt.videoDecision === 'delete_duplicate'
      ? 'Löschen' : attempt && !isRecordingImport(attempt)
        ? 'Dateiaktion' : 'Import';
    const phase = !attempt || attempt.pending ? 'Anfrage wird gesendet'
      : !attempt.operationId ? 'Antwort fehlt'
      : state === 'accepted' || state === 'queued' ? 'Wartet auf Ausführung'
      : state === 'dispatching' ? 'Ausführung läuft'
      : state === 'executed_unverified' ? 'Bestätigung läuft'
      : state === 'succeeded' ? 'Bestätigt abgeschlossen'
      : terminalState(state) ? operationLabel(state, attempt.videoDecision)
      : state === 'outcome_unknown' ? 'Ergebnis ungewiss' : 'Status wird geprüft';
    view.operationProgressText.textContent = kind + ' · ' +
      (attempt && attempt.sourceLabel ? attempt.sourceLabel + ' · ' : '') +
      phase + (uncertain
        ? ' · Status prüfen, nicht erneut starten'
        : ' · Verstrichen: ' + duration +
          (completed ? '' : ' · Restzeit unbekannt'));
    if (!completed && !uncertain) scheduleElapsedTick(view);
  }

  // Local clock only: no request is made. One timer per view, which ends with
  // the running phase or when the view is replaced.
  function scheduleElapsedTick(view) {
    if (view.elapsedTimer) return;
    view.elapsedTimer = global.setTimeout(function () {
      view.elapsedTimer = null;
      if (isCurrent(view)) renderOperationProgress(view);
    }, 1000);
  }

  // Display the established Core operation in ordinary language, right
  // beside the preview action. This does not start or retry operations.
  function renderImportFeedback(view) {
    if (!view.importFeedback) return;
    const attempt = view.attempt;
    // A previous operation's green success must not describe a new import
    // whose outcome is still unknown. Its history remains in the ledger.
    if (view.completedNotice &&
        (view.submitting || (attempt && attempt.state !== 'succeeded')))
      view.completedNotice.hidden = true;
    view.importFeedback.hidden = !view.submitting && !attempt;
    renderOperationProgress(view);
    if (view.importFeedback.hidden) return;
    const marker = attempt && ['desktop', 'skip', 'duplicate', 'release',
      'delete_duplicate'].includes(attempt.videoDecision);
    const noun = marker ? 'Dateiaktion' : 'Import';
    const state = attempt && attempt.state || '';
    const titles = {
      accepted: noun + ' angenommen',
      queued: noun + ' wartet auf Verarbeitung',
      dispatching: noun + ' läuft',
      executed_unverified: noun + ' ausgeführt – Bestätigung läuft',
      succeeded: noun + ' abgeschlossen ✓',
      rejected: noun + ' abgelehnt',
      conflict: noun + ' – Konflikt',
      failed_before_dispatch: noun + ' fehlgeschlagen',
      failed_verified: noun + ' fehlgeschlagen',
      cancelled: noun + ' abgebrochen',
      outcome_unknown: 'Ergebnis ungewiss – nicht erneut starten'
    };
    const descriptions = {
      accepted: 'Der Auftrag ist angenommen. Der Status aktualisiert sich automatisch.',
      queued: 'Der Import wartet auf den Start. Diese Anzeige aktualisiert sich automatisch.',
      dispatching: marker
        ? 'Die Dateiaktion wird ausgeführt.'
        : 'Die Aufnahme wird verarbeitet. Diese Anzeige aktualisiert sich automatisch.',
      executed_unverified: marker
        ? 'Die Dateiaktion wurde ausgeführt. Die abschließende Bestätigung steht noch aus.'
        : 'Die Datei ist verarbeitet. Wir prüfen noch, ob die Aufnahme im VDR angekommen ist.',
      succeeded: attempt && attempt.videoDecision === 'delete_duplicate'
        ? 'Die doppelte Quelldatei wurde gelöscht. Die VDR-Aufnahme bleibt erhalten.'
        : marker ? 'Die Dateiaktion wurde bestätigt.'
        : 'Die Aufnahme ist im VDR vorhanden.',
      rejected: 'Der Auftrag wurde nicht angenommen.',
      conflict: 'Ein Konflikt verhindert die Bestätigung der Ausführung.',
      failed_before_dispatch: 'Die Ausführung wurde nicht gestartet.',
      failed_verified: marker ? 'Der Fehlschlag ist bestätigt.' : 'Der Fehlschlag ist bestätigt. Ein neuer Import ist nach erneuter Vorschau möglich.',
      cancelled: 'Der Auftrag wurde abgebrochen.',
      outcome_unknown: attempt && attempt.videoDecision === 'delete_duplicate'
        ? 'Ob die Datei gelöscht wurde, ist nicht bestätigt. Nicht erneut löschen. ' +
          'Mit „Status prüfen“ den bestehenden Auftrag abfragen.'
        : 'Der Import kann bereits fertig sein, die Aufnahme ist aber noch nicht bestätigt. ' +
          'Nicht erneut importieren. Mit „Status prüfen“ den bestehenden Auftrag abfragen.'
    };
    view.importFeedbackTitle.textContent = !attempt
      ? 'Aktion wird vorbereitet'
      : attempt.pending ? 'Anfrage wird übermittelt'
      : !attempt.operationId ? 'Antwort ungewiss – nicht erneut starten'
      : titles[state] || 'Auftragsstatus wird geprüft';
    view.importFeedbackText.textContent = !attempt
      ? 'Quelle und Berechtigung werden geprüft. Noch kein neuer Auftrag bestätigt.'
      : attempt.pending ? 'Die Anfrage wurde gesendet; eine Antwort steht noch aus.'
      : !attempt.operationId
        ? 'Die Serverantwort fehlt. Mit „Status prüfen“ wird dieselbe Anfrage ' +
          'abgeglichen. Es wird kein zweiter Import angelegt.'
        : descriptions[state] || 'Mit „Status prüfen“ den vorhandenen Auftrag abfragen.';
    if (attempt && attempt.failureCode && importFailureLabel(attempt.failureCode))
      view.importFeedbackText.textContent +=
        ' Ursache: ' + importFailureLabel(attempt.failureCode);
    if (view.lastManualCheck && attempt && !attempt.pending)
      view.importFeedbackText.textContent += ' ' + view.lastManualCheck;
    if (attempt && attempt.sourceLabel && !terminalState(state))
      view.importFeedbackText.textContent =
        '„' + attempt.sourceLabel + '“: ' + view.importFeedbackText.textContent;
    if (attempt && state === 'succeeded' && isRecordingImport(attempt)) {
      const cleanup = cleanupLabel(attempt.sourceCleanup);
      if (cleanup) view.importFeedbackText.textContent += ' ' + cleanup;
    }
    if (attempt && attempt.metadataFeedback)
      view.importFeedbackText.textContent += ' ' + attempt.metadataFeedback;
    if (attempt && state === 'outcome_unknown') {
      const sourceLabel = readableImportLabel(attempt.sourceLabel) ||
        readableImportLabel(view.sourceTitles[attempt.sourceId]) || 'Filmname nicht verfügbar';
      const action = attempt.videoDecision === 'duplicate'
        ? 'Dubletten-Markierung'
        : attempt.videoDecision === 'delete_duplicate'
          ? 'Quelldatei löschen'
          : attempt.videoDecision === 'desktop' ||
            attempt.videoDecision === 'skip' ||
            attempt.videoDecision === 'release'
            ? 'Dateimarkierung' : 'VDR-Import';
      view.importFeedbackText.textContent +=
        ' Betroffener Auftrag: ' + action + ' für „' + sourceLabel + '“' +
        '. Andere Filme können weiterhin angesehen und geprüft werden.';
    }
    updateOperationDiagnostics(view);
    view.importFeedback.className = 'media-import-import-feedback' +
      (state === 'succeeded' ? ' is-success'
        : attempt && (terminalState(state) || state === 'outcome_unknown')
          ? ' is-finished' : ' is-running');
  }

  function showAttempt(view) {
    view.select.disabled = view.sources.length === 0;
    view.startButton.disabled = true;
    view.selectedBatchButton.disabled = true;
    view.selectAllVisibleButton.disabled = true;
    view.localReencode.disabled = true;
    view.decision.disabled = true;
    view.markedSelect.disabled = true;
    view.releaseButton.disabled = true;
    view.reloadButton.disabled = false;
    view.searchInput.disabled = false;
    view.statusFilter.disabled = false;
    view.seasonFilter.disabled = false;
    view.operationDetail.textContent = view.attempt.operationId
      ? 'Vorgang ' + view.attempt.operationId
      : view.attempt.pending
        ? 'Import-Anfrage übermittelt, Serverantwort steht noch aus.'
        : 'Anfrage gesendet, Antwort nicht bestätigt.';
    view.refreshButton.hidden = false;
    view.refreshButton.textContent = 'Status prüfen';
    view.refreshButton.disabled = Boolean(view.attempt.pending || view.admissionConfirming);
    view.newButton.hidden = Boolean(view.batch) || !terminalState(view.attempt.state);
    view.batchStopButton.hidden = !view.batch || Boolean(view.batch.durable);
    if (view.batch && view.batch.review) {
      if (view.batch.kind === 'delete') renderDeleteBatch(view, view.batch);
      else {
        view.batchReview = view.batch.review;
        renderBatchReview(view);
      }
    }
    // The same operation indicator is always visible after owner remounts.
    if (view.attempt.videoDecision === 'delete_duplicate') {
      view.previewCard.replaceChildren(
        element('h5', 'media-import-preview-title', 'Dublette aus Importquelle löschen'),
        view.importFeedback);
      renderImportFeedback(view);
    } else {
      renderPreviewCard(view, view.previewResult,
        view.allOrdinary.find(function (item) {
          return item.sourceId === view.attempt.sourceId;
        }));
    }
    // Replace the pre-import instruction as well as the badge. The existing
    // read-only preview can remain visible, but never ask for another POST.
    if (view.preview && view.select.value === view.attempt.sourceId)
      view.preview.textContent =
        'Der bestehende Auftrag wird im Vorgangsstatus angezeigt. ' +
        'Keinen zweiten Import auslösen.';
    // Remount after a known unknown outcome remains browsable even when
    // the current Agent/Core status request times out again.
    enableOperationBrowsing(view);
    updateInlineDeleteAvailability(view);
    if (view.attempt.operationId) {
      ensureOperationEvents(view);
      readOperation(view); // Initial one-time readback, not polling.
    } else if (view.attempt.pending) {
      report(view, 'Import-Anfrage läuft. Bis zur Serverantwort keinen weiteren Import starten.');
    } else {
      report(view, 'Auftragsstatus ungewiss: Serverantwort fehlt. Mit „Status prüfen“ dieselbe Anfrage abgleichen. ' +
        'Nicht erneut importieren.', true);
    }
  }

  function validRelativeFolder(folder) {
    if (typeof folder !== 'string' || folder.length > 512 ||
        /[\\\r\n\x00-\x1f\x7f]/.test(folder) ||
        folder.startsWith('/') || folder.endsWith('/')) return false;
    return !folder || folder.split('/').every(function (part) {
      return part.length > 0 && part !== '.' && part !== '..';
    });
  }

  function validLocalArtwork(value) {
    if (typeof value !== 'string' || value.length > 349600) return false;
    const image = /^(data:image\/(?:jpeg|png|webp);base64,)([A-Za-z0-9+/]+={0,2})$/.exec(value);
    if (!image || image[2].length % 4 !== 0) return false;
    return (image[1] === 'data:image/jpeg;base64,' && image[2].startsWith('/9j/')) ||
      (image[1] === 'data:image/png;base64,' && image[2].startsWith('iVBORw0KGgo')) ||
      (image[1] === 'data:image/webp;base64,' && image[2].startsWith('UklGR'));
  }


  // TMDb search and preview remain transient and do not modify local NFO.
  // MT.META6 freezes one exact, already-found episode/movie in the existing
  // Core import payload only when the user starts that import.
  function resetOnline(view) {
    ++view.onlineSeq;
    view.onlineItems = [];
    view.onlineSelected = null;
    view.onlineSeries = null;
    view.onlineSeason = null;
    view.onlineMode = 'search';
    view.onlineQuery = '';
    view.onlineStatus = '';
    view.onlinePending = false;
    view.onlineAuto = false;
    view.onlineAutoSelected = false;
    view.onlineUserControlled = false;
  }

  function onlineValid(item, kind, series, season) {
    const namespaces = {movie: 'movie', series: 'tv',
      season: 'tv-season', episode: 'tv-episode'};
    return Boolean(item && item.providerId === 'tmdb' && item.kind === kind &&
      item.externalNamespace === namespaces[kind] &&
      typeof item.externalId === 'string' &&
      /^[0-9]{1,16}$/.test(item.externalId) &&
      typeof item.title === 'string' && item.title.length > 0 &&
      item.title.length <= 512 &&
      (typeof item.overview === 'string' && item.overview.length <= 16384) &&
      (typeof item.releaseDate === 'string' && item.releaseDate.length <= 64) &&
      (kind !== 'season' ||
        (series && item.parentExternalId === series.externalId &&
         Number.isInteger(item.seasonNumber) && item.seasonNumber >= 0)) &&
      (kind !== 'episode' ||
        (series && season && item.parentExternalId === series.externalId &&
         item.seasonNumber === season.seasonNumber &&
         Number.isInteger(item.episodeNumber) && item.episodeNumber > 0)));
  }

  function onlineImageUrl(backendId, candidate) {
    if (!candidate || !['movie', 'tv', 'tv-season', 'tv-episode']
        .includes(candidate.externalNamespace) ||
        !/^[0-9]{1,16}$/.test(candidate.externalId || '') ||
        typeof candidate.posterReference !== 'string' ||
        !/^\/[A-Za-z0-9_.-]{5,255}$/.test(candidate.posterReference) ||
        candidate.posterReference.includes('..')) return '';
    const path = '/api/backends/' + encodeURIComponent(backendId) +
      '/settings/series-artwork/candidate-image?externalNamespace=' +
      encodeURIComponent(candidate.externalNamespace) +
      '&externalId=' + encodeURIComponent(candidate.externalId) +
      '&posterReference=' + encodeURIComponent(candidate.posterReference);
    const resolver = global.VdrSuitePublicUrl;
    return resolver && typeof resolver.resolvePath === 'function'
      ? resolver.resolvePath(path) : path;
  }

  function onlineLookup(view, endpoint, payload, kind) {
    if (!isCurrent(view) || view.onlinePending ||
        !view.sources.includes(view.select.value)) return Promise.resolve();
    const seq = ++view.onlineSeq;
    const sourceId = view.select.value;
    view.onlinePending = true;
    view.onlineItems = [];
    view.onlineSelected = null;
    view.onlineStatus = 'Online-Treffer werden gesucht …';
    updatePreview(view);
    const session = global.VdrSuiteBrowserSession;
    const csrf = session && typeof session.csrfHeaders === 'function'
      ? session.csrfHeaders() : {};
    const route = '/api/v1/backends/' + encodeURIComponent(view.backendId) +
      '/recordings/metadata/' + endpoint;
    return Promise.resolve().then(function () {
      const api = global.VdrSuiteClientApi;
      if (!api || typeof api.requestJson !== 'function')
        throw new Error('Metadaten-API fehlt');
      return api.requestJson(route, {
        method: 'POST',
        headers: Object.assign({'Content-Type': 'application/json'},
          csrf && typeof csrf === 'object' ? csrf : {}),
        body: JSON.stringify(payload),
        cache: 'no-store',
        credentials: 'same-origin'
      });
    }).then(function (data) {
      if (!isCurrent(view) || seq !== view.onlineSeq ||
          sourceId !== view.select.value) return;
      view.onlinePending = false;
      if (!data || data.providerId !== 'tmdb' || data.providerAvailable !== true ||
          !Array.isArray(data.candidates) || data.candidates.length > 20) {
        view.onlineStatus = 'Keine gültige Online-Antwort. Lokale Informationen bleiben erhalten.';
      } else {
        view.onlineItems = data.candidates.filter(function (item) {
          return onlineValid(item, kind, view.onlineSeries, view.onlineSeason);
        });
        view.onlineStatus = view.onlineItems.length
          ? 'TMDb-Treffer gefunden. Eindeutige Episoden werden automatisch zugeordnet.'
          : 'Kein passender Treffer. Lokale Metadaten bleiben erhalten.';
      }
      updatePreview(view);
      return view.onlineItems.slice();
    }).catch(function (error) {
      if (!isCurrent(view) || seq !== view.onlineSeq ||
          sourceId !== view.select.value) return;
      view.onlinePending = false;
      view.onlineStatus = error && (error.status === 401 || error.status === 403)
        ? 'Keine Berechtigung zur TMDb-Suche; lokale Daten bleiben verfügbar.'
        : 'TMDb nicht erreichbar oder nicht eingerichtet; lokale Daten bleiben verfügbar.';
      updatePreview(view);
      return [];
    });
  }

  // Use the existing TMDb search -> seasons -> episodes API after selecting
  // one recognized series episode. No import, metadata write or automatic
  // selection of an ambiguous provider result is authorized here.
  function normalizedSeriesName(value) {
    return String(value || '').normalize('NFKC').toLocaleLowerCase('de')
      .replace(/[^\p{L}\p{N}]+/gu, ' ').replace(/\s+/g, ' ').trim();
  }

  function autoIdentifyEpisode(view, source) {
    if (view.onlineUserControlled) return;
    const identity = sourceMetadataIdentity(source);
    const coords = identity;
    const hints = identity.titleHints;
    const year = identity.year;
    if (coords.episode === null || !hints.length ||
        !view.sources.includes(source.sourceId)) return;
    const sourceId = source.sourceId;
    const generation = view.previewGeneration;
    const active = function () {
      return isCurrent(view) && view.onlineAuto &&
        generation === view.previewGeneration && view.select.value === sourceId;
    };
    const api = global.VdrSuiteClientApi;
    if (!api || typeof api.requestJson !== 'function') return;
    const session = global.VdrSuiteBrowserSession;
    const csrf = session && typeof session.csrfHeaders === 'function'
      ? session.csrfHeaders() : {};
    view.onlineAuto = true;
    view.onlineKind = 'series';
    view.onlineQuery = hints[0].title;
    view.onlinePending = true;
    view.onlineStatus = 'TMDb-Folge wird vom Metadata Core zugeordnet …';
    updatePreview(view);
    // Both title hints go through the SAME Public-v1 Core resolver, not
    // separate frontend TMDb matchers. Only an explicit not_found may try
    // the next source-derived hint. Ambiguous/provider errors never turn
    // into a guessed match or an implicit import.
    function resolveHint(index) {
      if (index >= hints.length)
        return Promise.resolve({matched: {status: 'not_found'}, hint: null});
      return Promise.resolve(api.requestJson(
        '/api/v1/backends/' + encodeURIComponent(view.backendId) +
        '/metadata/resolve', {
          method: 'POST',
          headers: Object.assign({'Content-Type':'application/json'},
            csrf && typeof csrf === 'object' ? csrf : {}),
          body: JSON.stringify({
            title: hints[index].title, kind: 'series',
            seasonNumber: coords.season, episodeNumber: coords.episode,
            ...(identity.episodeTitle ? {episodeTitle: identity.episodeTitle} : {}),
            ...(year ? {year: year} : {})
          }),
          cache: 'no-store', credentials: 'same-origin'
        })).then(function (matched) {
          if (active() && matched && matched.status === 'not_found' &&
              index + 1 < hints.length) return resolveHint(index + 1);
          return {matched: matched, hint: hints[index]};
        });
    }
    Promise.resolve().then(function () {
      return active() ? resolveHint(0) : null;
    }).then(function (resolved) {
      if (!active() || !resolved) return;
      view.onlinePending = false;
      const matched = resolved.matched;
      if (!matched || matched.status !== 'matched' ||
          matched.mediaType !== 'episode' ||
          !matched.series || !matched.episode ||
          !onlineValid(matched.series, 'series') ||
          matched.episode.providerId !== 'tmdb' ||
          matched.episode.kind !== 'episode' ||
          matched.episode.externalNamespace !== 'tv-episode' ||
          matched.episode.parentExternalId !== matched.series.externalId ||
          matched.episode.seasonNumber !== coords.season ||
          matched.episode.episodeNumber !== coords.episode) {
        view.onlineStatus = matched && matched.status === 'ambiguous'
          ? 'Mehrdeutige Serie oder Folge: Bitte den TMDb-Treffer manuell auswählen.'
          : 'Keine eindeutige TMDb-Folge erkannt. Manuelle Suche möglich.';
        updatePreview(view);
        return;
      }
      view.onlineQuery = resolved.hint.title;
      view.onlineSeries = matched.series;
      view.onlineSeason = {seasonNumber: coords.season};
      view.onlineMode = 'episodes';
      view.onlineItems = [matched.episode];
      view.onlineSelected = matched.episode;
      view.onlineAutoSelected = true;
      view.onlineStatus = 'TMDb eindeutig erkannt: Staffel ' +
        coords.season + ', Folge ' + coords.episode +
        '. Die vorhandenen Metadaten werden beim Importstart ' +
        'mit dem Auftrag übernommen.';
      updatePreview(view);
    }).catch(function () {
      if (!active()) return;
      view.onlinePending = false;
      view.onlineStatus = 'Automatischer TMDb-Abgleich fehlgeschlagen. Manuelle Suche möglich.';
      updatePreview(view);
    });
  }

  // A standalone film without a local poster should not require a manual
  // TMDb search just to display its cover. The same existing metadata API is
  // used; only one unambiguous exact title match is accepted.
  // Movies and episodes share the single Public-v1 Metadata Core resolver.
  // Browser lookup never guesses from TMDb search order, writes metadata or
  // performs a video import. Manual TMDb search remains a separate UI action.
  function autoIdentifyMovie(view, source, plan) {
    if (!source || !plan || plan.status !== 'ready' ||
        view.onlineKind !== 'movie' || view.onlineAuto ||
        view.onlineUserControlled) return;
    const identity = sourceMetadataIdentity(source, plan);
    const title = identity.fileTitle ||
      (identity.titleHints[0] && identity.titleHints[0].title) || '';
    if (title.length < 2 || title.length > 160) return;
    const sourceId = source.sourceId;
    const generation = view.previewGeneration;
    const active = function () {
      return isCurrent(view) && view.onlineAuto &&
        !view.onlineUserControlled && generation === view.previewGeneration &&
        view.select.value === sourceId;
    };
    const api = global.VdrSuiteClientApi;
    if (!api || typeof api.requestJson !== 'function') return;
    const session = global.VdrSuiteBrowserSession;
    const csrf = session && typeof session.csrfHeaders === 'function'
      ? session.csrfHeaders() : {};
    view.onlineAuto = true;
    view.onlineQuery = title;
    view.onlinePending = true;
    view.onlineStatus = 'TMDb-Film wird vom Metadata Core zugeordnet …';
    updatePreview(view);
    Promise.resolve().then(function () {
      if (!active()) return null;
      return api.requestJson(
        '/api/v1/backends/' + encodeURIComponent(view.backendId) +
        '/metadata/resolve', {
          method: 'POST',
          headers: Object.assign({'Content-Type': 'application/json'},
            csrf && typeof csrf === 'object' ? csrf : {}),
          body: JSON.stringify({
            title: title, kind: 'movie',
            ...(identity.year ? {year: identity.year} : {})
          }),
          cache: 'no-store', credentials: 'same-origin'
        });
    }).then(function (result) {
      if (!active() || !result) return;
      view.onlinePending = false;
      if (result.status === 'matched' && result.mediaType === 'movie' &&
          onlineValid(result.movie, 'movie')) {
        view.onlineSelected = result.movie;
        view.onlineAutoSelected = true;
        view.onlineStatus = 'TMDb-Film automatisch erkannt: ' +
          result.movie.title + '. Poster und bereits gefundene Metadaten ' +
          'werden für den Import übernommen.';
      } else {
        view.onlineStatus = result.status === 'ambiguous'
          ? 'Mehrdeutiger TMDb-Film. Eine manuelle Auswahl ist möglich.'
          : 'Kein eindeutiger TMDb-Film gefunden. Die lokale Vorschau bleibt erhalten.';
      }
      updatePreview(view);
    }).catch(function (error) {
      if (!active()) return;
      view.onlinePending = false;
      view.onlineStatus = error && (error.status === 401 || error.status === 403)
        ? 'Keine Berechtigung zur TMDb-Suche; lokale Daten bleiben verfügbar.'
        : 'TMDb nicht erreichbar oder nicht eingerichtet; lokale Daten bleiben verfügbar.';
      updatePreview(view);
    });
  }

  // One owner for read-only automatic film lookup. A cached ready preview
  // and an asynchronously completed technical preview must behave alike.
  function identifyVisibleReadyMovie(view, source, plan) {
    if (source && plan && plan.status === 'ready' &&
        view.onlineKind === 'movie' && !view.onlineAuto &&
        !view.onlineUserControlled)
      autoIdentifyMovie(view, source, plan);
  }

  function renderOnline(view, card, plan, source) {
    if (!source || !view.sources.includes(view.select.value)) return;
    const box = element('section', 'media-import-online');
    box.appendChild(element('h6', '', 'Online-Metadaten · TMDb (optional)'));
    box.appendChild(element('p', 'media-import-online-note',
      'Eindeutige TMDb-Daten werden nach bestätigtem Import über die bestehende Aufnahme-Metadatenzuordnung gespeichert. Das originale Video bleibt unverändert.'));
    const tools = element('div', 'media-import-online-tools');
    const coordinates = episodeCoordinates(source);
    const identity = sourceMetadataIdentity(source, plan);
    const seriesTitle = identity.titleHints.length
      ? identity.titleHints[0].title : '';
    // The currently browsed TMDb series is the primary context while choosing
    // a season/episode. Keep recognized local coordinates visible beneath it.
    if (view.onlineSeries && view.onlineMode !== 'search')
      box.appendChild(element('p', 'media-import-online-context',
        'Serie: ' + view.onlineSeries.title +
        (view.onlineSeason ? ' · Staffel ' + view.onlineSeason.seasonNumber : '')));
    if (coordinates.episode !== null) {
      box.appendChild(element('p', 'media-import-online-context',
        'Erkannt: Staffel ' + coordinates.season + ' · Folge ' +
        coordinates.episode));
    }
    const query = element('input', 'media-import-online-query');
    query.type = 'search';
    query.maxLength = 160;
    query.value = view.onlineQuery || seriesTitle ||
      (plan && plan.title) || source.label || '';
    query.setAttribute('aria-label', 'TMDb-Titel');
    query.addEventListener('input', function () {
      view.onlineQuery = query.value;
      view.onlineUserControlled = true;
    });
    tools.appendChild(query);
    const kind = element('select', 'media-import-online-kind');
    kind.setAttribute('aria-label', 'Medientyp');
    [['movie', 'Film'], ['series', 'Serie']].forEach(function (value) {
      const option = element('option', '', value[1]);
      option.value = value[0];
      kind.appendChild(option);
    });
    kind.value = view.onlineKind;
    kind.addEventListener('change', function () {
      if (!isCurrent(view)) return;
      const newKind = kind.value;
      const value = query.value;
      resetOnline(view);
      view.onlineUserControlled = true;
      view.onlineKind = newKind;
      view.onlineQuery = value;
      updatePreview(view);
    });
    tools.appendChild(kind);
    const search = element('button', 'media-import-online-search', 'TMDb suchen');
    search.type = 'button';
    search.disabled = view.onlinePending;
    search.addEventListener('click', function () {
      const value = String(query.value || '').trim();
      if (!isCurrent(view) || view.onlinePending) return;
      view.onlineQuery = value;
      if (value.length < 2 || value.length > 160) {
        view.onlineStatus = 'Mindestens zwei Zeichen für die Online-Suche eingeben.';
        updatePreview(view);
        return;
      }
      view.onlineUserControlled = true;
      view.onlineAuto = false;
      view.onlineAutoSelected = false;
      view.onlineMode = 'search';
      view.onlineSeries = null;
      view.onlineSeason = null;
      return onlineLookup(view, 'search',
        {query: value, kind: view.onlineKind, limit: 12}, view.onlineKind);
    });
    tools.appendChild(search);
    box.appendChild(tools);
    if (view.onlineStatus) {
      const status = element('p', 'media-import-online-status', view.onlineStatus);
      status.setAttribute('role', 'status');
      box.appendChild(status);
    }
    const list = element('div', 'media-import-online-results');
    view.onlineItems.forEach(function (candidate) {
      const result = element('article', 'media-import-online-result');
      result.appendChild(element('strong', '', candidate.title));
      result.appendChild(element('small', '',
        candidate.kind + ' · TMDb #' + candidate.externalId +
        (candidate.releaseDate ? ' · ' + candidate.releaseDate : '')));
      // The selected synopsis is shown once in the confirmation below.
      // Keep other candidates' text for comparison without repeating it.
      if (candidate.overview && candidate !== view.onlineSelected)
        result.appendChild(element('p', '', candidate.overview));
      const choose = element('button', 'media-import-online-choose',
        candidate.kind === 'movie' ? 'Film auswählen' :
          candidate.kind === 'episode' ? 'Episode auswählen' : 'Serie auswählen');
      choose.type = 'button';
      choose.disabled = view.onlinePending || candidate.kind === 'season';
      choose.addEventListener('click', function () {
        if (!isCurrent(view) || view.onlinePending ||
            !view.sources.includes(view.select.value)) return;
        const coords = episodeCoordinates(source);
        if (candidate.kind === 'series' && coords.episode !== null) {
          view.onlineStatus = 'Für diese Folge bitte Staffel und Episode auswählen.';
        } else if (candidate.kind === 'episode' && coords.episode !== null &&
            (coords.season !== candidate.seasonNumber ||
             coords.episode !== candidate.episodeNumber)) {
          view.onlineStatus = 'Episodenkennung passt nicht zur Quelle. Keine Zuordnung.';
        } else {
          view.onlineSelected = candidate;
          view.onlineUserControlled = true;
          view.onlineAuto = false;
          view.onlineAutoSelected = false;
          view.onlineStatus = 'TMDb-Treffer manuell ausgewählt – nur Vorschau, keine NFO-/VDR-Änderung.';
        }
        updatePreview(view);
      });
      result.appendChild(choose);
      if (candidate.kind === 'series' || candidate.kind === 'season') {
        const next = element('button', 'media-import-online-next',
          candidate.kind === 'series' ? 'Staffeln anzeigen' : 'Episoden anzeigen');
        next.type = 'button';
        next.disabled = view.onlinePending;
        next.addEventListener('click', function () {
          if (!isCurrent(view) || view.onlinePending) return;
          if (candidate.kind === 'series') {
            view.onlineSeries = candidate;
            view.onlineSeason = null;
            view.onlineMode = 'seasons';
            return onlineLookup(view, 'seasons',
              {seriesExternalId: candidate.externalId, limit: 20}, 'season');
          }
          if (!view.onlineSeries) return;
          view.onlineSeason = candidate;
          view.onlineMode = 'episodes';
          return onlineLookup(view, 'episodes', {
            seriesExternalId: view.onlineSeries.externalId,
            seasonNumber: candidate.seasonNumber, limit: 20
          }, 'episode');
        });
        result.appendChild(next);
      }
      list.appendChild(result);
    });
    box.appendChild(list);
    if (view.onlineSelected) {
      const selected = view.onlineSelected;
      const confirmed = element('div', 'media-import-online-confirmed');
      confirmed.appendChild(element('strong', '',
        (view.onlineAutoSelected
          ? (selected.kind === 'movie' ? 'Automatisch erkannter TMDb-Film: '
            : 'Automatisch erkannte TMDb-Episode: ')
          : 'Bestätigte TMDb-Vorschau: ') + selected.title));
      if (selected.overview)
        confirmed.appendChild(element('p', '', selected.overview));
      // renderPreviewCard() already presents the local or provider poster
      // (and any separate episode still) above the technical facts. A
      // second full-size image here produced a duplicate, oversized panel.
      // The selected title/plot remain visible even if its image fails.
      box.appendChild(confirmed);
    }
    card.appendChild(box);
  }

  function validMediaImportPreview(data, backendId, sourceId) {
    return Boolean(data && data.backendId === backendId &&
      data.sourceId === sourceId && data.state === 'ready' &&
      ['ready', 'duplicate', 'insufficient', 'unavailable'].includes(data.status) &&
      [data.sourceBytes, data.availableBytes, data.requiredBytes].every(
        function (n) { return Number.isSafeInteger(n) && n >= 0; }) &&
      typeof data.videoReencodeRequired === 'boolean' &&
      typeof data.targetFolder === 'string' &&
      (data.status === 'unavailable' || validPreviewTarget(data.targetFolder)) &&
      typeof data.videoCodec === 'string' && /^[a-z0-9_]{0,64}$/.test(data.videoCodec) &&
      typeof data.title === 'string' && data.title.length <= 120 &&
      (data.failureCode === undefined ||
        (typeof data.failureCode === 'string' && /^[a-z_]{0,40}$/.test(data.failureCode))) &&
      ['nfoOutline', 'nfoPlot', 'nfoGenre'].every(function (key) {
        return data[key] === undefined ||
          (typeof data[key] === 'string' && data[key].length <= 4096 &&
           !/[\r\n\x00-\x1f\x7f]/.test(data[key]));
      }) &&
      (data.nfoYear === undefined ||
        (typeof data.nfoYear === 'string' &&
         (data.nfoYear === '' || /^[0-9]{4}$/.test(data.nfoYear)))) &&
      (data.durationSeconds === undefined ||
        (Number.isSafeInteger(data.durationSeconds) &&
         data.durationSeconds >= 0 && data.durationSeconds <= 4294967295)) &&
      (data.status === 'unavailable' || data.title.length > 0));
  }

  function validPreviewTarget(folder) {
    return typeof folder === 'string' && folder.length > 0 &&
      folder.length <= 512 && !/[\\\r\n\x00-\x1f\x7f]/.test(folder) &&
      !folder.startsWith('/') && !folder.endsWith('/') &&
      folder.split('/').every(function (part) {
        return part.length > 0 && part !== '.' && part !== '..';
      });
  }

  // One existing authorized source endpoint; no client filesystem paths or
  // secondary scanner. Always discard partial pages when a snapshot changes.
  function readSourcePages(backendId) {
    const all = [];
    const seen = new Set();
    let partial = false;
    let stale = false;
    let scanError = '';
    const prefix = '/api/v1/backends/' + backendId + '/media-import-sources?cursor=';
    function page(cursor, count) {
      const options = readOptions(backendId);
      if (cursor) options.cursor = cursor;
      return publicClient().getMediaImportSources(options).then(function (response) {
        if (!response || !Array.isArray(response.items) ||
            response.items.length > 32 || count > 3)
          throw new Error('Ungültige Quellenliste');
        response.items.forEach(function (item) {
          if (!item || typeof item.sourceId !== 'string' ||
              !/^[A-Za-z0-9_-]{16,64}$/.test(item.sourceId) ||
              seen.has(item.sourceId) ||
              (item.folder !== undefined && !validRelativeFolder(item.folder)) ||
              (item.recordingStatus !== undefined &&
               !['recording_present', 'unverified'].includes(item.recordingStatus)) ||
              (item.label !== undefined &&
               (typeof item.label !== 'string' || !item.label ||
                item.label.length > 160 ||
                /[\/\\\r\n\x00-\x1f\x7f]/.test(item.label))))
            throw new Error('Ungültige Quellenliste');
          seen.add(item.sourceId);
          all.push(item);
        });
        if (all.length > MAX_IMPORT_FILMS)
          throw new Error('Mehr als 100 Importquellen in der Serverantwort');
        partial = partial || Boolean(response.meta && response.meta.partial);
        stale = stale || Boolean(response.meta && response.meta.stale);
        const link = response.links && response.links.next;
        scanError = (response.meta && response.meta.scanError) || scanError;
        if (!link) return {items: all, meta: {partial: partial, stale: stale, scanError: scanError}};
        if (typeof link !== 'string' || !link.startsWith(prefix) ||
            response.items.length !== 32 || count >= 3)
          throw new Error('Ungültige Scan-Fortsetzung');
        const next = link.slice(prefix.length);
        if (!/^mi1_[0-9]{1,20}_[0-9]{1,3}$/.test(next))
          throw new Error('Ungültige Scan-Fortsetzung');
        return page(next, count + 1);
      });
    }
    return page('', 0);
  }

  function batchSelectionBlocked(view) {
    return Boolean(view.batch || view.submitting || view.inspectingBatch ||
      (view.attempt && !mayBrowseWithUnknownOutcome(view)));
  }

  function sourceSelectionBlocked(view, id) {
    return Boolean(view.batch ||
      (visibleDuplicateIds(view).includes(id)
        ? duplicateDeleteUnresolved(view, id)
        : sourceUnresolved(view, id)) ||
      (view.attempt && !terminalState(view.attempt.state) &&
        !mayBrowseWithUnknownOutcome(view)));
  }

  function refreshSelectionAvailability(view) {
    const eligible = importableSourceIds(view).length;
    const blocked = batchSelectionBlocked(view);
    view.batchButton.disabled = blocked || eligible < 2 || eligible > MAX_IMPORT_FILMS;
    view.selectAllVisibleButton.disabled = blocked || eligible === 0;
    Array.from(view.selectionRows.children).forEach(function (row) {
      const id = row.dataset.sourceId;
      const checkbox = row.querySelector('.media-import-episode-check');
      if (!checkbox) return;
      checkbox.disabled = sourceSelectionBlocked(view, id);
      if (sourceUnresolved(view, id)) {
        view.checkedSourceIds.delete(id);
        if (duplicateDeleteUnresolved(view, id)) {
          view.checkedDuplicateIds.delete(id);
          checkbox.checked = false;
        }
      }
    });
    updateSelectionCount(view);
  }

  function updateSelectionCount(view) {
    const eligible = importableSourceIds(view);
    const count = eligible.filter(function (id) {
      return view.checkedSourceIds.has(id);
    }).length;
    const duplicates = visibleDuplicateIds(view).filter(function (id) {
      return !duplicateDeleteUnresolved(view, id);
    });
    const deleteCount = duplicates.filter(function (id) {
      return view.checkedDuplicateIds.has(id);
    }).length;
    view.selectionCount.textContent = 'Importauswahl: ' + count + ' von ' +
      eligible.length + ' · Löschauswahl (Dubletten): ' + deleteCount + ' von ' +
      duplicates.length;
    view.selectAllVisibleButton.textContent = count > 0 && count === eligible.length
      ? 'Importauswahl aufheben' : 'Alle sichtbaren Importfilme auswählen';
    if (!view.inspectingBatch) {
      view.selectedBatchButton.textContent = count === 1 ? 'Ausgewählten Film öffnen'
        : count > 1 ? count + ' Filme zum Import vorbereiten'
        : 'Ausgewählte Filme vorbereiten';
      view.selectedDeleteButton.textContent = deleteCount === 1 ? 'Ausgewählte Dublette löschen'
        : deleteCount > 1 ? deleteCount + ' Dubletten löschen'
        : 'Ausgewählte Dubletten löschen';
    }
    view.selectedDeleteButton.disabled = deleteCount === 0 || Boolean(view.batch) ||
      Boolean(view.attempt && !terminalState(view.attempt.state) &&
        !mayBrowseWithUnknownOutcome(view)) || view.submitting || view.inspectingBatch;
    view.selectedBatchButton.disabled = count === 0 || batchSelectionBlocked(view);
  }

  // MT.META1: presentation-only phone navigation. The same Core/Agent
  // source selection, preview, import and marker handlers remain the owner.
  function setMobilePane(view, pane) {
    if (!isCurrent(view) || !view.mobileButtons[pane]) return;
    view.root.dataset.mobilePane = pane;
    Object.keys(view.mobileButtons).forEach(function (name) {
      const button = view.mobileButtons[name];
      const active = name === pane;
      button.setAttribute('aria-pressed', active ? 'true' : 'false');
      button.className = 'media-import-mobile-switch' +
        (active ? ' is-active' : '');
    });
  }

  // META4: advisory grouping from authenticated relative folders and explicit
  // S01E02/Staffel 1 tokens only. Neither names nor grouping confer identity
  // or permission: the opaque sourceId remains the ONLY import selection.
  function episodeCoordinates(item) {
    const parts = (item.folder || '').split('/').filter(Boolean);
    const seasonName = parts.length &&
      /^(?:Staffel|Season)[ ._-]*(0?[1-9]|[1-9][0-9])$/i.exec(parts[parts.length - 1]);
    const filename = /(?:^|[\s._-])S(0?[1-9]|[1-9][0-9])E(0?[1-9]|[1-9][0-9]{1,2})(?=$|[\s._-])/i
      .exec(item.label || '');
    const named = /(?:^|[\s._-])(?:Staffel|Season)[\s._-]*(0?[1-9]|[1-9][0-9])[\s._-]+(?:Folge|Episode)[\s._-]*(0?[1-9]|[1-9][0-9]{1,2})(?=$|[\s._-])/i
      .exec(item.label || '');
    const folderSeason = seasonName ? Number(seasonName[1]) : null;
    const labelSeason = filename ? Number(filename[1]) :
      named ? Number(named[1]) : null;
    const season = folderSeason !== null && labelSeason !== null &&
      folderSeason !== labelSeason ? null :
      folderSeason !== null ? folderSeason : labelSeason;
    const folderEpisode = folderSeason !== null && !filename && !named
      ? /(?:^|[\s._-])(?:Folge|Episode)[\s._-]*(0?[1-9]|[1-9][0-9]{1,2})(?=$|[\s._-])/i.exec(item.label || '')
      : null;
    const episode = filename ? Number(filename[2]) :
      named ? Number(named[2]) :
      folderEpisode ? Number(folderEpisode[1]) : null;
    return {
      seriesPath: seasonName ? parts.slice(0, -1).join('/') : item.folder || '',
      season: season,
      episode: season !== null ? episode : null
    };
  }

  // A series episode can live directly in a generic import folder or in
  // an episode-named subfolder. The source filename still contains the
  // series identity ahead of SxxExx. This is only a TMDb search hint; the
  // exact provider series and episode must still be uniquely confirmed.

  // MT.META7.1: one side-effect-free observation of file and folder hints.
  // This is NOT a TMDb identity or an authorization decision. A confirmed
  // provider match still comes exclusively from the existing Metadata Core.
  function sourceMetadataIdentity(source, plan) {
    const label = String(source && source.label || plan && plan.title || '').trim();
    const folder = String(source && source.folder || '');
    const coordinates = episodeCoordinates(source || {});
    const isEpisode = coordinates.episode !== null;
    const filename = label.replace(/\.(?:mkv|mp4|ts|avi|mov|webm|m4v|php)$/i, '');
    const yearMatch = /\(((?:19|20)\d{2})\)/.exec(filename) ||
      /\(((?:19|20)\d{2})\)/.exec(folder);
    const nfoYear = plan && /^(?:19|20)\d{2}$/.test(String(plan.nfoYear || ''))
      ? Number(plan.nfoYear) : 0;
    const year = yearMatch ? Number(yearMatch[1]) : nfoYear;
    // External feeds use several vertical-stroke glyphs as language tags,
    // including the actual source label "┃DE┃" (U+2503), not just ASCII
    // "| DE |". Match a leading recognized language code only; an
    // unrelated vertical bar within a film or episode title is preserved.
    const languagePrefix = /^(?:\s*(?:[|│┃║¦｜▎]\s*(DE|EN|GER|ENG|FR|ES|IT|PT|NL)\s*[|│┃║¦｜▎]|\[\s*(DE|EN|GER|ENG|FR|ES|IT|PT|NL)\s*\]|\(\s*(DE|EN|GER|ENG|FR|ES|IT|PT|NL)\s*\)|(DE|EN|GER|ENG|FR|ES|IT|PT|NL)\s*[-_:|│┃║¦｜▎])\s*)+/i;
    const languageMatch = languagePrefix.exec(filename);
    const language = languageMatch
      ? languageMatch.slice(1).find(Boolean).toUpperCase() : '';
    const countries = [];
    const regionPattern = /\((US|UK|GB|DE|GER|FR|CA|AU|NL|IT|ES)\)/ig;
    let region;
    while ((region = regionPattern.exec(filename)) !== null)
      if (!countries.includes(region[1].toUpperCase()))
        countries.push(region[1].toUpperCase());

    function cleanTitle(value) {
      return String(value || '')
        .replace(/\.(?:mkv|mp4|ts|avi|mov|webm|m4v|php)$/i, '')
        .replace(languagePrefix, '')
        .replace(/\((?:19|20)\d{2}\)/g, ' ')
        .replace(/\((?:US|UK|GB|DE|GER|FR|CA|AU|NL|IT|ES)\)/gi, ' ')
        .replace(/[_]+/g, ' ')
        .replace(/\s+/g, ' ').replace(/^[\s._:-]+|[\s._:-]+$/g, '').trim();
    }
    const episodeMarker = isEpisode
      ? /(?:^|[\s._-])(?:S\d{1,2}E\d{1,3}|(?:Staffel|Season)[\s._-]*\d{1,2}[\s._-]+(?:Folge|Episode)[\s._-]*\d{1,3}|(?:Folge|Episode)[\s._-]*\d{1,3})(?=$|[\s._-])/i.exec(filename)
      : null;
    const filePart = episodeMarker
      ? filename.slice(0, episodeMarker.index) : isEpisode ? '' : filename;
    const fileTitle = cleanTitle(filePart);
    const parsedEpisodeTitle = episodeMarker
      ? cleanTitle(filename.slice(episodeMarker.index + episodeMarker[0].length))
      : '';
    // Some source labels append their original dotted filename after SxxExx.
    // That is not an episode title and must not be supplied as matching
    // evidence to the Metadata Core (e.g. Series.S01E06).
    const episodeTitleWithoutCoordinates = parsedEpisodeTitle.replace(
      /(?:^|[\s._-])S\d{1,2}E\d{1,3}(?=$|[\s._-])/gi, ' ');
    const episodeTitle = normalizedSeriesName(
      episodeTitleWithoutCoordinates) === normalizedSeriesName(fileTitle)
      ? '' : parsedEpisodeTitle;

    // A season folder is a coordinate, not a show name. Generic library,
    // genre/import roots also cannot become an automatic series title.
    const directories = folder.split('/').filter(Boolean);
    let folderTitle = '';
    for (let i = directories.length - 1; i >= 0; --i) {
      const name = directories[i];
      if (/^(?:Staffel|Season)[ ._-]*\d{1,2}$/i.test(name)) continue;
      if (/^(?:Serien|Series|TV|Shows|Filme|Movies|Eingang|Unsortiert|Import|Medien|Downloads|Video)$/i.test(name))
        break;
      folderTitle = cleanTitle(name);
      break;
    }
    const titleHints = [];
    const normalized = new Set();
    function addHint(title, origin) {
      const key = normalizedSeriesName(title);
      if (title.length < 2 || title.length > 160 || !key ||
          normalized.has(key)) return;
      normalized.add(key);
      titleHints.push({title: title, origin: origin});
    }
    addHint(fileTitle, 'filename');
    addHint(folderTitle, 'folder');
    return {
      kind: isEpisode ? 'series' : 'movie',
      fileTitle: fileTitle, folderTitle: folderTitle,
      titleHints: titleHints, year: year, language: language,
      countries: countries, season: coordinates.season,
      episode: coordinates.episode, episodeTitle: episodeTitle
    };
  }

  // Compatibility adapters for existing UI call sites. They cannot apply a
  // different title-cleaning rule than the single/batch metadata path.
  function batchSeriesTitleFromLabel(source) {
    return sourceMetadataIdentity(source).fileTitle;
  }

  function onlineSeriesSearchTitle(source) {
    const identity = sourceMetadataIdentity(source);
    return identity.folderTitle || (identity.titleHints[0] &&
      identity.titleHints[0].title) || '';
  }

  function renderSeasonChoices(view, searching) {
    const choices = view.seasonFilter;
    const eligible = view.allOrdinary.concat(view.allMarked).filter(function (item) {
      const folder = item.folder || '';
      return folder === view.folderPath ||
        folder.startsWith(view.folderPath + '/');
    });
    const seasons = Array.from(new Set(eligible.map(function (item) {
      return episodeCoordinates(item).season;
    }).filter(function (n) { return n !== null; }))).sort(function (a, b) { return a - b; });
    const unknown = eligible.some(function (item) {
      return episodeCoordinates(item).season === null;
    });
    const available = new Set(seasons.map(function (n) { return 's:' + n; }));
    if (unknown) available.add('other');
    if (!available.has(view.seasonKey)) view.seasonKey = '';
    choices.replaceChildren();
    const all = element('option', '', 'Alle Staffeln');
    all.value = '';
    choices.appendChild(all);
    seasons.forEach(function (season) {
      const option = element('option', '', 'Staffel ' + season);
      option.value = 's:' + season;
      choices.appendChild(option);
    });
    if (unknown) {
      const option = element('option', '', 'Ohne Staffelzuordnung');
      option.value = 'other';
      choices.appendChild(option);
    }
    choices.value = view.seasonKey;
    view.seasonLabel.hidden = searching || !view.folderPath ||
      (seasons.length === 0 && !unknown);
    const heading = view.folderPath ?
      view.folderPath.split('/').join(' › ') : 'Alle Medien';
    view.seriesCaption.textContent = 'Auswahl: ' + heading +
      ' · Staffelangaben nur bei eindeutigen Datei-/Ordnerkennungen';
  }

  // Build navigation only from previously validated Agent/Core relative
  // folders. This is NOT a server path resolver; clicks never send a path.
  function renderSourceFolders(view, searching) {
    const catalog = view.allOrdinary.concat(view.allMarked);
    const known = new Set(['']);
    catalog.forEach(function (item) {
      const parts = (item.folder || '').split('/').filter(Boolean);
      for (let i = 1; i <= parts.length; ++i)
        known.add(parts.slice(0, i).join('/'));
    });
    if (!known.has(view.folderPath)) view.folderPath = '';
    view.folderBreadcrumb.replaceChildren();
    view.folderList.replaceChildren();
    view.seriesGroups.replaceChildren();
    const navigate = function (path) {
      if (!isCurrent(view) || ((view.batch || view.attempt) &&
          !mayBrowseDuringOperation(view)) || !known.has(path))
        return;
      view.folderPath = path;
      view.seasonKey = '';
      view.searchInput.value = '';
      view.checkedSourceIds.clear();
      view.checkedDuplicateIds.clear();
      filterVisibleSources(view);
      setMobilePane(view, 'media');
    };
    const root = element('button', '', 'Importwurzeln');
    root.type = 'button';
    root.disabled = view.folderPath === '';
    root.addEventListener('click', function () { navigate(''); });
    view.folderBreadcrumb.appendChild(root);
    const parts = view.folderPath ? view.folderPath.split('/') : [];
    parts.forEach(function (name, i) {
      const path = parts.slice(0, i + 1).join('/');
      const part = element('button', '', name);
      part.type = 'button';
      part.disabled = path === view.folderPath;
      part.addEventListener('click', function () { navigate(path); });
      view.folderBreadcrumb.appendChild(part);
    });
    const children = Array.from(known).filter(function (path) {
      if (!path || path === view.folderPath) return false;
      const parent = path.lastIndexOf('/') < 0 ? '' :
        path.slice(0, path.lastIndexOf('/'));
      return parent === view.folderPath;
    }).sort(function (left, right) { return sourceCollator.compare(left, right); });
    children.forEach(function (path) {
      const name = path.slice(path.lastIndexOf('/') + 1);
      const button = element('button', 'media-import-folder', '📁 ' + name);
      button.type = 'button';
      button.addEventListener('click', function () { navigate(path); });
      view.folderList.appendChild(button);
    });
    view.folderList.hidden = searching || children.length === 0;
    view.folderBreadcrumb.hidden = known.size <= 1;

    // All groups are grounded in real relative source folders. Distinct
    // folders with identically named episodes MUST remain separate.
    const groups = new Map();
    catalog.forEach(function (item) {
      const group = episodeCoordinates(item).seriesPath;
      if (group && known.has(group)) groups.set(group, (groups.get(group) || 0) + 1);
    });
    Array.from(groups).sort(function (a, b) {
      return sourceCollator.compare(a[0], b[0]);
    }).forEach(function (entry) {
      const button = element('button', 'media-import-series-group',
        entry[0].split('/').join(' › ') + ' · ' + entry[1] + ' Dateien');
      button.type = 'button';
      button.dataset.folder = entry[0];
      button.setAttribute('aria-pressed', view.folderPath === entry[0] ? 'true' : 'false');
      button.addEventListener('click', function () { navigate(entry[0]); });
      view.seriesGroups.appendChild(button);
    });
    view.seriesGroups.hidden = searching || groups.size === 0;
  }

  // Background checks are read-only presentation hints, never import grants.
  // The Core has one preview slot per backend: a user's selected preview must
  // preempt this queue, not compete with another automatic request.
  function sourceTechnicalLabel(view, item) {
    if (item.recordingPresent)
      return '✓ Bereits importiert – VDR-Aufnahme vorhanden';
    const selected = view.select.value === item.sourceId &&
      view.sources.includes(item.sourceId);
    const plan = selected && view.previewResult &&
      view.previewResult.sourceId === item.sourceId ? view.previewResult : null;
    const checked = plan || view.previewCache.get(item.sourceId);
    if (checked) {
      if (checked.status === 'duplicate') return 'VDR-Aufnahme vorhanden';
      if (checked.status === 'unavailable')
        return previewFailureLabel(checked) || 'Prüfung nicht möglich';
      return '✓ Technisch geprüft · ' +
        (checked.status === 'insufficient' ? 'Speicherplatz fehlt'
          : checked.videoReencodeRequired ? 'Umkodierung nötig'
          : 'Direktimport möglich');
    }
    if (selected) {
      if (view.previewFailed) return 'Vorschau fehlgeschlagen';
      return view.previewStatus === 'Film wird geprüft …'
        ? 'Technische Prüfung läuft'
        : 'Prüfergebnis wird geladen';
    }
    const status = view.backgroundStates.get(item.sourceId);
    return status === 'running' ? 'Hintergrundprüfung läuft …'
      : status === 'duplicate' ? 'VDR-Dublette erkannt – bei Auswahl prüfen'
      : status === 'unavailable' ? 'Prüfung derzeit nicht möglich – manuell erneut prüfen'
      : 'Noch nicht technisch geprüft';
  }

  function ordinarySourceMeta(view, item) {
    const parked = parkedPcEncodeMatches(view, item);
    const pcHint = possiblePcReturn(view, item)
      ? ' · Möglicher PC-Encode-Rücklauf'
      : parked.length ? ' · PC-Encode-Zuordnung mehrdeutig' : '';
    const confirmed = confirmedImport(view, item.sourceId);
    const coords = episodeCoordinates(item);
    const episodeLabel = coords.episode !== null
      ? ' · S' + String(coords.season).padStart(2, '0') +
        'E' + String(coords.episode).padStart(2, '0') : '';
    return (item.folder ? item.folder.split('/').join(' › ') : 'Importwurzel') +
      episodeLabel + ' · ' + sourceTechnicalLabel(view, item) +
      (confirmed
        ? ' · Frühere VDR-Operation bestätigt; aktueller Quellinhalt ungeprüft'
        : '') + pcHint + (item.recordingPresent ? ' · Haken zur Löschauswahl' : '');
  }

  function updateBackgroundDisplay(view) {
    if (!isCurrent(view) || !view.backgroundNotice) return;
    const candidates = view.allOrdinary.filter(function (item) {
      return !item.recordingPresent;
    });
    const completed = candidates.filter(function (item) {
      return view.previewCache.has(item.sourceId) ||
        view.backgroundStates.get(item.sourceId) === 'duplicate';
    }).length;
    const errors = candidates.filter(function (item) {
      return view.backgroundStates.get(item.sourceId) === 'unavailable';
    }).length;
    const pending = Math.max(0, candidates.length - completed - errors);
    view.backgroundNotice.textContent = 'Technische Hintergrundprüfung: ' +
      completed + ' von ' + candidates.length + ' geprüft' +
      (pending ? ' · ' + pending + ' ausstehend' : '') +
      (errors ? ' · ' + errors + ' nicht prüfbar' : '') +
      '. Eine manuelle Auswahl hat Vorrang.';
    Array.from(view.selectionRows.children).forEach(function (row) {
      const item = view.allOrdinary.find(function (entry) {
        return entry.sourceId === row.dataset.sourceId;
      });
      if (!item) return;
      const label = Array.from(row.children).find(function (child) {
        return (child.className || '').split(' ').includes('media-import-episode-meta');
      });
      if (label) label.textContent = ordinarySourceMeta(view, item);
    });
  }

  function backgroundBlocked(view) {
    return Boolean(view.batch || view.submitting || view.inspectingBatch ||
      (view.attempt && !terminalState(view.attempt.state) &&
        !mayBrowseWithUnknownOutcome(view)) ||
      view.selectedPreviewPending || view.metadataPreviewOwner ||
      (view.select.value && !view.previewResult && !view.previewFailed));
  }

  function suspendBackgroundPreview(view) {
    if (view.backgroundReadOwner) {
      view.backgroundReadOwner.cancelled = true;
      const id = view.backgroundReadOwner.sourceId;
      if (view.backgroundStates.get(id) === 'running')
        view.backgroundStates.delete(id);
      updateBackgroundDisplay(view);
    }
    cancelPreviewWait(view, 'backgroundPreviewWait');
    view.backgroundResumeNeeded = true;
  }

  function resumeBackgroundChecks(view) {
    if (isCurrent(view) && view.backgroundResumeNeeded && !backgroundBlocked(view))
      scheduleBackgroundCheck(view, 100);
  }

  function scheduleBackgroundCheck(view, delay) {
    if (!isCurrent(view) || view.backgroundTimer !== null ||
        view.backgroundBusy) return;
    if (backgroundBlocked(view)) {
      // Resume from the existing preview/operation/selection transitions,
      // not a one-second timer repeatedly testing the same local state.
      view.backgroundResumeNeeded = true;
      return;
    }
    view.backgroundResumeNeeded = false;
    const generation = view.backgroundGeneration;
    const timer = global.setTimeout(function () {
      if (!isCurrent(view) || generation !== view.backgroundGeneration ||
          view.backgroundTimer !== timer) return;
      view.backgroundTimer = null;
      runBackgroundCheck(view, generation);
    }, delay);
    view.backgroundTimer = timer;
  }

  function runBackgroundCheck(view, generation) {
    if (!isCurrent(view) || generation !== view.backgroundGeneration ||
        view.backgroundBusy) return;
    if (backgroundBlocked(view)) {
      view.backgroundResumeNeeded = true;
      return;
    }
    const next = view.allOrdinary.find(function (item) {
      return !item.recordingPresent && !view.previewCache.has(item.sourceId) &&
        !['duplicate', 'unavailable'].includes(
          view.backgroundStates.get(item.sourceId));
    });
    if (!next) {
      view.backgroundResumeNeeded = false;
      updateBackgroundDisplay(view);
      return;
    }
    const id = next.sourceId;
    const selectedGeneration = view.previewGeneration;
    const readOwner = {cancelled: false, sourceId: id};
    const valid = function () {
      return isCurrent(view) && generation === view.backgroundGeneration &&
        selectedGeneration === view.previewGeneration &&
        view.backgroundReadOwner === readOwner && !readOwner.cancelled &&
        !backgroundBlocked(view);
    };
    view.backgroundReadOwner = readOwner;
    view.backgroundStates.set(id, 'running');
    view.backgroundBusy = true;
    updateBackgroundDisplay(view);
    const deadline = Date.now() + BACKGROUND_PREVIEW_WAIT_MS;
    function read() {
      if (!valid()) return Promise.resolve();
      const revision = view.previewEventRevision;
      return Promise.resolve(publicClient().getMediaImportSourcePreview({
        backendId: view.backendId, sourceId: id,
        credentials: 'same-origin', cache: 'no-store'
      })).then(function (data) {
        if (!valid()) return;
        if (!data || data.backendId !== view.backendId || data.sourceId !== id)
          throw new Error('Veraltete Hintergrundvorschau');
        if (data.state === 'pending') {
          // Keep this source until completion. An unrelated wait deadline
          // only marks it unavailable; it never sends another HTTP request.
          return waitForPreviewChange(view, 'backgroundPreviewWait', revision, deadline, valid)
            .then(function (changed) {
              if (!valid()) return;
              if (changed) return read();
              view.backgroundStates.set(id, 'unavailable');
            });
        }
        if (!validMediaImportPreview(data, view.backendId, id))
          throw new Error('Ungültige Hintergrundvorschau');
        if (data.status === 'ready' || data.status === 'insufficient') {
          view.previewCache.set(id, data);
          view.backgroundStates.delete(id);
        } else {
          // Duplicate discovery is a read-only label, NOT an automatic
          // source rename or Core mutation. The user can inspect it first.
          view.backgroundStates.set(id,
            data.status === 'duplicate' ? 'duplicate' : 'unavailable');
        }
      });
    }
    read().catch(function () {
      if (valid()) view.backgroundStates.set(id, 'unavailable');
    }).finally(function () {
      if (!isCurrent(view) || generation !== view.backgroundGeneration ||
          view.backgroundReadOwner !== readOwner) return;
      view.backgroundReadOwner = null;
      view.backgroundBusy = false;
      if (view.backgroundStates.get(id) === 'running')
        view.backgroundStates.delete(id);
      updateBackgroundDisplay(view);
      // One idle turn to inspect the NEXT unchecked source, never repeat
      // the pending source on a timer.
      scheduleBackgroundCheck(view, 300);
    });
  }

  function startBackgroundChecks(view) {
    if (!isCurrent(view)) return;
    if (view.backgroundTimer !== null) global.clearTimeout(view.backgroundTimer);
    view.backgroundTimer = null;
    ++view.backgroundGeneration;
    suspendBackgroundPreview(view);
    view.backgroundReadOwner = null;
    view.backgroundBusy = false;
    view.backgroundStates.clear();
    updateBackgroundDisplay(view);
    // The existing inventory is already visible and navigable before a
    // single read-only technical check begins.
    scheduleBackgroundCheck(view, 500);
  }

  // UX3 step 1: search/filter only the already authenticated, bounded
  // Agent/Core snapshot. No path guesses, filesystem requests or new grants.
  function filterVisibleSources(view, preserveSelection) {
    if (!isCurrent(view) || ((view.batch || view.attempt) &&
        !mayBrowseDuringOperation(view))) return;
    // An SSE inventory invalidation is presentation-only. Retain the live
    // selected preview/metadata when the exact source ID is still present.
    // Deliberate folder/filter changes and manual rescans still clear it.
    const retainedId = preserveSelection && view.select.value &&
      view.allOrdinary.some(function (source) {
        return source.sourceId === view.select.value;
      }) ? view.select.value : '';
    if (!retainedId) {
      clearSelectedPreviewWait(view);
      cancelMetadataPreview(view);
      ++view.previewGeneration;
      resetOnline(view);
      view.previewResult = null;
      view.previewStatus = '';
      view.previewFailed = false;
      view.previewRetryButton.hidden = true;
      // Filtering is navigation, not cancellation of a durable Core batch.
      if (!view.batch) resetBatchReview(view);
    }
    const query = String(view.searchInput.value || '').trim().toLowerCase();
    const mode = view.statusFilter.value;
    renderSourceFolders(view, Boolean(query));
    renderSeasonChoices(view, Boolean(query));
    const matches = function (item) {
      const labelMatches = !query ||
        (item.label || item.sourceId).toLowerCase().includes(query);
      // A selected folder shows all verified descendants; opening a series
      // reveals its episodes without drilling down to a leaf directory.
      const folder = item.folder || '';
      const folderMatches = Boolean(query) || !view.folderPath ||
        folder === view.folderPath || folder.startsWith(view.folderPath + '/');
      const details = episodeCoordinates(item);
      const seasonMatches = Boolean(query) || !view.seasonKey ||
        (view.seasonKey === 'other' ? details.season === null :
          view.seasonKey === 's:' + details.season);
      return labelMatches && folderMatches && seasonMatches;
    };
    const normal = mode === 'marked' ? [] :
      view.allOrdinary.filter(function (item) {
        return matches(item) && (mode !== 'imported' || item.recordingPresent);
      });
    const marked = mode === 'normal' ? [] :
      view.allMarked.filter(function (item) {
        return matches(item) && (mode !== 'imported' || markerSuffix(item) === 'duplicate');
      });
    view.sources = normal.map(function (item) { return item.sourceId; });
    view.markedSources = marked.map(function (item) { return item.sourceId; });

    view.select.replaceChildren();
    const blank = element('option', '', 'Film oder Serienfolge auswählen');
    blank.value = '';
    view.select.appendChild(blank);
    normal.forEach(function (item) {
      const option = element('option', '', readableMediaTitle(item.label || 'Film') +
        (item.recordingPresent ? ' ✓ Importiert' : ''));
      option.value = item.sourceId;
      view.select.appendChild(option);
    });
    view.select.value = retainedId && normal.some(function (item) {
      return item.sourceId === retainedId;
    }) ? retainedId : '';
    view.select.disabled = normal.length === 0;
    if (!view.select.value) {
      view.startButton.disabled = true;
      view.sourceDetails.textContent = '';
      view.preview.textContent = normal.length
        ? 'Filmtitel anklicken, um Details und Einzelaktionen zu öffnen.'
        : 'In diesem Ordner wurden keine passenden Filme gefunden. Anderen Ordner wählen oder Suche zurücksetzen.';
      renderPreviewCard(view, null, null);
      view.localReencode.checked = false;
      view.localReencode.disabled = true;
      view.decision.value = 'import';
      view.decision.disabled = true;
      view.choiceLabel.hidden = true;
      view.skipButton.hidden = true;
      view.skipButton.disabled = true;
      view.startButton.textContent = 'Import starten';
    }
    view.selectionRows.replaceChildren();
    normal.forEach(function (item) {
      const row = element('div', 'media-import-select-item' +
        (item.recordingPresent ? ' is-recording-present' : ''));
      row.dataset.sourceId = item.sourceId;
      const checkbox = element('input', 'media-import-episode-check');
      checkbox.type = 'checkbox';
      checkbox.checked = item.recordingPresent
        ? view.checkedDuplicateIds.has(item.sourceId)
        : view.checkedSourceIds.has(item.sourceId);
      checkbox.disabled = sourceSelectionBlocked(view, item.sourceId);
      checkbox.title = item.recordingPresent ? 'Für Löschauswahl' : 'Für Importauswahl';
      checkbox.setAttribute('aria-label', (item.recordingPresent
        ? 'Dublette zur Löschung auswählen: ' : 'Zum Import auswählen: ') + item.label);
      checkbox.addEventListener('change', function () {
        if (!isCurrent(view) || sourceSelectionBlocked(view, item.sourceId)) return;
        const selection = item.recordingPresent
          ? view.checkedDuplicateIds : view.checkedSourceIds;
        if (checkbox.checked) selection.add(item.sourceId);
        else selection.delete(item.sourceId);
        updateSelectionCount(view);
      });
      const open = element('button', 'media-import-episode-open',
        readableMediaTitle(item.label));
      open.type = 'button';
      open.title = 'Details und Einzelaktionen öffnen';
      open.addEventListener('click', function () {
        if (!isCurrent(view) || ((view.batch || view.attempt) &&
            !mayBrowseDuringOperation(view))) return;
        view.select.value = item.sourceId;
        view.markedSelect.value = '';
        view.releaseButton.disabled = true;
        view.releaseButton.hidden = true;
        view.sourceDetails.textContent = 'Auswahl-ID: ' + item.sourceId;
        refreshSelectedPreview(view);
        setMobilePane(view, 'details');
      });
      const parked = parkedPcEncodeMatches(view, item);
      const pcHint = possiblePcReturn(view, item)
        ? ' · Möglicher PC-Encode-Rücklauf'
        : parked.length ? ' · PC-Encode-Zuordnung mehrdeutig' : '';
      const confirmed = confirmedImport(view, item.sourceId);
      const coords = episodeCoordinates(item);
      const episodeLabel = coords.episode !== null
        ? ' · S' + String(coords.season).padStart(2, '0') +
          'E' + String(coords.episode).padStart(2, '0') : '';
      const meta = element('span', 'media-import-episode-meta',
        ordinarySourceMeta(view, item));
      row.appendChild(checkbox);
      row.appendChild(open);
      row.appendChild(meta);
      if (item.recordingPresent) {
        const remove = element('button',
          'media-import-delete-duplicate media-import-delete-duplicate-inline',
          'Dublette aus Importquelle löschen');
        remove.type = 'button';
        const reason = deleteBlockReason(view, item.sourceId);
        remove.disabled = Boolean(reason);
        remove.title = reason;
        remove.addEventListener('click', function () {
          if (!prepareIndependentDelete(view, item.sourceId)) return;
          view.select.value = item.sourceId;
          view.markedSelect.value = '';
          refreshSelectedPreview(view);
          return startImport(view, false, 'delete_duplicate');
        });
        row.appendChild(remove);
        const blocked = element('p', 'media-import-delete-blocked', reason);
        blocked.hidden = !reason;
        row.appendChild(blocked);
      }
      view.selectionRows.appendChild(row);
    });
    marked.forEach(function (item) {
      const marker = markerSuffix(item);
      const returns = pcEncodeCandidates(view, item);
      const returned = returns.length === 1 && possiblePcReturn(view, returns[0])
        ? returns[0] : null;
      const row = element('div', 'media-import-select-item media-import-marked-item');
      row.dataset.sourceId = item.sourceId;
      const open = element('button', 'media-import-episode-open',
        readableMediaTitle(item.label || 'Markierte Datei'));
      open.type = 'button';
      const chooseMarkedSource = function () {
        if (!isCurrent(view) || view.batch || view.attempt || view.submitting) return false;
        view.select.value = '';
        view.markedSelect.value = item.sourceId;
        view.releaseButton.disabled = false;
        view.releaseButton.hidden = false;
        refreshSelectedPreview(view);
        const statusText = marker === 'duplicate'
          ? 'Bereits als Duplikat markiert (.duplicate). Kein erneuter Import.'
          : marker === 'skipped' ? 'Von Rectools oder Media Tools übersprungen (.skipped).'
            : returned
              ? 'PC-Encode: möglicher Rücklauf als neue Datei gefunden.'
              : returns.length
                ? 'PC-Encode: mehrere gleichnamige Kandidaten, Zuordnung unklar.'
                : 'Wartet auf die extern umkodierte Datei (.pc_encode).';
        const hint = returned
          ? 'Neue Datei „' + returned.label +
            '“ ist ein separater Importkandidat. Sie wird beim Auswählen ' +
            'technisch geprüft. Gleicher Name ist noch kein Nachweis für ' +
            'identischen Inhalt. Die markierte Originaldatei bleibt erhalten.'
          : marker === 'pc_encode' && returns.length
            ? 'Mehrere mögliche Dateien haben denselben Titel und Ordner. ' +
              'Ohne eindeutige Zuordnung wird keine Datei automatisch gewählt, ' +
              'markiert oder gelöscht. Jede Quelle getrennt prüfen.'
            : marker === 'pc_encode'
              ? 'Alternativ die Datei hier ausdrücklich für lokale VDR-' +
                'Umkodierung freigeben. Nach der bestätigten Freigabe wird ' +
                'sie erneut technisch geprüft; H.264-Umkodierung und Import ' +
                'brauchen danach eine eigene Bestätigung. Für PC-Bearbeitung ' +
                'die neue Videodatei ohne .pc_encode im selben Ordner ablegen.'
            : 'Diese Rectools-Markierung wird respektiert; keine erneute ' +
              'Importausführung für die markierte Datei.';
        view.preview.textContent = statusText + ' ' + hint;
        view.previewCard.replaceChildren(
          element('h5', 'media-import-preview-title', item.label || 'Markierte Quelle'),
          element('div', 'media-import-preview-state is-marked', statusText),
          element('p', 'media-import-preview-hint', hint));
        view.deleteDuplicateButton.hidden = marker !== 'duplicate';
        view.deleteDuplicateButton.disabled = marker !== 'duplicate';
        if (marker === 'duplicate')
          view.previewCard.appendChild(view.deleteDuplicateButton);
        view.previewCard.appendChild(view.importFeedback);
        renderImportFeedback(view);
        setMobilePane(view, 'details');
        return true;
      };
      open.addEventListener('click', chooseMarkedSource);
      const coords = episodeCoordinates(item);
      const episodeLabel = coords.episode !== null
        ? ' · S' + String(coords.season).padStart(2, '0') +
          'E' + String(coords.episode).padStart(2, '0') : '';
      const meta = element('span', 'media-import-episode-meta',
        (item.folder ? item.folder.split('/').join(' › ') : 'Importwurzel') +
        episodeLabel + ' · ' + (marker === 'duplicate' ? 'Bereits vorhanden' :
          marker === 'skipped' ? 'Übersprungen' : returned
            ? 'PC-Version gefunden – noch prüfen' : returns.length
              ? 'PC-Rücklauf mehrdeutig' : 'Wartet auf PC-Bearbeitung'));
      if (marker === 'duplicate') {
        const checkbox = element('input', 'media-import-episode-check');
        checkbox.type = 'checkbox';
        checkbox.title = 'Für Löschauswahl';
        checkbox.setAttribute('aria-label', 'Dublette zur Löschung auswählen: ' + item.label);
        checkbox.checked = view.checkedDuplicateIds.has(item.sourceId);
        checkbox.disabled = sourceSelectionBlocked(view, item.sourceId);
        checkbox.addEventListener('change', function () {
          if (!isCurrent(view) || sourceSelectionBlocked(view, item.sourceId)) return;
          if (checkbox.checked) view.checkedDuplicateIds.add(item.sourceId);
          else view.checkedDuplicateIds.delete(item.sourceId);
          updateSelectionCount(view);
        });
        row.appendChild(checkbox);
      }
      row.appendChild(open);
      row.appendChild(meta);
      if (marker === 'pc_encode') {
        // Expose the existing explicit release operation directly in the
        // media list. The returned ordinary source must pass its own codec
        // preview and per-film local-reencode consent before import.
        const localRelease = element('button',
          'media-import-pc-local-release',
          'Für lokale VDR-Umkodierung freigeben');
        localRelease.type = 'button';
        localRelease.addEventListener('click', function () {
          if (!chooseMarkedSource()) return;
          return startImport(view, true);
        });
        row.appendChild(localRelease);
      }
      if (marker === 'duplicate') {
        // The action must be reachable in the episode list, without opening
        // collapsed technical details or relying on the transient detail card.
        // Only the observed .duplicate source is eligible; Core/Agent still
        // revalidate source and VDR recording before any deletion.
        const removeDuplicate = element('button',
          'media-import-delete-duplicate media-import-delete-duplicate-inline',
          'Dublette aus Importquelle löschen');
        removeDuplicate.type = 'button';
        const reason = deleteBlockReason(view, item.sourceId);
        removeDuplicate.disabled = Boolean(reason);
        removeDuplicate.title = reason;
        removeDuplicate.addEventListener('click', function () {
          if (!prepareIndependentDelete(view, item.sourceId) ||
              !chooseMarkedSource()) return;
          return startImport(view, false, 'delete_duplicate');
        });
        row.appendChild(removeDuplicate);
        const blocked = element('p', 'media-import-delete-blocked', reason);
        blocked.hidden = !reason;
        row.appendChild(blocked);
      }
      if (returned) {
        const inspect = element('button', 'media-import-pc-return-open',
          'PC-Version technisch prüfen');
        inspect.type = 'button';
        inspect.addEventListener('click', function () {
          // Navigates to the independently authorized ordinary candidate;
          // this does not execute an import or release the parked original.
          return openDeferredFilm(view, returned.sourceId);
        });
        row.appendChild(inspect);
      }
      view.selectionRows.appendChild(row);
    });
    refreshSelectionAvailability(view);

    view.markedSelect.replaceChildren();
    const markedBlank = element('option', '', 'Markierte Datei auswählen');
    markedBlank.value = '';
    view.markedSelect.appendChild(markedBlank);
    marked.forEach(function (item) {
      const option = element('option', '',
        (item.label || 'Film') + ' [' + markerSuffix(item) + ']');
      option.value = item.sourceId;
      view.markedSelect.appendChild(option);
    });
    view.markedSelect.value = '';
    view.markedSelect.disabled = marked.length === 0;
    view.releaseButton.disabled = true;
    view.releaseButton.hidden = true;
    view.normalLabel.hidden = mode === 'marked';
    view.markedLabel.hidden = mode !== 'marked' || marked.length === 0;
    view.visibleCount.textContent = normal.length + ' Quellen ohne Rectools-Markierung (' +
      normal.filter(function (item) { return item.recordingPresent; }).length +
      ' bereits importiert) und ' + marked.length + ' Quellen mit Rectools-Markierung in dieser Ansicht ' +
      '(aus maximal ' + MAX_IMPORT_FILMS + ' erfassten Quellen).';
  }

  function hideConfirmedDeletedSource(view, sourceId) {
    const backendId = view.backendId;
    if (!confirmedDeletedSources[backendId])
      confirmedDeletedSources[backendId] = new Set();
    confirmedDeletedSources[backendId].add(sourceId);
    const keep = function (item) { return item.sourceId !== sourceId; };
    const saved = lastGoodSourceInventories[backendId];
    if (saved) {
      saved.ordinary = saved.ordinary.filter(keep);
      saved.marked = saved.marked.filter(keep);
    }
    view.allOrdinary = view.allOrdinary.filter(keep);
    view.allMarked = view.allMarked.filter(keep);
    view.previewCache.delete(sourceId);
    filterVisibleSources(view);
  }

  function reconcileImportedSource(view, fresh) {
    const attempt = view.attempt;
    if (!attempt || !attempt.inventoryRefreshStarted ||
        attempt.inventoryRefreshCompleted || attempt.state !== 'succeeded' ||
        (attempt.videoDecision && attempt.videoDecision !== 'local') ||
        attempt.sourceCleanup === 'pending') return;
    if (fresh === true) {
      const candidate = view.allOrdinary.find(function (item) {
        return item.sourceId === attempt.sourceId;
      });
      if (!candidate || candidate.recordingPresent)
        attempt.inventoryRefreshCompleted = true;
    }
    updateInlineDeleteAvailability(view);
    // Keep the durable VDR success receipt independent of a lagging or
    // temporarily unavailable source catalog.
    if (attempt.inventoryRefreshReport)
      report(view, attempt.inventoryRefreshReport +
        (attempt.inventoryRefreshCompleted ? '' : ' Quellenabgleich läuft im Hintergrund.'), false);
  }

  function loadSources(view, passive) {
    if (!isCurrent(view) ||
        (view.attempt && !mayBrowseDuringOperation(view)))
      return Promise.resolve(false);
    // A failed refresh must not destroy an already browsable, authenticated
    // inventory. Only commit a fresh scan after the complete response validates.
    const generation = ++view.sourcesGeneration;
    const keepSelection = passive ? view.select.value :
      view.attempt && view.select.value !== view.attempt.sourceId
        ? view.select.value : '';
    if (!passive) {
      view.scanNotice.textContent =
        'Quellen werden aktualisiert. Die letzte geladene Liste bleibt sichtbar …';
      report(view, 'Quellenaktualisierung läuft; vorhandene Liste bleibt benutzbar.');
    }
    return readSourcePages(view.backendId)
      .then(function (response) {
        if (!isCurrent(view) || generation !== view.sourcesGeneration) return;
        let items = response && response.items;
        if (!Array.isArray(items) || items.length > MAX_IMPORT_FILMS ||
            !items.every(function (item) {
              return item && typeof item.sourceId === 'string' &&
                /^[A-Za-z0-9_-]{16,64}$/.test(item.sourceId) &&
                (item.folder === undefined || validRelativeFolder(item.folder)) &&
                (item.recordingStatus === undefined ||
                  ['recording_present', 'unverified'].includes(item.recordingStatus)) &&
                (item.label === undefined ||
                  (typeof item.label === 'string' &&
                   item.label.length > 0 && item.label.length <= 160 &&
                   !/[\/\\\r\n\x00-\x1f\x7f]/.test(item.label)));
            })) throw new Error('Ungültige Quellenliste');
        const deleted = confirmedDeletedSources[view.backendId];
        let waitingForAgentInventory = false;
        if (deleted && deleted.size) {
          const presentIds = new Set(items.map(function (item) {
            return item.sourceId;
          }));
          // Only a complete, current observation can establish absence.
          // An older cached snapshot must not resurrect a confirmed deletion.
          if (response.meta && response.meta.partial === false &&
              response.meta.stale !== true) {
            for (const id of deleted) {
              if (!presentIds.has(id)) deleted.delete(id);
            }
          }
          waitingForAgentInventory = Array.from(deleted).some(function (id) {
            return presentIds.has(id);
          });
          items = items.filter(function (item) {
            return !deleted.has(item.sourceId);
          });
        }
        // A stale read is usable for navigation, not a newer scan. Preserve
        // the active episode and preview when we already display that catalog.
        const scanError = response.meta && response.meta.scanError;
        const scanMessage = ({
          addon_not_installed: 'Media Tools ist auf diesem Backend nicht installiert.',
          handler_unavailable: 'Media Tools nicht verfügbar: Installation oder Handler konnte nicht verifiziert werden.',
          import_lock_unavailable: 'Media Tools momentan nicht verfügbar: Die Import-Synchronisationsdatei konnte nicht verwendet werden. Paketinstallation, Zugriffsrechte oder laufende Wartung prüfen.',
          source_unavailable: 'Importquellen nicht verfügbar: Verzeichnis oder Quellenkonfiguration prüfen. ' +
            'Importordner unter Einstellungen → Add-ons → Media Tools einrichten oder überprüfen.',
          source_access_denied: 'Der Backend-Agent kann ein Importverzeichnis oder dessen Unterordner nicht lesen bzw. durchlaufen. Linux-Zugriffsrechte auf dem betroffenen Backend prüfen.',
          source_root_missing: 'Ein konfiguriertes Importverzeichnis ist nicht vorhanden oder kein Verzeichnis. Pfad oder Einhängung auf dem Backend prüfen.',
          target_access_denied: 'Der Backend-Agent kann das VDR-Aufnahmeverzeichnis nicht erreichen. Linux-Zugriffsrechte und übergeordnete Ordner prüfen.',
          target_root_missing: 'Das konfigurierte VDR-Aufnahmeverzeichnis ist nicht vorhanden oder kein Verzeichnis. Pfad oder Einhängung auf dem Backend prüfen.',
          overlapping_roots: 'Ungültiges Importverzeichnis: Import- und VDR-Aufnahmeverzeichnis überschneiden sich. Bitte unter Einstellungen → Add-ons → Media Tools einen separaten Importordner außerhalb des Aufnahmeverzeichnisses wählen.',
          invalid_source_snapshot: 'Der Backend-Agent hat eine ungültige Quellenliste geliefert.',
          agent_unavailable: 'Backend-Agent nicht erreichbar oder nicht bereit.'
        })[scanError] || (scanError ? 'Quellen konnten nicht geprüft werden.' : '');
        const uncertainEmpty = items.length === 0 && response.meta && response.meta.partial;
        if ((scanMessage || uncertainEmpty || (response.meta && response.meta.stale)) &&
            (view.allOrdinary.length || view.allMarked.length)) {
          view.scanNotice.textContent = 'Zuletzt geladene Quellenliste. ' +
            (scanMessage || 'Aktualisierung momentan nicht möglich; Ordner und Filter bleiben nutzbar.');
          report(view, 'Quellenliste weiterhin sichtbar (zuletzt geladen). ' +
            'Import/Löschen wird beim Ausführen vom Backend geprüft.');
          return false;
        }
        // A heartbeat/resync must not reset a valid active preview when the
        // authenticated inventory is unchanged. Comparing source metadata
        // instead of merely counting entries also catches file replacements.
        if (passive && !scanMessage && !uncertainEmpty && !(response.meta && response.meta.stale)) {
          const old = view.allOrdinary.concat(view.allMarked);
          const byId = new Map(old.map(function (item) {
            return [item.sourceId, item];
          }));
          const changed = old.length !== items.length || items.some(function (item) {
            const previous = byId.get(item.sourceId);
            return !previous || previous.label !== item.label ||
              (previous.folder || '') !== (item.folder || '') ||
              Boolean(previous.recordingPresent ||
                previous.recordingStatus === 'recording_present') !==
                (item.recordingStatus === 'recording_present');
          });
          if (!changed) return true;
        }
        // Commit a new validated inventory only now. A partial/failed GET
        // must never blank the source list or throw away an existing selection.
        // A catalog refresh does not invalidate a completed technical check
        // for the same unchanged source. Keep the existing read-only result;
        // Core still validates the file again when importing or deleting.
        const oldSources = new Map(view.allOrdinary.map(function (source) {
          return [source.sourceId, source];
        }));
        const selectedBefore = oldSources.get(keepSelection);
        const preserveSelected = Boolean(passive && selectedBefore &&
          items.some(function (item) {
            return item.sourceId === keepSelection &&
              item.label === selectedBefore.label &&
              (item.folder || '') === selectedBefore.folder &&
              (item.recordingStatus === 'recording_present') ===
                selectedBefore.recordingPresent;
          }));
        const retainedPreviews = new Map();
        items.forEach(function (item) {
          const previous = oldSources.get(item.sourceId);
          const checked = view.previewCache.get(item.sourceId);
          if (previous && checked && !previous.recordingPresent &&
              item.recordingStatus !== 'recording_present' &&
              !markerSuffix(item) && previous.label === item.label &&
              previous.folder === (item.folder || '')) {
            retainedPreviews.set(item.sourceId, checked);
          }
        });
        view.previewCache = retainedPreviews;
        checkedPreviewsByBackend[view.backendId] = retainedPreviews;
        if (!preserveSelected) {
          clearSelectedPreviewWait(view);
          cancelMetadataPreview(view);
          ++view.previewGeneration;
          resetOnline(view);
          view.previewResult = null;
          view.previewStatus = '';
          view.previewFailed = false;
          view.previewRetryButton.hidden = true;
          resetBatchReview(view);
          view.sourceDetails.textContent = '';
        }
        if (!passive) view.checkedSourceIds.clear();
        else {
          const present = new Set(items.map(function (item) {
            return item.sourceId;
          }));
          for (const id of view.checkedSourceIds)
            if (!present.has(id)) view.checkedSourceIds.delete(id);
          for (const id of view.checkedDuplicateIds)
            if (!present.has(id)) view.checkedDuplicateIds.delete(id);
        }
        view.allOrdinary = [];
        view.allMarked = [];
        view.selectionRows.replaceChildren();
        view.sourceTitles = Object.create(null);
        // The Agent reports whether the bounded local walk reached its end.
        // Missing/legacy completion metadata is conservatively incomplete.
        const bounded = !(response.meta && response.meta.partial === false);
        const ordinary = items.filter(function (item) {
          return !markerSuffix(item);
        });
        const marked = items.filter(function (item) {
          return Boolean(markerSuffix(item));
        });
        if (!scanMessage && !uncertainEmpty && !(response.meta && response.meta.stale)) {
          lastGoodSourceInventories[view.backendId] = {
            ordinary: ordinary.map(function (item) { return Object.assign({}, item); }),
            marked: marked.map(function (item) { return Object.assign({}, item); })
          };
        }
        // Only the verified Agent snapshot can supply selectable opaque IDs.
        // Browser search/status filtering is a view, never a new authority.
        view.allOrdinary = ordinary.map(function (item, index) {
          return {sourceId: item.sourceId,
            label: item.label || ('Film ' + (index + 1)),
            folder: item.folder || '',
            folderKnown: Object.prototype.hasOwnProperty.call(item, 'folder'),
            recordingPresent: item.recordingStatus === 'recording_present'};
        }).sort(compareSources);
        view.allMarked = marked.slice().sort(compareSources);
        view.sourceTitles = Object.create(null);
        view.allOrdinary.forEach(function (item) {
          view.sourceTitles[item.sourceId] = item.label;
        });
        // A successful new inventory is fresh: require deliberate selection
        // of a source instead of reusing a potentially expired 422 token.
        // On transient failure, no inventory is committed and the previous
        // selection and its visible details remain untouched.
        filterVisibleSources(view, preserveSelected);
        renderRecentImportResults(view);
        // The recovery collection can arrive before the source inventory:
        // render a verified human-readable title as soon as one is available.
        renderUnresolvedAttempts(view);
        if (keepSelection && view.sources.includes(keepSelection)) {
          view.select.value = keepSelection;
          if (!preserveSelected) refreshSelectedPreview(view);
          else updatePreview(view);
        }
        startBackgroundChecks(view);
        view.searchInput.disabled = false;
        view.statusFilter.disabled = false;
        view.seasonFilter.disabled = false;
        view.scanNotice.textContent = waitingForAgentInventory
          ? 'Löschung bestätigt: Die entfernte Quelle ist aus der Liste genommen. ' +
            'Der Agent-Quellkatalog wird noch aktualisiert.'
          : scanMessage
          ? scanMessage
          : response.meta && response.meta.stale
          ? 'Zuletzt geladene Quellenliste. Ordner und Filter sind nutzbar; ' +
            'eine Aktualisierung ist momentan nicht möglich.'
          : uncertainEmpty
          ? 'Keine Quellen verfügbar. Der Scanstatus ist unklar; Installation, Agent und Quellenkonfiguration prüfen.'
          : items.length === 0
          ? 'Scan abgeschlossen: Keine unterstützten Filme gefunden. ' +
            'Importordner unter Einstellungen → Add-ons → Media Tools prüfen und danach erneut scannen.'
          : bounded && items.length >= MAX_IMPORT_FILMS
          ? 'Importgrenze: Höchstens 100 Filme pro Durchlauf. ' +
            '100 geprüfte Quellen werden angezeigt. Der Scan ist nicht ' +
            'vollständig. Da Originale erhalten bleiben, für weitere ' +
            'Filme die freigegebene Quellauswahl vor einem neuen Scan anpassen.'
          : bounded
            ? 'Scan unvollständig: Der sichere Suchumfang wurde begrenzt. ' +
              'Weitere Dateien oder Unterordner können fehlen. Maximal ' +
              '100 Filme pro Importdurchlauf.'
          : 'Scan abgeschlossen (konfigurierte Quellen): alle geeigneten ' +
            'Quellen wurden geprüft. Das bedeutet nicht, dass jeder andere ' +
            'Dateipfad dieser Importwurzel freigegeben ist.';
        report(view, ordinary.length + ' Quellen ohne Rectools-Markierung (' +
          ordinary.filter(function (item) {
            return item.recordingStatus === 'recording_present';
          }).length + ' bereits importiert), ' + marked.length +
          ' mit Rectools-Markierung.' +
          (scanMessage ? ' ' + scanMessage : uncertainEmpty ? ' Scanstatus unklar.' : bounded ? ' Scan unvollständig.' : '') +
          (waitingForAgentInventory ? ' Löschung bestätigt; Agent-Katalog noch nicht aktualisiert.' : '') +
          (mayBrowseWithUnknownOutcome(view)
            ? ' Bestehender Auftrag weiterhin ungewiss; nur lesende Prüfung anderer Quellen.'
            : ''));
        return !scanMessage && !uncertainEmpty && !(response.meta && response.meta.stale);
      }).catch(function (error) {
        if (!isCurrent(view) || generation !== view.sourcesGeneration) return;
        const exceeded = error && typeof error.message === 'string' &&
          error.message.includes('Mehr als 100 Importquellen');
        const message = exceeded
          ? 'Es sind höchstens 100 Filme pro Importdurchlauf erlaubt. ' +
            'Bitte die Quelle in kleineren Durchläufen importieren.'
          : error && error.status === 503
            ? 'Quellen konnten momentan nicht geladen werden. Erneut versuchen.'
          : error && (error.status === 401 || error.status === 403 || error.status === 404)
            ? 'Für dieses Backend sind keine Importquellen zugänglich.'
            : 'Quellenliste konnte nicht geladen werden. Bitte aktualisieren.';
        const preserved = view.allOrdinary.length + view.allMarked.length > 0;
        view.scanNotice.textContent = exceeded
          ? 'Importgrenze überschritten: Maximal 100 Filme pro Durchlauf. ' +
            (preserved ? 'Die letzte Liste bleibt sichtbar.' :
              'Keine neue Auswahl freigegeben.')
          : preserved
            ? 'Aktualisierung fehlgeschlagen. Letzte erfolgreich geladene ' +
              'Quellenliste bleibt sichtbar. Import/Löschen wird beim Ausführen ' +
              'vom Backend erneut geprüft.'
            : 'Quellenaktualisierung fehlgeschlagen. Noch keine erfolgreich ' +
              'geladene Liste in dieser Anmeldung vorhanden.';
        report(view, preserved
          ? 'Aktualisierung momentan nicht möglich. Die bisherige ' +
            'Quellenliste bleibt erhalten und ist weiter durchsuchbar.'
          : message, true);
        return false;
      }).then(function (fresh) {
        if (isCurrent(view) && generation === view.sourcesGeneration)
          reconcileImportedSource(view, fresh);
        return fresh;
      });
  }

  // Exactly one selected source, using the canonical Public-v1 actor/backend
  // gate. The control plane can answer "pending" until the next Agent scan.
  // This is read-only; it never creates an import operation or writes a marker.
  function cancelReviewForManualPreview(view) {
    if (!view.inspectingBatch) return;
    // Manual preview supersedes only the unconfirmed batch review.
    resetBatchReview(view);
    view.seasonFilter.disabled = Boolean(view.batch) || Boolean(view.attempt);
    view.batchButton.disabled = Boolean(view.attempt) || importableSourceIds(view).length < 2;
    updateSelectionCount(view);
  }

  function refreshSelectedPreview(view, force) {
    if (!isCurrent(view)) return;
    suspendBackgroundPreview(view);
    cancelReviewForManualPreview(view);
    cancelMetadataPreview(view);
    clearSelectedPreviewWait(view);
    const id = view.select.value;
    // An unchanged opaque source identity retains both manually selected
    // AND already confirmed automatic TMDb metadata. A refresh of NFO,
    // capacity or artwork must not silently downgrade a future v2 import
    // to v1. Changing the source still clears the provider identity.
    const retainedMetadata = view.onlineSourceId === id &&
      view.onlineSelected &&
      (view.onlineUserControlled || view.onlineAutoSelected) ? {
        onlineItems: view.onlineItems, onlineSelected: view.onlineSelected,
        onlineSeries: view.onlineSeries, onlineSeason: view.onlineSeason,
        onlineMode: view.onlineMode, onlineKind: view.onlineKind,
        onlineQuery: view.onlineQuery, onlineStatus: view.onlineStatus,
        onlineAuto: view.onlineAuto,
        onlineAutoSelected: view.onlineAutoSelected,
        onlineUserControlled: view.onlineUserControlled
      } : null;
    releaseCompletedAttemptForNextSource(view, id);
    pinUnknownOnSourceChange(view, id);
    if (force) view.previewCache.delete(id);
    // A new observation never inherits an older film's encoding consent.
    view.decision.value = '';
    view.localReencode.checked = false;
    ++view.previewGeneration;
    resetOnline(view);
    view.onlineSourceId = id;
    if (retainedMetadata) Object.assign(view, retainedMetadata);
    const source = view.allOrdinary.find(function (item) {
      return item.sourceId === id;
    });
    // MEDIA4 already recognizes episodes. Reuse those coordinates for the
    // MEDIA5 provider kind, rather than defaulting every source to a movie.
    view.onlineKind = retainedMetadata ? retainedMetadata.onlineKind :
      source && episodeCoordinates(source).episode !== null
        ? 'series' : 'movie';
    const generation = view.previewGeneration;
    view.previewResult = null;
    view.previewStatus = '';
    view.previewFailed = false;
    view.previewReads = 0;
    updatePreview(view);
    if (!view.sources.includes(id)) return;
    if (source && source.recordingPresent && !force) {
      // The Agent already confirmed an intact, title-matching .rec target
      // during the current inventory scan. Browsing does not trigger ffprobe
      // or another technical request. All destructive operations revalidate.
      view.previewResult = {sourceId: id, status: 'duplicate',
        title: source.label, targetFolder: '', videoCodec: '',
        sourceBytes: 0, availableBytes: 0, requiredBytes: 0,
        videoReencodeRequired: false};
      view.previewStatus = 'VDR-Aufnahme bereits vorhanden (Inventarscan).';
      updatePreview(view);
      if (view.onlineKind === 'series' && !view.onlineAutoSelected)
        autoIdentifyEpisode(view, source);
      return;
    }
    // A successful technical read is reusable only within this authorized
    // source scan. The Agent still independently rechecks on a real import.
    const cached = view.previewCache.get(id);
    if (cached) {
      view.previewResult = cached;
      view.previewStatus = 'Codec gespeichert; Metadaten und Systemstatus werden aktualisiert …';
      updatePreview(view);
    }
    if (source && view.onlineKind === 'series' && !view.onlineAutoSelected)
      autoIdentifyEpisode(view, source);
    // Display the last result immediately, then refresh adjacent metadata,
    // target state and free space without re-probing the unchanged video.
    // First retrieve an existing Core/SQLite observation WITHOUT forcing a
    // new Agent slot. A full browser reload has no JS cache, but the daemon
    // can still return the completed check immediately. Only afterwards do
    // we refresh volatile NFO/artwork/capacity for fingerprinted scan sources.
    let dynamicRefreshRequested = Boolean(cached);
    let initialLookupPending = false;
    function selectedCurrent() {
      return isCurrent(view) && generation === view.previewGeneration &&
        view.select.value === id;
    }
    function readPreview(refresh) {
      if (!selectedCurrent()) return;
      if (!view.selectedPreviewPending) {
        view.selectedPreviewPending = true;
        view.selectedPreviewSettled = new Promise(function (resolve) {
          view.selectedPreviewResolve = resolve;
        });
      }
      const eventRevision = view.previewEventRevision;
      // Reuse the canonical Public-v1 client. No second ad-hoc fetch path.
      Promise.resolve(publicClient().getMediaImportSourcePreview({
        backendId: view.backendId, sourceId: id,
        refresh: refresh === true,
        cached: refresh !== true && view.previewReads === 0 && !cached,
        credentials: 'same-origin', cache: 'no-store'
      })).then(function (data) {
        if (!selectedCurrent() || !view.selectedPreviewPending) return;
        if (!data || data.backendId !== view.backendId ||
            data.sourceId !== id) throw new Error('Veraltete Vorschauantwort');
        if (data.state === 'pending') {
          if (!dynamicRefreshRequested) initialLookupPending = true;
          const pendingStatus = view.previewResult
            ? 'Metadaten und Systemstatus werden aktualisiert …'
            : 'Film wird geprüft …';
          // Pending is not a request schedule. Wait for the accepted Agent
          // completion or one reconnect/resync/foreground readback.
          if (view.previewStatus !== pendingStatus) {
            view.previewStatus = pendingStatus;
            updatePreview(view);
          }
          ++view.previewReads;
          if (view.previewTimer === null) {
            // One terminal deadline, never a request timer.
            const timer = global.setTimeout(function () {
              if (!selectedCurrent() || view.previewTimer !== timer) return;
              clearSelectedPreviewWait(view);
              view.previewStatus = 'Zeitüberschreitung: Für die ausgewählte Quelle kam keine fertige Backend-Vorschau.';
              view.previewFailed = true;
              updatePreview(view);
              scheduleBackgroundCheck(view, 100);
            }, 156000);
            view.previewTimer = timer;
          }
          view.previewWake = function () {
            if (!selectedCurrent() || !view.selectedPreviewPending) return;
            view.previewWake = null;
            readPreview(false);
          };
          // An event can arrive before the HTTP 202 response. The event
          // revision prevents losing that wake while the read was in flight.
          if (eventRevision !== view.previewEventRevision) view.previewWake();
          return;
        }
        if (!validMediaImportPreview(data, view.backendId, id))
          throw new Error('Ungültige Vorschauantwort');
        clearSelectedPreviewWait(view);
        view.previewResult = data;
        view.previewStatus = '';
        view.previewFailed = data.status === 'unavailable';
        // Do not cache pending, failed or duplicate observations. A
        // duplicate requires its existing independently confirmed marker
        // operation and may change the source inventory immediately.
        if (data.status === 'ready' || data.status === 'insufficient')
          view.previewCache.set(id, data);
        // A ready cached preview also goes through updatePreview(), which
        // owns the single automatic read-only movie identity lookup.
        updatePreview(view);
        updateBackgroundDisplay(view);
        scheduleBackgroundCheck(view, 100);
        // The first successful response after a hard page reload can be a
        // persisted Codec result. Show it BEFORE starting the cheap dynamic
        // refresh. Await the same slot while keeping the displayed result.
        if (!dynamicRefreshRequested && !initialLookupPending &&
            /^scan_[0-9a-f]{32}$/.test(id) &&
            (data.status === 'ready' || data.status === 'insufficient')) {
          dynamicRefreshRequested = true;
          readPreview(true);
        }
        if (view.duplicateReviewPending && data.status !== 'duplicate') {
          // The target changed during reinspection; do not mark another file.
          view.duplicateQueue = [];
          view.duplicateReviewPending = false;
          if (view.batchReview) renderBatchReview(view);
        }
        if (data.status === 'duplicate' && !view.attempt && !view.batch &&
            !view.submitting && !automaticDuplicates[view.backendId + '|' + id]) {
          automaticDuplicates[view.backendId + '|' + id] = true;
          // The selected Agent preview is verified before this automatic
          // decision; the same Core/Agent operation rechecks source and target.
          return startImport(view, false, 'duplicate', true);
        }
      }).catch(function (error) {
        if (!selectedCurrent() || !view.selectedPreviewPending) return;
        clearSelectedPreviewWait(view);
        view.previewResult = null;
        view.previewFailed = true;
        view.previewStatus = error && error.status === 401
          ? 'HTTP 401: Anmeldung abgelaufen. Bitte erneut anmelden.'
          : error && error.status === 403
            ? 'HTTP 403: Keine Berechtigung für diese Importvorschau.'
            : error && error.status === 404
              ? 'HTTP 404: Quelle oder Vorschau-Route nicht gefunden. Erneut scannen.'
              : error && error.status === 503
                ? 'HTTP 503: Backend-Agent oder Vorschau derzeit nicht erreichbar.'
                : error && [408, 504].includes(error.status)
                  ? 'Zeitüberschreitung der Vorschau (HTTP ' + error.status + ').'
                  : error && Number.isInteger(error.status) && error.status > 0
                    ? 'Vorschau-Anfrage fehlgeschlagen (HTTP ' + error.status + ').'
                    : 'Vorschau fehlgeschlagen: Keine gültige Antwort für die gewählte Quelle.';
        updatePreview(view);
        scheduleBackgroundCheck(view, 100);
      });
    }
    readPreview(Boolean(cached));
  }

  function humanBytes(n) {
    if (n < 1024 * 1024) return Math.round(n / 1024) + ' KiB';
    if (n < 1024 * 1024 * 1024) return (n / (1024 * 1024)).toFixed(1) + ' MiB';
    return (n / (1024 * 1024 * 1024)).toFixed(1) + ' GiB';
  }

  function previewFailureLabel(plan) {
    const diagnostics = {
      agent_unavailable: 'Der Backend-Agent oder Media Tools ist nicht erreichbar.',
      maintenance_busy: 'Media Tools ist gerade beschäftigt. Vorschau erneut prüfen.',
      inventory_missing: 'Die Quelle ist im aktuellen Backend-Quelleninventar nicht mehr auffindbar.',
      source_missing: 'Die Quelldatei wurde am ursprünglichen Speicherort nicht gefunden.',
      source_unreadable: 'Die Quelldatei oder ihr Verzeichnis ist nicht lesbar.',
      format_unsupported: 'Das Dateiformat wird vom Media-Importer nicht unterstützt.',
      source_invalid: 'Quelldatei oder Quellpfad konnte nicht geprüft werden.',
      source_changed: 'Die Quelldatei wurde seit dem Scan verändert.',
      target_invalid: 'Der VDR-Zielordner konnte nicht sicher ermittelt werden.',
      target_collision: 'Der VDR-Zielordner ist belegt, aber keine vollständige passende Aufnahme nachgewiesen.',
      ffprobe_failed: 'FFprobe konnte den Videocodec nicht bestimmen (möglicherweise Zeitüberschreitung).',
      capacity_failed: 'Die Berechnung des freien Speicherplatzes ist fehlgeschlagen.',
      target_not_writable: 'Der VDR-Zielordner ist nicht beschreibbar. Linux-Dateirechte und Dienst-Schreibpfade prüfen.',
      target_read_only: 'Die automatische Einrichtung läuft möglicherweise noch. Bleibt die Meldung bestehen: Das Aufnahmeverzeichnis ist für den Backend-Agent schreibgeschützt eingehängt. systemd-Schreibpfade und Dateisystem-Mount prüfen.',
      target_access_denied: 'Der Backend-Agent hat keinen Schreib- oder Durchgangszugriff auf das Aufnahmeverzeichnis. Linux-Benutzer, Gruppen, ACLs und weitere Zugriffsbeschränkungen prüfen.',
      inspection_failed: 'Die Backend-Vorschau ist ohne nähere Fehlerdiagnose fehlgeschlagen.'
    };
    if (!plan || plan.status !== 'unavailable') return '';
    return Object.prototype.hasOwnProperty.call(diagnostics, plan.failureCode)
      ? diagnostics[plan.failureCode] : '';
  }

  function renderPreviewCard(view, plan, source) {
    if (!view.previewCard) return;
    const card = view.previewCard;
    const selected = view.sources.includes(view.select.value);
    const sourceId = selected ? view.select.value : '';
    // Technical preview polls must not restart a user's scroll through the
    // manually selectable TMDb results (especially on mobile).
    const previousResults = typeof card.querySelector === 'function'
      ? card.querySelector('.media-import-online-results') : null;
    const preserveResultScroll = previousResults &&
      card.dataset.onlineSourceId === sourceId;
    const resultScrollTop = preserveResultScroll ? previousResults.scrollTop : 0;
    const resultScrollLeft = preserveResultScroll ? previousResults.scrollLeft : 0;
    const previousFacts = typeof card.querySelector === 'function'
      ? card.querySelector('.media-import-preview-technical') : null;
    const factsOpen = Boolean(previousFacts && previousFacts.open &&
      card.dataset.onlineSourceId === sourceId);
    card.replaceChildren();
    card.dataset.onlineSourceId = sourceId;
    const label = source && source.label ||
      (selected ? view.sourceTitles[view.select.value] : '');
    const title = plan && plan.title || label || 'Noch keine Folge ausgewählt';
    const heading = element('h5', 'media-import-preview-title',
      readableMediaTitle(title));
    card.appendChild(heading);
    const artwork = element('div', 'media-import-artwork');
    const localPoster = plan && validLocalArtwork(plan.posterDataUri)
      ? plan.posterDataUri : '';
    // Use the recognized series cover as the main provider image, never
    // the episode still. Retain source-bound local artwork where available.
    const seriesPoster = view.onlineSeries
      ? onlineImageUrl(view.backendId, view.onlineSeries) : '';
    const selectedPoster = view.onlineSelected
      ? onlineImageUrl(view.backendId, view.onlineSelected) : '';
    const episodeStill = view.onlineSelected && view.onlineSelected.kind === 'episode'
      ? selectedPoster : '';
    const poster = localPoster || seriesPoster || selectedPoster;
    const localFanart = plan && validLocalArtwork(plan.fanartDataUri)
      ? plan.fanartDataUri : '';
    // Prefer source-owned artwork. Use an actual TMDb backdrop only when
    // the confirmed movie/series carries a separate backdrop_path; never
    // stretch the poster or episode still into the fanart slot.
    const onlineBackdrop = view.onlineSeries && view.onlineSeries.backdropReference
      ? onlineImageUrl(view.backendId, Object.assign({}, view.onlineSeries, {
          posterReference: view.onlineSeries.backdropReference
        }))
      : view.onlineSelected && view.onlineSelected.backdropReference
        ? onlineImageUrl(view.backendId, Object.assign({}, view.onlineSelected, {
            posterReference: view.onlineSelected.backdropReference
          })) : '';
    const fanart = localFanart || onlineBackdrop;
    const showEpisodeStill = Boolean(episodeStill && episodeStill !== poster);
    if (showEpisodeStill) artwork.className += ' has-episode';
    const picture = function (kind, uri, alt) {
      const frame = element('div', 'media-import-artwork-frame media-import-artwork-' + kind);
      const label = kind === 'poster'
        ? (seriesPoster || selectedPoster) && !localPoster
          ? 'Online-Poster nicht verfügbar' : 'Kein lokales Poster'
        : kind === 'episode' ? 'Kein Episodenbild'
          : onlineBackdrop ? 'TMDb-Fanart nicht verfügbar' : 'Keine lokale oder TMDb-Fanart';
      if (uri) {
        const img = element('img', 'media-import-artwork-image');
        img.src = uri;
        img.alt = alt;
        img.loading = 'lazy';
        img.decoding = 'async';
        img.addEventListener('error', function () {
          frame.replaceChildren(element('span', 'media-import-artwork-empty', label));
        });
        frame.appendChild(img);
      } else {
        frame.appendChild(element('span', 'media-import-artwork-empty', label));
      }
      return frame;
    };
    artwork.appendChild(picture('poster', poster,
      seriesPoster && poster === seriesPoster
        ? 'Seriencover für ' + view.onlineSeries.title : 'Poster für ' + title));
    if (showEpisodeStill)
      artwork.appendChild(picture('episode', episodeStill,
        'Episodenbild für ' + title));
    artwork.appendChild(picture('fanart', fanart,
      localFanart ? 'Lokale Fanart für ' + title : 'TMDb-Fanart für ' + title));
    // A technical preview describes the state BEFORE import. Once the user
    // starts this source's operation the operation card owns the status.
    const operationForSource = Boolean(view.attempt &&
      view.attempt.sourceId === (source && source.sourceId || view.select.value));
    const operationActive = (operationForSource &&
      !canRetryImport(view, view.select.value)) || Boolean(view.submitting);
    const waitReason = importActionWaitReason(view, view.select.value);
    const state = !selected ? 'idle' :
      !plan ? (view.previewFailed ? 'failed' : 'pending') : plan.status;
    const stateText = state === 'ready'
      ? plan.videoReencodeRequired ? 'Video-Umkodierung erforderlich'
        : plan.videoCodec === 'hevc' && view.localReencode.checked
          ? 'H.264-Umkodierung ausgewählt' : 'Direktimport möglich'
      : state === 'duplicate' ? 'VDR-Aufnahme bereits vorhanden'
      : state === 'insufficient' ? 'Nicht genügend Speicherplatz'
      : state === 'unavailable' ? 'Quelle konnte nicht geprüft werden'
      : state === 'failed' ? 'Vorschau fehlgeschlagen'
      : state === 'pending' ? (view.previewStatus === 'Film wird geprüft …'
          ? 'Technische Prüfung läuft' : 'Prüfergebnis wird geladen')
      : 'Folge aus der Liste auswählen';
    const actions = element('div', 'media-import-preview-actions');
    if (!operationActive)
      actions.appendChild(element('div', 'media-import-preview-state is-' +
        (state === 'ready' && waitReason ? 'pending' : state),
        state === 'ready' && waitReason
          ? 'Technisch geeignet – Import derzeit nicht verfügbar' : stateText));
    if (!operationActive && state === 'ready' && waitReason &&
        !sourceUnresolved(view, view.select.value))
      actions.appendChild(element('p', 'media-import-preview-error', waitReason));
    if (state === 'failed' && view.previewStatus)
      actions.appendChild(element('p', 'media-import-preview-error',
        view.previewStatus));
    // Move the *existing* import button; never create a second click handler.
    view.startButton.hidden = operationActive || !selected || !plan ||
      !['ready', 'insufficient'].includes(plan.status);
    actions.appendChild(view.startButton);
    if (selected && sourceUnresolved(view, view.select.value)) {
      view.startButton.hidden = true;
      actions.appendChild(importLockNotice(view, view.select.value));
    }
    // An already imported film may still exist as an unmarked source.
    // Offer the existing explicit cleanup Operation without forcing a rename
    // to .duplicate first. The Agent independently verifies the recording.
    const unmarkedDuplicate = selected && plan && plan.status === 'duplicate';
    view.deleteDuplicateButton.hidden = !unmarkedDuplicate;
    view.deleteDuplicateButton.disabled = !unmarkedDuplicate ||
      Boolean(deleteBlockReason(view, view.select.value));
    if (unmarkedDuplicate) actions.appendChild(view.deleteDuplicateButton);
    if (unmarkedDuplicate && view.attempt &&
        view.attempt.state === 'outcome_unknown' &&
        deleteBlockReason(view, view.select.value)) {
      actions.appendChild(element('p', 'media-import-delete-blocked',
        'Löschen derzeit gesperrt: Der vorherige Importauftrag ist noch ' +
        '„Ergebnis ungewiss“. Bitte zuerst den bestehenden Vorgang ' +
        'prüfen. Es wird kein zweiter Auftrag ausgelöst.'));
    }
    card.appendChild(actions);
    card.appendChild(view.importFeedback);
    renderImportFeedback(view);
    card.appendChild(artwork);
    const previewTechnical = element('details', 'media-import-preview-technical');
    previewTechnical.open = factsOpen;
    previewTechnical.appendChild(element('summary', '', 'Datei- und Importdetails'));
    if (selected && source && source.folderKnown) {
      previewTechnical.appendChild(element('p', 'media-import-preview-path',
        'Quelle: ' + (source.folder ? source.folder.split('/').join(' › ') : 'Importwurzel')));
    }
    if (plan && plan.status !== 'unavailable') {
      const facts = element('dl', 'media-import-preview-facts');
      const addFact = function (label, value) {
        const fact = element('div', 'media-import-preview-fact');
        fact.appendChild(element('dt', '', label));
        fact.appendChild(element('dd', '', value));
        facts.appendChild(fact);
      };
      if (plan.videoCodec) addFact('Video-Codec', plan.videoCodec.toUpperCase());
      if (plan.sourceBytes) addFact('Dateigröße', humanBytes(plan.sourceBytes));
      if (plan.targetFolder) addFact('VDR-Ziel', plan.targetFolder);
      if (plan.availableBytes) addFact('Freier Platz', humanBytes(plan.availableBytes));
      if (plan.requiredBytes) addFact('Zwischenbedarf (nur Info)', humanBytes(plan.requiredBytes));
      if (plan.durationSeconds) {
        const seconds = plan.durationSeconds;
        const minutes = Math.floor(seconds / 60);
        const hours = Math.floor(minutes / 60);
        addFact('Laufzeit (FFprobe)', hours
          ? hours + ' Std. ' + (minutes % 60) + ' Min.'
          : minutes + ' Min.');
      }
      previewTechnical.appendChild(facts);
    }
    card.appendChild(previewTechnical);
    if (plan && ['ready', 'duplicate', 'insufficient'].includes(plan.status)) {
      const hasNfo = ['nfoOutline', 'nfoPlot', 'nfoYear', 'nfoGenre'].some(
        function (key) { return Boolean(plan[key]); });
      if (hasNfo) {
        const section = element('section', 'media-import-local-metadata');
        section.appendChild(element('h6', '', 'Lokale Metadaten (NFO)'));
        if (plan.nfoOutline)
          section.appendChild(element('p', 'media-import-nfo-outline', plan.nfoOutline));
        if (plan.nfoPlot)
          section.appendChild(element('p', 'media-import-nfo-plot', plan.nfoPlot));
        const facts = element('dl', 'media-import-preview-facts');
        const add = function (label, value) {
          const item = element('div', 'media-import-preview-fact');
          item.appendChild(element('dt', '', label));
          item.appendChild(element('dd', '', value));
          facts.appendChild(item);
        };
        if (plan.nfoYear) add('Jahr', plan.nfoYear);
        if (plan.nfoGenre) add('Genre', plan.nfoGenre);
        if (facts.children.length) section.appendChild(facts);
        card.appendChild(section);
      }
    }
    renderOnline(view, card, plan, source);
    if (preserveResultScroll) {
      const results = card.querySelector('.media-import-online-results');
      if (results) {
        results.scrollTop = resultScrollTop;
        results.scrollLeft = resultScrollLeft;
      }
    }
    // MT.META6: allow an explicit, identity-checked Suite metadata repair
    // for an already confirmed recording. This reuses the existing recording
    // assignment route and never starts another media import.
    const existingSelection = selected && plan && plan.status === 'duplicate'
      ? importMetadataSelection(view, plan.targetFolder ? plan :
        Object.assign({}, plan, {targetFolder: '__agent_resolution_pending__'}), source)
      : null;
    if (existingSelection && !view.batch) {
      const sourceId = source.sourceId;
      const generation = view.previewGeneration;
      const reviewKey = sourceId + '|' +
        existingSelection.candidate.externalNamespace + ':' +
        existingSelection.candidate.externalId;
      const previous = view.metadataReview[reviewKey];
      const repair = element('button', 'media-import-existing-metadata',
        previous ? previous.pending ? 'TMDb-Zuordnung wird gespeichert …'
          : previous.text && previous.text.includes('✓')
            ? 'TMDb-Zuordnung gespeichert ✓'
            : 'TMDb-Zuordnung erneut versuchen'
          : 'TMDb-Daten für vorhandene Aufnahme übernehmen');
      repair.type = 'button';
      repair.disabled = Boolean(previous && previous.pending) || view.submitting;
      repair.addEventListener('click', function () {
        if (!isCurrent(view) || view.batch || view.submitting ||
            view.previewGeneration !== generation ||
            view.select.value !== sourceId ||
            (view.metadataReview[reviewKey] &&
             view.metadataReview[reviewKey].pending) ||
            !global.confirm ||
            !global.confirm('Die ausgewählten TMDb-Daten dieser bereits ' +
              'vorhandenen Aufnahme übernehmen und die native VDR-info ' +
              'über den bestehenden Aufnahmeweg aktualisieren?'))
          return Promise.resolve();
        view.metadataReview[reviewKey] = {pending: true, text: ''};
        updatePreview(view);
        const repairAttempt = {metadataSelection: null, metadataFeedback: ''};
        return resolveExistingRecordingMetadataSelection(view, plan, source)
          .then(function (resolved) {
            if (!resolved) throw new Error('Keine eindeutige TMDb-Auswahl');
            repairAttempt.metadataSelection = resolved;
            return applyImportedMetadata(view, repairAttempt);
          }).catch(function (error) {
            // Do not disguise a 503 capability/preview outage as an ambiguous
            // recording identity. Keep the selected episode and retry action.
            const http = error && Number.isInteger(error.status)
              ? 'HTTP ' + error.status + ': ' : '';
            const detail = error && typeof error.message === 'string'
              ? error.message.slice(0, 180) : 'Unbekannte Ursache';
            repairAttempt.metadataFeedback = 'TMDb-Zuordnung nicht übernommen: ' +
              http + detail + '. Aufnahme bleibt unverändert.';
          }).then(function () {
            if (!isCurrent(view)) return;
            view.metadataReview[reviewKey] = {
              pending: false,
              text: repairAttempt.metadataFeedback ||
                'Metadatenstatus nicht bestätigt. Bitte die Aufnahme prüfen.'
            };
            updatePreview(view);
          });
      });
      card.appendChild(repair);
      card.appendChild(element('p', 'media-import-metadata-repair-note',
        previous && previous.text ? previous.text :
        'Übernimmt die bestätigte TMDb-Zuordnung; die native ' +
        'VDR-info wird nach erfolgreicher Aktualisierung bestätigt.'));
    }
    const failure = previewFailureLabel(plan);
    const note = !selected ? 'Ordner und Film auswählen.' :
      !plan ? (view.previewStatus || 'Film wird geprüft …') :
      plan.status === 'duplicate'
        ? 'Eine VDR-Aufnahme ist bereits vorhanden. Über „Dublette aus ' +
          'Importquelle löschen“ lässt sich die verbleibende Quelldatei ' +
          'direkt entfernen; die vollständige passende VDR-Aufnahme wird ' +
          'vor dem Löschen erneut vom Backend bestätigt.'
      : plan.status === 'ready' && !plan.videoReencodeRequired
        ? 'Das Video kann ohne Neukodierung übernommen werden.'
      : plan.videoReencodeRequired
        ? 'Auf dem VDR umkodieren oder am PC mit HandBrake bzw. anderer Software bearbeiten. Der Browser kodiert nicht selbst.'
      : plan.status === 'insufficient'
        ? 'Für den lokalen Import fehlt Speicherplatz.'
        : failure || 'Die Quelle oder das Ziel konnte nicht vollständig geprüft werden. Technische Details anzeigen oder erneut prüfen.';
    if (!operationActive)
      card.appendChild(element('p', 'media-import-preview-hint', note));
    if (selected && confirmedImport(view, view.select.value)) {
      const history = confirmedImport(view, view.select.value);
      card.appendChild(element('p', 'media-import-confirmed-readback',
        'Ein früherer Import wurde bestätigt. Das ist KEIN Nachweis für den aktuell ' +
        'vorhandenen Dateiinhalt. Die aktuelle Datei wird separat geprüft.'));
      previewTechnical.appendChild(element('p', '',
        'Frühere bestätigte Operation: ' + history.operationId));
    }
    previewTechnical.hidden = previewTechnical.children.length === 1;
    const parked = selected ? parkedPcEncodeMatches(view, source) : [];
    if (parked.length) {
      const unique = Boolean(possiblePcReturn(view, source));
      card.appendChild(element('p', 'media-import-pc-return-hint',
        unique
          ? 'Möglicher PC-Encode-Rücklauf erkannt (gleicher Titel und Ordner). ' +
            'Die zurückgestellte .pc_encode-Datei bleibt getrennt. ' +
            (plan && plan.status === 'ready'
              ? 'Codec und Importfähigkeit der neuen Quelle sind geprüft; ' +
                'Medienidentität ist damit nicht nachgewiesen.'
              : 'Erst die technische Vorschau entscheidet über die Importfähigkeit.')
          : 'PC-Encode-Rücklauf mehrdeutig: mehrere Quellen teilen Titel und Ordner. ' +
            'Keine automatische Zuordnung oder Bereinigung.'));
    }
  }

  function updatePreview(view) {
    if (!isCurrent(view)) return;
    const id = view.select.value;
    const selected = view.sources.includes(id);
    const item = view.allOrdinary.find(function (source) {
      return source.sourceId === id;
    });
    const plan = selected && view.previewResult &&
      view.previewResult.sourceId === id ? view.previewResult : null;
    // Recheck is also available after success; switching back is instant.
    view.previewRetryButton.hidden = !selected || (!plan && !view.previewFailed);
    view.previewRetryButton.disabled = Boolean(view.batch &&
      !mayBrowseDuringOperation(view));
    const ready = Boolean(plan && plan.status === 'ready');
    const attemptBlocksImport = Boolean(view.attempt && !canRetryImport(view, id));
    // A space shortage blocks local import, not a PC-only marker decision.
    const needsEncode = Boolean(plan && plan.videoReencodeRequired &&
      (plan.status === 'ready' || plan.status === 'insufficient'));
    // Compatible HEVC is remuxed by default. Its optional per-film
    // conversion uses the same local H.264 decision as unsupported codecs.
    const optionalHevcEncode = Boolean(ready && !needsEncode &&
      plan.videoCodec === 'hevc');
    if (ready && !needsEncode) view.decision.value = 'import';
    if (!needsEncode && !optionalHevcEncode) view.localReencode.checked = false;
    view.choiceLabel.hidden = !needsEncode;
    view.decision.disabled = !needsEncode || view.submitting ||
      attemptBlocksImport || Boolean(view.batch) || sourceUnresolved(view, id);
    view.encodeLabel.hidden = !needsEncode && !optionalHevcEncode;
    view.encodeCaption.textContent = optionalHevcEncode
      ? 'Optional: HEVC auf dem VDR in H.264 umkodieren (Original bleibt erhalten)'
      : 'Lokale H.264-Umkodierung nur nach ausdrücklicher Zustimmung';
    view.localReencode.disabled = !(needsEncode || optionalHevcEncode) ||
      view.submitting || attemptBlocksImport || Boolean(view.batch) ||
      sourceUnresolved(view, id) || (needsEncode && view.decision.value !== 'import');
    // Skip is a separate Rectools action, not an encoding technique.
    view.skipButton.hidden = !plan || !['ready', 'insufficient'].includes(plan.status);
    view.skipButton.disabled = view.submitting || Boolean(view.attempt) ||
      Boolean(view.batch) || sourceUnresolved(view, id);
    Array.from(view.selectionRows.children).forEach(function (row) {
      const rowId = row.dataset.sourceId;
      const rowSelected = selected && rowId === id;
      const marked = row.className.includes('media-import-marked-item');
      const present = !marked && view.allOrdinary.some(function (item) {
        return item.sourceId === rowId && item.recordingPresent;
      });
      row.className = marked ? 'media-import-select-item media-import-marked-item'
        : 'media-import-select-item' +
          (present ? ' is-recording-present' : '') +
          (rowSelected ? ' is-selected' : '');
      if (!marked && row.children[2]) {
        const rowItem = view.allOrdinary.find(function (source) {
          return source.sourceId === rowId;
        });
        // Every repaint uses the same source-bound status, including
        // asynchronous background results and the active manual preview.
        if (rowItem) row.children[2].textContent = ordinarySourceMeta(view, rowItem);
      }
    });
    updateInlineDeleteAvailability(view);
    if (!selected) {
      view.preview.textContent = 'Schritt 2: Film oder Serienfolge auswählen. Die Vorschau startet automatisch.';
      renderPreviewCard(view, null, item);
      view.startButton.disabled = true;
      return;
    }
    const name = plan && plan.title ? plan.title :
      (view.sourceTitles[id] || 'Film');
    const sourceFolder = item && item.folderKnown
      ? (item.folder ? item.folder.split('/').join(' › ') : 'Importwurzel')
      : 'wird vom Backend beim Import geprüft';
    const decision = view.decision.value;
    const description = !plan
      ? 'Diagnose ausstehend. Es wurde noch kein Importweg freigegeben.'
      : plan.status === 'unavailable'
        ? (previewFailureLabel(plan)
          ? previewFailureLabel(plan) + ' Kein Import möglich.'
          : 'Der Agent konnte Quelle, Codec oder Ziel nicht vollständig prüfen; ein genauerer Grund wurde nicht geliefert. Kein Import möglich.')
        : !ready && !needsEncode
          ? 'Import derzeit blockiert. Die Ursache steht in der Diagnose.'
        : optionalHevcEncode && view.localReencode.checked
          ? 'Ausgewählt: HEVC auf dem VDR nach H.264 umkodieren. Der Direktimport bleibt ohne diese Auswahl möglich.'
        : needsEncode
          ? decision === 'desktop'
        ? 'Externe Bearbeitung: Die Originaldatei über ihren bisherigen Datei-/Netzwerkzugang am PC mit HandBrake oder einem anderen Programm umkodieren. Das Webfrontend konvertiert und überträgt nicht selbst. Die .pc_encode-Markierung kennzeichnet die zurückgestellte Quelle. Die bearbeitete Datei anschließend in der Importquelle bereitstellen und neu prüfen. Kein Import im aktuellen Schritt.'
        : decision === 'import' && view.localReencode.checked
            ? 'Lokale H.264-Umkodierung nur für diesen Film nach ausdrücklicher Bestätigung.'
            : 'Video-Neukodierung erforderlich. Bitte Bearbeitungsweg auswählen.'
        : 'Video wird ohne Neukodierung in das VDR-Aufnahmeformat übernommen; ' +
        'Audio wird beim Import bei Bedarf angepasst.';
    let details = view.previewStatus || 'Film wird geprüft …';
    if (plan) {
      if (plan.status === 'unavailable') {
        details = 'Die ausgewählte Quelle konnte vom Backend nicht sicher geprüft werden (unavailable).';
      } else {
        const outcome = plan.status === 'duplicate'
          ? 'Bereits als VDR-Aufnahme vorhanden – nicht überschreiben.'
          : plan.status === 'insufficient'
            ? 'Nicht genügend freier Platz für den Import.'
            : plan.videoReencodeRequired
              ? 'Video muss für eine VDR-Aufnahme umkodiert werden.'
              : 'Video technisch für den VDR-Import geeignet – verlustfreies Remuxing möglich.';
        details = plan.status === 'duplicate' && !plan.targetFolder
          ? 'Die vollständige passende VDR-Aufnahme wurde beim Inventarscan ' +
            'festgestellt. Eine neue technische Prüfung ist zum Anzeigen nicht nötig.'
          : 'VDR-Zielordner: ' + plan.targetFolder +
          '. Video-Codec: ' + plan.videoCodec +
          '. Quelldatei: ' + humanBytes(plan.sourceBytes) +
          '. Frei: ' + humanBytes(plan.availableBytes) +
          '. Geschätzter Zwischenbedarf (nur Info): ' + humanBytes(plan.requiredBytes) +
          '. ' + outcome;
      }
    }
    const waitReason = importActionWaitReason(view, id);
    const nextStep = waitReason
      ? waitReason
      : !plan
      ? 'Bitte das Ergebnis der automatischen Prüfung abwarten.'
      : ready && optionalHevcEncode && view.localReencode.checked
        ? 'Nächster Schritt: H.264-Umkodierung dieses Films ausdrücklich bestätigen.'
      : ready && !needsEncode
        ? 'Nächster Schritt: „Film importieren“ anklicken und bestätigen.'
        : plan.status === 'duplicate'
          ? 'Bestehende VDR-Aufnahme festgestellt. Zum Aufräumen explizit „Dublette aus Importquelle löschen“ wählen.'
        : ['target_not_writable', 'target_read_only', 'target_access_denied'].includes(plan.failureCode)
          ? 'Das Aufnahmeverzeichnis für den Backend-Agent beschreibbar machen lassen und erneut prüfen. Ein anderer Film behebt dieses Zielproblem nicht.'
        : needsEncode
          ? 'Nächster Schritt: Oben einen Bearbeitungsweg wählen. Lokale Umkodierung braucht eine gesonderte Bestätigung.'
          : 'Dieser Film ist derzeit nicht importierbar. Fehlerursache beheben oder einen anderen Film wählen.';
    view.preview.textContent = 'Vorschau: ' + name +
      '. Quellordner: ' + sourceFolder + '. ' + description +
      ' ' + details + ' ' + nextStep +
      ' Der Backend-Agent prüft Quelle und Ziel bei Auftragsannahme erneut.';
    renderPreviewCard(view, plan, item);
    // The preview may be immediately available from the existing Core/SQLite
    // cache without a new successful Agent poll. Start metadata discovery
    // from the *visible ready state*, not only from one poll callback.
    // autoIdentifyMovie sets onlineAuto before its own updatePreview(), so
    // there is no loop or duplicate request for this source generation.
    identifyVisibleReadyMovie(view, item, plan);
    view.startButton.textContent = needsEncode
      ? decision === 'desktop' ? 'Für PC markieren'
        : decision === 'import' ? 'Auf VDR umkodieren'
            : 'Bearbeitungsweg auswählen'
      : optionalHevcEncode && view.localReencode.checked
        ? 'Auf VDR nach H.264 umkodieren'
      : ready ? 'Film importieren' : 'Import nicht möglich';
    if (view.batch || view.submitting ||
        (view.attempt && !canRetryImport(view, id))) {
      view.startButton.disabled = true;
    } else {
      view.startButton.disabled = sourceUnresolved(view, id) || (needsEncode
        ? !(decision === 'desktop' || decision === 'skip' ||
          (ready && decision === 'import' && view.localReencode.checked))
        : !ready);
    }
  }

  function startImport(view, releaseMode, forcedDecision, automaticDuplicate, historicalAttempt) {
    const historicalReference = historicalAttempt ? eligibleHistoricalReference(view, historicalAttempt) : '';
    if (historicalAttempt && (!historicalReference || view.batch || view.inspectingBatch ||
        !view.allOrdinary.some(function (item) {
          return item.sourceId === historicalAttempt.sourceId && !item.recordingPresent;
        }))) return Promise.resolve();
    if (isCurrent(view) && !view.submitting && !releaseMode && !forcedDecision)
      releaseFailedImport(view, view.select.value);
    if (!isCurrent(view) || view.submitting || view.attempt ||
        (view.inspectingBatch && !view.batch)) return Promise.resolve();
    const batchDelete = Boolean(view.batch && view.batch.kind === 'delete');
    const deleteDuplicate = forcedDecision === 'delete_duplicate' || batchDelete;
    const deleteUnmarked = deleteDuplicate && (batchDelete
      ? view.allOrdinary.some(function (item) {
        return item.sourceId === view.batch.remaining[0] && item.recordingPresent;
      })
      : view.sources.includes(view.select.value) &&
        Boolean(view.previewResult &&
          view.previewResult.sourceId === view.select.value &&
          view.previewResult.status === 'duplicate'));
    const sourceId = historicalAttempt ? historicalAttempt.sourceId :
      view.batch ? view.batch.remaining[0] :
      releaseMode || (deleteDuplicate && !deleteUnmarked)
        ? view.markedSelect.value : view.select.value;
    if (!historicalAttempt && (deleteDuplicate
        ? duplicateDeleteUnresolved(view, sourceId)
        : sourceUnresolved(view, sourceId))) {
      report(view, 'Für diese Quelldatei besteht bereits ein ungewisser Auftrag. ' +
        'Bitte ausschließlich dessen Status prüfen; keine erneute Mutation.', true);
      return Promise.resolve();
    }
    // Encoding authority is granted per film, per click, never to a batch.
    const selected = releaseMode ? 'release' :
      batchDelete ? 'delete_duplicate' :
      view.batch ? 'import' : (forcedDecision || view.decision.value);
    if (!['import', 'desktop', 'skip', 'duplicate', 'release',
          'delete_duplicate'].includes(selected) ||
        ((releaseMode || (deleteDuplicate && !batchDelete)) && view.batch) ||
        (deleteDuplicate && !deleteUnmarked &&
          !view.allMarked.some(function (item) {
            return item.sourceId === sourceId && markerSuffix(item) === 'duplicate';
          }))) return Promise.resolve();
    const previewPlan = view.previewResult &&
      view.previewResult.sourceId === sourceId ? view.previewResult : null;
    if (!historicalAttempt && !releaseMode && !deleteDuplicate && !view.batch) {
      // Pending/failed preview never admits an import. A marker needs the
      // currently inspected source too; only reencode-required video can
      // be delegated to an external encoder.
      if (!previewPlan || previewPlan.status === 'unavailable' ||
          (selected === 'import' && (previewPlan.status !== 'ready' ||
            (previewPlan.videoReencodeRequired && !view.localReencode.checked))) ||
          (selected === 'desktop' &&
            !['ready', 'insufficient'].includes(previewPlan.status)) ||
          (selected === 'desktop' && !previewPlan.videoReencodeRequired) ||
          (selected === 'duplicate' && previewPlan.status !== 'duplicate'))
        return Promise.resolve();
    }
    const approveVideoReencode = historicalAttempt
      ? historicalAttempt.videoDecision === 'local' : selected === 'import' &&
      !view.batch && previewPlan && previewPlan.status === 'ready' &&
      (previewPlan.videoReencodeRequired ||
       previewPlan.videoCodec === 'hevc') &&
      view.localReencode.checked === true;
    const videoDecision = selected === 'import'
      ? (approveVideoReencode ? 'local' : '') : selected;
    // Import alone is NEVER local FFmpeg encoding consent.
    const confirmation = historicalAttempt
      ? 'Historischen Import kontrolliert wiederholen: „' +
        (knownRecoveryTitle(view, historicalAttempt) || historicalAttempt.sourceId) +
        '“. Das ursprüngliche Zielarchiv ist nicht nachweisbar; eine frühere Veröffentlichung kann nicht ausgeschlossen werden. ' +
        'Ich habe auch frühere Zielarchive geprüft und dort keine passende Aufnahme gefunden. ' +
        'Ein neuer Auftrag prüft die unveränderte Quelle, das aktuelle Archiv und verbliebene ' +
        'Importverzeichnisse vor dem Schreiben. Der alte Auftrag bleibt ungeklärt; ' +
        'die Quelldatei wird nicht gelöscht. ' + (approveVideoReencode
          ? 'Ich erlaube erneut die lokale H.264-Umkodierung für diesen Film.' :
            'Keine lokale Video-Umkodierung freigegeben.')
      : approveVideoReencode
      ? 'Media Tools: Diesen Film bei Bedarf lokal mit FFmpeg in H.264 umkodieren? ' +
        'Die Originaldatei bleibt unverändert. Diese Zustimmung gilt nur für diesen Film.'
      : selected === 'delete_duplicate'
        ? batchDelete ? '' :
          'Die doppelte Quelldatei endgültig aus der Importquelle löschen? ' +
          'Die fertige VDR-Aufnahme bleibt erhalten. Die Quelldatei und die ' +
          'passende vollständige Aufnahme werden erneut geprüft. ' +
          'Das Löschen der Quelldatei ist endgültig.'
      : selected === 'desktop'
        ? 'Diesen Film für PC/HandBrake mit .pc_encode markieren? ' +
          'Es wird keine VDR-Aufnahme importiert.'
        : selected === 'skip'
          ? 'Diesen Film mit .skipped markieren und vom normalen Import ausschließen?'
          : selected === 'duplicate'
            ? (automaticDuplicate ? '' : 'Die vorhandene VDR-Aufnahme bleibt erhalten. Diese Quelldatei als .duplicate markieren?')
          : selected === 'release'
            ? 'Diese markierte Datei ausdrücklich wieder freigeben? ' +
              'Es wird noch KEIN Import gestartet. Eine vorhandene Zieldatei wird niemals überschrieben.'
            : view.batch ? '' :
              'Film importieren? ' + (view.sourceTitles[sourceId] || 'Auswahl') +
              '. Die Datei wird vom Backend erneut geprüft; eine lokale ' +
              'Umkodierung ist nicht freigegeben. Nach bestätigter Aufnahme kann die Originaldatei automatisch entfernt werden.' +
              (view.onlinePending && !view.onlineSelected
                ? ' Der TMDb-Abgleich läuft noch: Bei sofortigem Import ' +
                  'werden nur lokale Metadaten übernommen.'
                : !view.onlineSelected
                  ? ' Es ist keine TMDb-Auswahl bestätigt: Der Import ' +
                    'verwendet nur lokale Metadaten.'
                  : ' Die ausgewählten TMDb-Metadaten werden im Auftrag gespeichert.');
    if (confirmation &&
        (typeof global.confirm !== 'function' || !global.confirm(confirmation)))
      return Promise.resolve();
    if (!historicalAttempt && !(releaseMode || (deleteDuplicate && !deleteUnmarked)
          ? view.markedSources : view.sources).includes(sourceId)) {
      if (view.batch) stopBatch(view, 'Quellauswahl nicht mehr verfügbar.');
      return Promise.resolve();
    }
    // Freeze film A's already selected metadata before asynchronous session
    // restoration. Browsing film B must never alter film A's import payload.
    const selectedSource = view.allOrdinary.find(function (item) {
      return item.sourceId === sourceId;
    });
    const metadataSelection = !historicalAttempt && !view.batch && selected === 'import'
      ? importMetadataSelection(view, previewPlan, selectedSource) : null;
    const batchRow = view.batch && view.batch.review &&
      view.batch.review.rows.find(function (row) {
        return row.sourceId === sourceId;
      });
    const frozenMetadata = historicalAttempt ? '' : view.batch
      ? batchRow && batchRow.frozenMetadata || ''
      : frozenImportMetadata(view, metadataSelection);
    // Explicit provider selection must never silently become an import
    // without metadata when its immutable snapshot cannot be created.
    if (!historicalAttempt && !view.batch && selected === 'import' && view.onlineSelected &&
        (!metadataSelection || !frozenMetadata)) {
      report(view, 'Die ausgewählten TMDb-Metadaten konnten nicht in den ' +
        'Importauftrag übernommen werden. Import nicht gestartet.', true);
      return Promise.resolve();
    }
    view.submitting = true;
    if (historicalAttempt) renderUnresolvedAttempts(view);
    updateInlineDeleteAvailability(view);
    view.startButton.disabled = true;
    renderImportFeedback(view);
    view.localReencode.disabled = true;
    view.decision.disabled = true;
    view.skipButton.disabled = true;
    view.markedSelect.disabled = true;
    view.releaseButton.disabled = true;
    report(view, 'Auftrag wird beim Backend geprüft …');
    // The selected source was already listed and previewed. Do not ask the
    // Agent twice for capability/inventory before the one Core operation:
    // temporary observation failures are not a browser authorization result.
    // Core independently validates actor, backend, source token and action;
    // native deletion additionally requires the worker's recording readback.
    let preAdmissionFailed = false;
    let recoveredBatchAdmission = false;
    let refreshRejectedSource = false;
    let rejectedSourceMessage = '';
    return Promise.resolve().then(function () {
        if (!isCurrent(view)) return null;
        const session = global.VdrSuiteBrowserSession;
        if (!session || typeof session.restore !== 'function' ||
            typeof session.csrfHeaders !== 'function') throw {status: 401};
        return Promise.resolve(session.restore()).then(function () {
          if (!isCurrent(view)) return null;
          // Reserve a unique key before dispatch; a lost HTTP response is not a failure.
          const key = makeKey();
          view.attempt = {sourceId: sourceId, key: key, operationId: '',
            sourceLabel: view.sourceTitles[sourceId] ||
              (view.allMarked.find(function (item) {
                return item.sourceId === sourceId;
              }) || {}).label || sourceId,
            videoDecision: videoDecision,
            historicalReference: historicalReference,
            historicalRetryOf: historicalAttempt ? historicalAttempt.operationId : '',
            pcReturn: !historicalAttempt && !releaseMode && Boolean(possiblePcReturn(view, selectedSource)),
            metadataSelection: metadataSelection,
            frozenMetadata: frozenMetadata,
            metadataStarted: false, metadataFeedback: '',
            state: '', pending: true, startedAt: Date.now()};
          activeAttempts[view.backendId] = view.attempt;
          view.lastManualCheck = '';
          view.manualCheckQueued = false;
          renderImportFeedback(view);
          return publicClient().submitMediaImport({
            backendId: view.backendId, sourceId: sourceId, idempotencyKey: key,
            ...(videoDecision ? {videoDecision: videoDecision} : {}),
            ...(historicalReference ? {historicalRetry: historicalReference} : {}),
            ...(view.attempt.frozenMetadata
              ? {metadata: view.attempt.frozenMetadata} : {}),
            credentials: 'same-origin', headers: session.csrfHeaders()
          });
        });
      }).then(function (result) {
        if (!result || !view.attempt ||
            activeAttempts[view.backendId] !== view.attempt) return;
        const operation = result.data;
        if (!operation || typeof operation.operationId !== 'string' ||
            !/^op_[A-Za-z0-9_-]+$/.test(operation.operationId) ||
            operation.backendId !== view.backendId) {
          throw new Error('Unbekannte Auftragsantwort');
        }
        view.attempt.operationId = operation.operationId;
        view.attempt.state = operation.state || 'accepted';
        view.attempt.pending = false;
        const target = currentAttemptView(view, view.attempt);
        if (target && target.batch) target.batch.waiting = operation.operationId;
        if (target) showAttempt(target);
      }).catch(function (error) {
        const attempt = view.attempt;
        if (attempt && activeAttempts[view.backendId] === attempt) {
          const target = currentAttemptView(view, attempt);
          attempt.pending = false;
          // A validated HTTP 4xx is a definite rejection before admission.
          // Timeouts, 5xx, invalid 202 responses and 409 are NOT proof of failure.
          if (error && [400, 401, 403, 404, 422].includes(error.status)) {
            delete activeAttempts[view.backendId];
            if (attempt.videoDecision === 'duplicate') {
              delete automaticDuplicates[view.backendId + '|' + attempt.sourceId];
              view.duplicateQueue = [];
              view.duplicateReviewPending = false;
              if (view.batchReview) renderBatchReview(view);
            }
            view.attempt = null;
            if (target) {
              target.attempt = null;
              target.reloadButton.disabled = false;
              target.select.disabled = true;
              target.startButton.disabled = true;
              target.decision.disabled = true;
              target.markedSelect.disabled = true;
              target.releaseButton.disabled = true;
              target.refreshButton.hidden = true;
              target.newButton.hidden = true;
              target.operationDetail.textContent = '';
              renderImportFeedback(target);
            }
            const serverDetail = error && error.payload &&
              typeof error.payload.detail === 'string'
                ? error.payload.detail.slice(0, 180) : '';
            const detail = error.status === 422
              ? 'Import abgelehnt (HTTP 422): ' +
                (serverDetail || 'Auswahl oder Metadatenformat ungültig.') +
                ' Ursache kann eine abgelaufene Quelle oder ein inkompatibles ' +
                'Metadatenformat sein. Quellen werden automatisch neu geladen; ' +
                'Folge danach erneut auswählen. Es wurde kein Importauftrag erstellt.'
              : error.status === 403
                ? 'Media-Import-Berechtigung wurde verweigert. Kein Auftrag angelegt.'
                : error.status === 401
                  ? 'Anmeldung ist abgelaufen. Bitte erneut anmelden.'
                  : error.status === 404
                    ? 'Backend nicht verfügbar oder nicht zugänglich.'
                    : 'Import-Anfrage wurde vom Server zurückgewiesen.';
            if (target && target.batch) {
              if (target.batch.kind === 'delete') {
                const row = target.batch.review.rows.find(function (item) {
                  return item.sourceId === attempt.sourceId;
                });
                if (row) {
                  row.state = 'stopped';
                  renderDeleteBatch(target, target.batch);
                }
              }
              stopBatch(target, detail);
            }
            if (target) report(target, detail, true);
            if (error.status === 422 && target && !target.batch) {
              refreshRejectedSource = true;
              rejectedSourceMessage = detail;
            }
            return;
          }
          // A missing HTTP reply can follow a successful Core reservation.
          // Reattach the uniquely matching Operation via GET only. Advance the
          // already confirmed batch only after its normal Core readback succeeds.
          if (target && (target.batch || attempt.historicalRetryOf))
            return recoverBatchAdmission(target, attempt,
              Boolean(attempt.historicalRetryOf || (target.batch && target.batch.kind === 'delete'))).then(function (found) {
              const ownerView = currentAttemptView(view, attempt);
              if (found) {
                recoveredBatchAdmission = true;
                return;
              }
              if (ownerView && ownerView.batch && ownerView.batch.review) {
                 const row = ownerView.batch.review.rows.find(function (item) {
                   return item.sourceId === attempt.sourceId;
                 });
                 if (row) {
                   row.state = 'admission_unknown';
                   if (ownerView.batch.kind === 'delete')
                     renderDeleteBatch(ownerView, ownerView.batch);
                   else {
                     ownerView.batchReview = ownerView.batch.review;
                     renderBatchReview(ownerView);
                   }
                 }
               }
               // Pause the approved sequence; no later source is submitted
               // until manual same-key admission and Core success readback.
               if (ownerView) showAttempt(ownerView);
            });
          if (target) showAttempt(target);
          return;
        }
        if (!isCurrent(view)) return;
        // No request was admitted: allow a fresh verified preview to retry
        // automatic marking instead of permanently suppressing this source.
        if (automaticDuplicate && !view.attempt)
          delete automaticDuplicates[view.backendId + '|' + sourceId];
        const message = error && error.status === 503
          ? 'Quellenliste veraltet oder Backend-Agent nicht verfügbar. Erneut laden.'
          : error && (error.status === 401 || error.status === 403)
            ? 'Keine gültige Anmeldung oder Media-Import-Berechtigung.'
            : 'Import konnte vor dem Absenden nicht vorbereitet werden.';
        if (view.batch) stopBatch(view, message);
        view.duplicateQueue = [];
        view.duplicateReviewPending = false;
        if (view.batchReview) renderBatchReview(view);
        // No operation was admitted. The old preview cannot authorize another
        // click after the permission/source check failed; offer a fresh read.
        preAdmissionFailed = true;
        view.previewCache.delete(sourceId);
        view.previewResult = null;
        view.previewFailed = true;
        view.previewStatus = message;
        report(view, message, true);
      }).finally(function () {
        view.submitting = false;
        // A definite 422 creates no Operation. A fresh inventory is a GET,
        // never a retry of the rejected POST or its idempotency key.
        const owner = current && isCurrent(current) &&
          current.backendId === view.backendId ? current :
          isCurrent(view) ? view : null;
        if (refreshRejectedSource && owner && !owner.attempt && !owner.batch) {
          owner.submitting = false;
          updateInlineDeleteAvailability(owner);
          return loadSources(owner).then(function () {
            if (isCurrent(owner) && !owner.searchInput.disabled)
              report(owner, rejectedSourceMessage, true);
          });
        }
        if (recoveredBatchAdmission && owner &&
            owner.attempt && owner.attempt.operationId && !owner.reading) {
          // The original submit has finished; a fast successful Core readback
          // can now safely start the next *different* batch source.
          owner.submitting = false;
          showAttempt(owner);
        }
        if (isCurrent(view)) {
          if (historicalAttempt) renderUnresolvedAttempts(view);
          updateInlineDeleteAvailability(view);
          renderImportFeedback(view);
        }
        if (isCurrent(view) && !view.attempt && !view.batch) {
          // Only a pre-admission failure permits read-only retry. A definite
          // HTTP rejection still requires an explicit sources refresh.
          if (preAdmissionFailed) updatePreview(view);
          else {
            view.localReencode.disabled = view.decision.value !== 'import';
            view.decision.disabled = false;
          }
          view.markedSelect.disabled = view.markedSources.length === 0;
          view.releaseButton.disabled =
            !view.markedSources.includes(view.markedSelect.value);
        }
      });
  }

  function activate(backendId, mountTarget) {
    deactivate();
    if (!mountTarget || typeof mountTarget.replaceChildren !== 'function') return;
    const root = element('section', 'media-import-panel');
    root.dataset.mobilePane = 'media';
    const heading = element('h3', '', 'Media Tools');
    const guidance = element('p', '', 'Vorhandene Videodateien (z. B. MP4 oder MKV) ' +
      'als reguläre VDR-Aufnahmen importieren. Fertige Aufnahmen werden im Menü „Aufnahmen“ abgespielt. ' +
      'Erkannten Dubletten wird automatisch die Rectools-Markierung zugewiesen.');
    const setupHint = element('details', 'media-import-setup-help');
    setupHint.appendChild(element('summary', '', 'Erste Schritte – wo liegen meine Filme?'));
    setupHint.appendChild(element('p', '',
      'Importordner einrichten unter Einstellungen → Add-ons → Media Tools → Importverzeichnisse. ' +
      'Trage dort die lokalen Ordner deines VDR-Backends ein, z. B. /data/mp4 und /data/mkv, ' +
      'jeweils mit einem Anzeigenamen. Das Aufnahmeverzeichnis ist das separate Ziel. ' +
      'Hostname und IP-Adresse sind dafür nicht nötig.'));
    setupHint.appendChild(element('p', '',
      'Nach dem Speichern und Aktivieren: „Verzeichnis scannen“, Film auswählen, ' +
      'technische Prüfung abwarten und „Film importieren“ bestätigen. ' +
      'Importieren ist nicht dasselbe wie Abspielen.'));
    root.appendChild(heading);
    root.appendChild(guidance);
    const reloadButton = element('button', 'media-import-reload', 'Verzeichnis scannen');
    reloadButton.type = 'button';
    root.appendChild(reloadButton);
    const scanNotice = element('p', 'media-import-scan-notice',
      'Noch nicht geprüft, ob die Quellenliste vollständig ist.');
    scanNotice.setAttribute('role', 'status');
    root.appendChild(scanNotice);
    const folderBreadcrumb = element('nav', 'media-import-breadcrumb');
    folderBreadcrumb.setAttribute('aria-label', 'Importordner');
    const folderList = element('div', 'media-import-folders');
    root.appendChild(folderBreadcrumb);
    root.appendChild(folderList);
    const searchLabel = element('label', 'media-import-search-label',
      'In gefundenen Filmen suchen');
    const searchInput = element('input', 'media-import-search');
    searchInput.type = 'search';
    searchInput.maxLength = 128;
    searchInput.placeholder = 'Filmtitel oder Quellenname';
    searchLabel.appendChild(searchInput);
    root.appendChild(searchLabel);
    const statusLabel = element('label', 'media-import-filter-label', 'Statusfilter');
    const statusFilter = element('select', 'media-import-filter');
    [
      ['all', 'Alle Quellen'],
      ['normal', 'Unmarkierte Dateien'],
      ['imported', 'Bereits importiert'],
      ['marked', 'Markierte Dateien']
    ].forEach(function (entry) {
      const option = element('option', '', entry[1]);
      option.value = entry[0];
      statusFilter.appendChild(option);
    });
    statusFilter.value = 'all';
    statusLabel.appendChild(statusFilter);
    root.appendChild(statusLabel);
    const visibleCount = element('p', 'media-import-visible-count');
    root.appendChild(visibleCount);
    const sourceDetails = element('p', 'media-import-source-details');
    const technical = element('details', 'media-import-technical-details');
    technical.appendChild(element('summary', '', 'Technische Details'));
    technical.appendChild(sourceDetails);
    const operationDiagnostics = element('pre', 'media-import-operation-diagnostics',
      'Noch keine Operationsdiagnose.');
    technical.appendChild(operationDiagnostics);
    root.appendChild(element('h4', '', 'Einzelimport'));
    const label = element('label', '', '1. Film oder Serienfolge auswählen');
    const select = element('select', 'media-import-source');
    select.disabled = true;
    label.appendChild(select);
    root.appendChild(label);
    const preview = element('p', 'media-import-preview',
      'Nach der Filmauswahl wird die Diagnose automatisch erstellt.');
    preview.setAttribute('role', 'status');
    root.appendChild(preview);
    const previewCard = element('div', 'media-import-preview-card');
    previewCard.setAttribute('role', 'status');
    const importFeedback = element('div', 'media-import-import-feedback');
    importFeedback.hidden = true;
    importFeedback.setAttribute('role', 'status');
    importFeedback.setAttribute('aria-live', 'polite');
    const importFeedbackTitle = element('strong', 'media-import-import-title');
    const importFeedbackText = element('p', 'media-import-import-description');
    importFeedback.appendChild(importFeedbackTitle);
    importFeedback.appendChild(importFeedbackText);
    const operationProgress = element('div', 'media-import-operation-progress');
    operationProgress.hidden = true;
    operationProgress.setAttribute('role', 'status');
    const operationProgressBar = element('progress', 'media-import-operation-progress-bar');
    operationProgressBar.setAttribute('aria-label', 'Fortschritt des Media-Tools-Auftrags');
    const operationProgressText = element('p', 'media-import-operation-progress-text');
    operationProgress.appendChild(operationProgressBar);
    operationProgress.appendChild(operationProgressText);
    const previewRetryButton = element('button', 'media-import-preview-retry', 'Vorschau erneut prüfen');
    previewRetryButton.type = 'button';
    previewRetryButton.hidden = true;
    root.appendChild(previewRetryButton);
    const choiceLabel = element('label', 'media-import-decision-label', 'Video muss umkodiert werden – wie möchtest du vorgehen?');
    choiceLabel.hidden = true;
    const decision = element('select', 'media-import-decision');
    decision.disabled = true;
    [
      ['', 'Bitte Bearbeitungsweg auswählen'],
      ['import', 'Auf dem VDR umkodieren (H.264)'],
      ['desktop', 'Auf PC umkodieren (z. B. HandBrake)']
    ].forEach(function (choice) {
      const option = element('option', '', choice[1]);
      option.value = choice[0];
      decision.appendChild(option);
    });
    decision.value = 'import';
    choiceLabel.appendChild(decision);
    root.appendChild(choiceLabel);
    const encodeLabel = element('label', 'media-import-encode-label');
    const encodeCaption = element('span', 'media-import-encode-caption',
      'Lokale H.264-Umkodierung nur nach ausdrücklicher Zustimmung');
    encodeLabel.hidden = true;
    encodeLabel.appendChild(encodeCaption);
    const localReencode = element('input', 'media-import-local-reencode');
    localReencode.type = 'checkbox';
    localReencode.checked = false;
    localReencode.disabled = true;
    encodeLabel.appendChild(localReencode);
    root.appendChild(encodeLabel);
    const deleteDuplicateButton = element('button', 'media-import-delete-duplicate',
      'Dublette aus Importquelle löschen');
    deleteDuplicateButton.type = 'button';
    deleteDuplicateButton.hidden = true;
    deleteDuplicateButton.disabled = true;
    const startButton = element('button', 'media-import-start', 'Import starten');
    startButton.type = 'button';
    startButton.disabled = true;
    root.appendChild(startButton);
    const skipButton = element('button', 'media-import-skip', 'Film überspringen');
    skipButton.type = 'button';
    skipButton.hidden = true;
    skipButton.disabled = true;
    root.appendChild(skipButton);
    const markedLabel = element('label', 'media-import-marked-label',
      'Nur zur Fehlerkorrektur: falsch markierte Datei auswählen');
    const markedSelect = element('select', 'media-import-marked-source');
    markedSelect.disabled = true;
    markedLabel.appendChild(markedSelect);
    root.appendChild(markedLabel);
    const releaseButton = element('button', 'media-import-release',
      'Ausnahme: Markierung zurücksetzen');
    releaseButton.type = 'button';
    releaseButton.disabled = true;
    releaseButton.hidden = true;
    root.appendChild(releaseButton);
    const refreshButton = element('button', 'media-import-refresh', 'Vorgang prüfen');
    refreshButton.type = 'button';
    refreshButton.hidden = true;

    const selectAllVisibleButton = element('button', 'media-import-select-all',
      'Alle sichtbaren Importfilme auswählen');
    selectAllVisibleButton.type = 'button';
    selectAllVisibleButton.disabled = true;
    root.appendChild(selectAllVisibleButton);
    const selectionRows = element('div', 'media-import-selection');
    root.appendChild(selectionRows);
    const selectionCount = element('p', 'media-import-selection-count');
    selectionCount.setAttribute('role', 'status');
    root.appendChild(selectionCount);
    const selectedBatchButton = element('button', 'media-import-batch-selected',
      'Ausgewählte Filme vorbereiten');
    selectedBatchButton.type = 'button';
    selectedBatchButton.disabled = true;
    root.appendChild(selectedBatchButton);
    const selectedDeleteButton = element('button',
      'media-import-batch-delete',
      'Ausgewählte Dubletten löschen');
    selectedDeleteButton.type = 'button';
    selectedDeleteButton.disabled = true;
    root.appendChild(selectedDeleteButton);
    const deleteBatchResults = element('div', 'media-import-delete-batch-results');
    deleteBatchResults.setAttribute('role', 'status');
    root.appendChild(deleteBatchResults);
    const batchButton = element('button', 'media-import-batch',
      'Alle sichtbaren Importfilme vorbereiten');
    batchButton.type = 'button';
    batchButton.disabled = true;
    root.appendChild(batchButton);
    const batchSummary = element('p', 'media-import-batch-summary');
    batchSummary.setAttribute('role', 'status');
    root.appendChild(batchSummary);
    const batchReviewList = element('div', 'media-import-batch-review');
    root.appendChild(batchReviewList);
    const batchConfirmButton = element('button', 'media-import-batch-confirm',
      'Geeignete Filme jetzt importieren');
    batchConfirmButton.type = 'button';
    batchConfirmButton.hidden = true;
    batchConfirmButton.disabled = true;
    root.appendChild(batchConfirmButton);
    const batchStopButton = element('button', 'media-import-batch-stop',
      'Nach aktuellem Auftrag anhalten');
    batchStopButton.type = 'button';
    batchStopButton.hidden = true;
    root.appendChild(batchStopButton);
    root.appendChild(refreshButton);
    const newButton = element('button', 'media-import-new', 'Neuen Import vorbereiten');
    newButton.type = 'button';
    newButton.hidden = true;
    root.appendChild(newButton);
    const message = element('p', 'status');
    message.setAttribute('role', 'status');
    message.setAttribute('aria-live', 'polite');
    root.appendChild(message);
    const operationDetail = element('p', 'media-import-operation');
    root.appendChild(operationDetail);
    root.appendChild(technical);
    // Present the existing actions in a full-width media-library layout.
    // DOM ownership, handlers and Core/Agent operations remain unchanged.
    const titleBlock = element('div', 'media-import-title-block');
    titleBlock.appendChild(heading);
    titleBlock.appendChild(guidance);
    titleBlock.appendChild(setupHint);
    const header = element('header', 'media-import-header');
    header.appendChild(titleBlock);
    header.appendChild(reloadButton);
    const toolbar = element('div', 'media-import-toolbar');
    toolbar.appendChild(searchLabel);
    toolbar.appendChild(statusLabel);
    const statusStrip = element('div', 'media-import-status-strip');
    const completedNotice = element('div', 'media-import-completed-notice');
    completedNotice.setAttribute('role', 'status');
    completedNotice.textContent = completedOperations[backendId] || '';
    completedNotice.hidden = !completedNotice.textContent;
    statusStrip.appendChild(visibleCount);
    statusStrip.appendChild(scanNotice);
    const backgroundNotice = element('p', 'media-import-background-notice',
      'Technische Hintergrundprüfung startet nach dem Quellenscan.');
    backgroundNotice.setAttribute('role', 'status');
    statusStrip.appendChild(backgroundNotice);
    statusStrip.appendChild(completedNotice);
    const recentResults = element('details', 'media-import-recent-results');
    recentResults.hidden = true;
    statusStrip.appendChild(recentResults);
    statusStrip.appendChild(operationProgress);
    const unresolvedList = element('div', 'media-import-unresolved-operations');
    statusStrip.appendChild(unresolvedList);
    const library = element('section', 'media-import-pane media-import-library');
    library.appendChild(element('h4', '', 'Serien und Ordner'));
    library.appendChild(folderBreadcrumb);
    library.appendChild(folderList);
    library.appendChild(element('h5', 'media-import-groups-title',
      'Serien und Ordnergruppen'));
    const seriesGroups = element('div', 'media-import-series-groups');
    library.appendChild(seriesGroups);
    const episodes = element('section', 'media-import-pane media-import-episodes');
    episodes.appendChild(element('h4', '', 'Filme und Episoden'));
    const seriesCaption = element('p', 'media-import-series-caption');
    episodes.appendChild(seriesCaption);
    const seasonLabel = element('label', 'media-import-season-label', 'Staffel auswählen');
    const seasonFilter = element('select', 'media-import-season-filter');
    seasonLabel.appendChild(seasonFilter);
    seasonLabel.hidden = true;
    episodes.appendChild(seasonLabel);
    label.className = 'media-import-select-label';
    episodes.appendChild(label);
    episodes.appendChild(element('p', 'media-import-multi-select-hint',
      'Einen Film anklicken, um ihn zu importieren. Mehrere Filme mit Haken auswählen. ' +
      'Bei Dubletten wählen die Haken die Quelldatei zum Löschen aus.'));
    episodes.appendChild(selectionRows);
    // Keep the existing batch controls next to their selection. On phones
    // the old footer below all panes was not visible while picking movies.
    const batchActions = element('section', 'media-import-batch-actions');
    batchActions.appendChild(element('h4', '', 'Sammelaktionen'));
    batchActions.appendChild(selectionCount);
    batchActions.appendChild(selectAllVisibleButton);
    batchActions.appendChild(selectedBatchButton);
    batchActions.appendChild(selectedDeleteButton);
    batchActions.appendChild(deleteBatchResults);
    batchActions.appendChild(batchButton);
    batchActions.appendChild(batchSummary);
    batchActions.appendChild(batchReviewList);
    batchActions.appendChild(batchConfirmButton);
    batchActions.appendChild(batchStopButton);
    episodes.appendChild(batchActions);
    const detail = element('section', 'media-import-pane media-import-detail');
    const mobileBack = element('button', 'media-import-mobile-back',
      '← Zur Medienliste');
    mobileBack.type = 'button';
    mobileBack.addEventListener('click', function () {
      setMobilePane(view, 'media');
    });
    detail.appendChild(mobileBack);
    detail.appendChild(element('h4', '', 'Film und Import'));
    detail.appendChild(previewCard);
    detail.appendChild(previewRetryButton);
    detail.appendChild(choiceLabel);
    detail.appendChild(encodeLabel);
    detail.appendChild(skipButton);
    // Rectools markers are normal workflow state, not a request to release.
    // Keep the existing explicit recovery path exclusively under collapsed
    // technical details, away from ordinary import/PC handoff actions.
    technical.appendChild(markedLabel);
    technical.appendChild(releaseButton);
    technical.appendChild(preview);
    technical.appendChild(operationDetail);
    detail.appendChild(technical);
    const mobileNav = element('nav', 'media-import-mobile-nav');
    mobileNav.setAttribute('aria-label', 'Media-Tools-Ansichten');
    const mobileButtons = Object.create(null);
    [['folders', 'Ordner'], ['media', 'Medien'], ['details', 'Details']]
      .forEach(function (entry) {
        const button = element('button', 'media-import-mobile-switch', entry[1]);
        button.type = 'button';
        button.setAttribute('aria-pressed', 'false');
        button.addEventListener('click', function () {
          setMobilePane(view, entry[0]);
        });
        mobileButtons[entry[0]] = button;
        mobileNav.appendChild(button);
      });
    const workspace = element('div', 'media-import-workspace');
    workspace.appendChild(library);
    workspace.appendChild(episodes);
    workspace.appendChild(detail);
    const footer = element('section', 'media-import-footer');
    footer.appendChild(message);
    importFeedback.appendChild(refreshButton);
    importFeedback.appendChild(newButton);
    root.replaceChildren(header, toolbar, statusStrip, mobileNav, workspace, footer);
    mountTarget.replaceChildren(root);
    const view = {owner: owner, backendId: backendId, root: root,
      select: select, startButton: startButton,
      reloadButton: reloadButton,
      searchInput: searchInput, statusFilter: statusFilter,
      folderBreadcrumb: folderBreadcrumb, folderList: folderList,
      seriesGroups: seriesGroups, seriesCaption: seriesCaption,
      seasonLabel: seasonLabel, seasonFilter: seasonFilter, seasonKey: '',
      mobileButtons: mobileButtons, folderPath: '',
      visibleCount: visibleCount, normalLabel: label, markedLabel: markedLabel,
      allOrdinary: [], allMarked: [],
      localReencode: localReencode, encodeLabel: encodeLabel,
      encodeCaption: encodeCaption, decision: decision,
      choiceLabel: choiceLabel, skipButton: skipButton,
      deleteDuplicateButton: deleteDuplicateButton,
      markedSelect: markedSelect, releaseButton: releaseButton, markedSources: [],
      batchButton: batchButton, batchStopButton: batchStopButton,
      selectedDeleteButton: selectedDeleteButton,
      deleteBatchResults: deleteBatchResults, deleteBatchReview: null,
      deleteBatchRefreshPending: false,
      batchSummary: batchSummary, batchReviewList: batchReviewList,
      batchConfirmButton: batchConfirmButton, batchReview: null,
      reviewGeneration: 0, inspectingBatch: false,
      duplicateQueue: [], duplicateReviewPending: false,
      resumeDuplicateReview: false,
      selectAllVisibleButton: selectAllVisibleButton,
      selectionRows: selectionRows, selectionCount: selectionCount,
      selectedBatchButton: selectedBatchButton, checkedSourceIds: new Set(),
      checkedDuplicateIds: new Set(),
      batch: activeBatches[backendId] || null,
      refreshButton: refreshButton, newButton: newButton,
      message: message, operationDetail: operationDetail,
      operationDiagnostics: operationDiagnostics,
      importFeedback: importFeedback, importFeedbackTitle: importFeedbackTitle,
      importFeedbackText: importFeedbackText,
      operationProgress: operationProgress, operationProgressBar: operationProgressBar,
      operationProgressText: operationProgressText,
      scanNotice: scanNotice, backgroundNotice: backgroundNotice,
      completedNotice: completedNotice,
      recentResults: recentResults, recentImportRecords: [], receiptChecks: new Map(),
      unresolvedList: unresolvedList, unresolvedReading: Object.create(null),
      unresolvedReadQueued: Object.create(null),
      sourceDetails: sourceDetails,
      preview: preview, previewCard: previewCard,
      previewRetryButton: previewRetryButton,
      sourceTitles: Object.create(null),
      previewTimer: null, previewGeneration: 0, previewReads: 0,
      previewEventRevision: 0, previewWake: null, selectedPreviewPending: false,
      selectedPreviewSettled: null, selectedPreviewResolve: null, batchPreviewWait: null,
      previewResult: null, previewStatus: '', previewFailed: false,
      previewCache: checkedPreviewsByBackend[backendId] ||
        (checkedPreviewsByBackend[backendId] = new Map()),
      backgroundTimer: null, backgroundGeneration: 0, backgroundBusy: false,
      backgroundStates: new Map(), backgroundPreviewWait: null,
      backgroundReadOwner: null, backgroundResumeNeeded: false,
      metadataReview: Object.create(null), metadataPreviewOwner: null,
      metadataPreviewWait: null,
      onlineSeq: 0, onlineItems: [], onlineSelected: null,
      onlineSeries: null, onlineSeason: null, onlineMode: 'search',
      onlineKind: 'movie', onlineQuery: '', onlineStatus: '', onlinePending: false,
      onlineSourceId: '', onlineUserControlled: false,
      onlineAuto: false, onlineAutoSelected: false,
      sources: [], sourcesGeneration: 0, submitting: false, reading: false,
      reads: 0, manualCheckQueued: false, lastManualCheck: '',
      operationEventSource: null, operationEventId: '', operationReadQueued: false,
      operationBrowsingEnabled: false,
      sourceEventSource: null, sourceEventsOpened: false,
      sourceRefreshBusy: false, sourceRefreshPending: false,
      attempt: activeAttempts[backendId] || null};
    current = view;
    ensureSourceEvents(view);
    // Mobile browsers can suspend an SSE connection without navigating away.
    // One foreground return performs a single read of the existing operation;
    // no polling timer, mutation request or automatic replay.
    if (typeof global.document.addEventListener === 'function') {
      view.resumeStatusOnVisibility = function () {
        if (!isCurrent(view) || global.document.visibilityState !== 'visible')
          return;
        if (view.sourceRefreshPending) queueSourceRefresh(view);
        signalPreviewChange(view);
        refreshUnresolvedImports(view);
        if (!view.attempt || !view.attempt.operationId ||
            view.submitting || view.reading) return;
        void readOperation(view);
      };
      global.document.addEventListener(
        'visibilitychange', view.resumeStatusOnVisibility);
    }
    // Switching tabs must not erase the most recent inventory just because
    // the Agent's lease temporarily expired between two views.
    const savedInventory = lastGoodSourceInventories[backendId];
    if (savedInventory) {
      view.allOrdinary = savedInventory.ordinary.map(function (item, index) {
        return {sourceId: item.sourceId,
          label: item.label || ('Film ' + (index + 1)),
          folder: item.folder || '',
          folderKnown: Object.prototype.hasOwnProperty.call(item, 'folder'),
          recordingPresent: item.recordingStatus === 'recording_present'};
      }).sort(compareSources);
      view.allMarked = savedInventory.marked.slice().sort(compareSources);
      view.allOrdinary.forEach(function (item) {
        view.sourceTitles[item.sourceId] = item.label;
      });
      filterVisibleSources(view);
      view.scanNotice.textContent = 'Letzte erfolgreich geladene Liste. ' +
        'Aktualisierung läuft; vorhandene Aufnahmen bleiben sichtbar.';
    }
    renderUnresolvedAttempts(view);
    updateOperationDiagnostics(view);
    if (view.batch && view.batch.kind === 'delete')
      renderDeleteBatch(view, view.batch);
    setMobilePane(view, 'media');
    searchInput.addEventListener('input', function () {
      view.checkedDuplicateIds.clear();
      view.checkedSourceIds.clear();
      filterVisibleSources(view);
      setMobilePane(view, 'media');
    });
    statusFilter.addEventListener('change', function () {
      view.checkedDuplicateIds.clear();
      view.checkedSourceIds.clear();
      filterVisibleSources(view);
      setMobilePane(view, 'media');
    });
    seasonFilter.addEventListener('change', function () {
      if (!isCurrent(view) || ((view.batch || view.attempt) &&
          !mayBrowseDuringOperation(view))) return;
      view.seasonKey = seasonFilter.value;
      view.checkedDuplicateIds.clear();
      view.checkedSourceIds.clear();
      filterVisibleSources(view);
      setMobilePane(view, 'media');
    });
    selectAllVisibleButton.addEventListener('click', function () {
      if (!isCurrent(view) || batchSelectionBlocked(view)) return;
      const ids = importableSourceIds(view);
      const allSelected = ids.length > 0 && ids.every(function (id) {
        return view.checkedSourceIds.has(id);
      });
      ids.forEach(function (id) {
        if (allSelected) view.checkedSourceIds.delete(id);
        else view.checkedSourceIds.add(id);
      });
      // Only the visible import selection changes; duplicate selection and
      // opened individual details are independent.
      Array.from(view.selectionRows.children).forEach(function (row) {
        if (!ids.includes(row.dataset.sourceId)) return;
        const checkbox = row.querySelector('.media-import-episode-check');
        if (checkbox) checkbox.checked = !allSelected;
      });
      updateSelectionCount(view);
    });
    selectedBatchButton.addEventListener('click', function () {
      return startBatch(view, true);
    });
    selectedDeleteButton.addEventListener('click', function () {
      return startDeleteBatch(view);
    });
    previewRetryButton.addEventListener('click', function () {
      if (!isCurrent(view) || ((view.batch || view.attempt) &&
          !mayBrowseDuringOperation(view)) || view.submitting ||
          !view.sources.includes(view.select.value)) return;
      refreshSelectedPreview(view, true);
    });
    select.addEventListener('change', function () {
      markedSelect.value = '';
      releaseButton.disabled = true;
      releaseButton.hidden = true;
      startButton.disabled = view.submitting || Boolean(view.attempt) ||
        !view.sources.includes(select.value);
      sourceDetails.textContent = view.sources.includes(select.value)
        ? 'Auswahl-ID: ' + select.value : '';
      refreshSelectedPreview(view);
      setMobilePane(view, view.sources.includes(select.value) ? 'details' : 'media');
    });
    decision.addEventListener('change', function () {
      if (!isCurrent(view) || view.batch ||
          (view.attempt && !canRetryImport(view, view.select.value)) ||
          !view.previewResult ||
          !['ready', 'insufficient'].includes(view.previewResult.status) ||
          !view.previewResult.videoReencodeRequired) return;
      // The visible VDR choice is per-film permission for local encoding.
      // The existing 'local' Core request still needs its own confirmation.
      localReencode.checked = decision.value === 'import';
      batchButton.disabled = true;
      updateSelectionCount(view);
      updatePreview(view);
    });
    localReencode.addEventListener('change', function () {
      if (!isCurrent(view) || view.submitting ||
          (view.attempt && !canRetryImport(view, view.select.value)) || view.batch) return;
      updateSelectionCount(view);
      updatePreview(view);
    });
    startButton.addEventListener('click', function () { return startImport(view); });
    skipButton.addEventListener('click', function () { return startImport(view, false, 'skip'); });
    deleteDuplicateButton.addEventListener('click', function () {
      if (!prepareIndependentDelete(view, view.select.value)) return;
      return startImport(view, false, 'delete_duplicate');
    });
    markedSelect.addEventListener('change', function () {
      releaseButton.disabled = view.submitting || Boolean(view.attempt) ||
        !view.markedSources.includes(markedSelect.value);
      releaseButton.hidden = !view.markedSources.includes(markedSelect.value);
    });
    releaseButton.addEventListener('click', function () {
      return startImport(view, true);
    });
    batchButton.addEventListener('click', function () { return startBatch(view); });
    batchConfirmButton.addEventListener('click', function () { return confirmBatch(view); });
    batchStopButton.addEventListener('click', function () {
      stopBatch(view, 'Aktuelle Core-Operation bleibt unverändert.');
    });
    reloadButton.addEventListener('click', function () { return loadSources(view); });
    refreshButton.addEventListener('click', function () {
      return readOperation(view, true);
    });
    newButton.addEventListener('click', function () {
      if (!isCurrent(view) || view.batch || !view.attempt ||
          !terminalState(view.attempt.state) || view.reading) return;
      const nextSource = view.select.value &&
        view.select.value !== view.attempt.sourceId &&
        view.sources.includes(view.select.value) ? view.select.value : '';
      closeOperationEvents(view);
      delete activeAttempts[backendId];
      view.attempt = null;
      view.reads = 0;
      view.localReencode.checked = false;
      view.localReencode.disabled = true;
      view.decision.value = 'import';
      view.decision.disabled = false;
      view.startButton.textContent = 'Import starten';
      view.newButton.hidden = true;
      view.refreshButton.hidden = true;
      view.reloadButton.disabled = false;
      view.operationDetail.textContent = '';
      renderImportFeedback(view);
      updateOperationDiagnostics(view);
      if (nextSource) {
        // Film B was already selected during film A's execution. Preserve its
        // existing preview instead of forcing the user to start over.
        if (view.previewResult && view.previewResult.sourceId === nextSource)
          updatePreview(view);
        else
          refreshSelectedPreview(view);
        return Promise.resolve();
      }
      return loadSources(view);
    });
    // Open immediately. An intermittent capability/lease observation must
    // never blank an installed add-on. Inventory is read-only, while the
    // existing Core admission check remains mandatory for each mutation.
    // No new Agent, authorization bypass, or automatic import is introduced.
    return Promise.resolve().then(function () {
      if (!isCurrent(view)) return;
      if (view.attempt) {
        showAttempt(view);
        if (!view.sources.length && !view.allMarked.length)
          return loadSources(view);
        return;
      }
      return loadSources(view).then(function () {
        return restoreDurableAttempt(view);
      });
    }).catch(function (error) {
      if (isCurrent(view)) report(view, operationError(error), true);
    });
  }

  const api = Object.freeze({
    checkCapability: checkCapability,
    readCapabilityState: readCapabilityState,
    activate: activate,
    deactivate: deactivate,
    clearSession: clearSession
  });
  global.VdrSuiteMediaImport = api;
  if (global.VdrSuitePlatform && typeof global.VdrSuitePlatform.registerModule === 'function') {
    global.VdrSuitePlatform.registerModule('media-import', api);
  }
})(window);
