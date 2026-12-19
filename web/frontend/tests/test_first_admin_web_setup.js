'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const {TextEncoder} = require('node:util');

const source = fs.readFileSync(
  path.join(__dirname, '..', 'api', 'live-remote-client-api.js'), 'utf8'
);

const html = fs.readFileSync(path.join(__dirname, '..', 'index.html'), 'utf8');
assert(html.indexOf('id="vdr-suite-startup-status"') > 0);
assert(html.indexOf('id="vdr-suite-startup-status"') < html.indexOf('<main>'));
assert(html.includes('body.vss-auth-required > main'));

function response(status, object) {
  const text = JSON.stringify(object);
  const value = {status, ok: status >= 200 && status < 300,
    text: () => Promise.resolve(text), clone: () => response(status, object)};
  return value;
}

function element(tag, nodes) {
  const handlers = new Map();
  const node = {
    tagName: tag.toUpperCase(), children: [], value: '', hidden: false,
    textContent: '', style: {}, className: '', disabled: false, open: false,
    classList: {toggle() {}, add() {}, remove() {}},
    append(...children) { this.children.push(...children); },
    appendChild(child) { this.children.push(child); return child; },
    setAttribute(name, value) { this[name] = value; },
    removeAttribute(name) { delete this[name]; },
    addEventListener(name, callback) { handlers.set(name, callback); },
    focus() {},
    showModal() { this.open = true; },
    close() { this.open = false; },
    fire(name) {
      const callback = handlers.get(name);
      assert(callback, 'expected event handler ' + name);
      return callback({preventDefault() {}});
    }
  };
  nodes.push(node);
  return node;
}

async function scenario(options) {
  const nodes = [];
  const header = element('header', nodes);
  const head = element('head', nodes);
  const body = element('body', nodes);
  const requests = [];
  let reloads = 0;
  let finishOldRead, finishLogin, finishRestore;
  const startup = element('p', nodes);
  startup.id = 'vdr-suite-startup-status';
  const bodyClasses = new Set(['vss-auth-required']);
  body.classList.toggle = (name, active) => active ? bodyClasses.add(name) : bodyClasses.delete(name);
  const document = {
    readyState: options.earlyMount ? 'loading' : 'complete',
    documentElement: {lang: 'de'},
    head, body,
    querySelector(selector) { return selector === '.app-header' ? header : null; },
    getElementById(id) { return nodes.find(node => node.id === id) || null; },
    addEventListener(name) { assert.notEqual(name, 'DOMContentLoaded', 'ready header must mount auth immediately'); },
    createElement(tag) { return element(tag, nodes); }
  };

  const context = {
    window: null, document, Date, Error, JSON, Math, Number,
    Object, Array, Promise, String, TextEncoder,
    setTimeout() { return 1; }, clearTimeout() {}, console,
    location: {protocol: 'http:', hostname: options.hostname || '192.168.178.20',
      reload() {
        assert.equal(context.VdrSuiteBrowserSession.isAuthenticated(), true);
        assert.equal(bodyClasses.has('vss-auth-required'), false);
        assert.equal(bodyClasses.has('vss-authenticated'), true);
        assert.equal(document.getElementById('vdr-suite-session-dialog').open, false);
        reloads++;
      }},
    btoa(value) { return Buffer.from(value, 'binary').toString('base64'); },
    addEventListener() {},
    fetch(input, config) {
      requests.push({input, config});
      if (input === '/api/security/browser-sessions/current') {
        if (options.restoreError) return Promise.reject(Error('Network unavailable'));
        if (options.authenticatedRestore) return Promise.resolve(response(200, {
          csrfToken: 'c'.repeat(48), expiresAt: '2099-01-01T00:00:00Z'
        }));
        if (options.pendingRestore) return new Promise(resolve => {
          finishRestore = () => resolve(response(401, {error: {code: 'authentication_required'}}));
        });
        return Promise.resolve(response(401, {error: {code: 'authentication_required'}}));
      }
      if (input === '/api/security/first-admin/status') {
        if (options.statusError) return Promise.reject(Error('Setup status unavailable'));
        return Promise.resolve(response(200, {unclaimed: options.unclaimed}));
      }
      if (input === '/api/security/first-admin/claim') {
        return Promise.resolve(options.denied
          ? response(403, {error: {code: 'lan_setup_only', message: 'Trusted LAN required'}})
          : response(201, {status: 'claimed'}));
      }
      if (input === '/api/vdr/status' && options.loginRace) {
        return new Promise(resolve => { finishOldRead = resolve; });
      }
      if (input === '/api/security/browser-sessions') {
        if (options.loginRace || options.interruptedLogin) {
          return new Promise(resolve => { finishLogin = () => resolve(response(200, {
            csrfToken: 'c'.repeat(48), expiresAt: '2099-01-01T00:00:00Z'
          })); });
        }
        if (options.badLogin) return Promise.resolve(response(401, {
          error: {code: 'invalid_credentials', message: 'Invalid credentials'}
        }));
        return Promise.resolve(response(200, {
          csrfToken: 'c'.repeat(48), expiresAt: '2099-01-01T00:00:00Z'
        }));
      }
      throw Error('Unexpected HTTP request: ' + input);
    },
    VdrSuiteClientApi: {requestJson() { return Promise.resolve({}); }}
  };
  context.window = context;
  vm.createContext(context);
  vm.runInContext(source, context);

  async function settle() {
    for (let tick = 0; tick < 120; tick++) await Promise.resolve();
  }
  if (options.pendingRestore) {
    await settle();
    const waiting = document.getElementById('vdr-suite-session-dialog');
    assert(waiting && !waiting.open, 'auth dialog mounted before unrelated scripts finish');
    assert.equal(startup.hidden, false, 'waiting for restore must retain visible startup status');
    assert.equal(requests.filter(r => r.input === '/api/security/browser-sessions/current').length, 1);
    finishRestore();
  }
  await settle();
  await new Promise(resolve => setImmediate(resolve));
  await settle();

  const dialog = document.getElementById('vdr-suite-session-dialog');
  if (options.authenticatedRestore) {
    assert(dialog && !dialog.open);
    assert.equal(startup.hidden, true, 'restored session needs no login or startup status');
    assert.equal(context.VdrSuiteBrowserSession.isAuthenticated(), true);
    assert(!requests.some(r => r.input === '/api/security/first-admin/status'));
    return;
  }
  assert(dialog && dialog.open,
    'modal missing hostname=' + options.hostname +
    ' unclaimed=' + options.unclaimed +
    ' found=' + Boolean(dialog) +
    ' open=' + Boolean(dialog && dialog.open) +
    ' requestPaths=' + requests.map(r => r.input).join(','));
  const form = nodes.find(node => node.tagName === 'FORM');
  const input = name => {
    const found = nodes.find(node => node.name === name);
    assert(found, 'missing ' + name);
    return found;
  };
  const title = document.getElementById('vdr-suite-session-title');
  const submit = nodes.find(node => node.className === 'vss-submit');
  const eye = nodes.find(node => node.className === 'vss-eye');
  const confirmHint = nodes.find(node => node.className === 'vss-password-hint');
  assert(eye && confirmHint, 'Password visibility and inline validation must exist');
  assert.equal(startup.hidden, true, 'startup status must disappear once login is visible');
  const label = name => form.children.find(node => node.tagName === 'LABEL' &&
    node.children[0] && node.children[0].name === name);
  assert.equal(label('displayName').hidden, !options.unclaimed);
  assert.equal(label('confirmPassword').hidden, !options.unclaimed);
  if (options.restoreError) {
    assert(!requests.some(r => r.input === '/api/security/first-admin/status'));
    assert.match(nodes.find(node => node.className === 'vss-message').textContent,
      /Sitzung konnte nicht wiederhergestellt werden/);
  } else assert(requests.some(r => r.input === '/api/security/first-admin/status'));

  if (!options.unclaimed) {
    assert.match(title.textContent, /anmelden/);
    assert(!requests.some(r => r.input === '/api/security/first-admin/claim'));
    input('username').value = 'admin';
    input('password').value = 'meaningful-local-password';
    const oldRead = options.loginRace ? context.fetch('/api/vdr/status') : null;
    form.fire('submit');
    if (options.loginRace) {
      finishOldRead(response(401, {error: {code: 'authentication_required'}}));
      await oldRead;
      finishLogin();
    }
    if (options.interruptedLogin) {
      context.VdrSuiteBrowserSession.clear('logout');
      finishLogin();
      await settle();
      assert.equal(context.VdrSuiteBrowserSession.isAuthenticated(), false);
      assert.equal(dialog.open, true, 'interrupted login must not dismiss the dialog');
      assert.equal(bodyClasses.has('vss-auth-required'), true);
      assert.equal(reloads, 0);
      return;
    }
    await settle();
    assert.equal(context.VdrSuiteBrowserSession.isAuthenticated(), true);
    assert.equal(bodyClasses.has('vss-auth-required'), false);
    assert.equal(dialog.open, false);
    assert.equal(reloads, 0, 'ordinary login must not reload');
    return;
  }
  assert.match(title.textContent, /erstmalig einrichten/);
  assert.equal(submit.disabled, false);
  const order = form.children.filter(child => child.tagName === 'LABEL')
    .map(child => child.children[0].name ||
      (child.children[0].children[0] && child.children[0].children[0].name));
  assert.deepEqual(order, ['username', 'displayName', 'password', 'confirmPassword']);
  assert.equal(input('password').type, 'password');
  eye.fire('click');
  assert.equal(input('password').type, 'text');
  assert.equal(input('confirmPassword').type, 'text');
  eye.fire('click');
  assert.equal(input('password').type, 'password');

  input('username').value = 'admin';
  input('password').value = 'meaningful-local-password';
  input('displayName').value = 'MLD Administrator';
  input('confirmPassword').value = 'incorrect-password';
  input('confirmPassword').fire('input');
  assert.match(confirmHint.textContent, /stimmen nicht überein/);
  input('confirmPassword').value = 'meaningful-local-password';
  input('confirmPassword').fire('input');
  assert.equal(confirmHint.textContent, '');
  form.fire('submit');
  await settle();
  if (options.denied) {
    assert(requests.some(r => r.input === '/api/security/first-admin/claim'));
    assert.equal(context.VdrSuiteBrowserSession.isAuthenticated(), false);
    assert.equal(dialog.open, true);
    assert.equal(reloads, 0, 'denied claim must not reload');
    assert.equal(requests.filter(r => r.input === '/api/security/browser-sessions').length, 0);
    return;
  }

  const claim = requests.find(r => r.input === '/api/security/first-admin/claim');
  assert(claim);
  assert.equal(claim.config.method, 'POST');
  assert.equal(claim.config.cache, 'no-store');
  assert.equal(claim.config.credentials, 'same-origin');
  assert.equal(claim.config.headers['Content-Type'], 'application/json');
  assert.deepEqual(JSON.parse(claim.config.body), {
    loginName: 'admin',
    password: 'meaningful-local-password',
    displayName: 'MLD Administrator'
  });
  assert.equal(input('password').value, '');
  assert.equal(input('confirmPassword').value, '');
  const login = requests.find(r => r.input === '/api/security/browser-sessions');
  assert(login && login.config.headers.Authorization.startsWith('Basic '));
  if (options.badLogin) {
    await settle();
    const message = nodes.find(node => node.className === 'vss-message');
    assert.match(message.textContent, /Benutzername oder Passwort ist falsch/);
    assert(!message.textContent.includes('Invalid credentials'));
    assert.equal(context.VdrSuiteBrowserSession.isAuthenticated(), false);
    assert.equal(reloads, 0, 'failed automatic login must not reload');
    assert.equal(dialog.open, true);
    assert.match(title.textContent, /anmelden/);
    options.badLogin = false;
    input('password').value = 'meaningful-local-password';
    form.fire('submit');
    await settle();
    assert.equal(requests.filter(r => r.input === '/api/security/first-admin/claim').length, 1,
      'manual login after a successful claim must never repeat the claim');
    assert.equal(requests.filter(r => r.input === '/api/security/browser-sessions').length, 2);
  }
  assert.equal(context.VdrSuiteBrowserSession.isAuthenticated(), true);
  assert.equal(dialog.open, false);
  assert.equal(reloads, 1, 'first-admin completion must reload once after authenticated login');
  await settle();
  assert.equal(reloads, 1);
}

(async () => {
  await scenario({unclaimed: true, hostname: '192.168.178.20'});
  await scenario({unclaimed: false, hostname: '192.168.178.20'});
  await scenario({authenticatedRestore: true, hostname: '192.168.178.20'});
  await scenario({unclaimed: false, hostname: '192.168.178.20', restoreError: true});
  await scenario({unclaimed: false, hostname: '192.168.178.20', statusError: true});
  await scenario({unclaimed: false, hostname: '192.168.178.20', earlyMount: true, pendingRestore: true});
  await scenario({unclaimed: false, hostname: '192.168.178.20', loginRace: true});
  await scenario({unclaimed: false, hostname: '192.168.178.20', interruptedLogin: true});
  await scenario({unclaimed: true, hostname: 'mld.local', denied: true});
  await scenario({unclaimed: true, hostname: '192.168.178.20', badLogin: true});
  console.log('FIRST_ADMIN_WEB_SETUP=PASS');
})().catch(error => {
  console.error(error);
  process.exitCode = 1;
});
