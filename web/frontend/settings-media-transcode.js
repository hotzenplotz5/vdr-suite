(function (global) {
  'use strict';

  const CARD_ID = 'media-transcode-backend-settings-card';
  const STYLE_ID = 'media-transcode-backend-settings-style';
  let loadingBackendId = '';
  let calibrationCard = null;
  let disposeCalibration = null;

  function english() {
    return String(document.documentElement.lang || '').toLowerCase().startsWith('en');
  }

  function text(de, en) {
    return english() ? en : de;
  }

  function backendId() {
    const platform = global.VdrSuitePlatform;
    if (platform && typeof platform.getSelectedBackendId === 'function') {
      return String(platform.getSelectedBackendId() || 'default');
    }
    return 'default';
  }

  function selectedSettingsModule() {
    const platform = global.VdrSuitePlatform;
    return Boolean(
      platform &&
      typeof platform.getSelectedModule === 'function' &&
      String(platform.getSelectedModule() || '') === 'settings'
    );
  }

  function csrfHeaders() {
    const session = global.VdrSuiteBrowserSession;
    if (!session || typeof session.csrfHeaders !== 'function') return {};
    const headers = session.csrfHeaders();
    return headers && typeof headers === 'object' ? headers : {};
  }

  function apiPath(id) {
    return '/api/backends/' + encodeURIComponent(id) +
      '/settings/media-transcode';
  }

  function parseResponse(response) {
    return response.text().then(function (body) {
      let payload = null;
      if (body) {
        try {
          payload = JSON.parse(body);
        } catch (error) {
          throw new Error(text(
            'Ungültige Antwort des Backends.',
            'Invalid response from the backend.'
          ));
        }
      }
      if (!response.ok) {
        const message = payload && payload.error && payload.error.message
          ? String(payload.error.message)
          : text(
              'Transkodierungs-Einstellung konnte nicht geladen oder gespeichert werden.',
              'The transcoding setting could not be loaded or saved.'
            );
        const failure = new Error(message);
        failure.statusCode = response.status;
        throw failure;
      }
      return payload || {};
    });
  }

  function requestSettings(id) {
    return fetch(apiPath(id), {
      method: 'GET',
      credentials: 'same-origin',
      cache: 'no-store',
      headers: {Accept: 'application/json'}
    }).then(parseResponse);
  }

  function updateSettings(id, payload) {
    return fetch(apiPath(id), {
      method: 'POST',
      credentials: 'same-origin',
      cache: 'no-store',
      headers: Object.assign({
        Accept: 'application/json',
        'Content-Type': 'application/json'
      }, csrfHeaders()),
      body: JSON.stringify(payload)
    }).then(parseResponse);
  }

  function element(tag, attributes, content) {
    const node = document.createElement(tag);
    Object.keys(attributes || {}).forEach(function (name) {
      if (name === 'className') node.className = attributes[name];
      else if (name === 'htmlFor') node.htmlFor = attributes[name];
      else node.setAttribute(name, attributes[name]);
    });
    if (content !== undefined) node.textContent = content;
    return node;
  }

  function installStyle() {
    if (document.getElementById(STYLE_ID)) return;
    const style = document.createElement('style');
    style.id = STYLE_ID;
    style.textContent = [
      '.media-transcode-settings-grid{display:grid;gap:1rem}',
      '.media-transcode-settings-grid label{display:grid;gap:.4rem;font-weight:600}',
      '.media-transcode-settings-grid select{max-width:48rem;padding:.7rem .8rem;border:1px solid var(--line,#334155);border-radius:.55rem;background:var(--panel,#0f172a);color:inherit}',
      '.media-transcode-settings-actions{display:flex;gap:.75rem;align-items:center;flex-wrap:wrap}',
      '.media-transcode-settings-status{min-height:1.4em}',
      '.media-transcode-settings-diagnostics{display:grid;grid-template-columns:repeat(auto-fit,minmax(14rem,1fr));gap:.6rem 1.25rem;margin:0}',
      '.media-transcode-settings-diagnostics div{display:grid;gap:.15rem}',
      '.media-transcode-settings-diagnostics dt{font-weight:600}',
      '.media-transcode-settings-diagnostics dd{margin:0;opacity:.86}',
      '.media-transcode-settings-help{margin:.25rem 0 0;padding-left:1.25rem}',
      '.media-transcode-settings-muted{opacity:.78}',
      '.media-transcode-settings-error{color:#ef4444}',
      '.media-transcode-settings-success{color:#22c55e}'
    ].join('');
    document.head.appendChild(style);
  }

  function booleanText(value) {
    return value
      ? text('ja', 'yes')
      : text('nein', 'no');
  }

  function sourceText(source) {
    if (source === 'managed') return text('Web-/Backend-Einstellung', 'managed setting');
    if (source === 'environment') return text('Deployment-Umgebung', 'deployment environment');
    return text('integrierter Standard', 'built-in default');
  }

  function modeText(mode) {
    if (mode === 'software') return text('Software (x264)', 'Software (x264)');
    if (mode === 'vaapi') return 'VAAPI';
    return text('Automatisch', 'Automatic');
  }

  function setStatus(card, message, kind) {
    const status = card.querySelector('[data-media-transcode-status]');
    if (!status) return;
    status.textContent = message || '';
    status.className = 'media-transcode-settings-status' +
      (kind ? ' media-transcode-settings-' + kind : '');
  }

  function setDiagnostic(card, name, value) {
    const target = card.querySelector('[data-media-transcode-' + name + ']');
    if (target) target.textContent = value;
  }

  function autoCalibrationGuidance(snapshot) {
    const calibration = snapshot.calibration || {};
    const vaapi = snapshot.vaapi || {};
    const mode = String(snapshot.effectiveMode || 'auto');
    if (mode === 'software') return text(
      'x264 ist erzwungen; das beweist noch keine ausreichende Echtzeit-Leistung für Auto.',
      'x264 is forced; this does not establish real-time suitability for Auto.'
    );
    if (mode !== 'auto') return '';
    if (!calibration.profilePresent) return text(
      'Auto: Kalibrierprofil fehlt. vdr-suite-media-calibrate auf dem VDR-Host außerhalb laufender Wiedergaben ausführen. Unter MLD muss das Werkzeug im Paket verfügbar sein.',
      'Auto: calibration profile is missing. Run vdr-suite-media-calibrate on the VDR host outside active playback. On MLD, the tool must be packaged.'
    );
    if (!calibration.profileValid) return text(
      'Auto: Kalibrierprofil ungültig. Nur die Versionen 3 und 4 sind unterstützt. Das Profil mit vdr-suite-media-calibrate neu erzeugen.',
      'Auto: invalid calibration profile. Only versions 3 and 4 are supported. Recreate it with vdr-suite-media-calibrate.'
    );
    if (!calibration.softwareSuitable && !vaapi.suitable) return text(
      'Auto: Kein ausreichend schneller Encoder ausgewiesen. Entweder fehlen Messwerte für den Video-Workload oder die gemessene Leistung unterschreitet die Echtzeit-Schwelle. Mit repräsentativen Aufnahmen kalibrieren.',
      'Auto: no suitable encoder recorded. Measurements for the video workload may be missing, or measured performance may be below the real-time threshold. Calibrate with representative recordings.'
    );
    return text(
      'Auto: Mindestens ein Encoder ist grundsätzlich kalibriert. Für Live-TV muss auch der konkrete Video-Workload gemessen sein.',
      'Auto: at least one encoder is calibrated. Live TV still needs measurements for the specific video workload.'
    );
  }

  function liveCalibrationRows(snapshot) {
    const samples = Array.isArray(snapshot.liveVaapiSamples) ? snapshot.liveVaapiSamples : [];
    const threshold = Number(snapshot.minimumRealtimeThreshold);
    const available = Boolean(snapshot.vaapi && snapshot.vaapi.available);
    return samples.filter(function (sample) {
      return sample && typeof sample.key === 'string' &&
        Number.isFinite(sample.speed) && sample.speed > 0;
    }).map(function (sample) {
      const status = !available ? text('Hardware nicht verfügbar', 'Hardware unavailable') :
        !Number.isFinite(threshold) ? text('Schwelle unbekannt', 'Threshold unknown') :
        sample.speed >= threshold ? text('Echtzeitfähig', 'Real-time capable') :
          text('Unter Echtzeit-Schwelle', 'Below real-time threshold');
      return {key: sample.key, value: sample.speed.toFixed(3) + '× · ' + status};
    });
  }

  function calibratorStatusText(status) {
    if (status === 'ready') return text('Kompatibles Werkzeug installiert', 'Compatible tool installed');
    if (status === 'missing') return text('Kalibrierungswerkzeug fehlt oder ist nicht ausführbar', 'Calibration tool missing or not executable');
    if (status === 'incompatible') return text('Kalibrierungswerkzeug veraltet oder inkompatibel', 'Calibration tool outdated or incompatible');
    return text('Werkzeugstatus unbekannt', 'Tool status unknown');
  }

  function renderLiveCalibration(card, snapshot) {
    const target = card.querySelector('[data-media-transcode-live-samples]');
    if (!target) return;
    target.textContent = '';
    const rows = liveCalibrationRows(snapshot);
    if (!rows.length) {
      target.appendChild(element('p', {}, text(
        'Keine einzelnen Live-VAAPI-Messwerte verfügbar.',
        'No individual Live VAAPI measurements available.'
      )));
      return;
    }
    const list = element('dl', {className: 'media-transcode-settings-diagnostics'});
    rows.forEach(function (row) {
      const item = element('div', {});
      item.appendChild(element('dt', {}, row.key));
      item.appendChild(element('dd', {}, row.value));
      list.appendChild(item);
    });
    target.appendChild(list);
  }

  function applySnapshot(card, snapshot) {
    const selector = card.querySelector('[data-media-transcode-mode]');
    selector.value = snapshot.managed
      ? String(snapshot.managedMode || 'auto')
      : 'deployment';

    setDiagnostic(card, 'effective', modeText(String(snapshot.effectiveMode || 'auto')));
    setDiagnostic(card, 'source', sourceText(String(snapshot.source || 'default')));

    const threshold = Number(snapshot.minimumRealtimeThreshold);
    setDiagnostic(
      card,
      'threshold',
      Number.isFinite(threshold) ? threshold.toFixed(2) + '×' : '—'
    );

    const calibration = snapshot.calibration || {};
    setDiagnostic(
      card,
      'calibration',
      calibration.profileValid
        ? text('gültiges Profil vorhanden', 'valid profile available')
        : (calibration.profilePresent
            ? text('Profil ungültig', 'profile invalid')
            : text('kein gültiges Profil', 'no valid profile'))
    );
    setDiagnostic(
      card,
      'software',
      text('kalibriert: ', 'calibrated: ') + booleanText(Boolean(calibration.softwareCalibrated)) +
        ' · ' + text('geeignet: ', 'suitable: ') + booleanText(Boolean(calibration.softwareSuitable))
    );

    const vaapi = snapshot.vaapi || {};
    setDiagnostic(
      card,
      'vaapi',
      text('verfügbar: ', 'available: ') + booleanText(Boolean(vaapi.available)) +
        ' · ' + text('kalibriert: ', 'calibrated: ') + booleanText(Boolean(vaapi.calibrated)) +
        ' · ' + text('geeignet: ', 'suitable: ') + booleanText(Boolean(vaapi.suitable))
    );
    setDiagnostic(card, 'vaapi-reason', String(vaapi.reason || '—'));
    const guidance = card.querySelector('[data-media-transcode-guidance]');
    if (guidance) guidance.textContent = autoCalibrationGuidance(snapshot);
    setDiagnostic(card, 'calibrator-status', calibratorStatusText(snapshot.calibratorStatus));
    renderLiveCalibration(card, snapshot);
  }

  function diagnosticRow(list, label, attribute) {
    const item = element('div', {});
    const value = element('dd', {}, '—');
    value.setAttribute('data-media-transcode-' + attribute, 'true');
    item.appendChild(element('dt', {}, label));
    item.appendChild(value);
    list.appendChild(item);
  }

  function createCard(id) {
    const card = element('article', {
      id: CARD_ID,
      className: 'module-placeholder settings-card media-transcode-settings-grid'
    });

    card.appendChild(element('h3', {}, text(
      'Medien-Transkodierung',
      'Media transcoding'
    )));
    card.appendChild(element('p', {className: 'media-transcode-settings-muted'}, text(
      'Die Auswahl wird beim Start einer neuen Wiedergabe-Session aufgelöst. Bereits laufende Sessions behalten ihren Encoder und werden nicht umgeschaltet. Für diese Einstellung ist kein Daemon-Neustart nötig.',
      'The selection is resolved when a new playback session starts. Running sessions keep their encoder and are never switched in place. This setting does not require a daemon restart.'
    )));

    const modeLabel = element('label', {htmlFor: 'media-transcode-mode'}, text(
      'Video-Encoder',
      'Video encoder'
    ));
    const selector = element('select', {
      id: 'media-transcode-mode',
      'data-media-transcode-mode': 'true'
    });
    [
      ['deployment', text('Deployment-Vorgabe (Umgebung / Auto)', 'Deployment default (environment / auto)')],
      ['auto', text('Automatisch – nur gemessen echtzeitfähig', 'Automatic – measured real-time capable only')],
      ['software', text('Software erzwingen (x264)', 'Force software (x264)')],
      ['vaapi', text('VAAPI erzwingen', 'Force VAAPI')]
    ].forEach(function (entry) {
      selector.appendChild(element('option', {value: entry[0]}, entry[1]));
    });
    modeLabel.appendChild(selector);
    card.appendChild(modeLabel);

    const diagnostics = element('dl', {className: 'media-transcode-settings-diagnostics'});
    diagnosticRow(diagnostics, text('Wirksamer Modus', 'Effective mode'), 'effective');
    diagnosticRow(diagnostics, text('Quelle', 'Source'), 'source');
    diagnosticRow(diagnostics, text('Echtzeit-Schwelle', 'Real-time threshold'), 'threshold');
    diagnosticRow(diagnostics, text('Kalibrierprofil', 'Calibration profile'), 'calibration');
    diagnosticRow(diagnostics, text('Software', 'Software'), 'software');
    diagnosticRow(diagnostics, 'VAAPI', 'vaapi');
    diagnosticRow(diagnostics, text('VAAPI-Status', 'VAAPI status'), 'vaapi-reason');
    diagnosticRow(diagnostics, text('Kalibrierungswerkzeug', 'Calibration tool'), 'calibrator-status');
    card.appendChild(diagnostics);
    card.appendChild(element('p', {
      className: 'media-transcode-settings-muted',
      'data-media-transcode-guidance': 'true',
      role: 'status'
    }, ''));

    card.appendChild(element('h4', {}, text(
      'Live-TV-Kalibrierung', 'Live TV calibration'
    )));
    card.appendChild(element('p', {className: 'media-transcode-settings-muted'}, text(
      'Einzelmessungen des aktiven Profils. Sie sind keine Anzahl paralleler Streams.',
      'Individual measurements from the active profile. They do not represent concurrent stream capacity.'
    )));
    card.appendChild(element('div', {'data-media-transcode-live-samples': 'true'}, '—'));

    const help = element('div', {className: 'media-transcode-settings-muted'});
    const notes = element('ul', {className: 'media-transcode-settings-help'});
    [
      text(
        'Automatisch startet einen Video-Transcode nur, wenn ein kalibrierter Encoder die konfigurierte Echtzeit-Schwelle erreicht.',
        'Automatic starts a video transcode only when a calibrated encoder reaches the configured real-time threshold.'
      ),
      text(
        'Software erzwingt den vorhandenen x264-Pfad und verwendet weiterhin die getrennte Preset-/Kalibrier-Policy.',
        'Software forces the existing x264 path and still uses the separate preset/calibration policy.'
      ),
      text(
        'VAAPI erzwingen überstimmt nur die Leistungsschwelle. Fehlt das Gerät oder unterstützt VAAPI die notwendige Transformation nicht, schlägt die neue Session geschlossen fehl; es gibt keinen stillen Software-Fallback.',
        'Force VAAPI overrides only the performance threshold. If the device is unavailable or the required transformation is unsupported, the new session fails closed; there is no silent software fallback.'
      )
    ].forEach(function (note) {
      notes.appendChild(element('li', {}, note));
    });
    help.appendChild(notes);
    card.appendChild(help);

    const actions = element('div', {className: 'media-transcode-settings-actions'});
    const save = element('button', {
      type: 'button',
      className: 'primary-button',
      'data-media-transcode-save': 'true'
    }, text('Speichern', 'Save'));
    actions.appendChild(save);
    actions.appendChild(element('span', {
      'data-media-transcode-status': 'true',
      role: 'status',
      'aria-live': 'polite'
    }, ''));
    card.appendChild(actions);

    save.addEventListener('click', function () {
      save.disabled = true;
      setStatus(card, text(
        'Einstellung wird gespeichert …',
        'Saving setting …'
      ));

      const selected = selector.value;
      const payload = {
        backendId: id,
        operationId: 'media-transcode-settings-' + Date.now()
      };
      if (selected === 'deployment') {
        payload.clearManagedOverride = true;
      } else {
        payload.videoEncoderMode = selected;
      }

      updateSettings(id, payload).then(function (snapshot) {
        applySnapshot(card, snapshot);
        setStatus(card, text(
          'Gespeichert. Die Auswahl gilt für neue Wiedergabe-Sessions.',
          'Saved. The selection applies to new playback sessions.'
        ), 'success');
      }).catch(function (error) {
        setStatus(card, error.message, 'error');
      }).finally(function () {
        save.disabled = false;
      });
    });

    return card;
  }

  function calibrationRunning(state) {
    return ['accepted', 'queued', 'dispatching', 'executed_unverified'].includes(state);
  }

  function calibrationStateText(snapshot) {
    if (!snapshot.operationId) return text('Noch kein Kalibrierungsauftrag.', 'No calibration request yet.');
    switch (snapshot.state) {
      case 'accepted':
      case 'queued':
        return text('Kalibrierung angenommen.', 'Calibration accepted.');
      case 'dispatching':
        return text('Kalibrierung läuft auf dem Server …', 'Calibration running on the server …') +
          (snapshot.totalFixtures ? ' ' + snapshot.completedFixtures + '/' + snapshot.totalFixtures +
            text(' Referenzformate bearbeitet.', ' reference formats processed.') : '');
      case 'executed_unverified':
        return text('Ergebnisse werden geprüft …', 'Checking results …');
      case 'succeeded':
        if (!snapshot.candidateAvailable) return text('Kandidatenprofil nicht verfügbar.', 'Candidate profile unavailable.');
        if (snapshot.profileActive) return text('Kandidatenprofil ist aktiv.', 'Candidate profile is active.');
        if (snapshot.liveStatus === 'partial') return text('Teilweise erfolgreich – Vorschau verfügbar.', 'Partially successful – preview available.');
        if (snapshot.liveStatus === 'unavailable') return text('Vorschau verfügbar; Live-VAAPI nicht verfügbar.', 'Preview available; Live VAAPI unavailable.');
        return text('Vorschau fertig. Aktives Profil unverändert.', 'Preview ready. Active profile unchanged.');
      case 'outcome_unknown':
        return text('Auftragsstatus unklar. Nicht automatisch erneut starten.', 'Operation status unknown. Do not retry automatically.');
      default:
        return text('Kalibrierung nicht abgeschlossen: ', 'Calibration did not complete: ') +
          String(snapshot.errorCode || snapshot.state);
    }
  }

  function bindCalibration(card, id) {
    const section = element('section', {className: 'media-transcode-settings-grid'});
    section.appendChild(element('h4', {}, text('Kalibrierungswizard', 'Calibration wizard')));
    section.appendChild(element('p', {className: 'media-transcode-settings-muted'}, text(
      'Misst fehlende Referenzformate auf dem FFmpeg-Ausführungshost. Laufende Wiedergaben bleiben unberührt; für möglichst genaue Messungen am besten keine weitere Transkodierung starten. Die Vorschau verändert das aktive Profil nicht.',
      'Measures missing reference formats on the FFmpeg execution host. Running playback is unchanged; for accurate measurements avoid other transcoding. The preview does not change the active profile.'
    )));
    const actions = element('div', {className: 'media-transcode-settings-actions'});
    const start = element('button', {type: 'button', className: 'primary-button'}, text('Kalibrierung starten', 'Start calibration'));
    const refresh = element('button', {type: 'button'}, text('Status aktualisieren', 'Refresh status'));
    const status = element('p', {role: 'status', 'aria-live': 'polite'}, '');
    const results = element('div', {'data-media-transcode-candidate': 'true'});
    actions.appendChild(start);
    actions.appendChild(refresh);
    section.appendChild(actions);
    section.appendChild(status);
    section.appendChild(results);
    card.appendChild(section);
    const url = apiPath(id) + '/calibration';
    let events = null;
    let operationId = '';
    let disposed = false;
    let reading = false;
    let readAgain = false;
    let submitting = false;
    let requestKey = '';
    let applyKey = '';
    let state = '';
    function closeEvents() {
      if (events) events.close();
      events = null;
    }
    function subscribe(nextId) {
      if (operationId === nextId && events) return;
      closeEvents();
      operationId = nextId;
      const api = global.VdrSuiteClientApi;
      if (!api || typeof api.createClientOperationUpdateSource !== 'function') return;
      events = api.createClientOperationUpdateSource(nextId);
      if (!events) return;
      const hint = event => {
        let data;
        try { data = JSON.parse(String(event.data || '')); } catch (_) { return; }
        if (data && data.operationId === operationId) read();
      };
      events.onmessage = hint;
      events.addEventListener('operation', hint);
      events.addEventListener('hello', read);
      events.addEventListener('resync', read);
      events.onerror = () => {
        if (!disposed) status.textContent = text(
          'Live-Status unterbrochen; Serverauftrag läuft unabhängig weiter.',
          'Live status disconnected; the server operation continues independently.'
        );
      };
    }
    function display(snapshot) {
      if (disposed) return;
      state = String(snapshot.state || '');
      status.textContent = calibrationStateText(snapshot);
      start.disabled = submitting || calibrationRunning(state);
      results.textContent = '';
      if (snapshot.candidateAvailable) {
        results.appendChild(element('h5', {}, snapshot.profileActive ?
          text('Kandidatenprofil (aktiv)', 'Candidate profile (active)') :
          text('Kandidatenprofil (nicht aktiv)', 'Candidate profile (not active)')));
        const list = element('dl', {className: 'media-transcode-settings-diagnostics'});
        liveCalibrationRows(snapshot).forEach(row => {
          const item = element('div', {});
          item.appendChild(element('dt', {}, row.key));
          item.appendChild(element('dd', {}, row.value));
          list.appendChild(item);
        });
        results.appendChild(list);
        if (snapshot.sourceChanged && !snapshot.profileActive) results.appendChild(element('p', {}, text(
          'Das aktive Profil wurde seit der Vorschau geändert.',
          'The active profile changed since the preview.'
        )));
        if (!snapshot.profileActive && state === 'succeeded') {
          const adopt = element('button', {type: 'button', className: 'primary-button',
            'data-media-transcode-apply': 'true'}, text('Profil übernehmen', 'Apply profile'));
          adopt.addEventListener('click', () => submit(String(snapshot.operationId), adopt));
          results.appendChild(adopt);
        }
      }
      if (calibrationRunning(state) && snapshot.operationId) {
        subscribe(String(snapshot.operationId));
      } else {
        closeEvents();
        operationId = '';
      }
    }
    function read() {
      if (disposed) return;
      if (reading || submitting) { readAgain = true; return; }
      reading = true;
      return fetch(url, {method: 'GET', credentials: 'same-origin',
        cache: 'no-store', headers: {Accept: 'application/json'}})
        .then(parseResponse).then(snapshot => {
          if (submitting) readAgain = true;
          else display(snapshot);
        }).catch(error => {
          if (!disposed) status.textContent = error.message;
        }).finally(() => {
          reading = false;
          if (readAgain && !disposed) { readAgain = false; read(); }
        });
    }
    refresh.addEventListener('click', read);
    function submit(previewId, button) {
      if (disposed || submitting || calibrationRunning(state)) return;
      let key = previewId ? applyKey : requestKey;
      if (!key) {
        // Match the existing operation admission convention; never generate
        // another key merely because a response was lost.
        if (global.crypto && typeof global.crypto.randomUUID === 'function')
          key = global.crypto.randomUUID();
        else if (global.crypto && typeof global.crypto.getRandomValues === 'function')
          key = Array.from(global.crypto.getRandomValues(new Uint8Array(16)),
            value => value.toString(16).padStart(2, '0')).join('');
        else {
          status.textContent = text('Vorgangs-ID konnte nicht erzeugt werden.', 'Could not create operation identity.');
          return;
        }
      }
      if (previewId) applyKey = key;
      else requestKey = key;
      submitting = true;
      start.disabled = true;
      if (button) button.disabled = true;
      status.textContent = previewId ? text('Profil wird übernommen …', 'Applying profile …') :
        text('Kalibrierung wird beauftragt …', 'Requesting calibration …');
      fetch(url, {method: 'POST', credentials: 'same-origin', cache: 'no-store',
        headers: Object.assign({Accept: 'application/json', 'Content-Type': 'application/json',
          'Idempotency-Key': key}, csrfHeaders()),
        body: JSON.stringify(previewId ? {backendId: id, previewOperationId: previewId} :
          {backendId: id})}).then(parseResponse).then(snapshot => {
          if (previewId) {
            applyKey = '';
            requestSettings(id).then(active => { if (!disposed) applySnapshot(card, active); })
              .catch(error => { if (!disposed) status.textContent = error.message; });
          } else {
            requestKey = '';
            applyKey = '';
          }
          display(snapshot);
          readAgain = true;
        }).catch(error => {
          // A definitive HTTP rejection may be corrected by the operator.
          // An uncertain response retains the original idempotency key.
          if (error.statusCode >= 400 && error.statusCode < 500) {
            if (previewId) applyKey = '';
            else requestKey = '';
          }
          if (!disposed) status.textContent = error.message;
        }).finally(() => {
          submitting = false;
          if (!disposed) {
            start.disabled = calibrationRunning(state);
            if (button) button.disabled = false;
            if (readAgain) { readAgain = false; read(); }
          }
        });
    }
    start.addEventListener('click', () => submit('', start));
    read();
    return () => { disposed = true; closeEvents(); section.remove(); };
  }

  function settingsMount() {
    return document.querySelector('[data-settings-category="playback"]') ||
      document.querySelector('.settings-panel') ||
      document.querySelector('[data-settings-panel]');
  }

  function mount() {
    if (calibrationCard && (!calibrationCard.isConnected || !selectedSettingsModule() ||
        calibrationCard.dataset.backendId !== backendId())) {
      if (disposeCalibration) disposeCalibration();
      calibrationCard = null;
      disposeCalibration = null;
    }
    if (!selectedSettingsModule()) return;
    const id = backendId();
    const target = settingsMount();
    if (!target || !id) return;

    const existing = document.getElementById(CARD_ID);
    if (existing && existing.dataset.backendId === id) {
      if (calibrationCard !== existing) {
        calibrationCard = existing;
        disposeCalibration = bindCalibration(existing, id);
      }
      return;
    }
    if (existing) existing.remove();
    if (loadingBackendId === id) return;

    installStyle();
    const card = createCard(id);
    card.dataset.backendId = id;
    target.appendChild(card);
    loadingBackendId = id;
    calibrationCard = card;
    disposeCalibration = bindCalibration(card, id);

    requestSettings(id).then(function (snapshot) {
      applySnapshot(card, snapshot);
      setStatus(card, '');
    }).catch(function (error) {
      setStatus(card, error.message, 'error');
    }).finally(function () {
      loadingBackendId = '';
    });
  }

  function start() {
    mount();
    const observer = new MutationObserver(mount);
    observer.observe(document.documentElement, {
      childList: true,
      subtree: true,
      attributes: true,
      attributeFilter: ['class', 'data-module']
    });
  }

  global.VdrSuiteMediaTranscodeSettings = Object.freeze({
    start: start,
    mount: mount
  });

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', start, {once: true});
  } else {
    start();
  }
})(window);
