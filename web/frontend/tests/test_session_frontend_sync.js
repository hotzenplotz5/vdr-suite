'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const source = fs.readFileSync(
  path.join(__dirname, '..', 'api', 'session-frontend-sync.js'),
  'utf8'
);

function createRuntime(options = {}) {
  let subscriber = null;
  let backendRefreshes = 0;
  let reloads = 0;
  let timers = 0;
  let subscriptions = 0;
  const documentListeners = {};

  const context = {
    window: null,
    Boolean,
    Object,
    console,
    document: {
      readyState: options.readyState || 'loading',
      visibilityState: 'visible',
      addEventListener(type, listener) {
        documentListeners[type] = listener;
      }
    },
    location: {
      reload() {
        reloads += 1;
      }
    },
    setTimeout() {
      timers += 1;
      return timers;
    },
    loadBackendSelection() {
      backendRefreshes += 1;
    },
    VdrSuiteBrowserSession: {
      subscribe(listener) {
        subscriptions += 1;
        subscriber = listener;
        listener({authenticated: false, reason: ''});
        return function () {};
      }
    }
  };

  const owner = context.VdrSuiteBrowserSession;
  if (options.late || options.missing) delete context.VdrSuiteBrowserSession;
  context.window = context;
  vm.createContext(context);
  vm.runInContext(source, context);

  if (context.document.readyState === 'loading') {
    assert.strictEqual(typeof documentListeners.DOMContentLoaded, 'function');
    if (options.late) context.VdrSuiteBrowserSession = owner;
    context.document.readyState = 'interactive';
    documentListeners.DOMContentLoaded();
  } else {
    assert.strictEqual(documentListeners.DOMContentLoaded, undefined);
  }
  assert.strictEqual(typeof subscriber, options.missing ? 'object' : 'function');
  assert.strictEqual(subscriptions, options.missing ? 0 : 1);
  assert.strictEqual(timers, 0);
  assert.strictEqual(backendRefreshes, 0);
  assert.strictEqual(reloads, 0);

  return {
    context,
    sessionChanged(state) {
      subscriber(state);
    },
    backendRefreshes() {
      return backendRefreshes;
    },
    reloads() {
      return reloads;
    }
  };
}

const runtime = createRuntime();

runtime.sessionChanged({authenticated: true, reason: ''});
assert.strictEqual(runtime.backendRefreshes(), 1);
assert.strictEqual(runtime.reloads(), 0);

runtime.sessionChanged({authenticated: true, reason: ''});
assert.strictEqual(runtime.backendRefreshes(), 1);
assert.strictEqual(runtime.reloads(), 0);

runtime.sessionChanged({authenticated: false, reason: 'logout'});
assert.strictEqual(runtime.backendRefreshes(), 1);
assert.strictEqual(runtime.reloads(), 1);

runtime.sessionChanged({authenticated: false, reason: 'logout'});
assert.strictEqual(runtime.reloads(), 1);

const leavingRuntime = createRuntime();
leavingRuntime.sessionChanged({authenticated: true, reason: ''});
leavingRuntime.context.document.visibilityState = 'hidden';
leavingRuntime.sessionChanged({authenticated: false, reason: 'authentication_required'});
assert.strictEqual(leavingRuntime.backendRefreshes(), 1);
assert.strictEqual(leavingRuntime.reloads(), 0);

// The canonical production composition loads the BrowserSession owner first.
const frontend = path.resolve(__dirname, '..');
const root = path.resolve(frontend, '..', '..');
const html = fs.readFileSync(path.join(frontend, 'index.html'), 'utf8');
const routes = fs.readFileSync(path.join(root, 'core/http/src/TestHttpServerPaths.inc'), 'utf8');
const clientIndex = html.indexOf('../frontend/api/client-api.js');
const playbackIndex = html.indexOf('../frontend/channel-day-program.js');
assert.ok(clientIndex >= 0 && playbackIndex > clientIndex);
assert.ok(routes.includes('"/frontend/api/client-api.js", "api/client-api.js", "application/javascript; charset=utf-8", "api/live-remote-client-api.js"'));
assert.ok(routes.includes('"/frontend/channel-day-program.js", "channel-day-program.js", "application/javascript; charset=utf-8", "api/session-frontend-sync.js"'));
const early = createRuntime({late: true});
early.sessionChanged({authenticated: true});
assert.strictEqual(early.backendRefreshes(), 1);
const deferred = createRuntime({readyState: 'complete'});
deferred.sessionChanged({authenticated: true});
assert.strictEqual(deferred.backendRefreshes(), 1);
createRuntime({missing: true});
createRuntime({missing: true, readyState: 'complete'});

console.log('session frontend synchronization ok');
