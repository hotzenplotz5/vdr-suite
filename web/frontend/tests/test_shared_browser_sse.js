'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const code = fs.readFileSync(path.join(__dirname, '..', 'api',
  'live-remote-client-api.js'), 'utf8');
const physical = [];
const cacheEvents = [];
const connectionEvents = [];
let checks = 0, verificationStatus = 200, malformed = false;
let token = 'a'.repeat(40);
class FakeEventSource {
  constructor(url, options) {
    assert.strictEqual(url, '/api/vdr/live');
    assert.strictEqual(options.withCredentials, true);
    this.listeners = {};
    this.closed = false;
    physical.push(this);
  }
  addEventListener(type, callback) {
    (this.listeners[type] ||= []).push(callback);
  }
  emit(type, event = {data: '{}'}) {
    (this.listeners[type] || []).forEach(fn => fn(event));
    if (type === 'open' && this.onopen) this.onopen(event);
    if (type === 'error' && this.onerror) this.onerror(event);
  }
  close() { this.closed = true; }
}
const window = {
  EventSource: FakeEventSource,
  VdrSuiteConnection: {live: type => connectionEvents.push(type)},
  VdrSuiteHomeCache: {sessionBoundary() {}, liveEvent(type, event) {
    cacheEvents.push(type);
    return type === 'update' && event.data === 'gap-test';
  }},
  VdrSuiteClientApi: {requestJson() { return Promise.resolve({}); }},
  fetch: async function (url, options) {
    if (url === '/api/security/browser-sessions/current') {
      checks++;
      assert.strictEqual(options.method, 'GET');
      assert.strictEqual(options.cache, 'no-store');
      return {ok: verificationStatus === 200, status: verificationStatus, text: async () =>
        JSON.stringify(malformed ? {} : verificationStatus === 401 ? {error:{code:'session_revoked'}} : {csrfToken: token, expiresAt: '2099-01-01T00:00:00Z'})};
    }
    if (url === '/api/security/browser-sessions/logout') {
      return {ok: true, status: 204, text: async () => ''};
    }
    throw new Error('unexpected request ' + url);
  },
  setTimeout() { return 1; },
  clearTimeout() {},
  console
};
window.window = window;
vm.runInNewContext(code, {window, console, Promise, Date, setTimeout, clearTimeout});
const client = window.VdrSuiteClientApi;
const session = window.VdrSuiteBrowserSession;


// Exercise the actual legacy EPG subscription in the existing shared
// physical EventSource/session composition, not a separate event mock.
const epgSource = fs.readFileSync(path.join(__dirname, '..', 'epg-cache.js'), 'utf8');
const epgStart = epgSource.indexOf('let cachedEpgChangeSource = null;');
const epgEnd = epgSource.indexOf('function frontendSelectedBackendId()', epgStart);
assert(epgStart >= 0 && epgEnd > epgStart);
assert(!epgSource.includes('cachedEpgPollChangeFeedOnce'));
assert(!epgSource.includes("fetchJsonOrThrow('/api/vdr/changes')"));
const epgSection = epgSource.slice(epgStart, epgEnd);

async function testLegacyEpgConsumer() {
  const calls = [];
  let backend = 'default';
  const status = {className: '', textContent: ''};
  const listeners = {};
  const document = {hidden: false, getElementById: () => status,
    addEventListener(type, callback) { listeners[type] = callback; }};
  const genreHints = [], epgHints = [];
  window.VdrSuiteGenres = {invalidateLive(backend, domains) { genreHints.push([backend, [...domains]]); }};
  window.VdrSuiteHomeLiveHero = {
    invalidateLive(domains) {
      if (domains.has('channels')) calls.push('channels');
      else if (domains.has('events')) calls.push('events');
    }
  };
  const ctx = vm.createContext({window, document, Promise, Set,
    selectedModule: 'overview', frontendSelectedBackendId: () => backend,
    loadTimers: () => calls.push('timers'), loadRecordings: () => calls.push('recordings'),
    refreshEpgTimelineFromLive: domains => epgHints.push([...domains]),
    refreshSearchTimersFromLive: () => calls.push('searchtimers')});
  const before = physical.length;
  vm.runInContext(epgSection, ctx);
  assert.strictEqual(physical.length, before, 'no unauthorized connection');
  await session.restore();
  assert.strictEqual(physical.length, before + 1);
  const source = physical.at(-1);
  const rail = client.createClientLiveUpdateSource();
  assert.strictEqual(physical.length, before + 1, 'EPG shares the rail socket');
  const emit = (sequenceNumber, backendId, changedDomains) => source.emit('update',
    {data: JSON.stringify({sequenceNumber, backendId, changedDomains})});
  source.emit('open');
  source.emit('resync', {data:'{"reason":"initial","latestSequenceNumber":5}'});
  await Promise.resolve();
  assert.deepStrictEqual(calls.splice(0), ['channels']);
  emit(6,'other',['channels']);
  emit(7,'default',['recordings']);
  emit(8,'default',['events']);
  emit(9,'default',['channels']);
  emit(9,'default',['channels']);
  await Promise.resolve();
  assert.deepStrictEqual(calls.splice(0), ['channels'], 'burst and backend filtering');
  assert.strictEqual(genreHints.length, 2);
  assert.strictEqual(genreHints[1][0], 'default');
  assert(genreHints[1][1].includes('events'));
  assert.strictEqual(epgHints.length, 2);
  assert(epgHints[1].includes('events'));
  source.emit('error'); source.emit('open');
  await Promise.resolve();
  assert.deepStrictEqual(calls, [], 'normal reconnect with no changes');
  ctx.selectedModule = 'timers';
  document.hidden = true;
  emit(10,'default',['timers']);
  await Promise.resolve();
  assert.deepStrictEqual(calls, []);
  document.hidden = false; listeners.visibilitychange();
  await Promise.resolve();
  assert.deepStrictEqual(calls.splice(0), ['timers']);
  document.hidden = true;
  emit(11,'default',['timers']);
  backend = 'other';
  document.hidden = false; listeners.visibilitychange();
  await Promise.resolve();
  assert.deepStrictEqual(calls, [], 'old backend cannot refresh new view');
  source.emit('resync', {data:'{"reason":"epoch_changed","latestSequenceNumber":1}'});
  await Promise.resolve();
  assert.deepStrictEqual(calls.splice(0), ['timers']);
  ctx.selectedModule = 'recordings2';
  emit(2,'other',['recordings']);
  await Promise.resolve();
  assert.deepStrictEqual(calls, [], 'dedicated owner is not reloaded');
  ctx.selectedModule = 'recordings';
  emit(3,'other',['recordings']);
  await Promise.resolve();
  assert.deepStrictEqual(calls.splice(0), ['recordings']);
  ctx.selectedModule = 'searchtimers';
  emit(4,'other',['searchtimers']);
  await Promise.resolve();
  assert.deepStrictEqual(calls.splice(0), ['searchtimers']);
  await session.logout();
  assert(source.closed);
  rail.close();
  emit(4,'other',['recordings']);
  await Promise.resolve();
  assert.deepStrictEqual(calls, [], 'logout discards old source');
}

(async function () {
  await session.restore();
  const before = checks;
  assert.strictEqual(await session.verifyConnection(), true);
  assert.strictEqual(checks, before + 1, 'recovery reads the actual server even while authenticated');
  verificationStatus = 503;
  assert.strictEqual(await session.verifyConnection(), false);
  verificationStatus = 401;
  assert.strictEqual(await session.verifyConnection(), true, 'canonical revoked session permits normal login bootstrap');
  verificationStatus = 200; malformed = true;
  assert.strictEqual(await session.verifyConnection(), false);
  malformed = false;
  const one = client.createClientLiveUpdateSource();
  const two = client.createClientLiveUpdateSource();
  assert(one && two);
  assert.strictEqual(physical.length, 1, 'rails share a single browser socket');
  let first = 0;
  let second = 0;
  let reconnect = 0;
  one.addEventListener('update', () => first++);
  two.addEventListener('update', () => second++);
  two.onopen = () => reconnect++;
  physical[0].emit('update');
  physical[0].emit('open');
  assert.deepStrictEqual([first, second, reconnect], [1, 1, 1]);
  assert.deepStrictEqual(cacheEvents, ['update', 'open'], 'one observer, not one per rail');
  assert.deepStrictEqual(connectionEvents, ['open']);

  one.close();
  assert.strictEqual(physical[0].closed, false,
    'closing one rail must not disconnect the other');
  physical[0].emit('update');
  assert.deepStrictEqual([first, second], [1, 2]);

  two.close();
  assert.strictEqual(physical[0].closed, true,
    'last subscriber must release the physical connection');
  const three = client.createClientLiveUpdateSource();
  assert.strictEqual(physical.length, 2);
  let resync = 0;
  three.addEventListener('resync', () => resync++);
  token = 'b'.repeat(40);
  session.clear('session_revoked');
  assert.strictEqual(physical[1].closed, true);
  assert.strictEqual(three.closed, false,
    'existing rail handles must survive logout without a live socket');
  assert.strictEqual(client.createClientLiveUpdateSource(), null);

  await session.restore();
  assert.strictEqual(physical.length, 3,
    'the surviving rail reconnects after a successful new session');
  assert.strictEqual(resync, 1, 'old actor readback must be invalidated');
  const four = client.createClientLiveUpdateSource();
  assert(four);
  assert.strictEqual(physical.length, 3);
  let fourth = 0;
  four.addEventListener('resync', () => fourth++);
  physical[2].emit('resync');
  assert.strictEqual(fourth, 1);
  assert.strictEqual(resync, 2);
  physical[2].emit('update', {data:'gap-test', lastEventId:'sse_test:9'});
  assert.strictEqual(resync, 3, 'client gap reuses existing resync handler');
  assert.strictEqual(fourth, 2);
  await session.logout();
  assert(cacheEvents.includes('close'));
  assert(physical[2].closed);
  three.close();
  four.close();
  await testLegacyEpgConsumer();
  console.log('test_shared_browser_sse passed');
})().catch(error => { console.error(error); process.exitCode = 1; });
