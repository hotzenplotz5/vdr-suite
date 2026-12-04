'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const frontendRoot = path.join(__dirname, '..');
const repositoryRoot = path.join(frontendRoot, '..', '..');
const source = fs.readFileSync(path.join(frontendRoot, 'home-continue-watching.js'), 'utf8');
const apiSource = fs.readFileSync(path.join(repositoryRoot, 'api', 'rest', 'src', 'ContinueWatchingApiRuntime.cpp'), 'utf8');
const identitySource = fs.readFileSync(path.join(repositoryRoot, 'core', 'vdr', 'src', 'VdrRecordingArtworkIdentity.cpp'), 'utf8');
const metadataSerializerSource = fs.readFileSync(path.join(repositoryRoot, 'core', 'vdr', 'include', 'VdrRecordingMetadataJsonSerializer.inl'), 'utf8');

assert(apiSource.includes('#include "VdrRecordingArtworkIdentity.h"'));
assert(apiSource.includes('#include "VdrRecordingMetadataJsonSerializer.h"'));
assert(apiSource.includes('VdrRecordingMetadataJsonSerializer::preferredArtworkUrl('));
assert(apiSource.includes('VdrRecordingMetadataJsonSerializer::presentationTitle('));
assert(metadataSerializerSource.includes('VdrRecordingArtworkIdentity::publicUrl('),
  'canonical metadata serializer must remain the artwork URL owner');
assert(apiSource.includes('VdrRecordingMetadataJsonSerializer::serialize(recording)'));
assert(apiSource.includes('\\",\\\"recording\\\":" << serializeRecording(*currentRecording, publicRecordingIdLookup)'));
assert(apiSource.includes('jsonEscape(item.recording.backendNativeId)'));
assert(apiSource.includes('truth.backendNativeId = recording.backendNativeId;'));
assert(apiSource.includes('publicRecordingIdLookup(recording.backendId, recording.backendNativeId)'));
assert(apiSource.includes('jsonEscape(publicId)'), 'public identity must be serialized from the scoped lookup');
assert(identitySource.includes('"/recording-artwork/"'));

function element(tagName) {
  const listeners = {};
  const node = {
    tagName: String(tagName).toUpperCase(),
    className: '',
    textContent: '',
    children: [],
    dataset: {},
    decoding: '',
    fetchPriority: '',
    appendChild(child) { this.children.push(child); child.parentNode = this; return child; },
    addEventListener(name, callback) { listeners[name] = callback; },
    remove() {
      if (!this.parentNode) return;
      const index = this.parentNode.children.indexOf(this);
      if (index >= 0) this.parentNode.children.splice(index, 1);
      this.parentNode = null;
    },
    _dispatch(name) { if (listeners[name]) listeners[name](); }
  };
  node.classList = {
    add(name) {
      const classes = node.className.split(/\s+/).filter(Boolean);
      if (!classes.includes(name)) classes.push(name);
      node.className = classes.join(' ');
    }
  };
  return node;
}

const document = {
  readyState: 'loading',
  addEventListener() {},
  querySelector() { return null; },
  createElement: element
};
const context = {
  window: {
    document,
    VdrSuitePublicUrl: {
      resolvePath(value) { return '/vdr-suite' + value; }
    }
  },
  document,
  fetch: async () => ({ok: true, json: async () => ({items: []})}),
  console,
  setTimeout,
  clearTimeout
};
context.window.window = context.window;
context.window.fetch = context.fetch;
vm.createContext(context);
vm.runInContext(fs.readFileSync(path.join(frontendRoot, 'platform/helpers.js'), 'utf8'), context);
vm.runInContext(source, context);

const api = context.window.VdrSuiteHomeContinueWatching;
assert(api && api._test);
const previewUrl = context.window.VdrSuiteFrontendHelpers.homeArtworkPreviewUrl;
const revisionUrl = '/api/vdr/recordings/metadata/image?recordingId=a%2Fb&kind=preferred&assignmentRevision=42';
assert.strictEqual(previewUrl(revisionUrl), revisionUrl + '&variant=home');
assert.strictEqual(previewUrl(previewUrl(revisionUrl)), previewUrl(revisionUrl));
assert.strictEqual(previewUrl('/api/recordings/metadata/image?kind=gallery&index=2'),
  '/api/recordings/metadata/image?kind=gallery&index=2&variant=home');
for (const epg of ['/api/epg/cache/artwork?eventId=1', '/api/epg/cache/metadata/image?eventId=1&kind=gallery&index=2']) {
  assert.strictEqual(previewUrl(epg), epg + '&variant=home');
  assert.strictEqual(previewUrl(previewUrl(epg)), previewUrl(epg));
}
const seriesCover = '/api/backends/default/settings/series-artwork/image?seriesKey=folder%3Aserien%2Ftest&revision=7';
assert.strictEqual(previewUrl(seriesCover), seriesCover + '&variant=home');
assert.strictEqual(previewUrl(previewUrl(seriesCover)), previewUrl(seriesCover));
for (const unchanged of ['https://example.org/a.jpg', '/channel-logos/a.svg', '/api/v1/epg/artwork?eventId=1',
  '/api/backends/default/settings/series-artwork/candidate-image?externalId=123']) {
  assert.strictEqual(previewUrl(unchanged), unchanged);
}
assert.strictEqual(context.window.VdrSuiteFrontendHelpers.recordingMetadataPosterUrl({
  preferredArtwork: {available: true, url: revisionUrl}
}), revisionUrl, 'detail metadata URLs stay original');

const posterUrl = '/recording-artwork/default/0123456789abcdef0123456789abcdef';
const backendNativeId = '/srv/vdr/video/Ein_unmoralisches_Angebot/2026-08-30.07.00.00-0.rec';
const item = api._test.normalizeItem({
  backendId: 'default',
  recordingId: 'recording-1',
  backendNativeId,
  title: 'Ein unmoralisches Angebot',
  posterUrl,
  resumePositionSeconds: 238,
  durationKnown: true,
  durationSeconds: 7000,
  recording: {
    id: 'recording-1',
    publicRecordingId: 'rec_' + 'a'.repeat(32),
    backendId: 'default',
    backendNativeId,
    title: 'Ein unmoralisches Angebot',
    path: 'Filme/Ein unmoralisches Angebot',
    startTime: '2026-08-30T07:00:00Z',
    durationSeconds: 7000,
    sizeMb: 4096,
    metadata: {
      provider: {
        available: true,
        source: 'restfulapi-scraper-bridge',
        genreText: 'Drama',
        releaseDate: '1993-04-07',
        rating: 7.2
      }
    }
  }
});
assert(item);
assert.strictEqual(item.posterUrl, posterUrl);
assert.strictEqual(item.backendNativeId, backendNativeId);
assert.strictEqual(item.recording.publicRecordingId, 'rec_' + 'a'.repeat(32));
assert.strictEqual(item.recording.path, 'Filme/Ein unmoralisches Angebot');
assert.strictEqual(item.recording.startTime, '2026-08-30T07:00:00Z');
assert.strictEqual(item.recording.sizeMb, 4096);
assert.strictEqual(item.recording.metadata.provider.genreText, 'Drama');

const artwork = api._test.createArtwork(item);
assert.strictEqual(artwork.textContent, '');
assert.strictEqual(artwork.children.length, 1);
const image = artwork.children[0];
assert.strictEqual(image.tagName, 'IMG');
assert.strictEqual(image.src, '/vdr-suite' + posterUrl + '?variant=home');
assert.strictEqual(image.alt, 'Poster zu Ein unmoralisches Angebot');
assert.strictEqual(image.loading, 'lazy');
assert.strictEqual(image.decoding, 'async');
assert.strictEqual(image.fetchPriority, 'low');

image._dispatch('error');
assert.strictEqual(artwork.children.length, 0);
assert.strictEqual(artwork.textContent, 'E');
assert(artwork.className.split(/\s+/).includes('is-fallback'));

const publicPoster = '/api/v1/recordings/rec_' + '1'.repeat(32) +
  '/artwork/' + 'b'.repeat(32) + '?backendId=default';
const publicArtwork = api._test.createArtwork(Object.assign({}, item, {posterUrl:publicPoster}));
const publicImage = publicArtwork.children[0];
assert.strictEqual(publicImage.src, '/vdr-suite' + publicPoster + '&variant=home');
publicImage._dispatch('error');
assert.strictEqual(publicArtwork.children[0], publicImage);
assert.strictEqual(publicImage.src, '/vdr-suite' + publicPoster);
publicImage._dispatch('error');
assert.strictEqual(publicArtwork.children.length, 0);
assert(publicArtwork.className.includes('is-fallback'));

const fallback = api._test.createArtwork(api._test.normalizeItem({
  backendId: 'default',
  recordingId: 'recording-2',
  title: 'Fallback',
  resumePositionSeconds: 61,
  durationKnown: false,
  durationSeconds: 0
}));
assert.strictEqual(fallback.children.length, 0);
assert.strictEqual(fallback.textContent, 'F');
assert(fallback.className.split(/\s+/).includes('is-fallback'));

console.log('phase66 continue watching artwork contract ok');
