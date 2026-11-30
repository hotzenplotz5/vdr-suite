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
    assert.strictEqual(url, '/api/v1/browser/events');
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
  // Exercise the actual legacy bundle appended to channel-logos.js by the
  // HTTP asset table, through the same shared transport used by the rails.
  const routes = fs.readFileSync(path.join(__dirname, '..', '..', '..',
    'core', 'http', 'src', 'TestHttpServerPaths.inc'), 'utf8');
  assert(routes.includes('"/frontend/channel-logos.js", "channel-logos.js", "application/javascript; charset=utf-8", "epg-cache.js"'));
  const epg = fs.readFileSync(path.join(__dirname, '..', 'epg-cache.js'), 'utf8');
  assert(!epg.includes('/api/vdr/changes'));
  assert(!epg.includes('setInterval('));
  const elements = new Map();
  const append = node => { if (node.id) elements.set(node.id, node); };
  const doc = {getElementById: id => elements.get(id) || null,
    createElement: () => ({}), head: {appendChild: append},
    body: {appendChild: append}};
  let timers = 0, channels = 0, programmes = 0;
  window.VdrSuiteHomeLiveHero = {refresh() { channels++; },
    refreshPrograms() { programmes++; }};
  const context = {window, document: doc, selectedModule: 'overview',
    selectedBackendId: 'living-room', selectedBackend: null,
    loadChannels() {}, loadTimers() { timers++; },
    setInterval() { assert.fail('legacy polling'); },
    fetch() { assert.fail('legacy HTTP request'); }};
  vm.runInNewContext(epg, context);
  assert.strictEqual(physical.length, 3, 'no SSE before authentication');
  await session.restore();
  assert.strictEqual(physical.length, 4, 'authenticated EPG subscriber');
  const rail = client.createClientLiveUpdateSource();
  assert(rail);
  assert.strictEqual(physical.length, 4, 'legacy bundle shares the existing socket');
  const socket = physical[3];
  const update = (sequenceNumber, backendId, changedDomains) =>
    socket.emit('update', {data: JSON.stringify({sequenceNumber, backendId, changedDomains})});
  socket.emit('open');
  update(1, 'other', ['events']);
  assert.strictEqual(programmes, 0, 'other backend');
  update(2, 'living-room', ['events']);
  update(2, 'living-room', ['events']);
  assert.strictEqual(programmes, 1, 'event and duplicate replay');
  update(3, 'living-room', ['channels', 'events']);
  assert.strictEqual(channels, 1, 'channels refresh');
  context.selectedModule = 'timers';
  update(4, 'living-room', ['timers']);
  assert.strictEqual(timers, 1, 'timers refresh');
  socket.emit('error');
  socket.emit('open');
  socket.emit('open');
  assert.strictEqual(timers, 2, 'one reconnect read');
  socket.emit('resync');
  update(1, 'living-room', ['timers']);
  assert.strictEqual(timers, 4, 'resync and sequence reset');
  await session.logout();
  assert(socket.closed);
  update(9, 'living-room', ['timers']);
  assert.strictEqual(timers, 4, 'old socket cannot dispatch');
  rail.close();
  await session.restore();
  assert.strictEqual(physical.length, 5, 'relogin restores the EPG subscription');
  // Run the actual frozen production Client API and historical bundle together.
  // The explicit detail action must retain its CSRF-protected one-shot refresh.
  const calls = [];
  let rejectRefresh = false;
  const readWindow = {
    VdrSuiteBrowserSession: {csrfHeaders: () => ({'X-CSRF-Token': 'test-token'})},
    VdrSuitePublicV1Client: {createClient() {
      return {async getChannels(options) {
        calls.push({type: 'catalog', query: JSON.parse(JSON.stringify(options.query))});
        return {items: [{backendId: 'living-room', channelId: 'C-1', channelNumber: 1, groupName: 'TV'}],
          page: {hasMore: false, nextCursor: null},
          meta: {partial: false, sources: [{backendId: 'living-room', state: 'ok'}]}};
      }};
    }}
  };
  let renderedChannels;
  const readContext = {window: readWindow, document: doc, selectedModule: 'channels',
    selectedBackendId: 'living-room', selectedBackend: null, URLSearchParams,
    loadChannels() {}, renderModuleLoading() {}, renderModuleError(message, error) { throw error; },
    renderChannelList(data) { renderedChannels = data; }, requestAnimationFrame() {},
    fetch: async (url, options) => {
      calls.push({type: options.method, url, headers: options.headers});
      const denied = rejectRefresh && options.method === 'POST';
      return {ok: !denied, status: denied ? 403 : 200,
        text: async () => JSON.stringify(denied ? {error: {code: 'permission_denied'}} :
          {events: [{id: 'event-1'}]})};
    }};
  const clientCode = fs.readFileSync(path.join(__dirname, '..', 'api', 'client-api.js'), 'utf8');
  vm.runInNewContext(clientCode, readContext);
  vm.runInNewContext(epg, readContext);
  readContext.renderCachedEpgChannelProgress = () => {};
  const page = await readContext.loadCachedNowNextEvents('living-room');
  assert.strictEqual(page.events[0].id, 'event-1');
  assert.strictEqual(calls.length, 1);
  assert.strictEqual(calls[0].type, 'GET');
  assert.match(calls[0].url, /^\/api\/v1\/browser\/epg\/now-next\?backend=living-room&fromTime=\d+&limit=1000$/);
  const detail = await readContext.loadCachedChannelEvents('living-room', 'C-1');
  assert.strictEqual(detail.events[0].id, 'event-1');
  assert.strictEqual(calls.length, 3);
  assert.strictEqual(calls[1].type, 'POST');
  assert.strictEqual(calls[1].url, '/api/epg/cache/refresh?backend=living-room&channelId=C-1&from=-1&chevents=10');
  assert.strictEqual(calls[1].headers['X-CSRF-Token'], 'test-token');
  assert.strictEqual(calls[2].type, 'GET');
  assert.match(calls[2].url, /^\/api\/v1\/browser\/epg\/now-next\?backend=living-room&channelId=C-1&fromTime=\d+&limit=10$/);
  rejectRefresh = true;
  await assert.rejects(readContext.loadCachedChannelEvents('living-room', 'C-2'),
    error => error.status === 403 && error.code === 'permission_denied');
  assert.strictEqual(calls.length, 4);
  assert.strictEqual(calls[3].type, 'POST');
  readContext.loadChannels();
  await new Promise(resolve => setImmediate(resolve));
  assert.strictEqual(calls.length, 5);
  assert.deepStrictEqual(calls[4], {type: 'catalog',
    query: {backendIds: ['living-room'], view: 'catalog'}});
  assert.strictEqual(renderedChannels.channels[0].id, 'C-1');
  assert.strictEqual(renderedChannels.channels[0].number, 1);
  assert.strictEqual(renderedChannels.channels[0].group, 'TV');
  await session.logout();
  assert(physical[4].closed);
  console.log('test_shared_browser_sse passed');
})().catch(error => { console.error(error); process.exitCode = 1; });
