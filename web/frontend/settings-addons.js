(function (global) {
  'use strict';

  const path = '/api/v1/addons/rectools/activation';

  // Use the same bounded request correlation as the proven administrator API
  // mutation. This is diagnostic identity, never an authorization credential.
  function mutationCorrelationHeader() {
    if (!global.crypto || typeof global.crypto.getRandomValues !== 'function')
      return {};
    const bytes = new Uint8Array(12);
    global.crypto.getRandomValues(bytes);
    return {'X-Correlation-ID': 'addon-activation-' +
      Array.from(bytes, function (byte) {
        return byte.toString(16).padStart(2, '0');
      }).join('')};
  }

  function node(tag, text) {
    const result = global.document.createElement(tag);
    if (typeof text === 'string') result.textContent = text;
    return result;
  }

  function request(backendId, mutation, revision, enabled, moduleId) {
    const session = global.VdrSuiteBrowserSession;
    const restore = session && typeof session.restore === 'function'
      ? Promise.resolve(session.restore()) : Promise.resolve();
    return restore.then(function () {
      const csrf = session && typeof session.csrfHeaders === 'function'
        ? session.csrfHeaders() : {};
      const endpoint = moduleId === 'iptv' ? '/api/v1/addons/iptv/activation' : moduleId === 'weather' ? '/api/v1/addons/weather/activation' : moduleId === 'music' ? '/api/v1/addons/music/activation' : moduleId === 'image' ? '/api/v1/addons/image/activation' : path;
      const url = mutation ? endpoint : endpoint + '?backendId=' + encodeURIComponent(backendId);
      const options = {
        credentials: 'same-origin', cache: 'no-store',
        headers: Object.assign({'Accept': 'application/json'}, mutation
          ? Object.assign({'Content-Type': 'application/json'},
              csrf || {}, mutationCorrelationHeader())
          : {})
      };
      if (mutation) {
        options.method = 'POST';
        options.body = JSON.stringify({
          backendId: backendId,
          desiredEnabled: enabled,
          expectedRevision: revision
        });
      }
      return global.fetch(url, options).then(function (response) {
        return response.text().then(function (text) {
          let body;
          try { body = text ? JSON.parse(text) : {}; }
          catch (error) { throw new Error('Ungültige Server-Antwort'); }
          if (!response.ok) {
            const message = body && typeof body.error === 'string'
              ? body.error : 'HTTP ' + response.status;
            const failure = new Error(message + ' (' + response.status + ')');
            failure.httpStatus = response.status;
            throw failure;
          }
          if (!body || body.backendId !== backendId ||
              typeof body.desiredEnabled !== 'boolean' ||
              !Number.isSafeInteger(body.revision) || body.revision < 0) {
            throw new Error('Ungültiger Aktivierungsstatus');
          }
          return body;
        });
      });
    });
  }

  // Tell the existing shell/Home owner when administrator intent changes.
  // This is a local UI notification, never an execution authorization.
  function notifyActivationChanged(backendId) {
    if (typeof global.dispatchEvent === 'function' &&
        typeof global.CustomEvent === 'function') {
      global.dispatchEvent(new global.CustomEvent(
        'vdr-suite:media-tools-activation-changed',
        {detail: {backendId: backendId}}));
    }
  }

  // One existing administrator login; one GET and one guarded POST.
  // The server owns the root file and rejects nonlocal/invalid directories.
  const sourcesPath = '/api/v1/addons/rectools/sources';
  function sourcePath(value) {
    if (typeof value !== 'string' || value.length < 2 ||
        value.length > 512 || !value.startsWith('/') ||
        value.endsWith('/') || /[\\\x00-\x1f\x7f]/.test(value)) return false;
    return value.slice(1).split('/').every(function (part) {
      return part && part !== '.' && part !== '..';
    });
  }
  function sourceName(value) {
    return typeof value === 'string' && value.length > 0 &&
      value.length <= 64 &&
      !/[/\\"\x00-\x1f\x7f]/.test(value);
  }
  function overlap(a, b) {
    return a === b || a.startsWith(b + '/') || b.startsWith(a + '/');
  }
  function rootConflict(rows, index, videoRoot) {
    const path = rows[index].path;
    if (!sourcePath(path)) return '';
    if (sourcePath(videoRoot) && overlap(path, videoRoot)) {
      if (path === videoRoot)
        return 'Das Importverzeichnis ist identisch mit dem VDR-Aufnahmeverzeichnis.';
      if (path.startsWith(videoRoot + '/'))
        return 'Das Importverzeichnis liegt innerhalb des VDR-Aufnahmeverzeichnisses.';
      return 'Das VDR-Aufnahmeverzeichnis liegt innerhalb des Importverzeichnisses.';
    }
    const other = rows.find(function (entry, j) {
      return j !== index && sourcePath(entry.path) && overlap(path, entry.path);
    });
    return other ? 'Das Importverzeichnis überschneidet sich mit der Importquelle „' +
      other.path + '“.' : '';
  }
  function sourceRequest(backendId, revision, sources, firstVideoRoot) {
    const session = global.VdrSuiteBrowserSession;
    const restoring = session && typeof session.restore === 'function'
      ? Promise.resolve(session.restore()) : Promise.resolve();
    const mutation = Array.isArray(sources);
    return restoring.then(function () {
      const headers = {'Accept': 'application/json'};
      const options = {credentials: 'same-origin', cache: 'no-store', headers};
      const url = mutation
        ? sourcesPath : sourcesPath + '?backendId=' + encodeURIComponent(backendId);
      if (mutation) {
        options.method = 'POST';
        headers['Content-Type'] = 'application/json';
        Object.assign(headers, session && typeof session.csrfHeaders === 'function'
          ? session.csrfHeaders() : {});
        const payload = {
          backendId, revision,
          entries: encodeURIComponent(sources.map(function (item) {
            return item.path + '\t' + item.name;
          }).join('\n'))
        };
        // Only an initially missing, not VDR-discovered recording root is
        // supplied by the administrator. Existing destinations are immutable.
        if (firstVideoRoot) payload.videoRoot = encodeURIComponent(firstVideoRoot);
        options.body = JSON.stringify(payload);
      }
      return global.fetch(url, options).then(function (response) {
        return response.text().then(function (text) {
          let data;
          try { data = JSON.parse(text); }
          catch (_) { throw new Error('Ungültige Serverantwort'); }
          if (!response.ok) {
            const code = data && data.error;
            const err = new Error(code === 'sources_changed'
              ? 'Die Einstellungen wurden zwischenzeitlich geändert. Neu laden.'
              : code === 'backend_is_not_local'
                ? 'Dieses Backend liegt auf einem anderen Server.'
                : code === 'import_in_progress'
                  ? 'Gerade läuft ein Import. Bitte danach erneut speichern.'
                  : code === 'video_root_unavailable'
                    ? 'Aufnahmeziel des lokalen VDR noch nicht ermittelt.'
                  : code === 'invalid_video_root'
                    ? 'VDR-Aufnahmeverzeichnis existiert nicht oder ist ungültig.'
                  : code === 'video_root_already_known'
                    ? 'VDR-Aufnahmeziel wurde inzwischen ermittelt. Bitte neu laden.'
                  : code === 'overlapping_roots'
                    ? 'Import- und Aufnahmeverzeichnisse oder mehrere Importquellen überschneiden sich.'
                  : code === 'invalid_sources'
                    ? 'Importordner ungültig oder nicht verfügbar. Lokalen absoluten Pfad und Anzeigenamen prüfen. Bei einem symbolischen Link den tatsächlichen Verzeichnispfad verwenden.'
                    : code === 'sources_unavailable'
                      ? 'Quellenkonfiguration auf dem Server nicht verfügbar. Paketverzeichnisse und lokale Backend-Konfiguration prüfen.'
                    : code === 'source_lock_unavailable'
                      ? 'Konfigurationsverzeichnisse oder Import-Synchronisationsdatei nicht verfügbar.'
                    : code === 'sources_not_writable'
                      ? 'Der Server kann die Quellenkonfiguration nicht schreiben.'
                    : 'Importverzeichnisse können nicht gespeichert oder geladen werden.');
            err.message += ' (HTTP ' + response.status +
              (typeof code === 'string' && /^[a-z0-9_]{1,64}$/.test(code) ? ', ' + code : '') + ')';
            err.status = response.status;
            throw err;
          }
          if (!data || data.backendId !== backendId ||
              typeof data.videoRoot !== 'string' ||
              !/^[0-9a-f]{16}$/.test(data.revision || '') ||
              !Array.isArray(data.sources) ||
              (data.sources.length === 0 && data.initialSetup !== true) ||
              data.sources.length > 17 ||
              !data.sources.every(function (item) {
                return item && sourcePath(item.path) && sourceName(item.name);
              })) throw new Error('Ungültige Importverzeichnis-Antwort');
          return data;
        });
      });
    });
  }

  function mediaPathStatus(access, target) {
    if (!access || !Number.isInteger(access.uid) || access.uid <= 0 ||
        !Number.isInteger(access.gid) ||
        !['available', 'read', 'write', 'traverse'].every(key => typeof access[key] === 'boolean'))
      return 'Zugriff noch nicht vom Agenten gemeldet. Nach dem Scan Status aktualisieren.';
    const identity = 'Agent UID ' + access.uid + ' / GID ' + access.gid;
    if (!access.available)
      return identity + ' · Ordner nicht erreichbar. Einbindung und Pfadzugriff prüfen.';
    const rights = [access.read ? 'Lesen ✓' : 'Lesen fehlt',
      access.traverse ? 'Betreten ✓' : 'Betreten fehlt',
      access.write ? 'Schreiben ✓' : 'Schreiben fehlt'];
    const mount = access.mount === 'ro' ? 'Mount im Agenten schreibgeschützt' :
      access.mount === 'rw' ? 'Mount im Agenten beschreibbar' : 'Mount unbekannt';
    const reason = !access.traverse || !access.read ? 'Ordnerzugriff prüfen.' :
      !access.write ? (target ? 'Aufnahmeziel nicht beschreibbar. ' :
        'Quelle lesbar. Markieren und Löschen hier nicht möglich. ') +
        (access.mount === 'ro' ? 'Einbindung und systemd-Schreibpfade prüfen.' :
          'Verzeichnisrechte und ACL prüfen.') :
        'Zugriff auf diesen Ordner bestätigt. Unterordner können abweichen.';
    return [reason, identity, mount, ...rights].join(' · ');
  }

  function appendSourceEditor(card, backendId, getActivation) {
    const section = node('section');
    section.hidden = true;
    section.className = 'settings-media-import-source-editor';
    section.appendChild(node('h4', 'Media Tools – Importverzeichnisse'));
    section.appendChild(node('p',
      'Hier legst du fest, wo auf dem ausgewählten VDR-Backend deine vorhandenen ' +
      'Filme liegen (z. B. MP4 oder MKV). Der oberste Eintrag ist das Standardverzeichnis. ' +
      'Das VDR-Aufnahmeverzeichnis ist dagegen das Ziel für fertig importierte Aufnahmen.'));
    const setupHelp = node('details');
    setupHelp.className = 'settings-media-import-setup-help';
    setupHelp.appendChild(node('summary', 'So richtest du den Medienimport ein'));
    const steps = node('ol');
    [
      'VDR-Aufnahmeverzeichnis prüfen. Nur wenn es nicht automatisch erkannt wird, einmalig den tatsächlichen Aufnahmeordner des VDR eintragen.',
      '„+ Importordner hinzufügen“ wählen. Beispielsweise Importverzeichnis /data/mp4 und Anzeigename MP4-Filme eintragen. Für /data/mkv bei Bedarf eine zweite Quelle hinzufügen.',
      '„Speichern“ wählen und Media Tools bei Bedarf aktivieren. Bei den Pfaden handelt es sich um lokale Ordner auf dem VDR-Backend, nicht um Ordner auf dem PC. Hostname oder IP-Adresse sind nicht erforderlich.',
      'Im Menü „Media Tools“ auf „Verzeichnis scannen“ klicken, einen Film auswählen, die technische Prüfung ansehen und den gewünschten Import ausdrücklich bestätigen.'
    ].forEach(function (step) { steps.appendChild(node('li', step)); });
    setupHelp.appendChild(steps);
    setupHelp.appendChild(node('p',
      'Wichtig: Import- und Aufnahmeverzeichnis müssen getrennt sein. ' +
      'Die Beispielpfade sind keine Vorgabe für dein System. ' +
      'Der Import erzeugt eine reguläre VDR-Aufnahme; zum Abspielen fertiger Aufnahmen verwendest du das Menü „Aufnahmen“.'));
    setupHelp.appendChild(node('p',
      'Nach dem Speichern prüft die Suite den Zugriff automatisch und richtet die vom Backend erlaubten Schreibrechte ein. ' +
      'Für den Import reicht eine lesbare Quelle. Quelldateien werden nur nach deiner ausdrücklichen Bestätigung gelöscht.'));
    section.appendChild(setupHelp);
    const destination = node('p', '');
    const destinationLabel = node('div', 'VDR-Aufnahmeverzeichnis');
    destinationLabel.className = 'settings-media-import-destination-label';
    destination.className = 'settings-media-import-destination';
    const destinationPath = node('code');
    const firstRootLabel = node('label', 'VDR-Aufnahmeverzeichnis (einmalig)');
    firstRootLabel.className = 'settings-media-import-source-row';
    const firstRootInput = node('input');
    firstRootInput.type = 'text';
    firstRootInput.placeholder = 'Tatsächliches VDR-Aufnahmeverzeichnis';
    firstRootLabel.appendChild(firstRootInput);
    firstRootLabel.hidden = true;
    const rowsContainer = node('div');
    rowsContainer.className = 'settings-media-import-source-list';
    const add = node('button', '+ Importordner hinzufügen');
    const save = node('button', 'Speichern');
    const status = node('p', 'Importverzeichnisse werden geladen …');
    status.setAttribute('role', 'status');
    add.type = 'button';
    save.type = 'button';
    section.appendChild(destinationLabel);
    section.appendChild(destination);
    const targetStatus = node('p');
    targetStatus.className = 'settings-media-path-status';
    section.appendChild(targetStatus);
    section.appendChild(firstRootLabel);
    section.appendChild(rowsContainer);
    section.appendChild(add);
    section.appendChild(status);
    section.appendChild(save);
    save.className = 'settings-media-import-save';
    card.appendChild(section);

    let state = null;
    let rows = [];
    let busy = false;
    let rowFields = [];

    function describePaths() {
      if (!state) return;
      targetStatus.hidden = !state.videoRoot;
      targetStatus.textContent = mediaPathStatus(state.targetAccess, true);
      rowFields.forEach(function (field, index) {
        const saved = state.sources.find(item => item.path === rows[index].path);
        field.access.textContent = saved ? mediaPathStatus(saved.access, false) : '';
      });
    }
    function showDestination(root) {
      destination.hidden = false;
      destinationLabel.hidden = !root;
      if (root) {
        destination.textContent = '';
        destinationPath.textContent = root;
        destination.replaceChildren(destinationPath);
      } else {
        destination.replaceChildren();
        destination.textContent = 'VDR-Aufnahmeverzeichnis konnte nicht automatisch ermittelt werden. ' +
          'Bitte für die Ersteinrichtung das tatsächliche Aufnahmeziel eintragen.';
      }
    }
    function refreshControls() {
      add.disabled = busy || !state || rows.length >= 17;
      const target = state && (state.videoRoot ||
        (state.initialSetup === true ? firstRootInput.value : ''));
      let conflict = false;
      rowFields.forEach(function (field, index) {
        const reason = state ? rootConflict(rows, index, target) : '';
        field.input.setAttribute('aria-invalid', reason ? 'true' : 'false');
        field.input.className = reason ? 'settings-media-import-invalid' : '';
        field.warning.hidden = !reason;
        field.reason.textContent = reason;
        const example = target && sourcePath(target) &&
          target.slice(0, target.lastIndexOf('/')) + '/Filme';
        const showExample = reason && target && overlap(rows[index].path, target) &&
          example && !overlap(example, target) &&
          rows.every(function (entry, j) {
            return j === index || !sourcePath(entry.path) || !overlap(example, entry.path);
          });
        field.hint.textContent = ' Bitte verwende einen separaten Ordner' +
          (showExample ? ', beispielsweise ' : '.');
        field.example.textContent = showExample ? example : '';
        field.period.textContent = showExample ? '.' : '';
        conflict = conflict || Boolean(reason);
      });
      save.disabled = busy || !state || !sourcePath(target) ||
        rows.length === 0 || conflict || rows.some(function (entry) {
          return !sourcePath(entry.path) || !sourceName(entry.name);
        });
    }
    firstRootInput.addEventListener('input', function () {
      status.textContent = 'Noch nicht gespeichert.';
      refreshControls();
    });
    function renderRows() {
      rowsContainer.replaceChildren();
      rowFields = [];
      rows.forEach(function (entry, index) {
        const row = node('div');
        row.className = 'settings-media-import-source-row';
        const labelPath = node('label', 'Importverzeichnis');
        const inputPath = node('input');
        inputPath.type = 'text';
        inputPath.value = entry.path;
        labelPath.appendChild(inputPath);
        const labelName = node('label', 'Anzeigename');
        const inputName = node('input');
        inputName.type = 'text';
        inputName.value = entry.name;
        labelName.appendChild(inputName);
        inputPath.addEventListener('input', function () {
          entry.path = inputPath.value;
          describePaths();
          status.textContent = 'Noch nicht gespeichert.';
          refreshControls();
        });
        inputName.addEventListener('input', function () {
          entry.name = inputName.value;
          status.textContent = 'Noch nicht gespeichert.';
          refreshControls();
        });
        const warning = node('div');
        warning.className = 'settings-media-import-warning';
        warning.setAttribute('role', 'alert');
        warning.hidden = true;
        const heading = node('strong', '⚠ Ungültiges Importverzeichnis');
        const details = node('p');
        const reason = node('span');
        const hint = node('span');
        const example = node('code');
        const period = node('span');
        details.appendChild(reason);
        details.appendChild(hint);
        details.appendChild(example);
        details.appendChild(period);
        warning.appendChild(heading);
        warning.appendChild(details);
        const access = node('p');
        access.className = 'settings-media-path-status';
        labelPath.appendChild(access);
        rowFields.push({input: inputPath, warning, reason, hint, example, period, access});
        labelPath.appendChild(warning);
        row.appendChild(labelPath);
        row.appendChild(labelName);
        if (index === 0) row.appendChild(node('strong', 'Standard'));
        else {
          const makeDefault = node('button', 'Als Standard festlegen');
          makeDefault.type = 'button';
          makeDefault.addEventListener('click', function () {
            rows.splice(index, 1);
            rows.unshift(entry);
            status.textContent = 'Noch nicht gespeichert.';
            renderRows();
          });
          row.appendChild(makeDefault);
        }
        if (rows.length > 1) {
          const remove = node('button', 'Entfernen');
          remove.type = 'button';
          remove.addEventListener('click', function () {
            rows.splice(index, 1);
            status.textContent = 'Noch nicht gespeichert.';
            renderRows();
          });
          row.appendChild(remove);
        }
        rowsContainer.appendChild(row);
      });
      describePaths();
      refreshControls();
    }
    // A hint only refreshes observations for the same inventory revision.
    // Never overwrite drafts with a late read or retain a detached subscription.
    let events = null;
    let readingAccess = false;
    let readAgain = false;
    let updateAfterSave = null;
    function observeChanges() {
      const api = global.VdrSuiteClientApi;
      if (events || !api || !api.createClientLiveUpdateSource ||
          !global.MutationObserver || !section.isConnected) return;
      events = api.createClientLiveUpdateSource();
      if (!events) return;
      const observer = new global.MutationObserver(function () {
        if (!section.isConnected) {
          observer.disconnect();
          events.close();
          events = null;
        }
      });
      observer.observe(global.document.body, {subtree: true, childList: true});
      function updateAccess() {
        if (!events || !state || section.hidden) return;
        if (readingAccess || busy) { readAgain = true; return; }
        readingAccess = true;
        const previous = state;
        sourceRequest(backendId).then(function (value) {
          if (state !== previous || !events || section.hidden) return;
          if (value.revision !== state.revision) {
            status.textContent = 'Importordner wurden geändert. Bitte Status aktualisieren.';
            return;
          }
          state = value;
          describePaths();
        }).catch(function (error) {
          if (error.status === 401 || error.status === 403) {
            section.hidden = true;
            state = null;
          }
        }).finally(function () {
          readingAccess = false;
          if (readAgain) { readAgain = false; updateAccess(); }
        });
      }
      updateAfterSave = updateAccess;
      events.addEventListener('update', function (event) {
        let data;
        try { data = JSON.parse(event.data); } catch (_) { return; }
        if (data && data.backendId === backendId && Array.isArray(data.changedDomains) &&
            data.changedDomains.includes('mediaImportSources')) updateAccess();
      });
      events.addEventListener('resync', updateAccess);
      let opened = false;
      events.onopen = function () { if (opened) updateAccess(); opened = true; };
    }
    function load() {
      busy = true;
      refreshControls();
      return sourceRequest(backendId).then(function (value) {
        state = value;
        rows = value.sources.map(function (item) {
          return {path: item.path, name: item.name};
        });
        showDestination(value.videoRoot);
        firstRootLabel.hidden = !(value.initialSetup === true && !value.videoRoot);
        firstRootInput.value = '';
        section.hidden = false;
        setupHelp.open = value.initialSetup === true;
        observeChanges();
        renderRows();
        status.textContent = value.initialSetup === true
          ? 'Noch keine Importverzeichnisse eingerichtet. ' +
            'Bitte einen Importordner hinzufügen und speichern.'
          : 'Einstellungen geladen.';
      }).catch(function (error) {
        // No successful initial read means no editable destination yet.
        // On refresh, retain the last successful snapshot and draft instead
        // of erasing it or turning a transient failure into a permanent gate.
        const denied = error.status === 401 || error.status === 403;
        if (denied || !state) {
          state = null;
          firstRootLabel.hidden = true;
          destinationLabel.hidden = true;
          destination.hidden = true;
        }
        section.hidden = denied;
        status.textContent = 'Quellen konnten nicht geladen werden: ' +
          error.message + (denied ? '' : state
            ? ' Zuletzt geladene Einstellungen. Über „Status aktualisieren“ erneut prüfen.'
            : ' Bitte „Status aktualisieren“ verwenden, um die Einrichtung erneut zu laden.');
      }).finally(function () {
        busy = false;
        refreshControls();
        if (readAgain && updateAfterSave) { readAgain = false; updateAfterSave(); }
      });
    }

    add.addEventListener('click', function () {
      if (busy || !state || rows.length >= 17) return;
      rows.push({path: '', name: ''});
      renderRows();
      status.textContent = 'Neuen Ordner eintragen und speichern.';
    });
    save.addEventListener('click', function () {
      if (busy || !state || rows.length === 0 || rows.length > 17) return;
      const videoRoot = state.videoRoot ||
        (state.initialSetup === true ? firstRootInput.value : '');
      if (!sourcePath(videoRoot)) {
        status.textContent = 'Bitte das tatsächliche VDR-Aufnahmeverzeichnis angeben.';
        return;
      }
      for (let i = 0; i < rows.length; ++i) {
        if (!sourcePath(rows[i].path) || !sourceName(rows[i].name) ||
            rootConflict(rows, i, videoRoot)) {
          status.textContent = 'Bitte gültige, getrennte Verzeichnisse und Namen eingeben.';
          return;
        }
      }
      busy = true;
      refreshControls();
      status.textContent = 'Importverzeichnisse werden gespeichert …';
      sourceRequest(backendId, state.revision, rows,
        state.videoRoot ? '' : videoRoot).then(function (result) {
        state = result;
        rows = result.sources.map(function (item) {
          return {path: item.path, name: item.name};
        });
        firstRootLabel.hidden = true;
        firstRootInput.value = '';
        showDestination(result.videoRoot);
        renderRows();
        const activation = getActivation();
        const saved = 'Gespeichert. Die Suite prüft den Zugriff automatisch. ';
        if (!activation) {
          status.textContent = saved + 'Bitte den Aktivierungsstatus aktualisieren.';
        } else if (activation.installationState === 'absent') {
          status.textContent = saved + 'Bitte zuerst Media Tools installieren und aktivieren.';
        } else if (!activation.desiredEnabled) {
          status.textContent = saved + 'Bitte oben auf „Aktivieren“ klicken, um Media Tools zu nutzen.';
        } else if (activation.providerVerified !== true || activation.agentReady !== true ||
                   activation.activationBoundToProvider !== true) {
          status.textContent = saved + 'Media Tools sind aktiviert. ' +
            'Bitte zuerst die Betriebsbereitschaft oben prüfen.';
        } else {
          status.textContent = saved +
            'Du kannst jetzt in „Media Tools“ auf „Verzeichnis scannen“ klicken.';
        }
      }).catch(function (error) {
        status.textContent = 'Nicht gespeichert: ' + error.message;
      }).finally(function () {
        busy = false;
        refreshControls();
        if (readAgain && updateAfterSave) { readAgain = false; updateAfterSave(); }
      });
    });
    return {section: section, load: load};
  }

  function render(parent, backendId) {
    const card = node('article');
    // Never flash an administrator-only panel before the protected read.
    card.hidden = true;
    card.className = 'module-placeholder settings-card settings-addons-card';
    card.appendChild(node('h3', 'Media Tools'));
    card.appendChild(node('p',
      'Media Tools übernehmen vorhandene Videodateien in das VDR-Aufnahmeformat. ' +
      'Hier kannst du das separat installierte Add-on aktivieren, seine Betriebsbereitschaft ' +
      'prüfen und die lokalen Importverzeichnisse konfigurieren. Für die Wiedergabe bereits ' +
      'vorhandener VDR-Aufnahmen ist kein Import nötig.'));
    const status = node('p', 'Aktivierung wird geladen …');
    status.setAttribute('role', 'status');
    status.setAttribute('aria-live', 'polite');
    const details = node('p', '');
    const refresh = node('button', 'Status aktualisieren');
    const toggle = node('button', 'Aktivieren');
    const renew = node('button', 'Agent-Freigabe erneuern');
    refresh.type = 'button';
    toggle.type = 'button';
    toggle.disabled = true;
    renew.type = 'button';
    renew.hidden = true;
    renew.disabled = true;
    card.appendChild(status);
    card.appendChild(details);
    card.appendChild(refresh);
    card.appendChild(toggle);
    card.appendChild(renew);
    let current = null;
    let busy = false;
    const sourceEditor = appendSourceEditor(card, backendId, function () { return current; });
    parent.appendChild(card);
    if (typeof backendId !== 'string' ||
        !/^[a-zA-Z0-9_.:-]{1,128}$/.test(backendId) ||
        backendId === '.' || backendId === '..') {
      card.hidden = false;
      status.textContent = 'Zuerst ein gültiges Backend auswählen.';
      refresh.disabled = true;
      return card;
    }

    function controls() {
      refresh.disabled = busy;
      // The admin enable/disable preference must remain usable while the
      // worker is offline. Actual imports validate worker readiness later.
      const absent = current && current.installationState === 'absent';
      toggle.hidden = Boolean(absent);
      toggle.disabled = busy || !current || absent;
      toggle.title = '';
      const canRenew = current && !absent &&
        current.desiredEnabled === true &&
        current.providerVerified === true && current.agentReady === true &&
        current.activationBoundToProvider === false;
      renew.hidden = !canRenew;
      renew.disabled = busy || !canRenew;
    }
    function reload() {
      busy = true; current = null; controls();
      status.textContent = 'Aktivierung wird geprüft …';
      return request(backendId, false).then(function (result) {
        current = result;
        card.hidden = false;
        // Local file absence is a real package observation, unlike a
        // disconnected Agent. Unknown (remote/partial) is not "not installed".
        const absent = result.installationState === 'absent';
        if (!absent) sourceEditor.load();
        else sourceEditor.section.hidden = true;
        // A current, independently verified provider proves more than a
        // saved intent, but still says nothing about dpkg package ownership.
        const trusted = result.providerVerified === true;
        const ready = result.agentReady === true;
        const bound = result.activationBoundToProvider === true;
        const readinessMessages = {
          runtime_unavailable: 'Agent-Laufzeitstatus nicht verfügbar',
          agent_missing: 'Kein Backend-Agent registriert',
          agent_revoked: 'Backend-Agent wurde widerrufen',
          agent_incompatible: 'Backend-Agent ist inkompatibel',
          agent_lease_expired: 'Backend-Agent hat keine aktuelle Verbindung',
          backend_missing: 'Backend nicht gefunden',
          backend_not_writable: 'Backend nicht beschreibbar',
          import_capability_missing: 'Agent meldet keine Import-Fähigkeit; Importverzeichnisse und Agent-Protokoll prüfen'
        };
        const readinessMessage = Object.prototype.hasOwnProperty.call(
          readinessMessages, result.agentReadinessReason)
          ? readinessMessages[result.agentReadinessReason]
          : 'Backend-Agent nicht betriebsbereit';
        status.textContent = absent ? 'Media Tools nicht installiert'
          : result.desiredEnabled
          ? (trusted && ready && bound
            ? 'Media Tools aktiviert und betriebsbereit'
            : (trusted && ready && !bound
              ? 'Media Tools aktiviert; Agent-Freigabe ist veraltet'
              : (!trusted
                ? 'Media Tools aktiviert; Worker-Installation nicht bestätigt'
                : 'Media Tools aktiviert; ' + readinessMessage)))
          : 'Media Tools deaktiviert';
        details.textContent = 'Backend: ' + backendId +
          ' · Freigabe-Revision: ' + result.revision +
          (result.installationState === 'present'
            ? ' · Add-on-Dateien vorhanden'
            : result.installationState === 'unknown'
              ? ' · Paketstatus nicht bestätigt' : '');
        toggle.textContent = result.desiredEnabled ? 'Deaktivieren' : 'Aktivieren';
      }).catch(function (error) {
        details.textContent = '';
        sourceEditor.section.hidden = true;
        if (error.httpStatus === 401 || error.httpStatus === 403) {
          // No role.admin grant: no visible administration controls.
          card.hidden = true;
          status.textContent = '';
          return;
        }
        card.hidden = false;
        status.textContent = 'Aktivierung nicht verfügbar: ' + error.message;
      }).finally(function () {
        busy = false; controls();
      });
    }

    refresh.addEventListener('click', reload);
    // An Agent reconnect changes its generation. Rebind an already-enabled
    // intent through the existing audited, CSRF-protected CAS endpoint.
    // Never disable Media Tools or mutate a provider binding from the browser.
    renew.addEventListener('click', function () {
      if (busy || !current || current.desiredEnabled !== true ||
          current.providerVerified !== true || current.agentReady !== true ||
          current.activationBoundToProvider !== false) return;
      if (!global.confirm('Media-Tools-Freigabe für den aktuellen Agenten auf ' +
          backendId + ' erneuern?')) return;
      const expectedRevision = current.revision;
      busy = true; controls();
      status.textContent = 'Aktuelle Agent-Freigabe wird geprüft und erneuert …';
      request(backendId, true, expectedRevision, true).then(function () {
        return reload().then(function () {
          notifyActivationChanged(backendId);
        });
      }).catch(function (error) {
        return reload().then(function () {
          if (!card.hidden)
            status.textContent = 'Freigabe konnte nicht erneuert werden: ' +
              error.message;
        });
      }).finally(function () { busy = false; controls(); });
    });
    toggle.addEventListener('click', function () {
      if (!current || busy || current.installationState === 'absent') return;
      const wanted = !current.desiredEnabled;
      const question = wanted
        ? 'Media Tools für Backend ' + backendId + ' aktivieren?'
        : 'Media Tools für Backend ' + backendId + ' deaktivieren?';
      if (!global.confirm(question)) return;
      const expectedRevision = current.revision;
      busy = true; controls();
      status.textContent = 'Administratorfreigabe wird gespeichert …';
      request(backendId, true, expectedRevision, wanted).then(function () {
        return reload().then(function () {
          notifyActivationChanged(backendId);
        });
      }).catch(function (error) {
        // Refresh the authoritative revision, then preserve the failure
        // message. Previously reload() replaced it immediately and left
        // operators with a misleading "deaktiviert" message.
        return reload().then(function () {
          if (!card.hidden) {
            status.textContent = 'Änderung abgelehnt: ' + error.message;
          }
        });
      }).finally(function () { busy = false; controls(); });
    });
    reload();
    return card;
  }

  function imageSourceRequest(backendId, sources) {
    const session = global.VdrSuiteBrowserSession;
    const mutation = Array.isArray(sources);
    const endpoint = '/api/v1/addons/image/sources';
    return Promise.resolve(session && typeof session.restore === 'function' ? session.restore() : null)
      .then(function () {
        const options = {credentials:'same-origin',cache:'no-store',method:mutation?'POST':'GET',
          headers:{Accept:'application/json'}};
        if (mutation) {
          options.headers = Object.assign(options.headers,{'Content-Type':'application/json'},
            session && typeof session.csrfHeaders === 'function' ? session.csrfHeaders() : {},
            mutationCorrelationHeader());
          options.body = JSON.stringify({backendId:backendId,entries:encodeURIComponent(
            sources.map(x => [x.id,x.title,x.root].join('\t')).join('\n'))});
        }
        return global.fetch(mutation ? endpoint : endpoint+'?backendId='+encodeURIComponent(backendId),options);
      }).then(async function (result) {
        if (!result.ok) { const error = new Error('HTTP '+result.status); error.httpStatus=result.status; throw error; }
        const body = JSON.parse(await result.text());
        if (body.backendId !== backendId || !Array.isArray(body.sources)) throw new Error('Invalid source response');
        return body.sources;
      });
  }

  function renderImageGallery(parent, backendId) {
    const en = global.document.documentElement.lang === 'en';
    const word = (de,english) => en ? english : de;
    const card = node('article');
    card.className = 'module-placeholder settings-card settings-addons-card';
    card.hidden = true;
    const status = node('p',word('Wird geladen …','Loading …'));
    status.setAttribute('role','status');
    const toggle = node('button',word('Aktivieren','Enable'));
    const rows = node('div');
    rows.className = 'settings-media-import-source-list';
    const add = node('button',word('Bildquelle hinzufügen','Add picture source'));
    const save = node('button',word('Bildquellen speichern','Save picture sources'));
    [toggle,add,save].forEach(x => x.type = 'button');
    card.appendChild(node('h3','Image Gallery'));
    card.appendChild(status);
    card.appendChild(toggle);
    card.appendChild(node('h4',word('Bildquellen','Picture sources')));
    card.appendChild(rows);
    card.appendChild(add);
    card.appendChild(save);
    card.appendChild(node('h4',word('Diashow auf diesem Gerät','Slideshow on this device')));
    const intervalLabel=node('label',word('Intervall (Sekunden)','Interval (seconds)'));
    const interval=node('input');interval.type='number';interval.min='1';interval.max='60';
    intervalLabel.appendChild(interval);card.appendChild(intervalLabel);
    const repeatLabel=node('label',word('Wiederholen','Repeat'));
    const repeat=node('input');repeat.type='checkbox';repeatLabel.appendChild(repeat);card.appendChild(repeatLabel);
    let preferences={};
    try { preferences=JSON.parse(global.localStorage.getItem('vdr-suite.image-gallery.slideshow')||'{}')||{}; } catch (_) {}
    interval.value=String(Math.max(1,Math.min(60,Number(preferences.intervalMs)/1000||5)));
    repeat.checked=preferences.repeat===true;
    const savePlayback=()=>{try {global.localStorage.setItem('vdr-suite.image-gallery.slideshow',JSON.stringify({
      intervalMs:Math.max(1,Math.min(60,Number(interval.value)||5))*1000,repeat:repeat.checked
    }));} catch (_) {}};
    interval.addEventListener('change',savePlayback);repeat.addEventListener('change',savePlayback);
    parent.appendChild(card);
    let current = null, busy = true, nextId = 0;
    const model = [];
    function controls() { [toggle,add,save].forEach(x => x.disabled = busy || !current || current.installationState === 'absent'); }
    function row(source) {
      const item = node('div'); item.className='settings-media-import-source-row';
      const title = node('input'); title.value=source.title; title.placeholder=word('Name','Name');
      title.setAttribute('aria-label',word('Name der Bildquelle','Picture source name'));
      const root = node('input'); root.value=source.root; root.placeholder='/srv/picture';
      root.setAttribute('aria-label',word('Bildverzeichnis','Picture directory'));
      const remove = node('button',word('Entfernen','Remove')); remove.type='button';
      const data = {id:source.id,title,root,item};
      remove.addEventListener('click',() => { if (!busy) {model.splice(model.indexOf(data),1);item.remove();} });
      item.appendChild(title);item.appendChild(root);item.appendChild(remove);
      model.push(data);rows.appendChild(item);
    }
    function notify() {
      if (typeof global.dispatchEvent === 'function' && typeof global.CustomEvent === 'function')
        global.dispatchEvent(new global.CustomEvent('vdr-suite:image-gallery-activation-changed',{detail:{backendId}}));
    }
    function describe() {
      toggle.textContent=current.desiredEnabled ? word('Deaktivieren','Disable') : word('Aktivieren','Enable');
      status.textContent=current.installationState === 'absent' ? word('Addon nicht installiert','Addon not installed') : current.desiredEnabled ? word('Aktiviert · lokale Bilder','Enabled · local pictures') : word('Deaktiviert','Disabled');
    }
    add.addEventListener('click',() => {
      if (busy) return;
      let id;
      do {id='picture-'+Date.now().toString(36)+'-'+(++nextId).toString(36);} while(model.some(x=>x.id===id));
      row({id,title:'',root:''});
    });
    save.addEventListener('click',() => {
      if (busy || !current) return;
      const entries=model.map(x=>({id:x.id,title:x.title.value.trim(),root:x.root.value.trim()}));
      busy=true;controls();
      imageSourceRequest(backendId,entries).then(() => {
        status.textContent=word('Bildquellen gespeichert','Picture sources saved');notify();
      }).catch(error=>{status.textContent=word('Speichern fehlgeschlagen: ','Save failed: ')+error.message;})
        .finally(()=>{busy=false;controls();});
    });
    toggle.addEventListener('click',() => {
      if (busy || !current) return;
      busy=true;controls();
      request(backendId,true,current.revision,!current.desiredEnabled,'image').then(result=>{
        current=result;describe();notify();
      }).catch(error=>{status.textContent=word('Änderung fehlgeschlagen: ','Change failed: ')+error.message;})
        .finally(()=>{busy=false;controls();});
    });
    controls();
    Promise.all([request(backendId,false,undefined,undefined,'image'),imageSourceRequest(backendId)])
      .then(([activation,sources])=>{
        current=activation;sources.forEach(row);card.hidden=false;describe();
      }).catch(error=>{
        if ([401,403,404].includes(error.httpStatus)) return;
        card.hidden=false;status.textContent=word('Bildquellen nicht verfügbar: ','Picture sources unavailable: ')+error.message;
      }).finally(()=>{busy=false;controls();});
    return card;
  }

  function renderMusic(parent,backendId) {
    const en=String(global.document.documentElement.lang||'').startsWith('en');
    const word=(de,english)=>en?english:de;
    const card=node('article');
    card.className='module-placeholder settings-card settings-addons-card';card.hidden=true;
    const status=node('p',word('Wird geladen …','Loading …'));status.setAttribute('role','status');
    const toggle=node('button',word('Aktivieren','Enable'));toggle.type='button';
    card.appendChild(node('h3',word('Musik','Music')));card.appendChild(status);card.appendChild(toggle);parent.appendChild(card);
    let current=null,busy=true;
    function describe() {
      toggle.disabled=busy||!current||current.installationState==='absent';
      if(!current)return;
      toggle.textContent=current.desiredEnabled?word('Deaktivieren','Disable'):word('Aktivieren','Enable');
      status.textContent=current.installationState==='absent'?word('Addon nicht installiert','Add-on not installed'):
        current.desiredEnabled?word('Aktivierung gewünscht · nativer MP3-Provider','Activation requested · native MP3 provider'):word('Deaktiviert','Disabled');
    }
    function notify() {
      if(typeof global.dispatchEvent==='function'&&typeof global.CustomEvent==='function')
        global.dispatchEvent(new global.CustomEvent('vdr-suite:music-activation-changed',{detail:{backendId}}));
    }
    function read() {
      return request(backendId,false,undefined,undefined,'music').then(result=>{current=result;card.hidden=false;describe();});
    }
    toggle.addEventListener('click',()=>{
      if(busy||!current)return;
      busy=true;describe();
      request(backendId,true,current.revision,!current.desiredEnabled,'music').then(result=>{
        current=result;describe();notify();
      }).catch(error=>read().catch(()=>{}).then(()=>{
        status.textContent=word('Änderung nicht bestätigt: ','Change not confirmed: ')+error.message;
      })).finally(()=>{busy=false;toggle.disabled=!current||current.installationState==='absent';});
    });
    describe();
    read().catch(error=>{
      if([401,403,404].includes(error.httpStatus))return;
      card.hidden=false;status.textContent=word('Aktivierungsstatus nicht verfügbar: ','Activation state unavailable: ')+error.message;
    }).finally(()=>{busy=false;toggle.disabled=!current||current.installationState==='absent';});
    return card;
  }

  function renderWeather(parent,backendId) {
    const en=String(global.document.documentElement.lang||'').startsWith('en');
    const card=node('article');card.className='module-placeholder settings-card settings-addons-card';card.hidden=true;
    parent.appendChild(card);
    request(backendId,false,undefined,undefined,'weather').then(async activation=>{
      if(activation.installationState==='absent') {
        card.appendChild(node('h3',en?'Weather':'Wetter'));
        card.appendChild(node('p',en?'Add-on not installed':'Addon nicht installiert'));card.hidden=false;return;
      }
      if(!global.VdrSuiteWeather)await global.VdrSuiteDeferredFrontendRuntimes.loadWeather();
      if(!global.VdrSuiteWeather)return;
      const api=global.VdrSuitePublicV1Client.createClient({baseUrl:global.location.origin+(global.VdrSuitePublicUrl?global.VdrSuitePublicUrl.basePath:''),credentials:'same-origin'});
      global.VdrSuiteWeather.renderSettings(card,{api,backendId,locale:global.document.documentElement.lang,activation,
        readActivation:()=>request(backendId,false,undefined,undefined,'weather'),
        setActivation:(revision,enabled)=>request(backendId,true,revision,enabled,'weather')});
      card.hidden=false;
    }).catch(error=>{
      if([401,403,404].includes(error.httpStatus))return;
      card.appendChild(node('p',en?'Weather settings unavailable':'Wettereinstellungen nicht verfügbar'));card.hidden=false;
    });
    return card;
  }
  function renderIptv(parent,backendId,focusSetup=false){
    const card=node('article');card.className='module-placeholder settings-card settings-addons-card';card.hidden=true;parent.appendChild(card);
    let disposed=false,owner=null;
    request(backendId,false,undefined,undefined,'iptv').then(async activation=>{
      if(disposed||!card.isConnected)return;
      if(activation.installationState==='absent'){
        card.appendChild(node('h3','IPTV'));card.appendChild(node('p','Add-on nicht installiert'));card.hidden=false;return;
      }
      if(!global.VdrSuiteIptv)await global.VdrSuiteDeferredFrontendRuntimes.loadIptv();
      if(disposed||!card.isConnected||!global.VdrSuiteIptv)return;
      const api=global.VdrSuitePublicV1Client.createClient({baseUrl:global.location.origin+(global.VdrSuitePublicUrl?global.VdrSuitePublicUrl.basePath:''),credentials:'same-origin'});
      card.classList.add('iptv-settings');
      owner=global.VdrSuiteIptv.renderSettings(card,{api,backendId,activation,
        mutationHeaders:()=>{const session=global.VdrSuiteBrowserSession;return session&&session.csrfHeaders?session.csrfHeaders():{};},
        setActivation:(revision,enabled)=>request(backendId,true,revision,enabled,'iptv'),
        createOperationSource:global.VdrSuiteIptv.operationEvents,
        onActivationChanged:()=>global.dispatchEvent(new global.CustomEvent('vdr-suite:iptv-activation-changed',{detail:{backendId}}))});
      card.hidden=false;
      if(focusSetup && !card.closest('[hidden]')){
        card.tabIndex=-1;
        card.focus({preventScroll:true});
        card.scrollIntoView({block:'start'});
      }
    }).catch(error=>{
      if(disposed||!card.isConnected||[401,403,404].includes(error.httpStatus))return;
      card.appendChild(node('p','IPTV-Einstellungen nicht verfügbar'));card.hidden=false;
    });
    return {dispose(){disposed=true;if(owner)owner.dispose();}};
  }
  // Read-only observation for the shared Home/nav owner. The server keeps
  // this admin-scoped; callers without the grant must handle its denial.
  function readActivationState(backendId) {
    return request(backendId, false);
  }
  global.VdrSuiteAddonSettings = Object.freeze({
    render: render,
    renderImageGallery: renderImageGallery,
    renderMusic: renderMusic,
    renderWeather: renderWeather,
    renderIptv: renderIptv,
    readActivationState: readActivationState
  });
})(window);
