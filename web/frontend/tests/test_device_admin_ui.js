'use strict';
const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const root = path.join(__dirname, '..');
const adapter = fs.readFileSync(path.join(root, 'api/device-admin-client-api.js'), 'utf8');
const ui = fs.readFileSync(path.join(root, 'settings-device-admin.js'), 'utf8');
const shell = fs.readFileSync(path.join(root, 'index.html'), 'utf8');
const app = fs.readFileSync(path.join(root, 'app.js'), 'utf8');
assert(!ui.includes('.innerHTML'), 'Device identifiers are never HTML');
assert(!adapter.includes('credentialSecret'));
assert(shell.includes('api/device-admin-client-api.js'));
assert(shell.includes('settings-device-admin.js'));
assert(app.includes('deviceAdminSettings.render(panel)'));
assert(app.includes('window.VdrSuiteDeviceAdminSettings'));

class Element {
  constructor(tag) {
    this.tagName = tag.toUpperCase();
    this.children = [];
    this.listeners = {};
    this.attributes = {};
    this.dataset = {};
    this.className = '';
    this.textContent = '';
    this.value = '';
    this.disabled = false;
    this.type = '';
    this.checked = false;
    this.isConnected = true;
  }
  appendChild(item) {
    this.children.push(item);
    if (this.tagName === 'SELECT' && this.children.length === 1)
      this.value = item.value;
    return item;
  }
  replaceChildren(...items) { this.children = items; }
  setAttribute(key, val) { this.attributes[key] = val; }
  addEventListener(key, fn) { this.listeners[key] = fn; }
  get options() { return this.children; }
  click() { if (this.listeners.click) return this.listeners.click(); }
  querySelectorAll(query) {
    const all = [];
    function visit(node) {
      node.children.forEach(child => {
        if (query === 'button[data-device-id]' &&
            child.tagName === 'BUTTON' && child.dataset.deviceId) all.push(child);
        visit(child);
      });
    }
    visit(this);
    return all;
  }
}
function descendants(node) {
  const values = [node];
  for (const child of node.children) values.push(...descendants(child));
  return values;
}
function named(node, tag, label) {
  return descendants(node).find(x =>
    x.tagName === tag.toUpperCase() && x.textContent === label);
}
async function settle() {
  for (let i = 0; i < 4; i++) await Promise.resolve();
  await new Promise(setImmediate);
}

async function run() {
  const calls = [];
  let revision = 1;
  let rejectStale = false;
  let binding = {deviceId:'device_a', accountId:null, revision:0};
  let conflictBinding = false;
  let grantItems = [{permission:'channels.view', backendId:'default'}];
  let confirmations = 0;
  let restores = 0;
  const pendingId = 'dpr_' + 'a'.repeat(32);
  const pendingOther = 'dpr_' + 'b'.repeat(32);
  let pendingItems = [{
    pairingRequestId: pendingId, status: 'pending', expiresAt: '2026-10-25T06:15:00Z',
    client: {displayName: 'Samsung TV Wohnzimmer', clientKind: 'tizen', appVersion: 'S3'}
  }];
  let approveConfirmed = false;
  let now = Date.parse('2026-10-25T06:00:00Z');
  const decidedPairings = new Map();
  let deviceItems = [
    {deviceId: 'device_a', actorId: 'actor_a',
      displayName: 'Hisense Wohnzimmer', active: true, revoked: false},
    {deviceId: 'device_revoked', actorId: 'actor_revoked',
      displayName: 'Altes TV', active: false, revoked: true}
  ];
  const timers = [];
  const visibilityListeners = new Set();
  let nextTimer = 0;
  const mocked = {
    listDevicePairingsForAdmin(options) {
      calls.push({kind:'pending-list', options});
      return Promise.resolve({items: pendingItems.slice(),
        page: {limit:25,hasMore:false,nextCursor:null}});
    },
    getDevicePairingForAdmin(options) {
      calls.push({kind:'pending-item', options});
      return Promise.resolve({etag:'"pair-revision-1"',
        data: pendingItems.find(p => p.pairingRequestId === options.pairingRequestId) || decidedPairings.get(options.pairingRequestId)});
    },
    decideDevicePairingForAdmin(options) {
      calls.push({kind:'pending-decision', options});
      const item = pendingItems.find(p => p.pairingRequestId === options.pairingRequestId);
      pendingItems = pendingItems.filter(p => p.pairingRequestId !== options.pairingRequestId);
      const data = Object.assign({}, item, {status: options.decision === 'approve' ? 'approved' : 'rejected'});
      decidedPairings.set(options.pairingRequestId, data);
      return Promise.resolve({etag:'"pair-revision-2"',data});
    },
    getDevices(options) {
      calls.push({kind: 'list', options});
      return Promise.resolve({
        items: deviceItems.slice(),
        page: {limit: 25, hasMore: false, nextCursor: null}
      });
    },
    getBackends() {
      return Promise.resolve({items: [
        {backendId: 'default', name: 'yaVDR'},
        {backendId: 'second', name: 'Zweitgerät'}
      ]});
    },
    getAccounts(options) {
      calls.push({kind:'accounts', options});
      const second = options.query.cursor === 'ac1_second';
      return Promise.resolve({items: second
        ? [{accountId:'account_bob',displayName:'Bob',active:true},
           {accountId:'account_disabled',displayName:'Inaktiv',active:false}]
        : [{accountId:'account_alice',displayName:'Alice',active:true}],
        page:{hasMore:!second,nextCursor:second?null:'ac1_second'}});
    },
    getDevicePlaybackAccount(options) {
      calls.push({kind:'binding-read', options});
      return Promise.resolve(options.deviceId === binding.deviceId
        ? Object.assign({}, binding) : {deviceId:options.deviceId,accountId:null,revision:0});
    },
    setDevicePlaybackAccount(options) {
      calls.push({kind:'binding-write', options});
      if (conflictBinding || options.expectedRevision !== binding.revision)
        return Promise.reject({status:409});
      binding = {deviceId: options.deviceId, accountId: options.accountId || null,
        revision: binding.revision + 1};
      return Promise.resolve(Object.assign({},binding));
    },
    getDeviceGrants(options) {
      calls.push({kind: 'grants', options});
      return Promise.resolve({
        etag: '"grant-r' + revision + '"',
        data: {
          deviceId: options.deviceId,
          actorId: 'actor_a',
          items: options.deviceId === 'device_a' ? grantItems.slice() : [],
          supportedPermissions: [
            'channels.view', 'searchtimers.create', 'timers.create',
            'timers.modify', 'timers.delete',
            'searchtimers.modify', 'searchtimers.execute', 'searchtimers.delete'
          ]
        }
      });
    },
    getDeviceLifecycle(options) {
      calls.push({kind: 'lifecycle', options});
      const device = deviceItems.find(x => x.deviceId === options.deviceId);
      if (!device) return Promise.reject({status: 404});
      return Promise.resolve({
        etag: '"lifecycle-' + device.deviceId + '"',
        data: {deviceId: device.deviceId, actorId: device.actorId,
          active: device.active, revoked: device.revoked}
      });
    },
    revokeDevice(options) {
      calls.push({kind: 'revoke', options});
      deviceItems = deviceItems.map(x => x.deviceId === options.deviceId
        ? Object.assign({}, x, {active: false, revoked: true}) : x);
      const device = deviceItems.find(x => x.deviceId === options.deviceId);
      return Promise.resolve({etag: '"revoked-' + options.deviceId + '"',
        data: {deviceId: device.deviceId, actorId: device.actorId,
          active: false, revoked: true}});
    },
    setDeviceGrant(options) {
      calls.push({kind: 'mutation', options});
      if (rejectStale || options.ifMatch !== '"grant-r' + revision + '"')
        return Promise.reject({status: 412});
      grantItems = grantItems.filter(x => x.permission !== options.permission || x.backendId !== options.backendId);
      if (options.active) grantItems.push({permission:options.permission, backendId:options.backendId});
      revision++;
      return Promise.resolve({
        etag: '"grant-r' + revision + '"',
        data: {deviceId: options.deviceId, items: grantItems.slice()}
      });
    }
  };
  const window = {
    location: {origin: 'https://suite.example'},
    setTimeout(callback, ms) {
      assert.strictEqual(ms, 10000);
      callback.timerId = ++nextTimer;
      timers.push(callback);
      return callback.timerId;
    },
    clearTimeout(id) {
      const index = timers.findIndex(callback => callback.timerId === id);
      if (index >= 0) timers.splice(index, 1);
    },
    confirm() { confirmations++; return approveConfirmed; },
    VdrSuiteBrowserSession: {
      restore() { restores++; return Promise.resolve(); },
      csrfHeaders() { return {'X-CSRF-Token': 'test-browser-csrf'}; }
    },
    VdrSuitePublicV1Client: {createClient() { return mocked; }}
  };
  const context = {window, Date: class extends Date { static now() { return now; } }, document: {
    visibilityState: 'visible',
    addEventListener(name, fn) { if (name === 'visibilitychange') visibilityListeners.add(fn); },
    removeEventListener(name, fn) { if (name === 'visibilitychange') visibilityListeners.delete(fn); },
    createElement(tag) { return new Element(tag); }
  }};
  vm.runInNewContext(adapter, context);
  vm.runInNewContext(ui, context);
  const page = new Element('main');
  await window.VdrSuiteDeviceAdminSettings.render(page);
  await settle();
  assert(named(page, 'h3', 'Gekoppelte Geräte (TV & Apps)'));
  const hisense = named(page, 'button', 'Hisense Wohnzimmer');
  assert(hisense && hisense.dataset.deviceId === 'device_a');
  assert(named(page, 'summary', 'Gerätekennung (technisch)'));
  assert(named(page, 'p', 'Device-ID: device_a'));
  // Fail before Browser Session restoration or transport dispatch.
  for (const permission of [
    'timers.create', 'timers.modify', 'timers.delete',
    'searchtimers.create', 'searchtimers.modify',
    'searchtimers.execute', 'searchtimers.delete'
  ]) {
    await assert.rejects(
      window.VdrSuiteDeviceAdminClientApi.setGrant(
        'device_a', '"grant-r1"', permission, '*', true),
      /Unsafe Device Grant mutation/);
  }
  for (const invalid of ['', '.', '..', 'backend/other']) {
    await assert.rejects(
      window.VdrSuiteDeviceAdminClientApi.setGrant(
        'device_a', '"grant-r1"', 'searchtimers.modify', invalid, true),
      /Unsafe Device Grant mutation/);
  }
  assert.strictEqual(calls.filter(x => x.kind === 'mutation').length, 0);
  const checkboxes = () => descendants(page).filter(el => el.type === 'checkbox');
  const check = permission => checkboxes().find(el => el.value === permission);
  const change = (permission, active) => {
    const input = check(permission);
    input.checked = active;
    input.listeners.change();
  };
  const save = () => named(page, 'button', 'Berechtigungen speichern');
  assert(check('channels.view').checked, 'Existing grant is checked once');
  assert.strictEqual(checkboxes().filter(x => x.value === 'channels.view').length, 1);
  for (const permission of [
    'timers.modify', 'timers.delete', 'searchtimers.modify',
    'searchtimers.execute', 'searchtimers.delete'
  ]) assert(check(permission), 'Missing supported grant: ' + permission);
  assert(!check('role.admin'));
  assert(save().disabled);
  named(page, 'button', 'Alle auswählen').click();
  assert(checkboxes().every(x => x.checked));
  named(page, 'button', 'Alle abwählen').click();
  assert(checkboxes().every(x => !x.checked));
  change('channels.view', true);
  change('searchtimers.create', true);
  change('timers.create', true);
  assert.strictEqual(calls.filter(x => x.kind === 'mutation').length, 0);
  save().click();
  await settle();
  const changed = calls.filter(x => x.kind === 'mutation');
  assert.strictEqual(changed.length, 2);
  assert.strictEqual(changed[0].options.permission, 'searchtimers.create');
  assert.strictEqual(changed[1].options.permission, 'timers.create');
  assert.strictEqual(changed[0].options.backendId, 'default');
  assert.strictEqual(changed[0].options.ifMatch, '"grant-r1"');
  assert.strictEqual(changed[1].options.ifMatch, '"grant-r2"');
  assert.strictEqual(changed[0].options.headers['X-CSRF-Token'], 'test-browser-csrf');
  assert.strictEqual(changed[0].options.credentials, 'same-origin');
  assert.strictEqual(confirmations, 0);
  assert.strictEqual(restores, 2);
  assert(check('channels.view').checked && check('searchtimers.create').checked &&
    check('timers.create').checked);
  assert(save().disabled);
  // Scope changes keep the draft without granting rights to another backend.
  change('channels.view', false);
  const backend = descendants(page).find(el => el.tagName === 'SELECT' && el.attributes['aria-label'] === 'VDR-Backend');
  backend.value = 'second';
  backend.listeners.change();
  assert(!check('channels.view').checked);
  change('channels.view', true);
  backend.value = 'default';
  const currentBackend = descendants(page).find(el => el.tagName === 'SELECT' && el.attributes['aria-label'] === 'VDR-Backend');
  currentBackend.value = 'default';
  currentBackend.listeners.change();
  assert(!check('channels.view').checked);
  rejectStale = true;
  save().click();
  await settle();
  assert.strictEqual(calls.filter(x => x.kind === 'mutation').length, 3,
    '412 stops the batch without retry or dispatching remaining changes');
  assert(calls.filter(x => x.kind === 'grants').length >= 3);
  assert(check('channels.view').checked, 'Failed changes are read back');
  assert(save().disabled);
  // Real production settings composition: assign, change, conflict readback,
  // unlink, and separate grant/Device identity. No mutation on selection alone.
  const historyPanel = descendants(page).find(el=>el.tagName==='DETAILS' &&
    el.children[0] && el.children[0].textContent.startsWith('Wiedergabehistorie'));
  assert(historyPanel && !historyPanel.open, 'History settings are optional and collapsed by default');
  assert(historyPanel.children[0].textContent.includes('Eigenständig'));
  historyPanel.open = true;
  const radios = () => descendants(page).filter(el => el.tagName === 'INPUT' && el.type === 'radio');
  const selectedRadio = () => radios().find(el => el.checked).value;
  const bindingSave = () => named(page,'button','Zuordnung speichern');
  assert.deepStrictEqual(radios().map(x=>x.value), ['', 'account_alice', 'account_bob']);
  assert(bindingSave().disabled);
  const assign = async (id) => {
    const input = radios().find(el => el.value === id);
    input.checked = true; input.listeners.change();
    bindingSave().click(); await settle();
  };
  await assign('account_alice');
  assert.strictEqual(selectedRadio(),'account_alice');
  assert(historyPanel.open && historyPanel.children[0].textContent.includes('Gemeinsam'));
  await assign('account_bob');
  assert.strictEqual(selectedRadio(),'account_bob');
  conflictBinding = true;
  await assign('account_alice');
  assert.strictEqual(selectedRadio(),'account_bob');
  conflictBinding = false;
  await assign('');
  assert.strictEqual(selectedRadio(),'');
  const bindingWrites = calls.filter(x=>x.kind==='binding-write');
  assert.strictEqual(bindingWrites.length,4,'409 does not retry');
  assert.deepStrictEqual(bindingWrites.map(x=>x.options.expectedRevision),[0,1,2,2]);
  assert(bindingWrites.every(x=>x.options.deviceId==='device_a' &&
    x.options.headers['X-CSRF-Token']==='test-browser-csrf' &&
    x.options.credentials==='same-origin'));
  assert.strictEqual(calls.filter(x=>x.kind==='mutation').length,3);
  // A revoke is never implicit: fresh lifecycle GET, explicit confirmation,
  // separate CSRF-fenced POST with the lifecycle (not grant) ETag.
  const retire = named(page, 'button', 'Gerät entfernen');
  assert(retire, 'Active Device needs a retire action');
  approveConfirmed = false;
  retire.click();
  await settle();
  assert.strictEqual(calls.filter(x => x.kind === 'revoke').length, 0);
  approveConfirmed = true;
  retire.click();
  await settle();
  const retired = calls.filter(x => x.kind === 'revoke');
  assert.strictEqual(retired.length, 1);
  assert.strictEqual(retired[0].options.deviceId, 'device_a');
  assert.strictEqual(retired[0].options.ifMatch, '"lifecycle-device_a"');
  assert.strictEqual(retired[0].options.headers['X-CSRF-Token'], 'test-browser-csrf');
  assert.strictEqual(retired[0].options.credentials, 'same-origin');
  assert(!named(page, 'button', 'Hisense Wohnzimmer'),
    'Revoked devices are hidden from the default active list');
  assert(named(page, 'button', 'Widerrufene anzeigen (2)'));
  assert.strictEqual(calls.filter(x => x.kind === 'mutation').length, 3,
    'Retiring one Device must not mutate any grant');
  named(page, 'button', 'Widerrufene anzeigen (2)').click();
  assert(named(page, 'button', 'Hisense Wohnzimmer'));
  const oldTv = named(page, 'button', 'Altes TV');
  assert(oldTv);
  oldTv.click();
  await settle();
  assert(!named(page, 'button', 'Berechtigungen speichern'),
    'Revoked devices have no mutation controls');

  // Real view composition: pending pairing must not be listed as a Device.
  assert(named(page, 'h3', 'Wartende Geräte'));
  assert(named(page, 'strong', 'Samsung TV Wohnzimmer'));
  assert.strictEqual(calls.filter(c=>c.kind==='pending-list').length, 1);
  assert.strictEqual(calls.filter(c=>c.kind==='pending-decision').length, 0);
  await assert.rejects(
    window.VdrSuiteDeviceAdminClientApi.decidePairing('../admin', '"etag"', 'approve'),
    /Invalid pairing decision/);
  await assert.rejects(
    window.VdrSuiteDeviceAdminClientApi.decidePairing(pendingId, '', 'approve'),
    /Invalid pairing decision/);
  await assert.rejects(
    window.VdrSuiteDeviceAdminClientApi.decidePairing(pendingId, '"etag"', 'grant'),
    /Invalid pairing decision/);
  assert.strictEqual(calls.filter(c=>c.kind==='pending-decision').length, 0);

  // Cancel is genuinely non-mutating even after a fresh GET.
  approveConfirmed = false;
  named(page, 'button', 'Genehmigen').click();
  await settle();
  assert.strictEqual(calls.filter(c=>c.kind==='pending-decision').length, 0);
  assert(named(page,'strong','Samsung TV Wohnzimmer'));

  // Approve: fresh admin GET -> human confirmation -> CSRF + If-Match POST.
  approveConfirmed = true;
  named(page, 'button', 'Genehmigen').click();
  await settle();
  const approves = calls.filter(c=>c.kind==='pending-decision');
  assert.strictEqual(approves.length,1);
  assert.strictEqual(approves[0].options.pairingRequestId,pendingId);
  assert.strictEqual(approves[0].options.ifMatch,'"pair-revision-1"');
  assert.strictEqual(approves[0].options.decision,'approve');
  assert.strictEqual(approves[0].options.credentials,'same-origin');
  assert.strictEqual(approves[0].options.headers['X-CSRF-Token'],'test-browser-csrf');
  assert(!('pairingToken' in approves[0].options));
  assert(!named(page,'strong','Samsung TV Wohnzimmer'),'decided request must disappear');

  // Reject uses exactly the same ETag and CSRF fences.
  pendingItems = [{
    pairingRequestId:pendingOther,status:'pending',expiresAt:'2026-10-25T06:20:00Z',
    client:{displayName:'Nicht vertrauenswürdiger TV',clientKind:'tizen',appVersion:'S3'}
  }];
  named(page,'button','Anfragen aktualisieren').click();
  await settle();
  assert(named(page,'strong','Nicht vertrauenswürdiger TV'));
  named(page,'button','Ablehnen').click();
  await settle();
  const decisions = calls.filter(c=>c.kind==='pending-decision');
  assert.strictEqual(decisions.length,2);
  assert.strictEqual(decisions[1].options.decision,'reject');
  assert.strictEqual(decisions[1].options.pairingRequestId,pendingOther);
  assert(!named(page,'strong','Nicht vertrauenswürdiger TV'));

  // Pairing-only refresh: approved but unconsumed requests never read registered devices.
  assert.strictEqual(timers.length, 1, 'one refresh timer for this settings card');
  pendingItems = [{
    pairingRequestId: 'dpr_' + 'c'.repeat(32),
    status:'pending', expiresAt:'2026-10-25T09:00:00Z',
    client:{displayName:'Neuer Samsung TV',clientKind:'tizen',appVersion:'S3'}
  }];
  const listBefore = calls.filter(c => c.kind === 'list').length;
  const pendingBefore = calls.filter(c => c.kind === 'pending-list').length;
  const activationBefore = calls.filter(c => c.kind === 'pending-item').length;
  timers.shift()();
  await settle();
  assert.strictEqual(calls.filter(c => c.kind === 'list').length, listBefore);
  assert.strictEqual(calls.filter(c => c.kind === 'pending-item').length, activationBefore + 1);
  assert.strictEqual(calls.filter(c => c.kind === 'pending-item').at(-1).options.pairingRequestId, pendingId);
  deviceItems = deviceItems.concat({
    deviceId:'device_samsung',actorId:'actor_samsung',
    displayName:'Samsung Wohnzimmer',active:true,revoked:false
  });
  decidedPairings.get(pendingId).status = 'consumed';
  timers.shift()();
  await settle();
  assert.strictEqual(calls.filter(c => c.kind === 'list').length, listBefore + 1);
  assert.strictEqual(calls.filter(c => c.kind === 'pending-list').length, pendingBefore + 2);
  const completedChecks = calls.filter(c => c.kind === 'pending-item').length;
  timers.shift()();
  await settle();
  assert.strictEqual(calls.filter(c => c.kind === 'list').length, listBefore + 1, 'no periodic registered-device reads');
  assert.strictEqual(calls.filter(c => c.kind === 'pending-item').length, completedChecks, 'consumed pairing stops');
  named(page, 'button', 'Geräte aktualisieren').click();
  await settle();
  assert.strictEqual(calls.filter(c => c.kind === 'list').length, listBefore + 2);
  assert(named(page,'button','Samsung Wohnzimmer'));
  assert(named(page,'strong','Neuer Samsung TV'));
  assert(named(page,'button','Altes TV').attributes['aria-current'] === 'true',
    'keep the deliberately selected device across list refresh');
  assert.strictEqual(timers.length, 1, 'never create concurrent refresh intervals');
  assert.strictEqual(calls.filter(c => c.kind === 'pending-decision').length, 2,
    'background refresh must never approve/reject');
  assert.strictEqual(calls.filter(c => c.kind === 'mutation').length, 3,
    'background refresh must not mutate grants');

  // Hidden tab: stop the timer immediately, resume with one exact read.
  assert.strictEqual(visibilityListeners.size, 1);
  const beforeHidden = calls.length;
  context.document.visibilityState = 'hidden';
  visibilityListeners.forEach(fn => fn());
  await settle();
  assert.strictEqual(calls.length, beforeHidden);
  assert.strictEqual(timers.length, 0);
  context.document.visibilityState = 'visible';
  visibilityListeners.forEach(fn => fn());
  await settle();
  assert.strictEqual(calls.filter(c => c.kind === 'pending-list').length, pendingBefore + 4);
  assert.strictEqual(calls.filter(c => c.kind === 'list').length, listBefore + 2);
  assert.strictEqual(timers.length, 1);

  // Switching Settings categories does not rebuild the editor or poll it.
  const owner = window.VdrSuiteDeviceAdminSettings;
  owner.setVisible(false);
  assert.strictEqual(timers.length, 0);
  const beforeCategoryHidden = calls.length;
  context.document.visibilityState = 'hidden';
  visibilityListeners.forEach(fn => fn());
  context.document.visibilityState = 'visible';
  visibilityListeners.forEach(fn => fn());
  await settle();
  assert.strictEqual(calls.length, beforeCategoryHidden);
  assert.strictEqual(timers.length, 0);
  owner.setVisible(true);
  await settle();
  assert.strictEqual(calls.filter(c => c.kind === 'pending-list').length, pendingBefore + 5);
  assert.strictEqual(calls.filter(c => c.kind === 'list').length, listBefore + 2);
  assert.strictEqual(timers.length, 1);
  assert(named(page,'button','Altes TV').attributes['aria-current'] === 'true');

  // Explicit module teardown cancels and detaches even while paused.
  owner.setVisible(false);
  const beforeDetached = calls.length;
  owner.deactivate();
  owner.setVisible(true);
  await settle();
  assert.strictEqual(calls.length, beforeDetached);
  assert.strictEqual(timers.length, 0);
  assert.strictEqual(visibilityListeners.size, 0);

  // Defensive teardown also covers an externally replaced card.
  await owner.render(page);
  await settle();
  page.children.at(-1).isConnected = false;
  const beforeReplacement = calls.length;
  timers.shift()();
  await settle();
  assert.strictEqual(calls.length, beforeReplacement);
  assert.strictEqual(timers.length, 0, 'detached Settings card must not leak timers');
  assert.strictEqual(visibilityListeners.size, 0);
}

run().catch(error => {console.error(error); process.exitCode = 1;});
