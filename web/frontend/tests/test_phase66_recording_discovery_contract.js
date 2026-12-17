'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');

const frontendRoot = path.join(__dirname, '..');
const repoRoot = path.join(frontendRoot, '..', '..');

function read(relativePath) {
  return fs.readFileSync(path.join(repoRoot, relativePath), 'utf8');
}

const source = read('web/frontend/home-recording-discovery.js');
const bootstrap = read('web/frontend/home-recording-discovery-bootstrap.js');
const clientApi = read('web/frontend/api/client-api.js');
const genreClientApi = read('web/frontend/api/genre-client-api.js');
const genres = read('web/frontend/modules/genres.js');
const continueWatching = read('web/frontend/home-continue-watching.js');
const httpPaths = read('core/http/src/TestHttpServerPaths.inc');
const index = read('web/frontend/index.html');
const makefile = read('Makefile');
const sliceMake = read('mk/phase66-recording-discovery.mk');

// Newly Recorded consumes the bounded public recording view; older servers
// can still use the explicitly retained compatibility read.
assert(source.includes("typeof client.fetchPublicHomeNew === 'function'"));
assert(source.includes('? client.fetchPublicHomeNew : client.fetchClientRecordings'));
assert(clientApi.includes("query: {backendId, view: 'new', limit, offset}"));
assert(source.includes('fetchNewlyPage(client, backendId, cache)'));
assert(source.includes("backend: backendId"));
assert(source.includes("sort: 'startTime'"));
assert(source.includes("order: 'desc'"));
assert(source.includes('limit: NEW_LIMIT'));
assert(clientApi.includes("requestJson('/api/vdr/recordings/query', options)"));

// Folder discovery consumes the existing recording hierarchy and canonical folder owner.
assert(source.includes('publicMode ? client.fetchPublicRecordingFolder : client.fetchClientRecordingFolder'));
assert(source.includes('payload.publicFolder === true'));
assert(source.includes('return requestPage(nextOffset)'));
assert(clientApi.includes("view: 'folders'"));
assert(source.includes("path: ''"));
assert(source.includes('limit: FOLDER_LIMIT'));
assert(source.includes("global.VdrSuiteRecordings2.openFolder(path)"));
assert(clientApi.includes("requestJson('/api/vdr/recordings/folder', backendQueryOptions(options))"));

// Genre discovery consumes the existing metadata genre truth and existing genre browser.
assert(source.includes("scope: 'recordings'"));
assert(source.includes('publicRead ? client.fetchPublicGenreRecordings : client.fetchClientGenreRecordings'));
assert(source.includes("global.VdrSuiteGenres.openRecordingGenre(entry"));
assert(genreClientApi.includes("base.requestJson('/api/metadata/genres'"));
assert(!genreClientApi.includes("base.requestJson('/api/metadata/genres/recordings'"));
assert(genreClientApi.includes('return fetchPublicGenreRecordings(options);'));
assert(genres.includes('client.fetchPublicGenreRecordings(options)'));
assert(!genres.includes('client.fetchClientGenreRecordings('));
assert(genreClientApi.includes("base.requestJson('/api/v1/genres/recordings'"));
assert(genres.includes('openRecordingGenre: function (entry, options)'));

// Series membership is projection-only: the canonical `series` endpoint remains the sole membership authority.
assert(source.includes("text(entry.id).toLowerCase() === 'series'"));
assert(source.includes('canonicalRecordings(payload, backendId)'));
assert(source.includes('limit: SERIES_PAGE_LIMIT'));
assert(source.includes('offset: offset'));
assert(source.includes('page.hasMore') || source.includes('payload.hasMore'));
assert(!source.includes('filter(isSeriesRecording)'));
assert(!source.includes('function isSeriesRecording'));
assert(!source.includes("text(value.contentKind) === 'series-episode'"));
assert(!source.includes('homeSeriesId'));
assert(!source.includes('seriesCatalog'));
assert(!source.includes('SERIES_MEMBER_LIMIT'));
assert(!source.includes('SERIES_LIMIT'));

// Persisted metadata enriches canonical members through the existing scoped
// queue. A projected Public-v1 ID uses the public detail; native-only old
// cards still have the historical compatibility branch.
assert(source.includes("client.requestJson('/api/v1/recordings/' + publicId"));
assert(source.includes('readFreshRecordingMetadata(task.client, cache.backendId, task.nativeId, task.recording)'));
assert(source.includes("client.requestJson('/api/vdr/recordings/metadata'"));
assert(source.includes('backendNativeId: nativeId'));
assert(source.includes("cache: 'no-store'"));
assert(source.includes("credentials: 'same-origin'"));
assert(source.includes('const SERIES_METADATA_CONCURRENCY = 4'));
assert(source.includes('const SERIES_METADATA_TOTAL_CONCURRENCY = SERIES_METADATA_CONCURRENCY'));
assert(source.includes('cache.active < SERIES_METADATA_TOTAL_CONCURRENCY'));
assert(source.includes('cache.inflight.has(nativeId)'));
assert(source.includes('function requestSeriesRecordingMetadata(client, backendId, nativeId, generation, options)'));
// Committed metadata changes use the scoped SSE readback, not the retired retry loop.
assert(source.includes('function scheduleSeriesChangeRefresh()'));
assert(source.includes('readFreshRecordingMetadata(client, backendId, task.nativeId, task.recording)'));
assert(source.includes('readChangedMetadata: readChangedMetadata'));
assert(!source.includes('scheduleSeriesMetadataRetry('));
assert(source.includes('richProviderId !== 0'));
assert(source.includes('rich.get(nativeId) || null'));
assert(!source.includes('fetch("https://'));
assert(!source.includes('tmdb.org'));
assert(!source.includes('tvmaze'));

// Recording identity and navigation remain owned by Recordings 2; Home does not synthesize a second ID.
assert(source.includes("return text(recording && (recording.recordingId || recording.id))"));
assert(source.includes("global.VdrSuiteRecordings2.openRecording(recording"));
assert(source.includes("selectShellModule('recordings2')"));
assert(source.includes("backLabel: config.backLabel || '← Zurück zu Home'"));
assert(source.includes("onClose: typeof config.onClose === 'function' ? config.onClose : returnHome"));
assert(source.includes("backLabel: '← Zurück zur Staffel'"));
assert(source.includes(
  'function renderSeriesDetail(series, selectedSeason, backendId, options, surface)'
));
assert(source.includes(
  'function seriesMetadataPendingForDetail(series, backendId)'
));
assert(source.includes(
  'config.metadataLoading === true ||'
));
assert(source.includes(
  'seriesMetadataPendingForDetail(series, backendId)'
));
assert(source.includes(
  'cache.unsettledNativeIds.has(nativeId)'
));
assert(source.includes(
  'cache.inflight.has(nativeId)'
));
assert(source.includes(
  'canEnrich && hierarchyIncomplete'
));
assert(!source.includes('homeRecordingId'));
assert(source.includes('mountFolderSeries: mountFolderSeries'));
assert(source.includes('!allowPartial && members.length !== expected'));
assert(source.includes('appendOriginalFolderButton(surface)'));
assert(source.includes('Alle Aufnahmen im Ordner'));
assert(bootstrap.includes('discovery.mountFolderSeries(expansion, seriesPath, backendId'));
assert(bootstrap.includes('folderId:text(currentEntry() && currentEntry().folderId)'));
assert(source.includes('prioritizeInlineRailArtwork(view.episodeRail)'));

// Existing metadata/artwork projection is reused with browser-native lazy image loading and fallback.
assert(source.includes('presentation(recording).posterUrl || artwork.preferredUrl'));
assert(source.includes('member.posterUrl || recordingPosterUrl(recording)'));
assert(source.includes("image.loading = 'lazy'"));
assert(!source.includes('resolveArtwork'));
assert(!source.includes('fetchArtwork'));

// Initial Home discovery must render from canonical Recording data without starting
// Native Recording Metadata fan-out. Rich metadata remains available to later
// interaction-owned paths, but it is not part of initial Home readiness.
function functionBody(name, nextName) {
  const start = source.indexOf('  function ' + name + '(');
  const end = source.indexOf('  function ' + nextName + '(', start + 1);
  assert(start >= 0, name + ' must exist');
  assert(end > start, nextName + ' must follow ' + name);
  return source.slice(start, end);
}

const initialRandomGenre = functionBody('loadRandomGenre', 'loadSeries');
const initialSeries = functionBody('loadSeries', 'loadGenres');
const seriesScan = functionBody('fetchAllSeriesRecordings', 'fetchBoundedRandomGenreRecordings');

assert(initialRandomGenre.includes('fetchSeriesRecordingMetadata('));
assert(
  initialRandomGenre.indexOf('renderRecordingRail(') <
    initialRandomGenre.indexOf('fetchSeriesRecordingMetadata('),
  'Random Genre must render Recording data before bounded Metadata artwork enrichment'
);
assert(!initialSeries.includes('waitForSeriesRepresentatives('));
assert(!initialSeries.includes('startSeriesCompletion('));
assert(initialSeries.includes('resolvedSeriesMetadata('));
assert(initialSeries.includes('prefetchSeriesRepresentativeMetadata('));
// Compact Public-v1 cards must not suppress automatic repair of incomplete series.
const publicSeriesRepair = initialSeries.slice(initialSeries.indexOf('if (recordings.every(isPublicHomeRecording))'));
assert(publicSeriesRepair.includes('!seriesCoverPosterUrl(series, backendId) || !series.nativeMetadataAvailable'));
assert(publicSeriesRepair.includes('fetchSeriesRecordingMetadata(client, representatives'));
assert(publicSeriesRepair.includes('publicOnDemand: true, refreshUnsettled: true'));
assert(publicSeriesRepair.indexOf('fetchSeriesRecordingMetadata(client, representatives') < publicSeriesRepair.indexOf('return rendered;'));
assert(source.includes('const richSeriesTitle = text(rich.seriesTitle)'));

assert(
  initialSeries.indexOf('applySeriesProjection(') <
    initialSeries.indexOf('prefetchSeriesRepresentativeMetadata('),
  'Series must publish the Recording-derived projection before representative Metadata artwork enrichment'
);
assert(!initialSeries.includes('waitForSeriesRepresentatives('));
assert(!initialSeries.includes('startSeriesCompletion('));
assert(!seriesScan.includes('prefetchSeriesRepresentativeMetadata('));
assert(seriesScan.includes('const explicitTotal = Number(rawTotal);'));
assert(source.includes('const SERIES_TAIL_PAGE_CONCURRENCY = 2')); 
assert(seriesScan.includes('offsets.slice(index, index + SERIES_TAIL_PAGE_CONCURRENCY)'));
assert(seriesScan.includes('Promise.all(batch.map(requestPage))'));
assert(seriesScan.includes('return requestSequential(nextOffset);'));
assert(
  seriesScan.indexOf('onProgress(recordings.slice())') <
    seriesScan.indexOf('Promise.all(batch.map(requestPage))'),
  'Series must publish the first cache page before parallel tail completion'
);
assert(initialRandomGenre.includes("renderRecordingRail("));
assert(
  /applySeriesProjection\(\s*recordings,\s*backendId\s*\)/.test(initialSeries),
  'Series must publish an initial Recording-derived projection without Rich Metadata'
);

// Home-root Recording data reads stay immediate. The separate image-only
// observer may defer offscreen HTTP image requests, never the Recording rails.
const imageObserverStart = source.indexOf('  let deferredArtworkObserver = null;');
const imageObserverEnd = source.indexOf('\n  function createPosterArtwork(', imageObserverStart);
assert(imageObserverStart >= 0 && imageObserverEnd > imageObserverStart,
  'demand-only artwork observer must remain isolated to the image loader');
const recordingDiscoveryWithoutArtworkObserver =
  source.slice(0, imageObserverStart) + source.slice(imageObserverEnd);
assert(!recordingDiscoveryWithoutArtworkObserver.includes('new global.IntersectionObserver'));
assert(!recordingDiscoveryWithoutArtworkObserver.includes("rootMargin: '320px 0px'"));
assert(source.includes('global.setTimeout(function () {'));
assert(source.includes('refreshForHome();'));
assert(source.includes('Promise.allSettled(loads)'));
assert(source.includes('loadNewly(client, backendId, generation, {'));
assert(source.includes('loadGenres(client, backendId, generation, {'));
assert(source.includes("loadSeries(client, backendId, generation, [{id: 'series'}]"));
assert(source.includes('loadFolders(client, backendId, generation, {'));
assert(source.includes('retainVisible: true'));
assert(!source.includes('parallelHomeResume'));
assert(!source.includes('includeSeries'));
assert(!source.includes('state.seriesAvailable'));
assert(!source.includes('recordingRefreshBusy'));
const genreLoad = functionBody('loadGenres', 'scheduleRandomFolderInline');
assert(!genreLoad.includes('loadSeries('),
  'Genres must not own or await Series refresh work');
assert(source.includes("'Neu aufgenommene Inhalte sind vorübergehend nicht verfügbar.'"));
assert(source.includes("'Genres sind vorübergehend nicht verfügbar.'"));
assert(source.includes("'Aufnahmeordner sind vorübergehend nicht verfügbar.'"));

// Home registers Recording owners before the Live Hero. The deferred loader remains
// an idempotent fallback for older/bootstrap paths, not the Home critical-path gate.
const discoveryScript = '<script src="../frontend/home-recording-discovery.js"></script>';
const heroScript = '<script src="../frontend/home-live-hero.js"></script>';
assert(index.includes(discoveryScript));
assert(index.includes(heroScript));
assert(index.indexOf(discoveryScript) < index.indexOf(heroScript));
assert(bootstrap.includes("loadVdrSuiteDeferredRuntime("));
assert(bootstrap.includes("'/frontend/home-recording-discovery.js'"));
assert(httpPaths.includes('{"/frontend/home-recording-discovery.js", "home-recording-discovery.js"'));
assert(httpPaths.includes('{"/frontend/platform/deferred-runtime-loader.js", "platform/deferred-runtime-loader.js", "application/javascript; charset=utf-8", "home-recording-discovery-bootstrap.js"}'));

// 66.4 stays on its existing composition path and is not repurposed as the 66.5 owner.
assert(httpPaths.includes('{"/frontend/home-live-hero.js", "home-live-hero.js", "application/javascript; charset=utf-8", "home-continue-watching.js"}'));
assert(!continueWatching.includes('VdrSuiteHomeRecordingDiscovery'));

// No new playback/history/recommendation owner is introduced by this follow-up.
assert(!source.includes('MediaSession'));
assert(!source.includes('navigator.mediaSession'));
assert(!source.includes('localStorage'));
assert(!source.includes('/history'));
assert(!source.includes('recommendation'));
assert(!source.includes('ranking'));

// The ordinary frontend and packaging gates include the actual production assets.
assert(makefile.includes('include mk/phase66-recording-discovery.mk'));
assert(sliceMake.includes('test-ci-frontend: test-phase66-recording-discovery-frontend'));
assert(sliceMake.includes('test-ci-packaging: test-phase66-recording-discovery-install-staging'));
assert(sliceMake.includes('web/frontend/home-recording-discovery-bootstrap.js'));
assert(sliceMake.includes('web/frontend/home-recording-discovery.js'));

console.log('phase66 recording discovery production composition contract ok');