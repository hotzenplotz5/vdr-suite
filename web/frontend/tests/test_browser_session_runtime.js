'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');
const {TextEncoder} = require('util');

const source = fs.readFileSync(
  path.join(__dirname, '..', 'api', 'live-remote-client-api.js'),
  'utf8'
);
const baseClientSource = fs.readFileSync(
  path.join(__dirname, '..', 'api', 'client-api.js'),
  'utf8'
);

assert(source.includes("const LOGIN_PATH = '/api/security/browser-sessions'"));
assert(source.includes("const LOGOUT_PATH = '/api/security/browser-sessions/logout'"));
assert(source.includes("const RESTORE_PATH = '/api/security/browser-sessions/current'"));
assert(source.includes("const CSRF_HEADER = 'X-CSRF-Token'"));
assert(source.includes('sessionApi.csrfHeaders()'));
assert(source.includes('restore: restore'));
assert(!source.includes('localStorage'));
assert(!source.includes('sessionStorage'));
assert(!source.includes('indexedDB'));
assert(!source.includes('document.cookie'));
assert(!source.includes("global.addEventListener('pagehide'"));
assert(source.includes("global.addEventListener('pageshow'"));
assert(source.includes("button.id = 'vdr-suite-session-button'"));
assert(source.includes("password.type = 'password'"));
assert(source.includes("body.vss-auth-required>main{display:none!important}"));
assert(source.includes('subscribe(applyAuthenticationPresentation)'));
assert(source.includes('function openLoginDialog()'));
assert(source.includes("dialog.addEventListener('cancel'"));

function response(status, payload) {
  const text = payload === null || payload === undefined
    ? ''
    : JSON.stringify(payload);

  function build() {
    return {
      status,
      ok: status >= 200 && status < 300,
      text() {
        return Promise.resolve(text);
      },
      clone() {
        return build();
      }
    };
  }

  return build();
}

const fetchQueue = [];
const fetchRequests = [];
const apiRequests = [];
const globalListeners = {};
const cacheBoundaries = [];

const document = {
  readyState: 'complete',
  documentElement: {lang: 'de'},
  head: {appendChild() {}},
  body: {appendChild() {}},
  querySelector() { return null; },
  getElementById() { return null; },
  createElement() {
    return {
      className: '',
      classList: {toggle() {}, add() {}, remove() {}},
      setAttribute() {},
      append() {},
      appendChild() {},
      addEventListener() {},
      removeAttribute() {},
      focus() {},
      style: {},
      textContent: '',
      value: ''
    };
  }
};

const baseApi = Object.freeze({
  requestJson(url, options) {
    apiRequests.push({url, options});
    return Promise.resolve({success: true});
  }
});

const context = {
  window: null,
  document,
  console,
  Date,
  Error,
  JSON,
  Math,
  Number,
  Object,
  Promise,
  String,
  Array,
  TextEncoder,
  setTimeout,
  clearTimeout,
  btoa(value) {
    return Buffer.from(value, 'binary').toString('base64');
  },
  addEventListener(type, listener) {
    globalListeners[type] = listener;
  },
  fetch(input, init) {
    fetchRequests.push({input, init});
    if (!fetchQueue.length) {
      return Promise.reject(new Error('No mocked fetch response queued'));
    }
    return Promise.resolve(fetchQueue.shift());
  },
  VdrSuiteClientApi: baseApi,
  VdrSuiteHomeCache: {sessionBoundary(retainMedia) { cacheBoundaries.push(retainMedia); }}
};
context.window = context;

const recoveredToken = 'r'.repeat(86);
fetchQueue.push(response(200, {
  csrfToken: recoveredToken,
  expiresAt: '2099-01-01T00:00:00Z',
  requestId: 'req-restore'
}));

vm.createContext(context);
vm.runInContext(source, context);

assert(context.VdrSuiteBrowserSession);
assert.strictEqual(typeof context.VdrSuiteBrowserSession.restore, 'function');
assert.deepStrictEqual(
  JSON.parse(JSON.stringify(context.VdrSuiteBrowserSession.snapshot())),
  {authenticated: false, expiresAt: '', reason: ''}
);

(async function () {
  const restored = await context.VdrSuiteBrowserSession.restore();
  assert.strictEqual(restored.authenticated, true);
  assert.strictEqual(fetchRequests[0].input, '/api/security/browser-sessions/current');
  assert.strictEqual(fetchRequests[0].init.method, 'GET');
  assert.strictEqual(fetchRequests[0].init.cache, 'no-store');
  assert.strictEqual(fetchRequests[0].init.credentials, 'same-origin');
  assert.deepStrictEqual(
    JSON.parse(JSON.stringify(context.VdrSuiteBrowserSession.csrfHeaders())),
    {'X-CSRF-Token': recoveredToken}
  );

  await context.VdrSuiteClientApi.fetchClientRemoteAction({
    payload: {
      backendId: 'default',
      operationId: 'restored-session-remote',
      action: 'ok'
    },
    headers: {'X-CSRF-Token': 'caller-must-not-override'}
  });
  assert.strictEqual(apiRequests.length, 1);
  assert.strictEqual(apiRequests[0].url, '/api/vdr/remote/actions');
  assert.strictEqual(
    apiRequests[0].options.headers['X-CSRF-Token'],
    recoveredToken
  );

  assert.strictEqual(globalListeners.pagehide, undefined);
  assert.strictEqual(typeof globalListeners.pageshow, 'function');
  const requestCountBeforePageShow = fetchRequests.length;
  globalListeners.pageshow({persisted: true});
  assert.strictEqual(fetchRequests.length, requestCountBeforePageShow);
  assert.strictEqual(context.VdrSuiteBrowserSession.isAuthenticated(), true);

  fetchQueue.push(response(204, null));
  await context.VdrSuiteBrowserSession.logout();
  assert.deepStrictEqual(cacheBoundaries, [true, true], 'normal logout fences but retains scoped media');
  assert.strictEqual(fetchRequests[1].input, '/api/security/browser-sessions/logout');
  assert.strictEqual(
    fetchRequests[1].init.headers['X-CSRF-Token'],
    recoveredToken
  );
  assert.strictEqual(context.VdrSuiteBrowserSession.isAuthenticated(), false);
  assert.deepStrictEqual(
    JSON.parse(JSON.stringify(context.VdrSuiteBrowserSession.csrfHeaders())),
    {}
  );

  await assert.rejects(
    context.VdrSuiteClientApi.fetchClientRemoteAction({
      payload: {
        backendId: 'default',
        operationId: 'logged-out-remote',
        action: 'ok'
      }
    }),
    function (error) {
      return error.message.includes('Bitte anmelden');
    }
  );
  assert.strictEqual(apiRequests.length, 1);

  const firstToken = 'c'.repeat(48);
  fetchQueue.push(response(200, {
    csrfToken: firstToken,
    expiresAt: '2099-01-01T00:00:00Z',
    requestId: 'req-login'
  }));
  const signedIn = await context.VdrSuiteBrowserSession.login(
    'vdr-suite',
    'secret-password'
  );
  assert.strictEqual(signedIn.authenticated, true);
  assert.deepStrictEqual(cacheBoundaries, [true, true, true, true], 'login also fences both boundaries');
  assert.strictEqual(
    Object.prototype.hasOwnProperty.call(signedIn, 'csrfToken'),
    false
  );
  assert.strictEqual(fetchRequests[2].input, '/api/security/browser-sessions');
  assert.strictEqual(fetchRequests[2].init.method, 'POST');
  assert.strictEqual(
    Buffer.from(
      fetchRequests[2].init.headers.Authorization.slice('Basic '.length),
      'base64'
    ).toString('utf8'),
    'vdr-suite:secret-password'
  );

  const structuredErrorContext = {
    window: null,
    URLSearchParams,
    fetch() {
      return Promise.resolve(response(403, {
        error: {
          code: 'permission_denied',
          message: 'Remote permission denied'
        }
      }));
    }
  };
  structuredErrorContext.window = structuredErrorContext;
  vm.createContext(structuredErrorContext);
  vm.runInContext(baseClientSource, structuredErrorContext);

  await assert.rejects(
    structuredErrorContext.VdrSuiteClientApi.requestJson('/api/test'),
    function (error) {
      return error.message === 'Remote permission denied';
    }
  );

  fetchQueue.push(response(401, {
    error: {
      code: 'credential_revoked',
      message: 'The authenticated identity is no longer active'
    }
  }));
  const denied = await context.fetch('/api/vdr/status', {
    credentials: 'same-origin'
  });
  assert.strictEqual(denied.status, 401);
  assert.strictEqual(cacheBoundaries.at(-1), false, 'credential revocation still purges media');
  assert.strictEqual(context.VdrSuiteBrowserSession.isAuthenticated(), false);
  assert.strictEqual(
    context.VdrSuiteBrowserSession.snapshot().reason,
    'credential_revoked'
  );
  assert(
    context.VdrSuiteBrowserSession.lastSecurityMessage().includes('widerrufen')
  );

  const secondRecoveredToken = 's'.repeat(86);
  fetchQueue.push(response(200, {
    csrfToken: secondRecoveredToken,
    expiresAt: '2099-01-01T00:00:00Z'
  }));
  const recoveredAgain = await context.VdrSuiteBrowserSession.restore();
  assert.strictEqual(recoveredAgain.authenticated, true);
  assert.strictEqual(fetchRequests[4].input, '/api/security/browser-sessions/current');
  assert.deepStrictEqual(
    JSON.parse(JSON.stringify(context.VdrSuiteBrowserSession.csrfHeaders())),
    {'X-CSRF-Token': secondRecoveredToken}
  );

  // A startup restore may still be in flight when the user submits login.
  // Test both completion orders; the old anonymous 401 must never clear
  // the new session or make login resolve to an anonymous state.
  function deferred() {
    let resolve, reject;
    const promise = new Promise((ok, fail) => { resolve = ok; reject = fail; });
    return {promise, resolve, reject};
  }
  const session = context.VdrSuiteBrowserSession;
  const anonymous = () => response(401, {error: {code: 'authentication_required'}});
  const signedInResponse = token => response(200, {
    csrfToken: token, expiresAt: '2099-01-01T00:00:00Z'
  });
  for (const restoreFirst of [true, false]) {
    session.clear('test_race');
    const oldRestore = deferred(), newLogin = deferred();
    fetchQueue.push(oldRestore.promise, newLogin.promise);
    const restoring = session.restore();
    const signingIn = session.login('vdr-suite', 'secret-password');
    const token = (restoreFirst ? 'a' : 'b').repeat(48);
    if (restoreFirst) {
      oldRestore.resolve(anonymous());
      await restoring;
    }
    newLogin.resolve(signedInResponse(token));
    assert.strictEqual((await signingIn).authenticated, true,
      'older anonymous response must not invalidate an in-flight login');
    if (!restoreFirst) {
      oldRestore.resolve(anonymous());
      await restoring;
    }
    assert.strictEqual(session.isAuthenticated(), true,
      'late anonymous restore must not clear the new session');
    assert.strictEqual(session.csrfHeaders()['X-CSRF-Token'], token);
  }

  // Old authenticated API requests can also finish after logout/re-login.
  const oldRead = deferred();
  fetchQueue.push(oldRead.promise);
  const oldReadResult = context.fetch('/api/vdr/status');
  session.clear('logout');
  const latestToken = 'n'.repeat(48);
  fetchQueue.push(signedInResponse(latestToken));
  await session.login('vdr-suite', 'secret-password');
  oldRead.resolve(response(403, {error: {code: 'session_revoked'}}));
  assert.strictEqual((await oldReadResult).status, 403);
  assert.strictEqual(session.isAuthenticated(), true);
  assert.strictEqual(session.csrfHeaders()['X-CSRF-Token'], latestToken);

  // A superseded restore transport failure must not reject into app.js's
  // anonymous bootstrap error handler after a successful login.
  session.clear('test_restore_failure');
  const staleRestore = deferred();
  fetchQueue.push(staleRestore.promise);
  const staleRestoreResult = session.restore();
  fetchQueue.push(signedInResponse(latestToken));
  await session.login('vdr-suite', 'secret-password');
  staleRestore.reject(new Error('old network failure'));
  assert.strictEqual((await staleRestoreResult).authenticated, true);

  // Current authenticated revocation must still clear protected state.
  fetchQueue.push(response(401, {error: {code: 'session_revoked'}}));
  await context.fetch('/api/vdr/status');
  assert.strictEqual(session.isAuthenticated(), false);
  assert.strictEqual(session.snapshot().reason, 'session_revoked');
  assert.deepStrictEqual(JSON.parse(JSON.stringify(session.csrfHeaders())), {});
  fetchQueue.push(Promise.reject(new Error('current network failure')));
  await assert.rejects(session.restore(), /current network failure/);

  context.VdrSuiteBrowserSession.clear('test_complete');
  console.log('browser session frontend runtime ok');
}()).catch(function (error) {
  console.error(error);
  process.exitCode = 1;
});