'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const frontendRoot = path.join(__dirname, '..');
const appSource = fs.readFileSync(path.join(frontendRoot, 'app.js'), 'utf8');

const start = appSource.indexOf('function loadBackendSelection()');
const end = appSource.indexOf('// Phase 58.90b:', start);
assert(start >= 0 && end > start, 'authenticated frontend bootstrap source block must be discoverable');

const bootstrapSource = appSource.slice(start, end);
// Include the real native-EPG session owner and operation registry, rather
// than hiding logout cleanup behind a stub in this isolated source fixture.
const guideStart = appSource.indexOf('let nativeGuideSettings = null;');
const guideEnd = appSource.indexOf('// Browser-local DVB mapping evidence.', guideStart);
const registryStart = appSource.indexOf('const dvbGuideOperations = new Map();');
const registryEnd = appSource.indexOf('\n', registryStart);
assert(guideStart >= 0 && guideEnd > guideStart && registryStart >= 0 && registryEnd > registryStart);
const guideLifecycle = appSource.slice(guideStart, guideEnd) + appSource.slice(registryStart, registryEnd);
assert(bootstrapSource.includes('window.VdrSuiteBrowserSession'));
assert(bootstrapSource.includes('session.subscribe(synchronizeBrowserSessionFrontend)'));
assert(bootstrapSource.includes('session.restore()'));
assert(bootstrapSource.includes("credentials: 'same-origin'"));
assert(bootstrapSource.includes('renderAuthenticationRequiredFrontend()'));

function node() {
  return {
    hidden: false,
    className: '',
    textContent: '',
    disabled: false,
    children: [],
    replaceChildren() {
      this.children = Array.from(arguments);
    },
    appendChild(child) {
      this.children.push(child);
      return child;
    }
  };
}

const statusElement = node();
const backendsElement = node();
const detailMetaElement = node();
const detailDataElement = node();
const refreshDetailButton = node();
const additionalSections = node();

let sessionListener = null;
let restoreCalls = 0;
let backendFetches = 0;
let detailLoads = 0;
let closeHomeHevcStreamCalls = 0;
let resetImageGalleryCalls = 0;
let resetMusicCalls = 0;
let resetIptvCalls = 0;
let disposedGuideCalls = 0;
let lastFetchOptions = null;

const session = {
  subscribe(listener) {
    sessionListener = listener;
    listener({authenticated: false, expiresAt: '', reason: ''});
    return function () {};
  },
  restore() {
    restoreCalls += 1;
    return Promise.resolve({authenticated: false, expiresAt: '', reason: 'authentication_required'});
  }
};

const context = {
  console,
  Promise,
  String,
  Array,
  Boolean,
  Object,
  window: {VdrSuiteBrowserSession: session},
  document: {
    createElement() { return node(); },
    querySelector(selector) {
      return selector === '[data-home-zone="additional-sections"]'
        ? additionalSections
        : null;
    }
  },
  statusElement,
  backendsElement,
  detailMetaElement,
  detailDataElement,
  refreshDetailButton,
  // This isolated bootstrap fixture extracts only the session code from app.js.
  // Media Import's own view/session lifecycle is exercised by its composition test.
  resetMediaImportVisibility(clearSession) {
    assert.strictEqual(clearSession, true);
  },
  resetImageGalleryVisibility() {
    resetImageGalleryCalls += 1;
  },
  resetWeatherVisibility() {},
  resetMusicVisibility() {
    resetMusicCalls += 1;
  },
  disposeGuideFixture() { disposedGuideCalls += 1; },
  resetIptvVisibility() {
    resetIptvCalls += 1;
  },
  closeHomeHevcStream() {
    closeHomeHevcStreamCalls += 1;
  },
  frontendPlatformClientApi() {
    return {
      fetchClientBackends(options) {
        backendFetches += 1;
        lastFetchOptions = options;
        return Promise.resolve({
          backends: [{backendId: 'default', backendName: 'Default'}]
        });
      }
    };
  },
  renderBackend(backend) {
    return {backend};
  },
  loadBackendDetails() {
    detailLoads += 1;
  }
};

vm.createContext(context);
vm.runInContext(
  `var selectedBackendId = 'default';
var selectedBackend = {backendId: 'default'};
var currentSnapshot = {recordingCount: 1};
var currentChannels = {channels: [1]};
var currentEvents = {events: [1]};
var epgTimelineRead = {};
var epgTimelinePendingDomains = new Set(['events']);
var epgLoadedBackendId = 'default';
var selectedEpgDetail = {};
var currentTimers = {timers: [1]};
var currentTimersBackendId = 'default';
var timerLoadSequence = 0;
var timerReadInFlight = {backend: 'default'};
var timerReadPending = true;
var epgTimerDetailSyncInFlight = {};
var epgTimerDetailSyncPending = true;
var epgLiveTimerCache = [1];
var currentTimerConflicts = {items: [1]};
var currentSearchTimers = {items: [1]};
var currentSearchTimersBackendId = 'default';
var searchTimerLoadSequence = 0;
var searchTimerReadInFlight = {};
var searchTimerLivePending = true;
var currentRecordings = {recordings: [1]};
var currentRecordingsBackendId = 'default';
${guideLifecycle}
nativeGuideSettings = {dispose: disposeGuideFixture};
dvbGuideOperations.set('default', {id: 'op_initial'});
${bootstrapSource}`,
  context,
  {filename: 'authenticated-frontend-bootstrap.js'}
);

async function flush() {
  await Promise.resolve();
  await Promise.resolve();
  await Promise.resolve();
}

(async function () {
  await flush();

  assert.strictEqual(restoreCalls, 1,
    'frontend bootstrap must participate in the single browser-session restore');
  assert.strictEqual(backendFetches, 0,
    'anonymous bootstrap must not request backend content');
  assert.strictEqual(detailLoads, 0,
    'anonymous bootstrap must not enter Home/backend details');
  assert.strictEqual(closeHomeHevcStreamCalls, 1,
    'anonymous bootstrap must close the Home HEVC preview');
  assert.strictEqual(resetImageGalleryCalls, 1, 'anonymous bootstrap must clear the gallery');
  assert.strictEqual(resetMusicCalls, 1, 'anonymous bootstrap must clear private music state');
  assert.strictEqual(resetIptvCalls, 1, 'anonymous bootstrap must clear private IPTV state');
  assert.strictEqual(disposedGuideCalls, 1);
  assert.strictEqual(vm.runInContext('nativeGuideSettings', context), null);
  assert.strictEqual(vm.runInContext('dvbGuideOperations.size', context), 0);
  assert.strictEqual(detailMetaElement.textContent,
    'Bitte anmelden, um VDR-Suite zu verwenden.');
  assert.strictEqual(detailDataElement.children.length, 1);
  assert.strictEqual(detailDataElement.children[0].textContent,
    'Anmeldung erforderlich.');
  assert.strictEqual(context.timerLoadSequence, 1);
  assert.strictEqual(context.timerReadInFlight, null);
  assert.strictEqual(context.timerReadPending, false);
  assert.strictEqual(context.currentTimersBackendId, '');
  assert.strictEqual(context.epgTimerDetailSyncInFlight, null);
  assert.strictEqual(context.epgTimerDetailSyncPending, false);
  assert.strictEqual(context.epgLiveTimerCache.length, 0);
  assert.strictEqual(context.epgTimelineRead, null);
  assert.strictEqual(context.epgTimelinePendingDomains.size, 0);
  assert.strictEqual(context.epgLoadedBackendId, '');
  assert.strictEqual(context.selectedEpgDetail, null);
  assert.strictEqual(context.searchTimerLoadSequence, 1);
  assert.strictEqual(context.searchTimerReadInFlight, null);
  assert.strictEqual(context.searchTimerLivePending, false);
  assert.strictEqual(context.currentSearchTimersBackendId, '');

  sessionListener({authenticated: true, expiresAt: '2099-01-01T00:00:00Z', reason: ''});
  await flush();

  assert.strictEqual(backendFetches, 1,
    'successful authentication must start backend discovery exactly once');
  assert.strictEqual(detailLoads, 1,
    'successful authentication must enter the selected backend');
  assert.strictEqual(lastFetchOptions.credentials, 'same-origin');

  sessionListener({authenticated: true, expiresAt: '2099-01-01T00:00:00Z', reason: ''});
  await flush();
  assert.strictEqual(backendFetches, 1,
    'repeated authenticated notifications must not duplicate Home bootstrap');

  vm.runInContext("nativeGuideSettings = {dispose: disposeGuideFixture}; dvbGuideOperations.set('default', {id:'op_pending'});", context);
  sessionListener({authenticated: false, expiresAt: '', reason: 'logout'});
  assert.strictEqual(closeHomeHevcStreamCalls, 2,
    'logout must close any Home HEVC preview');
  assert.strictEqual(resetImageGalleryCalls, 2, 'logout must clear private picture state');
  assert.strictEqual(resetMusicCalls, 2, 'logout must clear private music state');
  assert.strictEqual(resetIptvCalls, 2, 'logout must clear private IPTV state');
  assert.strictEqual(disposedGuideCalls, 2, 'logout must dispose the native EPG owner');
  assert.strictEqual(vm.runInContext('nativeGuideSettings', context), null);
  assert.strictEqual(vm.runInContext('dvbGuideOperations.size', context), 0,
    'logout must clear all prior DVB operation references');
  assert.strictEqual(backendsElement.children.length, 0,
    'logout must remove visible backend choices');
  assert.strictEqual(additionalSections.children.length, 0,
    'logout must clear additional Home projections');

  sessionListener({authenticated: true, expiresAt: '2099-01-01T00:00:00Z', reason: ''});
  await flush();
  assert.strictEqual(backendFetches, 2,
    'a later login must rebuild Home from authenticated data');

  console.log('authenticated frontend bootstrap: PASS');
}()).catch(function (error) {
  console.error(error && error.stack ? error.stack : error);
  process.exitCode = 1;
});
