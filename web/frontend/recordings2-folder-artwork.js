// Genre artwork, Series-folder covers and single-recording leaf owner for Recordings 2 folder cards.
(function (global) {
  'use strict';

  const shared = global.VdrSuiteRecordings2Shared;
  if (!shared) {
    console.error('VDR-Suite Recordings 2 shared runtime is unavailable');
    return;
  }

  const STYLE_ID = 'vdr-suite-recordings2-folder-artwork-styles';
  const SPRITE = '/channel-logos/vdr-suite-brand/recording-genre-sprite.svg';
  const LEAF_CONCURRENCY = 4;
  const REPRESENTATIVE_DEPTH = 4;
  const GENRES = Object.freeze({
    action: {slug: 'action'}, actionfilm:{slug:'action'}, abenteuer:{slug:'adventure'}, adventure:{slug:'adventure'}, abenteuerfilm:{slug:'adventure'},
    animation:{slug:'animation'}, zeichentrick:{slug:'animation'}, anime:{slug:'animation'},
    horror:{slug:'horror'}, grusel:{slug:'horror'}, horrorfilm:{slug:'horror'}, disaster:{slug:'disaster'}, katastrophe:{slug:'disaster'}, katastrophenfilm:{slug:'disaster'},
    fantasy:{slug:'fantasy'}, history:{slug:'history'}, historie:{slug:'history'}, historienfilm:{slug:'history'},
    comedy:{slug:'comedy'}, komodie:{slug:'comedy'}, komoedie:{slug:'comedy'}, krieg:{slug:'war'}, kriegsfilm:{slug:'war'}, war:{slug:'war'},
    thriller:{slug:'thriller'}, musik:{slug:'musik'}, music:{slug:'musik'}, drama:{slug:'drama'}, mystery:{slug:'mystery'}, mysterium:{slug:'mystery'},
    scifi:{slug:'scifi'}, sciencefiction:{slug:'scifi'}, serie:{slug:'serien'}, serien:{slug:'serien'}, series:{slug:'serien'},
    western:{slug:'western'}, doku:{slug:'doku'}, dokumentation:{slug:'doku'}, dokumentarfilm:{slug:'doku'}, documentary:{slug:'doku'}, musical:{slug:'musical'},
    crime:{slug:'crime'}, krimi:{slug:'crime'}, kriminalfilm:{slug:'crime'}, family:{slug:'family'}, familie:{slug:'family'}, familienfilm:{slug:'family'},
    romance:{slug:'romance'}, romantik:{slug:'romance'}, liebesfilm:{slug:'romance'}, news:{slug:'news'}, nachrichten:{slug:'news'},
    sport:{slug:'sports'}, sports:{slug:'sports'}, talkshow:{slug:'talk-show'}, reality:{slug:'reality'}, kinder:{slug:'children'}, kinderfilm:{slug:'children'},
    children:{slug:'children'}, movie:{slug:'movie'}, spielfilm:{slug:'movie'}, unclassified:{slug:'unclassified'}, nichtklassifiziert:{slug:'unclassified'}
  });

  function normalizeName(value) {
    return String(value || '').normalize('NFD').replace(/[\u0300-\u036f]/g, '')
      .toLocaleLowerCase('de-DE').replace(/[^a-z0-9]+/g, '');
  }

  function forFolderName(value) {
    const genre = GENRES[normalizeName(value)];
    return genre ? Object.freeze(Object.assign({}, genre)) : null;
  }

  function publicPath(path) {
    const resolver = global.VdrSuitePublicUrl;
    return resolver && typeof resolver.resolvePath === 'function' ? resolver.resolvePath(path) : path;
  }

  function installStyles() {
    if (document.getElementById(STYLE_ID)) return;
    const style = document.createElement('style');
    style.id = STYLE_ID;
    style.textContent = `
.recordings2-folder.has-genre-artwork{grid-template-columns:5.2rem minmax(0,1fr) auto}
.recordings2-folder-artwork{position:relative;display:grid;place-items:center;width:5.2rem;aspect-ratio:2/3;overflow:hidden;border:1px solid rgba(125,211,252,.3);border-radius:.65rem;background-color:#020617;background-position:center;background-repeat:no-repeat;background-size:cover;box-shadow:0 .45rem 1rem rgba(2,6,23,.32);color:#facc15;font-size:1.45rem}
.recordings2-folder-artwork.is-sprite{background-size:300% 200%}
.recordings2-folder-artwork.is-native img{position:absolute;inset:0;display:block;width:100%;height:100%;object-fit:cover}
@media(max-width:720px){.recordings2-folder.has-genre-artwork{grid-template-columns:4.65rem minmax(0,1fr) auto}.recordings2-folder-artwork{width:4.65rem}}
@media(max-width:390px){.recordings2-folder.has-genre-artwork{grid-template-columns:4.1rem minmax(0,1fr) auto}.recordings2-folder-artwork{width:4.1rem}}
@media(min-width:72rem){.recordings2-folder-list{grid-template-columns:repeat(auto-fit,minmax(18rem,1fr));gap:.7rem}.recordings2-folder.has-genre-artwork{grid-template-columns:5.2rem minmax(0,1fr) auto;min-height:0}.recordings2-folder-artwork{width:5.2rem}}
`;
    document.head.appendChild(style);
  }

  function representativeRecording(folder) {
    const recording = folder && folder.representativeRecording;
    return recording && typeof recording === 'object' ? recording : null;
  }

  function createRepresentativeArtwork(folder) {
    const recording = representativeRecording(folder);
    const url = typeof folder?.representativePosterUrl === 'string'
      ? folder.representativePosterUrl
      : (recording && typeof shared.recordingPosterUrl === 'function' ? shared.recordingPosterUrl(recording) : '');
    if (!url) return null;
    installStyles();
    const artwork = document.createElement('span');
    artwork.className = 'recordings2-folder-artwork is-native';
    artwork.setAttribute('aria-hidden', 'true');
    artwork.textContent = '📁';
    const image = document.createElement('img');
    image.src = publicPath(url);
    image.alt = '';
    image.loading = 'lazy';
    image.decoding = 'async';
    image.addEventListener('error', function () { image.remove(); }, {once: true});
    artwork.appendChild(image);
    return artwork;
  }

  function create(folder) {
    const representative = createRepresentativeArtwork(folder);
    if (representative) return representative;
    const name = shared.decodeDisplayText(shared.first(folder, ['name'], ''));
    const genre = forFolderName(name);
    if (!genre) return null;
    installStyles();
    const artwork = document.createElement('span');
    artwork.className = 'recordings2-folder-artwork';
    artwork.setAttribute('aria-hidden', 'true');
    artwork.dataset.genre = genre.slug;
    if (genre.sprite) {
      artwork.classList.add('is-sprite');
      artwork.style.backgroundImage = 'url("' + publicPath(SPRITE) + '")';
      artwork.style.backgroundPosition = genre.sprite;
    } else {
      artwork.style.backgroundImage = 'url("' + publicPath('/channel-logos/vdr-suite-brand/recording-genre-' + genre.slug + '.svg') + '")';
    }
    return artwork;
  }

  function isSingleRecordingLeaf(data) {
    const recordings = shared.recordingList(data);
    return Boolean(data && data.recordingFolder === true) && shared.folderList(data).length === 0 && recordings.length === 1;
  }

  function embeddedLeafRecording(folder) {
    if (!folder || folder.singleRecordingLeaf !== true) return null;
    const recording = folder.singleRecording;
    return recording && typeof recording === 'object' ? recording : null;
  }

  function isSeriesFolderPage(data) {
    const path = shared.normalizePath(shared.first(data, ['path'], ''));
    const parts = path.split('/').filter(Boolean);
    if (!parts.length) return false;
    const name = normalizeName(parts[parts.length - 1]);
    return name === 'serien' || name === 'serie' || name === 'series';
  }

  function findRepresentative(page, loader, depth, visited, current = () => true) {
    if (!current()) return Promise.resolve(null);
    const recordings = shared.recordingList(page);
    if (recordings.length) return Promise.resolve(recordings[0]);
    if (depth <= 0 || typeof loader !== 'function') return Promise.resolve(null);
    const folders = shared.folderList(page);
    let index = 0;
    function nextFolder() {
      if (!current() || index >= folders.length) return Promise.resolve(null);
      const path = shared.normalizePath(shared.first(folders[index++], ['path'], ''));
      if (!path || visited.has(path)) return nextFolder();
      visited.add(path);
      return Promise.resolve(loader(path, 0)).then(function (childPage) {
        return findRepresentative(childPage, loader, depth - 1, visited, current);
      }).catch(function () { return null; }).then(function (recording) { return recording || nextFolder(); });
    }
    return nextFolder();
  }

  function resolveLeaves(data, loader, current = () => true) {
    const folders = shared.folderList(data).slice();
    const resolved = new Array(folders.length);
    const representatives = new Array(folders.length);
    const candidates = [];
    const seriesFolderPage = isSeriesFolderPage(data);
    folders.forEach(function (folder, folderIndex) {
      const path = shared.normalizePath(shared.first(folder, ['path'], ''));
      const embedded = embeddedLeafRecording(folder);
      if (path && embedded) {
        resolved[folderIndex] = {path: path, recording: embedded};
        return;
      }
      if (!path) return;
      // An empty canonical cover is a resolved result, not a reason to probe.
      // Older servers omit the field and retain their existing traversal.
      const tryLeaf = folder.singleRecordingLeaf !== false && shared.number(folder.recordingCount, 0) === 1;
      const tryRepresentative = seriesFolderPage && typeof folder.representativePosterUrl !== 'string';
      if (tryLeaf || tryRepresentative) candidates.push({folderIndex, path, tryLeaf, tryRepresentative});
    });

    function result() {
      const matches = resolved.filter(Boolean);
      const paths = new Set(matches.map(function (entry) { return entry.path; }));
      return {
        folders: folders.map(function (folder, index) {
          return representatives[index] ? Object.assign({}, folder, {representativeRecording: representatives[index]}) : folder;
        }).filter(function (folder) {
          return !paths.has(shared.normalizePath(shared.first(folder, ['path'], '')));
        }),
        recordings: matches.map(function (entry) { return entry.recording; })
      };
    }
    if (!candidates.length || typeof loader !== 'function') return Promise.resolve(result());

    let cursor = 0;
    function worker() {
      if (!current()) return Promise.resolve();
      const candidateIndex = cursor++;
      if (candidateIndex >= candidates.length) return Promise.resolve();
      const candidate = candidates[candidateIndex];
      return Promise.resolve(loader(candidate.path, 0)).then(function (page) {
        if (!current()) return null;
        if (candidate.tryLeaf && isSingleRecordingLeaf(page)) {
          resolved[candidate.folderIndex] = {path: candidate.path, recording: shared.recordingList(page)[0]};
          return null;
        }
        if (!candidate.tryRepresentative) return null;
        return findRepresentative(page, loader, REPRESENTATIVE_DEPTH, new Set([candidate.path]), current).then(function (recording) {
          if (current() && recording) representatives[candidate.folderIndex] = recording;
        });
      }).catch(function (error) {
        console.warn('Recordings 2 folder could not be resolved:', candidate.path, error);
      }).then(worker);
    }
    const workers = Array.from({length: Math.min(LEAF_CONCURRENCY, candidates.length)}, worker);
    return Promise.all(workers).then(result);
  }

  global.VdrSuiteRecordings2FolderArtwork = Object.freeze({
    normalizeName, forFolderName, installStyles, representativeRecording, createRepresentativeArtwork, create,
    isSingleRecordingLeaf, embeddedLeafRecording, isSeriesFolderPage, findRepresentative, resolveLeaves
  });
}(window));
