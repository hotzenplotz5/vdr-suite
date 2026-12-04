'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const frontendRoot = path.join(__dirname, '..');
const source = [
  fs.readFileSync(path.join(frontendRoot, 'platform', 'helpers.js'), 'utf8'),
  fs.readFileSync(path.join(frontendRoot, 'home-recording-discovery.js'), 'utf8')
].join('\n');

const transitions = [];
const openedRecordings = [];
const openedFolders = [];
const openedGenres = [];
const previewReasons = [];
const scheduled = [];

const context = {
  window: {},
  console
};
context.window.window = context.window;
context.window.document = null;
context.window.setTimeout = function (callback) {
  scheduled.push(callback);
  return scheduled.length;
};
context.window.selectModule = function (moduleName) {
  transitions.push(moduleName);
  return true;
};
context.window.VdrSuiteHomeLivePreview = {
  cancel(reason) {
    previewReasons.push(reason);
  }
};
context.window.VdrSuiteRecordings2 = {
  openRecording(recording, options) {
    openedRecordings.push({recording, options});
  },
  openFolder(folderPath) {
    openedFolders.push(folderPath);
  }
};
context.window.VdrSuiteGenres = {
  openRecordingGenre(entry, options) {
    openedGenres.push({entry, options});
    return true;
  }
};
context.window.VdrSuitePlatform = {
  getSelectedBackendId() { return 'default'; },
  getSelectedModule() { return 'overview'; },
  getClientApi() { return null; }
};

vm.createContext(context);
vm.runInContext(source, context);

const api = context.window.VdrSuiteHomeRecordingDiscovery;
assert(api && api._test);

const sameBackend = {
  recordingId: 'recording-1',
  backendId: 'default',
  title: 'Film Eins'
};
const inheritedBackend = {
  id: 'recording-2',
  title: 'Film Zwei'
};
const foreignBackend = {
  recordingId: 'recording-3',
  backendId: 'remote-b',
  title: 'Fremde Aufnahme'
};
const missingIdentity = {
  backendId: 'default',
  title: 'Ohne ID'
};

const canonical = api._test.canonicalRecordings({
  recordings: [sameBackend, inheritedBackend, foreignBackend, missingIdentity]
}, 'default');
assert.strictEqual(canonical.length, 2);
assert.strictEqual(canonical[0], sameBackend);
assert.strictEqual(canonical[1], inheritedBackend);

const genres = api._test.canonicalGenres({genres: [
  {id: 'movie', count: 3},
  {id: 'series', count: 1},
  {id: 'empty', count: 0},
  {id: '', count: 4}
]});
assert.strictEqual(genres.length, 2);
assert.strictEqual(genres[0].id, 'movie');
assert.strictEqual(genres[1].id, 'series');

const folders = api._test.canonicalFolders({folders: [
  {name: 'Filme', path: 'Filme'},
  {name: 'Serien', path: 'Serien'},
  {name: '', path: ''}
]});
assert.strictEqual(folders.length, 2);
assert.strictEqual(folders[0].path, 'Filme');
assert.strictEqual(folders[1].path, 'Serien');

const seriesRecording = {
  recordingId: 'series-1',
  backendId: 'default',
  backendNativeId: '/srv/vdr/video/Serien/The_Walking_Dead/S10E15.rec',
  path: 'Serien/The Walking Dead/S10E15 Prinzessin',
  metadata: {
    provider: {
      contentKind: 'series-episode',
      seriesId: 'series:42',
      seriesTitle: 'The Walking Dead',
      episodeTitle: 'Prinzessin',
      seasonNumber: 10,
      episodeNumber: 15
    },
    presentation: {
      posterUrl: '/api/vdr/recordings/metadata/image?kind=preferred'
    }
  }
};
assert.strictEqual(api._test.recordingPosterUrl(seriesRecording), '/api/vdr/recordings/metadata/image?kind=preferred');
assert.strictEqual(api._test.recordingBackendNativeId(seriesRecording), '/srv/vdr/video/Serien/The_Walking_Dead/S10E15.rec');
assert.strictEqual(api._test.recordingPosterUrl({
  metadata: {artwork: {preferredUrl: '/cached/poster.jpg'}}
}), '/cached/poster.jpg');
assert.strictEqual(api._test.canonicalSeriesPath(seriesRecording), 'Serien/The Walking Dead');

const projectedFromRichMetadata = api._test.seriesMemberProjection({
  recordingId: 'rich-1',
  backendId: 'default',
  backendNativeId: 'native-rich-1',
  path: 'Serien/The Walking Dead/S10E14 Abschiede',
  metadata: {provider: {}}
}, {
  available: true,
  mediaType: 'series',
  provider: 'tvscraper',
  providerId: 1402,
  title: 'The Walking Dead',
  episodeName: 'Abschiede',
  seasonNumber: 10,
  episodeNumber: 14,
  preferredArtwork: {
    available: true,
    url: '/api/vdr/recordings/metadata/image?backend=default&backendNativeId=native-rich-1&kind=preferred&index=0'
  }
}, 'default');
assert(projectedFromRichMetadata);
assert.strictEqual(projectedFromRichMetadata.seriesTitle, 'The Walking Dead');
assert.strictEqual(projectedFromRichMetadata.seasonNumber, 10);
assert.strictEqual(projectedFromRichMetadata.episodeNumber, 14);
assert.strictEqual(projectedFromRichMetadata.episodeTitle, 'Abschiede');

// A TMDb episode assignment has title="Teil VI", not the parent series title.
// The imported VDR folder/recording metadata still identifies the series.
// No re-import or native info rewrite should be needed to render this rail.
const obiWanImported = {
  recordingId: 'obi-wan-imported-s01e06', backendId: 'default',
  backendNativeId: 'native-obi-wan-6',
  path: 'Serien/Obi-Wan Kenobi/S01E06 Teil VI',
  metadata: {provider: {
    seriesTitle: 'Obi-Wan Kenobi', episodeTitle: 'Teil VI',
    seasonNumber: 1, episodeNumber: 6
  }}
};
const obiWanManualEpisode = {
  available: true, mediaType: 'episode', provider: 'manual',
  providerId: 0, title: 'Teil VI', episodeName: 'Teil VI',
  seasonNumber: 1, episodeNumber: 6,
  preferredArtwork: {available: true, url: '/poster/obi-wan.jpg'}
};
const obiWanMember = api._test.seriesMemberProjection(
  obiWanImported, obiWanManualEpisode, 'default');
assert.strictEqual(obiWanMember.seriesTitle, 'Obi-Wan Kenobi',
  'the imported episode title must not replace the series name');
assert.strictEqual(obiWanMember.episodeTitle, 'Teil VI',
  'the real episode title stays intact');
assert.strictEqual(api._test.buildSeriesProjection([obiWanMember])[0].title,
  'Obi-Wan Kenobi', 'the Series card uses the series identity, not the final episode');
const obiWanFolderFallback = api._test.seriesMemberProjection({
  recordingId: 'obi-wan-imported-no-provider',
  path: 'Serien/Obi-Wan Kenobi/S01E06 Teil VI',
  metadata: {provider: {}}
}, obiWanManualEpisode, 'default');
assert.strictEqual(obiWanFolderFallback.seriesTitle, 'Obi-Wan Kenobi',
  'the VDR series folder is used when the provider series title is absent');
assert.strictEqual(obiWanFolderFallback.episodeTitle, 'Teil VI');

// Regression: native/tvscraper "series" metadata can contain the episode
// title in its title slot. A rich metadata readback must not replace the
// existing canonical series name with the last episode title.
const misleadingObiWanNative = {
  available: true, provider: 'tvscraper', mediaType: 'series',
  providerId: 456, title: 'Teil VI', episodeName: 'Teil VI',
  seasonNumber: 1, episodeNumber: 6,
  preferredArtwork: {available: true, url: '/poster/obi-wan.jpg'}
};
const obiWanMislabelledMember = api._test.seriesMemberProjection(
  obiWanImported, misleadingObiWanNative, 'default');
assert.strictEqual(obiWanMislabelledMember.seriesTitle, 'Obi-Wan Kenobi',
  'mislabelled rich series title cannot become the parent Series card title');
assert.strictEqual(obiWanMislabelledMember.episodeTitle, 'Teil VI');
const obiWanMislabelledWithoutProvider = api._test.seriesMemberProjection({
  recordingId: 'obi-wan-no-provider', path: 'Serien/Obi-Wan Kenobi/S01E06 Teil VI',
  metadata: {provider: {}}
}, misleadingObiWanNative, 'default');
assert.strictEqual(obiWanMislabelledWithoutProvider.seriesTitle, 'Obi-Wan Kenobi',
  'canonical series folder fixes the label without an independent provider series title');
assert.strictEqual(api._test.buildSeriesProjection([
  obiWanMember, obiWanMislabelledMember
])[0].title, 'Obi-Wan Kenobi',
  'late rich metadata must not overwrite an already-correct series group title');
const misleadingAndorNative = api._test.seriesMemberProjection({
  recordingId: 'andor-last', path: 'Serien/Andor/S02E12 Jedha, Kyber, Erso',
  metadata: {provider: {
    seriesTitle: 'Jedha, Kyber, Erso', episodeTitle: 'Jedha, Kyber, Erso'
  }}
}, {
  available: true, provider: 'tvscraper', mediaType: 'series',
  providerId: 504, title: 'Jedha, Kyber, Erso',
  episodeName: 'Jedha, Kyber, Erso', seasonNumber: 2, episodeNumber: 12
}, 'default');
assert.strictEqual(misleadingAndorNative.seriesTitle, 'Andor',
  'provider and native episode-name collisions must fall back to the series folder');
assert.strictEqual(misleadingAndorNative.episodeTitle, 'Jedha, Kyber, Erso');
const misleadingFoundationNative = api._test.seriesMemberProjection({
  recordingId: 'foundation-episode', path: 'Serien/Foundation/S01E05 Erwachen',
  metadata: {provider: {}}
}, {
  available: true, provider: 'tvscraper', mediaType: 'series',
  providerId: 643, title: 'Erwachen', episodeName: 'Erwachen',
  seasonNumber: 1, episodeNumber: 5
}, 'default');
assert.strictEqual(misleadingFoundationNative.seriesTitle, 'Foundation');

const andorEpisodeMember = api._test.seriesMemberProjection({
  recordingId: 'andor-imported', path: 'Serien/Andor/S01E03 Jedha, Kyber, Erso',
  metadata: {provider: {}}
}, {
  available: true, mediaType: 'episode', provider: 'manual',
  providerId: 0, title: 'Jedha, Kyber, Erso', episodeName: 'Jedha, Kyber, Erso',
  seasonNumber: 1, episodeNumber: 3
}, 'default');
assert.strictEqual(andorEpisodeMember.seriesTitle, 'Andor');
assert.strictEqual(andorEpisodeMember.episodeTitle, 'Jedha, Kyber, Erso');

assert(projectedFromRichMetadata.posterUrl.includes('kind=preferred'));

const stargateTimestampRecording = {
  recordingId: 'stargate-timestamp-1',
  backendId: 'default',
  backendNativeId: '/srv/vdr/video/Serien/Stargate_Universe/2016-01-05.10.52.3-0.rec',
  path: 'Serien/Stargate Universe/2016-01-05.10.52.3-0.rec',
  metadata: {
    provider: {},
    presentation: {posterUrl: '/fallback/stargate-universe.jpg'}
  }
};
const stargatePreferredArtwork =
  '/api/vdr/recordings/metadata/image?backend=default&backendNativeId=stargate-timestamp-1&kind=preferred';
const stargatePortraitArtwork =
  '/api/vdr/recordings/metadata/image?backend=default&backendNativeId=stargate-timestamp-1&kind=image&index=2';
const projectedStargateTimestamp = api._test.seriesMemberProjection(stargateTimestampRecording, {
  available: true,
  mediaType: 'series',
  provider: 'tvscraper',
  providerId: 4242,
  title: 'Stargate Universe',
  episodeName: 'Die Rückkehr',
  seasonNumber: 2,
  episodeNumber: 3,
  preferredArtwork: {available: true, url: stargatePreferredArtwork},
  images: [
    {
      orientation: 'landscape',
      image: {
        available: true,
        url: '/api/vdr/recordings/metadata/image?backend=default&backendNativeId=stargate-timestamp-1&kind=image&index=0'
      }
    },
    {
      orientation: 'portrait',
      image: {available: true, url: stargatePortraitArtwork}
    }
  ]
}, 'default');
assert.strictEqual(projectedStargateTimestamp.seriesTitle, 'Stargate Universe');
assert.strictEqual(projectedStargateTimestamp.seasonNumber, 2);
assert.strictEqual(projectedStargateTimestamp.episodeNumber, 3);
assert.strictEqual(projectedStargateTimestamp.episodeTitle, 'Die Rückkehr');
assert.strictEqual(projectedStargateTimestamp.posterUrl, stargatePortraitArtwork);
assert.notStrictEqual(projectedStargateTimestamp.posterUrl, stargatePreferredArtwork);

const stargateFallbackSeason1 = api._test.seriesMemberProjection({
  recordingId: 'stargate-fallback-s01e01',
  backendId: 'default',
  path: 'Serien/Stargate Universe/S01E01 Air',
  metadata: {
    provider: {},
    presentation: {posterUrl: '/fallback/stargate-season-1.jpg'}
  }
}, null, 'default');
const stargateFallbackSeason3 = api._test.seriesMemberProjection({
  recordingId: 'stargate-fallback-s03e01',
  backendId: 'default',
  path: 'Serien/Stargate Universe/S03E01 Zukunft',
  metadata: {
    provider: {},
    presentation: {posterUrl: '/fallback/stargate-season-3.jpg'}
  }
}, null, 'default');
assert.strictEqual(stargateFallbackSeason1.seasonNumber, 1);
assert.strictEqual(stargateFallbackSeason1.episodeNumber, 1);
const groupedStargate = api._test.buildSeriesProjection([
  stargateFallbackSeason1,
  projectedStargateTimestamp,
  stargateFallbackSeason3
]);
assert.strictEqual(groupedStargate.length, 1);
assert.strictEqual(groupedStargate[0].posterUrl, stargatePortraitArtwork);
assert.deepStrictEqual(
  Array.from(groupedStargate[0].seasons, (season) => season.number),
  [1, 2, 3]
);

const projectedFromNegativeProviderId = api._test.seriesMemberProjection({
  recordingId: 'negative-series-1',
  backendId: 'default',
  backendNativeId: 'native-negative-series-1',
  title: 'EPG Serienname',
  metadata: {provider: {
    seriesTitle: 'EPG Serienname',
    episodeTitle: 'EPG Episodentitel',
    seasonNumber: 9,
    episodeNumber: 99
  }}
}, {
  available: true,
  mediaType: 'series',
  provider: 'tvscraper',
  providerId: -74205,
  title: 'Band of Brothers',
  episodeName: 'Currahee',
  seasonNumber: 1,
  episodeNumber: 1,
  preferredArtwork: {available: true, url: '/metadata/band-of-brothers.jpg'}
}, 'default');
assert(projectedFromNegativeProviderId);
assert.strictEqual(projectedFromNegativeProviderId.seriesKey, 'native:tvscraper:-74205');
assert.strictEqual(projectedFromNegativeProviderId.seriesTitle, 'Band of Brothers');
assert.strictEqual(projectedFromNegativeProviderId.seasonNumber, 1);
assert.strictEqual(projectedFromNegativeProviderId.episodeNumber, 1);
assert.strictEqual(projectedFromNegativeProviderId.episodeTitle, 'Currahee');
assert.strictEqual(projectedFromNegativeProviderId.posterUrl, '/metadata/band-of-brothers.jpg');

const projectedFromZeroProviderId = api._test.seriesMemberProjection({
  recordingId: 'zero-series-1',
  backendId: 'default',
  title: 'Fallback Serienname',
  metadata: {provider: {}}
}, {
  available: true,
  mediaType: 'series',
  provider: 'tvscraper',
  providerId: 0,
  title: 'Rich ohne Identität'
}, 'default');
assert.strictEqual(projectedFromZeroProviderId.seriesKey, 'title:rich ohne identität');

const projectedFromCanonicalPath = api._test.seriesMemberProjection({
  recordingId: 'path-1',
  backendId: 'default',
  backendNativeId: 'native-path-1',
  path: 'Serien/The Walking Dead/S10E15 Prinzessin',
  metadata: {provider: {}}
}, null, 'default');
assert(projectedFromCanonicalPath);
assert.strictEqual(projectedFromCanonicalPath.seriesTitle, 'The Walking Dead');
assert.strictEqual(projectedFromCanonicalPath.seasonNumber, 10);
assert.strictEqual(projectedFromCanonicalPath.episodeNumber, 15);
assert.strictEqual(projectedFromCanonicalPath.episodeTitle, 'Prinzessin');

const projectedManualAbsoluteEpisode = api._test.seriesMemberProjection({
  recordingId: 'manual-band-1',
  backendId: 'default',
  backendNativeId: 'manual-band-native-1',
  path: '/srv/vdr/video/Serien/Band_Of_Brothers_-_Wir_waren_wie_Brüder/01_Currahee/2016-04-01.00.00.1-0.rec',
  metadata: {
    provider: {
      seriesId: 'stale-automatic-series-id',
      seriesTitle: 'Stale automatic title'
    }
  }
}, {
  available: true,
  status: 'ready',
  provider: 'manual',
  mediaType: 'episode',
  providerId: 0,
  title: 'Currahee',
  episodeName: 'Currahee',
  seasonNumber: 1,
  episodeNumber: 1,
  manualAssignment: {
    active: true,
    relationshipLocked: true
  }
}, 'default');

assert(projectedManualAbsoluteEpisode);
assert.strictEqual(
  projectedManualAbsoluteEpisode.seriesKey,
  'folder:serien/band_of_brothers_-_wir_waren_wie_brüder'
);
assert.strictEqual(projectedManualAbsoluteEpisode.seasonNumber, 1);
assert.strictEqual(projectedManualAbsoluteEpisode.episodeNumber, 1);
assert.strictEqual(projectedManualAbsoluteEpisode.episodeTitle, 'Currahee');

const projectedAutomaticAbsoluteEpisode = api._test.seriesMemberProjection({
  recordingId: 'automatic-band-2',
  backendId: 'default',
  backendNativeId: 'automatic-band-native-2',
  path: '/srv/vdr/video/Serien/Band_Of_Brothers_-_Wir_waren_wie_Brüder/02_Der_erste_Tag/2016-04-02.00.00.1-0.rec',
  metadata: {provider: {}}
}, {
  available: true,
  status: 'ready',
  provider: 'tvscraper',
  mediaType: 'series',
  providerId: -74205,
  title: 'Band of Brothers',
  episodeName: 'Der erste Tag',
  seasonNumber: 1,
  episodeNumber: 2
}, 'default');

assert.strictEqual(
  projectedAutomaticAbsoluteEpisode.seriesKey,
  projectedManualAbsoluteEpisode.seriesKey
);

const manualCompatibilityGroup = api._test.buildSeriesProjection([
  projectedManualAbsoluteEpisode,
  projectedAutomaticAbsoluteEpisode
]);

assert.strictEqual(
  manualCompatibilityGroup.length,
  1,
  'manual and automatic episodes in the same canonical VDR Series folder must stay grouped'
);
assert.deepStrictEqual(
  Array.from(
    manualCompatibilityGroup[0].seasons[0].episodes,
    (episode) => episode.episodeNumber
  ),
  [1, 2]
);

const projectedFlatCanonicalMember = api._test.seriesMemberProjection({
  recordingId: 'flat-series-1',
  backendId: 'default',
  title: 'Flat Canonical Series Member',
  metadata: {provider: {}}
}, null, 'default');
assert(projectedFlatCanonicalMember);
assert.strictEqual(projectedFlatCanonicalMember.seriesTitle, 'Flat Canonical Series Member');

const grouped = api._test.buildSeriesProjection([
  projectedFromRichMetadata,
  projectedFromCanonicalPath,
  api._test.seriesMemberProjection({
    recordingId: 'twd-s02e03',
    backendId: 'default',
    path: 'Serien/The Walking Dead/S02E03 Alte Wunden',
    metadata: {provider: {}}
  }, null, 'default'),
  api._test.seriesMemberProjection({
    recordingId: 'other-1',
    backendId: 'default',
    path: 'Serien/Andor/S01E03 Abrechnung',
    metadata: {provider: {}}
  }, null, 'default')
]);
assert.strictEqual(grouped.length, 2);
const walkingDead = grouped.find((entry) => entry.title === 'The Walking Dead');
assert(walkingDead);
assert.strictEqual(walkingDead.episodes.length, 3);
assert.deepStrictEqual(Array.from(walkingDead.seasons, (season) => season.number), [2, 10]);
assert.strictEqual(walkingDead.seasons[1].episodes[0].episodeNumber, 14);
assert.strictEqual(walkingDead.seasons[1].episodes[1].episodeNumber, 15);

class FakeElement {
  constructor(tagName) {
    this.tagName = String(tagName || '').toUpperCase();
    this.children = [];
    this.attributes = {};
    this.dataset = {};
    this.listeners = {};
    this.parentNode = null;
    this.className = '';
    this.textContent = '';
    this.src = '';
    this.alt = '';
    this.loading = '';
    this.type = '';
  }

  setAttribute(name, value) {
    this.attributes[name] = String(value);
  }

  appendChild(child) {
    if (!child) return child;
    child.parentNode = this;
    this.children.push(child);
    return child;
  }

  append() {
    Array.from(arguments).forEach((child) => this.appendChild(child));
  }

  insertBefore(child, before) {
    if (child.parentNode) child.remove();
    child.parentNode = this;
    const index = before ? this.children.indexOf(before) : -1;
    if (index < 0) this.children.push(child);
    else this.children.splice(index, 0, child);
    return child;
  }

  replaceChildren() {
    this.children.forEach((child) => { child.parentNode = null; });
    this.children = [];
    Array.from(arguments).forEach((child) => this.appendChild(child));
  }

  addEventListener(type, handler) {
    if (!this.listeners[type]) this.listeners[type] = [];
    this.listeners[type].push(handler);
  }

  remove() {
    if (!this.parentNode) return;
    const index = this.parentNode.children.indexOf(this);
    if (index >= 0) this.parentNode.children.splice(index, 1);
    this.parentNode = null;
  }

  querySelector(selector) {
    const match = String(selector || '').match(/^\[data-home-discovery-rail="([^"]+)"\]$/);
    if (!match) return null;
    return findElement(this, (element) =>
      element.attributes['data-home-discovery-rail'] === match[1]);
  }

  closest() {
    return null;
  }
}

function findElement(root, predicate) {
  for (const child of root.children || []) {
    if (predicate(child)) return child;
    const nested = findElement(child, predicate);
    if (nested) return nested;
  }
  return null;
}

function findElements(root, predicate, found) {
  const result = found || [];
  for (const child of root.children || []) {
    if (predicate(child)) result.push(child);
    findElements(child, predicate, result);
  }
  return result;
}

function findRail(host, key) {
  return host.querySelector('[data-home-discovery-rail="' + key + '"]');
}

function findRecordingCard(root, recordingId) {
  if (!root) return null;
  return findElement(root, (element) =>
    element.dataset && element.dataset.recordingId === recordingId);
}

function findSeriesCard(root, seriesKey) {
  if (!root) return null;
  return findElement(root, (element) =>
    element.dataset && element.dataset.seriesKey === seriesKey);
}

function findSeriesCards(root) {
  if (!root) return [];
  return findElements(root, (element) =>
    element.dataset && Boolean(element.dataset.seriesKey));
}

function findSeasonButtons(root) {
  if (!root) return [];
  return findElements(root, (element) =>
    element.dataset && element.dataset.seasonNumber !== undefined);
}

function findSeasonButton(root, seasonNumber) {
  return findSeasonButtons(root).find((element) =>
    element.dataset.seasonNumber === String(seasonNumber)) || null;
}

function findEpisodeCards(root) {
  if (!root) return [];
  return findElements(root, (element) =>
    element.dataset && element.dataset.episodeNumber !== undefined &&
    element.dataset.recordingId);
}

function findImage(root) {
  if (!root) return null;
  return findElement(root, (element) => element.tagName === 'IMG');
}

function createProductionHarness(options) {
  const config = options || {};
  const host = new FakeElement('div');
  const calls = {
    recordings: [],
    genres: [],
    genreRecordings: [],
    folders: [],
    metadata: [],
    seriesArtworkSettings: []
  };
  const productionOpenedRecordings = [];
  const modules = [];
  let selectedModule = 'overview';
  let metadataInFlight = 0;
  let metadataMaxInFlight = 0;
  const timers = [];
  const liveListeners = new Map();
  const liveSource = {
    addEventListener(name, listener) { liveListeners.set(name, listener); },
    close() {}
  };

  const client = {
    createClientLiveUpdateSource() { return liveSource; },
    fetchClientRecordings(request) {
      calls.recordings.push(request);
      return Promise.resolve(config.newly || {recordings: []});
    },
    fetchClientGenres(request) {
      calls.genres.push(request);
      return Promise.resolve(config.genres || {genres: []});
    },
    fetchClientGenreRecordings(request) {
      calls.genreRecordings.push(request);
      if (config.seriesError ||
          (config.seriesErrorOffset !== undefined && request.offset >= config.seriesErrorOffset)) {
        return Promise.reject(new Error('series unavailable'));
      }
      const all = config.seriesItems || [];
      const serverLimit = Math.min(Number(request.limit || 0) || 48, 100);
      const offset = Number(request.offset || 0);
      const items = all.slice(offset, offset + serverLimit);
      return Promise.resolve({
        backendId: config.backendId || 'default',
        genreId: 'series',
        total: all.length,
        limit: serverLimit,
        offset,
        hasMore: offset + items.length < all.length,
        items
      });
    },
    fetchClientRecordingFolder(request) {
      calls.folders.push(request);
      return Promise.resolve(config.folders || {folders: []});
    },
    requestJson(route, request) {
      if (String(route || '').includes('/settings/series-artwork')) {
        calls.seriesArtworkSettings.push({route, request});

        if (request && String(request.method || 'GET').toUpperCase() === 'POST') {
          return Promise.resolve(
            config.seriesArtworkSettingsMutation || {
              backendId: config.backendId || 'default',
              provider: 'none',
              configurationSource: 'environment',
              tmdbTokenConfigured: false,
              tmdbTokenSource: 'none',
              restartRequired: false,
              availableProviders: ['none', 'tvmaze', 'tmdb'],
              coverOverrides: []
            }
          );
        }

        return Promise.resolve(
          config.seriesArtworkSettings || {
            backendId: config.backendId || 'default',
            provider: 'none',
            configurationSource: 'environment',
            tmdbTokenConfigured: false,
            tmdbTokenSource: 'none',
            restartRequired: false,
            availableProviders: ['none', 'tvmaze', 'tmdb'],
            coverOverrides: []
          }
        );
      }

      calls.metadata.push({route, request});
      const nativeId = request && request.query && request.query.backendNativeId;
      metadataInFlight += 1;
      metadataMaxInFlight = Math.max(metadataMaxInFlight, metadataInFlight);
      const response = Array.isArray(config.metadataPending) && config.metadataPending.includes(nativeId)
        ? new Promise(function () {})
        : Promise.resolve().then(function () {
          if (Array.isArray(config.metadataErrors) && config.metadataErrors.includes(nativeId)) {
            throw new Error('metadata unavailable');
          }
          if (config.metadataSequenceByNativeId &&
              Object.prototype.hasOwnProperty.call(
                config.metadataSequenceByNativeId,
                nativeId
              )) {
            const sequence = config.metadataSequenceByNativeId[nativeId];
            if (Array.isArray(sequence) && sequence.length) {
              return sequence.shift();
            }
          }
          if (config.metadataByNativeId &&
              Object.prototype.hasOwnProperty.call(config.metadataByNativeId, nativeId)) {
            return config.metadataByNativeId[nativeId];
          }
          return {available: false};
        });
      return response.finally(function () {
        metadataInFlight -= 1;
      });
    }
  };

  const document = {
    readyState: 'loading',
    head: null,
    querySelector(selector) {
      return selector === '[data-home-zone="additional-sections"]' ? host : null;
    },
    createElement(tagName) {
      return new FakeElement(tagName);
    },
    addEventListener() {},
    getElementById() { return null; }
  };

  const productionContext = {window: {}, console};
  productionContext.window.window = productionContext.window;
  productionContext.window.document = document;
  productionContext.window.setTimeout = function (callback, delay) {
    timers.push({
      callback: callback,
      delay: Number(delay || 0)
    });
    return timers.length;
  };
  productionContext.window.selectModule = function (moduleName) {
    modules.push(moduleName);
    selectedModule = moduleName;
    return true;
  };
  productionContext.window.VdrSuiteHomeLivePreview = {cancel() {}};
  productionContext.window.VdrSuiteRecordings2 = {
    openRecording(recording, openOptions) {
      productionOpenedRecordings.push({recording, options: openOptions});
    },
    openFolder() {}
  };
  productionContext.window.VdrSuitePlatform = {
    getSelectedBackendId() { return config.backendId || 'default'; },
    getSelectedModule() { return selectedModule; },
    getClientApi() { return client; }
  };

  vm.createContext(productionContext);
  vm.runInContext(source, productionContext);

  return {
    api: productionContext.window.VdrSuiteHomeRecordingDiscovery,
    host,
    calls,
    openedRecordings: productionOpenedRecordings,
    modules,
    metadataMaxInFlight() { return metadataMaxInFlight; },
    emitRecordingUpdate(sequenceNumber, backendId, recordingNativeIds) {
      const listener = liveListeners.get('update');
      assert(listener, 'Home must subscribe to the committed recordings feed');
      listener({data: JSON.stringify({sequenceNumber, backendId,
        changedDomains: ['recordings'], recordingNativeIds})});
    },
    pendingTimers() {
      return timers.length;
    },
    timerDelays() {
      return timers.map(function (timer) {
        return timer.delay;
      });
    },
    runTimerByDelay(delay) {
      const requested = Number(delay);
      const index = timers.findIndex(function (timer) {
        return timer.delay === requested;
      });
      if (index < 0) return false;
      const timer = timers.splice(index, 1)[0];
      if (typeof timer.callback === 'function') {
        timer.callback();
      }
      return true;
    }
  };
}

function makeEpisode(seriesTitle, seasonNumber, episodeNumber, idPrefix) {
  const season = String(seasonNumber).padStart(2, '0');
  const episode = String(episodeNumber).padStart(2, '0');
  const id = (idPrefix || seriesTitle.toLowerCase().replace(/[^a-z0-9]+/g, '-')) +
    '-s' + season + 'e' + episode;
  return {
    recordingId: id,
    backendId: 'default',
    backendNativeId: 'native-' + id,
    path: 'Serien/' + seriesTitle + '/S' + season + 'E' + episode + ' Folge ' + episode,
    title: 'Serien/' + seriesTitle + '/S' + season + 'E' + episode + ' Folge ' + episode,
    metadata: {provider: {}, presentation: {posterUrl: ''}, artwork: {preferredUrl: ''}}
  };
}

async function waitForMetadataCoverage(calls, expectedCount) {
  for (let attempt = 0; attempt < 100 && calls.metadata.length < expectedCount; attempt += 1) {
    await new Promise((resolve) => setImmediate(resolve));
  }
  assert.strictEqual(calls.metadata.length, expectedCount);
}

function buildLargeCanonicalSeriesSet() {
  const items = [];
  for (let season = 1; season <= 10; season += 1) {
    for (let episode = 1; episode <= 15; episode += 1) {
      if (season === 9 && episode > 10) continue;
      items.push(makeEpisode('The Walking Dead', season, episode, 'twd'));
    }
  }
  assert.strictEqual(items.length, 145);
  for (let seriesIndex = 1; seriesIndex <= 13; seriesIndex += 1) {
    const title = 'Serie ' + String(seriesIndex).padStart(2, '0');
    for (let episode = 1; episode <= 9; episode += 1) {
      items.push(makeEpisode(title, 1, episode, 'series-' + seriesIndex));
    }
  }
  assert.strictEqual(items.length, 262);
  return items;
}

async function proveCanonicalSeriesHierarchyProductionPath() {
  const canonicalSeriesItems = buildLargeCanonicalSeriesSet();
  const heuristicOnly = {
    recordingId: 'heuristic-only',
    backendId: 'default',
    title: 'Serienähnlicher Film',
    metadata: {
      provider: {
        contentKind: 'series-episode',
        seriesId: 'not-authoritative',
        seriesTitle: 'Keine kanonische Serie'
      }
    }
  };

  const production = createProductionHarness({
    newly: {recordings: [heuristicOnly]},
    genres: {genres: [
      {id: 'movie', label: 'Film', count: 1},
      {id: 'series', label: 'Serien', count: canonicalSeriesItems.length}
    ]},
    seriesItems: canonicalSeriesItems,
    folders: {folders: [{name: 'Filme', path: 'Filme', count: 1}]}
  });

  assert.strictEqual(await production.api.refresh(), true);
  assert.strictEqual(production.calls.genreRecordings.length, 3);
  assert.deepStrictEqual(
    production.calls.genreRecordings.map((call) => call.offset),
    [0, 100, 200]
  );
  assert(production.calls.genreRecordings.every((call) => call.limit === 100));
  assert(production.calls.genreRecordings.every((call) => call.backendId === 'default'));
  assert(production.calls.genreRecordings.every((call) => call.genreId === 'series'));
  assert.strictEqual(
    production.calls.seriesArtworkSettings.length,
    1,
    'Home Series discovery must load Series artwork settings exactly once'
  );

  assert.strictEqual(
    production.calls.seriesArtworkSettings[0].route,
    '/api/backends/default/settings/series-artwork',
    'Series artwork settings must remain explicitly backend-scoped'
  );

  const metadataAtVisibleReady = production.calls.metadata.slice();

  assert(
    metadataAtVisibleReady.length > 0,
    'initial Series artwork enrichment must start representative Metadata reads'
  );
  assert(
    metadataAtVisibleReady.length <= 14,
    'initial Series artwork enrichment must stay bounded to one representative per Series'
  );
  assert(
    production.metadataMaxInFlight() >= 1 &&
    production.metadataMaxInFlight() <= 4,
    'representative artwork enrichment must retain bounded Metadata concurrency'
  );

  const seriesRail = findRail(production.host, 'series');
  assert(seriesRail);
  assert.strictEqual(findSeriesCards(seriesRail).length, 14);
  const twdCard = findSeriesCard(seriesRail, 'folder:serien/the walking dead');
  const thirteenthSeries = findSeriesCard(seriesRail, 'folder:serien/serie 13');
  assert(twdCard);
  assert(thirteenthSeries);
  assert(findElement(twdCard, (element) => String(element.textContent).includes('145 Folgen')));
  assert.strictEqual(findImage(twdCard), null);
  assert.strictEqual(findRecordingCard(seriesRail, canonicalSeriesItems[0].recordingId), null);
  assert.strictEqual(findRecordingCard(seriesRail, heuristicOnly.recordingId), null);

  await waitForMetadataCoverage(production.calls, 14);

  for (let turn = 0; turn < 5; turn += 1) {
    await new Promise((resolve) => setImmediate(resolve));
  }

  assert.strictEqual(
    production.calls.metadata.length,
    14,
    'Series artwork enrichment must stop after one representative per Series'
  );
  assert.strictEqual(
    new Set(
      production.calls.metadata.map(
        (call) => call.request.query.backendNativeId
      )
    ).size,
    14,
    'Series representative Metadata reads must remain unique'
  );

  twdCard.listeners.click[0]();
  const seasonButtons = findSeasonButtons(findRail(production.host, 'series'));
  assert.deepStrictEqual(
    seasonButtons.map((button) => Number(button.dataset.seasonNumber)),
    [1, 2, 3, 4, 5, 6, 7, 8, 9, 10]
  );
  const season10 = findSeasonButton(findRail(production.host, 'series'), 10);
  assert(season10);
  season10.listeners.click[0]();
  const episodeCards = findEpisodeCards(findRail(production.host, 'series'));
  assert.strictEqual(episodeCards.length, 15);
  assert.deepStrictEqual(
    episodeCards.map((card) => Number(card.dataset.episodeNumber)),
    [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15]
  );

  const episode15 = canonicalSeriesItems.find((recording) =>
    recording.recordingId === 'twd-s10e15');
  const episode15Card = findRecordingCard(
    findRail(production.host, 'series'),
    episode15.recordingId
  );
  assert(episode15Card);
  episode15Card.listeners.click[0]();
  await Promise.resolve();
  await Promise.resolve();
  assert.strictEqual(production.openedRecordings.length, 1);
  assert.strictEqual(production.openedRecordings[0].recording, episode15);
  assert.strictEqual(production.openedRecordings[0].options.backendId, 'default');
  assert.strictEqual(production.openedRecordings[0].options.backLabel, '← Zurück zur Staffel');
  assert.strictEqual(typeof production.openedRecordings[0].options.onClose, 'function');
  assert.strictEqual(production.modules[0], 'recordings2');

  const seriesRequestsBeforeReturn = production.calls.genreRecordings.length;
  production.openedRecordings[0].options.onClose();
  assert.strictEqual(production.modules[production.modules.length - 1], 'overview');
  assert.strictEqual(production.calls.genreRecordings.length, seriesRequestsBeforeReturn);
  const returnedSeasonRail = findRail(production.host, 'series');
  assert.strictEqual(findEpisodeCards(returnedSeasonRail).length, 15);
  const returnedSeason10 = findSeasonButton(returnedSeasonRail, 10);
  assert(returnedSeason10);
  assert(String(returnedSeason10.className).includes('selected'));
  const backToSeries = findElement(returnedSeasonRail, (element) =>
    element.tagName === 'BUTTON' && element.textContent === '← Serien');
  assert(backToSeries);
  backToSeries.listeners.click[0]();
  assert.strictEqual(findSeriesCards(findRail(production.host, 'series')).length, 14);

  const scopedEpisode = makeEpisode('Scoped Series', 1, 1, 'scoped');
  const foreignSeries = Object.assign({}, makeEpisode('Foreign Series', 1, 1, 'foreign'), {
    backendId: 'remote-b'
  });
  const scoped = createProductionHarness({
    genres: {genres: [{id: 'series', label: 'Serien', count: 2}]},
    seriesItems: [scopedEpisode, foreignSeries]
  });
  assert.strictEqual(await scoped.api.refresh(), true);
  const scopedRail = findRail(scoped.host, 'series');
  assert(findSeriesCard(scopedRail, 'folder:serien/scoped series'));
  assert.strictEqual(findSeriesCard(scopedRail, 'folder:serien/foreign series'), null);
  assert.strictEqual(
    scoped.calls.metadata.length,
    1,
    'backend-scoped Series artwork enrichment must request only the local representative'
  );
  assert.strictEqual(
    scoped.calls.metadata[0].request.query.backendNativeId,
    scopedEpisode.backendNativeId
  );

  const bandEpisode1 = makeEpisode('Band of Brothers', 1, 1, 'band');
  bandEpisode1.metadata.provider = {
    seriesTitle: 'EPG Band of Brothers',
    episodeTitle: 'EPG Currahee',
    seasonNumber: 9,
    episodeNumber: 99
  };
  const bandEpisode2 = makeEpisode('Band of Brothers', 1, 2, 'band');

  const richPreferredArtworkUrl =
    '/api/vdr/recordings/metadata/image?backend=default&backendNativeId=' +
    encodeURIComponent(bandEpisode1.backendNativeId) +
    '&kind=preferred&index=0';

  const enriched = createProductionHarness({
    genres: {genres: [{id: 'series', label: 'Serien', count: 2}]},
    seriesItems: [bandEpisode1, bandEpisode2],
    metadataByNativeId: {
      [bandEpisode1.backendNativeId]: {
        available: true,
        provider: 'tvscraper',
        mediaType: 'series',
        providerId: -74205,
        title: 'Band of Brothers',
        episodeName: 'Currahee',
        seasonNumber: 1,
        episodeNumber: 1,
        preferredArtwork: {
          available: true,
          url: richPreferredArtworkUrl
        }
      }
    }
  });

  assert.strictEqual(await enriched.api.refresh(), true);
  assert.strictEqual(
    enriched.calls.metadata.length,
    1,
    'initial Home must request only one Rich Metadata representative for this Series'
  );
  assert.strictEqual(enriched.metadataMaxInFlight(), 1);

  await new Promise((resolve) => setImmediate(resolve));

  const bandRail = findRail(enriched.host, 'series');
  const bandCard = findSeriesCard(
    bandRail,
    'folder:serien/band of brothers'
  );
  assert(bandCard);
  assert(
    findElement(
      bandCard,
      (element) => element.textContent === 'Band of Brothers'
    ),
    'representative Rich Metadata may upgrade the visible Series title'
  );
  assert.strictEqual(
    findImage(bandCard).src,
    '/api/vdr/recordings/metadata/image?backend=default&backendNativeId=' +
      encodeURIComponent(bandEpisode1.backendNativeId) +
      '&kind=preferred&index=0&variant=home',
    'representative Rich Metadata must upgrade the Series card to the canonical preferred artwork'
  );
  assert.notStrictEqual(
    findImage(bandCard).src,
    richPreferredArtworkUrl
  );

  const unsettledBandEpisode1 = {
    recordingId: 'band-unsettled-1',
    backendId: 'default',
    backendNativeId: 'native-band-unsettled-1',
    path: 'Serien/Band_Of_Brothers_-_Wir_waren_wie_Brüder/01_Currahee/2016-04-01.00.00.1-0.rec',
    title: 'Band_Of_Brothers_-_Wir_waren_wie_Brüder/01_Currahee',
    metadata: {
      provider: {},
      presentation: {posterUrl: ''},
      artwork: {preferredUrl: ''}
    }
  };
  const unsettledBandEpisode2 = {
    recordingId: 'band-unsettled-2',
    backendId: 'default',
    backendNativeId: 'native-band-unsettled-2',
    path: 'Serien/Band_Of_Brothers_-_Wir_waren_wie_Brüder/02_Der_erste_Tag/2016-04-02.00.00.1-0.rec',
    title: 'Band_Of_Brothers_-_Wir_waren_wie_Brüder/02_Der_erste_Tag',
    metadata: {
      provider: {},
      presentation: {posterUrl: ''},
      artwork: {preferredUrl: ''}
    }
  };

  const unsettledBandHarness = createProductionHarness({
    genres: {
      genres: [{
        id: 'series',
        label: 'Serien',
        count: 2
      }]
    },
    seriesItems: [
      unsettledBandEpisode1,
      unsettledBandEpisode2
    ],
    metadataSequenceByNativeId: {
      [unsettledBandEpisode1.backendNativeId]: [
        {
          available: false,
          settled: false
        },
        {
          available: true,
          settled: true,
          provider: 'tvscraper',
          mediaType: 'series',
          providerId: -74205,
          title: 'Band of Brothers',
          episodeName: 'Currahee',
          seasonNumber: 1,
          episodeNumber: 1
        }
      ]
    },
    metadataByNativeId: {
      [unsettledBandEpisode2.backendNativeId]: {
        available: true,
        settled: true,
        provider: 'tvscraper',
        mediaType: 'series',
        providerId: -74205,
        title: 'Band of Brothers',
        episodeName: 'Der erste Tag',
        seasonNumber: 1,
        episodeNumber: 2
      }
    }
  });

  assert.strictEqual(
    await unsettledBandHarness.api.refresh(),
    true
  );

  await new Promise((resolve) => setImmediate(resolve));

  assert.strictEqual(
    unsettledBandHarness.calls.metadata.length,
    1,
    'Home must still request only one Band of Brothers representative'
  );

  const unsettledBandRail = findRail(
    unsettledBandHarness.host,
    'series'
  );
  const unsettledBandCards = findSeriesCards(unsettledBandRail);

  assert.strictEqual(unsettledBandCards.length, 1);

  unsettledBandCards[0].listeners.click[0]();

  const unsettledBandLoadingRail = findRail(
    unsettledBandHarness.host,
    'series'
  );

  assert.strictEqual(
    findSeasonButtons(unsettledBandLoadingRail).length,
    0,
    'provisional Series seasons must stay hidden while scoped Metadata loads'
  );

  const unsettledBandLoadingState = findElement(
    unsettledBandLoadingRail,
    function (element) {
      return element.textContent === 'Staffeln werden geladen …';
    }
  );

  assert(
    unsettledBandLoadingState,
    'Series detail must show loading instead of provisional season assignments'
  );

  await new Promise((resolve) => setImmediate(resolve));
  await new Promise((resolve) => setImmediate(resolve));

  const unsettledBandDetailRail = findRail(
    unsettledBandHarness.host,
    'series'
  );

  const unsettledBandSeasons = findSeasonButtons(
    unsettledBandDetailRail
  );

  assert.deepStrictEqual(
    unsettledBandSeasons.map(function (button) {
      return Number(button.dataset.seasonNumber);
    }),
    [1],
    'opening Band of Brothers must replace an earlier unsettled representative'
  );

  assert.strictEqual(
    unsettledBandHarness.calls.metadata.length,
    3,
    'opening one two-episode Series may add only its two scoped Metadata reads'
  );

  const unsettledNativeCalls =
    unsettledBandHarness.calls.metadata.map(function (call) {
      return call.request.query.backendNativeId;
    });

  assert.strictEqual(
    unsettledNativeCalls.filter(function (nativeId) {
      return nativeId === unsettledBandEpisode1.backendNativeId;
    }).length,
    2,
    'the earlier unsettled representative must be refreshed on Series open'
  );

  assert.strictEqual(
    unsettledNativeCalls.filter(function (nativeId) {
      return nativeId === unsettledBandEpisode2.backendNativeId;
    }).length,
    1,
    'the second episode must be loaded only on Series open'
  );

  unsettledBandSeasons[0].listeners.click[0]();

  const unsettledBandEpisodes = findEpisodeCards(
    findRail(unsettledBandHarness.host, 'series')
  );

  assert.deepStrictEqual(
    unsettledBandEpisodes.map(function (card) {
      return Number(card.dataset.episodeNumber);
    }),
    [1, 2]
  );

  // Permanent regression: a partially resolved Series hierarchy must never
  // expose provisional season 0 / "Staffel unbekannt" while unresolved
  // Recording Metadata is still explicitly unsettled.
  //
  // This mirrors the real Band of Brothers failure: seven episodes already
  // have canonical hierarchy, three are still being resolved.
  const partialBandItems = Array.from(
    {length: 10},
    function (_, index) {
      const episodeNumber = index + 1;
      const padded = String(episodeNumber).padStart(2, '0');
      return {
        recordingId: 'band-partial-' + padded,
        backendId: 'default',
        backendNativeId: 'native-band-partial-' + padded,
        path:
          'Serien/Band_Of_Brothers_-_Wir_waren_wie_Brüder/' +
          padded + '_Folge_' + padded +
          '/2016-04-' + padded + '.00.00.1-0.rec',
        title:
          'Band_Of_Brothers_-_Wir_waren_wie_Brüder/' +
          padded + '_Folge_' + padded,
        metadata: {
          provider: {},
          presentation: {posterUrl: ''},
          artwork: {preferredUrl: ''}
        }
      };
    }
  );

  const partialBandMetadata = {};

  partialBandItems.forEach(function (recording, index) {
    const episodeNumber = index + 1;

    partialBandMetadata[recording.backendNativeId] =
      episodeNumber <= 7
        ? {
            available: true,
            settled: true,
            provider: 'tvscraper',
            mediaType: 'series',
            providerId: -74205,
            title: 'Band of Brothers',
            episodeName: 'Folge ' + String(episodeNumber),
            seasonNumber: 1,
            episodeNumber: episodeNumber
          }
        : {
            available: false,
            settled: false
          };
  });

  const partialBandHarness = createProductionHarness({
    genres: {
      genres: [{
        id: 'series',
        label: 'Serien',
        count: partialBandItems.length
      }]
    },
    seriesItems: partialBandItems,
    metadataByNativeId: partialBandMetadata
  });

  assert.strictEqual(
    await partialBandHarness.api.refresh(),
    true
  );

  await new Promise((resolve) => setImmediate(resolve));

  const partialBandRail = findRail(
    partialBandHarness.host,
    'series'
  );

  const partialBandCards = findSeriesCards(
    partialBandRail
  );

  assert.strictEqual(
    partialBandCards.length,
    1,
    'partial Band of Brothers fixture must stay one Series'
  );

  partialBandCards[0].listeners.click[0]();

  for (let turn = 0; turn < 12; turn += 1) {
    await new Promise((resolve) => setImmediate(resolve));
  }

  assert.strictEqual(
    partialBandHarness.calls.metadata.length,
    partialBandItems.length,
    'opening the Series must resolve each member at most once in this pass'
  );

  const partialBandDetail = findRail(
    partialBandHarness.host,
    'series'
  );

  assert.strictEqual(
    findSeasonButtons(partialBandDetail).length,
    0,
    'partially resolved hierarchy must not publish provisional season buttons'
  );

  const partialBandLoadingState = findElement(
    partialBandDetail,
    function (element) {
      return element.textContent === 'Staffeln werden geladen …';
    }
  );

  assert(
    partialBandLoadingState,
    '7 resolved + 3 unsettled episodes must remain in the loading state'
  );

  assert.strictEqual(
    findElement(
      partialBandDetail,
      function (element) {
        return String(element.textContent || '').includes(
          'Staffel unbekannt'
        );
      }
    ),
    null,
    'Staffel unbekannt must never be exposed while hierarchy Metadata is unsettled'
  );

  // Permanent regression:
  // seven episodes are already canonical, three return settled=false once
  // and become canonical on the next request. The open Series must consume
  // committed completion hints instead of periodically retrying metadata.
  const retryBandSequences = {};
  const retryBandStable = {};

  partialBandItems.forEach(function (recording, index) {
    const episodeNumber = index + 1;
    const ready = {
      available: true,
      settled: true,
      provider: 'tvscraper',
      mediaType: 'series',
      providerId: -74205,
      title: 'Band of Brothers',
      episodeName: 'Folge ' + String(episodeNumber),
      seasonNumber: 1,
      episodeNumber: episodeNumber
    };

    if (episodeNumber <= 7) {
      retryBandStable[recording.backendNativeId] = ready;
      return;
    }

    retryBandSequences[recording.backendNativeId] = [
      {
        available: false,
        settled: false
      },
      ready
    ];
  });

  const retryBandHarness = createProductionHarness({
    genres: {
      genres: [{
        id: 'series',
        label: 'Serien',
        count: partialBandItems.length
      }]
    },
    seriesItems: partialBandItems,
    metadataByNativeId: retryBandStable,
    metadataSequenceByNativeId: retryBandSequences
  });

  assert.strictEqual(
    await retryBandHarness.api._test.refreshForHome(),
    true
  );

  await new Promise((resolve) => setImmediate(resolve));

  const retryBandCard = findSeriesCards(
    findRail(retryBandHarness.host, 'series')
  )[0];

  assert(retryBandCard);

  retryBandCard.listeners.click[0]();

  for (let turn = 0; turn < 24; turn += 1) {
    await new Promise((resolve) => setImmediate(resolve));
  }

  assert.strictEqual(
    retryBandHarness.calls.metadata.length,
    10,
    'first Series open pass must still resolve each member at most once'
  );

  assert(!retryBandHarness.timerDelays().includes(2000),
    'opened Series detail must not schedule the old polling timer');
  assert(!retryBandHarness.timerDelays().includes(60000),
    'unsettled Series detail must not schedule periodic metadata retries');
  const unsettledNativeIds = partialBandItems.slice(7).map(recording => recording.backendNativeId);
  retryBandHarness.emitRecordingUpdate(1, 'other-backend', unsettledNativeIds);
  for (let turn = 0; turn < 4; turn += 1) {
    await new Promise((resolve) => setImmediate(resolve));
  }
  assert.strictEqual(retryBandHarness.calls.metadata.length, 10,
    'unrelated backend completion must not trigger metadata reads');
  retryBandHarness.emitRecordingUpdate(2, 'default', unsettledNativeIds);

  for (let turn = 0; turn < 24; turn += 1) {
    await new Promise((resolve) => setImmediate(resolve));
  }

  assert.strictEqual(
    retryBandHarness.calls.metadata.length,
    13,
    'committed completion must re-read only the three affected members'
  );

  const retryBandDetail = findRail(
    retryBandHarness.host,
    'series'
  );

  assert.deepStrictEqual(
    findSeasonButtons(retryBandDetail).map(function (button) {
      return Number(button.dataset.seasonNumber);
    }),
    [1],
    'Series detail completion must replace loading with the canonical Staffel'
  );

  assert.strictEqual(
    findElement(
      retryBandDetail,
      function (element) {
        return element.textContent === 'Staffeln werden geladen …';
      }
    ),
    null,
    'Series detail must leave the loading state after completion'
  );

  assert.strictEqual(
    findElement(
      retryBandDetail,
      function (element) {
        return String(element.textContent || '').includes(
          'Staffel unbekannt'
        );
      }
    ),
    null,
    'successful Series completion must never expose Staffel unbekannt'
  );

  const incompleteBandEpisode1 = {
    recordingId: 'band-incomplete-1',
    backendId: 'default',
    backendNativeId: 'native-band-incomplete-1',
    path: 'Serien/Band_Of_Brothers_-_Wir_waren_wie_Brüder/01_Currahee/2016-03-29.00.56.1-0.rec',
    title: 'Band_Of_Brothers_-_Wir_waren_wie_Brüder/01_Currahee',
    metadata: {
      provider: {},
      presentation: {posterUrl: ''},
      artwork: {preferredUrl: ''}
    }
  };

  const incompleteBandEpisode2 = {
    recordingId: 'band-incomplete-2',
    backendId: 'default',
    backendNativeId: 'native-band-incomplete-2',
    path: 'Serien/Band_Of_Brothers_-_Wir_waren_wie_Brüder/02_Der_Erste_Tag/2016-03-30.01.01.1-0.rec',
    title: 'Band_Of_Brothers_-_Wir_waren_wie_Brüder/02_Der_Erste_Tag',
    metadata: {
      provider: {},
      presentation: {posterUrl: ''},
      artwork: {preferredUrl: ''}
    }
  };

  const incompleteBandHarness = createProductionHarness({
    genres: {
      genres: [{
        id: 'series',
        label: 'Serien',
        count: 2
      }]
    },
    seriesItems: [
      incompleteBandEpisode1,
      incompleteBandEpisode2
    ],
    metadataSequenceByNativeId: {
      [incompleteBandEpisode1.backendNativeId]: [
        {
          available: true,
          settled: true,
          provider: 'tvscraper',
          mediaType: 'series',
          providerId: -74205,
          title: 'Band of Brothers',
          episodeName: 'Currahee',
          seasonNumber: 0,
          episodeNumber: 0
        },
        {
          available: true,
          settled: true,
          provider: 'tvscraper',
          mediaType: 'series',
          providerId: -74205,
          title: 'Band of Brothers',
          episodeName: 'Currahee',
          seasonNumber: 1,
          episodeNumber: 1
        }
      ]
    },
    metadataByNativeId: {
      [incompleteBandEpisode2.backendNativeId]: {
        available: true,
        settled: true,
        provider: 'tvscraper',
        mediaType: 'series',
        providerId: -74205,
        title: 'Band of Brothers',
        episodeName: 'Der erste Tag',
        seasonNumber: 1,
        episodeNumber: 2
      }
    }
  });

  assert.strictEqual(
    await incompleteBandHarness.api.refresh(),
    true
  );

  await new Promise((resolve) => setImmediate(resolve));

  assert.strictEqual(
    incompleteBandHarness.calls.metadata.length,
    1,
    'initial Home must still issue only one Series representative Metadata read'
  );

  const incompleteBandRail = findRail(
    incompleteBandHarness.host,
    'series'
  );
  const incompleteBandCards = findSeriesCards(incompleteBandRail);

  assert.strictEqual(incompleteBandCards.length, 1);

  incompleteBandCards[0].listeners.click[0]();

  await new Promise((resolve) => setImmediate(resolve));
  await new Promise((resolve) => setImmediate(resolve));

  assert.strictEqual(
    incompleteBandHarness.calls.metadata.length,
    3,
    'opening an incomplete two-episode Series must refresh only the incomplete representative and load the missing member'
  );

  const incompleteBandNativeCalls =
    incompleteBandHarness.calls.metadata.map(function (call) {
      return call.request.query.backendNativeId;
    });

  assert.strictEqual(
    incompleteBandNativeCalls.filter(function (nativeId) {
      return nativeId === incompleteBandEpisode1.backendNativeId;
    }).length,
    2,
    'available but hierarchy-incomplete cached Metadata must be refreshed on Series open'
  );

  assert.strictEqual(
    incompleteBandNativeCalls.filter(function (nativeId) {
      return nativeId === incompleteBandEpisode2.backendNativeId;
    }).length,
    1,
    'the second member must be resolved exactly once on Series open'
  );

  const incompleteBandDetail = findRail(
    incompleteBandHarness.host,
    'series'
  );

  const incompleteBandSeasons = findSeasonButtons(
    incompleteBandDetail
  );

  assert.deepStrictEqual(
    incompleteBandSeasons.map(function (button) {
      return Number(button.dataset.seasonNumber);
    }),
    [1],
    'fresh Series Metadata must replace cached Staffel unbekannt with Staffel 1'
  );

  incompleteBandSeasons[0].listeners.click[0]();

  const incompleteBandEpisodes = findEpisodeCards(
    findRail(incompleteBandHarness.host, 'series')
  );

  assert.deepStrictEqual(
    incompleteBandEpisodes.map(function (card) {
      return Number(card.dataset.episodeNumber);
    }),
    [1, 2]
  );

  const progressiveItems = [1, 2, 3, 4].map(function (episodeNumber) {
    const day = String(episodeNumber).padStart(2, '0');
    return {
      recordingId: 'stargate-progressive-' + String(episodeNumber),
      backendId: 'default',
      backendNativeId:
        '/srv/vdr/video/Serien/Stargate_Universe/2016-01-' +
        day + '.10.52.3-0.rec',
      path:
        'Serien/Stargate Universe/2016-01-' +
        day + '.10.52.3-0.rec',
      title: 'Stargate Universe',
      metadata: {
        provider: {},
        presentation: {posterUrl: ''},
        artwork: {preferredUrl: ''}
      }
    };
  });

  const progressive = createProductionHarness({
    genres: {
      genres: [{
        id: 'series',
        label: 'Serien',
        count: progressiveItems.length
      }]
    },
    seriesItems: progressiveItems,
    metadataPending: [progressiveItems[0].backendNativeId]
  });

  assert.strictEqual(
    await progressive.api.refresh(),
    true,
    'initial Home must settle without waiting for Metadata representatives'
  );
  assert.strictEqual(
    progressive.calls.metadata.length,
    1,
    'initial Home may start one representative Metadata read without waiting for it'
  );
  assert.strictEqual(
    progressive.metadataMaxInFlight(),
    1,
    'a stalled representative must stay bounded to one in-flight request for this Series'
  );

  const progressiveRail = findRail(progressive.host, 'series');
  const progressiveCard = findSeriesCard(
    progressiveRail,
    'folder:serien/stargate universe'
  );
  assert(progressiveCard);

  const metadataDrivenItems = [1, 2, 3, 4].map(function (index) {
    const day = String(index).padStart(2, '0');
    return {
      recordingId: 'metadata-season-' + String(index),
      backendId: 'default',
      backendNativeId: 'native-metadata-season-' + String(index),
      path: 'Serien/Metadata Staffeltest/2026-01-' + day + '.rec',
      title: 'Metadata Staffeltest',
      metadata: {
        provider: {},
        presentation: {posterUrl: ''},
        artwork: {preferredUrl: ''}
      }
    };
  });

  const metadataDrivenByNativeId = {};
  metadataDrivenItems.forEach(function (recording, index) {
    const seasonNumber = index < 2 ? 1 : 2;
    const episodeNumber = (index % 2) + 1;
    metadataDrivenByNativeId[recording.backendNativeId] = {
      available: true,
      provider: 'tvscraper',
      mediaType: 'episode',
      providerId: 424242,
      title: 'Metadata Staffeltest',
      episodeName: 'Episode ' + String(index + 1),
      seasonNumber: seasonNumber,
      episodeNumber: episodeNumber,
      preferredArtwork: {available: false}
    };
  });

  const metadataDriven = createProductionHarness({
    genres: {
      genres: [{
        id: 'series',
        label: 'Serien',
        count: metadataDrivenItems.length
      }]
    },
    seriesItems: metadataDrivenItems,
    metadataByNativeId: metadataDrivenByNativeId
  });

  assert.strictEqual(await metadataDriven.api.refresh(), true);
  assert.strictEqual(
    metadataDriven.calls.metadata.length,
    1,
    'initial Home must still request only one representative for a Series'
  );

  const metadataDrivenRail = findRail(metadataDriven.host, 'series');
  const metadataDrivenCard = findSeriesCard(
    metadataDrivenRail,
    'folder:serien/metadata staffeltest'
  );
  assert(metadataDrivenCard);

  metadataDrivenCard.listeners.click[0]();

  for (let turn = 0; turn < 12; turn += 1) {
    await new Promise((resolve) => setImmediate(resolve));
  }

  assert.strictEqual(
    metadataDriven.calls.metadata.length,
    metadataDrivenItems.length,
    'opening one Series must resolve Metadata only for that Series members'
  );

  const metadataDrivenDetail = findRail(metadataDriven.host, 'series');
  const metadataSeasonButtons = findSeasonButtons(metadataDrivenDetail);

  assert.deepStrictEqual(
    metadataSeasonButtons.map((button) => Number(button.dataset.seasonNumber)),
    [1, 2],
    'Metadata-driven Series must recover the canonical season hierarchy on open'
  );

  const metadataSeason2 = findSeasonButton(metadataDrivenDetail, 2);
  assert(metadataSeason2);
  metadataSeason2.listeners.click[0]();

  const metadataSeason2Episodes = findEpisodeCards(
    findRail(metadataDriven.host, 'series')
  );

  assert.deepStrictEqual(
    metadataSeason2Episodes.map((card) => Number(card.dataset.episodeNumber)),
    [1, 2],
    'Metadata-driven Series must recover canonical episode numbers'
  );

  const failingSeries = createProductionHarness({
    newly: {recordings: [sameBackend]},
    genres: {genres: [{id: 'series', label: 'Serien', count: 1}]},
    seriesItems: [scopedEpisode],
    seriesError: true,
    folders: {folders: [{name: 'Filme', path: 'Filme', count: 1}]}
  });
  assert.strictEqual(await failingSeries.api.refresh(), true);
  assert(findRail(failingSeries.host, 'newly-recorded'));
  assert(findRail(failingSeries.host, 'genres'));
  assert(findRail(failingSeries.host, 'folders'));
  assert(findElement(findRail(failingSeries.host, 'series'), (element) =>
    String(element.className).includes('error')));

  const noCanonicalSeries = createProductionHarness({
    newly: {recordings: [heuristicOnly]},
    genres: {genres: [{id: 'movie', label: 'Film', count: 1}]},
    seriesItems: [],
    folders: {folders: [{name: 'Filme', path: 'Filme', count: 1}]}
  });
  assert.strictEqual(await noCanonicalSeries.api.refresh(), true);
  assert.strictEqual(
    noCanonicalSeries.calls.genreRecordings.length,
    1,
    'Series must query its canonical membership endpoint independently of the Genres rail'
  );
  assert.strictEqual(noCanonicalSeries.calls.metadata.length, 0);
  assert.strictEqual(findRail(noCanonicalSeries.host, 'series'), null);

  const emptyCanonicalSeries = createProductionHarness({
    genres: {genres: [{id: 'series', label: 'Serien', count: 1}]},
    seriesItems: []
  });
  assert.strictEqual(await emptyCanonicalSeries.api.refresh(), true);
  assert.strictEqual(emptyCanonicalSeries.calls.genreRecordings.length, 1);
  assert.strictEqual(emptyCanonicalSeries.calls.metadata.length, 0);
  assert.strictEqual(findRail(emptyCanonicalSeries.host, 'series'), null);
}

(async function () {
  assert.strictEqual(await api._test.openRecording(seriesRecording, 'default'), true);
  assert.strictEqual(openedRecordings.length, 1);
  assert.strictEqual(openedRecordings[0].recording, seriesRecording);
  assert.strictEqual(openedRecordings[0].options.backendId, 'default');
  assert.strictEqual(openedRecordings[0].options.backLabel, '← Zurück zu Home');
  assert.strictEqual(typeof openedRecordings[0].options.onClose, 'function');
  assert.strictEqual(transitions[0], 'recordings2');

  assert.strictEqual(await api._test.openFolder({name: 'Filme', path: 'Filme'}, 'default'), true);
  assert.strictEqual(openedFolders.length, 1);
  assert.strictEqual(openedFolders[0], 'Filme');
  assert.strictEqual(transitions[1], 'recordings2');

  const genre = {id: 'movie', label: 'Film', count: 3};
  assert.strictEqual(await api._test.openGenre(genre, 'default'), true);
  assert.strictEqual(openedGenres.length, 1);
  assert.strictEqual(openedGenres[0].entry, genre);
  assert.strictEqual(openedGenres[0].options.backendId, 'default');
  assert.strictEqual(transitions[2], 'genres');

  assert.strictEqual(previewReasons.length, 3);

  openedRecordings[0].options.onClose();
  assert.strictEqual(transitions[3], 'overview');
  assert.strictEqual(scheduled.length, 1);

  await proveCanonicalSeriesHierarchyProductionPath();

  console.log('phase66 recording discovery canonical series metadata enrichment coverage ok');
}()).catch(function (error) {
  console.error(error);
  process.exitCode = 1;
});
