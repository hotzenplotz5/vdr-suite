'use strict';

const assert = require('assert');
const fs = require('fs');
const vm = require('vm');
const CUT = '/srv/vdr/video/%Brisant/2026-09-07.17.16.1-0.rec';
const ORIGINAL = '/srv/vdr/video/Brisant/2026-09-07.17.13.1-0.rec';

function deferred() {
  let resolve;
  let reject;
  const promise = new Promise((yes, no) => { resolve = yes; reject = no; });
  return {promise, resolve, reject};
}
async function flush() {
  for (let i = 0; i < 24; i += 1) await Promise.resolve();
}

function makeHarness(publicMode = false, pushAvailable = true) {
  let now = 0;
  let nextTimer = 1;
  let backend = 'default';
  let owner;
  let failLeaves = false;
  const timers = new Map();
  const listeners = {};
  const requests = [];
  const sources = [];
  const renders = [];
  const modules = new Map();
  const marksNotifications = [], editingNotifications = [];
  const metadataRefreshes = [];
  const detailRoot = {};
  const target = {
    classList: {remove() {}},
    querySelector(selector) { return selector === '.recordings2-detail' ? detailRoot : null; }
  };
  const tab = {classList: {contains() { return false; }, toggle() {}}, addEventListener() {}};
  const document = {
    hidden: false,
    querySelector(selector) { return selector === '[data-module="recordings2"]' ? tab : null; },
    querySelectorAll() { return []; },
    getElementById() { return null; },
    addEventListener(name, callback) { (listeners[name] ||= []).push(callback); }
  };
  const shared = {
    PAGE_SIZE: 2,
    selectedBackendId() { return backend; },
    clientApi() { return {fetchPublicRecordingFolder:publicMode ? window.VdrSuiteClientApi.fetchPublicRecordingFolder : undefined,
      fetchClientRecordingFolder(options) {
      const pending = deferred();
      requests.push({options, pending});
      return pending.promise;
    }, createClientLiveUpdateSource() {
      if (!pushAvailable) return null;
      const source = {closed: false, handlers: {},
        addEventListener(name, fn) { this.handlers[name] = fn; },
        close() { this.closed = true; },
        emit(sequenceNumber, backendId, changedDomains) {
          this.handlers.update({data: JSON.stringify({sequenceNumber, backendId, changedDomains})});
        }};
      sources.push(source);
      return source;
    }}; },
    normalizePath(path) { return String(path || '').replace(/^\/+|\/+$/g, ''); },
    number(value, fallback) { const n = Number(value); return Number.isFinite(n) ? n : fallback; },
    first(object, keys, fallback) {
      for (const key of keys) if (object && object[key] !== undefined) return object[key];
      return fallback;
    },
    folderList(data) { return data && Array.isArray(data.folders) ? data.folders : []; },
    recordingList(data) { return data && Array.isArray(data.recordings) ? data.recordings : []; },
    recordingPathTitle(recording) { return recording && recording.title || ''; },
    platform() { return {
      registerModule(name, api) { modules.set(name, api); },
      hasModule(name) { return modules.has(name); }
    }; },
    mountTarget() { return target; }
  };
  for (const name of ['decodeDisplayText', 'recordingNativeTitle', 'recordingMetadataTitle',
    'recordingTitle', 'recordingSubtitle', 'recordingSummary', 'recordingPosterUrl',
    'formatDuration', 'formatSize']) shared[name] = value => String(value || '');
  const browserView = {create(options) {
    owner = options;
    return {
      renderLoading() { renders.push('loading'); },
      renderError() { renders.push('error'); },
      renderFolder() { renders.push('folder'); },
      renderDetail() { renders.push('detail'); },
      destroy() { renders.push('destroy'); }
    };
  }};
  const measured = [], leafReads = [];
  const window = {
    document,
    VdrSuiteArtworkProbe: {beginRecordingRefresh() {
      const start = now;
      return current => { if (current()) measured.push(now - start); };
    }},
    setTimeout(callback, delay) {
      const id = nextTimer++;
      timers.set(id, {at: now + (delay || 0), callback});
      return id;
    },
    clearTimeout(id) { timers.delete(id); },
    VdrSuiteRecordings2Shared: shared,
    VdrSuiteRecordings2FolderArtwork: {
      resolveLeaves(data, loader, current) {
        leafReads.push({loader, current});
        if (failLeaves) { failLeaves = false; return Promise.reject(new Error('leaf unavailable')); }
        return Promise.resolve({folders: data.folders, recordings: []});
      }
    },
    VdrSuiteRecordings2MarksDetail: {
      notifyExternalMarksChanged(root, reason) { editingNotifications.push({root, reason}); if (reason === 'marks' || reason === 'resync') marksNotifications.push(root); }
    },
    VdrSuiteRecordings2MetadataDetail: {
      refresh(root, recording, backendId) {
        metadataRefreshes.push({root, recording, backendId});
        return Promise.resolve(true);
      }
    },
    VdrSuiteRecordings2BrowserView: browserView
  };
  const context = vm.createContext({window, document, console, Date, Promise, Object,
    String, Number, Math, Array, JSON, Map, Set});
  if (publicMode) vm.runInContext(fs.readFileSync('web/frontend/api/client-api.js','utf8'),
    vm.createContext({window,URLSearchParams,fetch(url) {
      const parsed = new URL(url,'https://test.invalid');
      assert.strictEqual(parsed.pathname,'/api/v1/recordings');
      assert.strictEqual(parsed.searchParams.get('view'),'folders');
      const pending = deferred();
      requests.push({options:{query:Object.fromEntries(parsed.searchParams)},pending});
      return pending.promise.then(payload=>({ok:true,text:()=>Promise.resolve(JSON.stringify(payload))}));
    }}));
  for (const path of [
    'web/frontend/recordings2-folder-page.js',
    'web/frontend/recordings2-folder-refresh.js',
    'web/frontend/recordings2.js'
  ]) vm.runInContext(fs.readFileSync(path, 'utf8'), context, {filename: path});
  const api = window.VdrSuiteRecordings2;
  assert.strictEqual(modules.get('recordings2'), api);
  async function advance(milliseconds) {
    now += milliseconds;
    const due = [...timers.entries()].filter(([, timer]) => timer.at <= now)
      .sort((a, b) => a[1].at - b[1].at);
    for (const [id, timer] of due) {
      if (!timers.has(id)) continue;
      timers.delete(id);
      timer.callback();
      await flush();
    }
  }
  function page(path, recordings, folders, count) {
    return {
      recordingFolder: true, backendId: backend, path,
      parentPath: path.split('/').slice(0, -1).join('/'),
      folders: folders || [], recordings: recordings || [],
      recordingCount: count === undefined ? (recordings || []).length : count,
      totalCount: 1002
    };
  }
  async function respond(index, data) {
    requests[index].pending.resolve(data);
    await flush();
  }
  return {measured, leafReads, sources, api, owner: () => owner, requests, renders, timers, document, listeners,
    marksNotifications, editingNotifications, metadataRefreshes, detailRoot, advance, page, respond, failNextLeaves() { failLeaves = true; },
    setBackend(value) { backend = value; }};
}

async function testLiveUpdates() {
  const h = makeHarness();
  h.api.activate();
  const page = h.page('', [{id: '1'}]);
  await h.respond(0, page);
  const source = h.sources[0];
  assert(source && !source.closed);
  source.onopen();
  source.emit(1, 'other', ['recordings']);
  source.emit(2, 'default', ['timers']);
  await h.advance(0);
  assert.strictEqual(h.requests.length, 1);
  source.emit(3, 'default', ['recordings']);
  source.emit(4, 'default', ['recordings']);
  await h.advance(0);
  assert.strictEqual(h.requests.length, 2, 'burst coalesces');
  source.emit(5, 'default', ['recordings']);
  await h.respond(1, page);
  await h.advance(0);
  assert.strictEqual(h.requests.length, 3, 'hint during read is retained');
  await h.respond(2, page);
  source.emit(5, 'default', ['recordings']);
  await h.advance(0);
  assert.strictEqual(h.requests.length, 3, 'replayed feed is deduplicated');
  source.onopen();
  source.emit(1, 'default', ['recordings']);
  source.onerror();
  await h.advance(0);
  assert.strictEqual(h.requests.length, 4, 'daemon sequence reset refreshes');
  await h.respond(3, page);

  h.owner().selectRecording({id: '1'});
  assert(!source.closed, 'detail keeps the existing recording subscription');
  source.emit(6, 'other', ['recordingMarks']);
  source.emit(7, 'default', ['recordingMarks']);
  await h.advance(0);
  assert.strictEqual(h.marksNotifications.length, 1, 'matching backend marks hint reaches detail');
  assert.strictEqual(h.marksNotifications[0], h.detailRoot);
  assert.strictEqual(h.requests.length, 4, 'marks hint does not refresh the recording folder');
  source.emit(8, 'other', ['recordingCut']);
  source.emit(9, 'default', ['recordingCut']);
  assert.strictEqual(h.editingNotifications.at(-1).reason, 'cut');
  assert.strictEqual(h.editingNotifications.at(-1).root, h.detailRoot);
  assert.strictEqual(h.editingNotifications.filter(x => x.reason === 'cut').length, 1);
  source.emit(10, 'default', ['recordings']);
  await h.advance(0);
  assert.strictEqual(h.requests.length, 4, 'folder refresh remains suspended while detail is open');
  assert.strictEqual(h.metadataRefreshes.length, 1,
    'one same-backend Recording feed hint refreshes metadata of the visible detail');
  assert.strictEqual(h.metadataRefreshes[0].root, h.detailRoot);
  assert.strictEqual(h.metadataRefreshes[0].backendId, 'default');
  assert.strictEqual(h.metadataRefreshes[0].recording,
    h.owner().getState().selectedRecording,
    'detail refresh reuses the existing Recording and its playback owner');
  assert.strictEqual(h.editingNotifications.at(-1).reason, 'recordings');
  source.emit(11, 'other', ['recordings']);
  await h.advance(0);
  assert.strictEqual(h.metadataRefreshes.length, 1,
    'an unrelated backend cannot replace the visible detail poster');
  source.onerror(); source.onopen();
  assert.strictEqual(h.editingNotifications.at(-1).reason, 'reconnect');
  h.owner().closeDetail();
  await h.advance(0);
  assert.strictEqual(h.requests.length, 5, 'deferred folder hint is recovered after closing detail');
  await h.respond(4, page);
  assert.strictEqual(h.sources.at(-1), source, 'detail reuses the same EventSource');
  h.api.deactivate();
  assert(source.closed, 'deactivation releases subscription');
}

async function testHintDuringInitialRead() {
  const h = makeHarness();
  h.api.activate();
  const source = h.sources[0];
  assert(source && !source.closed, 'SSE must subscribe before the initial folder read completes');
  assert.strictEqual(h.requests.length, 1);
  source.onopen();
  source.emit(1, 'default', ['recordings']);
  await h.advance(0);
  assert.strictEqual(h.requests.length, 1, 'no competing read while initial read is pending');
  await h.respond(0, h.page('', [{id: 'old'}]));
  await h.advance(0);
  assert.strictEqual(h.requests.length, 2, 'hint during initial read triggers immediate canonical readback');
  await h.respond(1, h.page('', [{id: 'new'}]));
  assert.strictEqual(h.owner().getState().serverRecordings[0].id, 'new');
  h.api.deactivate();
  assert(source.closed);
}

async function testLeafScopeAfterBackendSwitch() {
  const h = makeHarness();
  h.api.activate();
  await h.respond(0, h.page('', [{id: 'old'}]));
  const old = h.leafReads[0];
  assert(old.current());
  h.setBackend('other');
  h.api.activate();
  assert(!old.current(), 'old resolver must stop after backend switch');
  await h.respond(1, h.page('', [{id: 'new'}]));
  assert(h.leafReads[1].current());
  h.api.deactivate();
  assert(!h.leafReads[1].current());
}

async function testReconnectAndRecovery() {
  const h = makeHarness();
  h.api.activate();
  await h.respond(0, h.page('', [{id: 'old'}]));
  const source = h.sources[0];
  source.onopen();
  source.onerror();
  await h.advance(90000);
  assert.strictEqual(h.requests.length, 1, 'disconnected stream reconnects itself');
  source.onopen();
  await h.advance(0);
  assert.strictEqual(h.requests.length, 1, 'cursor-preserving reconnect alone needs no readback');
  source.emit(1, 'default', ['recordings']);
  await h.advance(0);
  assert.strictEqual(h.requests.length, 2, 'replayed change triggers canonical readback');
  await h.respond(1, h.page('', [{id: 'new'}]));
  assert.strictEqual(h.owner().getState().serverRecordings[0].id, 'new');
  source.onerror();
  source.onopen();
  source.handlers.resync({});
  await h.advance(0);
  assert.strictEqual(h.requests.length, 3, 'cursor gap triggers one canonical readback');
  await h.respond(2, h.page('', [{id: 'resynced'}]));
  assert.strictEqual(h.owner().getState().serverRecordings[0].id, 'resynced');
  await h.advance(90000);
  assert.strictEqual(h.requests.length, 3);
  h.api.deactivate();

  const noPush = makeHarness(false, false);
  noPush.api.activate();
  await noPush.respond(0, noPush.page('', []));
  await noPush.advance(30000);
  assert.strictEqual(noPush.requests.length, 1, 'missing push never starts network polling');
  noPush.api.activate();
  await noPush.advance(0);
  assert.strictEqual(noPush.requests.length, 2, 'explicit activation still reads current state');
  await noPush.respond(1, noPush.page('', []));
  noPush.api.deactivate();

  const warming = makeHarness();
  warming.api.activate();
  await warming.respond(0, Object.assign(warming.page('', []), {cacheReady: false, cacheState: 'loading'}));
  await warming.advance(90000);
  assert.strictEqual(warming.requests.length, 1, 'incomplete cache waits for Core completion');
  warming.sources[0].emit(1, 'default', ['recordings']);
  await warming.advance(0);
  assert.strictEqual(warming.requests.length, 2);
  await warming.respond(1, Object.assign(warming.page('', []), {cacheReady: true, cacheState: 'ready'}));
  warming.api.deactivate();
}

async function testHintWhileLoadingMore() {
  const h = makeHarness();
  h.api.activate();
  await h.respond(0, h.page('', [{id:'1'}, {id:'2'}], [], 3));
  h.sources[0].emit(1, 'default', ['recordings']);
  await h.advance(0);
  h.owner().loadMore();
  await h.respond(2, h.page('', [{id:'3'}], [], 3));
  await h.respond(1, h.page('', [{id:'old'}], [], 3));
  await h.advance(0);
  assert.strictEqual(h.requests.length, 4, 'superseded SSE read is retained after pagination');
  await h.respond(3, h.page('', [{id:'new'}, {id:'2'}, {id:'3'}], [], 3));
  assert.strictEqual(h.owner().getState().serverRecordings[0].id, 'new');
  h.api.deactivate();
}

async function run() {
  await testReconnectAndRecovery();
  await testHintWhileLoadingMore();
  await testLeafScopeAfterBackendSwitch();
  await testHintDuringInitialRead();
  await testLiveUpdates();
  const h = makeHarness();
  const {api, requests, renders} = h;
  const original = {id: '1000', title: 'Brisant', backendNativeId: ORIGINAL};
  const edited = {id: '1001', title: '%Brisant', backendNativeId: CUT};
  const root = h.page('', [], [{name: 'Brisant', path: 'Brisant', recordingCount: 1}], 0);
  const updated = h.page('', [], [
    {name: '%Brisant', path: '%Brisant', recordingCount: 1},
    {name: 'Brisant', path: 'Brisant', recordingCount: 1}
  ], 0);

  api.activate();
  assert.strictEqual(requests.length, 1);
  assert.strictEqual(requests[0].options.cache, 'no-store');
  await h.respond(0, root);
  assert.strictEqual(h.timers.size, 0);
  const initialRenders = renders.length;
  h.sources[0].onopen();
  let sequence = 0;
  async function hint() {
    h.sources.at(-1).emit(++sequence, h.owner().getState().backendId, ['recordings']);
    await h.advance(0);
  }
  // A healthy idle view does not poll, even over many former intervals.
  await h.advance(90000);
  assert.strictEqual(requests.length, 1);
  assert.strictEqual(h.timers.size, 0);

  // An unchanged folder is not rebuilt or made to flash a loading screen.
  await hint();
  assert.strictEqual(requests.length, 2);
  await h.respond(1, root);
  assert.strictEqual(renders.length, initialRenders);
  assert.strictEqual(h.measured.length, 0, 'unchanged reads are not rendered samples');

  // A committed native cut SSE hint appears without manual refresh.
  await hint();
  await h.respond(2, updated);
  assert.strictEqual(h.owner().getState().data.folders[0].path, '%Brisant');
  assert.strictEqual(h.measured.length, 1, 'changed SSE read completes one sample');
  assert.strictEqual(renders.at(-1), 'folder');
  assert.strictEqual(h.timers.size, 0);

  // An already-active owner checks immediately on reactivation.
  api.activate();
  await h.advance(0);
  assert.strictEqual(requests.length, 4);
  await h.respond(3, updated);

  // Preserve the number of already loaded rows across an automatic refresh.
  api.openFolder('%Brisant');
  await h.respond(4, h.page('%Brisant', [edited, original], [], 3));
  h.owner().loadMore();
  await h.respond(5, h.page('%Brisant', [{id: '1003', title: 'Extra'}], [], 3));
  await hint();
  assert.strictEqual(requests[6].options.query.limit, 3);
  await h.respond(6, h.page('%Brisant', [edited, original, {id: '1003'}], [], 3));
  assert.strictEqual(h.owner().getState().serverRecordings.length, 3);

  // Selection and playback ownership must not be destroyed by background work.
  h.owner().selectRecording(edited);
  const detail = h.owner().getState().selectedRecording;
  const detailRenders = renders.length;
  await h.advance(90000);
  assert.strictEqual(requests.length, 7);
  assert.strictEqual(h.owner().getState().selectedRecording, detail);
  assert.strictEqual(renders.length, detailRenders);
  h.owner().closeDetail();
  await h.advance(0);
  await h.respond(7, h.page('%Brisant', [edited], [], 1));

  // A request from an old folder must never overwrite a newer navigation.
  await hint();
  assert.strictEqual(requests.length, 9);
  h.owner().openFolder('Brisant');
  assert.strictEqual(requests.length, 10);
  await h.respond(9, h.page('Brisant', [original]));
  await h.respond(8, h.page('%Brisant', [edited]));
  assert.strictEqual(h.owner().getState().path, 'Brisant');

  // Hidden tabs retain hints; visibility restoration checks the current folder.
  h.document.hidden = true;
  await hint();
  await h.advance(30000);
  assert.strictEqual(requests.length, 10);
  h.document.hidden = false;
  h.listeners.visibilitychange[0]();
  await h.advance(0);
  await h.respond(10, h.page('Brisant', [original]));

  // Failed background requests keep the usable view; the next committed hint retries.
  await hint();
  const beforeFailure = renders.length;
  requests[11].pending.reject(new Error('temporary outage'));
  await flush();
  assert.strictEqual(renders.length, beforeFailure);
  assert.strictEqual(h.owner().getState().error, null);
  await h.advance(90000);
  assert.strictEqual(requests.length, 12, 'failed reads do not start a timer');
  h.sources.at(-1).onerror();
  h.sources.at(-1).onopen();
  await h.advance(0);
  assert.strictEqual(requests.length, 13, 'unresolved read recovers once on reconnect');
  h.failNextLeaves();
  await h.respond(12, h.page('Brisant', [original, edited]));
  assert.strictEqual(h.owner().getState().serverSignature, '');
  assert.strictEqual(renders.at(-1), 'folder');
  await h.advance(90000);
  assert.strictEqual(requests.length, 13, 'leaf failure does not poll');
  await hint();
  await h.respond(13, h.page('Brisant', [original, edited]));
  assert.notStrictEqual(h.owner().getState().serverSignature, '');

  // A backend switch uses the selected backend and discards the old owner.
  h.setBackend('other');
  api.activate();
  assert.strictEqual(requests[14].options.query.backend, 'other');
  await h.respond(14, h.page('', []));
  api.deactivate();
  assert.strictEqual(h.timers.size, 0);
  await h.advance(90000);
  assert.strictEqual(requests.length, 15);
  assert.strictEqual(h.owner().getState().active, false);
  console.log('recordings2 automatic folder refresh lifecycle ok');
}

async function testPublicMixedPages() {
  const h = makeHarness(true), api = h.api;
  const fid = 'fld1_' + 'a'.repeat(32), rid = 'rec_' + 'b'.repeat(32);
  const folder = {kind:'folder',folderId:fid,name:'Alpha',recordingCount:3};
  const recording = {kind:'recording',recordingId:rid,backendId:'default',
    title:'Title',recordedAt:'2026-11-27',preferredArtworkId:'c'.repeat(32)};
  const wire = (items, offset, total, context, limit=2) => ({items,
    page:{offset,limit,totalCount:total,hasMore:offset+items.length<total},
    meta:{partial:false},folderContext:context});
  const root = {folderId:'',parentFolderId:'',breadcrumbs:[],folderCount:1,
    recordingCount:2,catalogTotalCount:3,cacheReady:true,cacheState:'ready'};
  api.activate();
  assert.strictEqual(h.requests.length,1);
  await h.respond(0,wire([folder,recording],0,3,root));
  let state=h.owner().getState();
  assert.strictEqual(state.folderId,'');
  assert.strictEqual(state.data.folderCount,1);
  assert.strictEqual(state.data.nextOffset,2);
  assert.strictEqual(state.serverRecordings.length,1);
  assert.strictEqual(h.requests.length,1,'no leaf or metadata fanout');
  h.owner().loadMore();
  assert.strictEqual(h.requests[1].options.query.offset,'2');
  const second={...recording,recordingId:'rec_'+'d'.repeat(32)};
  await h.respond(1,wire([second],2,3,root));
  assert.strictEqual(state.data.nextOffset,3);
  assert.strictEqual(state.serverRecordings.length,2);
  assert.strictEqual(state.data.folders[0].folderId,fid);
  h.owner().openFolder({folderId:fid});
  assert.strictEqual(h.requests[2].options.query.folderId,fid);
  const nested={...root,folderId:fid,breadcrumbs:[{folderId:fid,name:'Alpha'}],folderCount:0,recordingCount:1};
  await h.respond(2,wire([recording],0,1,nested));
  assert.strictEqual(state.folderId,fid);
  assert.strictEqual(state.path,'','public folder IDs are not native paths');
  assert.strictEqual(state.breadcrumbs[0].name,'Alpha');
  h.owner().selectRecording(state.serverRecordings[0]);
  await flush();
  assert.strictEqual(state.selectedRecording.recordingId,rid);
  assert.strictEqual(state.selectedRecording.path,undefined);
  assert.strictEqual(state.selectedRecording.backendNativeId,undefined);
  assert.strictEqual(h.requests.length,3,'canonical selection requires no private detail read');
  h.owner().closeDetail();
  await h.advance(0);
  assert.strictEqual(h.requests[3].options.query.folderId,fid);
  await h.respond(3,wire([recording],0,1,nested));
  const before=h.requests.length;
  await h.advance(90000);
  assert.strictEqual(h.requests.length,before,'public browse uses SSE/lifecycle, not polling');
  api.deactivate();
}
run().then(testPublicMixedPages).catch(error => {
  console.error(error);
  process.exitCode = 1;
});
