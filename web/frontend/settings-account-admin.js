(function(global) {
  'use strict';

  function t(key, fallback) {
    const i18n = global.VdrSuiteI18n;
    return i18n && typeof i18n.t === 'function'
      ? i18n.t(key, {}, fallback) : fallback;
  }

  function addText(element, value) {
    element.textContent = value === undefined || value === null ? '' : String(value);
    return element;
  }

  function statusText(item) {
    if (item && item.revoked) return t('settings.accountAdminRevoked', 'widerrufen');
    if (item && item.expired) return t('settings.accountAdminExpired', 'abgelaufen');
    return item && item.active
      ? t('settings.accountAdminActive', 'aktiv')
      : t('settings.accountAdminInactive', 'inaktiv');
  }

  function permissionLabel(permission, options) {
    const items = Array.isArray(options) ? options : [];
    const match = items.find(function(option) {
      return option && option.permission === permission;
    });
    const presentationKey = match &&
      typeof match.presentationKey === 'string' &&
      match.presentationKey ? match.presentationKey : permission;
    if (!presentationKey) return permission || '-';
    return t(
      'settings.accountAdminPermissionLabel.' + presentationKey,
      permission || '-');
  }

  function scopeLabel(backendId, backends) {
    if (backendId === '*') {
      return t('settings.accountAdminScopeGlobal', 'Alle Backends / serverweit');
    }
    const items = Array.isArray(backends) ? backends : [];
    const match = items.find(function(backend) {
      return backend && backend.backendId === backendId;
    });
    if (match && match.name) return match.name;
    return backendId || '-';
  }

  function appendHint(parent, text) {
    const hint = addText(document.createElement('p'), text);
    hint.className = 'settings-account-admin-meta settings-account-admin-hint';
    parent.appendChild(hint);
    return hint;
  }

  function appendTechnicalDetails(parent, rows) {
    const details = document.createElement('details');
    details.className = 'settings-account-admin-technical';
    const summary = addText(document.createElement('summary'),
      t('settings.accountAdminTechnicalDetails', 'Technische Details'));
    details.appendChild(summary);
    rows.forEach(function(row) {
      appendMeta(details, row[0], row[1]);
    });
    parent.appendChild(details);
    return details;
  }

  function appendGuideStep(parent, title, detail, complete) {
    const item = document.createElement('div');
    item.className = 'settings-account-admin-guide-step' +
      (complete ? ' complete' : ' pending');
    const marker = addText(document.createElement('span'), complete ? '✓' : '!');
    marker.className = 'settings-account-admin-guide-marker';
    const copy = document.createElement('div');
    copy.appendChild(addText(document.createElement('strong'), title));
    copy.appendChild(addText(document.createElement('span'), detail));
    item.appendChild(marker);
    item.appendChild(copy);
    parent.appendChild(item);
    return item;
  }

  function appendOption(select, value, label, disabled) {
    const option = addText(document.createElement('option'), label);
    option.value = value;
    option.disabled = Boolean(disabled);
    select.appendChild(option);
    return option;
  }

  function errorText(error) {
    if (error && error.status === 401) {
      return t('settings.accountAdminUnauthenticated',
        'Für die Benutzerverwaltung ist eine Browser-Anmeldung erforderlich.');
    }
    if (error && error.status === 403) {
      return t('settings.accountAdminForbidden',
        'Für die Benutzerverwaltung fehlt die globale Administrationsberechtigung.');
    }
    return t('settings.accountAdminUnavailable',
      'Benutzerverwaltung ist derzeit nicht verfügbar.');
  }

  function createAccountErrorText(error) {
    const code = error && typeof error.code === 'string' ? error.code : '';
    if (error && error.status === 409 && code === 'idempotency_conflict') {
      return t('settings.accountAdminCreateIdempotencyConflict',
        'Die Kontoanlage wurde mit widersprüchlichen Daten wiederholt. Bitte erneut auslösen.');
    }
    if (error && error.status === 409) {
      return t('settings.accountAdminCreateOperationConflict',
        'Der Loginname ist bereits vergeben oder die Kontoanlage steht im Konflikt.');
    }
    if (error && (error.status === 400 || error.status === 415)) {
      return t('settings.accountAdminCreateInvalidRequest',
        'Die Kontoanlage-Anfrage ist ungültig.');
    }
    if (error && error.status === 422) {
      return t('settings.accountAdminCreateInvalidFields',
        'Loginname, Anzeigename oder initiales Passwort sind ungültig.');
    }
    if (error && error.status === 503) {
      return t('settings.accountAdminCreateUnavailable',
        'Kontoanlage ist wegen einer vorübergehend nicht verfügbaren Sicherheitskomponente nicht möglich.');
    }
    return errorText(error);
  }

  function createAccountIdempotencyKey() {
    const cryptoApi = global.crypto;
    if (!cryptoApi || typeof cryptoApi.randomUUID !== 'function') return '';
    return 'mu9f-' + cryptoApi.randomUUID();
  }

  function mutationErrorText(error) {
    if (error && error.status === 409) {
      return t('settings.accountAdminFinalAdministrator',
        'Der letzte nutzbare Administrator kann nicht deaktiviert werden.');
    }
    if (error && error.status === 412) {
      return t('settings.accountAdminRevisionConflict',
        'Das Konto wurde zwischenzeitlich geändert. Die aktuellen Daten wurden neu geladen.');
    }
    if (error && error.status === 428) {
      return t('settings.accountAdminRevisionRequired',
        'Für diese Änderung fehlt ein aktueller Konto-Stand.');
    }
    return errorText(error);
  }

  function grantMutationErrorText(error) {
    if (error && error.status === 409) {
      return t('settings.accountAdminGrantFinalAdministrator',
        'Die Administratorberechtigung kann nicht entzogen werden, weil sonst kein nutzbarer Administrator übrig bliebe.');
    }
    if (error && error.status === 412) {
      return t('settings.accountAdminGrantRevisionConflict',
        'Die Berechtigungen wurden zwischenzeitlich geändert. Die aktuellen Daten wurden neu geladen.');
    }
    if (error && error.status === 422) {
      return t('settings.accountAdminGrantUnsupported',
        'Diese Berechtigungs-/Scope-Kombination wird vom Server nicht unterstützt.');
    }
    if (error && error.status === 428) {
      return t('settings.accountAdminGrantRevisionRequired',
        'Für diese Änderung fehlt ein aktueller Berechtigungsstand.');
    }
    return errorText(error);
  }

  function credentialMutationErrorText(error) {
    if (error && error.status === 409) {
      return t('settings.accountAdminCredentialFinalAdministrator',
        'Diese Anmeldedaten können nicht widerrufen werden, weil sonst kein nutzbarer Administrator übrig bliebe.');
    }
    if (error && error.status === 412) {
      return t('settings.accountAdminCredentialRevisionConflict',
        'Die Anmeldedaten wurden zwischenzeitlich geändert. Die aktuellen Daten wurden neu geladen.');
    }
    if (error && error.status === 428) {
      return t('settings.accountAdminCredentialRevisionRequired',
        'Für diesen Widerruf fehlt ein aktueller Stand der Anmeldedaten.');
    }
    return errorText(error);
  }

  function sessionMutationErrorText(error) {
    if (error && error.status === 412) {
      return t('settings.accountAdminSessionRevisionConflict',
        'Die Sitzung wurde zwischenzeitlich geändert. Die aktuellen Daten wurden neu geladen.');
    }
    if (error && error.status === 428) {
      return t('settings.accountAdminSessionRevisionRequired',
        'Für diesen Widerruf fehlt ein aktueller Sitzungsstand.');
    }
    return errorText(error);
  }

  function appendMeta(parent, label, value) {
    const row = document.createElement('div');
    row.className = 'settings-line';
    const name = addText(document.createElement('span'), label);
    name.className = 'settings-label';
    const content = addText(document.createElement('span'), value || '-');
    content.className = 'settings-value';
    row.appendChild(name);
    row.appendChild(content);
    parent.appendChild(row);
  }

  function section(title) {
    const container = document.createElement('section');
    container.className = 'settings-account-admin-section';
    container.appendChild(addText(document.createElement('h4'), title));
    return container;
  }

  function renderItems(parent, items, renderItem) {
    const list = document.createElement('div');
    list.className = 'settings-account-admin-collection';
    if (!Array.isArray(items) || items.length === 0) {
      const empty = addText(document.createElement('p'),
        t('settings.accountAdminEmpty', 'Keine Einträge.'));
      empty.className = 'settings-account-admin-meta';
      list.appendChild(empty);
      parent.appendChild(list);
      return;
    }
    items.forEach(function(item) {
      const entry = document.createElement('article');
      entry.className = 'settings-account-admin-item';
      renderItem(entry, item || {});
      list.appendChild(entry);
    });
    parent.appendChild(list);
  }

  function renderSessionEntry(entry, session, actions) {
    entry.appendChild(addText(document.createElement('strong'),
      session.deviceId || t('settings.accountAdminUnknownDevice', 'Unbekanntes Gerät')));
    appendMeta(entry, t('settings.accountAdminStatus', 'Status'), statusText(session));
    appendMeta(entry, t('settings.accountAdminLastActive', 'Zuletzt aktiv'), session.lastSeenAt || '-');
    appendMeta(entry, t('settings.accountAdminValidUntil', 'Gültig bis'), session.expiresAt || '-');
    appendTechnicalDetails(entry, [
      ['Session-ID', session.sessionId],
      ['Credential-ID', session.issuedFromCredentialId || '-']
    ]);

    if (actions && session.sessionId && session.active === true &&
        !session.revoked && !session.expired) {
      const revoke = addText(document.createElement('button'),
        t('settings.accountAdminRevokeSession', 'Gerät abmelden'));
      revoke.type = 'button';
      revoke.className = 'settings-account-admin-session-revoke';
      revoke.disabled = Boolean(actions.busy);
      revoke.addEventListener('click', function() {
        if (typeof global.confirm === 'function') {
          const confirmed = global.confirm(t('settings.accountAdminRevokeSessionConfirm',
            'Dieses Gerät abmelden? Es muss sich anschließend erneut anmelden.'));
          if (!confirmed) return Promise.resolve(false);
        }
        return actions.revokeSession(session.sessionId);
      });
      entry.appendChild(revoke);
    }
  }

  // Secondary administration is available without dominating everyday use.
  function fold(parent, caption, content, actions, key) {
    const details = document.createElement('details');
    details.className = 'settings-account-admin-grant-group';
    details.open = Boolean(actions && actions.openPanels && actions.openPanels[key]);
    details.appendChild(addText(document.createElement('summary'), caption));
    details.appendChild(content);
    if (actions && actions.rememberPanel) details.addEventListener('toggle', function() {
      actions.rememberPanel(key, details.open);
    });
    parent.appendChild(details);
    return details;
  }

  function renderDetail(parent, overview, actions) {
    parent.replaceChildren();
    if (!overview || !overview.account) {
      parent.appendChild(addText(document.createElement('p'),
        t('settings.accountAdminSelect', 'Konto auswählen')));
      return;
    }

    const account = overview.account;
    const backends = actions && Array.isArray(actions.backends)
      ? actions.backends : [];
    const activeCredentials = Array.isArray(overview.credentials)
      ? overview.credentials.filter(function(item) {
          return item && item.active === true && !item.revoked && !item.expired;
        }) : [];
    const activeSessions = Array.isArray(overview.sessions)
      ? overview.sessions.filter(function(item) {
          return item && item.active === true && !item.revoked && !item.expired;
        }) : [];
    const activeGrants = Array.isArray(overview.grants) ? overview.grants : [];
    const permissionOptions =
      Array.isArray(overview.supportedPermissionOptions) &&
      overview.supportedPermissionOptions.length
        ? overview.supportedPermissionOptions
        : (Array.isArray(overview.supportedPermissions)
            ? overview.supportedPermissions.map(function(permission) {
                return {
                  permission: permission,
                  presentationKey: permission,
                  category: 'permission'
                };
              })
            : []);

    const guide = section(t('settings.accountAdminSetupTitle', 'Einrichtung auf einen Blick'));
    guide.className += ' settings-account-admin-guide';
    appendGuideStep(
      guide,
      t('settings.accountAdminSetupAccount', '1. Konto'),
      account.active
        ? t('settings.accountAdminSetupAccountReady', 'Aktiv und für Anmeldungen freigegeben.')
        : t('settings.accountAdminSetupAccountPending', 'Noch inaktiv. Aktiviere das Konto für die Anmeldung.'),
      account.active === true);
    appendGuideStep(
      guide,
      t('settings.accountAdminSetupAccess', '2. Zugriff'),
      activeGrants.length
        ? t('settings.accountAdminSetupAccessReady', 'Mindestens ein Zugriff ist zugewiesen.')
        : t('settings.accountAdminSetupAccessPending', 'Noch keine Rolle oder Backend-Berechtigung zugewiesen.'),
      activeGrants.length > 0);
    appendGuideStep(
      guide,
      t('settings.accountAdminSetupLogin', '3. Anmeldung'),
      activeCredentials.length
        ? t('settings.accountAdminSetupLoginReady', 'Aktive Anmeldedaten vorhanden.')
        : t('settings.accountAdminSetupLoginPending', 'Keine aktiven Anmeldedaten vorhanden.'),
      activeCredentials.length > 0);
    appendGuideStep(
      guide,
      t('settings.accountAdminSetupDevices', '4. Geräte'),
      activeSessions.length
        ? t('settings.accountAdminSetupDevicesReady', 'Mindestens ein Browser/Gerät ist angemeldet.')
        : t('settings.accountAdminSetupDevicesPending', 'Noch kein Browser/Gerät angemeldet.'),
      activeSessions.length > 0);
    const header = document.createElement('div');
    header.className = 'settings-account-admin-lifecycle';
    header.setAttribute('style', 'align-items:center;justify-content:space-between;padding-top:0');
    const name = addText(document.createElement('h3'), account.displayName || account.accountId);
    name.setAttribute('style', 'margin:0');
    header.appendChild(name);
    const roles = activeGrants.filter(grant => grant && grant.permission && grant.permission.indexOf('role.') === 0);
    const roleNames = Array.from(new Set(roles.map(grant => permissionLabel(grant.permission, permissionOptions))));
    header.appendChild(addText(document.createElement('strong'),
      [statusText(account), ...roleNames].join(' · ')));
    parent.appendChild(header);

    const identity = section(t('settings.accountAdminIdentity', 'Konto & Status'));
    appendTechnicalDetails(identity, [
      ['Account-ID', account.accountId],
      ['Actor-ID', account.actorId]
    ]);

    if (actions) {
      const controls = document.createElement('div');
      controls.className = 'settings-account-admin-lifecycle';

      const displayLabel = addText(document.createElement('label'),
        t('settings.accountAdminDisplayName', 'Anzeigename'));
      displayLabel.className = 'settings-account-admin-field';

      const displayInput = document.createElement('input');
      displayInput.type = 'text';
      displayInput.className = 'settings-account-admin-display-name-input';
      displayInput.value = account.displayName || '';
      displayInput.disabled = Boolean(actions.busy);
      displayLabel.appendChild(displayInput);
      controls.appendChild(displayLabel);

      const save = addText(document.createElement('button'),
        t('settings.accountAdminSaveDisplayName', 'Anzeigename speichern'));
      save.type = 'button';
      save.className = 'settings-account-admin-save-name';
      save.disabled = Boolean(actions.busy);
      save.addEventListener('click', function() {
        return actions.rename(displayInput.value);
      });
      controls.appendChild(save);

      const toggle = addText(document.createElement('button'), account.active
        ? t('settings.accountAdminDeactivate', 'Konto deaktivieren')
        : t('settings.accountAdminActivate', 'Konto aktivieren'));
      toggle.type = 'button';
      toggle.className = 'settings-account-admin-toggle-active';
      toggle.disabled = Boolean(actions.busy);
      toggle.addEventListener('click', function() {
        if (account.active && typeof global.confirm === 'function') {
          const confirmed = global.confirm(t('settings.accountAdminDeactivateConfirm',
            'Konto deaktivieren? Aktive Browsersitzungen dieses Kontos werden widerrufen.'));
          if (!confirmed) return Promise.resolve(false);
        }
        return account.active ? actions.deactivate() : actions.activate();
      });
      controls.appendChild(toggle);

      identity.appendChild(controls);
    }
    const grants = section(t('settings.accountAdminGrants', 'Zugriff & Rolle'));
    appendHint(grants, t('settings.accountAdminGrantServerPolicy',
      'Wähle aus, was dieser Benutzer darf und wo es gilt. Die verfügbaren Optionen kommen direkt vom Server.'));

    if (!activeGrants.length) {
      const warning = addText(document.createElement('p'),
        t('settings.accountAdminNoAccessWarning',
          'Dieser Benutzer hat noch keinen Zugriff. Weise mindestens eine Rolle oder Berechtigung zu.'));
      warning.className = 'settings-account-admin-callout';
      grants.appendChild(warning);
    }

    if (actions) {
      const scopeKinds = Array.isArray(overview.supportedScopeKinds)
        ? overview.supportedScopeKinds : [];
      const grantControls = document.createElement('div');
      grantControls.className = 'settings-account-admin-lifecycle settings-account-admin-grant-picker';

      if (permissionOptions.length && scopeKinds.length) {
        const backendField = addText(document.createElement('label'),
          t('settings.accountAdminGrantBackend', 'Gültig für'));
        backendField.className = 'settings-account-admin-field';
        const backendInput = document.createElement('select');
        backendInput.className =
          'settings-account-admin-display-name-input settings-account-admin-grant-backend-input';
        backendInput.disabled = Boolean(actions.busy);

        const scopes = [];
        if (scopeKinds.indexOf('global') !== -1) {
          appendOption(backendInput, '*',
            t('settings.accountAdminScopeGlobal', 'Alle Backends / serverweit'), false);
          scopes.push('*');
        }
        if (scopeKinds.indexOf('backend') !== -1) {
          backends.forEach(function(backend) {
            if (!backend || !backend.backendId) return;
            appendOption(backendInput, backend.backendId,
              backend.name
                ? backend.name
                : backend.backendId, false);
            scopes.push(backend.backendId);
          });
        }
        backendInput.value = scopes.indexOf(actions.grantScope) !== -1
          ? actions.grantScope : (scopes[0] || '');
        actions.rememberGrantScope(backendInput.value);
        backendField.appendChild(backendInput);
        grantControls.appendChild(backendField);

        // Render the catalogue supplied by the server, not a local role
        // allowlist. Checked means assigned for the selected scope (or
        // inherited from a global grant); every user toggle is ONE existing
        // revision-fenced grant mutation, never an implicit bulk update.
        const checklist = document.createElement('div');
        checklist.className = 'settings-account-admin-grant-choices';
        checklist.setAttribute('role', 'group');
        checklist.setAttribute('aria-label',
          t('settings.accountAdminGrantPermission', 'Rolle / Berechtigung'));
        grantControls.appendChild(checklist);
        const permissionCategories = [
          { id: 'role', label: t('settings.accountAdminRolesGroup', 'Rollen') },
          { id: 'permission', label: t('settings.accountAdminPermissionsGroup', 'Berechtigungen') },
          { id: 'addon', label: t('settings.accountAdminAddonsGroup', 'Add-ons') }
        ];
        const refreshPermissionChoices = function(scope) {
          checklist.replaceChildren();
          permissionCategories.forEach(function(category) {
            const choices = permissionOptions.filter(function(option) {
              if (!option || !option.permission) return false;
              if (permissionOptions.some(function(candidate) {
                return candidate && candidate.permission === 'recordings.edit';
              }) && [
                'recordings.rename', 'recordings.move', 'recordings.delete',
                'recordings.marks.modify', 'recordings.cut',
                'recordings.execute'
              ].includes(option.permission)) return false;
              if (option.category === 'addon') {
                const addons = Array.isArray(overview.addonPermissions)
                  ? overview.addonPermissions : [];
                if (!addons.some(function(entry) {
                  return entry && entry.permission === option.permission &&
                    entry.backendId === scope && scope !== '*' &&
                    entry.selectable === true;
                })) return false;
              }
              return (option.category === category.id ||
                (category.id === 'permission' &&
                 option.category !== 'role' && option.category !== 'addon'));
            });
            if (!choices.length) return;
            const group = document.createElement('details');
            group.className = 'settings-account-admin-grant-group';
            group.open = Boolean(actions.grantGroups[category.id]);
            group.addEventListener('toggle', function() {
              actions.rememberGrantGroup(category.id, group.open);
            });
            const summary = addText(document.createElement('summary'), category.label);
            group.appendChild(summary);
            const options = document.createElement('div');
            options.className = 'settings-account-admin-grant-option-list';
            choices.forEach(function(option) {
              const exact = activeGrants.some(function(grant) {
                return grant && grant.permission === option.permission &&
                  grant.backendId === scope;
              });
              const globalGrant = scope !== '*' && activeGrants.some(function(grant) {
                return grant && grant.permission === option.permission &&
                  grant.backendId === '*';
              });
              const inherited = globalGrant && !exact;
              const line = document.createElement('label');
              line.className = 'settings-account-admin-grant-option' +
                (inherited ? ' inherited' : '');
              const checkbox = document.createElement('input');
              checkbox.type = 'checkbox';
              checkbox.className = 'settings-account-admin-grant-permission-checkbox';
              checkbox.value = option.permission;
              checkbox.checked = exact || globalGrant;
              checkbox.disabled = Boolean(actions.busy || inherited);
              line.appendChild(checkbox);
              const label = permissionLabel(option.permission, permissionOptions);
              const caption = addText(document.createElement('span'),
                label === option.permission || option.permission === 'recordings.edit' ? label :
                  label + ' — ' + option.permission);
              line.appendChild(caption);
              if (inherited) {
                const note = addText(document.createElement('small'),
                  t('settings.accountAdminGrantInherited', 'Bereits serverweit vergeben'));
                note.className = 'settings-account-admin-grant-inherited';
                line.appendChild(note);
              }
              checkbox.addEventListener('change', function() {
                if (exact) {
                  if (typeof global.confirm === 'function' &&
                      !global.confirm(t('settings.accountAdminRevokeGrantConfirm',
                        'Diesen Zugriff entziehen?'))) {
                    checkbox.checked = true;
                    return Promise.resolve(false);
                  }
                  return actions.revokeGrant(option.permission, scope);
                }
                return actions.ensureGrant(option.permission, scope);
              });
              options.appendChild(line);
            });
            group.appendChild(options);
            checklist.appendChild(group);
          });
        };
        backendInput.addEventListener('change', function() {
          actions.rememberGrantScope(backendInput.value);
          refreshPermissionChoices(backendInput.value);
        });
        refreshPermissionChoices(backendInput.value);
        appendHint(grantControls, t('settings.accountAdminGrantCheckboxHint',
          'Häkchen setzen: Zugriff direkt hinzufügen. Häkchen entfernen: Zugriff nach Bestätigung entziehen.'));
      } else {
        appendHint(grantControls, t('settings.accountAdminGrantOptionsUnavailable',
          'Der Server liefert derzeit keine auswählbaren Zugriffstypen. Bestehende Zugriffe können weiterhin angezeigt oder entzogen werden.'));
      }
      grants.appendChild(grantControls);
    }

    const grantDetails = document.createElement('details');
    grantDetails.appendChild(addText(document.createElement('summary'), 'Einzelne Zugriffe / technische Details (' + activeGrants.length + ')'));
    renderItems(grantDetails, overview.grants, function(entry, grant) {
      entry.appendChild(addText(document.createElement('strong'),
        permissionLabel(grant.permission, permissionOptions)));
      appendMeta(entry, t('settings.accountAdminGrantBackend', 'Gültig für'),
        scopeLabel(grant.backendId, backends));
      appendTechnicalDetails(entry, [
        [t('settings.accountAdminGrantPermissionCode', 'Permission-Code'), grant.permission],
        ['Scope', grant.backendId]
      ]);

      if (actions && grant.permission && grant.backendId) {
        const revoke = addText(document.createElement('button'),
          t('settings.accountAdminRevokeGrant', 'Zugriff entziehen'));
        revoke.type = 'button';
        revoke.className = 'settings-account-admin-grant-revoke';
        revoke.disabled = Boolean(actions.busy);
        revoke.addEventListener('click', function() {
          if (typeof global.confirm === 'function') {
            const confirmed = global.confirm(t('settings.accountAdminRevokeGrantConfirm',
              'Diesen Zugriff entziehen?'));
            if (!confirmed) return Promise.resolve(false);
          }
          return actions.revokeGrant(grant.permission, grant.backendId);
        });
        entry.appendChild(revoke);
      }
    });
    grants.appendChild(grantDetails);
    parent.appendChild(grants);
    if (actions && actions.playbackPanel) parent.appendChild(actions.playbackPanel);

    fold(parent, 'Kontoeinstellungen', identity, actions, 'identity');

    const credentials = section(t('settings.accountAdminCredentials', 'Anmeldung & Passwort'));
    appendHint(credentials, t('settings.accountAdminCredentialsHint',
      'Hier siehst du die aktiven Anmeldedaten. Ein Widerruf beendet auch damit ausgestellte Browser-Sitzungen.'));
    renderItems(credentials, overview.credentials, function(entry, credential) {
      entry.appendChild(addText(document.createElement('strong'),
        credential.credentialType === 'human-password'
          ? t('settings.accountAdminPasswordCredential', 'Passwort-Anmeldung')
          : (credential.credentialType || '-')));
      appendMeta(entry, t('settings.accountAdminStatus', 'Status'), statusText(credential));
      appendMeta(entry, t('settings.accountAdminValidUntil', 'Gültig bis'), credential.expiresAt || '-');
      appendMeta(entry, t('settings.accountAdminCreatedAt', 'Erstellt'), credential.createdAt || '-');
      appendTechnicalDetails(entry, [
        ['Credential-ID', credential.credentialId]
      ]);

      if (actions && credential.credentialId &&
          credential.credentialType === 'human-password' &&
          credential.active === true &&
          !credential.revoked && !credential.expired) {
        const revoke = addText(document.createElement('button'),
          t('settings.accountAdminRevokeCredential', 'Passwort-Anmeldung widerrufen'));
        revoke.type = 'button';
        revoke.className = 'settings-account-admin-credential-revoke';
        revoke.disabled = Boolean(actions.busy);
        revoke.addEventListener('click', function() {
          if (typeof global.confirm === 'function') {
            const confirmed = global.confirm(t('settings.accountAdminRevokeCredentialConfirm',
              'Passwort-Anmeldung widerrufen? Damit ausgestellte Browser-Sitzungen werden ebenfalls beendet.'));
            if (!confirmed) return Promise.resolve(false);
          }
          return actions.revokeCredential(credential.credentialId);
        });
        entry.appendChild(revoke);
      }
    });
    fold(parent, 'Anmeldung & Passwort (' + activeCredentials.length + ' aktiv)', credentials, actions, 'credentials');

    const sessions = section('Browser-Sitzungen');
    appendHint(sessions, t('settings.accountAdminSessionsHint',
      'Hier erscheinen aktive Browser-Sitzungen. Du kannst einzelne Geräte abmelden, ohne das Konto zu deaktivieren.'));

    if (activeSessions.length) {
      renderItems(sessions, activeSessions, function(entry, session) {
        renderSessionEntry(entry, session, actions);
      });
    } else {
      appendHint(sessions, t('settings.accountAdminNoActiveSessions',
        'Derzeit ist kein Browser/Gerät angemeldet.'));
    }

    const historicalSessions = Array.isArray(overview.sessions)
      ? overview.sessions.filter(function(item) {
          return !item || item.active !== true || item.revoked === true || item.expired === true;
        })
      : [];

    if (historicalSessions.length) {
      const history = document.createElement('details');
      history.className = 'settings-account-admin-session-history';
      history.appendChild(addText(document.createElement('summary'),
        t('settings.accountAdminSessionHistory', 'Frühere Sitzungen') +
          ' (' + historicalSessions.length + ')'));
      appendHint(history, t('settings.accountAdminSessionHistoryHint',
        'Abgemeldete und abgelaufene Sitzungen werden nur zur Nachvollziehbarkeit aufbewahrt.'));
      renderItems(history, historicalSessions, function(entry, session) {
        renderSessionEntry(entry, session, null);
      });
      sessions.appendChild(history);
    }

    fold(parent, 'Browser-Sitzungen (' + activeSessions.length + ' aktiv)', sessions, actions, 'sessions');
    fold(parent, 'Einrichtungshilfe', guide, actions, 'guide');
  }

  function render(parent) {
    const api = global.VdrSuiteAccountAdminClientApi;
    if (!parent || !api ||
        typeof api.listAccounts !== 'function' ||
        typeof api.loadAccount !== 'function' ||
        typeof api.createAccount !== 'function') {
      return Promise.resolve(null);
    }

    const card = document.createElement('article');
    card.className = 'module-placeholder settings-card settings-account-admin';
    card.appendChild(addText(document.createElement('h3'),
      t('settings.accountAdminTitle', 'Benutzer & Zugriffe')));
    card.appendChild(addText(document.createElement('p'),
      t('settings.accountAdminDescription',
        'Benutzer, Rollen und Berechtigungen verwalten.')));

    const intro = document.createElement('div');
    intro.className = 'settings-account-admin-intro';
    intro.appendChild(addText(document.createElement('strong'),
      t('settings.accountAdminHowToTitle', 'So funktioniert die Einrichtung')));
    intro.appendChild(addText(document.createElement('p'),
      t('settings.accountAdminHowTo',
        '1. Benutzer anlegen. 2. Benutzer auswählen. 3. Unter „Zugriff & Rolle“ festlegen, was er auf welchen Backends darf. 4. Danach kann sich der Benutzer anmelden.')));
    // Instructions belong to the creation form, not the normal account view.

    const status = document.createElement('p');
    status.className = 'settings-account-admin-status';
    status.setAttribute('role', 'status');
    status.setAttribute('aria-live', 'polite');
    card.appendChild(status);

    const createPanel = document.createElement('section');
    createPanel.className = 'settings-account-admin-section settings-account-admin-create';

    createPanel.appendChild(intro);

    const createLoginLabel = addText(document.createElement('label'),
      t('settings.accountAdminCreateLoginName', 'Loginname'));
    createLoginLabel.className = 'settings-account-admin-field';
    const createLoginInput = document.createElement('input');
    createLoginInput.type = 'text';
    createLoginInput.className = 'settings-account-admin-create-login';
    createLoginInput.setAttribute('autocomplete', 'username');
    createLoginLabel.appendChild(createLoginInput);
    createPanel.appendChild(createLoginLabel);

    const createDisplayLabel = addText(document.createElement('label'),
      t('settings.accountAdminCreateDisplayName', 'Anzeigename'));
    createDisplayLabel.className = 'settings-account-admin-field';
    const createDisplayInput = document.createElement('input');
    createDisplayInput.type = 'text';
    createDisplayInput.className = 'settings-account-admin-create-display-name';
    createDisplayLabel.appendChild(createDisplayInput);
    createPanel.appendChild(createDisplayLabel);

    const createPasswordLabel = addText(document.createElement('label'),
      t('settings.accountAdminCreatePassword', 'Initiales Passwort'));
    createPasswordLabel.className = 'settings-account-admin-field';
    const createPasswordInput = document.createElement('input');
    createPasswordInput.type = 'password';
    createPasswordInput.className = 'settings-account-admin-create-password';
    createPasswordInput.setAttribute('autocomplete', 'new-password');
    createPasswordLabel.appendChild(createPasswordInput);
    createPanel.appendChild(createPasswordLabel);

    createPanel.appendChild(addText(document.createElement('p'),
      t('settings.accountAdminCreateNoAutomaticAccess',
        'Nach dem Anlegen ist das Konto noch ohne Zugriff. Es wird automatisch ausgewählt; weise anschließend unter „Zugriff & Rolle“ die gewünschte Rolle oder Berechtigung zu.')));

    const createButton = addText(document.createElement('button'),
      t('settings.accountAdminCreateSubmit', 'Benutzer anlegen'));
    createButton.type = 'button';
    createButton.className = 'settings-account-admin-create-submit';
    createPanel.appendChild(createButton);
    const createDetails = document.createElement('details');
    createDetails.className = 'settings-account-admin-grant-group';
    createDetails.appendChild(addText(document.createElement('summary'), '+ Benutzer hinzufügen'));
    createDetails.appendChild(createPanel);
    card.appendChild(createDetails);

    const layout = document.createElement('div');
    layout.className = 'settings-account-admin-layout';
    const list = document.createElement('div');
    list.className = 'settings-account-admin-list';
    const detail = document.createElement('div');
    detail.className = 'settings-account-admin-detail';
    layout.appendChild(list);
    layout.appendChild(detail);
    card.appendChild(layout);
    parent.appendChild(card);

    const state = {
      items: [],
      nextCursor: '',
      selectedAccountId: '',
      selectedOverview: null,
      playbackPanel: null,
      backends: [],
      grantScope: '',
      grantGroups: {role: true, permission: false, addon: false},
      openPanels: {},
      mutating: false,
      creating: false
    };

    function setCreateBusy(busy) {
      state.creating = Boolean(busy);
      createLoginInput.disabled = state.creating;
      createDisplayInput.disabled = state.creating;
      createPasswordInput.disabled = state.creating;
      createButton.disabled = state.creating;
    }

    function createAccountFromForm() {
      if (state.creating) return Promise.resolve(false);

      const loginName = typeof createLoginInput.value === 'string'
        ? createLoginInput.value.trim() : '';
      const displayName = typeof createDisplayInput.value === 'string'
        ? createDisplayInput.value.trim() : '';
      const password = typeof createPasswordInput.value === 'string'
        ? createPasswordInput.value : '';

      if (!loginName || !displayName || !password) {
        status.textContent = t('settings.accountAdminCreateFieldsRequired',
          'Loginname, Anzeigename und initiales Passwort dürfen nicht leer sein.');
        return Promise.resolve(false);
      }

      const idempotencyKey = createAccountIdempotencyKey();
      if (!idempotencyKey) {
        status.textContent = t('settings.accountAdminCreateIdempotencyUnavailable',
          'Kontoanlage ist in diesem Browser nicht sicher verfügbar.');
        return Promise.resolve(false);
      }

      createPasswordInput.value = '';
      setCreateBusy(true);
      status.textContent = t('settings.accountAdminCreateSaving',
        'Benutzer wird angelegt …');

      return api.createAccount(loginName, displayName, password, idempotencyKey)
        .then(function(result) {
          const createdAccountId = result && result.data &&
            typeof result.data.accountId === 'string' ? result.data.accountId : '';

          createLoginInput.value = '';
          createDisplayInput.value = '';
          createDetails.open = false;

          if (createdAccountId) {
            state.selectedAccountId = createdAccountId;
            state.selectedOverview = null;
          }

          return loadAccounts(false).then(function() {
            if (createdAccountId) return selectAccount(createdAccountId);
            return null;
          });
        }).then(function() {
          status.textContent = t('settings.accountAdminCreateSaved',
            'Benutzer wurde angelegt. Weise jetzt unter „Zugriff & Rolle“ den gewünschten Zugriff zu.');
          return true;
        }).catch(function(error) {
          status.textContent = createAccountErrorText(error);
          return false;
        }).finally(function() {
          setCreateBusy(false);
        });
    }

    createButton.addEventListener('click', createAccountFromForm);

    function markSelected() {
      list.querySelectorAll('button[data-account-id]').forEach(function(button) {
        button.classList.toggle('active',
          button.dataset.accountId === state.selectedAccountId);
      });
    }

    function replaceListAccount(account) {
      if (!account || !account.accountId) return;
      state.items = state.items.map(function(item) {
        return item.accountId === account.accountId
          ? Object.assign({}, item, account) : item;
      });
      redrawList();
    }

    function lifecycleActions() {
      return {
        busy: state.mutating,
        backends: state.backends,
        grantScope: state.grantScope,
        grantGroups: state.grantGroups,
        openPanels: state.openPanels,
        rememberPanel: function(key, open) { state.openPanels[key] = Boolean(open); },
        rememberGrantScope: function(scope) { state.grantScope = scope; },
        rememberGrantGroup: function(group, expanded) {
          state.grantGroups[group] = Boolean(expanded);
        },
        rename: function(displayName) {
          const normalized = typeof displayName === 'string' ? displayName.trim() : '';
          if (!normalized) {
            status.textContent = t('settings.accountAdminDisplayNameRequired',
              'Der Anzeigename darf nicht leer sein.');
            return Promise.resolve(false);
          }
          return mutateSelected(function(overview) {
            return api.updateAccountDisplayName(
              overview.account.accountId, overview.accountEtag, normalized);
          });
        },
        activate: function() {
          return mutateSelected(function(overview) {
            return api.activateAccount(overview.account.accountId, overview.accountEtag);
          });
        },
        deactivate: function() {
          return mutateSelected(function(overview) {
            return api.deactivateAccount(overview.account.accountId, overview.accountEtag);
          });
        },
        ensureGrant: function(permission, backendId) {
          const normalizedPermission =
            typeof permission === 'string' ? permission.trim() : '';
          const normalizedBackendId =
            typeof backendId === 'string' ? backendId.trim() : '';
          if (!normalizedPermission || !normalizedBackendId) {
            status.textContent = t('settings.accountAdminGrantFieldsRequired',
              'Berechtigung und Backend/Scope dürfen nicht leer sein.');
            return Promise.resolve(false);
          }
          if (normalizedPermission.indexOf('addons.') === 0) {
            const projection = state.selectedOverview &&
              Array.isArray(state.selectedOverview.addonPermissions)
                ? state.selectedOverview.addonPermissions : [];
            const approvedForBackend = projection.some(function(entry) {
              return entry && entry.permission === normalizedPermission &&
                entry.backendId === normalizedBackendId &&
                entry.selectable === true && normalizedBackendId !== '*';
            });
            if (!approvedForBackend) {
              status.textContent = t('settings.accountAdminAddonUnavailable',
                'Das Add-on ist für diesen Backend-Server nicht verfügbar.');
              return Promise.resolve(false);
            }
          }
          return mutateSelected(function(overview) {
            return api.setAccountGrant(
              overview.account.accountId,
              overview.grantsEtag,
              normalizedPermission,
              normalizedBackendId,
              true);
          }, grantMutationErrorText);
        },
        revokeGrant: function(permission, backendId) {
          return mutateSelected(function(overview) {
            return api.setAccountGrant(
              overview.account.accountId,
              overview.grantsEtag,
              permission,
              backendId,
              false);
          }, grantMutationErrorText);
        },
        revokeCredential: function(credentialId) {
          return mutateSelected(function(overview) {
            return api.revokeAccountCredential(overview.account.accountId, credentialId);
          }, credentialMutationErrorText);
        },
        revokeSession: function(sessionId) {
          return mutateSelected(function(overview) {
            return api.revokeAccountSession(overview.account.accountId, sessionId);
          }, sessionMutationErrorText);
        }
      };
    }

    function playbackDevices(account) {
      const deviceApi = global.VdrSuiteDeviceAdminClientApi;
      if (!deviceApi || typeof deviceApi.listPlaybackDevices !== 'function') return null;
      if (state.playbackPanel && state.playbackPanel.accountId === account.accountId &&
          state.playbackPanel.active === account.active)
        return state.playbackPanel.node;
      const panel = {accountId: account.accountId, active: account.active, node: document.createElement('details'), rows: [],
        busy: false, message: ''};
      panel.node.className = 'settings-account-admin-grant-group';
      panel.node.open = false;
      state.playbackPanel = panel;
      const current = () => state.playbackPanel === panel &&
        state.selectedAccountId === panel.accountId && card.isConnected !== false;
      function draw() {
        if (!current()) return;
        const linkedCount = panel.rows.filter(row => row.binding &&
          row.binding.accountId === panel.accountId).length;
        panel.node.replaceChildren(addText(document.createElement('summary'),
          'Gemeinsame Wiedergabehistorie' + (panel.busy ? ' (lädt …)' :
            ' · ' + linkedCount + ' Geräte')));
        appendHint(panel.node, 'Optional: Geräte auswählen, die mit diesem Benutzer synchronisieren sollen. Ohne Auswahl bleibt ihre eigene Historie erhalten.');
        const list = document.createElement('div');
        list.className = 'settings-device-grant-grid';
        const changes = new Map();
        const save = addText(document.createElement('button'), 'Gerätezuordnung speichern');
        save.type = 'button';
        save.disabled = true;
        for (const row of panel.rows) {
          const line = document.createElement('label');
          line.className = 'settings-device-grant-row';
          const input = document.createElement('input');
          input.type = 'checkbox';
          input.value = row.device.deviceId;
          const linked = Boolean(row.binding && row.binding.accountId === panel.accountId);
          input.checked = linked;
          input.disabled = panel.busy || !row.binding || (!account.active && !linked);
          line.appendChild(input);
          line.appendChild(addText(document.createElement('span'),
            (row.device.displayName || row.device.deviceId) +
            (!row.binding ? ' – Zuordnung nicht lesbar' :
              !linked && row.binding.accountId ? ' – anderes Konto (Zuordnung ändern)' : '')));
          input.addEventListener('change', function() {
            if (!current() || input.disabled) return;
            if (input.checked === linked) changes.delete(row.device.deviceId);
            else changes.set(row.device.deviceId, {row, checked: input.checked});
            save.disabled = !changes.size;
          });
          list.appendChild(line);
        }
        panel.node.appendChild(list);
        save.addEventListener('click', async function() {
          if (!current() || panel.busy || !changes.size) return;
          const pending = Array.from(changes.values());
          panel.busy = true;
          panel.message = 'Gerätezuordnung wird gespeichert …';
          draw();
          let failures = 0;
          for (const change of pending) {
            if (!current()) break;
            try {
              await deviceApi.setPlaybackAccount(change.row.device.deviceId,
                change.checked ? panel.accountId : '', change.row.binding.revision);
            } catch (error) { failures++; }
          }
          if (!current()) return;
          panel.busy = false;
          await refresh(pending, failures);
        });
        const controls = document.createElement('div');
        controls.className = 'settings-account-admin-lifecycle';
        controls.setAttribute('style', 'align-items:center');
        save.className = 'settings-device-grant-save';
        controls.appendChild(save);
        const reload = addText(document.createElement('button'), 'Gerätezuordnung aktualisieren');
        reload.type = 'button';
        reload.disabled = panel.busy;
        reload.addEventListener('click', () => refresh());
        reload.className = 'settings-device-secondary';
        controls.appendChild(reload);
        if (panel.message) {
          const message = addText(document.createElement('span'), panel.message);
          message.className = 'settings-account-admin-meta';
          message.setAttribute('role', 'status');
          controls.appendChild(message);
        }
        panel.node.appendChild(controls);
      }
      async function refresh(pending, failures) {
        if (!current() || panel.busy) return;
        panel.busy = true;
        panel.message = 'Geräte werden geladen …';
        draw();
        try {
          const rows = await deviceApi.listPlaybackDevices();
          if (!current()) return;
          panel.rows = rows;
          if (Array.isArray(pending)) {
            const confirmed = pending.every(change => rows.some(row =>
              row.device.deviceId === change.row.device.deviceId && row.binding &&
              row.binding.accountId === (change.checked ? panel.accountId : null)));
            panel.message = !failures && confirmed
              ? 'Änderungen gespeichert und bestätigt.'
              : 'Nicht alle Änderungen bestätigt. Angezeigt wird der aktuelle Serverstand.';
          } else panel.message = rows.length ? '' : 'Keine aktiven gekoppelten Geräte.';
        } catch (error) {
          panel.rows = [];
          panel.message = 'Geräteliste konnte nicht geladen werden. Bitte aktualisieren.';
        } finally { panel.busy = false; draw(); }
      }
      panel.refresh = refresh;
      refresh();
      return panel.node;
    }

    function showSelected() {
      const actions = lifecycleActions();
      if (state.selectedOverview && state.selectedOverview.account)
        actions.playbackPanel = playbackDevices(state.selectedOverview.account);
      renderDetail(detail, state.selectedOverview, actions);
    }

    function refreshSelected(accountId) {
      return api.loadAccount(accountId).then(function(overview) {
        if (state.selectedAccountId !== accountId) return null;
        state.selectedOverview = overview;
        replaceListAccount(overview.account);
        showSelected();
        return overview;
      });
    }

    function mutateSelected(operation, errorFormatter) {
      if (state.mutating || !state.selectedOverview ||
          !state.selectedOverview.account || !state.selectedOverview.accountEtag) {
        return Promise.resolve(false);
      }

      const accountId = state.selectedOverview.account.accountId;
      state.mutating = true;
      showSelected();
      status.textContent = t('settings.accountAdminSaving', 'Änderung wird gespeichert …');

      return Promise.resolve().then(function() {
        return operation(state.selectedOverview);
      }).then(function() {
        return refreshSelected(accountId);
      }).then(function() {
        status.textContent = t('settings.accountAdminSaved', 'Änderung gespeichert.');
        return true;
      }).catch(function(error) {
        return api.loadAccount(accountId).then(function(overview) {
          if (state.selectedAccountId === accountId) {
            state.selectedOverview = overview;
            replaceListAccount(overview.account);
          }
        }).catch(function() {
          return null;
        }).then(function() {
          const formatError = typeof errorFormatter === 'function'
            ? errorFormatter : mutationErrorText;
          status.textContent = formatError(error);
          return false;
        });
      }).finally(function() {
        state.mutating = false;
        if (state.selectedAccountId === accountId && state.selectedOverview) {
          showSelected();
        }
      });
    }

    function selectAccount(accountId) {
      if (state.selectedAccountId !== accountId) { state.grantScope = ''; state.playbackPanel = null; state.openPanels = {}; }
      state.selectedAccountId = accountId;
      state.selectedOverview = null;
      markSelected();
      status.textContent = t('settings.accountAdminLoading', 'Benutzer werden geladen …');
      return api.loadAccount(accountId).then(function(overview) {
        if (state.selectedAccountId !== accountId) return;
        state.selectedOverview = overview;
        showSelected();
        status.textContent = '';
      }).catch(function(error) {
        if (state.selectedAccountId === accountId) {
          state.selectedOverview = null;
          detail.replaceChildren();
          status.textContent = errorText(error);
        }
      });
    }

    function accountButton(account) {
      const button = document.createElement('button');
      button.type = 'button';
      button.className = 'settings-account-admin-account';
      button.dataset.accountId = account.accountId;
      button.appendChild(addText(document.createElement('strong'),
        account.displayName || account.accountId));
      const meta = addText(document.createElement('span'),
        statusText(account));
      meta.className = 'settings-account-admin-meta';
      button.appendChild(meta);
      button.addEventListener('click', function() {
        selectAccount(account.accountId);
      });
      return button;
    }

    function redrawList() {
      list.replaceChildren();
      state.items.slice().sort((a,b) => Number(Boolean(b.active)) - Number(Boolean(a.active))).forEach(function(account) {
        list.appendChild(accountButton(account));
      });
      if (state.nextCursor) {
        const more = addText(document.createElement('button'),
          t('settings.accountAdminLoadMore', 'Weitere Konten laden'));
        more.type = 'button';
        more.addEventListener('click', function() {
          more.disabled = true;
          loadAccounts(true).finally(function() { more.disabled = false; });
        });
        list.appendChild(more);
      }
      markSelected();
    }

    function loadAccounts(append) {
      status.textContent = t('settings.accountAdminLoading', 'Benutzer werden geladen …');
      return api.listAccounts({
        limit: 25,
        cursor: append ? state.nextCursor : ''
      }).then(function(result) {
        const incoming = result && Array.isArray(result.items) ? result.items : [];
        state.items = append ? state.items.concat(incoming) : incoming;
        state.nextCursor = result && result.page && result.page.hasMore
          ? (result.page.nextCursor || '') : '';
        redrawList();
        if (!state.items.length) {
          detail.replaceChildren();
          status.textContent = t('settings.accountAdminNoAccounts',
            'Keine Human Accounts sichtbar.');
          return;
        }
        status.textContent = '';
        if (!state.selectedAccountId) {
          return selectAccount((state.items.find(account => account.active) || state.items[0]).accountId);
        }
      }).catch(function(error) {
        list.replaceChildren();
        detail.replaceChildren();
        status.textContent = errorText(error);
      });
    }

    const loadBackends = typeof api.listBackends === 'function'
      ? Promise.resolve().then(function() {
          return api.listBackends();
        }).then(function(items) {
          state.backends = Array.isArray(items) ? items : [];
        }).catch(function() {
          state.backends = [];
        })
      : Promise.resolve();

    return loadBackends
      .then(function() { return loadAccounts(false); })
      .then(function() { return card; });
  }

  global.VdrSuiteAccountAdminSettings = Object.freeze({render: render});
})(window);
