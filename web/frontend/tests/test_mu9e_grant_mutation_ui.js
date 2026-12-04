'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const adapterSource = fs.readFileSync(
  path.join(__dirname, '..', 'api', 'account-admin-client-api.js'), 'utf8'
);
const uiSource = fs.readFileSync(
  path.join(__dirname, '..', 'settings-account-admin.js'), 'utf8'
);

assert(adapterSource.includes('setAccountGrant('));
assert(adapterSource.includes('VdrSuiteBrowserSession'));
assert(adapterSource.includes('csrfHeaders'));
assert(uiSource.includes('settings-account-admin-grant-permission-checkbox'));
assert(!uiSource.includes("document.createElement('select');\n        permissionInput"));
assert(uiSource.includes('settings-account-admin-grant-revoke'));
assert(uiSource.includes('grantMutationErrorText'));
assert(uiSource.includes('overview.grantsEtag'));
assert(!uiSource.includes('.innerHTML'));

const calls = [];
let grantItems = [
  {permission: 'channels.view', backendId: 'default'}
];
let grantRevision = 1;
let addonEffective = false;
let grantEtagAvailable = true;
let mutationStatus = 200;
let confirmResult = true;
let restores = 0;
const loadCounts = {account: 0, grants: 0, credentials: 0, sessions: 0};

function cloneItems() {
  return grantItems.map(item => Object.assign({}, item));
}

const publicClient = {
  getBackends() {
    calls.push({name: 'getBackends'});
    return Promise.resolve({
      items: [
        {backendId: 'default', name: 'Wohnzimmer', enabled: true, online: true},
        {backendId: 'bedroom', name: 'Schlafzimmer', enabled: true, online: true}
      ],
      page: {limit: 100, hasMore: false, nextCursor: null}
    });
  },
  getAccounts() {
    return Promise.resolve({
      items: [{accountId: 'account-a', actorId: 'actor-a',
        displayName: 'Admin A', active: true}],
      page: {limit: 25, hasMore: false, nextCursor: null}
    });
  },
  getAccount() {
    loadCounts.account += 1;
    return Promise.resolve({status: 200, etag: '"account-rev"', data: {
      accountId: 'account-a', actorId: 'actor-a',
      displayName: 'Admin A', active: true
    }});
  },
  getAccountGrants() {
    loadCounts.grants += 1;
    return Promise.resolve({
      status: 200,
      etag: grantEtagAvailable ? '"grant-rev-' + grantRevision + '"' : '',
      data: {
        items: cloneItems(),
        supportedPermissions: [
          'channels.view',
          'recordings.rename',
          'recordings.edit',
          'role.admin',
          'role.read-only',
          'timers.view'
        ],
        supportedPermissionOptions: [
          {permission: 'role.admin', presentationKey: 'role.admin', category: 'role'},
          {permission: 'role.read-only', presentationKey: 'role.read-only', category: 'role'},
          {permission: 'channels.view', presentationKey: 'channels.view', category: 'permission'},
          {permission: 'recordings.rename', presentationKey: 'recordings.rename', category: 'permission'},
          {permission: 'recordings.edit', presentationKey: 'recordings.edit', category: 'permission'},
          {permission: 'recordings.move', presentationKey: 'recordings.move', category: 'permission'},
          {permission: 'recordings.delete', presentationKey: 'recordings.delete', category: 'permission'},
          {permission: 'recordings.marks.modify', presentationKey: 'recordings.marks.modify', category: 'permission'},
          {permission: 'recordings.cut', presentationKey: 'recordings.cut', category: 'permission'},
          {permission: 'recordings.execute', presentationKey: 'recordings.execute', category: 'permission'},
          {permission: 'timers.view', presentationKey: 'timers.view', category: 'permission'},
          {permission: 'addons.media.import', presentationKey: 'addons.media.import', category: 'addon'}
        ],
        addonPermissions: addonEffective
          ? [{permission: 'addons.media.import', backendId: 'default', selectable: true}]
          : [],
        supportedScopeKinds: ['global', 'backend']
      }
    });
  },
  getAccountCredentials() {
    loadCounts.credentials += 1;
    return Promise.resolve({items: []});
  },
  getAccountSessions() {
    loadCounts.sessions += 1;
    return Promise.resolve({items: []});
  },
  setAccountGrant(options) {
    calls.push({name: 'setAccountGrant', options: Object.assign({}, options)});
    if (mutationStatus !== 200) return Promise.reject({status: mutationStatus});

    const index = grantItems.findIndex(item =>
      item.permission === options.permission && item.backendId === options.backendId);
    if (options.active && index < 0) {
      grantItems.push({permission: options.permission, backendId: options.backendId});
      grantRevision += 1;
    } else if (!options.active && index >= 0) {
      grantItems.splice(index, 1);
      grantRevision += 1;
    }
    return Promise.resolve({
      status: 200,
      etag: '"grant-rev-' + grantRevision + '"',
      data: {items: cloneItems()}
    });
  }
};

class Element {
  constructor(tag) {
    this.tagName = String(tag || '').toUpperCase();
    this.children = [];
    this.dataset = {};
    this.attributes = {};
    this.listeners = {};
    this.className = '';
    this.textContent = '';
    this.type = '';
    this.value = '';
    this.disabled = false;
    this.classList = {
      toggle: (name, enabled) => {
        const set = new Set(this.className.split(/\s+/).filter(Boolean));
        if (enabled) set.add(name); else set.delete(name);
        this.className = Array.from(set).join(' ');
      }
    };
  }
  appendChild(child) { this.children.push(child); return child; }
  replaceChildren(...children) { this.children = children; }
  setAttribute(name, value) { this.attributes[name] = String(value); }
  addEventListener(name, listener) { this.listeners[name] = listener; }
  querySelectorAll(selector) {
    const matches = [];
    function visit(node) {
      if (selector === 'button[data-account-id]' &&
          node.tagName === 'BUTTON' && node.dataset.accountId) {
        matches.push(node);
      }
      (node.children || []).forEach(visit);
    }
    visit(this);
    return matches;
  }
}

function findAllByClass(node, className) {
  const found = [];
  function visit(current) {
    if ((current.className || '').split(/\s+/).includes(className)) {
      found.push(current);
    }
    (current.children || []).forEach(visit);
  }
  visit(node);
  return found;
}

function findByClass(node, className) {
  return findAllByClass(node, className)[0] || null;
}

const context = {
  window: null,
  document: {createElement(tag) { return new Element(tag); }},
  console,
  location: {origin: 'https://suite.example'},
  confirm() { return confirmResult; },
  Promise, Object, Array, String, Set,
  VdrSuiteI18n: {t(key, parameters, fallback) { return fallback || key; }},
  VdrSuiteBrowserSession: {
    restore() { restores += 1; return Promise.resolve({authenticated: true}); },
    csrfHeaders() { return {'X-CSRF-Token': 'csrf-mu9e'}; }
  },
  VdrSuitePublicV1Client: {
    createClient() { return publicClient; }
  }
};
context.window = context;
vm.createContext(context);
vm.runInContext(adapterSource, context);
vm.runInContext(uiSource, context);

async function renderRoot() {
  const root = new Element('section');
  await context.VdrSuiteAccountAdminSettings.render(root);
  return root;
}

function findPermissionCheckbox(root, permission) {
  return findAllByClass(root, 'settings-account-admin-grant-permission-checkbox')
    .find(checkbox => checkbox.value === permission) || null;
}

function setGrantScope(root, backendId) {
  const backend = findByClass(root, 'settings-account-admin-grant-backend-input');
  assert(backend);
  backend.value = backendId;
  backend.listeners.change();
  return backend;
}

// Exercise the real checkbox event rather than the old dropdown/button path.
function setEnsureFields(root, permission, backendId) {
  setGrantScope(root, backendId);
  const checkbox = findPermissionCheckbox(root, permission);
  assert(checkbox, 'missing server-backed permission checkbox: ' + permission);
  return {listeners: {click() {
    checkbox.checked = true;
    return checkbox.listeners.change();
  }}};
}

(async function() {
  let root = await renderRoot();
  assert.strictEqual(
    findAllByClass(root, 'settings-account-admin-grant-revoke').length, 1
  );

  const backendPicker =
    findByClass(root, 'settings-account-admin-grant-backend-input');
  assert(backendPicker && backendPicker.tagName === 'SELECT',
    'grant scope must be a selector, not free text');
  const visible = findAllByClass(root,
    'settings-account-admin-grant-permission-checkbox');
  assert(visible.length > 0);
  assert(visible.every(checkbox => checkbox.type === 'checkbox'),
    'grant permission must be server-backed checkboxes, not free text');
  assert.deepStrictEqual(visible.map(item => item.value), [
    'role.admin', 'role.read-only', 'channels.view',
    'recordings.edit', 'timers.view'
  ]);
  assert(findPermissionCheckbox(root, 'channels.view').checked === false,
    'a backend-only grant must not appear as a global grant');
  assert(!findPermissionCheckbox(root, 'addons.media.import'),
    'inactive addon capabilities must not offer grant controls');
  assert.deepStrictEqual(backendPicker.children.map(option => option.value),
    ['*', 'default', 'bedroom']);

  addonEffective = true;
  const addonRoot = await renderRoot();
  setGrantScope(addonRoot, 'default');
  assert(findPermissionCheckbox(addonRoot, 'addons.media.import'),
    'active effective provider must create an add-on checkbox');
  const callsBeforeScopeDenial = calls.filter(function(call) {
    return call.name === 'setAccountGrant';
  }).length;
  setGrantScope(addonRoot, 'bedroom');
  assert(!findPermissionCheckbox(addonRoot, 'addons.media.import'),
    'inactive backend must not expose an add-on checkbox');
  assert.strictEqual(calls.filter(function(call) {
    return call.name === 'setAccountGrant';
  }).length, callsBeforeScopeDenial,
  'UI must not submit an add-on grant for an inactive backend');

  addonEffective = false;

  // The granted checkbox reflects direct scope, and inherited global grants
  // are labelled rather than duplicated for the backend.
  function choicesForScope(root, scope) {
    setGrantScope(root, scope);
    return findAllByClass(root, 'settings-account-admin-grant-permission-checkbox')
      .map(item => item.value);
  }
  const originalGrants = cloneItems();
  grantItems = [{permission: 'role.admin', backendId: '*'}];
  let roleRoot = await renderRoot();
  for (const scope of ['*', 'default', 'bedroom']) {
    const choices = choicesForScope(roleRoot, scope);
    assert(choices.includes('role.admin'));
    const admin = findPermissionCheckbox(roleRoot, 'role.admin');
    assert(admin.checked, 'global administrator must show as checked');
    assert.strictEqual(admin.disabled, scope !== '*',
      'inherited global role must be changed only at global scope');
    assert(choices.includes('role.read-only'));
    assert(choices.includes('channels.view'),
      'role inheritance must not hide server-supported permissions');
  }

  grantItems = [{permission: 'role.admin', backendId: 'default'}];
  roleRoot = await renderRoot();
  choicesForScope(roleRoot, 'default');
  assert(findPermissionCheckbox(roleRoot, 'role.admin').checked,
    'exact backend role grant must be shown as checked');
  assert(choicesForScope(roleRoot, '*').includes('role.admin'),
    'backend role must not hide the separate global role scope');
  assert(!findPermissionCheckbox(roleRoot, 'role.admin').checked,
    'backend role must not masquerade as an existing global grant');
  assert(choicesForScope(roleRoot, 'bedroom').includes('channels.view'),
    'backend administrator must not hide another backend');

  grantItems = [{permission: 'channels.view', backendId: 'default'}];
  roleRoot = await renderRoot();
  choicesForScope(roleRoot, 'default');
  assert(findPermissionCheckbox(roleRoot, 'channels.view').checked);
  const existingCheckbox = findPermissionCheckbox(roleRoot, 'channels.view');
  const beforeCheckboxCancel = calls.filter(function(call) {
    return call.name === 'setAccountGrant';
  }).length;
  confirmResult = false;
  existingCheckbox.checked = false;
  await existingCheckbox.listeners.change();
  assert(existingCheckbox.checked,
    'cancelled checkbox revoke must restore checked state');
  assert.strictEqual(calls.filter(function(call) {
    return call.name === 'setAccountGrant';
  }).length, beforeCheckboxCancel,
    'cancelled checkbox revoke must not mutate grants');
  confirmResult = true;
  choicesForScope(roleRoot, '*');
  assert(!findPermissionCheckbox(roleRoot, 'channels.view').checked,
    'backend grant must not be shown as a global assignment');

  grantItems = [{permission: 'channels.view', backendId: '*'}];
  roleRoot = await renderRoot();
  choicesForScope(roleRoot, '*');
  assert(findPermissionCheckbox(roleRoot, 'channels.view').checked);
  choicesForScope(roleRoot, 'default');
  assert(findPermissionCheckbox(roleRoot, 'channels.view').checked);
  assert(findPermissionCheckbox(roleRoot, 'channels.view').disabled,
    'globally inherited right is visible but not separately revoked');
  grantItems = originalGrants;

  assert(calls.some(call => call.name === 'getBackends'),
    'backend selector must use canonical Public-v1 backend discovery');

  const beforeEnsureLoads = Object.assign({}, loadCounts);
  let ensure = setEnsureFields(root, 'timers.view', 'default');
  assert(ensure);
  await ensure.listeners.click();
  const scopeAfterSave = findByClass(root,
    'settings-account-admin-grant-backend-input');
  assert.strictEqual(scopeAfterSave.value, 'default',
    'selected backend scope must survive checkbox persistence');

  let mutations = calls.filter(call => call.name === 'setAccountGrant');
  assert.strictEqual(mutations.length, 1);
  assert.deepStrictEqual(
    {
      accountId: mutations[0].options.accountId,
      permission: mutations[0].options.permission,
      backendId: mutations[0].options.backendId,
      active: mutations[0].options.active,
      ifMatch: mutations[0].options.ifMatch,
      csrf: mutations[0].options.headers['X-CSRF-Token'],
      credentials: mutations[0].options.credentials
    },
    {
      accountId: 'account-a',
      permission: 'timers.view',
      backendId: 'default',
      active: true,
      ifMatch: '"grant-rev-1"',
      csrf: 'csrf-mu9e',
      credentials: 'same-origin'
    },
    'grant-set ETag must fence ensure'
  );
  assert(loadCounts.account > beforeEnsureLoads.account);
  assert(loadCounts.grants > beforeEnsureLoads.grants);
  assert(loadCounts.credentials > beforeEnsureLoads.credentials);
  assert(loadCounts.sessions > beforeEnsureLoads.sessions);
  assert(restores >= 1);

  let revoke = findByClass(root, 'settings-account-admin-grant-revoke');
  assert(revoke);
  await revoke.listeners.click();
  mutations = calls.filter(call => call.name === 'setAccountGrant');
  assert.strictEqual(mutations.length, 2);
  assert.strictEqual(mutations[1].options.active, false);
  assert.strictEqual(mutations[1].options.ifMatch, '"grant-rev-2"');

  mutationStatus = 412;
  ensure = setEnsureFields(root, 'recordings.edit', 'default');
  const beforeStale = calls.filter(call => call.name === 'setAccountGrant').length;
  await ensure.listeners.click();
  assert.strictEqual(
    calls.filter(call => call.name === 'setAccountGrant').length,
    beforeStale + 1,
    'stale Grant mutation must not retry implicitly'
  );
  let status = findByClass(root, 'settings-account-admin-status');
  assert(status.textContent.includes('zwischenzeitlich geändert'));

  mutationStatus = 422;
  ensure = setEnsureFields(root, 'recordings.edit', 'default');
  const beforeUnsupported =
    calls.filter(call => call.name === 'setAccountGrant').length;
  await ensure.listeners.click();
  assert.strictEqual(
    calls.filter(call => call.name === 'setAccountGrant').length,
    beforeUnsupported + 1,
    'unsupported Grant mutation must not retry implicitly'
  );
  status = findByClass(root, 'settings-account-admin-status');
  assert(status.textContent.includes('nicht unterstützt'));

  mutationStatus = 409;
  revoke = findByClass(root, 'settings-account-admin-grant-revoke');
  assert(revoke);
  const beforeFinalAdmin =
    calls.filter(call => call.name === 'setAccountGrant').length;
  await revoke.listeners.click();
  assert.strictEqual(
    calls.filter(call => call.name === 'setAccountGrant').length,
    beforeFinalAdmin + 1,
    'final-admin Grant rejection must not retry implicitly'
  );
  status = findByClass(root, 'settings-account-admin-status');
  assert(status.textContent.includes('kein nutzbarer Administrator'));

  mutationStatus = 403;
  ensure = setEnsureFields(root, 'recordings.edit', 'default');
  await ensure.listeners.click();
  status = findByClass(root, 'settings-account-admin-status');
  assert(status.textContent.includes('globale Administrationsberechtigung'));

  mutationStatus = 401;
  ensure = setEnsureFields(root, 'recordings.edit', 'default');
  await ensure.listeners.click();
  status = findByClass(root, 'settings-account-admin-status');
  assert(status.textContent.includes('Browser-Anmeldung'));

  mutationStatus = 200;
  grantEtagAvailable = false;
  root = await renderRoot();
  ensure = setEnsureFields(root, 'recordings.edit', 'default');
  const beforeMissingRevision =
    calls.filter(call => call.name === 'setAccountGrant').length;
  await ensure.listeners.click();
  assert.strictEqual(
    calls.filter(call => call.name === 'setAccountGrant').length,
    beforeMissingRevision,
    'missing grant-set ETag must fail before mutation'
  );
  status = findByClass(root, 'settings-account-admin-status');
  assert(status.textContent.includes('aktueller Berechtigungsstand'));

  grantEtagAvailable = true;
  confirmResult = false;
  root = await renderRoot();
  revoke = findByClass(root, 'settings-account-admin-grant-revoke');
  assert(revoke);
  const beforeCancel = calls.filter(call => call.name === 'setAccountGrant').length;
  await revoke.listeners.click();
  assert.strictEqual(
    calls.filter(call => call.name === 'setAccountGrant').length,
    beforeCancel,
    'cancelled Grant revoke must not mutate'
  );

  const beforeBlank = calls.filter(call => call.name === 'setAccountGrant').length;
  assert(!findPermissionCheckbox(root, ' '),
    'server-owned checkbox catalogue must not contain blank grant values');
  assert.strictEqual(
    calls.filter(call => call.name === 'setAccountGrant').length, beforeBlank,
    'blank Grant tuple must fail before mutation'
  );

  console.log('test_mu9e_grant_mutation_ui passed');
})().catch(function(error) {
  console.error(error);
  process.exitCode = 1;
});
