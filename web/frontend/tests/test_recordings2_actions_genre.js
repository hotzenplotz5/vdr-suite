'use strict';

const assert = require('assert');
const fs = require('fs');
const vm = require('vm');

const actionsSource = fs.readFileSync('web/frontend/recordings2-actions.js', 'utf8');
const moveEditorSource = fs.readFileSync('web/frontend/recordings2-move-editor.js', 'utf8');

function first(object, keys, fallback) {
  for (const key of keys) {
    if (object && object[key] !== undefined && object[key] !== null && object[key] !== '') {
      return object[key];
    }
  }
  return fallback;
}

function element() {
  return {
    id: '',
    isConnected: true,
    disabled: false,
    handlers: {},
    click() { if (!this.disabled && this.handlers.click) this.handlers.click(); },
    className: '',
    dataset: {},
    style: {},
    children: [],
    classList: {
      values: new Set(),
      add(value) { this.values.add(value); },
      contains(value) { return this.values.has(value); }
    },
    setAttribute() {},
    replaceChildren(...children) { this.children = children; },
    appendChild(child) { this.children.push(child); return child; },
    append() { this.children.push(...arguments); },
    addEventListener(name, fn) { this.handlers[name] = fn; }
  };
}

const document = {
  head: {appendChild() {}},
  getElementById() { return null; },
  createElement(tag) { return Object.assign(element(), {tagName:String(tag).toUpperCase()}); }
};

let publicBasePath = '';
function resolvePublicPath(path) {
  const value = String(path || '');
  if (!publicBasePath) return value;
  if (value === publicBasePath || value.startsWith(publicBasePath + '/')) return value;
  return publicBasePath + (value.startsWith('/') ? value : '/' + value);
}

const shared = {
  first,
  number(value, fallback) {
    const result = Number(value);
    return Number.isFinite(result) ? result : (fallback || 0);
  },
  normalizePath(value) {
    return String(value || '').replace(/^\/+|\/+$/g, '')
      .split('/').map(part => part.trim()).filter(Boolean).join('/');
  },
  decodeDisplayText(value) { return String(value || '').replace(/_/g, ' '); },
  recordingTitle(recording) { return String(first(recording, ['title'], 'Aufnahme')); },
  selectedBackendId() { return 'default'; },
  clientApi() { return null; },
  PAGE_SIZE: 50,
  folderList(data) { return data && Array.isArray(data.folders) ? data.folders : []; },
  recordingList(data) { return data && Array.isArray(data.recordings) ? data.recordings : []; },
  node(tag, cls, text) { return Object.assign(element(), {className: cls, textContent: text}); },
  createButton(text, fn) { const e = Object.assign(element(), {textContent: text}); e.addEventListener('click', fn); return e; }
};

const window = {
  VdrSuiteRecordings2Shared: shared,
  VdrSuitePublicUrl: {resolvePath: resolvePublicPath},
  setTimeout() {},
  confirm() { return true; }
};

const context = vm.createContext({
  window,
  document,
  console,
  Object,
  String,
  Number,
  Array,
  Promise,
  Set
});

// Load the actual identity resolver while retaining the existing DOM test double.
const identityContext = vm.createContext({window: {}, document, console});
vm.runInContext(fs.readFileSync('web/frontend/recordings2-shared.js', 'utf8'), identityContext);
shared.publicRecordingId = identityContext.window.VdrSuiteRecordings2Shared.publicRecordingId;
shared.resolvePublicRecordingId = identityContext.window.VdrSuiteRecordings2Shared.resolvePublicRecordingId;

[
  'web/frontend/recordings2-folder-artwork.js',
  'web/frontend/recordings2-actions.js',
  'web/frontend/recordings2-move-editor.js'
].forEach(path => {
  vm.runInContext(fs.readFileSync(path, 'utf8'), context, {filename: path});
});

async function main() {
  assert.ok(window.VdrSuiteRecordings2FolderArtwork);
  assert.ok(window.VdrSuiteRecordings2Actions);
  assert.ok(window.VdrSuiteRecordings2MoveEditor);

  const genre = window.VdrSuiteRecordings2FolderArtwork;
  assert.strictEqual(genre.normalizeName('Science-Fiction'), 'sciencefiction');
  assert.strictEqual(genre.forFolderName('Action').slug, 'action');
  assert.strictEqual(genre.forFolderName('Fantasy').sprite, '100% 0%');
  assert.strictEqual(genre.forFolderName('Unsortiert'), null);

  publicBasePath = '';
  const rootActionArtwork = genre.create({name: 'Action'});
  const rootFantasyArtwork = genre.create({name: 'Fantasy'});
  assert.strictEqual(rootActionArtwork.dataset.genre, 'action');
  assert.strictEqual(
    rootActionArtwork.style.backgroundImage,
    'url("/channel-logos/vdr-suite-brand/recording-genre-action.svg")'
  );
  assert.strictEqual(
    rootFantasyArtwork.style.backgroundImage,
    'url("/channel-logos/vdr-suite-brand/recording-genre-sprite.svg")'
  );
  assert.strictEqual(rootFantasyArtwork.style.backgroundPosition, '100% 0%');

  publicBasePath = '/vdr-suite';
  const prefixedActionArtwork = genre.create({name: 'Action'});
  const prefixedFantasyArtwork = genre.create({name: 'Fantasy'});
  assert.strictEqual(
    prefixedActionArtwork.style.backgroundImage,
    'url("/vdr-suite/channel-logos/vdr-suite-brand/recording-genre-action.svg")'
  );
  assert.strictEqual(
    prefixedFantasyArtwork.style.backgroundImage,
    'url("/vdr-suite/channel-logos/vdr-suite-brand/recording-genre-sprite.svg")'
  );
  assert.ok(!prefixedActionArtwork.style.backgroundImage.includes('/vdr-suite/vdr-suite/'));
  assert.ok(!prefixedFantasyArtwork.style.backgroundImage.includes('/vdr-suite/vdr-suite/'));
  publicBasePath = '';

  const promotedRecording = {
    recordingId: 'default:1340',
    title: 'Tigeren_Club_(1340)',
    backendNativeId: '/srv/vdr/video/Tigeren_Club_(1340)/2026-07-19.05.55.1-0.rec'
  };
  const resolved = await genre.resolveLeaves({
    recordingFolder: true,
    folders: [
      {name: 'Action', path: 'Action', recordingCount: 48},
      {name: 'Tigeren_Club_(1340)', path: 'Tigeren_Club_(1340)', recordingCount: 1}
    ],
    recordings: []
  }, path => {
    assert.strictEqual(path, 'Tigeren_Club_(1340)');
    return Promise.resolve({
      recordingFolder: true,
      folders: [],
      recordings: [promotedRecording],
      recordingCount: 1
    });
  });
  assert.deepStrictEqual(Array.from(resolved.folders).map(folder => folder.name), ['Action']);
  assert.strictEqual(resolved.recordings.length, 1);
  assert.strictEqual(resolved.recordings[0].recordingId, 'default:1340');

  // The canonical server's explicit negative classification is authoritative.
  // Older responses without that field retain the existing lookup.
  const realFolder = {name: 'Nested', path: 'Nested', recordingCount: 1, singleRecordingLeaf: false};
  const legacyFolder = {name: 'Legacy', path: 'Legacy', recordingCount: 1};
  const lookupPaths = [];
  const classified = await genre.resolveLeaves({
    recordingFolder: true, folders: [realFolder, legacyFolder], recordings: []
  }, path => {
    lookupPaths.push(path);
    return Promise.resolve({recordingFolder: true, folders: [], recordings: [promotedRecording]});
  });
  assert.deepStrictEqual(lookupPaths, ['Legacy']);
  assert.strictEqual(classified.folders[0], realFolder);
  assert.strictEqual(classified.recordings[0], promotedRecording);
  const seriesLookups = [];
  const classifiedSeries = await genre.resolveLeaves({
    recordingFolder: true, path: 'Serien', folders: [
      {name: 'Nested', path: 'Serien/Nested', recordingCount: 2, singleRecordingLeaf: false}
    ], recordings: []
  }, path => {
    seriesLookups.push(path);
    return Promise.resolve({recordingFolder: true, folders: [], recordings: [promotedRecording]});
  });
  assert.deepStrictEqual(seriesLookups, ['Serien/Nested']);
  assert.strictEqual(classifiedSeries.folders[0].representativeRecording, promotedRecording);

  // Navigation invalidates both queued sibling reads and recursive descent.
  const queuedPaths = [], completeReads = [];
  let currentFolder = true;
  const abandoned = genre.resolveLeaves({
    recordingFolder: true, path: 'Serien',
    folders: Array.from({length: 24}, (_, index) => ({
      path: 'Serien/' + index, recordingCount: 2, singleRecordingLeaf: false
    })), recordings: []
  }, path => {
    queuedPaths.push(path);
    if (!currentFolder) return Promise.resolve({folders: [], recordings: []});
    return new Promise(resolve => completeReads.push(resolve));
  }, () => currentFolder);
  assert.strictEqual(queuedPaths.length, 4);
  currentFolder = false;
  completeReads.forEach(resolve => resolve({
    recordingFolder: true, folders: [{path: 'obsolete/child'}], recordings: []
  }));
  const abandonedResult = await abandoned;
  assert.strictEqual(queuedPaths.length, 4, 'obsolete searches must not dispatch more reads');
  assert.strictEqual(abandonedResult.folders.length, 24);
  assert.strictEqual(abandonedResult.recordings.length, 0);

  let embeddedLoaderCalls = 0;
  const embeddedRecording = {
    recordingId: 'default:4712',
    title: 'Inline_Leaf',
    backendNativeId: '/srv/vdr/video/Inline_Leaf/2026-07-20.20.15.1-0.rec'
  };
  const embeddedResolved = await genre.resolveLeaves({
    recordingFolder: true,
    folders: [
      {name: 'Action', path: 'Action', recordingCount: 48},
      {
        name: 'Inline_Leaf',
        path: 'Inline_Leaf',
        recordingCount: 1,
        singleRecordingLeaf: true,
        singleRecording: embeddedRecording
      }
    ],
    recordings: []
  }, () => {
    embeddedLoaderCalls += 1;
    return Promise.reject(new Error('inline leaf must not trigger a request'));
  });
  assert.strictEqual(embeddedLoaderCalls, 0);
  assert.deepStrictEqual(
    Array.from(embeddedResolved.folders).map(folder => folder.name),
    ['Action']
  );
  assert.strictEqual(embeddedResolved.recordings.length, 1);
  assert.strictEqual(embeddedResolved.recordings[0].recordingId, 'default:4712');
  assert.strictEqual(genre.embeddedLeafRecording({singleRecordingLeaf: false}), null);
  assert.strictEqual(
    genre.embeddedLeafRecording({
      singleRecordingLeaf: true,
      singleRecording: embeddedRecording
    }).recordingId,
    'default:4712'
  );

  assert(!actionsSource.includes("shared.createButton('Papierkorb prüfen'"));
  assert(!actionsSource.includes('deleteReadback(recording)'));
  assert(actionsSource.includes('const DELETE_QUEUE_BY_BACKEND = new Map();'));
  assert(!actionsSource.includes('fetchClientRecordingActionValidation'));
  assert(!actionsSource.includes('fetchClientRecordingActionExecution'));
  assert(actionsSource.includes('function enqueueDelete(recording, status, button, confirmDelete)'));
  assert(actionsSource.includes("validate(recording, 'DELETE', {}, status, button)"));
  assert(actionsSource.includes('return executeDelete(recording, status, button);'));
  assert(actionsSource.includes("Löschen vorgemerkt – wartet auf vorherige Papierkorb-Aktion"));
  assert(actionsSource.includes("typeof config.completeDelete === 'function'"));

  const deleteEditorStart = actionsSource.indexOf('function createDeleteEditor(recording)');
  const deleteEditorEnd = actionsSource.indexOf('function createPanel(recording)', deleteEditorStart);
  const deleteEditorSource = actionsSource.slice(deleteEditorStart, deleteEditorEnd);
  assert.strictEqual(
    (deleteEditorSource.match(/global\.confirm\(/g) || []).length,
    1,
    'delete workflow must ask for exactly one user confirmation'
  );

  const test = window.VdrSuiteRecordings2Actions.__test;
  assert.strictEqual(test.normalizeFolderPath(' Filme\\Archiv '), 'Filme/Archiv');
  assert.strictEqual(test.targetFolderPath('/'), '');
  assert.strictEqual(test.composeNewFolderTarget('Filme', 'Klassiker'), 'Filme/Klassiker');
  assert.strictEqual(test.composeNewFolderTarget('/', 'Klassiker'), 'Klassiker');
  assert.strictEqual(test.composeNewFolderTarget('', 'Klassiker'), 'Klassiker');
  assert.strictEqual(test.composeNewFolderTarget('Filme', 'Sci-Fi/Neu'), '');
  assert.strictEqual(test.composeNewFolderTarget('Filme', 'Sci-Fi~Neu'), '');
  assert.strictEqual(
    test.resolveMoveTarget('Oskar', 'VDRSuite_Testordner', 'Oskar'),
    'Oskar/VDRSuite_Testordner'
  );
  assert.strictEqual(
    test.resolveMoveTarget('', 'VDRSuite_Testordner', 'Oskar'),
    'Oskar/VDRSuite_Testordner'
  );
  assert.strictEqual(
    test.resolveMoveTarget('Oskar/VDRSuite_Testordner', '', 'Oskar'),
    'Oskar/VDRSuite_Testordner'
  );
  assert(moveEditorSource.includes('function resolvePendingTarget()'));
  assert(moveEditorSource.includes("const targetPath = resolvePendingTarget();"));
  assert(moveEditorSource.includes('Neuen Ordner als Ziel'));
  assert(moveEditorSource.includes('werden beim Verschieben angelegt'));
  assert.strictEqual(test.localTitle({title: 'Drama/Tatort'}), 'Tatort');

  const recording = {
    recordingId: 'default:4711',
    title: 'Drama/Tatort',
    path: '/srv/vdr/video/Drama/Tatort/2026-01-01.20.15.1-0.rec',
    backendNativeId: '/srv/vdr/video/Drama/Tatort/2026-01-01.20.15.1-0.rec',
    startTime: 1767294900,
    durationSeconds: 5400
  };
  const legacyPublicId = 'rec_' + 'b'.repeat(32);
  const identityCalls = [];
  const oldCard = Object.assign({backendId:'default'}, recording);
  const identityApi = {fetchClientRecordings(options) {
    identityCalls.push(options);
    return Promise.resolve({totalCount:2, recordings:options.query.offset === 0
      ? [Object.assign({}, oldCard, {backendId:'other', publicRecordingId:'rec_' + 'c'.repeat(32)})]
      : [Object.assign({}, oldCard, {publicRecordingId:legacyPublicId})]});
  }};
  const exactCalls = [];
  const exactApi = {
    fetchClientRecordingIdentity(options) {
      exactCalls.push(options);
      return Promise.resolve(legacyPublicId);
    },
    fetchClientRecordings() { throw new Error('inventory scan must not occur'); }
  };
  assert.strictEqual(await shared.resolvePublicRecordingId(oldCard, 'default', exactApi), legacyPublicId);
  assert.strictEqual(exactCalls.length, 1);
  assert.strictEqual(exactCalls[0].backendId, 'default');
  assert.strictEqual(exactCalls[0].nativeId, oldCard.backendNativeId);
  assert.strictEqual(await shared.resolvePublicRecordingId(
    Object.assign({}, oldCard, {publicRecordingId:legacyPublicId}), 'default', exactApi), legacyPublicId);
  assert.strictEqual(exactCalls.length, 1, 'canonical cards require no identity read');
  await assert.rejects(shared.resolvePublicRecordingId(oldCard, 'default', {
    fetchClientRecordingIdentity() { return Promise.reject(new Error('denied')); },
    fetchClientRecordings() { throw new Error('inventory scan must not occur'); }
  }), /denied/);
  assert.strictEqual(await shared.resolvePublicRecordingId(oldCard, 'default',
    Object.assign({}, identityApi, {fetchClientRecordingIdentity: () => Promise.resolve(null)})), legacyPublicId);
  identityCalls.length = 0;
  assert.strictEqual(await shared.resolvePublicRecordingId(oldCard, 'default', identityApi), legacyPublicId);
  assert.deepStrictEqual(identityCalls.map(call => call.query.offset), [0, 1]);
  assert(identityCalls.every(call => call.query.backend === 'default'));
  await assert.rejects(shared.resolvePublicRecordingId(oldCard, 'other', identityApi));
  await assert.rejects(shared.resolvePublicRecordingId(oldCard, 'default', {
    fetchClientRecordings: () => Promise.resolve({totalCount:1, recordings:[
      Object.assign({}, oldCard, {backendNativeId:'/different.rec', publicRecordingId:legacyPublicId})
    ]})
  }));
  assert.strictEqual(
    test.actionError({
      errors: ['recording_cut_operation_pending_delete_blocked']
    }, 'fallback'),
    'Original kann während des laufenden Schnitts nicht gelöscht werden.'
  );
  assert.strictEqual(
    test.actionError({
      errors: ['recording_cut_journal_unavailable_delete_blocked']
    }, 'fallback'),
    'Löschen ist gesperrt, weil der Schnittstatus nicht sicher bestätigt werden kann.'
  );


  // Exercise the production panel controls, including delayed safety readback.
  const flush = async () => { for (let i = 0; i < 30; ++i) await Promise.resolve(); };
  const calls = [];
  let release, allow = false, confirmAnswer = true, completed = null;
  const current = {backendId: 'default', path: ''};
  shared.clientApi = () => ({
    fetchClientRecordings({query}) {
      assert.strictEqual(query.backend, 'default');
      return Promise.resolve({totalCount:1, recordings:[
        Object.assign({}, oldCard, {publicRecordingId:legacyPublicId})
      ]});
    },
    fetchClientRecordingActionValidation() { throw new Error('legacy validation called'); },
    fetchClientRecordingActionExecution() { throw new Error('legacy execution called'); },
    fetchPublicRecordingAction({execute, payload, headers}) {
      calls.push({kind: execute ? 'delete' : 'preview', payload, headers});
      if (execute) return Promise.resolve({data:{success:true, executed:true, readbackVerified:true,
        recordingId:legacyPublicId, backendId:'default', action:'DELETE'}});
      return new Promise(resolve => { release = () => resolve(allow ? {
        data:{valid:true, recordingId:legacyPublicId}, etag:'"legacy-card-revision"'
      } : {data:{valid:false, errors:['recording_cut_active_delete_blocked']}, etag:''}); });
    },
    fetchClientRecordingFolder() { throw new Error('legacy action readback called'); }
  });
  window.confirm = () => { calls.push({kind: 'confirm'}); return confirmAnswer; };
  const panel = window.VdrSuiteRecordings2Actions.create({
    getState: () => current, completeDelete: value => { completed = value; }
  }).createPanel(recording);
  const deletion = panel.children.at(-1).children.at(-1);
  const body = deletion.children[1], status = body.children[1];
  const [retry, apply] = body.children[2].children;
  assert(apply.disabled);
  deletion.open = true; deletion.handlers.toggle(); await flush();
  assert(apply.disabled); assert(!calls.some(c => c.kind === 'confirm'));
  release(); await flush();
  assert(apply.disabled); assert(status.textContent.includes('laufenden Schnitts'));
  apply.click(); await flush(); assert(!calls.some(c => c.kind === 'delete'));
  allow = true; retry.click(); await flush(); release(); await flush();
  assert(!apply.disabled);
  // A newly blocked cutter must prevent confirmation even after a previous approval.
  allow = false; apply.click(); apply.click(); await flush(); release(); await flush();
  assert(apply.disabled); assert(!calls.some(c => c.kind === 'confirm'));
  allow = true; retry.click(); await flush(); release(); await flush();
  confirmAnswer = false; apply.click(); await flush(); release(); await flush();
  assert.strictEqual(calls.filter(c => c.kind === 'confirm').length, 1);
  assert(!calls.some(c => c.kind === 'delete'));
  retry.click(); await flush(); release(); await flush();
  confirmAnswer = true; apply.click(); await flush();
  // Mutable list IDs and owner removal must not redirect or authorize a late result.
  const sourceNative = recording.backendNativeId;
  recording.backendNativeId = '/different.rec'; recording.recordingId = 'recycled';
  deletion.isConnected = false; release(); await flush();
  assert(!calls.some(c => c.kind === 'delete'));
  deletion.isConnected = true; retry.click(); await flush(); release(); await flush();
  apply.click(); await flush(); release(); await flush();
  assert.strictEqual(calls.filter(c => c.kind === 'delete').length, 1);
  assert.strictEqual(calls.at(-2).kind, 'confirm');
  assert.strictEqual(calls.at(-1).kind, 'delete');
  assert(calls.filter(c => c.payload).every(c => !('backendNativeId' in c.payload) &&
    !('recordingPath' in c.payload) && c.payload.recordingId === legacyPublicId && c.payload.backendId === 'default'));
  assert.strictEqual(calls.at(-1).headers['If-Match'], '"legacy-card-revision"');
  assert.strictEqual(completed.backendNativeId, sourceNative);
  current.backendId = 'other'; retry.click(); await flush();
  assert.strictEqual(calls.filter(c => c.kind === 'delete').length, 1);

  // Real editor controls: public identity, provider ETag, one confirmed
  // execution, no native transport or legacy folder readback.
  current.backendId = 'default';
  const publicId = 'rec_' + 'a'.repeat(32);
  const publicRecording = {backendId:'default', publicRecordingId:publicId,
    id:'native-7', backendNativeId:'/native/7.rec', title:'Tatort'};
  const publicCalls = [], folderCalls = [];
  const folderId = 'fld1_' + 'b'.repeat(32);
  let publicCompleted = 0, tag = '"revision-1"', failExecution = false;
  shared.clientApi = () => ({
    fetchClientRecordingActionValidation() { throw new Error('legacy validation called'); },
    fetchClientRecordingActionExecution() { throw new Error('legacy execution called'); },
    fetchClientRecordingFolder() { throw new Error('legacy readback called'); },
    fetchPublicRecordingFolder(options) {
      folderCalls.push(options);
      const selected = options.query.folderId === folderId;
      return Promise.resolve({publicFolder:true, folderId:selected ? folderId : '', parentFolderId:'',
        breadcrumbs:selected ? [{folderId,name:'Filme'}] : [],
        folders:selected ? [] : [{folderId,name:'Filme'}], folderCount:selected ? 0 : 1,
        hasMore:false});
    },
    fetchPublicRecordingAction(options) {
      publicCalls.push(options);
      if (!options.execute) return Promise.resolve({etag:tag,
        data:{valid:true, recordingId:publicId}});
      if (failExecution) return Promise.reject(new Error('412'));
      return Promise.resolve({data:{success:true, executed:true, readbackVerified:true,
        recordingId:publicId, backendId:'default', action:options.payload.action}});
    }
  });
  const publicPanel = window.VdrSuiteRecordings2Actions.create({
    getState:() => current, completeAction:() => publicCompleted++,
    completeDelete:() => publicCompleted++
  }).createPanel(publicRecording);
  const [rename, publicMove, publicDelete] = publicPanel.children.at(-1).children;
  const renameBody = rename.children[1];
  const renameInput = renameBody.children[0].children[1];
  const [checkRename, applyRename] = renameBody.children.at(-1).children;
  renameInput.value = 'Neuer Name';
  checkRename.click(); await flush();
  assert(!applyRename.disabled);
  applyRename.click(); await flush();
  assert.strictEqual(publicCompleted, 1);
  assert.strictEqual(publicCalls.at(-1).headers['If-Match'], '"revision-1"');
  assert.strictEqual(publicCalls.at(-1).payload.newName, 'Neuer Name');
  const publicDeleteBody = publicDelete.children[1];
  const [checkDelete, applyDelete] = publicDeleteBody.children.at(-1).children;
  tag = ''; checkDelete.click(); await flush();
  assert(applyDelete.disabled, 'no provider ETag means no confirmed preflight');
  tag = '"revision-2"'; checkDelete.click(); await flush();
  assert(!applyDelete.disabled);
  applyDelete.click(); await flush();
  assert.strictEqual(publicCompleted, 2);
  assert.strictEqual(publicCalls.at(-1).headers['If-Match'], '"revision-2"');
  assert.strictEqual(publicCalls.at(-1).payload.confirmDelete, true);
  assert(publicCalls.every(c => c.payload.recordingId === publicId &&
    !('backendNativeId' in c.payload) && !('recordingPath' in c.payload)));
  const moveBody = publicMove.children[1];
  const moveInputs = moveBody.children.filter(child => child.tagName === 'LABEL');
  const moveInput = moveInputs[0].children[1];
  const newFolderInput = moveInputs[1].children[1];
  const [, browseMove, , checkMove, applyMove] = moveBody.children.at(-1).children;
  moveInput.value = 'Filme';
  newFolderInput.value = 'Klassiker';
  checkMove.click(); await flush();
  assert(!applyMove.disabled);
  assert.strictEqual(publicCalls.at(-1).payload.targetFolder, 'Filme/Klassiker');
  applyMove.click(); await flush();
  assert.strictEqual(publicCalls.at(-1).payload.targetFolder, 'Filme/Klassiker');
  assert.strictEqual(publicCalls.at(-1).headers['If-Match'], '"revision-2"');
  assert.strictEqual(publicCompleted, 3);
  assert(publicCalls.every(c => !('targetPath' in c.payload)));
  browseMove.click(); await flush();
  const browser = moveBody.children.find(child => child.className === 'recordings2-folder-browser');
  browser.children.at(-1).children[0].click(); await flush();
  browser.children[1].children[0].click();
  assert(applyMove.disabled);
  checkMove.click(); await flush();
  assert.strictEqual(publicCalls.at(-1).payload.targetFolderId, folderId);
  assert.strictEqual(publicCalls.at(-1).payload.targetFolder, undefined);
  assert.strictEqual(folderCalls.length, 2);
  assert(folderCalls.every(c => c.query.backend === 'default'));
  applyMove.click(); await flush();
  assert.strictEqual(publicCalls.at(-1).payload.targetFolderId, folderId);
  assert.strictEqual(publicCompleted, 4);
  moveInput.value = 'Andere Filme'; moveInput.handlers.input();
  checkMove.click(); await flush();
  assert.strictEqual(publicCalls.at(-1).payload.targetFolder, 'Andere Filme');
  assert.strictEqual(publicCalls.at(-1).payload.targetFolderId, undefined);
  failExecution = true;
  checkRename.click(); await flush(); applyRename.click(); await flush();
  assert(applyRename.disabled);
  assert.strictEqual(publicCompleted, 4);
  assert.strictEqual(publicCalls.filter(c => c.execute).length, 5, 'no automatic retry');

  console.log('recordings2 actions, genre and leaf resolution runtime ok');
}

main().catch(error => {
  console.error(error);
  process.exitCode = 1;
});
