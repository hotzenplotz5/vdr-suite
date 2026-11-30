// Recording action workflows for the independent Recordings 2 runtime.
(function (global) {
  'use strict';

  const shared = global.VdrSuiteRecordings2Shared;
  const folderArtwork = global.VdrSuiteRecordings2FolderArtwork;
  if (!shared) {
    console.error('VDR-Suite Recordings 2 shared runtime is unavailable');
    return;
  }

  const STYLE_ID = 'vdr-suite-recordings2-actions-styles';
  const READBACK_DEADLINE_MS = 45000;
  const DELETE_QUEUE_BY_BACKEND = new Map();

  function moveEditorRuntime() {
    const runtime = global.VdrSuiteRecordings2MoveEditor;
    if (!runtime) throw new Error('Recordings 2 Move-Editor ist nicht verfügbar.');
    return runtime;
  }

  function normalizeFolderPath(value) {
    return moveEditorRuntime().normalizeFolderPath(value);
  }

  function targetFolderPath(value) {
    return moveEditorRuntime().targetFolderPath(value);
  }

  function composeNewFolderTarget(basePath, folderName) {
    return moveEditorRuntime().composeNewFolderTarget(basePath, folderName);
  }

  function resolveMoveTarget(targetValue, newFolderValue, currentPath) {
    return moveEditorRuntime().resolveMoveTarget(targetValue, newFolderValue, currentPath);
  }

  function localTitle(recording) {
    const raw = shared.decodeDisplayText(shared.first(
      recording,
      ['title', 'name', 'displayName'],
      shared.recordingTitle(recording)
    )).replace(/~/g, '/');
    const parts = raw.split('/').map(function (part) { return part.trim(); }).filter(Boolean);
    return parts.length ? parts[parts.length - 1] : 'Aufnahme';
  }

  function nativeLeaf(recording) {
    const value = String(shared.first(
      recording,
      ['backendNativeId', 'nativePath', 'path', 'fileName'],
      ''
    )).replace(/\\/g, '/').replace(/\/+$/, '');
    const parts = value.split('/').filter(Boolean);
    return parts.length ? parts[parts.length - 1] : '';
  }

  function identity(recording) {
    return {
      nativeLeaf: nativeLeaf(recording),
      title: localTitle(recording).toLocaleLowerCase('de-DE'),
      start: String(shared.first(recording, ['startTime', 'start', 'date'], '')),
      duration: String(shared.first(recording, ['durationSeconds', 'duration'], ''))
    };
  }

  function candidateMatches(recording, expected) {
    const candidate = identity(recording);
    if (expected.nativeLeaf && candidate.nativeLeaf === expected.nativeLeaf) return true;
    if (!expected.title || candidate.title !== expected.title) return false;
    return Boolean(
      (expected.start && candidate.start === expected.start) ||
      (expected.duration && candidate.duration === expected.duration)
    );
  }

  function stringList(value) {
    return Array.isArray(value)
      ? value.map(function (entry) { return String(entry || '').trim(); }).filter(Boolean)
      : [];
  }

  function isDryRunReady(result) {
    return Boolean(result) &&
      result.success === false &&
      String(result.message || '') === 'dry-run backend execution skipped' &&
      stringList(result.warnings).includes('dry-run only') &&
      stringList(result.errors).length === 0;
  }

  function actionError(result, fallback) { const errors = stringList(result && result.errors);
    if (errors.some(function (value) { return value === 'recording_cut_operation_pending_delete_blocked' || value === 'recording_cut_active_delete_blocked'; })) return 'Original kann während des laufenden Schnitts nicht gelöscht werden.';
    if (errors.some(function (value) { return ['recording_cut_state_unavailable_delete_blocked', 'recording_cut_journal_unavailable_delete_blocked', 'recording_cut_journal_invalid_delete_blocked', 'recording_identity_unavailable_delete_blocked'].includes(value); })) return 'Löschen ist gesperrt, weil der Schnittstatus nicht sicher bestätigt werden kann.';
    return errors.join('; ') || String(result && (result.message || result.error) || fallback || 'Aktion wurde abgelehnt.');
  }
  function actionPayload(recording, backendId, action, extra) {
    const payload = {
      backendId: String(backendId || 'default'),
      recordingId: String(shared.first(recording, ['recordingId', 'id', 'nativeId'], '')),
      action: String(action || '').toUpperCase(),
      dryRun: true
    };
    const optional = {
      recordingPath: shared.first(recording, ['path', 'fileName', 'directory'], ''),
      backendNativeId: shared.first(recording, ['backendNativeId', 'nativePath'], ''),
      recordingTitle: shared.first(recording, ['title', 'name', 'displayName'], '')
    };
    Object.keys(optional).forEach(function (key) {
      if (String(optional[key] || '').trim()) payload[key] = String(optional[key]);
    });
    Object.keys(extra || {}).forEach(function (key) {
      const value = extra[key];
      if (value !== undefined && value !== null && value !== '') payload[key] = value;
    });
    return payload;
  }

  function installStyles() {
    if (document.getElementById(STYLE_ID)) return;
    const style = document.createElement('style');
    style.id = STYLE_ID;
    style.textContent = `
.recordings2-actions{display:grid;gap:.65rem;padding:.75rem;border:1px solid rgba(96,165,250,.35);border-radius:.82rem;background:rgba(15,23,42,.72)}
.recordings2-actions>summary,.recordings2-action-editor>summary{cursor:pointer;color:#f8fafc;font-weight:850}
.recordings2-action-copy{color:#94a3b8;font-size:.78rem;line-height:1.4}
.recordings2-action-list{display:grid;gap:.55rem}.recordings2-action-editor{padding:.65rem;border:1px solid rgba(148,163,184,.22);border-radius:.72rem;background:rgba(2,6,23,.65)}
.recordings2-action-body{display:grid;gap:.55rem;margin-top:.65rem}.recordings2-action-body label{display:grid;gap:.25rem;color:#cbd5e1;font-size:.78rem;font-weight:750}
.recordings2-action-body input{width:100%;min-height:2.7rem;padding:.55rem .65rem;border:1px solid #475569;border-radius:.62rem;background:#111827;color:#f8fafc;font:inherit}
.recordings2-action-buttons{display:flex;flex-wrap:wrap;gap:.45rem}.recordings2-action-buttons button{flex:1 1 10rem}.recordings2-action-buttons .danger{border-color:rgba(248,113,113,.65);background:rgba(153,27,27,.35);color:#fee2e2}
.recordings2-action-status{min-height:1.35rem;padding:.55rem .62rem;border:1px solid rgba(148,163,184,.2);border-radius:.62rem;background:rgba(30,41,59,.55);color:#cbd5e1;font-size:.78rem;line-height:1.35}
.recordings2-action-status.error{border-color:rgba(248,113,113,.5);color:#fecaca}.recordings2-action-status.success{border-color:rgba(34,197,94,.45);color:#bbf7d0}.recordings2-action-status.pending{border-color:rgba(56,189,248,.45);color:#bae6fd}
.recordings2-folder-browser{display:grid;gap:.45rem;padding:.55rem;border:1px solid rgba(148,163,184,.2);border-radius:.62rem;background:rgba(15,23,42,.7)}.recordings2-folder-browser-buttons{display:grid;grid-template-columns:repeat(auto-fit,minmax(9rem,1fr));gap:.4rem}
@media(max-width:720px){.recordings2-action-buttons{display:grid;grid-template-columns:1fr}.recordings2-action-buttons button{width:100%}}
`;
    document.head.appendChild(style);
  }

  function create(options) {
    const config = options && typeof options === 'object' ? options : {};

    function state() {
      return typeof config.getState === 'function' ? config.getState() : {};
    }

    function clientApi() {
      return shared.clientApi();
    }

    function requestFolder(path, backendId) {
      const api = clientApi();
      if (!api || typeof api.fetchClientRecordingFolder !== 'function') {
        return Promise.reject(new Error('Aufnahmeordner-API ist nicht verfügbar.'));
      }
      return api.fetchClientRecordingFolder({
        query: {
          backend: backendId || state().backendId || shared.selectedBackendId(),
          path: targetFolderPath(path),
          limit: shared.PAGE_SIZE,
          offset: 0,
          _: String(Date.now())
        },
        cache: 'no-store',
        credentials: 'same-origin'
      });
    }

    function requestBrowsableFolder(path) {
      return requestFolder(path).then(function (data) {
        if (!folderArtwork || typeof folderArtwork.resolveLeaves !== 'function') return data;
        return folderArtwork.resolveLeaves(data, requestFolder).then(function (result) {
          return Object.assign({}, data, {
            folders: result.folders,
            folderCount: result.folders.length
          });
        });
      });
    }

    function findMatchingRecording(data, expected, leafName, exactNative, backendId) {
      function matches(candidate) {
        return exactNative ? String(shared.first(candidate, ['backendNativeId', 'nativePath', 'path', 'fileName'], '')) === exactNative : candidateMatches(candidate, expected);
      }
      const direct = shared.recordingList(data).find(matches);
      if (direct) return Promise.resolve(direct);

      const normalizedLeaf = String(leafName || '').trim().toLocaleLowerCase('de-DE');
      if (!normalizedLeaf) return Promise.resolve(null);
      const folder = shared.folderList(data).find(function (entry) {
        const name = shared.decodeDisplayText(shared.first(entry, ['name'], ''))
          .toLocaleLowerCase('de-DE');
        return shared.number(entry.recordingCount, 0) === 1 && name === normalizedLeaf;
      });
      if (!folder) return Promise.resolve(null);
      return requestFolder(shared.first(folder, ['path'], ''), backendId).then(function (child) {
        return shared.recordingList(child).find(matches) || null;
      });
    }

    function run(mode, recording, action, extra) {
      const api = clientApi();
      const backendId = recording.backendId || state().backendId || shared.selectedBackendId();
      const payload = actionPayload(recording, backendId, action, extra);
      if (!api) return Promise.reject(new Error('Recording-Action-API ist nicht verfügbar.'));
      if (mode === 'execute') {
        if (typeof api.fetchClientRecordingActionExecution !== 'function') {
          return Promise.reject(new Error('Recording-Action-Ausführung ist nicht verfügbar.'));
        }
        return api.fetchClientRecordingActionExecution({
          payload: payload,
          cache: 'no-store',
          credentials: 'same-origin'
        });
      }
      if (typeof api.fetchClientRecordingActionValidation !== 'function') {
        return Promise.reject(new Error('Recording-Action-Validierung ist nicht verfügbar.'));
      }
      return api.fetchClientRecordingActionValidation({
        payload: payload,
        cache: 'no-store',
        credentials: 'same-origin'
      });
    }

    function setStatus(node, type, message) {
      node.className = 'recordings2-action-status' + (type ? ' ' + type : '');
      node.textContent = String(message || '');
    }

    function finishAction() {
      if (typeof config.completeAction === 'function') {
        config.completeAction();
        return;
      }
      if (typeof config.closeDetail === 'function') config.closeDetail();
      if (typeof config.reload === 'function') config.reload();
    }

    function waitForReadback(check, backendId, timeoutMessage) {
      return new Promise(function (resolve, reject) {
        const api = clientApi();
        const source = api && typeof api.createClientLiveUpdateSource === 'function'
          ? api.createClientLiveUpdateSource() : null;
        let done = false, reading = false, pending = false, scheduled = false, lastError = null;
        let deadline = null;
        function finish(error) {
          if (done) return;
          done = true;
          if (deadline !== null) global.clearTimeout(deadline);
          if (source) source.close();
          if (error) reject(error); else resolve();
        }
        function kick() {
          if (done) return;
          pending = true;
          if (reading || scheduled) return;
          scheduled = true;
          Promise.resolve().then(function () {
            scheduled = false;
            if (done || reading || !pending) return;
            pending = false; reading = true;
            return Promise.resolve().then(check).then(function (ready) {
              lastError = null;
              if (ready) finish(null);
            }).catch(function (error) { lastError = error; }).finally(function () {
              reading = false;
              if (pending) kick();
            });
          });
        }
        if (source) {
          source.onopen = kick;
          source.addEventListener('resync', kick);
          source.addEventListener('update', function (event) {
            let data;
            try { data = JSON.parse(event.data); } catch (_) { return; }
            if (data && data.backendId === backendId && Array.isArray(data.changedDomains) &&
                data.changedDomains.includes('recordings')) kick();
          });
        }
        // Terminal deadline only. No recurring request or mutation retry.
        deadline = global.setTimeout(function () { finish(lastError || new Error(timeoutMessage)); }, READBACK_DEADLINE_MS);
        kick();
      });
    }

    function renameReadback(recording, newName) {
      const expected = identity(recording);
      const normalizedName = shared.decodeDisplayText(newName).toLocaleLowerCase('de-DE');
      const path = state().path || '', backendId = recording.backendId;
      return function () {
        return requestFolder(path, backendId).then(function (data) {
          return findMatchingRecording(data, expected, normalizedName, null, backendId);
        }).then(function (candidate) {
          return Boolean(candidate) &&
            localTitle(candidate).toLocaleLowerCase('de-DE') === normalizedName;
        });
      };
    }

    function moveReadback(recording, targetPath) {
      const expected = identity(recording);
      return function () {
        return requestFolder(targetPath, recording.backendId).then(function (data) {
          return findMatchingRecording(data, expected, expected.title, null, recording.backendId);
        }).then(function (candidate) {
          return Boolean(candidate);
        });
      };
    }

    function validate(recording, action, extra, status, executeButton, safetyCheck) {
      executeButton.disabled = true;
      setStatus(status, 'pending', 'Aktion wird geprüft …');
      return run('validate', recording, action, Object.assign({dryRun: true}, extra || {}))
        .then(function (result) {
          if (!result || result.valid !== true) {
            throw new Error(actionError(result, 'Validierung nicht freigegeben.'));
          }
          if (!safetyCheck) return result;
          setStatus(status, 'pending', 'Backend-Sicherheit wird als Dry-Run geprüft …');
          return run('execute', recording, action, Object.assign({dryRun: true}, extra || {}))
            .then(function (safetyResult) {
              if (!safetyCheck(safetyResult)) {
                throw new Error(actionError(safetyResult, 'Die Backend-Sicherheitsprüfung hat die Aktion nicht freigegeben.'));
              }
              return safetyResult;
            });
        })
        .then(function (result) {
          executeButton.disabled = false;
          setStatus(status, 'success', 'Prüfung erfolgreich. Die Aktion kann ausgeführt werden.');
          return result;
        })
        .catch(function (error) {
          executeButton.disabled = true;
          setStatus(status, 'error', error.message);
          throw error;
        });
    }

    function execute(recording, action, extra, status, button, readback, successMessage) {
      button.disabled = true;
      setStatus(status, 'pending', 'Aktion wird ausgeführt …');
      return run('execute', recording, action, Object.assign({dryRun: false}, extra || {}))
        .then(function (result) {
          if (!result || result.success !== true) {
            throw new Error(actionError(result, 'Das Backend hat die Aktion abgelehnt.'));
          }
          setStatus(status, 'pending', 'Backend bestätigt. Recording-Cache wird abgeglichen …');
          const current = () => status.isConnected !== false &&
            String(state().backendId || shared.selectedBackendId() || 'default') === recording.backendId;
          waitForReadback(readback, recording.backendId,
            'Backend bestätigt, aber der neue Recording-Cache-Stand ist noch nicht sichtbar. Bitte neu laden.')
            .then(function () {
              if (!current()) return;
              setStatus(status, 'success', successMessage);
              global.setTimeout(function () { if (current()) finishAction(); }, 250);
            }).catch(function (error) {
              if (current()) setStatus(status, 'error', 'Cache-Abgleich: ' + error.message);
            });
          return result;
        })
        .catch(function (error) {
          button.disabled = false;
          setStatus(status, 'error', error.message);
          throw error;
        });
    }

    function executeDelete(recording, status, button) {
      button.disabled = true;
      setStatus(status, 'pending', 'Aufnahme wird in den VDR-Papierkorb verschoben …');
      return run('execute', recording, 'DELETE', {dryRun: false})
        .then(function (result) {
          if (!result || result.success !== true) {
            throw new Error(actionError(result, 'Das Backend hat die Aktion abgelehnt.'));
          }
          setStatus(status, 'success', 'Aufnahme wurde in den VDR-Papierkorb verschoben.');
          if (typeof config.completeDelete === 'function') config.completeDelete(recording);
          else finishAction();
          return result;
        })
        .catch(function (error) {
          button.disabled = false;
          setStatus(status, 'error', error.message);
          throw error;
        });
    }

    function waitForDeleteSettlement(recording, sourcePath) {
      const native = String(shared.first(recording, ['backendNativeId', 'nativePath', 'path', 'fileName'], ''));
      return waitForReadback(function () {
        return requestFolder(sourcePath, recording.backendId).then(function (data) {
          return findMatchingRecording(data, identity(recording), localTitle(recording), native, recording.backendId);
        }).then(function (candidate) { return !candidate; });
      }, recording.backendId, 'Vorherige Papierkorb-Aktion ist noch nicht vollständig abgeschlossen.');
    }

    function enqueueDelete(recording, status, button, confirmDelete) {
      const backendId = recording.backendId;
      const sourcePath = state().path || '';
      let queue = DELETE_QUEUE_BY_BACKEND.get(backendId);
      if (!queue) {
        queue = {tail: Promise.resolve(), pending: 0};
        DELETE_QUEUE_BY_BACKEND.set(backendId, queue);
      }
      const previous = queue.tail;
      const wasQueued = queue.pending > 0;
      queue.pending += 1;
      button.disabled = true;
      if (wasQueued) setStatus(status, 'pending', 'Löschen vorgemerkt – wartet auf vorherige Papierkorb-Aktion …');
      const execution = previous.then(function () {
        return validate(recording, 'DELETE', {}, status, button, isDryRunReady)
          .then(function () {
            button.disabled = true;
            if (!confirmDelete()) {
              setStatus(status, '', 'Papierkorb-Aktion abgebrochen.');
              return null;
            }
            return executeDelete(recording, status, button);
          });
      });
      const settled = execution.then(function (result) {
        if (!result) return null;
        return waitForDeleteSettlement(recording, sourcePath).then(function () {
          return result;
        });
      });
      queue.tail = settled;
      const cleanup = function () {
        queue.pending = Math.max(0, queue.pending - 1);
        if (queue.pending === 0 && queue.tail === settled) {
          DELETE_QUEUE_BY_BACKEND.delete(backendId);
        }
      };
      settled.then(cleanup, cleanup);
      return execution;
    }

    function editor(title) {
      const details = document.createElement('details');
      details.className = 'recordings2-action-editor';
      details.appendChild(shared.node('summary', '', title));
      const body = document.createElement('div');
      body.className = 'recordings2-action-body';
      details.appendChild(body);
      return {details, body};
    }

    function textInput(body, labelText, value) {
      const label = document.createElement('label');
      label.appendChild(shared.node('span', '', labelText));
      const input = document.createElement('input');
      input.type = 'text';
      input.value = value || '';
      input.autocomplete = 'off';
      label.appendChild(input);
      body.appendChild(label);
      return input;
    }

    function createRenameEditor(recording) {
      const ui = editor('Umbenennen');
      const input = textInput(ui.body, 'Neuer Name', localTitle(recording));
      const status = shared.node('p', 'recordings2-action-status', 'Neuen Namen eingeben und prüfen.');
      status.setAttribute('role', 'status');
      const buttons = document.createElement('div');
      buttons.className = 'recordings2-action-buttons';
      let apply;
      const check = shared.createButton('Prüfen', function () {
        const newName = input.value.trim();
        if (!newName) {
          setStatus(status, 'error', 'Neuer Name darf nicht leer sein.');
          return;
        }
        validate(recording, 'RENAME', {newName: newName}, status, apply).catch(function () {});
      });
      apply = shared.createButton('Umbenennen', function () {
        const newName = input.value.trim();
        if (!newName || !global.confirm('Aufnahme wirklich in „' + newName + '“ umbenennen?')) return;
        execute(recording, 'RENAME', {newName: newName}, status, apply,
          renameReadback(recording, newName), 'Umbenennen abgeschlossen.').catch(function () {});
      });
      apply.disabled = true;
      input.addEventListener('input', function () {
        apply.disabled = true;
        setStatus(status, '', 'Name geändert – bitte erneut prüfen.');
      });
      buttons.append(check, apply);
      ui.body.append(status, buttons);
      return ui.details;
    }

    function renderFolderBrowser(holder, input, status, path) {
      setStatus(status, 'pending', 'Zielordner werden geladen …');
      requestBrowsableFolder(path).then(function (data) {
        const currentPath = targetFolderPath(shared.first(data, ['path'], path));
        holder.replaceChildren();
        holder.appendChild(shared.node('strong', '', currentPath
          ? shared.decodeDisplayText(currentPath) : 'Hauptordner'));
        const controls = document.createElement('div');
        controls.className = 'recordings2-action-buttons';
        controls.appendChild(shared.createButton('Diesen Ordner wählen', function () {
          input.value = currentPath || '/';
          setStatus(status, '', 'Ziel ausgewählt – bitte prüfen.');
          holder.hidden = true;
        }));
        if (currentPath) {
          controls.appendChild(shared.createButton('Eine Ebene zurück', function () {
            renderFolderBrowser(holder, input, status, shared.first(data, ['parentPath'], ''));
          }));
        }
        holder.appendChild(controls);
        const folders = document.createElement('div');
        folders.className = 'recordings2-folder-browser-buttons';
        shared.folderList(data).forEach(function (folder) {
          folders.appendChild(shared.createButton(
            shared.decodeDisplayText(shared.first(folder, ['name'], 'Ordner')),
            function () { renderFolderBrowser(holder, input, status, shared.first(folder, ['path'], '')); }
          ));
        });
        if (!shared.folderList(data).length) {
          folders.appendChild(shared.node('span', 'recordings2-action-copy', 'Keine Unterordner.'));
        }
        holder.appendChild(folders);
        holder.hidden = false;
        setStatus(status, '', 'Zielordner auswählen.');
      }).catch(function (error) {
        setStatus(status, 'error', error.message);
      });
    }

    function createMoveEditor(recording) {
      return moveEditorRuntime().create(recording, {
        shared: shared,
        editor: editor,
        textInput: textInput,
        renderFolderBrowser: renderFolderBrowser,
        setStatus: setStatus,
        state: state,
        validate: validate,
        execute: execute,
        moveReadback: moveReadback
      });
    }

    function createDeleteEditor(recording) {
      const ui = editor('In Papierkorb verschieben');
      ui.body.appendChild(shared.node('p', 'recordings2-action-copy',
        'Die Freigabe wird beim Öffnen geprüft. Erst danach kannst du das Verschieben bestätigen.'));
      const status = shared.node('p', 'recordings2-action-status', 'Freigabe noch nicht geprüft.');
      const buttons = document.createElement('div');
      buttons.className = 'recordings2-action-buttons';
      let busy = false, ready = false;
      function current() { return ui.details.isConnected && String(state().backendId || shared.selectedBackendId() || 'default') === recording.backendId; }
      const apply = shared.createButton('In Papierkorb verschieben', function () {
        if (busy || !ready || !current()) return;
        busy = true; ready = false; retry.disabled = true;
        enqueueDelete(recording, status, apply, function () {
          return current() && global.confirm('Aufnahme „' + localTitle(recording) + '“ in den VDR-Papierkorb verschieben?');
        }).catch(function () {}).finally(function () {
          busy = false; apply.disabled = true; retry.disabled = false;
        });
      }, 'danger');
      apply.disabled = true;
      function check() {
        if (busy || !current()) return;
        busy = true; ready = false; retry.disabled = true;
        validate(recording, 'DELETE', {}, status, apply, isDryRunReady)
          .then(function () { ready = current(); apply.disabled = !ready; })
          .catch(function () {}).finally(function () { busy = false; retry.disabled = false; });
      }
      const retry = shared.createButton('Freigabe erneut prüfen', check);
      ui.details.addEventListener('toggle', function () { if (ui.details.open) check(); });
      buttons.append(retry, apply);
      ui.body.append(status, buttons);
      return ui.details;
    }

    function createPanel(recording) {
      recording = Object.freeze(Object.assign({}, recording, {backendId: String(recording.backendId || state().backendId || shared.selectedBackendId() || 'default')}));
      installStyles();
      const panel = document.createElement('details');
      panel.className = 'recordings2-actions';
      panel.appendChild(shared.node('summary', '', 'Aufnahmeaktionen'));
      panel.appendChild(shared.node('p', 'recordings2-action-copy',
        'Aufnahme umbenennen, verschieben oder in den Papierkorb legen.'));
      const editors = document.createElement('div');
      editors.className = 'recordings2-action-list';
      editors.append(createRenameEditor(recording), createMoveEditor(recording), createDeleteEditor(recording));
      panel.appendChild(editors);
      return panel;
    }

    return Object.freeze({createPanel: createPanel});
  }

  global.VdrSuiteRecordings2Actions = Object.freeze({
    create: create,
    __test: Object.freeze({
      normalizeFolderPath: normalizeFolderPath,
      targetFolderPath: targetFolderPath,
      composeNewFolderTarget: composeNewFolderTarget,
      resolveMoveTarget: resolveMoveTarget,
      localTitle: localTitle,
      identity: identity,
      candidateMatches: candidateMatches,
      isDryRunReady: isDryRunReady,
      actionError: actionError,
      actionPayload: actionPayload
    })
  });
}(window));
