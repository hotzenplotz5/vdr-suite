'use strict';

const assert = require('assert');
const fs = require('fs');
const vm = require('vm');

const modules = new Map();
const deferredRuntimeLoads = [];
const documentListeners = Object.create(null);
let pipMini = null;
const document = {
  querySelector() { return null; },
  querySelectorAll() { return []; },
  getElementById(id) {
    if (id === 'vdr-suite-live-mini-player') return pipMini;
    return null;
  },
  addEventListener(name, callback, options) {
    if (!documentListeners[name]) documentListeners[name] = [];
    documentListeners[name].push({
      callback,
      capture: options === true || Boolean(options && options.capture)
    });
  },
  head: { appendChild() {} },
  createElement() {
    return {
      className: '',
      dataset: {},
      style: {},
      hidden: false,
      children: [],
      classList: { add() {}, remove() {}, contains() { return false; }, toggle() {} },
      setAttribute() {},
      appendChild(child) { this.children.push(child); return child; },
      append() { this.children.push(...arguments); },
      replaceChildren() { this.children = Array.from(arguments); },
      addEventListener() {},
      remove() {},
      querySelector() { return null; },
      insertBefore(child) { this.children.push(child); return child; }
    };
  }
};

const window = {
  setTimeout(callback) { callback(); },
  VdrSuitePublicUrl: {
    resolvePath(path) {
      const value = String(path || '');
      if (value === '/vdr-suite' || value.startsWith('/vdr-suite/')) return value;
      return '/vdr-suite' + value;
    }
  },
  VdrSuitePlatform: {
    registerModule(name, api) { modules.set(name, api); },
    hasModule(name) { return modules.has(name); },
    getSelectedBackendId() { return 'default'; },
    getMountTarget() { return null; },
    getClientApi() { return null; }
  },
  // Reproduce the real regression: another module loaded the legacy
  // Recordings2 playback runtime before Recording Detail opens.
  VdrSuiteRecordings2Playback: Object.freeze({
    createLivePanel() {},
    createPanel() {
      return Object.freeze({
        element: {},
        start() { return Promise.resolve('legacy-session'); }
      });
    }
  }),
  loadVdrSuiteDeferredRuntime(key, path, ready) {
    deferredRuntimeLoads.push({
      key,
      path,
      readyBefore: ready()
    });

    if (path === '/frontend/recording-playback-restart-choice.js') {
      window.VdrSuiteRecordingPlaybackRestartChoice = Object.freeze({
        install() {}
      });
    } else if (path === '/frontend/api/session-frontend-sync.js') {
      window.VdrSuiteRecordingFastPlayback = Object.freeze({});
      window.VdrSuiteLivePlayback = Object.freeze({createLivePanel() {}});
    } else if (path === '/frontend/recordings2-playback.js') {
      window.VdrSuiteRecordings2Playback = Object.freeze({
        createLivePanel() {},
        createPanel() {}
      });
    } else {
      throw new Error('Unexpected deferred runtime path: ' + path);
    }

    assert.strictEqual(ready(), true);
    return Promise.resolve();
  }
};

const context = vm.createContext({
  window,
  document,
  console,
  Date,
  Map,
  Object,
  String,
  Number,
  Math,
  Promise,
  Set,
  Array,
  parseInt
});

[
  'web/frontend/recordings2-shared.js',
  'web/frontend/recordings2-folder-artwork.js',
  'web/frontend/recordings2-actions.js',
  'web/frontend/recordings2-folder-page.js',
    'web/frontend/recordings2-folder-refresh.js',
  'web/frontend/recordings2-browser-cards.js',
  'web/frontend/recordings2-folder-dom-cache.js',
  'web/frontend/recordings2-browser-view.js',
  'web/frontend/recordings2.js'
].forEach(path => {
  vm.runInContext(fs.readFileSync(path, 'utf8'), context, {filename: path});
});

async function run() {
  assert.ok(window.VdrSuiteRecordings2Shared);
  assert.ok(window.VdrSuiteRecordings2FolderArtwork);
  assert.ok(window.VdrSuiteRecordings2Actions);
  assert.ok(window.VdrSuiteRecordings2FolderRefresh);
  assert.ok(window.VdrSuiteRecordings2BrowserView);
  assert.ok(window.VdrSuiteRecordings2);
  assert.strictEqual(modules.get('recordings2'), window.VdrSuiteRecordings2);
  assert.strictEqual(window.VdrSuiteRecordingBrowser, undefined);
  // The shipped shell must not retain the retired private Recording owner.
  const appSource = fs.readFileSync('web/frontend/app.js', 'utf8');
  const cacheSource = fs.readFileSync('web/frontend/epg-cache.js', 'utf8');
  const clientSource = fs.readFileSync('web/frontend/api/client-api.js', 'utf8');
  const shellSource = fs.readFileSync('web/frontend/index.html', 'utf8');
  assert.ok(shellSource.includes('data-module="recordings2"'));
  assert.ok(!shellSource.includes('data-module="recordings"'));
  for (const source of [appSource, cacheSource, clientSource]) {
    assert.ok(!source.includes('loadRecordings()'));
    assert.ok(!source.includes('fetchClientRecordingActionValidation'));
    assert.ok(!source.includes('fetchClientRecordingActionExecution'));
  }
  assert.ok(!appSource.includes('VdrSuiteRecordingBrowser'));
  assert.ok(clientSource.includes('function fetchPublicRecordingAction(options)'));

  const test = window.VdrSuiteRecordings2.__test;
  await test.ensurePlaybackRuntime();

  // Native PiP owns the visible video while active. The persistent Live mini
  // shell must disappear completely, then return only if the same video still
  // belongs to that mini shell when PiP is closed. PiP events do not bubble,
  // so the document-level compatibility hook must use the capture phase.
  const pipVideo = {};
  let pipVideoStillInMini = true;
  pipMini = {
    hidden: false,
    dataset: {},
    contains(candidate) {
      return pipVideoStillInMini && candidate === pipVideo;
    }
  };
  assert.strictEqual((documentListeners.enterpictureinpicture || []).length, 1);
  assert.strictEqual((documentListeners.leavepictureinpicture || []).length, 1);
  assert.strictEqual(documentListeners.enterpictureinpicture[0].capture, true);
  assert.strictEqual(documentListeners.leavepictureinpicture[0].capture, true);
  documentListeners.enterpictureinpicture[0].callback({target: pipVideo});
  assert.strictEqual(pipMini.hidden, true);
  assert.strictEqual(pipMini.dataset.vdrSuitePipSuppressed, 'true');
  documentListeners.leavepictureinpicture[0].callback({target: pipVideo});
  assert.strictEqual(pipMini.hidden, false);
  assert.strictEqual(pipMini.dataset.vdrSuitePipSuppressed, undefined);

  documentListeners.enterpictureinpicture[0].callback({target: pipVideo});
  assert.strictEqual(pipMini.hidden, true);
  pipVideoStillInMini = false;
  documentListeners.leavepictureinpicture[0].callback({target: pipVideo});
  assert.strictEqual(
    pipMini.hidden,
    true,
    'leaving PiP must not resurrect a mini shell after the video was reparented'
  );
  assert.strictEqual(pipMini.dataset.vdrSuitePipSuppressed, undefined);
  pipMini = null;

  assert.deepStrictEqual(deferredRuntimeLoads, [
    {
      key: 'vdr-suite-recording-playback-restart-choice-runtime',
      path: '/frontend/recording-playback-restart-choice.js',
      readyBefore: false
    },
    {
      key: 'vdr-suite-session-frontend-sync-runtime',
      path: '/frontend/api/session-frontend-sync.js',
      readyBefore: false
    }
  ], 'legacy-first Recording playback must still load the canonical session owner');
  assert.strictEqual(typeof test.ensurePlaybackRuntime, 'function');
  assert.ok(
    window.VdrSuiteRecordingFastPlayback,
    'legacy-first Recording Detail must establish the canonical fast Recording owner'
  );
  assert.strictEqual(typeof window.VdrSuiteRecordingPlaybackRestartChoice.install, 'function');
  assert.strictEqual(typeof window.VdrSuiteRecordings2Playback.createLivePanel, 'function');
  assert.strictEqual(typeof window.VdrSuiteRecordings2Playback.createPanel, 'function');

  const httpPaths = fs.readFileSync('core/http/src/TestHttpServerPaths.inc', 'utf8');
  assert.ok(httpPaths.includes(
    '{"/frontend/api/session-frontend-sync.js", "api/session-frontend-sync.js",'
  ));

  const shared = window.VdrSuiteRecordings2Shared;
  const folderArtwork = window.VdrSuiteRecordings2FolderArtwork;
  assert.strictEqual(test.normalizePath('/Serien//Tatort/'), 'Serien/Tatort');
  assert.strictEqual(test.decodeDisplayText('Der#20Film_2026'), 'Der Film 2026');
  assert.strictEqual(test.formatDuration(3660), '1 h 1 min');
  assert.strictEqual(test.formatDuration(8), '8 s');
  assert.strictEqual(test.formatDuration(59), '59 s');
  assert.strictEqual(test.formatDuration(60), '1 min');
  assert.strictEqual(test.formatDuration(0), 'Dauer unbekannt');
  assert.strictEqual(test.formatSize(1536), '1.5 GB');

  const recording = {
    title: 'Technischer_Titel',
    path: '/Serien/Tigeren_Club_gggg/2026-07-19.05.55.1-0.rec',
    backendNativeId: '/srv/vdr/video/Serien/Tigeren_Club_gggg/2026-07-19.05.55.1-0.rec',
    metadata: {
      provider: {
        seriesTitle: 'Die Serie',
        episodeTitle: 'Der Fall',
        overview: 'Provider-Zusammenfassung'
      },
      presentation: {
        title: 'Die Serie',
        subtitle: 'S02E04 · Der Fall',
        summary: 'Darstellungstext',
        posterUrl: '/api/recordings/artwork?id=poster',
        placeholderVariant: 4
      }
    }
  };

  assert.strictEqual(test.recordingPathTitle(recording), 'Tigeren Club gggg');
  assert.strictEqual(test.recordingNativeTitle(recording), 'Technischer Titel');
  assert.strictEqual(test.recordingMetadataTitle(recording), 'Die Serie');
  assert.strictEqual(test.recordingTitle(recording), 'Tigeren Club gggg');
  assert.strictEqual(test.recordingTitle({
    title: 'Drama/Neuer_Name',
    path: ''
  }), 'Neuer Name');
  assert.strictEqual(test.recordingTitle({
    title: '',
    path: '',
    metadata: recording.metadata
  }), 'Die Serie');
  assert.strictEqual(test.recordingSubtitle(recording), 'S02E04 · Der Fall');
  assert.strictEqual(test.recordingSummary(recording), 'Darstellungstext');
  assert.strictEqual(test.recordingPosterUrl(recording), '/api/recordings/artwork?id=poster');

  const poster = shared.createPoster(recording);
  assert.strictEqual(poster.children.length, 1);
  assert.strictEqual(
    poster.children[0].src,
    '/vdr-suite/api/recordings/artwork?id=poster'
  );

  // Exercise the actual shared card DOM owner with an opaque Public-v1
  // member rather than reconstructing a native path for display.
  const publicMember = {
    recordingId: 'rec_' + 'a'.repeat(32),
    backendId: 'backend-a',
    title: 'Original/Title_#20',
    recordedAt: '2026-10-20T20:15:00Z',
    durationKnown: false,
    durationSeconds: 3600,
    sizeMb: 1536,
    cardMetadata: {mediaType: 'series', title: 'Face/Off', episodeName: 'Der Fall'},
    preferredArtworkId: 'b'.repeat(32)
  };
  const expectedArtwork = '/api/v1/recordings/' + publicMember.recordingId +
    '/artwork/' + publicMember.preferredArtworkId + '?backendId=backend-a';
  assert.strictEqual(shared.recordingTitle(publicMember), 'Face/Off');
  assert.strictEqual(shared.recordingSubtitle(publicMember), 'Der Fall');
  assert.strictEqual(shared.recordingPosterUrl(publicMember), expectedArtwork);
  const publicCard = window.VdrSuiteRecordings2Cards.createRecordingCard(publicMember);
  assert.strictEqual(publicCard.children[0].children[0].src, '/vdr-suite' + expectedArtwork);
  assert.strictEqual(publicCard.children[1].children[0].textContent, 'Face/Off');
  assert.strictEqual(publicCard.children[1].children[1].textContent, 'Der Fall');
  assert.strictEqual(publicCard.children[1].children[2].textContent,
    shared.formatStart(Date.parse(publicMember.recordedAt) / 1000) +
      ' · Dauer unbekannt · 1.5 GB');
  const noArtwork = Object.assign({}, publicMember, {cardMetadata: undefined, preferredArtworkId: undefined});
  assert.strictEqual(shared.recordingTitle(noArtwork), 'Original/Title_#20');
  assert.strictEqual(shared.createPoster(noArtwork).textContent, '▶');
  assert.strictEqual(publicMember.backendNativeId, undefined);

  // Exercise the actual folder selection owner with a client that has no
  // private detail bridge. Public metadata is requested by the detail owner,
  // not by the folder or by speculative per-card requests.
  const selectionState = {backendId:'backend-a', requestSequence:0, loadingMore:true};
  let detailRenders = 0, detailSchedules = 0;
  const pageOwner = window.VdrSuiteRecordings2FolderPage.create({
    getState: () => selectionState, shared,
    normalizeRecording: test.normalizeRecording,
    render: () => { detailRenders++; }
  }, {schedule: () => { detailSchedules++; }});
  pageOwner.selectRecording({...publicMember, folderCard:true});
  assert.strictEqual(selectionState.selectedRecording.recordingId, publicMember.recordingId);
  assert.strictEqual(selectionState.selectedRecording.backendNativeId, undefined);
  assert.strictEqual(selectionState.selectedRecording.path, undefined);
  assert.strictEqual(selectionState.loadingMore, false);
  assert.strictEqual(detailRenders, 1);
  assert.strictEqual(detailSchedules, 1);
  pageOwner.selectRecording({...publicMember, folderCard:true, backendId:'other'});
  assert(selectionState.error);
  assert.strictEqual(detailSchedules, 1);

  const manualRecording = {
    title: 'Technischer_Titel',
    path: '/Action/Alter_Titel/2026-05-07.07.21.1-0.rec',
    backendNativeId: '/srv/vdr/video/Action/Alter_Titel/2026-05-07.07.21.1-0.rec',
    metadata: {
      provider: {
        source: 'manual',
        title: 'Face/Off – Im Körper des Feindes',
        overview: 'Manuell ausgewählte Beschreibung'
      },
      presentation: {
        title: 'Face/Off – Im Körper des Feindes',
        summary: 'Manuell ausgewählte Beschreibung',
        posterUrl: '/api/vdr/recordings/metadata/image?backend=default',
        placeholderVariant: 2
      },
      manualAssignment: {
        active: true,
        relationshipLocked: true,
        revision: 1
      }
    }
  };
  assert.strictEqual(
    test.recordingTitle(manualRecording),
    'Face/Off – Im Körper des Feindes'
  );
  assert.strictEqual(
    shared.createPoster(manualRecording).children[0].src,
    '/vdr-suite/api/vdr/recordings/metadata/image?backend=default'
  );

  // Private candidates remain under their native Stage path but appear
  // as the original's title plus .shrink throughout Recordings 2.
  const hevc = {
    title: 'Original.shrink',
    path: '/.vdr-suite-shrink-2276JE/2015-12-15.12.29.17-0.rec',
    backendNativeId: '/srv/vdr/video.00/.vdr-suite-shrink-2276JE/2015-12-15.12.29.17-0.rec',
    metadata: {manualAssignment: {active: true},
      presentation: {title: 'Anderer Metadatentitel'}}
  };
  assert.strictEqual(test.recordingPathTitle(hevc), 'Original.shrink');
  assert.strictEqual(test.recordingTitle(hevc), 'Original.shrink');
  const renderedHevc = test.normalizeRecording(hevc);
  assert.strictEqual(renderedHevc.title, 'Original.shrink');
  assert.strictEqual(renderedHevc.backendNativeId, hevc.backendNativeId);
  assert.strictEqual(hevc.title, 'Original.shrink');

  const normalized = test.normalizeRecording(recording);
  assert.strictEqual(normalized.title, 'Tigeren Club gggg');
  assert.strictEqual(recording.title, 'Technischer_Titel');

  assert.strictEqual(folderArtwork.isSeriesFolderPage({path: 'Serien'}), true);
  assert.strictEqual(folderArtwork.isSeriesFolderPage({path: 'Action'}), false);
  const bandOfBrothersRecording = {
    title: '01_Currahee',
    path: '/Serien/Band_of_Brothers/01_Currahee/2016.rec',
    backendNativeId: '/srv/vdr/video/Serien/Band_of_Brothers/01_Currahee/2016.rec',
    metadata: {
      presentation: {
        posterUrl: '/api/vdr/recordings/metadata/image?backend=default&backendNativeId=band&kind=preferred&index=0'
      }
    }
  };
  const singleEpisode = {
    title: 'Pilot',
    path: '/Serien/Einzelfolge/Pilot/2026.rec',
    backendNativeId: '/srv/vdr/video/Serien/Einzelfolge/Pilot/2026.rec',
    metadata: {presentation: {posterUrl: '/api/vdr/recordings/metadata/image?backend=default&backendNativeId=single&kind=preferred&index=0'}}
  };
  const seriesResolved = await folderArtwork.resolveLeaves({
    recordingFolder: true,
    path: 'Serien',
    folders: [
      {name: 'Band of Brothers', path: 'Serien/Band_of_Brothers', recordingCount: 10},
      {name: 'Einzelfolge', path: 'Serien/Einzelfolge', recordingCount: 1}
    ],
    recordings: []
  }, function (path) {
    if (path === 'Serien/Band_of_Brothers') {
      return Promise.resolve({
        recordingFolder: true,
        path,
        folders: [],
        recordings: [bandOfBrothersRecording, Object.assign({}, bandOfBrothersRecording, {title: '02_Der_Erste_Tag'})]
      });
    }
    if (path === 'Serien/Einzelfolge') {
      return Promise.resolve({
        recordingFolder: true,
        path,
        folders: [],
        recordings: [singleEpisode]
      });
    }
    throw new Error('Unexpected folder lookup: ' + path);
  });
  assert.strictEqual(seriesResolved.folders.length, 1);
  assert.strictEqual(seriesResolved.folders[0].name, 'Band of Brothers');
  assert.strictEqual(
    seriesResolved.folders[0].representativeRecording,
    bandOfBrothersRecording
  );
  assert.strictEqual(seriesResolved.recordings.length, 1);
  assert.strictEqual(seriesResolved.recordings[0], singleEpisode);

  const seriesCover = folderArtwork.create(seriesResolved.folders[0]);
  assert.ok(seriesCover);
  assert.ok(seriesCover.className.includes('is-native'));
  assert.strictEqual(seriesCover.children.length, 1);
  assert.strictEqual(
    seriesCover.children[0].src,
    '/vdr-suite/api/vdr/recordings/metadata/image?backend=default&backendNativeId=band&kind=preferred&index=0'
  );

  // Canonical projections include resolved empty artwork and embedded leaves.
  let canonicalReads = 0;
  const canonicalFolders = await folderArtwork.resolveLeaves({
    recordingFolder: true, path: 'Serien', recordings: [],
    folders: [
      {name: 'Band of Brothers', path: 'Serien/Band_of_Brothers', recordingCount: 10,
        singleRecordingLeaf: false, representativePosterUrl: bandOfBrothersRecording.metadata.presentation.posterUrl},
      {name: 'No cover', path: 'Serien/No cover', recordingCount: 1,
        singleRecordingLeaf: false, representativePosterUrl: ''},
      {name: 'Einzelfolge', path: 'Serien/Einzelfolge', recordingCount: 1,
        singleRecordingLeaf: true, singleRecording: singleEpisode}
    ]
  }, () => { canonicalReads += 1; return Promise.resolve(null); });
  assert.strictEqual(canonicalReads, 0);
  assert.strictEqual(canonicalFolders.folders.length, 2);
  assert.strictEqual(canonicalFolders.recordings[0], singleEpisode);
  assert.strictEqual(folderArtwork.create(canonicalFolders.folders[0]).children[0].src, seriesCover.children[0].src);
  assert.strictEqual(folderArtwork.create(canonicalFolders.folders[1]), null);

  assert.throws(() => test.applyFolderData({recordingFolder: false}, false), /gültigen Aufnahmeordner/);
  test.applyFolderData({
    recordingFolder: true,
    path: 'Serien',
    parentPath: '',
    folders: [],
    recordings: [recording],
    recordingCount: 1,
    returnedCount: 1
  }, false);

  const deleteState = {
    data: {
      folders: [],
      recordings: [
        {recordingId: 'delete-me', backendNativeId: '/srv/vdr/video/delete-me.rec'},
        {recordingId: 'keep-me', backendNativeId: '/srv/vdr/video/keep-me.rec'}
      ]
    },
    serverRecordings: [
      {recordingId: 'delete-me', backendNativeId: '/srv/vdr/video/delete-me.rec'},
      {recordingId: 'keep-me', backendNativeId: '/srv/vdr/video/keep-me.rec'}
    ],
    promotedRecordings: [],
    recordings: [],
    serverRecordingCount: 2
  };
  const deleteRefresh = window.VdrSuiteRecordings2FolderRefresh.create({
    getState() { return deleteState; },
    fetchClientRecordingFolder() { return Promise.resolve({}); },
    pageSize: 50,
    normalizePath(value) { return String(value || ''); },
    number(value, fallback) {
      const parsed = Number(value);
      return Number.isFinite(parsed) ? parsed : fallback;
    },
    shared: shared,
    folderArtwork: null,
    normalizeRecordings(value) { return value; },
    applyFolderData() {},
    render() {},
    loadFolder() {}
  });
  deleteRefresh.updatePresentedFolderState();
  assert.strictEqual(deleteState.recordings.length, 2);
  assert.strictEqual(deleteRefresh.forgetRecording({
    recordingId: 'delete-me',
    backendNativeId: '/srv/vdr/video/delete-me.rec'
  }), true);
  assert.deepStrictEqual(
    Array.from(deleteState.recordings).map(item => item.recordingId),
    ['keep-me']
  );
  assert.strictEqual(deleteState.serverRecordingCount, 1);
  assert.strictEqual(deleteState.data.recordingCount, 1);
  assert.strictEqual(deleteRefresh.forgetRecording({recordingId: 'missing'}), false);

  // VDR reuses list IDs after deletion; a late completion must not hide its successor.
  const successor = {backendId: 'default', recordingId: '576', backendNativeId: '/srv/vdr/video/successor.rec'};
  const source = {backendId: 'default', recordingId: '576', backendNativeId: '/srv/vdr/video/source.rec'};
  deleteState.serverRecordings = [successor, {...source, recordingId: '580'}];
  deleteState.serverRecordingCount = 2;
  deleteState.data.recordings = deleteState.serverRecordings.slice();
  deleteRefresh.updatePresentedFolderState();
  assert.strictEqual(deleteRefresh.sameRecordingIdentity(successor, source), false);
  assert.strictEqual(deleteRefresh.sameRecordingIdentity({...source, backendId: 'other'}, source), false);
  assert.strictEqual(deleteRefresh.forgetRecording(source), true);
  assert.deepStrictEqual(Array.from(deleteState.recordings), [successor]);
  assert.deepStrictEqual(Array.from(deleteState.data.recordings), [successor]);
  assert.strictEqual(deleteState.serverRecordingCount, 1);

  console.log('recordings2 modular runtime ok');
}

run().catch(error => {
  console.error(error);
  process.exitCode = 1;
});

function verifyNavigationBeforeRuntimeLoads() {
  let requests = 0;
  const tab = {classList: {contains: name => name === 'active'}, addEventListener() {}};
  const shared = {
    selectedBackendId: () => 'default', normalizePath: value => value || '',
    platform: () => null, clientApi: () => null
  };
  const lateWindow = {
    VdrSuiteRecordings2Shared: shared,
    VdrSuiteRecordings2BrowserView: {create: () => ({renderLoading() {}})},
    VdrSuiteRecordings2FolderRefresh: {create: () => ({
      stop() {}, schedule() {}, requestFolder() { requests++; return new Promise(() => {}); }
    })}
  };
  vm.runInNewContext(fs.readFileSync('web/frontend/recordings2.js', 'utf8'), {
    window: lateWindow, console,
    document: {querySelector: () => tab, querySelectorAll: () => [tab],
      getElementById: () => null, addEventListener() {}}
  });
  assert.strictEqual(requests, 1, 'the already-selected recording tab must load when its deferred runtime arrives');
}
verifyNavigationBeforeRuntimeLoads();
