(function(global) {
  'use strict';
  const names = Object.freeze({
    'channels.view': 'Sender ansehen',
    'recordings.view': 'Aufnahmen ansehen',
    'recordings.edit': 'Aufnahmen bearbeiten (inkl. Schnitt)',
    'epg.view': 'EPG ansehen',
    'timers.view': 'Aufnahmetimer ansehen',
    'timers.create': 'Einzelaufnahmen programmieren',
    'timers.modify': 'Aufnahmetimer bearbeiten',
    'timers.delete': 'Aufnahmetimer löschen',
    'searchtimers.view': 'Suchtimer ansehen',
    'searchtimers.create': 'Suchtimer anlegen',
    'searchtimers.modify': 'Suchtimer bearbeiten',
    'searchtimers.execute': 'Suchtimer aktivieren',
    'searchtimers.delete': 'Suchtimer löschen',
    'media.live.play': 'Live-TV wiedergeben',
    'media.recording.play': 'Aufnahmen wiedergeben'
  });
  function text(tag, value, className) {
    const node = document.createElement(tag);
    node.textContent = String(value === undefined || value === null ? '' : value);
    if (className) node.className = className;
    return node;
  }
  function button(value, click, className) {
    const node = text('button', value, className);
    node.type = 'button';
    node.addEventListener('click', click);
    return node;
  }
  function option(select, value, label) {
    const node = text('option', label);
    node.value = value;
    select.appendChild(node);
  }
  function errorText(error) {
    if (error && error.status === 403)
      return 'Keine Berechtigung für Geräteverwaltung. Administrator: devices.grants.view / modify.';
    if (error && error.status === 401)
      return 'Bitte als Administrator im Browser anmelden.';
    if (error && error.status === 412)
      return 'Berechtigungsstand hat sich geändert. Daten neu geladen – bitte erneut prüfen.';
    return 'Geräteverwaltung aktuell nicht verfügbar (Backend oder Verbindung prüfen).';
  }
  function isDeviceId(id) {
    return typeof id === 'string' && /^[A-Za-z0-9_-]{1,128}$/.test(id);
  }
  function isBackendId(id) {
    return typeof id === 'string' && /^[A-Za-z0-9_.-]{1,128}$/.test(id);
  }
  let refreshOwner = null;
  function deactivate() {
    if (refreshOwner) refreshOwner.dispose();
  }
  function setVisible(visible) {
    if (refreshOwner) refreshOwner.setVisible(Boolean(visible));
  }
  function render(parent) {
    deactivate();
    const api = global.VdrSuiteDeviceAdminClientApi;
    if (!api || !parent || typeof api.listDevices !== 'function') {
      return Promise.resolve(null);
    }
    const card = document.createElement('article');
    card.className = 'module-placeholder settings-card settings-account-admin settings-device-admin';
    // Pending pairing requests are *not* registered devices. Render them
    // independently so a Device-grants failure cannot hide admin approval.
    const pendingSection = document.createElement('section');
    pendingSection.className = 'settings-device-pairing-pending';
    pendingSection.appendChild(text('h3', 'Wartende Geräte'));
    pendingSection.appendChild(text('p',
      'Hier erscheinen offene Kopplungsanfragen. Prüfe Gerätetyp und Ablaufzeit am Fernseher. ' +
      'Der TV-Kopplungscode wird aus Sicherheitsgründen nicht an die Administrator-Liste übertragen. ' +
      'Offene Kopplungsanfragen und selbst genehmigte, noch nicht aktivierte Kopplungen werden in der sichtbaren Gerätekategorie alle 10 Sekunden geprüft.',
      'settings-account-admin-meta'));
    const pendingRefresh = button('Anfragen aktualisieren', function() {
      loadPending(false);
    });
    pendingSection.appendChild(pendingRefresh);
    const pendingStatus = text('p', 'Offene Kopplungen werden geladen …',
      'settings-account-admin-status');
    pendingStatus.setAttribute('role', 'status');
    pendingStatus.setAttribute('aria-live', 'polite');
    pendingSection.appendChild(pendingStatus);
    const pendingList = document.createElement('div');
    pendingList.className = 'settings-account-admin-list';
    pendingSection.appendChild(pendingList);
    card.appendChild(pendingSection);
    const pending = {busy: false, loading: false, cursor: '', items: []};
    const activating = new Map();

    function pendingError(error) {
      if (error && error.status === 403)
        return 'Keine Berechtigung: device.pairing.view / decide (global).';
      if (error && error.status === 401)
        return 'Bitte als Administrator anmelden.';
      if (error && (error.status === 409 || error.status === 410 ||
                    error.status === 412 || error.status === 428))
        return 'Kopplung abgelaufen, bereits entschieden oder geändert. Bitte Anfragen aktualisieren.';
      return 'Kopplungsanfragen derzeit nicht verfügbar (Server/API prüfen).';
    }
    function validPendingItem(item) {
      return item && typeof item.pairingRequestId === 'string' &&
        /^dpr_[0-9a-f]{32}$/.test(item.pairingRequestId) &&
        item.status === 'pending' &&
        typeof item.expiresAt === 'string' && item.expiresAt.length > 0 &&
        item.client && typeof item.client.displayName === 'string' &&
        item.client.displayName.length > 0 &&
        typeof item.client.clientKind === 'string' &&
        item.client.clientKind.length > 0;
    }
    function decidePending(request, decision) {
      if (pending.busy || pending.loading || !validPendingItem(request)) return;
      pending.busy = true;
      pendingStatus.textContent = 'Anfrage wird vor Freigabe erneut geprüft …';
      // Read a fresh administrator item and its server-issued strong ETag.
      // Never approve based on stale list metadata or a bootstrap token.
      api.loadPendingPairing(request.pairingRequestId).then(function(reply) {
        if (!reply || !reply.etag || !/^"[^"]{1,256}"$/.test(reply.etag) ||
            !reply.data || !validPendingItem(reply.data) ||
            reply.data.pairingRequestId !== request.pairingRequestId ||
            reply.data.client.displayName !== request.client.displayName ||
            reply.data.client.clientKind !== request.client.clientKind ||
            reply.data.expiresAt !== request.expiresAt)
          throw new Error('Pairing request changed');
        if (!global.confirm || !global.confirm(
          (decision === 'approve' ? 'Kopplung genehmigen' : 'Kopplung ablehnen') +
          '?\nGerät: ' + reply.data.client.displayName +
          '\nTyp: ' + reply.data.client.clientKind +
          '\nGültig bis: ' + reply.data.expiresAt +
          '\nNur bestätigen, wenn du die Kopplung selbst am TV gestartet hast.'))
          return null;
        return api.decidePairing(request.pairingRequestId, reply.etag, decision);
      }).then(function(result) {
        if (result && decision === 'approve' && result.data &&
            result.data.pairingRequestId === request.pairingRequestId &&
            result.data.status === 'approved') {
          activating.set(request.pairingRequestId, Date.parse(request.expiresAt));
        }
        if (result) pendingStatus.textContent =
          decision === 'approve'
            ? 'Genehmigt. Jetzt auf dem TV „Status prüfen“ und „Gerät aktivieren“ wählen.'
            : 'Kopplungsanfrage abgelehnt.';
        return loadPending(false, Boolean(result));
      }).catch(function(error) {
        pendingStatus.textContent = pendingError(error);
      }).finally(function() {
        pending.busy = false;
        pendingRefresh.disabled = pending.loading;
        renderPending();
      });
    }
    function renderPending() {
      pendingList.replaceChildren();
      pending.items.forEach(function(request) {
        const row = document.createElement('div');
        row.className = 'settings-account-admin-item';
        row.appendChild(text('strong', request.client.displayName));
        row.appendChild(text('p',
          'Typ: ' + request.client.clientKind +
          ' · Gültig bis: ' + request.expiresAt,
          'settings-account-admin-meta'));
        const approve = button('Genehmigen', function() {
          decidePending(request, 'approve');
        });
        const reject = button('Ablehnen', function() {
          decidePending(request, 'reject');
        });
        approve.disabled = pending.busy || pending.loading;
        reject.disabled = pending.busy || pending.loading;
        row.appendChild(approve);
        row.appendChild(reject);
        pendingList.appendChild(row);
      });
      if (pending.cursor) {
        const more = button('Weitere Anfragen laden', function() {
          loadPending(true);
        });
        more.disabled = pending.busy || pending.loading;
        pendingList.appendChild(more);
      }
    }
    function loadPending(append, preserveStatus, silent) {
      if (pending.loading || (pending.busy && !preserveStatus)) return Promise.resolve();
      // A manual multi-page review must not be replaced by a background first-page fetch.
      if (silent && (pending.cursor || pending.items.length > 25)) return Promise.resolve();
      pending.loading = true;
      pendingRefresh.disabled = true;
      if (!preserveStatus && !silent) pendingStatus.textContent = 'Wartende Geräte werden gelesen …';
      let redraw = !silent;
      return api.listPendingPairings(append ? pending.cursor : '').then(function(result) {
        if (!result || !Array.isArray(result.items) ||
            !result.page || typeof result.page.hasMore !== 'boolean' ||
            (result.page.hasMore &&
             (typeof result.page.nextCursor !== 'string' ||
              !/^dp1_[A-Za-z0-9_-]{1,1024}$/.test(result.page.nextCursor))) ||
            !result.items.every(validPendingItem))
          throw new Error('Invalid pending pairing collection');
        const updated = append ? pending.items.concat(result.items) : result.items;
        const changed = JSON.stringify(pending.items) !== JSON.stringify(updated);
        pending.items = updated;
        pending.cursor = result.page.hasMore ? result.page.nextCursor : '';
        if (!preserveStatus && (!silent || changed)) pendingStatus.textContent = pending.items.length
          ? pending.items.length + ' offene Kopplungsanfrage(n).'
          : 'Keine wartenden Geräte.';
        redraw = changed || !silent;
      }).catch(function(error) {
        pendingStatus.textContent = pendingError(error);
        // Do not display stale actionable requests on a failed refresh.
        pending.items = [];
        pending.cursor = '';
        redraw = true;
      }).finally(function() {
        pending.loading = false;
        pendingRefresh.disabled = pending.busy;
        // Restore action availability only after pending.loading has cleared.
        if (redraw) renderPending();
      });
    }
    loadPending(false);
    card.appendChild(text('h3', 'Gekoppelte Geräte (TV & Apps)'));
    card.appendChild(text('p',
      'Unabhängig von Benutzerkonten. Nur vom Server registrierte Geräte werden angezeigt.',
      'settings-account-admin-meta'));
    const status = text('p', 'Geräte werden geladen …', 'settings-account-admin-status');
    status.setAttribute('role', 'status');
    status.setAttribute('aria-live', 'polite');
    card.appendChild(status);
    card.appendChild(button('Geräte aktualisieren', function() { loadDevices(false); }));
    const layout = document.createElement('div');
    layout.className = 'settings-account-admin-layout';
    const list = document.createElement('div');
    list.className = 'settings-account-admin-list';
    const detail = document.createElement('div');
    detail.className = 'settings-account-admin-detail';
    layout.appendChild(list); layout.appendChild(detail);
    card.appendChild(layout);
    parent.appendChild(card);

    const state = {items: [], cursor: '', selected: '', selectedDevice: null,
      backends: [], grants: null, revision: '', loading: false, listing: false,
      showRevoked: false, serial: 0, draft: new Map(), grantBackend: '', playback: null};
    function setError(error) { status.textContent = errorText(error); }
    function markSelected() {
      Array.from(list.querySelectorAll('button[data-device-id]')).forEach(function(node) {
        node.setAttribute('aria-current',
          node.dataset.deviceId === state.selected ? 'true' : 'false');
      });
    }
    function loadGrants(id, keepBackend) {
      const ticket = ++state.serial;
      state.grants = null; state.revision = '';
      state.draft.clear();
      if (!keepBackend) state.grantBackend = '';
      detail.replaceChildren(text('p', 'Geräteberechtigungen werden geladen …'));
      return api.loadDevice(id).then(function(reply) {
        if (ticket !== state.serial || state.selected !== id) return;
        if (!reply || !reply.etag || !reply.data ||
            reply.data.deviceId !== id ||
            !Array.isArray(reply.data.items) ||
            !Array.isArray(reply.data.supportedPermissions))
          throw new Error('Invalid Device Grant server response');
        state.grants = reply.data; state.revision = reply.etag;
        renderDetail();
      }).catch(function(error) {
        if (ticket !== state.serial || state.selected !== id) return;
        detail.replaceChildren(text('p', errorText(error)));
        if (state.selectedDevice && state.selectedDevice.active && !state.selectedDevice.revoked)
          detail.appendChild(playbackAccountPanel(state.selectedDevice));
      });
    }
    function grantKey(permission, backendId) {
      return JSON.stringify([permission, backendId]);
    }
    function saveGrants() {
      if (state.loading || !state.revision || !state.grants ||
          !state.selectedDevice || !state.selectedDevice.active ||
          state.selectedDevice.revoked || !isDeviceId(state.selected)) return;
      const target = state.selected;
      const changes = Array.from(state.draft.values());
      if (!changes.length) return;
      let revision = state.revision, completed = 0;
      state.loading = true;
      status.textContent = 'Berechtigungen werden gespeichert …';
      renderDetail();
      // The existing API accepts one tuple per request. Carry the confirmed
      // revision forward; never dispatch the remaining changes after a failure.
      // The Save click is the administrator's explicit confirmation.
      changes.reduce(function(chain, change) {
        return chain.then(function() {
          return api.setGrant(target, revision, change.permission,
            change.backendId, change.active);
        }).then(function(reply) {
          if (!reply || !/^"[^"]{1,256}"$/.test(reply.etag || '') ||
              !reply.data || reply.data.deviceId !== target ||
              !Array.isArray(reply.data.items))
            throw new Error('Invalid Device Grant mutation response');
          revision = reply.etag;
          completed++;
        });
      }, Promise.resolve()).then(function() {
        status.textContent = completed + ' Berechtigung(en) gespeichert.';
      }).catch(function(error) {
        status.textContent = completed + ' von ' + changes.length +
          ' Änderungen bestätigt. ' + errorText(error) +
          ' Bitte den aktuellen Stand prüfen.';
      }).finally(function() {
        state.loading = false;
        if (state.selected === target) return loadGrants(target, true);
        if (state.grants) renderDetail();
      });
    }
    function retireDevice() {
      const device = state.selectedDevice;
      if (!device || !device.active || device.revoked || !isDeviceId(device.deviceId) ||
          state.loading || state.listing) return;
      const id = device.deviceId;
      state.loading = true;
      status.textContent = 'Prüfe Gerätestatus vor dem Entfernen …';
      // Lifecycle ETag belongs to the Device, not its grant set. Always read
      // a fresh one before the explicit, irreversible revoke confirmation.
      api.loadLifecycle(id).then(function(reply) {
        if (!reply || !/^"[^"]{1,256}"$/.test(reply.etag || '') ||
            !reply.data || reply.data.deviceId !== id ||
            reply.data.active !== true || reply.data.revoked !== false)
          throw new Error('Device lifecycle changed');
        if (state.selected !== id || !global.confirm ||
            !global.confirm('Gerät wirklich entfernen (widerrufen)?' +
              '\nName: ' + (device.displayName || 'Unbenanntes Gerät') +
              '\nDevice-ID: ' + id +
              '\nAlle Anmeldungen dieses Geräts werden ungültig. ' +
              'Das lässt sich nicht rückgängig machen.'))
          return null;
        return api.revokeDevice(id, reply.etag);
      }).then(function(reply) {
        if (!reply) {
          status.textContent = 'Gerät nicht entfernt.';
          return;
        }
        if (!reply.data || reply.data.deviceId !== id ||
            reply.data.active !== false || reply.data.revoked !== true)
          throw new Error('Unexpected Device revoke response');
        state.items = state.items.map(function(item) {
          return item.deviceId === id
            ? Object.assign({}, item, {active: false, revoked: true}) : item;
        });
        if (state.selected === id) {
          ++state.serial;
          state.playback = null;
          state.selected = '';
          state.selectedDevice = null;
          state.grants = null;
          state.revision = '';
          state.draft.clear();
          detail.replaceChildren(text('p', 'Gerät widerrufen. Andere Geräte bleiben unverändert.'));
        }
        renderList();
        status.textContent = 'Gerät widerrufen und aus der aktiven Liste ausgeblendet.';
      }).catch(function(error) {
        status.textContent = error && error.status === 412
          ? 'Gerätestatus wurde geändert. Keine Wiederholung ohne neue Prüfung.'
          : error && error.status === 403
            ? 'Entfernen nicht erlaubt: Admin-Berechtigung devices.revoke@* erforderlich.'
            : errorText(error);
      }).finally(function() {
        state.loading = false;
        // Read-only synchronization, never an automatic mutation retry.
        loadDevices(false, true);
      });
    }
    // The playback binding has its own revision, independent of grant ETags.
    // Keep its controls on ordinary grant rerenders; discard late responses on
    // device selection/disposal. Failed account discovery must not hide grants.
    function playbackAccountPanel(item) {
      if (state.playback && state.playback.id === item.deviceId)
        return state.playback.node;
      const panel = {id: item.deviceId, node: document.createElement('section'),
        binding: null, accounts: [], accountsError: false, busy: false, message: ''};
      state.playback = panel;
      const current = () => !disposed && state.playback === panel &&
        state.selected === panel.id && state.selectedDevice &&
        state.selectedDevice.active && !state.selectedDevice.revoked;
      function checkedBinding(reply) {
        if (!reply || reply.deviceId !== panel.id ||
            !Number.isSafeInteger(reply.revision) || reply.revision < 0 ||
            !(reply.accountId === null ||
              (typeof reply.accountId === 'string' &&
               /^[A-Za-z0-9._-]{1,128}$/.test(reply.accountId))))
          throw new Error('Invalid playback account response');
        return reply;
      }
      function draw() {
        if (!current()) return;
        const node = panel.node;
        node.replaceChildren(text('h4', 'Gemeinsame Wiedergabehistorie (optional)'),
          text('p', 'Optional: Historie mit einem Benutzer teilen. Ohne Zuordnung funktioniert die eigene Gerätehistorie weiterhin.',
            'settings-account-admin-meta'));
        const message = text('p', panel.message, 'settings-account-admin-status');
        message.setAttribute('role', 'status');
        node.appendChild(message);
        if (panel.binding) {
          const selected = panel.binding.accountId || '';
          let target = selected;
          const choices = document.createElement('div');
          choices.setAttribute('role', 'radiogroup');
          choices.setAttribute('aria-label', 'Wiedergabekonto');
          choices.className = 'settings-device-grant-grid';
          const radios = [];
          function choice(id, label) {
            const line = document.createElement('label');
            line.className = 'settings-account-admin-grant-option';
            const radio = document.createElement('input');
            radio.type = 'radio';
            radio.name = 'playback-account-' + panel.id;
            radio.value = id;
            radio.checked = id === selected;
            radio.disabled = panel.busy;
            radio.addEventListener('change', function() {
              if (!radio.checked || !current() || panel.busy) return;
              target = id;
              radios.forEach(r => { r.checked = r.value === target; });
              save.disabled = target === selected;
            });
            radios.push(radio);
            line.appendChild(radio);
            line.appendChild(text('span', label));
            choices.appendChild(line);
          }
          const activeAccounts = panel.accounts.filter(a => a.active);
          node.appendChild(text('p', 'Benutzer auswählen – ' + activeAccounts.length +
            ' aktive Konten verfügbar.', 'settings-account-admin-meta'));
          choice('', 'Eigene Gerätehistorie – keine Synchronisierung mit Benutzern');
          for (const account of panel.accounts) {
            if (account.active || account.accountId === selected)
              choice(account.accountId, (account.displayName || account.accountId) +
                (account.active ? '' : ' (inaktiv)'));
          }
          if (selected && !panel.accounts.some(a => a.accountId === selected))
            choice(selected, selected + ' (Name nicht verfügbar)');
          node.appendChild(choices);
          const save = button('Zuordnung speichern', async function() {
            if (!current() || panel.busy || target === selected) return;
            const baseline = panel.binding.revision;
            panel.busy = true;
            panel.message = 'Zuordnung wird gespeichert …';
            draw();
            let failure = '';
            try {
              const reply = checkedBinding(await api.setPlaybackAccount(panel.id, target, baseline));
              if (reply.accountId !== (target || null) || reply.revision !== baseline + 1)
                throw new Error('Unexpected playback account mutation response');
            } catch (error) {
              failure = error && error.status === 409
                ? 'Zuordnung wurde zwischenzeitlich geändert. Aktueller Stand wird gelesen.'
                : 'Änderung nicht bestätigt. Aktueller Stand wird gelesen.';
            }
            if (!current()) return;
            panel.binding = null;
            try {
              const confirmed = checkedBinding(await api.loadPlaybackAccount(panel.id));
              if (!current()) return;
              panel.binding = confirmed;
              panel.message = failure || (confirmed.accountId === (target || null)
                ? 'Zuordnung gespeichert.' : 'Zuordnung wurde zwischenzeitlich geändert.');
            } catch (error) {
              panel.message = 'Zuordnung konnte nicht zurückgelesen werden. ' + errorText(error);
            } finally {
              panel.busy = false;
              draw();
            }
          }, 'settings-device-grant-save');
          save.disabled = panel.busy || target === selected;
          node.appendChild(save);
        }
        if (panel.accountsError)
          node.appendChild(text('p', 'Benutzerliste konnte nicht geladen werden. Bitte aktualisieren. Bestehende Zuordnung kann aufgehoben werden.',
            'settings-account-admin-status'));
        else if (!panel.busy && !panel.accounts.some(a => a.active))
          node.appendChild(text('p', 'Der Server meldet keine aktiven Benutzerkonten.', 'settings-account-admin-status'));
        const reload = button('Wiedergabekonto aktualisieren', refresh, 'settings-device-secondary');
        reload.disabled = panel.busy;
        node.appendChild(reload);
      }
      async function refresh() {
        if (!current() || panel.busy) return;
        panel.busy = true;
        panel.binding = null;
        panel.accounts = [];
        panel.accountsError = false;
        panel.message = 'Wiedergabekonto wird geladen …';
        draw();
        await Promise.all([
          Promise.resolve().then(() => api.loadPlaybackAccount(panel.id)).then(function(reply) {
            if (!current()) return;
            panel.binding = checkedBinding(reply);
            panel.message = '';
          }).catch(function(error) {
            if (current()) panel.message = errorText(error);
          }),
          Promise.resolve().then(() => api.listPlaybackAccounts()).then(function(accounts) {
            if (current()) panel.accounts = accounts;
          }).catch(function() {
            if (current()) panel.accountsError = true;
          })
        ]);
        panel.busy = false;
        draw();
      }
      panel.refresh = refresh;
      refresh();
      return panel.node;
    }
    function renderDetail() {
      const item = state.selectedDevice, grant = state.grants;
      if (!item || !grant) return;
      detail.replaceChildren();
      const title = text('h4', item.displayName || 'Unbenanntes Gerät');
      detail.appendChild(title);
      detail.appendChild(text('p',
        item.revoked ? 'Widerrufen – keine Rechteänderung möglich' :
        !item.active ? 'Inaktiv – keine Rechteänderung möglich' :
        'Geräteidentität aktiv (Verbindungsstatus unbekannt)', 'settings-account-admin-meta'));
      const technical = document.createElement('details');
      technical.className = 'settings-account-admin-technical';
      technical.appendChild(text('summary', 'Gerätekennung (technisch)'));
      technical.appendChild(text('p', 'Device-ID: ' + item.deviceId));
      technical.appendChild(text('p', 'Service-Actor: ' + item.actorId));
      detail.appendChild(technical);
      if (item.active && !item.revoked) {
        const retire = button('Gerät entfernen', retireDevice, 'settings-device-secondary');
        retire.setAttribute('aria-label', 'Gerät entfernen: ' + item.deviceId);
        detail.appendChild(retire);
        detail.appendChild(text('p',
          'Widerruft alle Zugänge dieses Geräts. Nicht mehr genutzte Geräte ' +
          'werden ausgeblendet; die Server-Historie bleibt erhalten.',
          'settings-account-admin-meta'));
      }
      if (item.active && !item.revoked) detail.appendChild(playbackAccountPanel(item));
      detail.appendChild(text('h4', 'Berechtigungen'));
      const editable = item.active && !item.revoked;
      const known = state.backends.filter(function(backend) {
        return isBackendId(backend.backendId);
      });
      const scopes = known.slice();
      grant.items.forEach(function(entry) {
        if (!scopes.some(function(backend) { return backend.backendId === entry.backendId; }))
          scopes.push({backendId: entry.backendId, name: entry.backendId});
      });
      if (!scopes.length) {
        detail.appendChild(text('p', 'Keine Backend-Berechtigungen verfügbar.'));
        return;
      }
      if (!scopes.some(function(scope) { return scope.backendId === state.grantBackend; }))
        state.grantBackend = scopes[0].backendId;
      const backend = document.createElement('select');
      backend.setAttribute('aria-label', 'VDR-Backend');
      backend.className = 'settings-account-admin-display-name-input';
      scopes.forEach(function(scope) {
        option(backend, scope.backendId, scope.name || scope.backendId);
      });
      backend.value = state.grantBackend;
      backend.addEventListener('change', function() {
        state.grantBackend = backend.value;
        renderDetail();
      });
      const toolbar = document.createElement('div');
      toolbar.className = 'settings-device-grant-toolbar';
      const scopeLabel = text('label', 'VDR-Backend', 'settings-account-admin-field');
      scopeLabel.appendChild(backend);
      toolbar.appendChild(scopeLabel);
      detail.appendChild(toolbar);

      const backendId = state.grantBackend;
      const knownBackend = known.some(function(scope) { return scope.backendId === backendId; });
      const existing = grant.items.filter(function(entry) { return entry.backendId === backendId; });
      const allowed = grant.supportedPermissions.filter(function(permission) {
        return Object.prototype.hasOwnProperty.call(names, permission);
      });
      const permissions = Array.from(new Set((knownBackend && editable ? allowed : [])
        .concat(existing.map(function(entry) { return entry.permission; }))));
      const rows = document.createElement('div');
      rows.className = 'settings-device-grant-grid';
      const controls = [];
      const summary = text('p', '', 'settings-account-admin-meta');
      const save = button('Berechtigungen speichern', saveGrants, 'settings-device-grant-save');
      function refreshSummary() {
        const count = controls.filter(function(control) { return control.input.checked; }).length;
        summary.textContent = count + ' von ' + controls.length + ' Berechtigungen aktiv' +
          (state.draft.size ? ' · ' + state.draft.size + ' ungespeicherte Änderung(en)' : '');
        save.disabled = state.loading || !state.draft.size;
      }
      function stage(control, active) {
        control.input.checked = active;
        const key = grantKey(control.permission, backendId);
        if (active === control.original) state.draft.delete(key);
        else state.draft.set(key, {permission: control.permission, backendId: backendId, active: active});
      }
      permissions.forEach(function(permission) {
        const original = existing.some(function(entry) { return entry.permission === permission; });
        const key = grantKey(permission, backendId);
        const draft = state.draft.get(key);
        const input = document.createElement('input');
        input.type = 'checkbox';
        input.value = permission;
        input.checked = draft ? draft.active : original;
        // Historical scopes can only be revoked. Retain the existing allowlist
        // and server-side scope/permission admission; never offer new scopes.
        const supported = grant.supportedPermissions.includes(permission);
        const canEdit = editable && supported && (knownBackend || original) &&
          !(['recordings.edit', 'timers.create', 'searchtimers.create'].includes(permission) && backendId === '*');
        input.disabled = state.loading || !canEdit;
        const control = {input: input, permission: permission, original: original,
          canEdit: canEdit, canAdd: knownBackend && allowed.includes(permission)};
        input.addEventListener('change', function() {
          if (state.loading || !control.canEdit) return;
          if (input.checked && !control.canAdd && !original) { input.checked = false; return; }
          stage(control, input.checked);
          refreshSummary();
        });
        const label = document.createElement('label');
        label.className = 'settings-device-grant-row';
        label.appendChild(input);
        label.appendChild(text('span', names[permission] || permission));
        rows.appendChild(label);
        controls.push(control);
      });
      if (editable) {
        const all = button('Alle auswählen', function() {
          if (state.loading) return;
          controls.forEach(function(control) {
            if (control.canEdit && control.canAdd) stage(control, true);
          });
          refreshSummary();
        }, 'settings-device-secondary');
        const none = button('Alle abwählen', function() {
          if (state.loading) return;
          controls.forEach(function(control) {
            if (control.canEdit) stage(control, false);
          });
          refreshSummary();
        }, 'settings-device-secondary');
        all.disabled = state.loading;
        none.disabled = state.loading;
        toolbar.appendChild(all);
        toolbar.appendChild(none);
      }
      detail.appendChild(rows);
      detail.appendChild(summary);
      if (editable) detail.appendChild(save);
      refreshSummary();
    }
    function selectDevice(device) {
      if (!isDeviceId(device.deviceId)) return Promise.resolve();
      if (state.selected !== device.deviceId) state.playback = null;
      state.selected = device.deviceId;
      state.selectedDevice = device;
      markSelected();
      return loadGrants(device.deviceId);
    }
    function renderList() {
      list.replaceChildren();
      const revokedCount = state.items.filter(function(device) {
        return device && device.revoked;
      }).length;
      if (revokedCount) {
        const toggle = button(state.showRevoked
          ? 'Widerrufene ausblenden' : 'Widerrufene anzeigen (' + revokedCount + ')',
          function() { state.showRevoked = !state.showRevoked; renderList(); });
        list.appendChild(toggle);
      }
      state.items.forEach(function(device) {
        if (device && device.revoked && !state.showRevoked) return;
        if (!device || !isDeviceId(device.deviceId)) return;
        const entry = button(device.displayName || 'Unbenanntes Gerät',
          function() { selectDevice(device); }, 'settings-account-admin-account');
        entry.dataset.deviceId = device.deviceId;
        entry.appendChild(text('span',
          (device.revoked ? 'widerrufen' : device.active ? 'aktiv' : 'inaktiv'),
          'settings-account-admin-meta'));
        list.appendChild(entry);
      });
      if (state.cursor) {
        const more = button('Weitere Geräte laden', function() { loadDevices(true); });
        more.disabled = state.listing || state.loading;
        list.appendChild(more);
      }
      markSelected();
    }
    function loadDevices(append, silent) {
      if (state.listing || state.loading) return Promise.resolve();
      // Preserve a deliberately extended paginated list; silent first-page
      // replacement would discard pages and the administrator's selection.
      if (silent && state.items.length > 25) return Promise.resolve();
      state.listing = true;
      const cursor = append ? state.cursor : '';
      if (!silent) status.textContent = 'Gekoppelte Geräte werden gelesen …';
      return api.listDevices(cursor).then(function(result) {
        if (!result || !Array.isArray(result.items) ||
            !result.page || typeof result.page.hasMore !== 'boolean' ||
            (result.page.hasMore && !/^dv1_[A-Za-z0-9_.-]{1,128}$/.test(
              result.page.nextCursor || '')))
          throw new Error('Invalid Device collection response');
        const valid = result.items.every(function(d) {
          return d && isDeviceId(d.deviceId) &&
            typeof d.displayName === 'string' &&
            typeof d.active === 'boolean' && typeof d.revoked === 'boolean';
        });
        if (!valid) throw new Error('Invalid Device item');
        const updated = append ? state.items.concat(result.items) : result.items;
        const changed = JSON.stringify(state.items) !== JSON.stringify(updated);
        const oldSelected = state.selectedDevice;
        state.items = updated;
        state.cursor = result.page.hasMore ? result.page.nextCursor : '';
        if (changed || !silent) renderList();
        if (!silent || changed) status.textContent = state.items.length
          ? '' : 'Noch kein gekoppeltes Gerät vorhanden.';
        const selected = state.items.find(function(d) {
          return d.deviceId === state.selected;
        });
        if (selected) {
          state.selectedDevice = selected;
          if (oldSelected &&
              (oldSelected.active !== selected.active ||
               oldSelected.revoked !== selected.revoked)) {
            state.playback = null;
            return loadGrants(selected.deviceId);
          }
          if (changed && oldSelected && oldSelected.displayName !== selected.displayName &&
              state.grants) renderDetail();
          if (!silent && state.playback && selected.active && !selected.revoked)
            state.playback.refresh();
        } else if (state.selected) {
          state.playback = null;
          state.serial += 1; // discard any in-flight obsolete grant result
          state.selected = '';
          state.selectedDevice = null;
          state.grants = null;
          state.revision = '';
          detail.replaceChildren(text('p', 'Gerät nicht mehr in der Liste.'));
        }
        if (!state.selected && state.items.length) {
          const firstVisible = state.items.find(function(d) {
            return !d.revoked || state.showRevoked;
          });
          if (firstVisible) return selectDevice(firstVisible);
        }
      }).catch(setError).finally(function() {
        state.listing = false;
        if (!silent) renderList();
      });
    }

    // Only bootstrap pairing may be polled. Registered identities are read on
    // entry, explicit refresh, local mutation or exact pairing consumption.
    // No inference of activation from a non-unique device display name.
    const AUTO_REFRESH_MS = 10000;
    let activationReadPending = false;
    function refreshActivations() {
      const checks = [];
      let consumed = false;
      for (const [id, expiry] of activating) {
        if (!Number.isFinite(expiry) || expiry <= Date.now()) {
          activating.delete(id);
          continue;
        }
        checks.push(api.loadPendingPairing(id).then(function(reply) {
          const item = reply && reply.data;
          if (!item || item.pairingRequestId !== id) return;
          if (item.status === 'consumed') consumed = true;
          if (item.status === 'consumed' || item.status === 'rejected' ||
              item.status === 'expired') activating.delete(id);
        }).catch(function(error) {
          if (error && [401, 403, 404, 410].includes(error.status)) activating.delete(id);
        }));
      }
      return Promise.all(checks).then(function() {
        if (consumed) activationReadPending = true;
        if (activationReadPending && canRefresh()) {
          activationReadPending = false;
          return loadDevices(false, true);
        }
      });
    }
    let refreshTimer = null;
    let categoryVisible = true;
    let initialReady = false;
    let refreshing = false;
    let disposed = false;
    function cancelRefresh() {
      if (refreshTimer !== null && typeof global.clearTimeout === 'function')
        global.clearTimeout(refreshTimer);
      refreshTimer = null;
    }
    function canRefresh() {
      if (disposed) return false;
      if (card.isConnected === false) {
        dispose();
        return false;
      }
      return categoryVisible && document.visibilityState !== 'hidden';
    }
    function scheduleRefresh() {
      if (!initialReady || !canRefresh() || refreshing || refreshTimer !== null ||
          typeof global.setTimeout !== 'function') return;
      refreshTimer = global.setTimeout(refreshVisibleLists, AUTO_REFRESH_MS);
    }
    function refreshVisibleLists() {
      refreshTimer = null;
      if (!initialReady || !canRefresh() || refreshing) return;
      if (pending.busy || pending.loading || state.loading || state.listing) {
        scheduleRefresh();
        return;
      }
      refreshing = true;
      function finished() {
        refreshing = false;
        scheduleRefresh();
      }
      Promise.all([loadPending(false, false, true), refreshActivations()])
        .then(finished, finished);
    }
    function visibilityChanged() {
      cancelRefresh();
      if (canRefresh()) refreshVisibleLists();
    }
    function dispose() {
      disposed = true;
      state.playback = null;
      cancelRefresh();
      if (typeof document.removeEventListener === 'function')
        document.removeEventListener('visibilitychange', visibilityChanged);
      if (refreshOwner === lifecycle) refreshOwner = null;
    }
    const lifecycle = {
      dispose: dispose,
      setVisible(visible) {
        if (categoryVisible === visible) return;
        categoryVisible = visible;
        visibilityChanged();
      }
    };
    refreshOwner = lifecycle;
    if (typeof document.addEventListener === 'function')
      document.addEventListener('visibilitychange', visibilityChanged);
    // Listing identities must remain useful if backend discovery itself is
    // unavailable; the grant button remains disabled without exact scopes.
    return Promise.resolve().then(function() {
      return api.listBackends();
    }).then(function(items) {
      state.backends = Array.isArray(items) ? items : [];
    }).catch(function() {
      state.backends = [];
    }).then(function() {
      if (!disposed) return loadDevices(false);
    }).then(function() {
      initialReady = true;
      scheduleRefresh();
      return card;
    });
  }
  global.VdrSuiteDeviceAdminSettings = Object.freeze({
    render: render, setVisible: setVisible, deactivate: deactivate
  });
})(window);
