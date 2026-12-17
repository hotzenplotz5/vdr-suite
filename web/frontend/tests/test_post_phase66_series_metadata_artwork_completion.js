'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const source = fs.readFileSync(
  path.join(__dirname, '..', 'home-recording-discovery.js'),
  'utf8'
);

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
    this.type = '';
    this.src = '';
    this.alt = '';
    this.loading = '';
  }

  setAttribute(name, value) {
    this.attributes[name] = String(value);
  }

  appendChild(child) {
    if (!child) return child;
    if (child.parentNode && typeof child.remove === 'function') child.remove();
    child.parentNode = this;
    this.children.push(child);
    return child;
  }

  append() {
    Array.from(arguments).forEach((child) => this.appendChild(child));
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

  insertBefore(child, reference) {
    if (!child) return child;
    if (child.parentNode && typeof child.remove === 'function') child.remove();
    child.parentNode = this;
    if (!reference) {
      this.children.push(child);
      return child;
    }
    const index = this.children.indexOf(reference);
    if (index < 0) this.children.push(child);
    else this.children.splice(index, 0, child);
    return child;
  }

  get nextElementSibling() {
    if (!this.parentNode) return null;
    const index = this.parentNode.children.indexOf(this);
    return index >= 0 ? this.parentNode.children[index + 1] || null : null;
  }

  querySelector(selector) {
    const rail = String(selector || '').match(/^\[data-home-discovery-rail="([^"]+)"\]$/);
    if (rail) {
      return findElement(this, (element) =>
        element.attributes['data-home-discovery-rail'] === rail[1]);
    }
    if (selector === 'img') {
      return findElement(this, (element) => element.tagName === 'IMG');
    }
    return null;
  }

  querySelectorAll() {
    return [];
  }

  closest() {
    return null;
  }
}

function findElement(root, predicate) {
  if (!root) return null;
  for (const child of root.children || []) {
    if (predicate(child)) return child;
    const nested = findElement(child, predicate);
    if (nested) return nested;
  }
  return null;
}

function seriesRecording(backendId) {
  return {
    recordingId: backendId + '-series-1',
    backendId,
    backendNativeId: backendId + '-native-series-1',
    path: 'Serien/Testserie/S01E01 Pilot',
    title: 'Serien/Testserie/S01E01 Pilot',
    metadata: {
      provider: {},
      presentation: {posterUrl: ''},
      artwork: {preferredUrl: ''}
    }
  };
}

function createHarness(firstMetadata, embeddedRecordings, expectedPublicId) {
  const host = new FakeElement('div');
  const timers = [];
  let timerId = 0;
  let selectedModule = 'overview';
  let backendId = 'default';
  let metadataResponse = firstMetadata;
  let metadataCalls = 0;
  let seriesArtworkSettingsCalls = 0;
  let recordingCalls = 0;
  let genreListCalls = 0;
  let seriesCalls = 0;
  let folderCalls = 0;
  let feed = null;
  let delayMetadata = false;
  const pendingMetadata = [];

  const client = {
    createClientLiveUpdateSource() {
      const listeners = {};
      feed = {addEventListener(name, callback) {listeners[name] = callback;},
        emit(name, payload) {if (listeners[name]) listeners[name]({data: JSON.stringify(payload)});},
        close() {}};
      return feed;
    },
    fetchClientRecordings() {
      recordingCalls += 1;
      return Promise.resolve({recordings: []});
    },
    fetchClientGenres() {
      genreListCalls += 1;
      return Promise.resolve({
        genres: [
          {id: 'other', label: 'Andere', count: 1},
          {id: 'series', label: 'Serien', count: 1}
        ]
      });
    },
    fetchClientGenreRecordings(request) {
      if (request.genreId !== 'series') {
        return Promise.resolve({recordings: [], total: 0, hasMore: false});
      }
      seriesCalls += 1;
      return Promise.resolve({
        recordings: embeddedRecordings || [seriesRecording(request.backendId)],
        total: 1,
        hasMore: false
      });
    },
    fetchClientRecordingFolder() {
      folderCalls += 1;
      return Promise.resolve({folders: [], recordings: [], recordingCount: 0});
    },
    requestJson(route, request) {
      if (String(route || '').includes('/settings/series-artwork')) {
        assert.strictEqual(
          route,
          '/api/backends/' + encodeURIComponent(backendId) +
            '/settings/series-artwork'
        );
        seriesArtworkSettingsCalls += 1;
        return Promise.resolve({
          backendId: backendId,
          provider: 'none',
          configurationSource: 'environment',
          tmdbTokenConfigured: false,
          tmdbTokenSource: 'none',
          restartRequired: false,
          availableProviders: ['none', 'tvmaze', 'tmdb'],
          coverOverrides: []
        });
      }

      metadataCalls += 1;
      if (expectedPublicId) {
        assert.strictEqual(route, '/api/v1/recordings/' + expectedPublicId);
        assert.strictEqual(request.query.backendId, backendId);
        assert.strictEqual(request.query.backendNativeId, undefined);
      } else {
        assert.strictEqual(route, '/api/vdr/recordings/metadata');
        assert.strictEqual(request.query.backend, backendId);
      }
      if (delayMetadata) return new Promise(resolve => pendingMetadata.push(resolve));
      return metadataResponse instanceof Error
        ? Promise.reject(metadataResponse) : Promise.resolve(metadataResponse);
    }
  };

  class FakeIntersectionObserver {
    observe() {}
    disconnect() {}
  }

  const document = {
    readyState: 'complete',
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

  const context = {window: {}, console};
  context.Math = Object.create(Math);
  context.Math.random = function () { return 0; };
  context.window.window = context.window;
  context.window.document = document;
  context.window.IntersectionObserver = FakeIntersectionObserver;
  context.window.setTimeout = function (callback, delay) {
    const entry = {id: ++timerId, callback, delay: Number(delay || 0), cancelled: false};
    timers.push(entry);
    return entry.id;
  };
  context.window.clearTimeout = function (id) {
    const entry = timers.find((candidate) => candidate.id === id);
    if (entry) entry.cancelled = true;
  };
  context.window.selectModule = function (moduleName) {
    selectedModule = moduleName;
    return true;
  };
  context.window.VdrSuiteFrontendHelpers = {
    recordingMetadataPosterUrl(value) {
      return value && value.preferredArtwork && value.preferredArtwork.available === true
        ? String(value.preferredArtwork.url || '')
        : '';
    }
  };
  context.window.VdrSuiteHomeLivePreview = {cancel() {}};
  context.window.VdrSuiteHomeRecordingDiscoveryBootstrap = {
    installMouseDrag() { return true; }
  };
  context.window.VdrSuiteRecordings2 = {
    openRecording() {},
    openFolder() {}
  };
  context.window.VdrSuitePlatform = {
    getSelectedBackendId() { return backendId; },
    getSelectedModule() { return selectedModule; },
    getClientApi() { return client; }
  };

  vm.createContext(context);
  if (expectedPublicId) vm.runInContext(fs.readFileSync(
    path.join(__dirname, '..', 'platform', 'helpers.js'), 'utf8'), context);
  vm.runInContext(source, context, {
    filename: 'post-phase66-series-metadata-artwork-completion.js'
  });

  const publicApi = context.window.VdrSuiteHomeRecordingDiscovery;
  assert(publicApi && publicApi._test);

  return {
    api: publicApi._test,
    host,
    setMetadata(value) { metadataResponse = value; },
    setModule(value) { selectedModule = value; },
    setBackend(value) { backendId = value; },
    metadataCalls() { return metadataCalls; },
    seriesArtworkSettingsCalls() {
      return seriesArtworkSettingsCalls;
    },
    recordingCalls() { return recordingCalls; },
    genreListCalls() { return genreListCalls; },
    seriesCalls() { return seriesCalls; },
    folderCalls() { return folderCalls; },
    pendingRetryTimers() {
      return timers.filter((entry) => !entry.cancelled && entry.delay >= 2000);
    },
    emit(name, payload) {feed.emit(name, payload);},
    reconnect() {feed.onerror(); feed.onopen();},
    delayMetadata(value) {delayMetadata = value;},
    resolveMetadata(value) {
      assert(pendingMetadata.length, 'expected a delayed metadata request');
      pendingMetadata.shift()(value);
    }
  };
}

async function flush(turns) {
  for (let index = 0; index < (turns || 6); index += 1) {
    await Promise.resolve();
  }
  await new Promise((resolve) => setImmediate(resolve));
}

function seriesImage(harness) {
  const section = harness.host.querySelector('[data-home-discovery-rail="series"]');
  assert(section, 'Series rail must remain visible');
  return section.querySelector('img');
}

async function proveInitialHomeDefersNativeMetadata() {
  const harness = createHarness({
    available: false,
    status: 'not-found',
    settled: false
  });

  assert.strictEqual(await harness.api.refreshForHome(), true);
  await flush();

  assert.strictEqual(
    harness.seriesArtworkSettingsCalls(),
    1,
    'initial Home must read Series artwork settings exactly once'
  );

  assert.strictEqual(
    harness.metadataCalls(),
    1,
    'initial Home may issue one representative Metadata read for Series artwork enrichment'
  );

  assert.strictEqual(
    harness.seriesCalls(),
    1,
    'canonical Series discovery still runs exactly once'
  );

  assert.strictEqual(
    harness.pendingRetryTimers().length,
    0,
    'initial Home must not arm Native Recording Metadata retry polling'
  );

  assert.strictEqual(
    harness.api.seriesWarm('default'),
    true,
    'Recording-only Series projection is complete enough for warm Home reuse'
  );

  const section = harness.host.querySelector(
    '[data-home-discovery-rail="series"]'
  );
  assert(section, 'Series rail must render without Rich Metadata');

  const rail = findElement(
    section,
    element => element.className === 'media-home-discovery-rail series'
  );

  assert(rail, 'Series cards must render from canonical Recording data');
  assert(
    rail.children.length > 0,
    'Series rail must contain at least one card'
  );

  assert.strictEqual(
    seriesImage(harness),
    null,
    'missing Rich Metadata artwork must not block the Recording-only Series rail'
  );

  const before = harness.metadataCalls();
  const nativeId = 'default-native-series-1';
  const update = (sequenceNumber, backendId, changedDomains) => ({
    sequenceNumber, backendId, changedDomains, recordingNativeIds: [nativeId]
  });
  harness.emit('update', update(1, 'other', ['recordings']));
  harness.emit('update', update(2, 'default', ['timers']));
  await flush();
  assert.strictEqual(harness.metadataCalls(), before);
  harness.setMetadata({available: false, status: 'not-found', settled: true});
  harness.emit('update', update(3, 'default', ['recordings']));
  await flush(16);
  assert.strictEqual(harness.metadataCalls(), before + 1,
    'authoritative negative completion uses the existing targeted readback');
  harness.reconnect();
  await flush(16);
  assert.strictEqual(harness.metadataCalls(), before + 1,
    'terminal negative result must not be rechecked on ordinary reconnect');

  const pending = createHarness({available: false, settled: false});
  await pending.api.refreshForHome();
  await flush();
  pending.setMetadata({available: true, mediaType: 'series', title: 'Testserie',
    preferredArtwork: {available: true, url: '/ready-poster.jpg'}});
  pending.reconnect();
  await flush(16);
  assert.strictEqual(pending.metadataCalls(), 2,
    'reconnect once rechecks only unresolved metadata');
  assert.strictEqual(seriesImage(pending).src, '/ready-poster.jpg');
  pending.reconnect();
  await flush(16);
  assert.strictEqual(pending.metadataCalls(), 2,
    'settled metadata requires no reconnect read');
  assert.strictEqual(pending.pendingRetryTimers().length, 0);

  const racing = createHarness({available: false, settled: false});
  await racing.api.refreshForHome(); await flush();
  racing.delayMetadata(true);
  racing.emit('update', update(1, 'default', ['recordings']));
  await flush(16);
  assert.strictEqual(racing.metadataCalls(), 2);
  racing.delayMetadata(false);
  racing.setMetadata({available: true, mediaType: 'series', title: 'Testserie',
    preferredArtwork: {available: true, url: '/newer-poster.jpg'}});
  // A second event invalidates the first in-flight batch. The previous ID
  // must still be carried by the new revision even when its own hint omits it.
  racing.emit('update', {sequenceNumber: 2, backendId: 'default',
    changedDomains: ['recordings'], recordingNativeIds: ['different-native-id']});
  await flush(16);
  racing.resolveMetadata({available: true, mediaType: 'series', title: 'Testserie',
    preferredArtwork: {available: true, url: '/stale-poster.jpg'}});
  await flush(16);
  assert.strictEqual(seriesImage(racing).src, '/newer-poster.jpg');
  assert.strictEqual(racing.metadataCalls(), 3);
  return harness;
}

(async function () {
  const baseline = await proveInitialHomeDefersNativeMetadata();
  const publicId = 'rec_' + 'a'.repeat(32);
  const publicArtwork = '/api/v1/recordings/' + publicId + '/artwork/' +
    'b'.repeat(32) + '?backendId=default';
  const legacyCard = Object.assign(seriesRecording('default'), {publicRecordingId: publicId});
  const publicDetail = {
    recordingId: publicId, backendId: 'default', title: 'Pilot',
    metadata: {
      state: 'available', settled: true, source: 'restfulapi-scraper-bridge',
      contentKind: 'series-episode', seriesTitle: 'Testserie',
      episodeTitle: 'Kanonischer Pilot', seasonNumber: 1, episodeNumber: 1,
      preferredArtwork: {available: true, url: publicArtwork}
    }
  };
  const canonical = createHarness(publicDetail, [legacyCard], publicId);
  assert.strictEqual(await canonical.api.refreshForHome(), true);
  await flush();
  assert.strictEqual(canonical.metadataCalls(), 1);
  assert.strictEqual(canonical.recordingCalls(), baseline.recordingCalls(), 'no identity inventory lookup');
  const canonicalCard = findElement(canonical.host, element => Boolean(element.__vdrSuiteSeries));
  assert(canonicalCard);
  assert.strictEqual(canonicalCard.__vdrSuiteSeries.episodes[0].episodeTitle, 'Kanonischer Pilot');
  assert.strictEqual(canonicalCard.__vdrSuiteSeries.nativeMetadataAvailable, true);
  assert.strictEqual(seriesImage(canonical).src, publicArtwork + '&variant=home');
  // The actual Public-v1 DTO has no native identity or path. Opening the
  // Series must use its rec_ identity and hydrate missing poster/hierarchy
  // without requesting any native metadata or catalog inventory.
  const opaqueCard = {
    recordingId: publicId, backendId: 'default', recordedAt: '2026-10-20T20:15:00Z',
    title: 'Pilot', cardMetadata: {title: 'Testserie', mediaType: 'series'},
    seriesGrouping: {groupKey: 'sg1_' + 'c'.repeat(32), folderTitle: 'Testserie'}
  };
  const opaque = createHarness(publicDetail, [opaqueCard], publicId);
  assert.strictEqual(await opaque.api.refreshForHome(), true);
  await flush();
  assert.strictEqual(opaque.metadataCalls(), 1, 'incomplete Series gets one representative detail, not episode fan-out');
  const opaqueSeries = findElement(opaque.host, element => Boolean(element.__vdrSuiteSeries));
  assert(opaqueSeries, 'opaque Series card must render');
  assert.strictEqual(seriesImage(opaque).src, publicArtwork + '&variant=home');
  opaqueSeries.listeners.click[0]();
  await flush(16);
  assert.strictEqual(opaque.metadataCalls(), 1, 'open Series reuses resolved representative detail');
  const enrichedMember = opaque.api.seriesMemberProjection(opaqueCard,
    {available:true, mediaType:'episode', episodeName:'Kanonischer Pilot',
      seasonNumber:1, episodeNumber:1, preferredArtwork:{available:true,url:publicArtwork}}, 'default');
  assert.strictEqual(enrichedMember.seriesKey, opaqueCard.seriesGrouping.groupKey);
  assert.strictEqual(enrichedMember.posterUrl, publicArtwork);
  assert.strictEqual(enrichedMember.episodeTitle, 'Kanonischer Pilot');
  assert.strictEqual(enrichedMember.seasonNumber, 1);
  assert.strictEqual(enrichedMember.episodeNumber, 1);
  // Public groups may be incomplete while Core restores metadata. A later
  // confirmed member must supply the representative, not the unresolved first.
  const unresolvedCard = Object.assign({}, opaqueCard, {
    recordingId: 'rec_' + 'd'.repeat(32), title: 'Unresolved episode',
    recordedAt: '2026-10-21T20:15:00Z'
  });
  const confirmedCard = Object.assign({}, opaqueCard, {
    seriesGrouping: Object.assign({}, opaqueCard.seriesGrouping, {
      nativeMetadataAvailable: true
    })
  });
  const partialPublic = createHarness(publicDetail,
    [unresolvedCard, confirmedCard], publicId);
  assert.strictEqual(await partialPublic.api.refreshForHome(), true);
  await flush();
  assert.strictEqual(partialPublic.metadataCalls(), 1);
  assert.strictEqual(seriesImage(partialPublic).src, publicArtwork + '&variant=home');

  const cachedPublicCard = Object.assign({}, confirmedCard, {
    preferredArtworkId: 'b'.repeat(32)
  });
  const cachedPublic = createHarness(null, [unresolvedCard, cachedPublicCard], publicId);
  assert.strictEqual(await cachedPublic.api.refreshForHome(), true);
  await flush();
  assert.strictEqual(cachedPublic.metadataCalls(), 0,
    'an existing compact poster on any member must satisfy the entire group');
  assert.strictEqual(seriesImage(cachedPublic).src, publicArtwork + '&variant=home');

  const denied = createHarness(Object.assign(new Error('forbidden'), {status: 403}), [legacyCard], publicId);
  assert.strictEqual(await denied.api.refreshForHome(), true);
  await flush();
  assert.strictEqual(denied.metadataCalls(), 1, 'no native retry after Public-v1 rejection');
  assert.strictEqual(denied.pendingRetryTimers().length, 0);
  const embedded = [1, 2, 2].map((season, index) => Object.assign(seriesRecording('default'), {
    recordingId: 'episode-' + index,
    backendNativeId: 'native-' + index,
    path: 'Serien/Testserie/Unnummerierte Folge ' + index,
    title: 'Unnummerierte Folge ' + index,
    seriesMetadata: {
      available: true, mediaType: 'series', provider: 'tvscraper', providerId: 42,
      title: 'Testserie', seasonNumber: season, episodeNumber: index + 1,
      episodeName: 'Richtiger Folgentitel ' + index,
      preferredArtwork: {available: true, url: '/api/vdr/recordings/metadata/image?kind=gallery&index=3'}
    }
  }));
  const cached = createHarness(null, embedded);
  const pathFallback = cached.api.seriesMemberProjection({
    recordingId: 'path-fallback', backendId: 'default',
    title: 'Serien/Testserie/S03E07 Sieben',
    path: '/Serien/Testserie/S03E07_Sieben/2026-09-12.20.15.1-0.rec'
  }, null, 'default');
  assert.strictEqual(pathFallback.seasonNumber, 3);
  assert.strictEqual(pathFallback.episodeNumber, 7);
  assert.strictEqual(await cached.api.refreshForHome(), true);
  await flush();
  assert.strictEqual(
    cached.seriesArtworkSettingsCalls(),
    1,
    'cached Series projection still loads its backend-scoped cover settings once'
  );
  assert.strictEqual(cached.metadataCalls(), 0, 'cached series must not fan out metadata reads');
  const card = findElement(cached.host, element => Boolean(element.__vdrSuiteSeries));
  assert(card, 'production refresh must render the cached series card');
  assert.deepStrictEqual(Array.from(card.__vdrSuiteSeries.seasons, season => season.number), [1, 2]);
  assert.strictEqual(card.__vdrSuiteSeries.episodes[2].episodeTitle, 'Richtiger Folgentitel 2');
  assert.strictEqual(seriesImage(cached).src, embedded[0].seriesMetadata.preferredArtwork.url,
    'first rendered card must use the cached portrait without a representative round trip');
  const mixed = embedded.map((recording, index) => index === 0
    ? Object.assign({}, recording, {seriesMetadata: undefined})
    : recording);
  const mixedHarness = createHarness(null, mixed);
  assert.strictEqual(await mixedHarness.api.refreshForHome(), true);
  await flush();
  assert.strictEqual(mixedHarness.metadataCalls(), 0,
    'a later canonical member with a cached poster must satisfy Home Series artwork');
  assert.strictEqual(seriesImage(mixedHarness).src, embedded[1].seriesMetadata.preferredArtwork.url);

  console.log('post-Phase-66 initial Home metadata deferral contract passed');
}()).catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
