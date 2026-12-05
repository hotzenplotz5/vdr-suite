(function (global) {
  'use strict';

  function browserSessionAuthenticated() {
    const session = global.VdrSuiteBrowserSession;
    if (!session) return false;
    if (typeof session.isAuthenticated === 'function') {
      return session.isAuthenticated() === true;
    }
    if (typeof session.snapshot === 'function') {
      const state = session.snapshot();
      return Boolean(state && state.authenticated);
    }
    return false;
  }

  function backendSelectionReady() {
    if (!doc || typeof doc.querySelector !== 'function') return false;
    return Boolean(doc.querySelector(
      '#backends .backend-card.selected, #backends [aria-selected="true"]'
    ));
  }

  if (!global || global.VdrSuiteHomeRecentlyWatched) return;

  const doc = global.document;
  const LIMIT = 12;
  const HOME_RESUME_EVENT = 'vdr-suite:home-resume';
  const state = {
    generation: 0,
    placementObserver: null,
    moduleObserver: null,
    refreshInFlight: null,
    refreshBackendId: ''
  };

  function text(value) {
    return value === undefined || value === null ? '' : String(value).trim();
  }
  function selectedBackendId() {
    const platform = global.VdrSuitePlatform;
    if (platform && typeof platform.getSelectedBackendId === 'function') {
      return text(platform.getSelectedBackendId()) || 'default';
    }
    return 'default';
  }
  function homeIsActive() {
    const platform = global.VdrSuitePlatform;
    if (platform && typeof platform.getSelectedModule === 'function') {
      return text(platform.getSelectedModule()) === 'overview';
    }
    return true;
  }
  function host() {
    return doc && doc.querySelector
      ? doc.querySelector('[data-home-zone="additional-sections"]')
      : null;
  }
  function csrfHeaders() {
    const session = global.VdrSuiteBrowserSession;
    if (!session || typeof session.csrfHeaders !== 'function') return {};
    const headers = session.csrfHeaders();
    return headers && typeof headers === 'object' ? headers : {};
  }
  function post(body) {
    const fetcher = global.fetch || fetch;
    return fetcher('/api/v1/browser/recording-playback-sessions/activity', {
      method: 'POST',
      credentials: 'same-origin',
      cache: 'no-store',
      headers: Object.assign({'Content-Type': 'application/json'}, csrfHeaders()),
      body: JSON.stringify(body)
    }).then(function (response) {
      if (!response || !response.ok) throw new Error('recently watched unavailable');
      return response.json();
    });
  }
  function normalizeItem(item, backendId) {
    if (!item || typeof item !== 'object') return null;
    const recording = item.recording && typeof item.recording === 'object'
      ? item.recording
      : null;
    const recordingId = text(item.recordingId || (recording && (recording.recordingId || recording.id)));
    const scopedBackend = text(item.backendId || (recording && recording.backendId));
    if (!recording || !recordingId || scopedBackend !== backendId) return null;
    return {
      backendId: scopedBackend,
      recordingId: recordingId,
      recording: recording,
      title: text(item.title),
      posterUrl: text(item.posterUrl),
      positionKnown: item.positionKnown === true,
      positionSeconds: Math.max(0, Math.floor(Number(item.positionSeconds) || 0)),
      completionKnown: item.completionKnown === true,
      completed: item.completed === true,
      resumeRelevanceKnown: item.resumeRelevanceKnown === true,
      resumeRelevant: item.resumeRelevant === true,
      sourceEvidence: text(item.sourceEvidence),
      lastActivityAt: text(item.lastActivityAt)
    };
  }
  function recordingMetadata(recording) {
    return recording && recording.metadata && typeof recording.metadata === 'object'
      ? recording.metadata : {};
  }
  function presentation(recording) {
    const value = recordingMetadata(recording).presentation;
    return value && typeof value === 'object' ? value : {};
  }
  function title(item) {
    return text(
      item.title ||
      presentation(item.recording).title ||
      item.recording.title
    ) || 'Aufnahme';
  }
  function subtitle(item) {
    return text(presentation(item.recording).subtitle || item.recording.subtitle);
  }
  function posterUrl(item) {
    const metadata = recordingMetadata(item.recording);
    const artwork = metadata.artwork && typeof metadata.artwork === 'object' ? metadata.artwork : {};
    return text(item.posterUrl || presentation(item.recording).posterUrl || artwork.preferredUrl);
  }
  function homePreview(path) {
    const helpers = global.VdrSuiteFrontendHelpers;
    return helpers && typeof helpers.homeArtworkPreviewUrl === 'function'
      ? helpers.homeArtworkPreviewUrl(path) : path;
  }
  function publicPath(path) {
    const resolver = global.VdrSuitePublicUrl;
    return path && resolver && typeof resolver.resolvePath === 'function'
      ? resolver.resolvePath(path) : path;
  }
  function formatTime(seconds) {
    const value = Math.max(0, Math.floor(Number(seconds) || 0));
    const hours = Math.floor(value / 3600);
    const minutes = Math.floor((value % 3600) / 60);
    const rest = value % 60;
    return hours > 0
      ? hours + ':' + String(minutes).padStart(2, '0') + ':' + String(rest).padStart(2, '0')
      : minutes + ':' + String(rest).padStart(2, '0');
  }
  function activityLabel(item) {
    if (item.completionKnown && item.completed) return 'Angesehen';
    if (item.resumeRelevanceKnown && item.resumeRelevant) {
      return item.positionKnown ? 'Fortsetzbar · ' + formatTime(item.positionSeconds) : 'Fortsetzbar';
    }
    if (item.completionKnown) return 'Teilweise angesehen';
    return 'Zuletzt angesehen';
  }
  function section() {
    const target = host();
    if (!target) return null;
    let value = target.querySelector
      ? target.querySelector('[data-home-recently-watched]') : null;
    if (!value) {
      value = doc.createElement('section');
      value.className = 'media-home-discovery media-home-recently-watched';
      value.setAttribute('data-home-recently-watched', 'true');
      target.appendChild(value);
    } else if (target.lastElementChild !== value) {
      target.appendChild(value);
    }
    return value;
  }
  function clear() {
    const target = host();
    const value = target && target.querySelector
      ? target.querySelector('[data-home-recently-watched]') : null;
    if (value && typeof value.remove === 'function') value.remove();
  }
  function createArtwork(item) {
    const artwork = doc.createElement('div');
    artwork.className = 'media-home-discovery-artwork';
    function showNoArtwork() {
      artwork.className = 'media-home-discovery-artwork no-artwork';
      artwork.textContent = 'No Artwork';
    }
    const url = posterUrl(item);
    if (!url) {
      showNoArtwork();
      return artwork;
    }
    const image = doc.createElement('img');
    const preview = homePreview(url);
    const resolved = publicPath(preview);
    const helpers = global.VdrSuiteFrontendHelpers;
    let original = helpers && typeof helpers.publicRecordingOriginalArtworkUrl === 'function'
      ? helpers.publicRecordingOriginalArtworkUrl(preview) : '';
    const discovery = global.VdrSuiteHomeRecordingDiscovery;
    image.alt = 'Poster zu ' + title(item);
    image.loading = 'lazy';
    image.addEventListener('error', function () {
      if (original) {
        const retry = original;
        original = '';
        image.loading = 'eager';
        image.src = publicPath(retry);
        return;
      }
      image.remove();
      showNoArtwork();
    });
    if (discovery && typeof discovery.deferHomeArtworkImage === 'function')
      discovery.deferHomeArtworkImage(image, resolved);
    else image.src = resolved;
    artwork.appendChild(image);
    return artwork;
  }
  function ensureRecordings2() {
    if (global.VdrSuiteRecordings2 && typeof global.VdrSuiteRecordings2.openRecording === 'function') {
      return Promise.resolve(true);
    }
    const runtimes = global.VdrSuiteDeferredFrontendRuntimes;
    if (!runtimes || typeof runtimes.loadRecordings2 !== 'function') return Promise.resolve(false);
    return Promise.resolve(runtimes.loadRecordings2()).then(function () {
      return Boolean(global.VdrSuiteRecordings2 && typeof global.VdrSuiteRecordings2.openRecording === 'function');
    }).catch(function () { return false; });
  }
  function releasePreview() {
    const preview = global.VdrSuiteHomeLivePreview;
    if (preview && typeof preview.cancel === 'function') preview.cancel('Recently Watched geöffnet');
  }
  function returnHome() {
    if (typeof global.selectModule === 'function') global.selectModule('overview');
    if (typeof global.setTimeout === 'function') global.setTimeout(refresh, 0);
  }
  function openItem(item) {
    releasePreview();
    return ensureRecordings2().then(function (ready) {
      if (!ready || typeof global.selectModule !== 'function') return false;
      global.selectModule('recordings2');
      global.VdrSuiteRecordings2.openRecording(item.recording, {
        backendId: item.backendId,
        backLabel: '← Zurück zu Home',
        onClose: returnHome
      });
      return true;
    });
  }
  function updateHistoryCard(card, item) {
    const view = card.__vdrSuiteHistoryView;
    const previous = card.__vdrSuiteHistoryItem;
    if (!previous || posterUrl(previous) !== posterUrl(item) ||
        (posterUrl(item) && !Array.from(view.artwork.children).some(node => node.tagName === 'IMG'))) {
      const artwork = createArtwork(item);
      if (view.artwork) {
        card.insertBefore(artwork, view.artwork);
        view.artwork.remove();
      } else {
        card.insertBefore(artwork, view.copy);
      }
      view.artwork = artwork;
    } else if (title(previous) !== title(item)) {
      const image = Array.from(view.artwork.children).find(node => node.tagName === 'IMG');
      if (image) image.alt = 'Poster zu ' + title(item);
    }
    const detailText = subtitle(item);
    if (view.label.textContent !== title(item)) view.label.textContent = title(item);
    if (view.detail.textContent !== detailText) view.detail.textContent = detailText;
    if (detailText && !view.detail.parentNode) view.copy.insertBefore(view.detail, view.activity);
    else if (!detailText && view.detail.parentNode) view.detail.remove();
    const activityText = activityLabel(item);
    if (view.activity.textContent !== activityText) view.activity.textContent = activityText;
    card.dataset.historyEvidence = item.sourceEvidence;
    card.__vdrSuiteHistoryItem = item;
    return card;
  }
  function createHistoryCard(item) {
    const card = doc.createElement('button');
    card.type = 'button';
    card.className = 'media-home-discovery-card recording recently-watched';
    card.dataset.recordingId = item.recordingId;
    card.dataset.backendId = item.backendId;
    const copy = doc.createElement('span');
    copy.className = 'media-home-discovery-copy';
    const label = doc.createElement('strong');
    const detail = doc.createElement('span');
    const activity = doc.createElement('span');
    copy.appendChild(label);
    copy.appendChild(activity);
    card.appendChild(copy);
    card.__vdrSuiteHistoryView = {copy, label, detail, activity, artwork: null};
    card.addEventListener('click', function () { openItem(card.__vdrSuiteHistoryItem); });
    return updateHistoryCard(card, item);
  }
  function render(items) {
    if (!items.length) {
      clear();
      return true;
    }
    const target = section();
    if (!target) return false;
    let rail = Array.from(target.children).find(node => node.className === 'media-home-discovery-rail');
    if (!rail) {
      const heading = doc.createElement('div');
      heading.className = 'media-home-section-heading';
      const name = doc.createElement('h3');
      name.textContent = 'Zuletzt angesehen';
      heading.appendChild(name);
      target.appendChild(heading);
      rail = doc.createElement('div');
      rail.className = 'media-home-discovery-rail';
      target.appendChild(rail);
    }
    const scroll = rail.scrollLeft;
    const existing = new Map(Array.from(rail.children).map(card =>
      [JSON.stringify([card.dataset.backendId, card.dataset.recordingId]), card]));
    items.forEach(function (item, index) {
      const key = JSON.stringify([item.backendId, item.recordingId]);
      const old = existing.get(key);
      const card = old ? updateHistoryCard(old, item) : createHistoryCard(item);
      existing.delete(key);
      if (rail.children[index] !== card) {
        if (rail.children[index]) rail.insertBefore(card, rail.children[index]);
        else rail.appendChild(card);
      }
    });
    Array.from(rail.children).slice(items.length).forEach(card => card.remove());
    rail.scrollLeft = scroll;
    return true;
  }
  function refresh(options) {
    if (!browserSessionAuthenticated() || !homeIsActive()) return Promise.resolve(false);
    const config = options && typeof options === 'object' ? options : {};
    const backendId = selectedBackendId();
    if (state.refreshInFlight && state.refreshBackendId === backendId) {
      return state.refreshInFlight;
    }
    const generation = ++state.generation;
    const request = post({operation: 'list', backendId: backendId}).then(function (payload) {
      if (!browserSessionAuthenticated() || generation !== state.generation ||
          backendId !== selectedBackendId() || !homeIsActive()) return false;
      const raw = payload && Array.isArray(payload.items) ? payload.items : [];
      const items = raw.map(function (item) { return normalizeItem(item, backendId); }).filter(Boolean).slice(0, LIMIT);
      return render(items);
    }).catch(function () {
      if (browserSessionAuthenticated() &&
          generation === state.generation && config.retainVisible !== true) clear();
      return false;
    }).finally(function () {
      if (state.refreshInFlight === request) {
        state.refreshInFlight = null;
        state.refreshBackendId = '';
      }
    });
    state.refreshBackendId = backendId;
    state.refreshInFlight = request;
    return request;
  }
  function installPlacementObserver() {
    const target = host();
    if (!target || state.placementObserver || typeof global.MutationObserver !== 'function') return;
    state.placementObserver = new global.MutationObserver(function () {
      const current = target.querySelector ? target.querySelector('[data-home-recently-watched]') : null;
      if (current && target.lastElementChild !== current) target.appendChild(current);
    });
    state.placementObserver.observe(target, {childList: true});
  }
  function installModuleObserver() {
    if (!doc || state.moduleObserver || typeof global.MutationObserver !== 'function' || !doc.querySelector) return;
    const navigation = doc.querySelector('#module-nav');
    if (!navigation) return;

    // The canonical shell owns module state by toggling the active module-tab.
    // Observe that state only as a refresh trigger. Viewing-history truth still
    // comes exclusively from the server-side actor-scoped history projection.
    state.moduleObserver = new global.MutationObserver(function (mutations) {
      const enteredHome = Array.prototype.some.call(mutations || [], function (mutation) {
        const target = mutation && mutation.target;
        return Boolean(
          target &&
          target.dataset &&
          target.dataset.module === 'overview' &&
          target.classList &&
          typeof target.classList.contains === 'function' &&
          target.classList.contains('active')
        );
      });
      if (enteredHome && typeof global.setTimeout === 'function') global.setTimeout(refresh, 0);
    });
    state.moduleObserver.observe(navigation, {
      subtree: true,
      attributes: true,
      attributeFilter: ['class']
    });
  }
  function install() {
    if (!doc) return false;
    installPlacementObserver();
    installModuleObserver();
    const session = global.VdrSuiteBrowserSession;
    if (session && typeof session.subscribe === 'function') {
      session.subscribe(function (value) {
        if (value && value.authenticated) return;
        ++state.generation;
        state.refreshInFlight = null;
        state.refreshBackendId = '';
        clear();
      });
    }
    if (typeof doc.addEventListener === 'function') {
      doc.addEventListener(HOME_RESUME_EVENT, function () {
        refresh({retainVisible: true});
      });
    }
    if (browserSessionAuthenticated() &&
        backendSelectionReady() &&
        typeof global.setTimeout === 'function') {
      global.setTimeout(refresh, 0);
    }
    return true;
  }

  global.VdrSuiteHomeRecentlyWatched = Object.freeze({
    install: install,
    refresh: refresh,
    _test: Object.freeze({
      normalizeItem: normalizeItem,
      activityLabel: activityLabel,
      openItem: openItem,
      post: post,
      installModuleObserver: installModuleObserver
    })
  });

  if (doc) {
    if (doc.readyState === 'loading') doc.addEventListener('DOMContentLoaded', install, {once: true});
    else install();
  }
}(window));

// Bounded Phase-66 Recording Discovery follow-up. This projection deliberately
// shares the existing discovery bundle and its canonical Recording helpers; it
// does not introduce another metadata, artwork, identity or playback owner.
(function (global) {
  'use strict';

  function browserSessionAuthenticated() {
    const session = global.VdrSuiteBrowserSession;
    if (!session) return false;
    if (typeof session.isAuthenticated === 'function') {
      return session.isAuthenticated() === true;
    }
    if (typeof session.snapshot === 'function') {
      const state = session.snapshot();
      return Boolean(state && state.authenticated);
    }
    return false;
  }

  function backendSelectionReady() {
    if (!doc || typeof doc.querySelector !== 'function') return false;
    return Boolean(doc.querySelector(
      '#backends .backend-card.selected, #backends [aria-selected="true"]'
    ));
  }

  if (!global || global.VdrSuiteHomeRecentMovies) return;

  const doc = global.document;
  const TITLE = 'Filme der letzten 5 Jahre';
  const LIMIT = 12;
  const PREFETCH_LIMIT = 24;
  const PREFETCH_MAX_AGE_MS = 30000;
  const WARM_RETURN_MS = 60000;
  const HOME_RAIL_NEAR_END_EVENT = 'vdr-suite-home-rail-near-end';
  const HOME_RESUME_EVENT = 'vdr-suite:home-resume';
  const state = {
    generation: 0,
    placementObserver: null,
    moduleObserver: null,
    movies: [],
    backendId: '',
    completedAt: 0,
    readFence: null,
    loadingBackendId: '',
    loadingPromise: null,
    visibleLimit: LIMIT,
    nextOffset: 0,
    total: 0,
    loadingMore: null,
    prefetch: null,
    currentYear: 0,
    moreButton: null,
    nearEndBound: false
  };

  function text(value) {
    return value === undefined || value === null ? '' : String(value).trim();
  }

  function selectedBackendId() {
    const platform = global.VdrSuitePlatform;
    if (platform && typeof platform.getSelectedBackendId === 'function') {
      return text(platform.getSelectedBackendId()) || 'default';
    }
    return 'default';
  }

  function homeIsActive() {
    const platform = global.VdrSuitePlatform;
    if (platform && typeof platform.getSelectedModule === 'function') {
      return text(platform.getSelectedModule()) === 'overview';
    }
    return true;
  }

  function clientApi() {
    const platform = global.VdrSuitePlatform;
    if (platform && typeof platform.getClientApi === 'function') {
      const client = platform.getClientApi();
      if (client) return client;
    }
    return global.VdrSuiteClientApi || null;
  }

  function discoveryTestApi() {
    const owner = global.VdrSuiteHomeRecordingDiscovery;
    return owner && owner._test ? owner._test : null;
  }

  function host() {
    return doc && typeof doc.querySelector === 'function'
      ? doc.querySelector('[data-home-zone="additional-sections"]')
      : null;
  }

  function provider(recording) {
    const metadata = recording && recording.metadata && typeof recording.metadata === 'object'
      ? recording.metadata
      : {};
    const value = metadata.provider;
    return value && typeof value === 'object' ? value : {};
  }

  function releaseYear(recording) {
    const value = text(publicMovie(recording) ? recording.releaseDate : provider(recording).releaseDate);
    const match = value.match(/^(\d{4})(?:-(\d{2})-(\d{2}))?$/);
    if (!match) return 0;
    const year = Number(match[1]);
    if (!Number.isInteger(year) || year < 1000 || year > 9999) return 0;
    if (!match[2]) return year;
    const month = Number(match[2]);
    const day = Number(match[3]);
    const date = new Date(Date.UTC(year, month - 1, day));
    if (date.getUTCFullYear() !== year ||
        date.getUTCMonth() !== month - 1 ||
        date.getUTCDate() !== day) return 0;
    return year;
  }

  function publicMovie(recording) {
    return Boolean(recording && recording.kind === 'recording' &&
      /^rec_[0-9a-f]{32}$/.test(text(recording.recordingId)) &&
      typeof recording.recordedAt === 'string' && typeof recording.releaseDate === 'string');
  }

  function recentMovie(recording, currentYear) {
    if (!publicMovie(recording) && text(provider(recording).contentKind) !== 'movie') return false;
    const year = releaseYear(recording);
    const nowYear = Number(currentYear);
    return Number.isInteger(nowYear) &&
      year >= nowYear - 4 &&
      year <= nowYear;
  }

  function recordingId(recording) {
    return text(recording && (recording.recordingId || recording.id));
  }

  function recordingTitle(recording) {
    const metadata = recording && recording.metadata && typeof recording.metadata === 'object'
      ? recording.metadata
      : {};
    const presentation = metadata.presentation && typeof metadata.presentation === 'object'
      ? metadata.presentation
      : {};
    return text(presentation.title || provider(recording).title || (recording && recording.title)) || 'Aufnahme';
  }

  function list(value, key) {
    if (Array.isArray(value)) return value;
    if (value && Array.isArray(value[key])) return value[key];
    if (value && Array.isArray(value.items)) return value.items;
    return [];
  }

  function pageTotal(payload, fallback) {
    const values = [payload && payload.totalCount, payload && payload.total];
    for (let index = 0; index < values.length; index += 1) {
      const candidate = Number(values[index]);
      if (Number.isFinite(candidate) && candidate >= 0) return candidate;
    }
    return fallback;
  }

  function currentLoad(backendId, generation) {
    return browserSessionAuthenticated() && generation === state.generation &&
      backendId === selectedBackendId() && homeIsActive();
  }

  function fetchMoviePage(client, backendId, generation, currentYear, offset, limit, cache) {
    const owner = discoveryTestApi();
    const read = typeof client.fetchPublicHomeMovies === 'function'
      ? client.fetchPublicHomeMovies : client.fetchClientRecordings;
    let receivedPage = false;
    return Promise.resolve(read.call(client, {
      query: {
        backend: backendId,
        limit: limit,
        offset: offset,
        sort: 'movieReleaseDate',
        order: 'desc',
        movieReleaseYearFrom: currentYear - 4,
        movieReleaseYearTo: currentYear
      },
      cache: 'no-store',
      credentials: 'same-origin',
      onPage: function (page) {
        receivedPage = true;
        if (cache) cache.accept(page);
      }
    })).then(function (payload) {
      if (!currentLoad(backendId, generation)) return null;
      const rawPage = list(payload, 'recordings');
      const nextOffset = offset + rawPage.length;
      const total = pageTotal(payload, nextOffset);
      if (!rawPage.length && nextOffset < total) throw new Error('Incomplete movie page');
      if (cache && !receivedPage) cache.accept(payload);
      const seen = new Set();
      const movies = owner.canonicalRecordings(payload, backendId).filter(function (recording) {
        const id = recordingId(recording);
        if (!id || seen.has(id) || !recentMovie(recording, currentYear)) return false;
        seen.add(id);
        return true;
      });
      return {movies, nextOffset, total};
    });
  }

  function section() {
    const target = host();
    if (!target) return null;
    let value = target.querySelector
      ? target.querySelector('[data-home-discovery-rail="recent-movies"]')
      : null;
    if (!value) {
      value = doc.createElement('section');
      value.className = 'media-home-discovery media-home-recent-movies';
      value.setAttribute('data-home-discovery-rail', 'recent-movies');
      target.appendChild(value);
    }
    return value;
  }

  function clear() {
    const target = host();
    const value = target && target.querySelector
      ? target.querySelector('[data-home-discovery-rail="recent-movies"]')
      : null;
    if (value && typeof value.remove === 'function') value.remove();
  }

  function positionBeforeSeries() {
    const target = host();
    if (!target || typeof target.querySelector !== 'function') return false;
    const movies = target.querySelector('[data-home-discovery-rail="recent-movies"]');
    const series = target.querySelector('[data-home-discovery-rail="series"]');
    if (!movies || !series || movies === series) return false;
    if (movies.nextElementSibling === series) return true;
    if (typeof target.insertBefore !== 'function') return false;
    target.insertBefore(movies, series);
    return true;
  }

  function homePreview(path) {
    const helpers = global.VdrSuiteFrontendHelpers;
    return helpers && typeof helpers.homeArtworkPreviewUrl === 'function'
      ? helpers.homeArtworkPreviewUrl(path) : path;
  }
  function publicPath(path) {
    const value = text(path);
    const resolver = global.VdrSuitePublicUrl;
    return value && resolver && typeof resolver.resolvePath === 'function'
      ? resolver.resolvePath(value)
      : value;
  }

  function posterUrl(recording) {
    const owner = discoveryTestApi();
    return owner && typeof owner.recordingPosterUrl === 'function'
      ? text(owner.recordingPosterUrl(recording))
      : '';
  }

  function createArtwork(recording) {
    const artwork = doc.createElement('div');
    artwork.className = 'media-home-discovery-artwork';
    const title = recordingTitle(recording);
    function showNoArtwork() {
      artwork.className = 'media-home-discovery-artwork no-artwork';
      artwork.textContent = 'No Artwork';
    }
    const url = posterUrl(recording);
    if (!url) {
      showNoArtwork();
      return artwork;
    }
    const image = doc.createElement('img');
    const preview = homePreview(url);
    const resolved = publicPath(preview);
    const helpers = global.VdrSuiteFrontendHelpers;
    let original = helpers && typeof helpers.publicRecordingOriginalArtworkUrl === 'function'
      ? helpers.publicRecordingOriginalArtworkUrl(preview) : '';
    const discovery = global.VdrSuiteHomeRecordingDiscovery;
    image.alt = 'Poster zu ' + title;
    image.loading = 'lazy';
    image.decoding = 'async';
    image.fetchPriority = 'low';
    image.addEventListener('error', function () {
      if (original) {
        const retry = original;
        original = '';
        image.loading = 'eager';
        image.src = publicPath(retry);
        return;
      }
      image.remove();
      showNoArtwork();
    });
    if (discovery && typeof discovery.deferHomeArtworkImage === 'function')
      discovery.deferHomeArtworkImage(image, resolved);
    else image.src = resolved;
    artwork.appendChild(image);
    return artwork;
  }

  function createMovieCard(recording, backendId) {
    const card = doc.createElement('button');
    card.type = 'button';
    card.className = 'media-home-discovery-card recording recent-movie';
    card.dataset.recordingId = recordingId(recording);
    card.dataset.backendId = backendId;
    card.dataset.movieYear = String(releaseYear(recording));
    card.__vdrSuiteMovieArtworkUrl = publicPath(homePreview(posterUrl(recording)));
    card.__vdrSuiteMovieRecording = recording;
    card.appendChild(createArtwork(recording));

    const copy = doc.createElement('span');
    copy.className = 'media-home-discovery-copy';
    const label = doc.createElement('strong');
    label.textContent = recordingTitle(recording);
    const detail = doc.createElement('span');
    detail.textContent = String(releaseYear(recording));
    copy.append(label, detail);
    card.appendChild(copy);
    card.addEventListener('click', function () {
      openRecording(card.__vdrSuiteMovieRecording, card.dataset.backendId);
    });
    return card;
  }

  // Keep the actual image element when its canonical URL is unchanged.
  // A fresh read can update the Recording without requesting its cover again.
  function updateMovieCard(card, recording) {
    const title = recordingTitle(recording);
    const nextUrl = publicPath(homePreview(posterUrl(recording)));
    const artwork = card.children[0];
    // A prior image error removed the IMG. On the existing refresh path,
    // retry that URL once, while retaining successful and pending images.
    const failedArtwork = nextUrl && artwork &&
      artwork.className === 'media-home-discovery-artwork no-artwork';
    if (card.__vdrSuiteMovieArtworkUrl !== nextUrl || failedArtwork) {
      const replacement = createArtwork(recording);
      card.insertBefore(replacement, artwork);
      artwork.remove();
      card.__vdrSuiteMovieArtworkUrl = nextUrl;
    } else if (artwork) {
      const image = artwork.children[0];
      if (image && image.tagName === 'IMG') image.alt = 'Poster zu ' + title;
      else if (artwork.className !== 'media-home-discovery-artwork no-artwork')
        artwork.textContent = title.slice(0, 1).toUpperCase() || '▶';
    }
    const copy = card.children[1];
    if (copy && copy.children[0]) copy.children[0].textContent = title;
    if (copy && copy.children[1]) copy.children[1].textContent = String(releaseYear(recording));
    card.dataset.movieYear = String(releaseYear(recording));
    card.__vdrSuiteMovieRecording = recording;
    return card;
  }

  function openRecording(recording, backendId) {
    const owner = discoveryTestApi();
    return owner && typeof owner.openRecording === 'function'
      ? owner.openRecording(recording, backendId)
      : Promise.resolve(false);
  }

  function render(recordings, backendId, visibleLimit) {
    if (!recordings.length) {
      clear();
      return true;
    }
    const target = section();
    if (!target) return false;
    const previousRail = typeof target.querySelector === 'function'
      ? target.querySelector('.media-home-discovery-rail.recent-movies')
      : null;
    const previousScrollLeft = Number(previousRail && previousRail.scrollLeft) || 0;
    const heading = previousRail ? target.children[0] : doc.createElement('div');
    const rail = previousRail || doc.createElement('div');
    if (!previousRail) {
      heading.className = 'media-home-section-heading';
      const name = doc.createElement('h3');
      name.textContent = TITLE;
      heading.appendChild(name);
      rail.className = 'media-home-discovery-rail recent-movies';
      rail.setAttribute('aria-label', TITLE);
      target.replaceChildren(heading);
      target.appendChild(rail);
    }

    const existing = new Map();
    for (const card of Array.from(rail.children)) {
      const id = card.dataset && card.dataset.recordingId;
      if (id && card.dataset.backendId === backendId && !existing.has(id)) existing.set(id, card);
    }
    const shown = recordings.slice(0, Math.max(0, Number(visibleLimit) || LIMIT));
    shown.forEach(function (recording, index) {
      const oldCard = existing.get(recordingId(recording));
      const card = oldCard ? updateMovieCard(oldCard, recording) : createMovieCard(recording, backendId);
      if (rail.children[index] !== card) {
        if (rail.children[index]) rail.insertBefore(card, rail.children[index]);
        else rail.appendChild(card);
      }
    });
    Array.from(rail.children).slice(shown.length).forEach(function (card) { card.remove(); });
    rail.scrollLeft = previousScrollLeft;

    // Reuse the pagination action; an unchanged rail never detaches.
    let more = state.moreButton && state.moreButton.parentNode === heading ? state.moreButton : null;
    if (state.nextOffset < state.total) {
      if (!more) {
        more = doc.createElement('button');
        more.type = 'button';
        more.textContent = 'Weitere Filme';
        more.addEventListener('click', loadMoreMovies);
        heading.appendChild(more);
      }
    } else if (more) {
      more.remove();
      more = null;
    }
    state.moreButton = more;
    positionBeforeSeries();
    return true;
  }

  function renderState(message, error) {
    const target = section();
    if (!target) return false;
    target.replaceChildren();
    const heading = doc.createElement('div');
    heading.className = 'media-home-section-heading';
    const name = doc.createElement('h3');
    name.textContent = TITLE;
    heading.appendChild(name);
    target.appendChild(heading);
    const messageNode = doc.createElement('div');
    messageNode.className = 'media-home-discovery-state' + (error ? ' error' : '');
    messageNode.setAttribute('role', 'status');
    messageNode.textContent = message;
    target.appendChild(messageNode);
    positionBeforeSeries();
    return true;
  }

  function warmForBackend(backendId) {
    return state.backendId === backendId &&
      state.currentYear === new Date().getFullYear() &&
      state.completedAt > 0 &&
      (!state.readFence || state.readFence()) &&
      Date.now() - state.completedAt < WARM_RETURN_MS;
  }

  function refresh(options) {
    if (!browserSessionAuthenticated() || !homeIsActive()) return Promise.resolve(false);
    const config = options && typeof options === 'object' ? options : {};
    const client = clientApi();
    const owner = discoveryTestApi();
    if (!client || typeof client.fetchClientRecordings !== 'function' ||
        !owner || typeof owner.canonicalRecordings !== 'function' ||
        typeof owner.openRecording !== 'function') {
      return Promise.resolve(false);
    }
    const backendId = selectedBackendId();
    if (state.loadingPromise && state.loadingBackendId === backendId) {
      return state.loadingPromise;
    }
    const generation = ++state.generation;
    const currentYear = new Date().getFullYear();
    const retainVisible = state.backendId === backendId && state.movies.length > 0;
    if (!retainVisible) {
      state.movies = [];
      state.visibleLimit = LIMIT;
      renderState('Filme werden geladen …', false);
    }
    // Preserve painted cards while same-backend data is refreshed.
    // Explicit Home-resume keeps an expanded page; ordinary refresh
    // retains the original first-page limit.
    const initialLimit = retainVisible && config.retainVisible === true
      ? Math.max(LIMIT, state.visibleLimit) : LIMIT;
    state.backendId = backendId;
    state.completedAt = 0;
    state.readFence = null;
    state.loadingMore = null;
    state.prefetch = null;
    const cacheOwner = global.VdrSuiteHomeCache;
    // Capture before the request: an intervening recording event must retire it.
    const readFence = cacheOwner && typeof cacheOwner.captureRailFence === 'function'
      ? cacheOwner.captureRailFence('recent-movies', backendId, true) : null;
    const cache = cacheOwner ? cacheOwner.begin('recent-movies', backendId, TITLE, function () {
      return browserSessionAuthenticated() && generation === state.generation &&
        backendId === selectedBackendId() && homeIsActive();
    }) : null;
    const load = fetchMoviePage(client, backendId, generation, currentYear, 0, initialLimit, cache).then(function (page) {
      if (!page || !currentLoad(backendId, generation)) { if (cache) cache.cancel(); return false; }
      const movies = page.movies;
      state.movies = movies;
      state.nextOffset = page.nextOffset;
      state.total = page.total;
      state.currentYear = currentYear;
      state.backendId = backendId;
      state.completedAt = Date.now();
      state.readFence = readFence;
      state.visibleLimit = movies.length;
      const rendered = render(movies, backendId, state.visibleLimit);
      if (cache) cache.finish(movies.slice(0, 24).map(function (recording) {
        return {id: recordingId(recording), title: recordingTitle(recording),
          subtitle: String(releaseYear(recording)), posterUrl: posterUrl(recording)};
      }));
      return rendered;
    }).catch(function () {
      if (cache) cache.cancel();
      if (!currentLoad(backendId, generation)) return false;
      state.completedAt = 0;
      return retainVisible
        ? false
        : renderState('Filme sind vorübergehend nicht verfügbar.', true);
    });
    state.loadingBackendId = backendId;
    state.loadingPromise = load;
    return load.then(function (result) {
      if (state.loadingPromise === load) {
        state.loadingPromise = null;
        state.loadingBackendId = '';
        if (result && currentLoad(backendId, generation)) scheduleMoviePrefetch();
      }
      return result;
    });
  }

  function refreshForHome() {
    if (!homeIsActive()) return Promise.resolve(false);
    const backendId = selectedBackendId();
    if (state.loadingPromise && state.loadingBackendId === backendId) {
      return state.loadingPromise;
    }
    if (warmForBackend(backendId)) return Promise.resolve(true);
    return refresh();
  }

  function refreshForResume() {
    if (!browserSessionAuthenticated() || !homeIsActive()) return Promise.resolve(false);
    const backendId = selectedBackendId();
    if (state.readFence && warmForBackend(backendId)) return Promise.resolve(true);
    return refresh({retainVisible: true});
  }

  function railHasClass(rail, className) {
    if (!rail) return false;
    if (rail.classList && typeof rail.classList.contains === 'function') {
      return rail.classList.contains(className);
    }
    return String(rail.className || '').split(/\s+/).includes(className);
  }

  function scheduleMoviePrefetch() {
    const bootstrap = global.VdrSuiteHomeRecordingDiscoveryBootstrap;
    const cache = global.VdrSuiteHomeCache;
    const backendId = state.backendId, generation = state.generation, offset = state.nextOffset;
    if (!bootstrap || typeof bootstrap.scheduleRailPrefetch !== 'function' ||
        !cache || typeof cache.captureRailFence !== 'function' || !state.completedAt ||
        state.loadingPromise || state.loadingMore || state.prefetch ||
        offset >= state.total || !currentLoad(backendId, generation)) return false;
    const fence = cache.captureRailFence('recent-movies', backendId);
    if (!fence) return false;
    const valid = () => currentLoad(backendId, generation) && fence() &&
      state.nextOffset === offset && !state.loadingPromise && !state.loadingMore && !state.prefetch;
    return bootstrap.scheduleRailPrefetch(valid, function () {
      const client = clientApi();
      if (!valid() || !client) return false;
      const entry = {offset, fence, receivedAt: 0, promise: null};
      state.prefetch = entry;
      entry.promise = fetchMoviePage(client, backendId, generation, state.currentYear,
        offset, PREFETCH_LIMIT, null).then(function (page) {
        if (!page || !currentLoad(backendId, generation) || !fence() ||
            state.prefetch !== entry) return null;
        entry.receivedAt = Date.now();
        return page;
      }).catch(function () { return null; }).then(function (page) {
        if (!page && state.prefetch === entry) state.prefetch = null;
        return page;
      });
      return entry.promise;
    });
  }

  function loadMoreMovies() {
    const backendId = state.backendId;
    const generation = state.generation;
    if (!currentLoad(backendId, generation) || state.loadingPromise ||
        state.loadingMore || state.nextOffset >= state.total) return false;
    const client = clientApi();
    if (!client || typeof client.fetchClientRecordings !== 'function') return false;
    const target = host();
    const sectionNode = target && target.querySelector('[data-home-discovery-rail="recent-movies"]');
    const rail = sectionNode && sectionNode.querySelector('.media-home-discovery-rail.recent-movies');
    if (!rail) return false;
    const offset = state.nextOffset;
    const buffered = state.prefetch;
    const fresh = () => buffered && buffered.offset === offset && buffered.fence() &&
      (!buffered.receivedAt || Date.now() - buffered.receivedAt <= PREFETCH_MAX_AGE_MS);
    const direct = () => currentLoad(backendId, generation)
      ? fetchMoviePage(client, backendId, generation, state.currentYear, offset, LIMIT, null)
      : Promise.resolve(null);
    const request = fresh() ? buffered.promise.then(function (page) {
      return page && fresh() && state.prefetch === buffered
        ? page : direct();
    }) : direct();
    if (!fresh()) state.prefetch = null;
    const load = request.then(function (page) {
      if (state.prefetch === buffered) state.prefetch = null;
      if (!page || !currentLoad(backendId, generation) ||
          sectionNode.querySelector('.media-home-discovery-rail.recent-movies') !== rail) return false;
      const seen = new Set(state.movies.map(recordingId));
      const additions = page.movies.filter(function (recording) {
        const id = recordingId(recording);
        if (seen.has(id)) return false;
        seen.add(id);
        return true;
      });
      state.nextOffset = page.nextOffset;
      state.total = page.total;
      if (state.moreButton && state.nextOffset >= state.total) {
        state.moreButton.remove();
        state.moreButton = null;
      }
      state.movies.push.apply(state.movies, additions);
      state.visibleLimit = state.movies.length;
      additions.forEach(function (recording) {
        rail.appendChild(createMovieCard(recording, state.backendId));
      });
      positionBeforeSeries();
      return true;
    }).catch(function () {
      // Preserve the visible rail and offset. A subsequent scroll can retry.
      return false;
    });
    state.loadingMore = load;
    load.then(function (result) {
      if (state.loadingMore !== load) return;
      state.loadingMore = null;
      if (result) scheduleMoviePrefetch();
    });
    return load;
  }

  function handleRailNearEnd(event) {
    const rail = event && event.detail && event.detail.rail;
    if (!railHasClass(rail, 'media-home-discovery-rail') ||
        !railHasClass(rail, 'recent-movies')) return false;
    return Boolean(loadMoreMovies());
  }

  function bindNearEnd() {
    if (state.nearEndBound || !doc || typeof doc.addEventListener !== 'function') return false;
    state.nearEndBound = true;
    doc.addEventListener(HOME_RAIL_NEAR_END_EVENT, handleRailNearEnd);
    return true;
  }

  function installPlacementObserver() {
    const target = host();
    if (!target || state.placementObserver || typeof global.MutationObserver !== 'function') return;
    state.placementObserver = new global.MutationObserver(function () {
      positionBeforeSeries();
    });
    state.placementObserver.observe(target, {childList: true});
  }

  function installModuleObserver() {
    if (!doc || state.moduleObserver || typeof global.MutationObserver !== 'function' ||
        typeof doc.querySelector !== 'function') return;
    const navigation = doc.querySelector('#module-nav');
    if (!navigation) return;
    state.moduleObserver = new global.MutationObserver(function (mutations) {
      const enteredHome = Array.prototype.some.call(mutations || [], function (mutation) {
        const target = mutation && mutation.target;
        return Boolean(
          target &&
          target.dataset &&
          target.dataset.module === 'overview' &&
          target.classList &&
          typeof target.classList.contains === 'function' &&
          target.classList.contains('active')
        );
      });
      if (enteredHome && typeof global.setTimeout === 'function') global.setTimeout(refreshForHome, 0);
    });
    state.moduleObserver.observe(navigation, {
      subtree: true,
      attributes: true,
      attributeFilter: ['class']
    });
  }

  function install() {
    if (!doc) return false;
    installPlacementObserver();
    installModuleObserver();
    bindNearEnd();
    const session = global.VdrSuiteBrowserSession;
    if (session && typeof session.subscribe === 'function') {
      session.subscribe(function (value) {
        if (value && value.authenticated) return;
        ++state.generation;
        state.movies = [];
        state.backendId = '';
        state.completedAt = 0;
        state.readFence = null;
        state.loadingBackendId = '';
        state.loadingPromise = null;
        state.loadingMore = null;
        state.prefetch = null;
        state.moreButton = null;
        state.nextOffset = state.total = 0;
        clear();
      });
    }
    if (typeof doc.addEventListener === 'function') {
      doc.addEventListener(HOME_RESUME_EVENT, refreshForResume);
    }
    if (browserSessionAuthenticated() &&
        backendSelectionReady() &&
        typeof global.setTimeout === 'function') {
      global.setTimeout(refresh, 0);
    }
    return true;
  }

  global.VdrSuiteHomeRecentMovies = Object.freeze({
    install: install,
    refresh: refresh,
    _test: Object.freeze({
      releaseYear: releaseYear,
      recentMovie: recentMovie,
      fetchMoviePage: fetchMoviePage,
      render: render,
      refreshForHome: refreshForHome,
      refreshForResume: refreshForResume,
      warmForBackend: warmForBackend,
      loadMoreMovies: loadMoreMovies,
      scheduleMoviePrefetch: scheduleMoviePrefetch,
      handleRailNearEnd: handleRailNearEnd,
      positionBeforeSeries: positionBeforeSeries,
      openRecording: openRecording
    })
  });

  if (doc) {
    if (doc.readyState === 'loading') doc.addEventListener('DOMContentLoaded', install, {once: true});
    else install();
  }
}(window));