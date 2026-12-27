'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');

const script = fs.readFileSync('web/frontend/settings-addons.js', 'utf8');

function harness(reply, restored, initialSources, sourceReadFailure) {
  const requests = [];
  const elements = [];
  function element(tag) {
    const obj = {
      tag, isConnected: true, textContent: '', disabled: false, children: [], handlers: {},
      appendChild(child) { this.children.push(child); return child; },
      replaceChildren(...children) { this.children = children; },
      setAttribute() {},
      addEventListener(event, handler) { this.handlers[event] = handler; }
    };
    elements.push(obj);
    return obj;
  }
  const sourceStore = initialSources || {
    backendId: 'default', videoRoot: '/srv/vdr/video.00',
    revision: '1234567890abcdef',
    sources: [{path: '/srv/video/Filme', name: 'Filme'}]
  };
  const window = {
    document: {createElement: element},
    crypto: {getRandomValues(bytes) { bytes.fill(0x4a); return bytes; }},
    VdrSuiteBrowserSession: {
      restore() { restored.count++; return Promise.resolve(); },
      csrfHeaders() { return {'X-CSRF-Token': 'test-token'}; }
    },
    confirm() { return true; },
    fetch(url, options) {
      requests.push({url, options});
      if (url.startsWith('/api/v1/addons/rectools/sources')) {
        if (options.method === 'POST') {
          assert.equal(url, '/api/v1/addons/rectools/sources');
          assert.equal(options.credentials, 'same-origin');
          assert.equal(options.headers['X-CSRF-Token'], 'test-token');
          const body = JSON.parse(options.body);
          assert.equal(body.backendId, sourceStore.backendId);
          assert.equal(body.revision, sourceStore.revision);
          if (body.videoRoot !== undefined) {
            assert.equal(sourceStore.videoRoot, '',
              'only a missing initial video root can be supplied');
            sourceStore.videoRoot = decodeURIComponent(body.videoRoot);
          }
          sourceStore.sources = decodeURIComponent(body.entries)
            .split('\n').map(function (line) {
              const [path, name] = line.split('\t');
              return {path, name};
            });
          sourceStore.revision = '1234567890abcdf0';
          sourceStore.initialSetup = false;
        } else {
          assert.equal(url,
            '/api/v1/addons/rectools/sources?backendId=default');
          const failure = sourceReadFailure && sourceReadFailure();
          if (failure) return Promise.resolve(failure);
        }
        return Promise.resolve(response(200, sourceStore));
      }
      return Promise.resolve(reply(url, options));
    }
  };
  vm.runInNewContext(script, {window});
  const parent = element('section');
  return {window, parent, elements, requests, sourceStore};
}

function response(status, body) {
  return {
    ok: status >= 200 && status < 300,
    status,
    text() { return Promise.resolve(JSON.stringify(body)); }
  };
}

async function flush() {
  for (let i = 0; i < 8; i++) await Promise.resolve();
  await new Promise(resolve => setImmediate(resolve));
}

async function test() {
  const restored = {count: 0};
  let desired = false, revision = 0;
  const h = harness((url, options) => {
    if (options.method === 'POST') {
      assert.equal(url, '/api/v1/addons/rectools/activation');
      assert.equal(options.credentials, 'same-origin');
      assert.equal(options.headers['X-CSRF-Token'], 'test-token');
      assert.match(options.headers['X-Correlation-ID'],
        /^addon-activation-[0-9a-f]{24}$/);
      const body = JSON.parse(options.body);
      assert.equal(body.backendId, 'default');
      assert.equal(body.expectedRevision, revision);
      desired = body.desiredEnabled;
      revision++;
    } else {
      assert.equal(url, '/api/v1/addons/rectools/activation?backendId=default');
    }
    return response(200, {backendId: 'default', desiredEnabled: desired,
      revision, providerVerified: true, agentReady: true,
      activationBoundToProvider: desired});
  }, restored);
  h.sourceStore.sources[0].access = {uid: 123, gid: 124, available: true,
    read: true, traverse: true, write: false, mount: 'ro'};
  h.sourceStore.targetAccess = {uid: 123, gid: 124, available: true,
    read: true, traverse: true, write: true, mount: 'rw'};
  const activationEvents = [];
  h.window.CustomEvent = class {
    constructor(type, options) { this.type = type; this.detail = options.detail; }
  };
  h.window.dispatchEvent = event => activationEvents.push(event);
  h.window.VdrSuiteAddonSettings.render(h.parent, 'default');
  await flush();
  assert.ok(h.elements.some(e =>
    e.textContent === 'Media Tools deaktiviert'));
  assert(h.elements.some(e => e.textContent.includes('Mount im Agenten schreibgeschützt') &&
    e.textContent.includes('Löschen hier nicht möglich') && e.textContent.includes('UID 123')));
  assert(h.elements.some(e => e.textContent.includes('Mount im Agenten beschreibbar') &&
    e.textContent.includes('Schreiben ✓')));
  const toggle = h.elements.find(e => e.textContent === 'Aktivieren');
  assert.ok(toggle && !toggle.disabled, 'enabled admin activation control');
  assert.equal(h.parent.children[0].hidden, false, 'authorized admin card visible');
  toggle.handlers.click();
  await flush();
  assert.equal(h.requests.filter(r => r.options.method === 'POST').length, 1);
  assert.equal(desired, true);
  assert.equal(toggle.textContent, 'Deaktivieren');
  toggle.handlers.click();
  await flush();
  assert.equal(h.requests.filter(r => r.options.method === 'POST').length, 2,
    'both admin switch directions use authenticated POST');
  assert.equal(desired, false);
  assert.equal(toggle.textContent, 'Aktivieren');
  assert.equal(revision, 2);
  assert.equal(activationEvents.length, 2,
    'both activation changes notify the Home owner exactly once');
  assert(activationEvents.every(e =>
    e.type === 'vdr-suite:media-tools-activation-changed' &&
    e.detail.backendId === 'default'));
  assert.ok(restored.count >= 5, 'session restored for both POSTs and readbacks');

  const installed = harness(() => response(200, {
    backendId: 'default', desiredEnabled: true, activatedByInstall: true,
    providerVerified: true, agentReady: true,
    activationBoundToProvider: true, revision: 0
  }), {count: 0});
  installed.window.VdrSuiteAddonSettings.render(installed.parent, 'default');
  await flush();
  assert.ok(installed.elements.some(e =>
    e.textContent === 'Media Tools aktiviert und betriebsbereit'));
  assert.ok(installed.elements.some(e => e.textContent === 'Deaktivieren'));
  assert.ok(!h.elements.some(e => e.textContent === 'Installieren' ||
    e.textContent === 'Deinstallieren'),
    'UI must not present nonfunctional or privileged package actions');

  // Package state is separate from a temporarily unavailable Agent.
  // Only a positively observed missing payload gets "nicht installiert".
  const absent = harness(() => response(200, {
    backendId: 'default', desiredEnabled: false, revision: 0,
    providerVerified: false, agentReady: false,
    installationState: 'absent'
  }), {count: 0});
  absent.window.VdrSuiteAddonSettings.render(absent.parent, 'default');
  await flush();
  assert.ok(absent.elements.some(e =>
    e.textContent === 'Media Tools nicht installiert'));
  assert.equal(absent.elements.find(e =>
    e.textContent === 'Aktivieren').hidden, true);
  assert.equal(absent.elements.find(e =>
    e.className === 'settings-media-import-source-editor').hidden, true);
  assert.equal(absent.requests.filter(r =>
    r.url.startsWith('/api/v1/addons/rectools/sources')).length, 0,
    'no configuration request when installed files are confirmed absent');
  const unknownInstall = harness(() => response(200, {
    backendId: 'default', desiredEnabled: false, revision: 0,
    installationState: 'unknown', agentReady: false, providerVerified: false
  }), {count: 0});
  unknownInstall.window.VdrSuiteAddonSettings.render(unknownInstall.parent, 'default');
  await flush();
  assert.equal(unknownInstall.elements.find(e =>
    e.textContent === 'Aktivieren').hidden, false,
    'unknown / remote / disconnected is not the same as not installed');

  const refused = harness((_url, options) => options.method === 'POST'
    ? response(409, {error: 'provider_not_eligible'})
    : response(200, {backendId: 'default', desiredEnabled: false,
        providerVerified: true, agentReady: true, revision: 0}),
  {count: 0});
  refused.window.VdrSuiteAddonSettings.render(refused.parent, 'default');
  await flush();
  refused.elements.find(e => e.textContent === 'Aktivieren').handlers.click();
  await flush();
  const refusedStatus = refused.elements.find(e => e.tag === 'p' &&
    e.textContent.includes('provider_not_eligible'));
  assert.ok(refusedStatus, 'server rejection remains visible after readback');
  assert.equal(refused.parent.children[0].hidden, false);
  assert.equal(refused.requests.filter(r => r.options.method === 'POST').length, 1);

  // A flat 403 from the Core activation service must remain visible without
  // hiding the verified administrator's entire settings panel.
  const denied = harness((_url, options) => options.method === 'POST'
    ? response(403, {error: 'activation_denied'})
    : response(200, {backendId: 'default', desiredEnabled: true,
        providerVerified: true, agentReady: true,
        activationBoundToProvider: true, revision: 3}),
  {count: 0});
  denied.window.VdrSuiteAddonSettings.render(denied.parent, 'default');
  await flush();
  denied.elements.find(e => e.textContent === 'Deaktivieren').handlers.click();
  await flush();
  assert.equal(denied.parent.children[0].hidden, false);
  assert.ok(denied.elements.some(e => e.textContent.includes(
    'Änderung abgelehnt: activation_denied (403)')));
  assert.equal(denied.requests.filter(r => r.options.method === 'POST').length, 1);

  // An offline Agent must not disable the administrator's enable button.
  const unverified = harness(() => response(200, {
    backendId: 'default', desiredEnabled: false, revision: 0,
    providerVerified: false, agentReady: false
  }), {count: 0});
  unverified.window.VdrSuiteAddonSettings.render(unverified.parent, 'default');
  await flush();
  assert.ok(unverified.elements.some(e =>
    e.textContent === 'Media Tools deaktiviert'));
  const disabledEnable = unverified.elements.find(e => e.textContent === 'Aktivieren');
  assert.ok(disabledEnable && !disabledEnable.disabled);
  assert.equal(unverified.requests.filter(r => r.options.method === 'POST').length, 0);
  assert.equal(unverified.requests.filter(r =>
    r.url.startsWith('/api/v1/addons/rectools/sources')).length, 1,
    'administrator may inspect configured roots while Agent is offline');

  // A stale, already-enabled activation MUST be renewable without first
  // disabling the addon. That disables operation access unnecessarily and
  // destroys the current intent/provider binding before the new admin CAS.
  let bindingCurrent = false;
  let bindingRevision = 3;
  const staleBinding = harness((url, options) => {
    if (options.method === 'POST') {
      assert.equal(url, '/api/v1/addons/rectools/activation');
      assert.equal(options.credentials, 'same-origin');
      assert.equal(options.headers['X-CSRF-Token'], 'test-token');
      assert.match(options.headers['X-Correlation-ID'],
        /^addon-activation-[0-9a-f]{24}$/);
      assert.deepEqual(JSON.parse(options.body), {
        backendId: 'default', desiredEnabled: true,
        expectedRevision: bindingRevision
      }, 'renewal may only repost enabled=true at the current revision');
      bindingCurrent = true;
      bindingRevision += 1;
    }
    return response(200, {
      backendId: 'default', desiredEnabled: true,
      revision: bindingRevision,
      providerVerified: true, agentReady: true,
      activationBoundToProvider: bindingCurrent
    });
  }, {count: 0});
  staleBinding.window.VdrSuiteAddonSettings.render(staleBinding.parent, 'default');
  await flush();
  assert.ok(staleBinding.elements.some(e =>
    e.textContent === 'Media Tools aktiviert; Agent-Freigabe ist veraltet'));
  const renew = staleBinding.elements.find(e =>
    e.textContent === 'Agent-Freigabe erneuern');
  assert(renew && !renew.disabled && !renew.hidden);
  assert.equal(staleBinding.requests.filter(r =>
    r.options.method === 'POST').length, 0,
    'status reload must NEVER automatically reactivate');
  renew.handlers.click();
  await flush();
  assert.equal(staleBinding.requests.filter(r =>
    r.options.method === 'POST').length, 1);
  assert.equal(bindingRevision, 4);
  assert.equal(bindingCurrent, true);
  assert.equal(renew.hidden, true);
  assert.ok(staleBinding.elements.some(e =>
    e.textContent === 'Media Tools aktiviert und betriebsbereit'));
  assert.ok(staleBinding.elements.some(e => e.textContent === 'Deaktivieren'));

  // Without a verified provider, a saved enable is a read-only preference;
  // no shortcut to an unbound/persisted activation may be presented.

  const agentOffline = harness(() => response(200, {
    backendId: 'default', desiredEnabled: false, revision: 0,
    providerVerified: true, agentReady: false, activationBoundToProvider: false
  }), {count: 0});
  agentOffline.window.VdrSuiteAddonSettings.render(agentOffline.parent, 'default');
  await flush();
  assert.ok(!agentOffline.elements.find(e => e.textContent === 'Aktivieren').disabled);

  // A stale desired-enable must never be labelled an installed or usable
  // add-on; disabling it remains permitted even after trust is lost.
  const stale = harness(() => response(200, {
    backendId: 'default', desiredEnabled: true, revision: 2,
    providerVerified: false, agentReady: false
  }), {count: 0});
  stale.window.VdrSuiteAddonSettings.render(stale.parent, 'default');
  await flush();
  assert.ok(stale.elements.some(e =>
    e.textContent === 'Media Tools aktiviert; Worker-Installation nicht bestätigt'));
  assert.ok(!stale.elements.find(e => e.textContent === 'Deaktivieren').disabled);
  assert.ok(stale.elements.find(e =>
    e.textContent === 'Agent-Freigabe erneuern').hidden);
  assert.equal(stale.requests.filter(r =>
    r.options.method === 'POST').length, 0);

  const enabledOffline = harness(() => response(200, {
    backendId: 'default', desiredEnabled: true, revision: 1,
    providerVerified: true, agentReady: false, activationBoundToProvider: false
  }), {count: 0});
  enabledOffline.window.VdrSuiteAddonSettings.render(enabledOffline.parent, 'default');
  await flush();
  assert.ok(enabledOffline.elements.some(e =>
    e.textContent === 'Media Tools aktiviert; Backend-Agent nicht betriebsbereit'));
  assert.ok(!enabledOffline.elements.find(e => e.textContent === 'Deaktivieren').disabled);

  const capabilityMissing = harness(() => response(200, {
    backendId: 'default', desiredEnabled: true, revision: 1,
    providerVerified: true, agentReady: false, activationBoundToProvider: false,
    agentReadinessReason: 'import_capability_missing'
  }), {count: 0}, {
    backendId: 'default', videoRoot: '/data/tv',
    revision: 'cbf29ce484222325', sources: [], initialSetup: true
  });
  capabilityMissing.window.VdrSuiteAddonSettings.render(capabilityMissing.parent, 'default');
  await flush();
  assert.ok(capabilityMissing.elements.some(e =>
    e.textContent.includes('Agent meldet keine Import-Fähigkeit')));
  assert.ok(capabilityMissing.elements.some(e =>
    e.textContent.includes('Noch keine Importverzeichnisse eingerichtet')));
  assert.ok(!capabilityMissing.elements.find(e => e.textContent === 'Deaktivieren').disabled);

  const leaseExpired = harness(() => response(200, {
    backendId: 'default', desiredEnabled: true, revision: 1,
    providerVerified: true, agentReady: false, activationBoundToProvider: false,
    agentReadinessReason: 'agent_lease_expired'
  }), {count: 0});
  leaseExpired.window.VdrSuiteAddonSettings.render(leaseExpired.parent, 'default');
  await flush();
  assert.ok(leaseExpired.elements.some(e =>
    e.textContent.includes('Backend-Agent hat keine aktuelle Verbindung')));

  // MT.UX2: actual administrator save, no generated shell command.
  const managed = harness(() => response(200, {
    backendId: 'default', desiredEnabled: false, revision: 0,
    providerVerified: true, agentReady: true
  }), {count: 0});
  const handlers = {};
  managed.window.MutationObserver = class { observe() {} };
  managed.window.VdrSuiteClientApi = {createClientLiveUpdateSource: () => ({
    addEventListener(name, fn) { handlers[name] = fn; }
  })};
  managed.window.VdrSuiteAddonSettings.render(managed.parent, 'default');
  await flush();
  const editor = managed.elements.find(e =>
    e.className === 'settings-media-import-source-editor');
  const rows = managed.elements.find(e =>
    e.className === 'settings-media-import-source-list');
  const add = managed.elements.find(e =>
    e.textContent === '+ Importordner hinzufügen');
  const save = managed.elements.find(e => e.textContent === 'Speichern');
  assert(editor && rows && add && save && !editor.hidden);
  assert.equal(rows.children.length, 1);
  assert.equal(rows.children[0].children[0].children[0].value,
    '/srv/video/Filme');
  const draft = rows.children[0].children[0].children[0];
  draft.value = '/srv/unsaved';
  const count = managed.requests.length;
  const signal = backendId => handlers.update({data: JSON.stringify({
    backendId, changedDomains: ['mediaImportSources']
  })});
  signal('other');
  assert.equal(managed.requests.length, count);
  managed.sourceStore.targetAccess = {uid: 456, gid: 11, available: true,
    read: true, traverse: true, write: false, mount: 'ro'};
  signal('default');
  await flush();
  assert(managed.elements.some(e => e.textContent.includes('UID 456')));
  assert.equal(rows.children[0].children[0].children[0].value, '/srv/unsaved');
  draft.value = '/srv/video/Filme';
  add.handlers.click();
  assert.equal(rows.children.length, 2);
  rows.children[1].children[0].children[0].value = '/srv/video/Serien';
  rows.children[1].children[0].children[0].handlers.input();
  rows.children[1].children[1].children[0].value = 'Serien';
  rows.children[1].children[1].children[0].handlers.input();
  const setDefault = rows.children[1].children.find(e =>
    e.textContent === 'Als Standard festlegen');
  setDefault.handlers.click();
  assert.equal(rows.children[0].children[0].children[0].value,
    '/srv/video/Serien');
  save.handlers.click();
  await flush();
  assert.equal(managed.requests.filter(r =>
    r.url === '/api/v1/addons/rectools/sources' &&
    r.options.method === 'POST').length, 1);
  assert.deepEqual(managed.sourceStore.sources, [
    {path: '/srv/video/Serien', name: 'Serien'},
    {path: '/srv/video/Filme', name: 'Filme'}
  ]);
  assert(managed.elements.some(e =>
    e.textContent.includes('Gespeichert. Die Suite prüft den Zugriff automatisch.') &&
    e.textContent.includes('„Aktivieren“')));
  assert(!managed.elements.some(e => e.textContent.startsWith('Gespeichert.') &&
    e.textContent.includes('Verzeichnis scannen')),
    'disabled Media Tools must not recommend scanning');
  assert(!save.disabled, 'disabled Media Tools must still permit source setup');
  assert.equal(managed.requests.filter(r => r.url === '/api/v1/addons/rectools/activation' &&
    r.options.method === 'POST').length, 0, 'saving sources does not activate the addon');
  assert(!managed.elements.some(e => e.type === 'checkbox' &&
    rows.children.some(row => row.children.some(label => label.children.includes(e)))));
  const sent = managed.requests.find(r => r.url === '/api/v1/addons/rectools/sources' &&
    r.options.method === 'POST');
  assert.equal(decodeURIComponent(JSON.parse(sent.options.body).entries),
    '/srv/video/Serien\tSerien\n/srv/video/Filme\tFilme');

  // Remove one existing entry; save again without restarting the Agent.
  rows.children[1].children.find(e =>
    e.textContent === 'Entfernen').handlers.click();
  save.handlers.click();
  await flush();
  assert.equal(managed.sourceStore.sources.length, 1);
  assert.equal(managed.sourceStore.sources[0].path, '/srv/video/Serien');

  // Invalid paths never produce a mutation, even with a valid admin session.
  add.handlers.click();
  rows.children[1].children[0].children[0].value = '/srv/video/Serien/sub';
  rows.children[1].children[0].children[0].handlers.input();
  rows.children[1].children[1].children[0].value = 'Unsicher';
  rows.children[1].children[1].children[0].handlers.input();
  const beforeInvalid = managed.requests.filter(r =>
    r.url === '/api/v1/addons/rectools/sources').length;
  save.handlers.click();
  await flush();
  assert.equal(managed.requests.filter(r =>
    r.url === '/api/v1/addons/rectools/sources').length, beforeInvalid,
    'overlapping roots must never be sent to the server');
  assert(!managed.elements.some(e => e.tag === 'pre'),
    'no generated shell command belongs in the settings UX');

  // Legacy conflicting configuration: warning immediately, red field,
  // disabled save and no invalid request, then recover without reload.
  for (const [path, reason] of [
    ['/data/video/Filme', 'Das Importverzeichnis liegt innerhalb des VDR-Aufnahmeverzeichnisses.'],
    ['/data/video', 'Das Importverzeichnis ist identisch mit dem VDR-Aufnahmeverzeichnis.'],
    ['/data', 'Das VDR-Aufnahmeverzeichnis liegt innerhalb des Importverzeichnisses.']
  ]) {
    const legacy = harness(() => response(200, {
      backendId: 'default', desiredEnabled: true, revision: 1
    }), {count: 0}, {
      backendId: 'default', videoRoot: '/data/video',
      revision: '1234567890abcdef', sources: [{path, name: 'Filme'}]
    });
    legacy.window.VdrSuiteAddonSettings.render(legacy.parent, 'default');
    await flush();
    const warning = legacy.elements.find(e => e.className === 'settings-media-import-warning');
    const input = legacy.elements.find(e => e.className === 'settings-media-import-invalid');
    const save = legacy.elements.find(e => e.textContent === 'Speichern');
    assert(warning && !warning.hidden && input && save.disabled);
    assert.equal(warning.children[0].textContent, '⚠ Ungültiges Importverzeichnis');
    assert.equal(warning.children[1].children[0].textContent, reason);
    assert.equal(warning.children[1].children[2].textContent, '/data/Filme');
    save.handlers.click();
    await flush();
    assert.equal(legacy.requests.filter(r => r.options.method === 'POST').length, 0);
    input.value = '/data/Filme';
    input.handlers.input();
    assert(warning.hidden && !save.disabled);
    assert.equal(input.className, '');
    save.handlers.click();
    await flush();
    assert.equal(legacy.sourceStore.sources[0].path, '/data/Filme');
  }

  // MLD first installation: no root-owned source TSV yet. A successful
  // authenticated GET returns an empty editor with the trusted VDR video root.
  // Creating the very first source uses the same CSRF-protected POST contract.
  const firstStore = {
    backendId: 'default', videoRoot: '/data/tv',
    revision: 'cbf29ce484222325', sources: [], initialSetup: true
  };
  const first = harness(() => response(200, {
    backendId: 'default', desiredEnabled: false, revision: 0,
    providerVerified: false, agentReady: false
  }), {count: 0}, firstStore);
  first.window.VdrSuiteAddonSettings.render(first.parent, 'default');
  await flush();
  const firstEditor = first.elements.find(e =>
    e.className === 'settings-media-import-source-editor');
  const firstList = first.elements.find(e =>
    e.className === 'settings-media-import-source-list');
  const firstAdd = first.elements.find(e =>
    e.textContent === '+ Importordner hinzufügen');
  const firstSave = first.elements.find(e => e.textContent === 'Speichern');
  assert(firstEditor && !firstEditor.hidden && firstList);
  const setupHelp = first.elements.find(e =>
    e.className === 'settings-media-import-setup-help');
  assert(setupHelp && setupHelp.open === true, 'first-run guidance is expanded');
  assert(setupHelp.children[1].children.some(e =>
    e.textContent.includes('/data/mp4') && e.textContent.includes('/data/mkv')));
  assert(setupHelp.children[1].children.some(e =>
    e.textContent.includes('Hostname oder IP-Adresse sind nicht erforderlich')));
  assert.equal(firstList.children.length, 0);
  assert(firstAdd && !firstAdd.disabled);
  assert(firstSave && firstSave.disabled, 'empty source rows cannot be saved');
  firstAdd.handlers.click();
  firstList.children[0].children[0].children[0].value = '/data/import';
  firstList.children[0].children[0].children[0].handlers.input();
  firstList.children[0].children[1].children[0].value = 'Import';
  firstList.children[0].children[1].children[0].handlers.input();
  assert.equal(firstSave.disabled, false);
  firstSave.handlers.click();
  await flush();
  assert.equal(firstStore.initialSetup, false);
  assert.deepEqual(firstStore.sources, [{path: '/data/import', name: 'Import'}]);
  assert(first.elements.some(e => e.textContent.includes('Gespeichert.') &&
    e.textContent.includes('„Aktivieren“')));
  assert(!first.elements.some(e => e.textContent.startsWith('Gespeichert.') &&
    e.textContent.includes('Verzeichnis scannen')));
  first.elements.find(e => e.textContent === 'Status aktualisieren').handlers.click();
  await flush();
  assert.equal(setupHelp.open, false, 'configured sources keep guidance compact');

  // Use the actual, current activation snapshot, not an earlier desired
  // state or the fact that source saving succeeded.
  for (const [activation, hint] of [
    [{desiredEnabled: true, providerVerified: true, agentReady: true,
      activationBoundToProvider: true}, 'Verzeichnis scannen'],
    [{desiredEnabled: true, providerVerified: true, agentReady: false,
      activationBoundToProvider: false}, 'Betriebsbereitschaft'],
    [{desiredEnabled: true, providerVerified: true, agentReady: true,
      activationBoundToProvider: false}, 'Betriebsbereitschaft'],
    [{desiredEnabled: true, providerVerified: false, agentReady: true,
      activationBoundToProvider: true}, 'Betriebsbereitschaft']
  ]) {
    const view = harness(() => response(200, {
      backendId: 'default', revision: 1, installationState: 'present', ...activation
    }), {count: 0});
    view.window.VdrSuiteAddonSettings.render(view.parent, 'default');
    await flush();
    const save = view.elements.find(e => e.textContent === 'Speichern');
    assert(!save.disabled);
    save.handlers.click();
    await flush();
    const message = view.elements.find(e => e.textContent.startsWith('Gespeichert.'));
    assert(message && message.textContent.includes(hint));
    assert.equal(message.textContent.includes('Verzeichnis scannen'),
      hint === 'Verzeichnis scannen');
    assert.equal(view.requests.filter(r => r.options.method === 'POST').length, 1);
  }

  // Absence of a trustworthy VDR video root must stay visible to admin.
  // Never silently substitute the Ubuntu default or a browser-defined root.
  const noVideoRoot = harness(() => response(200, {
    backendId: 'default', desiredEnabled: false, revision: 0
  }), {count: 0}, {
    backendId: 'default', videoRoot: '',
    revision: 'cbf29ce484222325', sources: [], initialSetup: true
  });
  noVideoRoot.window.VdrSuiteAddonSettings.render(noVideoRoot.parent, 'default');
  await flush();
  assert.equal(noVideoRoot.elements.find(e =>
    e.className === 'settings-media-import-source-editor').hidden, false);
  const manualTarget = noVideoRoot.elements.find(e =>
    e.textContent === 'VDR-Aufnahmeverzeichnis (einmalig)');
  const manualSave = noVideoRoot.elements.find(e =>
    e.textContent === 'Speichern');
  const manualAdd = noVideoRoot.elements.find(e =>
    e.textContent === '+ Importordner hinzufügen');
  const manualRows = noVideoRoot.elements.find(e =>
    e.className === 'settings-media-import-source-list');
  assert(manualTarget && !manualTarget.hidden && manualSave.disabled);
  assert.equal(manualTarget.className, 'settings-media-import-source-row',
    'first VDR recording root entry uses import folder styling');
  assert(noVideoRoot.elements.some(e =>
    e.textContent.includes('VDR-Aufnahmeverzeichnis konnte nicht automatisch ermittelt')));
  manualAdd.handlers.click();
  manualRows.children[0].children[0].children[0].value = '/data/video/Filme';
  manualRows.children[0].children[0].children[0].handlers.input();
  manualRows.children[0].children[1].children[0].value = 'Filme';
  manualRows.children[0].children[1].children[0].handlers.input();
  assert(manualSave.disabled, 'missing VDR root not silently guessed');
  manualTarget.children[0].value = '/data/tv';
  manualTarget.children[0].handlers.input();
  assert(!manualSave.disabled, 'explicit VDR target enables initial save');
  manualSave.handlers.click();
  await flush();
  assert.equal(noVideoRoot.sourceStore.videoRoot, '/data/tv');
  assert.deepEqual(noVideoRoot.sourceStore.sources,
    [{path: '/data/video/Filme', name: 'Filme'}]);
  assert.equal(manualTarget.hidden, true,
    'destination cannot be edited after initial save');
  assert(noVideoRoot.requests.some(r => r.options.method === 'POST' &&
    JSON.parse(r.options.body).videoRoot === '%2Fdata%2Ftv'));
  assert(noVideoRoot.elements.some(e => e.tag === 'code' && e.textContent === '/data/tv'));

  // A failed initial GET must not masquerade as an editable first-run
  // form. Existing status refresh recovers without page reload or new grants.
  let failRead = true;
  const recovery = harness(() => response(200, {
    backendId: 'default', desiredEnabled: false, revision: 0
  }), {count: 0}, {
    backendId: 'default', videoRoot: '', revision: 'cbf29ce484222325',
    sources: [], initialSetup: true
  }, () => failRead ? response(503, {error: 'sources_unavailable'}) : null);
  recovery.window.VdrSuiteAddonSettings.render(recovery.parent, 'default');
  await flush();
  const recoveryTarget = recovery.elements.find(e =>
    e.textContent === 'VDR-Aufnahmeverzeichnis (einmalig)');
  const recoveryAdd = recovery.elements.find(e =>
    e.textContent === '+ Importordner hinzufügen');
  assert(recoveryTarget.hidden && recoveryAdd.disabled);
  assert(recovery.elements.some(e => e.textContent.includes('HTTP 503, sources_unavailable')));
  failRead = false;
  recovery.elements.find(e => e.textContent === 'Status aktualisieren').handlers.click();
  await flush();
  assert(!recoveryTarget.hidden && !recoveryAdd.disabled,
    'first source configuration is available after successful read');
  recoveryTarget.children[0].value = '/data/tv';
  recoveryTarget.children[0].handlers.input();
  failRead = true;
  recovery.elements.find(e => e.textContent === 'Status aktualisieren').handlers.click();
  await flush();
  assert(!recoveryTarget.hidden && !recoveryAdd.disabled);
  assert.equal(recoveryTarget.children[0].value, '/data/tv');
  assert(recovery.elements.some(e => e.textContent.includes('Zuletzt geladene Einstellungen')));
  const css = fs.readFileSync('web/frontend/style.css','utf8');
  assert(/\.settings-media-import-source-row\[hidden\][^{]*\{\s*display:\s*none\s*!important/.test(css),
    'grid layout must not override the HTML hidden attribute');

  // Empty source arrays are valid ONLY with the explicit first-run marker.
  const invalidEmpty = harness(() => response(200, {
    backendId: 'default', desiredEnabled: false, revision: 0
  }), {count: 0}, {
    backendId: 'default', videoRoot: '/data/tv',
    revision: 'cbf29ce484222325', sources: []
  });
  invalidEmpty.window.VdrSuiteAddonSettings.render(invalidEmpty.parent, 'default');
  await flush();
  assert.equal(invalidEmpty.elements.find(e =>
    e.textContent === 'Speichern').disabled, true);

  const forbidden = harness(() => response(403, {error: 'forbidden'}), {count: 0});
  forbidden.window.VdrSuiteAddonSettings.render(forbidden.parent, 'default');
  await flush();
  const protectedToggle = forbidden.elements.find(e => e.textContent === 'Aktivieren');
  assert.ok(protectedToggle && protectedToggle.disabled, 'unauthorized controls disabled');
  assert.equal(forbidden.parent.children[0].hidden, true,
    'admin-only card must be hidden on HTTP 403');
  assert.equal(forbidden.requests.length, 1);

  // An unavailable admin API cannot reveal the source draft even though
  // the existing card may still show a read-only error message.
  const unavailable = harness(() => response(503, {error: 'unavailable'}),
    {count: 0});
  unavailable.window.VdrSuiteAddonSettings.render(unavailable.parent, 'default');
  await flush();
  const unavailableDraft = unavailable.elements.find(e =>
    e.className === 'settings-media-import-source-editor');
  assert.ok(unavailableDraft && unavailableDraft.hidden,
    'source editor must not appear before a successful protected admin GET');

  const loggedOut = harness(() => response(401, {error: 'unauthorized'}), {count: 0});
  loggedOut.window.VdrSuiteAddonSettings.render(loggedOut.parent, 'default');
  await flush();
  assert.equal(loggedOut.parent.children[0].hidden, true,
    'admin-only card must be hidden on HTTP 401');

  const invalid = harness(() => {throw Error('must not request');}, {count: 0});
  invalid.window.VdrSuiteAddonSettings.render(invalid.parent, '../bad');
  assert.equal(invalid.requests.length, 0);
  assert.equal(invalid.parent.children[0].hidden, false,
    'invalid backend keeps harmless configuration guidance visible');
  console.log('MEDIA_TOOLS_ADMIN_SETTINGS=PASS');
}
test().catch(error => {console.error(error);process.exitCode = 1;});
