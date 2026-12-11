(function (global) {
  'use strict';

  if (!global || global.VdrSuiteHomeRecordingDiscovery) return;

  const doc = global.document;
  const NEW_LIMIT = 12;
  const GENRE_LIMIT = 12;
  const RANDOM_GENRE_LIMIT = 12;
  const SERIES_PAGE_LIMIT = 100;
  const SERIES_TAIL_PAGE_CONCURRENCY = 2;
  const SERIES_METADATA_CONCURRENCY = 4;
  const SERIES_METADATA_TOTAL_CONCURRENCY = SERIES_METADATA_CONCURRENCY;
  const SERIES_WARM_TTL_MS = 60000;
  const FOLDER_LIMIT = 100;
  const HOME_RESUME_EVENT = 'vdr-suite:home-resume';
  const state = {
    generation: 0,
    loadedBackendId: '',
    observer: null,
    armed: false,
    refreshInFlight: null,
    seriesCompletionInFlight: null,
    seriesInvalidatedGeneration: -1,
    seriesProjection: [],
    seriesBackendId: '',
    seriesFolderSettledBackendId: '',
    seriesViewKey: '',
    seriesSeasonNumber: null,
    seriesWarmBackendId: '',
    seriesWarmCompletedAt: 0,
    folderProjection: {folders: [], rootRecordings: []},
    folderBackendId: '',
    randomGenreGeneration: -1,
    randomGenreId: '',
    randomFolderGeneration: -1,
    randomFolderPath: '',
    homeReadyBackendId: '',
    homeReadyGeneration: -1,
    homeReadyFence: null,
    seriesMetadataCache: null,

    seriesCoverBackendId: '',

    seriesCoverSettingsLoaded: false,

    seriesCoverOverrides: new Map(),

    seriesCoverSettingsInFlight: null
  };

  function text(value) {
    return value === undefined || value === null ? '' : String(value).trim();
  }

  function list(value, key) {
    if (Array.isArray(value)) return value;
    if (value && Array.isArray(value[key])) return value[key];
    if (value && Array.isArray(value.items)) return value.items;
    return [];
  }

  function platform() {
    return global.VdrSuitePlatform || null;
  }

  function clientApi() {
    const owner = platform();
    if (owner && typeof owner.getClientApi === 'function') {
      const client = owner.getClientApi();
      if (client) return client;
    }
    return global.VdrSuiteClientApi || null;
  }

  function canonicalBackendSelected() {
    const selected = doc && doc.querySelector
      ? doc.querySelector('#backends .backend-card.selected, #backends [aria-selected="true"]')
      : null;
    return Boolean(text(selected && selected.dataset && selected.dataset.backendId));
  }

  function selectedBackendId() {
    const owner = platform();
    if (owner && typeof owner.getSelectedBackendId === 'function') {
      return text(owner.getSelectedBackendId()) || 'default';
    }
    const selected = doc && doc.querySelector
      ? doc.querySelector('#backends .backend-card.selected, #backends [aria-selected="true"]')
      : null;
    return text(selected && selected.dataset && selected.dataset.backendId) || 'default';
  }

  function homeIsActive() {
    const owner = platform();
    if (owner && typeof owner.getSelectedModule === 'function') {
      return text(owner.getSelectedModule()) === 'overview';
    }
    const active = doc && doc.querySelector
      ? doc.querySelector('.module-tab.active[data-module="overview"]')
      : null;
    return Boolean(active);
  }

  function host() {
    return doc && doc.querySelector
      ? doc.querySelector('[data-home-zone="additional-sections"]')
      : null;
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

  function metadata(recording) {
    return recording && recording.metadata && typeof recording.metadata === 'object'
      ? recording.metadata
      : {};
  }

  function presentation(recording) {
    const value = metadata(recording).presentation;
    return value && typeof value === 'object' ? value : {};
  }

  function provider(recording) {
    const value = metadata(recording).provider;
    return value && typeof value === 'object' ? value : {};
  }

  function recordingId(recording) {
    return text(recording && (recording.recordingId || recording.id));
  }

  function recordingBackendId(recording, fallback) {
    return text(recording && recording.backendId) || text(fallback);
  }

  function recordingBackendNativeId(recording) {
    return text(recording && recording.backendNativeId);
  }

  function recordingPath(recording) {
    return text(recording && recording.path);
  }

  function hasPublicRecordingIdentity(recording) {
    return /^rec_[0-9a-f]{32}$/.test(recordingId(recording)) &&
      !recordingBackendNativeId(recording) && !recordingPath(recording);
  }

  function isPublicHomeRecording(recording) {
    return hasPublicRecordingIdentity(recording) &&
      typeof recording.recordedAt === 'string';
  }

  // Use the canonical public identity for on-demand Series detail reads.
  // Native IDs remain confined to the existing compatibility path.
  function seriesMetadataReadKey(recording) {
    return hasPublicRecordingIdentity(recording)
      ? recordingId(recording) : recordingBackendNativeId(recording);
  }

  function recordingTitle(recording) {
    if (isPublicHomeRecording(recording))
      return text(recording.cardMetadata && recording.cardMetadata.title) ||
        text(recording.title) || 'Aufnahme';
    return text(
      presentation(recording).title ||
      provider(recording).seriesTitle ||
      provider(recording).title ||
      (recording && recording.title)
    ) || 'Aufnahme';
  }

  function recordingSubtitle(recording) {
    if (isPublicHomeRecording(recording))
      return text(recording.cardMetadata && recording.cardMetadata.episodeName) ||
        text(recording.subtitle);
    return text(
      presentation(recording).subtitle ||
      provider(recording).episodeTitle
    );
  }

  function recordingPosterUrl(recording) {
    // A compact Series projection may omit recordedAt; timestamps are not
    // part of the opaque recording/artwork identity.
    if (hasPublicRecordingIdentity(recording)) {
      const artworkId = text(recording.preferredArtworkId);
      const backendId = recordingBackendId(recording);
      return /^[0-9a-f]{32}$/.test(artworkId) && backendId
        ? '/api/v1/recordings/' + recordingId(recording) + '/artwork/' + artworkId +
          '?backendId=' + encodeURIComponent(backendId) : '';
    }
    const meta = metadata(recording);
    const artwork = meta.artwork && typeof meta.artwork === 'object' ? meta.artwork : {};
    return text(presentation(recording).posterUrl || artwork.preferredUrl);
  }

  function recordingMetadataPosterUrl(value) {
    const helpers = global.VdrSuiteFrontendHelpers;
    if (!helpers || typeof helpers.recordingMetadataPosterUrl !== 'function') return '';
    return text(helpers.recordingMetadataPosterUrl(value));
  }

  function seriesCoverPublicImageUrl(value) {
    const url = text(value);

    if (!url) return '';

    // Legacy internal Recording-metadata artwork remains valid for
    // already persisted overrides.
    if (
      url.indexOf(
        '/api/vdr/recordings/metadata/image?'
      ) === 0
    ) {
      return url;
    }

    // The TMDB Series-cover workflow owns its own internal image
    // endpoint.  Accept only the backend-scoped relative route;
    // never an absolute/external URL.
    if (
      /^\/api\/backends\/[^/?#]+\/settings\/series-artwork\/image\?/
        .test(url)
    ) {
      return url;
    }

    return '';
  }

  function seriesCoverSettingsPath(backendId) {
    const id = text(backendId) || 'default';

    return '/api/backends/' +
      encodeURIComponent(id) +
      '/settings/series-artwork';
  }

  function setSeriesCoverSettingsSnapshot(snapshot, backendId) {
    const id = text(backendId) || 'default';
    const overrides = new Map();
    const entries = Array.isArray(snapshot && snapshot.coverOverrides)
      ? snapshot.coverOverrides
      : [];

    entries.forEach(function (entry) {
      const seriesKey = text(entry && entry.seriesKey);
      const posterUrl = seriesCoverPublicImageUrl(
        entry && entry.posterUrl
      );
      const revision = Math.max(
        0,
        Number(entry && entry.revision) || 0
      );

      if (!seriesKey || !posterUrl || revision <= 0) return;

      const override = {
        seriesKey: seriesKey,
        posterUrl: posterUrl,
        revision: revision
      };
      overrides.set(seriesKey, override);
      const publicGroupKey = text(entry && entry.publicGroupKey);
      if (/^sg1_[0-9a-f]{32}$/.test(publicGroupKey)) {
        overrides.set(publicGroupKey, override);
      }
    });

    state.seriesCoverBackendId = id;
    state.seriesCoverSettingsLoaded = true;
    state.seriesCoverOverrides = overrides;

    return overrides;
  }

  function seriesCoverOverride(series, backendId) {
    const id = text(backendId) || 'default';
    const key = text(series && series.key);

    if (!key ||
        state.seriesCoverBackendId !== id ||
        state.seriesCoverSettingsLoaded !== true ||
        !(state.seriesCoverOverrides instanceof Map)) {
      return null;
    }

    const direct = state.seriesCoverOverrides.get(key);
    if (direct) return direct;
    for (const member of (series.episodes || [])) {
      for (const alias of (member.recording && member.recording.seriesCoverGroupKeys || [])) {
        const match = state.seriesCoverOverrides.get(alias);
        if (match) return match;
      }
    }
    return null;
  }

  function seriesCoverPosterUrl(series, backendId) {
    const override = seriesCoverOverride(series, backendId);
    if (override && override.posterUrl) return text(override.posterUrl);

    // The compact public Series response also carries the existing selected
    // cover. It is not the episode's poster and never changes grouping.
    const key = text(series && series.key);
    let aliasUrl = '';
    for (const member of (series && series.episodes || [])) {
      const recording = member && member.recording;
      const cover = text(recording && recording.seriesCoverArtworkId);
      const group = text(recording && recording.seriesCoverGroupKey);
      if (!hasPublicRecordingIdentity(recording) ||
          recordingBackendId(recording) !== backendId ||
          !/^sc1_[0-9a-f]{32}$/.test(cover) ||
          !/^sg1_[0-9a-f]{32}$/.test(group)) continue;
      const url = '/api/v1/recordings/' + recordingId(recording) +
        '/artwork/' + cover + '?backendId=' + encodeURIComponent(backendId);
      if (group === key) return url;
      if (!aliasUrl && (recording.seriesCoverGroupKeys || []).includes(group))
        aliasUrl = url;
    }
    return aliasUrl || text(series && series.posterUrl);
  }

  function seriesCoverCandidateImageUrl(
    backendId,
    candidate
  ) {
    const id = text(backendId) || 'default';
    const externalNamespace =
      text(candidate && candidate.externalNamespace) || 'tv';
    const externalId =
      text(candidate && candidate.externalId);
    const posterReference =
      text(candidate && candidate.posterReference);

    if (!externalId ||
        !posterReference ||
        (externalNamespace !== 'tv' &&
         externalNamespace !== 'tv-season')) {
      return '';
    }

    return seriesCoverSettingsPath(id) +
      '/candidate-image?externalNamespace=' +
      encodeURIComponent(externalNamespace) +
      '&externalId=' +
      encodeURIComponent(externalId) +
      '&posterReference=' +
      encodeURIComponent(posterReference);
  }

  function searchSeriesCoverCandidates(
    backendId,
    query
  ) {
    const client = clientApi();
    const id = text(backendId) || 'default';
    const value = text(query).trim();

    if (!client ||
        typeof client.requestJson !== 'function') {
      return Promise.reject(
        new Error(
          'Client API ist nicht verfügbar.'
        )
      );
    }

    if (value.length < 2) {
      return Promise.reject(
        new Error(
          'Bitte mindestens zwei Zeichen eingeben.'
        )
      );
    }

    const path =
      '/api/v1/backends/' +
      encodeURIComponent(id) +
      '/recordings/metadata/search';

    return Promise.resolve(
      client.requestJson(
        path,
        seriesCoverMutationOptions({
          query: value,
          kind: 'series',
          limit: 12
        })
      )
    ).then(function (result) {
      return (
        Array.isArray(
          result && result.candidates
        )
          ? result.candidates
          : []
      ).filter(function (candidate) {
        return candidate &&
          candidate.providerId === 'tmdb' &&
          candidate.kind === 'series' &&
          text(candidate.externalNamespace) === 'tv' &&
          text(candidate.externalId) &&
          text(candidate.posterReference);
      });
    });
  }

  function loadSeriesCoverSeasons(
    backendId,
    seriesCandidate
  ) {
    const client = clientApi();
    const id = text(backendId) || 'default';
    const seriesExternalId =
      text(seriesCandidate && seriesCandidate.externalId);

    if (!client ||
        typeof client.requestJson !== 'function') {
      return Promise.reject(
        new Error('Client API ist nicht verfügbar.')
      );
    }

    if (text(seriesCandidate && seriesCandidate.providerId) !== 'tmdb' ||
        text(seriesCandidate && seriesCandidate.externalNamespace) !== 'tv' ||
        !seriesExternalId) {
      return Promise.reject(
        new Error('Dieser Serien-Treffer ist ungültig.')
      );
    }

    const path =
      '/api/v1/backends/' +
      encodeURIComponent(id) +
      '/recordings/metadata/seasons';

    return Promise.resolve(
      client.requestJson(
        path,
        seriesCoverMutationOptions({
          seriesExternalId: seriesExternalId,
          limit: 20
        })
      )
    ).then(function (result) {
      return (
        Array.isArray(result && result.candidates)
          ? result.candidates
          : []
      ).filter(function (candidate) {
        return candidate &&
          candidate.providerId === 'tmdb' &&
          candidate.kind === 'season' &&
          text(candidate.externalNamespace) === 'tv-season' &&
          text(candidate.parentExternalId) === seriesExternalId &&
          Number(candidate.seasonNumber) > 0 &&
          text(candidate.externalId) &&
          text(candidate.posterReference);
      });
    });
  }

  function seriesCoverMutationOptions(payload) {
    const session = global.VdrSuiteBrowserSession;
    const csrf = session &&
      typeof session.csrfHeaders === 'function'
      ? session.csrfHeaders()
      : {};

    return {
      method: 'POST',
      headers: Object.assign({
        'Content-Type': 'application/json'
      }, csrf && typeof csrf === 'object' ? csrf : {}),
      body: JSON.stringify(payload),
      cache: 'no-store',
      credentials: 'same-origin'
    };
  }

  function rerenderSeriesCoverPresentation(backendId) {
    refreshFolderSeries(backendId);
    const id = text(backendId) || 'default';

    if (state.seriesBackendId !== id ||
        !state.seriesProjection.length) {
      return false;
    }

    if (!state.seriesViewKey) {
      return renderSeriesRail(
        state.seriesProjection,
        id
      );
    }

    const series = state.seriesProjection.find(function (entry) {
      return entry.key === state.seriesViewKey;
    });

    if (!series) return false;

    const selectedSeason = state.seriesSeasonNumber === null
      ? null
      : series.seasons.find(function (season) {
        return season.number === state.seriesSeasonNumber;
      }) || null;

    const section = sectionFor('series');
    const view = section &&
      section.__vdrSuiteSeriesDetail;

    const metadataLoading = Boolean(
      view &&
      view.key === series.key &&
      view.backendId === id &&
      view.metadataLoading === true
    );

    return renderSeriesDetail(
      series,
      metadataLoading ? null : selectedSeason,
      id,
      metadataLoading
        ? {metadataLoading: true}
        : null
    );
  }

  function loadSeriesCoverSettings(
    client,
    backendId,
    generation
  ) {
    const id = text(backendId) || 'default';

    if (!client ||
        typeof client.requestJson !== 'function') {
      return Promise.resolve(false);
    }

    if (state.seriesCoverBackendId === id &&
        state.seriesCoverSettingsLoaded === true) {
      return Promise.resolve(true);
    }

    const existing = state.seriesCoverSettingsInFlight;

    if (existing &&
        existing.backendId === id &&
        existing.generation === generation) {
      return existing.promise;
    }

    const request = {
      backendId: id,
      generation: generation,
      promise: null
    };

    request.promise = Promise.resolve(
      client.requestJson(
        seriesCoverSettingsPath(id),
        {
          cache: 'no-store',
          credentials: 'same-origin'
        }
      )
    ).then(function (snapshot) {
      if (!current(generation, id)) return false;

      setSeriesCoverSettingsSnapshot(snapshot, id);
      rerenderSeriesCoverPresentation(id);

      return true;
    }).catch(function () {
      return false;
    }).finally(function () {
      if (state.seriesCoverSettingsInFlight === request) {
        state.seriesCoverSettingsInFlight = null;
      }
    });

    state.seriesCoverSettingsInFlight = request;

    return request.promise;
  }

  function seriesCoverStorageKey(series, backendId) {
    const override = seriesCoverOverride(series, backendId);
    return text(override && override.seriesKey) || text(series && series.key);
  }

  function updateSeriesCoverOverride(
    series,
    backendId,
    candidate
  ) {
    const client = clientApi();
    const id = text(backendId) || 'default';
    // Updating or clearing an already assigned cover keeps its original
    // storage key, even if the current Series uses the public group alias.
    const seriesKey = seriesCoverStorageKey(series, id);
    const displayKey = text(series && series.key);

    if (!client ||
        typeof client.requestJson !== 'function') {
      return Promise.reject(
        new Error(
          'Client API ist nicht verfügbar.'
        )
      );
    }

    if (!seriesKey) {
      return Promise.reject(
        new Error(
          'Die Serie besitzt keine stabile Identität.'
        )
      );
    }

    const selected =
      candidate &&
      typeof candidate === 'object'
        ? candidate
        : null;

    const payload = {
      backendId: id,
      operation: selected
        ? 'set-series-cover-tmdb'
        : 'clear-series-cover',
      seriesKey: seriesKey,
      operationId:
        'home-series-cover-' +
        String(Date.now())
    };

    if (selected) {
      const externalNamespace =
        text(selected.externalNamespace);

      if (text(selected.providerId) !== 'tmdb' ||
          (externalNamespace !== 'tv' &&
           externalNamespace !== 'tv-season') ||
          !text(selected.externalId) ||
          !text(selected.posterReference)) {
        return Promise.reject(
          new Error(
            'Dieser Seriencover-Treffer ist ungültig.'
          )
        );
      }

      payload.providerId = 'tmdb';
      payload.externalNamespace =
        externalNamespace;
      payload.externalId =
        text(selected.externalId);
      payload.posterReference =
        text(selected.posterReference);
    }

    return Promise.resolve(
      client.requestJson(
        seriesCoverSettingsPath(id),
        seriesCoverMutationOptions(payload)
      )
    ).then(function (snapshot) {
      setSeriesCoverSettingsSnapshot(
        snapshot,
        id
      );

      if (!selected) {
        // The successful settings mutation is newer than the previously
        // fetched member cards. Do not redisplay their now-cleared cover.
        for (const entry of [series].concat(state.seriesProjection)) {
          if (!entry || entry.key !== displayKey) continue;
          for (const member of (entry.episodes || [])) {
            const recording = member.recording;
            if (recording && recordingBackendId(recording) === id) {
              delete recording.seriesCoverArtworkId;
              delete recording.seriesCoverGroupKey;
            }
          }
        }
      }
      rerenderSeriesCoverPresentation(id);
      // Only the episodes belonging to this Series need a Home tile update.
      const target = host();
      const section = target && target.querySelector
        ? target.querySelector('[data-home-discovery-rail="newly-recorded"]')
        : null;
      const rail = directChildWithClass(section, 'media-home-discovery-rail');
      Array.from(rail && rail.children || []).forEach(function (card) {
        const recording = card && card.__vdrSuiteRecording;
        if (!recording || recordingBackendId(recording, id) !== id) return;
        const rich = card.__vdrSuiteRichMetadata || null;
        const before = seriesMemberProjection(recording, null, id);
        const enriched = seriesMemberProjection(recording, rich, id);
        const cover = isPublicHomeRecording(recording) ? publicNewlyCover(recording, id) : null;
        if ([before.seriesKey, enriched.seriesKey].concat(recording.seriesCoverGroupKeys || []).some(key =>
            key === seriesKey || key === displayKey) || (cover && cover.seriesKey === seriesKey))
          updateNewlyRecordedTile(recording, id, rich);
      });

      return snapshot;
    });
  }

  function publicNewlyCover(recording, backendId) {
    const aliases = Array.isArray(recording && recording.seriesCoverGroupKeys)
      ? recording.seriesCoverGroupKeys : [];
    const grouping = recording && recording.seriesGrouping;
    const keys = aliases.concat(text(grouping && grouping.groupKey));
    for (const key of keys) {
      if (!/^sg1_[0-9a-f]{32}$/.test(key)) continue;
      const cover = seriesCoverOverride({key: key}, backendId);
      if (cover) return cover;
    }
    return null;
  }

  function recordingMetadataProjection(recording, richMetadata, backendId, useSeriesCover) {
    const rich = richMetadata && richMetadata.available === true ? richMetadata : {};
    const richTitle = text(rich.title);
    const recordingPath = text(recording && recording.path);
    const baseTitle = recordingTitle(recording);
    const publicRecording = isPublicHomeRecording(recording);
    const fallbackTitle = !publicRecording && baseTitle.indexOf('/') >= 0
      ? episodeLeafTitle(recording)
      : baseTitle;
    const richTitleIsPath = Boolean(
      !publicRecording && richTitle &&
      (richTitle === recordingPath || richTitle.indexOf('/') >= 0)
    );
    const projectedTitle = richTitle && !richTitleIsPath
      ? richTitle
      : fallbackTitle;
    const nativePoster = recordingMetadataPosterUrl(rich);
    let posterUrl = nativePoster || recordingPosterUrl(recording);
    if (useSeriesCover === true) {
      // The Recording read and the later native-metadata read can yield
      // different grouping keys (e.g. an embedded manual episode uses the
      // folder key, while enriched provider metadata uses the provider key).
      // Never discard an already saved Series cover merely because native
      // metadata arrived after the first visible Home render.
      const initialMember = seriesMemberProjection(recording, null, backendId);
      const enrichedMember = seriesMemberProjection(recording, rich, backendId);
      const override = publicRecording ? publicNewlyCover(recording, backendId) :
        seriesCoverOverride({key: initialMember.seriesKey}, backendId) ||
        seriesCoverOverride({key: enrichedMember.seriesKey}, backendId);
      // A persisted Series cover is the explicit presentation choice for
      // Home Series episodes. A later native (including manually assigned)
      // Recording poster must not undo that choice. Without a Series cover,
      // keep the existing Recording-specific manual/native priority.
      if (override && override.posterUrl)
        posterUrl = override.posterUrl;
    }
    return {
      title: projectedTitle,
      subtitle: text(rich.episodeName) || recordingSubtitle(recording),
      posterUrl: posterUrl
    };
  }

  function canonicalRecordings(payload, backendId) {
    return list(payload, 'recordings').filter(function (recording) {
      const id = recordingId(recording);
      const itemBackend = recordingBackendId(recording, backendId);
      return Boolean(id && itemBackend && itemBackend === backendId);
    });
  }

  function canonicalGenres(payload) {
    return list(payload, 'genres').filter(function (entry) {
      return Boolean(entry && text(entry.id) && Number(entry.count || 0) > 0);
    });
  }

  function canonicalFolders(payload) {
    return list(payload, 'folders').filter(function (entry) {
      return Boolean(entry && text(entry.path || entry.folderPath || entry.folderId || entry.name));
    });
  }

  function embeddedLeafRecording(entry, backendId) {
    if (!entry || entry.singleRecordingLeaf !== true) return null;
    const recording = entry.singleRecording;
    if (!recording || typeof recording !== 'object') return null;
    if (!recordingId(recording) || recordingBackendId(recording, backendId) !== backendId) return null;
    return recording;
  }

  function uniqueCanonicalRecordings(recordings, backendId) {
    const seen = new Set();
    return (recordings || []).filter(function (recording) {
      const id = recordingId(recording);
      const scopedBackend = recordingBackendId(recording, backendId);
      if (!id || !scopedBackend || scopedBackend !== backendId) return false;
      const key = scopedBackend + '\n' + id;
      if (seen.has(key)) return false;
      seen.add(key);
      return true;
    });
  }

  function projectRootFolderPayload(payload, backendId) {
    const folders = [];
    const rootRecordings = canonicalRecordings(payload, backendId).slice();
    canonicalFolders(payload).forEach(function (entry) {
      const embedded = embeddedLeafRecording(entry, backendId);
      if (embedded) rootRecordings.push(embedded);
      else folders.push(entry);
    });
    return {
      folders: folders,
      rootRecordings: uniqueCanonicalRecordings(rootRecordings, backendId)
    };
  }

  function genreLabel(entry) {
    return text(entry && (entry.label || entry.labelDe || entry.id)) || 'Genre';
  }

  function selectRandomGenre(entries, generation, randomValue) {
    const available = (entries || []).filter(function (entry) {
      return Boolean(entry && text(entry.id) && Number(entry.count || 0) > 0);
    });
    if (!available.length) {
      state.randomGenreGeneration = generation;
      state.randomGenreId = '';
      return null;
    }
    if (state.randomGenreId) {
      const existing = available.find(function (entry) {
        return text(entry.id) === state.randomGenreId;
      });
      if (existing) {
        state.randomGenreGeneration = generation;
        return existing;
      }
    }
    const raw = Number(randomValue);
    const bounded = Number.isFinite(raw)
      ? Math.max(0, Math.min(raw, 0.999999999999))
      : 0;
    const selected = available[Math.floor(bounded * available.length)] || available[0];
    state.randomGenreGeneration = generation;
    state.randomGenreId = text(selected.id);
    return selected;
  }

  function folderEntryCount(entry) {
    const candidates = [
      entry && entry.totalCount,
      entry && entry.count,
      entry && entry.recordingCount
    ];
    for (let index = 0; index < candidates.length; index += 1) {
      const value = Number(candidates[index]);
      if (Number.isFinite(value) && value > 0) return Math.floor(value);
    }
    return 0;
  }

  function selectRandomFolder(entries, generation, randomValue) {
    const available = (entries || []).filter(function (entry) {
      return Boolean(
        entry &&
        text(entry.path || entry.folderPath || entry.folderId || entry.name) &&
        folderEntryCount(entry) > 0
      );
    });
    if (!available.length) {
      state.randomFolderGeneration = generation;
      state.randomFolderPath = '';
      return null;
    }
    if (state.randomFolderPath) {
      const existing = available.find(function (entry) {
        return text(entry.path || entry.folderPath || entry.folderId || entry.name) === state.randomFolderPath;
      });
      if (existing) {
        state.randomFolderGeneration = generation;
        return existing;
      }
    }
    const raw = Number(randomValue);
    const bounded = Number.isFinite(raw)
      ? Math.max(0, Math.min(raw, 0.999999999999))
      : 0;
    const selected = available[Math.floor(bounded * available.length)] || available[0];
    state.randomFolderGeneration = generation;
    state.randomFolderPath = text(selected.path || selected.folderPath || selected.folderId || selected.name);
    return selected;
  }

  function pageTotal(payload, fallback) {
    const raw = payload && payload.total !== undefined
      ? payload.total
      : payload && payload.totalCount;
    const value = Number(raw);
    return Number.isFinite(value) && value >= 0
      ? Math.floor(value)
      : Number(fallback || 0);
  }

  function pageHasMore(payload, nextOffset, total) {
    if (payload && typeof payload.hasMore === 'boolean') {
      return payload.hasMore;
    }
    return nextOffset < total;
  }

  function folderRecordingTotal(payload, fallback) {
    const value = Number(payload && payload.recordingCount);
    return Number.isFinite(value) && value >= 0
      ? Math.floor(value)
      : Number(fallback || 0);
  }

  function sectionFor(key) {
    const target = host();
    if (!target) return null;
    let section = target.querySelector
      ? target.querySelector('[data-home-discovery-rail="' + key + '"]')
      : null;
    if (!section) {
      section = doc.createElement('section');
      section.className = 'media-home-discovery';
      section.setAttribute('data-home-discovery-rail', key);
      target.appendChild(section);
    }
    return section;
  }

  // PWA.15.7: retain only *loaded* card/image DOM from the rotating Home
  // genre rail. Reusing the exact img node avoids a new src assignment and
  // placeholder flash when a previously visited genre returns.
  const randomGenreCardReuse = new Map();
  const RANDOM_GENRE_REUSE_LIMIT = 48;
  let randomGenreReuseBackend = '';

  function clearRandomGenreCardReuse() {
    randomGenreCardReuse.clear();
    randomGenreReuseBackend = '';
  }

  function rememberRandomGenreCards(section, backendId) {
    const backend = text(backendId) || selectedBackendId();
    if (randomGenreReuseBackend !== backend) {
      randomGenreCardReuse.clear();
      randomGenreReuseBackend = backend;
    }
    const rail = directChildWithClass(section, 'media-home-discovery-rail');
    if (!rail) return;
    Array.from(rail.children || []).forEach(function (card) {
      const id = text(card && card.dataset && card.dataset.recordingId);
      const scoped = text(card && card.dataset && card.dataset.backendId);
      if (!id || scoped !== backend) return;
      const artwork = directChildWithClass(card, 'media-home-discovery-artwork');
      const image = artwork && Array.from(artwork.children || []).find(function (child) {
        return child && child.tagName === 'IMG';
      });
      // Failed or still-pending images may be retried by the normal renderer.
      if (!image || image.complete !== true || image.naturalWidth <= 0) return;
      const identity = scoped + '\u001f' + id;
      randomGenreCardReuse.delete(identity);
      randomGenreCardReuse.set(identity, card);
      if (randomGenreCardReuse.size > RANDOM_GENRE_REUSE_LIMIT) {
        randomGenreCardReuse.delete(randomGenreCardReuse.keys().next().value);
      }
    });
  }

  function clearRail(key) {
    const target = host();
    const section = target && target.querySelector
      ? target.querySelector('[data-home-discovery-rail="' + key + '"]')
      : null;
    if (section && typeof section.remove === 'function') section.remove();
  }

  function hasVisibleRail(key) {
    const target = host();
    const section = target && target.querySelector
      ? target.querySelector('[data-home-discovery-rail="' + key + '"]')
      : null;
    if (!section) return false;
    if (section.children && section.children.length > 0) return true;
    if (section.childNodes && section.childNodes.length > 0) return true;
    return false;
  }

  function renderState(key, title, message, error) {
    const section = sectionFor(key);
    if (!section) return false;
    if (key === 'random-genre') {
      if (error) clearRandomGenreCardReuse();
      else rememberRandomGenreCards(section, selectedBackendId());
    }
    section.replaceChildren();
    const heading = doc.createElement('div');
    heading.className = 'media-home-section-heading';
    const name = doc.createElement('h3');
    name.textContent = title;
    heading.appendChild(name);
    section.appendChild(heading);
    const status = doc.createElement('div');
    status.className = 'media-home-discovery-state' + (error ? ' error' : '');
    status.textContent = message;
    section.appendChild(status);
    return true;
  }


  // PWA.15.11: one request-time coordinator for viewport demand and a
  // direction-aware, bounded lookahead. The existing Home scroll owner calls
  // prioritizeInlineRailArtwork; no second scroll observer or fetch path.
  const pendingArtworkPriority = new Set();
  const pendingArtworkRails = new Set();
  const activeArtworkPrefetch = new Set();
  const railArtworkMotion = new WeakMap();
  let artworkPriorityFrame = false;
  let artworkDemandMicrotask = false;

  function artworkRail(image) {
    return typeof image.closest === 'function'
      ? image.closest('.media-home-discovery-rail') || image.closest('.media-home-continue-rail') : null;
  }

  function artworkBounds(rail) {
    const viewport = {left: 0, top: 0, right: global.innerWidth, bottom: global.innerHeight};
    if (!rail || typeof rail.getBoundingClientRect !== 'function') return viewport;
    const r = rail.getBoundingClientRect();
    return {left: Math.max(0, r.left), top: Math.max(0, r.top),
      right: Math.min(viewport.right, r.right), bottom: Math.min(viewport.bottom, r.bottom)};
  }

  function artworkDistance(image, bounds) {
    if (!image.isConnected || (image.complete && !image.__vdrSuiteDeferredArtworkUrl) ||
        typeof image.getBoundingClientRect !== 'function' ||
        bounds.right <= bounds.left || bounds.bottom <= bounds.top) return Infinity;
    const r = image.getBoundingClientRect();
    if (r.width <= 0 || r.height <= 0 || r.bottom <= bounds.top || r.top >= bounds.bottom) return Infinity;
    if (r.right > bounds.left && r.left < bounds.right) return 0;
    return Math.max(bounds.left - r.right, r.left - bounds.right, 1);
  }

  function motionForRail(rail) {
    const position = Number(rail.scrollLeft) || 0;
    const now = global.performance && typeof global.performance.now === 'function'
      ? global.performance.now() : null;
    let motion = railArtworkMotion.get(rail);
    if (!motion) {
      motion = {position: position, direction: 1, moved: false, fast: false, sampledAt: now};
      railArtworkMotion.set(rail, motion);
    } else if (position !== motion.position) {
      const delta = position - motion.position;
      const elapsed = Number.isFinite(now) && Number.isFinite(motion.sampledAt)
        ? now - motion.sampledAt : 0;
      motion.direction = delta > 0 ? 1 : -1;
      // Smooth touchpad/swipe motion advances only a few pixels per frame.
      // Detect its speed as well as large single-frame scroll jumps.
      motion.fast = Math.abs(delta) >= Math.max(120, (Number(rail.clientWidth) || 400) / 2) ||
        (elapsed > 0 && elapsed <= 250 && Math.abs(delta) / elapsed >= 1);
      motion.moved = true;
      motion.position = position;
      motion.sampledAt = now;
    } else if (motion.fast && Number.isFinite(now) && Number.isFinite(motion.sampledAt) &&
               now - motion.sampledAt > 250) {
      // PWA.15.21 compatible: after a swipe stops, the extended lookahead
      // decays on the next existing coordinator run; never start a new timer.
      motion.fast = false;
    }
    return motion;
  }

  function startDeferredArtwork(image, priority) {
    const pending = image && image.__vdrSuiteDeferredArtworkUrl;
    if (!pending) return false; // A src already started is never assigned twice.
    if (deferredArtworkObserver) deferredArtworkObserver.unobserve(image);
    image.fetchPriority = priority;
    image.loading = 'eager';
    image.__vdrSuiteDeferredArtworkUrl = '';
    image.src = pending;
    return true;
  }

  function armArtworkPriority() {
    if (artworkPriorityFrame || typeof global.requestAnimationFrame !== 'function') return;
    artworkPriorityFrame = true;
    global.requestAnimationFrame(function () {
      artworkPriorityFrame = false;
      artworkDemandMicrotask = false;
      const images = Array.from(pendingArtworkPriority);
      const rails = Array.from(pendingArtworkRails);
      pendingArtworkPriority.clear();
      pendingArtworkRails.clear();
      for (const image of activeArtworkPrefetch) {
        if (!image.isConnected || image.complete) activeArtworkPrefetch.delete(image);
      }
      const visible = new Set(), candidates = [], handled = new Set();
      let userScrolled = false;
      for (const rail of rails) {
        if (!rail.isConnected || typeof rail.querySelectorAll !== 'function') continue;
        const bounds = artworkBounds(rail);
        const width = Math.max(0, bounds.right - bounds.left);
        const motion = motionForRail(rail);
        userScrolled = userScrolled || motion.moved;
        // Normal swipes stay about 1.5 rail widths ahead; a rapid swipe
        // extends to two, with only a short trailing window on reversal.
        // Preserve cold-Home restraint; warm farther ahead only after real
        // movement, with the strongest lookahead during a fast swipe.
        const ahead = Math.min(2000, width * (motion.fast ? 3 : motion.moved ? 2 : 1.5));
        const behind = Math.min(400, width * 0.35);
        for (const image of rail.querySelectorAll('img')) {
          handled.add(image);
          const distance = artworkDistance(image, bounds);
          if (distance === 0) { visible.add(image); continue; }
          if (!Number.isFinite(distance) || distance > ahead) continue;
          const rect = image.getBoundingClientRect();
          const side = rect.left >= bounds.right ? 1 : -1;
          const forward = side === motion.direction;
          if (distance <= (forward ? ahead : behind) && image.loading === 'lazy')
            candidates.push({image: image, distance: distance, forward: forward});
        }
      }
      for (const image of images) {
        if (handled.has(image)) continue;
        const rail = artworkRail(image);
        if (artworkDistance(image, artworkBounds(rail)) === 0) visible.add(image);
      }
      // A prefetched poster that scrolls into view is now viewport demand.
      // Free its speculative slot even if the original request is pending.
      for (const image of visible) activeArtworkPrefetch.delete(image);
      let high = 12;
      for (const image of visible) {
        if (high <= 0) break;
        image.fetchPriority = 'high';
        image.loading = 'eager';
        startDeferredArtwork(image, 'high');
        high--;
      }
      // Keep cold Home first-screen traffic isolated. During a real scroll,
      // however, waiting for unrelated visible covers causes gray tiles.
      const visiblePending = Array.from(visible).some(function (image) {
        return image.complete === false || Boolean(image.__vdrSuiteDeferredArtworkUrl);
      });
      if (visiblePending && !userScrolled) return;
      const net = global.navigator && global.navigator.connection;
      if ((doc && doc.hidden) || (global.navigator && global.navigator.onLine === false) ||
          (net && (net.saveData || ['slow-2g', '2g'].includes(net.effectiveType)))) return;
      let budget = Math.min(4, Math.max(0, 6 - activeArtworkPrefetch.size));
      // PWA.15.21 compatible: prioritize a nearby clipped rail image
      // before farther directional speculation, without adding requests.
      // The PWA.15.18 IntersectionObserver queue remains excluded.
      candidates.sort(function (a,b) {
        return Number(a.distance > 120) - Number(b.distance > 120) ||
          Number(b.forward) - Number(a.forward) || a.distance - b.distance;
      });
      for (const item of candidates) {
        if (budget <= 0) break;
        const image = item.image;
        if (image.loading !== 'lazy') continue;
        // Existing src/requests must not be restarted.
        if (image.src && !image.__vdrSuiteDeferredArtworkUrl) continue;
        image.fetchPriority = 'low';
        image.loading = 'eager';
        if (image.__vdrSuiteDeferredArtworkUrl) {
          if (global.performance && typeof global.performance.now === 'function') {
            image.__vdrSuiteArtworkPrefetchStartedAt = global.performance.now();
            image.__vdrSuiteArtworkPrefetchDirection = item.forward ? 'forward' : 'reverse';
          }
          if (startDeferredArtwork(image, 'low')) activeArtworkPrefetch.add(image);
        }
        budget--;
      }
    });
  }

  function prioritizeVisibleArtwork(image) {
    if (typeof global.requestAnimationFrame !== 'function' || !image ||
        typeof image.getBoundingClientRect !== 'function') return;
    pendingArtworkPriority.add(image);
    // New cards are created detached and mounted synchronously by their rail
    // owner. Start real viewport demand after that DOM batch, before the next
    // frame/IO delivery. Reuse the same pending set, never prefetch here.
    if (image.__vdrSuiteDeferredArtworkUrl && !artworkDemandMicrotask &&
        typeof global.queueMicrotask === 'function') {
      artworkDemandMicrotask = true;
      global.queueMicrotask(function () {
        if (doc && doc.hidden) return;
        const boundsByRail = new Map(), visible = [];
        for (const pending of pendingArtworkPriority) {
          if (!pending.__vdrSuiteDeferredArtworkUrl || !pending.isConnected) continue;
          const rail = artworkRail(pending);
          if (!boundsByRail.has(rail)) boundsByRail.set(rail, artworkBounds(rail));
          const bounds = boundsByRail.get(rail);
          if (artworkDistance(pending, bounds) === 0) visible.push(pending);
          if (visible.length === 12) break;
        }
        // Separate geometry reads from src writes; no layout per image write.
        visible.forEach(pending => startDeferredArtwork(pending, 'high'));
      });
    }
    armArtworkPriority();
  }

  function prioritizeInlineRailArtwork(rail) {
    if (!rail || typeof global.requestAnimationFrame !== 'function') return;
    pendingArtworkRails.add(rail);
    armArtworkPriority();
  }

  // Native loading="lazy" alone can request horizontally clipped covers
  // long before the user scrolls their rail. Leave the URL unassigned until
  // intersection with the real viewport/scroll-ancestor clipping. This is
  // presentation-only: authorization and cache partitioning stay in the
  // existing API and Service Worker. Unsupported observers use native loading.
  let deferredArtworkObserver = null;
  function deferredArtworkDistance(image) {
    // IO includes a 120px lookahead. Measure the real clipped viewport
    // rather than treating near-viewport or horizontally hidden cards as
    // visible/high-priority requests.
    if (!image.isConnected) return Infinity;
    const rail = artworkRail(image);
    const bounds = artworkBounds(rail);
    const r = image.getBoundingClientRect();
    if (!Number.isFinite(bounds.right) || !Number.isFinite(bounds.bottom) ||
        !Number.isFinite(r.left) || !Number.isFinite(r.right) ||
        !Number.isFinite(r.top) || !Number.isFinite(r.bottom) ||
        bounds.right <= bounds.left || bounds.bottom <= bounds.top) return Infinity;
    return Math.max(0, bounds.left - r.right, r.left - bounds.right,
      bounds.top - r.bottom, r.top - bounds.bottom);
  }

  function deferHomeArtworkImage(image, url) {
    if (!image || !url) return image;
    if (typeof global.IntersectionObserver !== 'function' ||
        typeof image.getBoundingClientRect !== 'function') {
      image.src = url;
      return image;
    }
    if (!deferredArtworkObserver) {
      deferredArtworkObserver = new global.IntersectionObserver(function (entries) {
        // fetchPriority must be set BEFORE src: rAF promotion after assigning
        // src cannot reliably reprioritize a cold request already in flight.
        // Process actual viewport demand before the 120px lookahead, even if
        // IntersectionObserver reports the adjacent entries first.
        const demands = entries.filter(function (entry) {
          return entry.isIntersecting && entry.target &&
            entry.target.__vdrSuiteDeferredArtworkUrl;
        }).map(function (entry) {
          return {image: entry.target, distance: deferredArtworkDistance(entry.target)};
        }).sort(function (a, b) { return a.distance - b.distance; });
        let visiblePromotions = 12;
        demands.forEach(function (demand) {
          const target = demand.image;
          deferredArtworkObserver.unobserve(target);
          const pending = target.__vdrSuiteDeferredArtworkUrl;
          if (!pending) return;
          if (demand.distance === 0 && visiblePromotions > 0) {
            target.fetchPriority = 'high';
            target.loading = 'eager';
            visiblePromotions--;
          } else if (Number.isFinite(demand.distance) && demand.distance > 0) {
            target.fetchPriority = 'low';
          }
          target.__vdrSuiteDeferredArtworkUrl = '';
          target.src = pending;
          prioritizeVisibleArtwork(target);
        });
      }, {rootMargin: '120px 0px'});
    }
    image.__vdrSuiteDeferredArtworkUrl = url;
    deferredArtworkObserver.observe(image);
    // Re-arm bounded adjacent warmup when a visible image actually finishes.
    // PWA.15.10 suspended prefetch during visible loads, but did not resume
    // it until another rail interaction. Use the existing rail/rAF owner,
    // without polling or new background HTTP work.
    if (typeof image.addEventListener === 'function') {
      const resumeRailWarmup = function () {
        activeArtworkPrefetch.delete(image);
        const rail = artworkRail(image);
        if (rail) prioritizeInlineRailArtwork(rail);
      };
      image.addEventListener('load', resumeRailWarmup, {once: true});
      image.addEventListener('error', resumeRailWarmup, {once: true});
    }
    // Every Home renderer, including history, folder and cache previews,
    // enters the same visible-demand coordinator.
    if (typeof global.queueMicrotask === 'function') prioritizeVisibleArtwork(image);
    return image;
  }

  // Reuse an already loaded native image, not a second cache or URL lookup.
  // Only an authorized preview's exact live card/URL can be adopted.
  function reuseHomePreviewArtwork(previewRail, liveRail, items, keyForCard) {
    if (!previewRail || !liveRail || typeof keyForCard !== 'function') return;
    const previewCards = Array.from(previewRail.children || []);
    const byId = new Map(items.map((item, index) => [item.id, previewCards[index]]));
    for (const card of Array.from(liveRail.children || [])) {
      const key = keyForCard(card);
      const old = byId.get(key);
      if (!old || typeof old.querySelector !== 'function' ||
          typeof card.querySelector !== 'function') continue;
      const source = old.querySelector('img'), target = card.querySelector('img');
      const pending = target && target.__vdrSuiteDeferredArtworkUrl;
      const parent = target && target.parentNode;
      if (!source || !pending || source.complete !== true || !(source.naturalWidth > 0) ||
          typeof source.getAttribute !== 'function' || source.getAttribute('src') !== pending ||
          !source.__vdrSuiteHomePreviewError || typeof source.removeEventListener !== 'function' ||
          !parent || typeof parent.replaceChild !== 'function') continue;
      // The live renderer still owns its fallback. Cancel only its unstarted
      // request, and restore that very image if the adopted native image fails.
      parent.replaceChild(source, target);
      if (deferredArtworkObserver) deferredArtworkObserver.unobserve(target);
      pendingArtworkPriority.delete(target);
      target.__vdrSuiteDeferredArtworkUrl = '';
      source.removeEventListener('error', source.__vdrSuiteHomePreviewError);
      delete source.__vdrSuiteHomePreviewError;
      source.alt = target.alt;
      source.addEventListener('error', function () {
        if (source.parentNode !== parent) return;
        parent.replaceChild(target, source);
        target.__vdrSuiteDeferredArtworkUrl = pending;
        if (deferredArtworkObserver) deferredArtworkObserver.observe(target);
        prioritizeVisibleArtwork(target);
      }, {once:true});
      byId.delete(key);
    }
  }

  function createPosterArtwork(title, url, fallbackText) {
    const artwork = doc.createElement('div');
    artwork.className = 'media-home-discovery-artwork';
    // Visual-only fallback: do not alter deferred image scheduling or URL.
    function showNoArtwork() {
      artwork.className = 'media-home-discovery-artwork no-artwork';
      artwork.textContent = 'No Artwork';
    }
    const resolved = text(url);
    if (!resolved) {
      showNoArtwork();
      return artwork;
    }
    const image = doc.createElement('img');
    image.alt = 'Poster zu ' + text(title);
    image.loading = 'lazy';
    image.decoding = 'async';
    const preview = homePreview(resolved);
    const helpers = global.VdrSuiteFrontendHelpers;
    let original = helpers && typeof helpers.publicRecordingOriginalArtworkUrl === 'function'
      ? helpers.publicRecordingOriginalArtworkUrl(preview) : '';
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
    deferHomeArtworkImage(image, publicPath(preview));
    artwork.appendChild(image);
    prioritizeVisibleArtwork(image);
    return artwork;
  }

  function createArtwork(recording) {
    return createPosterArtwork(
      recordingTitle(recording),
      recordingPosterUrl(recording),
      recordingTitle(recording).slice(0, 1).toUpperCase()
    );
  }

  function releasePreview(reason) {
    const preview = global.VdrSuiteHomeLivePreview;
    if (preview && typeof preview.cancel === 'function') {
      preview.cancel(reason || 'Recording Discovery geöffnet');
    }
  }

  function ensureRecordings2() {
    if (global.VdrSuiteRecordings2 &&
        typeof global.VdrSuiteRecordings2.openRecording === 'function' &&
        typeof global.VdrSuiteRecordings2.openFolder === 'function') {
      return Promise.resolve(true);
    }
    const runtimes = global.VdrSuiteDeferredFrontendRuntimes;
    if (!runtimes || typeof runtimes.loadRecordings2 !== 'function') {
      return Promise.resolve(false);
    }
    return Promise.resolve(runtimes.loadRecordings2()).then(function () {
      return Boolean(global.VdrSuiteRecordings2);
    }).catch(function () {
      return false;
    });
  }

  function ensureGenres() {
    const runtimes = global.VdrSuiteDeferredFrontendRuntimes;
    if (global.VdrSuiteGenres &&
        typeof global.VdrSuiteGenres.openRecordingGenre === 'function') {
      return Promise.resolve(true);
    }
    if (!runtimes || typeof runtimes.loadGenres !== 'function') {
      return Promise.resolve(false);
    }
    return Promise.resolve(runtimes.loadGenres()).then(function () {
      return Boolean(global.VdrSuiteGenres &&
        typeof global.VdrSuiteGenres.openRecordingGenre === 'function');
    }).catch(function () {
      return false;
    });
  }

  function selectShellModule(moduleName) {
    if (text(moduleName) !== 'overview') invalidateSeriesForHomeExit(state.generation);
    if (typeof global.selectModule !== 'function') return false;
    global.selectModule(moduleName);
    return true;
  }

  function returnHome() {
    selectShellModule('overview');
    if (typeof global.setTimeout === 'function') global.setTimeout(refreshForHome, 0);
  }

  let publicDetailRequest = 0;

  function openRecording(recording, backendId, options) {
    const id = recordingId(recording);
    if (!id) return Promise.resolve(false);
    const scopedBackend = recordingBackendId(recording, backendId);
    if (!scopedBackend) return Promise.resolve(false);
    const config = options && typeof options === 'object' ? options : {};
    const request = ++publicDetailRequest;
    const generation = state.generation;
    const publicRecording = isPublicHomeRecording(recording);

    function openResolved() {
      releasePreview('Recording Discovery Aufnahme geöffnet');
      return ensureRecordings2().then(function (ready) {
        if (publicRecording &&
            (request !== publicDetailRequest || !current(generation, scopedBackend))) return false;
        if (!ready || !selectShellModule('recordings2')) return false;
        global.VdrSuiteRecordings2.openRecording(recording, {
          backendId: scopedBackend,
          backLabel: config.backLabel || '← Zurück zu Home',
          onClose: typeof config.onClose === 'function' ? config.onClose : returnHome
        });
        return true;
      });
    }

    // The Recordings2 detail owner already resolves the public recording
    // and reads its Public-v1 metadata. Do not turn rec_ into a native key.
    return openResolved();
  }

  function openFolder(folder, backendId) {
    const path = text(folder && (folder.path || folder.folderPath || folder.folderId || folder.name));
    if (!path) return Promise.resolve(false);
    releasePreview('Recording Discovery Ordner geöffnet');
    return ensureRecordings2().then(function (ready) {
      if (!ready || !selectShellModule('recordings2')) return false;
      if (folder && /^fld1_[0-9a-f]{32}$/.test(folder.folderId || ''))
        global.VdrSuiteRecordings2.openFolder({folderId:folder.folderId, legacyPath:folder.path || folder.folderPath});
      else global.VdrSuiteRecordings2.openFolder(path);
      return true;
    });
  }

  function openGenre(entry, backendId) {
    const id = text(entry && entry.id);
    if (!id || !backendId) return Promise.resolve(false);
    releasePreview('Recording Discovery Genre geöffnet');
    return ensureGenres().then(function (ready) {
      if (!ready || !selectShellModule('genres')) return false;
      return Promise.resolve(global.VdrSuiteGenres.openRecordingGenre(entry, {
        backendId: backendId
      })).then(function () { return true; });
    });
  }

  function directChildWithClass(parent, className) {
    const children = parent && parent.children ? Array.from(parent.children) : [];
    return children.find(function (child) {
      return String(child && child.className || '').split(/\s+/).includes(className);
    }) || null;
  }

  function reconcileDiscoveryChildren(parent, children) {
    const previous = Array.from(parent && parent.children || []);
    if (previous.length === children.length && previous.every(function (child, index) {
      return child === children[index];
    })) return;

    const scrollLeft = parent.scrollLeft;
    const focused = doc && doc.activeElement;
    const retained = new Set(children);

    previous.forEach(function (child) {
      if (retained.has(child)) return;
      if (child && typeof child.remove === 'function') child.remove();
      else if (parent && typeof parent.removeChild === 'function') parent.removeChild(child);
    });

    if (typeof parent.insertBefore === 'function') {
      children.forEach(function (child, index) {
        if (parent.children[index] !== child) {
          parent.insertBefore(child, parent.children[index] || null);
        }
      });
    } else if (typeof parent.replaceChildren === 'function') {
      parent.replaceChildren.apply(parent, children);
    }

    if (focused && children.indexOf(focused) >= 0 &&
        doc.activeElement !== focused && typeof focused.focus === 'function') {
      focused.focus({preventScroll: true});
    }
    if (Number.isFinite(scrollLeft)) parent.scrollLeft = scrollLeft;
  }

  function ensureDiscoveryRail(section, title, railClassName, options) {
    const config = options && typeof options === 'object' ? options : {};
    const signature = [
      text(title),
      text(railClassName),
      text(config.backLabel)
    ].join('\u001f');

    let rail = section.dataset &&
      section.dataset.discoveryViewSignature === signature
      ? directChildWithClass(section, 'media-home-discovery-rail')
      : null;
    if (rail) return rail;

    section.replaceChildren();
    if (config.recordingHeading === true) {
      appendSectionHeading(section, title, config.backLabel, config.onBack);
    } else {
      const heading = doc.createElement('div');
      heading.className = 'media-home-section-heading';
      const name = doc.createElement('h3');
      name.textContent = title;
      heading.appendChild(name);
      section.appendChild(heading);
    }

    rail = doc.createElement('div');
    rail.className = railClassName;
    section.appendChild(rail);
    if (section.dataset) section.dataset.discoveryViewSignature = signature;
    return rail;
  }

  function recordingCardKey(recording, backendId) {
    return recordingBackendId(recording, backendId) + '\u001f' + recordingId(recording);
  }

  function replaceCardChild(card, previous, next, other) {
    if (previous && typeof card.replaceChild === 'function') {
      card.replaceChild(next, previous);
      return;
    }
    if (typeof card.replaceChildren === 'function') {
      if (previous === card.children[0]) card.replaceChildren(next, other);
      else card.replaceChildren(other, next);
      return;
    }
    if (previous && typeof previous.remove === 'function') previous.remove();
    card.appendChild(next);
  }

  function updateRecordingCard(card, recording, backendId, projected) {
    const scopedBackend = recordingBackendId(recording, backendId);
    const posterUrl = text(projected.posterUrl);
    const fallback = text(projected.title).slice(0, 1).toUpperCase() || '▶';
    const artworkSignature = posterUrl ? 'poster:' + posterUrl : 'fallback:' + fallback;
    const copySignature = [
      text(projected.title),
      text(projected.subtitle)
    ].join('\u001f');

    card.dataset.recordingId = recordingId(recording);
    card.dataset.backendId = scopedBackend;
    card.__vdrSuiteRecording = recording;
    card.__vdrSuiteRecordingBackendId = scopedBackend;

    let artwork = directChildWithClass(card, 'media-home-discovery-artwork');
    let copy = directChildWithClass(card, 'media-home-discovery-copy');

    // Keep a valid/pending image on refresh, but recover a previous
    // transient image error even when the canonical poster URL is unchanged.
    const failedArtwork = posterUrl && artwork &&
      artwork.className === 'media-home-discovery-artwork no-artwork';
    if (!artwork || card.dataset.artworkSignature !== artworkSignature || failedArtwork) {
      const nextArtwork = createPosterArtwork(
        projected.title,
        projected.posterUrl,
        fallback
      );
      if (artwork) replaceCardChild(card, artwork, nextArtwork, copy);
      else if (copy && typeof card.insertBefore === 'function') card.insertBefore(nextArtwork, copy);
      else card.appendChild(nextArtwork);
      artwork = nextArtwork;
      card.dataset.artworkSignature = artworkSignature;
    }

    if (!copy || card.dataset.copySignature !== copySignature) {
      const nextCopy = doc.createElement('span');
      nextCopy.className = 'media-home-discovery-copy';
      const name = doc.createElement('strong');
      name.textContent = projected.title;
      nextCopy.appendChild(name);
      if (projected.subtitle) {
        const detail = doc.createElement('span');
        detail.textContent = projected.subtitle;
        nextCopy.appendChild(detail);
      }
      if (copy) replaceCardChild(card, copy, nextCopy, artwork);
      else card.appendChild(nextCopy);
      card.dataset.copySignature = copySignature;
    }

    if (card.__vdrSuiteRecordingClickBound !== true) {
      card.__vdrSuiteRecordingClickBound = true;
      card.addEventListener('click', function () {
        openRecording(card.__vdrSuiteRecording, card.__vdrSuiteRecordingBackendId);
      });
    }
    return card;
  }

  function renderRecordingRail(key, title, recordings, backendId, options) {
    if (!recordings.length) {
      clearRail(key);
      return true;
    }
    const section = sectionFor(key);
    if (!section) return false;
    const config = options && typeof options === 'object' ? options : {};
    const rich = config.richMetadataByNativeId instanceof Map
      ? config.richMetadataByNativeId
      : null;
    if (key === 'random-genre') {
      rememberRandomGenreCards(section, backendId);
    }
    const rail = ensureDiscoveryRail(
      section,
      title,
      'media-home-discovery-rail',
      {
        recordingHeading: true,
        backLabel: config.backLabel,
        onBack: config.onBack
      }
    );
    const existing = new Map();
    Array.from(rail.children || []).forEach(function (card) {
      const id = text(card && card.dataset && card.dataset.recordingId);
      const scopedBackend = text(card && card.dataset && card.dataset.backendId);
      if (id) existing.set(scopedBackend + '\u001f' + id, card);
    });
    if (key === 'random-genre') {
      randomGenreCardReuse.forEach(function (card, identity) {
        if (!existing.has(identity)) existing.set(identity, card);
      });
    }

    const cards = recordings.map(function (recording) {
      const nativeId = recordingBackendNativeId(recording);
      const projected = recordingMetadataProjection(
        recording,
        (rich && nativeId ? rich.get(nativeId) : null) ||
          (key === 'random-genre' ? recording.nativeCardMetadata : null),
        recordingBackendId(recording, backendId),
        key === 'newly-recorded'
      );
      const identity = recordingCardKey(recording, backendId);
      const card = existing.get(identity) || doc.createElement('button');
      card.type = 'button';
      card.className = 'media-home-discovery-card recording';
      return updateRecordingCard(card, recording, backendId, projected);
    });
    reconcileDiscoveryChildren(rail, cards);
    return true;
  }

  // Enrichment is a single-Recording presentation update, not a rail refresh.
  // Keep every unrelated tile and its image node untouched.
  function updateNewlyRecordedTile(recording, backendId, richMetadata) {
    const target = host();
    const section = target && target.querySelector
      ? target.querySelector('[data-home-discovery-rail="newly-recorded"]')
      : null;
    const rail = directChildWithClass(section, 'media-home-discovery-rail');
    if (!rail) return false;
    const identity = recordingCardKey(recording, backendId);
    const card = Array.from(rail.children || []).find(function (entry) {
      return text(entry && entry.dataset && entry.dataset.backendId) +
        '\u001f' + text(entry && entry.dataset && entry.dataset.recordingId) === identity;
    });
    if (!card) return false;
    // The current tile owns the latest canonical Recording snapshot. An
    // older async metadata callback must never restore an older snapshot.
    const currentRecording = card.__vdrSuiteRecording || recording;
    if (recordingBackendNativeId(currentRecording) !==
        recordingBackendNativeId(recording)) return false;
    const projected = recordingMetadataProjection(
      currentRecording, richMetadata,
      recordingBackendId(currentRecording, backendId), true
    );
    updateRecordingCard(card, currentRecording, backendId, projected);
    card.__vdrSuiteRichMetadata = richMetadata;
    return true;
  }

  function genreArtworkUrl(id) {
    const assets = {"action":"action","adventure":"adventure","animation":"animation","comedy":"comedy","crime":"crime","documentary":"doku","drama":"drama","family":"family","fantasy":"fantasy","history":"history","horror":"horror","music":"musik","musical":"musical","mystery":"mystery","news":"news","romance":"romance","science-fiction":"scifi","series":"serien","sports":"sports","talk-show":"talk-show","reality":"reality","thriller":"thriller","war":"war","western":"western","disaster":"disaster","children":"children","movie":"movie","unclassified":"unclassified"};
    const slug = Object.prototype.hasOwnProperty.call(assets,id)?assets[id]:'unclassified';
    const path='/channel-logos/vdr-suite-brand/recording-genre-'+slug+'.svg';
    const resolver=global.VdrSuitePublicUrl;
    return resolver&&typeof resolver.resolvePath==='function'?resolver.resolvePath(path):path;
  }

  function renderGenreRail(entries, backendId) {
    if (!entries.length) {
      clearRail('genres');
      return true;
    }
    const section = sectionFor('genres');
    if (!section) return false;
    const rail = ensureDiscoveryRail(
      section,
      'Genres',
      'media-home-discovery-rail genres'
    );
    const existing = new Map();
    Array.from(rail.children || []).forEach(function (card) {
      const id = text(card && card.dataset && card.dataset.genreId);
      if (id) existing.set(id, card);
    });

    const cards = entries.map(function (entry) {
      const id = text(entry.id);
      const labelText = genreLabel(entry);
      const countText = String(Number(entry.count || 0)) + ' Aufnahmen';
      const signature = labelText + '\u001f' + countText;
      const card = existing.get(id) || doc.createElement('button');
      card.type = 'button';
      card.className = 'media-home-discovery-card genre';
      card.style.backgroundImage = 'linear-gradient(180deg,transparent 0%,rgba(2,6,23,.9) 100%),url("'+genreArtworkUrl(id)+'")';
      card.style.backgroundSize = 'cover';
      card.style.backgroundPosition = 'center';
      card.dataset.genreId = id;
      card.__vdrSuiteGenreEntry = entry;
      card.__vdrSuiteGenreBackendId = backendId;

      if (card.dataset.presentationSignature !== signature) {
        card.replaceChildren();
        const copy = doc.createElement('span');
        copy.className = 'media-home-discovery-copy';
        const label = doc.createElement('strong');
        label.textContent = labelText;
        const count = doc.createElement('span');
        count.textContent = countText;
        copy.append(label, count);
        card.appendChild(copy);
        card.dataset.presentationSignature = signature;
      }
      if (card.__vdrSuiteGenreClickBound !== true) {
        card.__vdrSuiteGenreClickBound = true;
        card.addEventListener('click', function () {
          openGenre(card.__vdrSuiteGenreEntry, card.__vdrSuiteGenreBackendId);
        });
      }
      return card;
    });

    reconcileDiscoveryChildren(rail, cards);
    return true;
  }

  function renderFolderRail(entries, rootRecordings, backendId) {
    const roots = uniqueCanonicalRecordings(rootRecordings || [], backendId);
    if (!entries.length && !roots.length) {
      clearRail('folders');
      return true;
    }
    const section = sectionFor('folders');
    if (!section) return false;
    const previousNotice = directChildWithClass(section, 'media-home-root-tail-notice');
    if (previousNotice) previousNotice.remove();
    const rail = ensureDiscoveryRail(
      section,
      'Aufnahmeordner',
      'media-home-discovery-rail folders'
    );
    const existingRoot = Array.from(rail.children || []).find(function (card) {
      return card && card.dataset && card.dataset.rootRecordingGroup === 'true';
    }) || null;
    const existingFolders = new Map();
    Array.from(rail.children || []).forEach(function (card) {
      const path = text(card && card.dataset && card.dataset.folderPath);
      if (path) existingFolders.set(path, card);
    });
    const cards = [];

    if (roots.length) {
      const rootCard = existingRoot || doc.createElement('button');
      rootCard.type = 'button';
      rootCard.className = 'media-home-discovery-card folder-root';
      rootCard.dataset.rootRecordingGroup = 'true';
      rootCard.__vdrSuiteRootRecordings = roots;
      rootCard.__vdrSuiteRootBackendId = backendId;
      const signature = String(roots.length);

      if (rootCard.dataset.presentationSignature !== signature) {
        rootCard.replaceChildren();
        const rootCopy = doc.createElement('span');
        rootCopy.className = 'media-home-discovery-copy';
        const rootLabel = doc.createElement('strong');
        rootLabel.textContent = 'Hauptverzeichnis';
        const rootCount = doc.createElement('span');
        rootCount.textContent = String(roots.length) + ' Aufnahmen';
        rootCopy.append(rootLabel, rootCount);
        rootCard.appendChild(rootCopy);
        rootCard.dataset.presentationSignature = signature;
      }

      if (rootCard.__vdrSuiteRootClickBound !== true) {
        rootCard.__vdrSuiteRootClickBound = true;
        rootCard.addEventListener('click', function () {
          renderRecordingRail(
            'folders',
            'Hauptverzeichnis',
            rootCard.__vdrSuiteRootRecordings,
            rootCard.__vdrSuiteRootBackendId,
            {
              backLabel: '← Aufnahmeordner',
              onBack: function () {
                renderFolderRail(
                  state.folderProjection.folders,
                  state.folderProjection.rootRecordings,
                  state.folderBackendId || rootCard.__vdrSuiteRootBackendId
                );
              }
            }
          );
        });
      }
      cards.push(rootCard);
    }

    entries.forEach(function (entry) {
      const path = text(entry.path || entry.folderPath || entry.folderId || entry.name);
      const labelText = text(entry.name || entry.title) ||
        path.split('/').filter(Boolean).pop() ||
        path;
      const total = Number(entry.totalCount || entry.count || entry.recordingCount || 0);
      const countText = total > 0 ? String(total) + ' Aufnahmen' : path;
      const signature = labelText + '\u001f' + countText;
      const card = existingFolders.get(path) || doc.createElement('button');
      card.type = 'button';
      card.className = 'media-home-discovery-card folder';
      card.dataset.folderPath = path;
      card.__vdrSuiteFolderEntry = entry;
      card.__vdrSuiteFolderBackendId = backendId;

      if (card.dataset.presentationSignature !== signature) {
        card.replaceChildren();
        const copy = doc.createElement('span');
        copy.className = 'media-home-discovery-copy';
        const label = doc.createElement('strong');
        label.textContent = labelText;
        const count = doc.createElement('span');
        count.textContent = countText;
        copy.append(label, count);
        card.appendChild(copy);
        card.dataset.presentationSignature = signature;
      }

      if (card.__vdrSuiteFolderClickBound !== true) {
        card.__vdrSuiteFolderClickBound = true;
        card.addEventListener('click', function () {
          openFolder(card.__vdrSuiteFolderEntry, card.__vdrSuiteFolderBackendId);
        });
      }
      cards.push(card);
    });

    reconcileDiscoveryChildren(rail, cards);
    return true;
  }

  function canonicalSeriesPath(recording) {
    const value = recordingPath(recording) || text(recording && recording.title);
    const parts = value.split('/').map(text).filter(Boolean);
    const seriesIndex = parts.findIndex(function (part) {
      return part.toLowerCase() === 'serien';
    });
    if (seriesIndex >= 0 && parts.length > seriesIndex + 1) {
      return 'Serien/' + parts[seriesIndex + 1];
    }
    if (parts.length >= 2) {
      return parts.slice(0, -1).join('/');
    }
    return '';
  }

  function seriesDisplayFolderTitle(value) {
    // Match the native Recordings display owner; only decode presentation
    // labels, never an identity, grouping key or stored folder path.
    const shared = global.VdrSuiteRecordings2Shared;
    if (shared && typeof shared.decodeDisplayText === 'function')
      return shared.decodeDisplayText(value);
    let decoded = text(value);
    for (let pass = 0; pass < 6; pass += 1) {
      const next = decoded.replace(/#([0-9A-Fa-f]{2})/g, function (_, hex) {
        return String.fromCharCode(parseInt(hex, 16));
      });
      if (next === decoded) break;
      decoded = next;
    }
    return decoded.replace(/_/g, ' ').replace(/^%+/, '').trim();
  }

  function seriesFolderTitle(recording) {
    const path = canonicalSeriesPath(recording);
    const parts = path.split('/').map(text).filter(Boolean);
    if (!parts.length) return '';
    return parts[parts.length - 1];
  }

  function episodeToken(recording) {
    const value = text(recording && recording.title) || recordingPath(recording);
    const leaf = isPublicHomeRecording(recording) ? value : value.split('/').filter(Boolean).pop() || value;
    const match = leaf.match(/\bS(\d{1,3})\s*E(\d{1,4})\b/i);
    if (!match) return {seasonNumber: 0, episodeNumber: 0};
    return {
      seasonNumber: Number(match[1]) || 0,
      episodeNumber: Number(match[2]) || 0
    };
  }

  function episodeLeafTitle(recording) {
    const value = text(recording && recording.title) || recordingPath(recording);
    const leaf = isPublicHomeRecording(recording) ? value : value.split('/').filter(Boolean).pop() || value;
    return text(leaf.replace(/^S\d{1,3}\s*E\d{1,4}\s*[-–—:.]?\s*/i, ''));
  }

  function seriesMemberProjection(recording, richMetadata, backendId) {
    // Public-v1 Genre members carry the server's opaque group and folder
    // ancestry. Do not reconstruct a native ID or path for these members.
    const grouping = recording && recording.seriesGrouping;
    const groupKey = text(grouping && grouping.groupKey);
    if (/^sg1_[0-9a-f]{32}$/.test(groupKey)) {
      const card = recording.cardMetadata || {};
      const token = episodeToken(recording);
      const rich = richMetadata && richMetadata.available === true ? richMetadata : {};
      const episodeTitle = text(card.episodeName) || text(rich.episodeName) || episodeLeafTitle(recording) || 'Folge';
      const cardTitle = text(card.mediaType) === 'series' ? text(card.title) : '';
      const richSeriesTitle = text(rich.seriesTitle) || (rich.mediaType === 'series' ? text(rich.title) : '');
      const rawFolderTitle = text(grouping.folderTitle);
      const folderTitle = seriesDisplayFolderTitle(rawFolderTitle);
      const episodeNames = [episodeTitle, text(rich.episodeName), text(card.episodeName),
        episodeLeafTitle(recording)].filter(Boolean).map(function (name) {
          return name.toLocaleLowerCase();
        });
      const safeRich = richSeriesTitle && !episodeNames.includes(richSeriesTitle.toLocaleLowerCase())
        ? richSeriesTitle : '';
      const safeCard = cardTitle && !episodeNames.includes(cardTitle.toLocaleLowerCase())
        ? cardTitle : '';
      const cardLabel = seriesDisplayFolderTitle(safeCard);
      const rawTitle = safeRich || safeCard || rawFolderTitle || recordingTitle(recording);
      const seriesTitle = seriesDisplayFolderTitle(rawTitle);
      const encodedFallback = rawTitle !== seriesTitle &&
        seriesTitle === folderTitle;
      const titleRank = safeRich && !encodedFallback ? 3 :
        cardLabel && (cardLabel !== folderTitle || safeCard !== rawFolderTitle) ? 2 : 1;
      const scopedBackend = recordingBackendId(recording, backendId);
      const posterUrl = recordingPosterUrl(recording) || recordingMetadataPosterUrl(rich);
      return {
        recording: recording,
        backendId: scopedBackend,
        seriesKey: groupKey,
        seriesTitle: seriesTitle,
        titleRank: titleRank,
        needsTitleRepair: titleRank === 1 && encodedFallback,
        seriesPath: '',
        posterUrl: posterUrl,
        nativeMetadataAvailable: grouping.nativeMetadataAvailable === true ||
          (rich.available === true && (rich.mediaType === 'series' || rich.mediaType === 'episode')),
        nativeArtworkAvailable: Boolean(posterUrl),
        seasonNumber: Math.max(0, Number(card.seasonNumber) || Number(rich.seasonNumber) || token.seasonNumber || 0),
        episodeNumber: Math.max(0, Number(card.episodeNumber) || Number(rich.episodeNumber) || token.episodeNumber || 0),
        episodeTitle: episodeTitle
      };
    }
    const sourceProvider = provider(recording);
    const rich = richMetadata && typeof richMetadata === 'object' ? richMetadata :
      (recording && recording.seriesMetadata) || {};
    const token = episodeToken(recording);
    const folderPath = canonicalSeriesPath(recording);
    const folderTitle = seriesFolderTitle(recording);
    const providerSeriesTitle = text(sourceProvider.seriesTitle);
    const richMediaType = text(rich.mediaType).toLowerCase();
    // Manual/TMDb episode assignments put the EPISODE name in rich.title.
    // Never promote that name (e.g. "Teil VI") to the parent Series card.
    // A genuine series assignment can override the series label; an episode
    // instead uses its explicit seriesTitle, provider title or VDR folder.
    const richSeriesTitle = richMediaType === 'series'
      ? text(rich.title)
      : richMediaType === 'episode' ? text(rich.seriesTitle) : '';
    const episodeNames = [
      text(rich.episodeName),
      text(sourceProvider.episodeTitle),
      recordingSubtitle(recording),
      episodeLeafTitle(recording)
    ].filter(Boolean);
    // Some metadata records advertise mediaType=series while rich.title
    // actually contains the episode name. A Series card must not inherit
    // that title. Prefer the independent series identity from the provider
    // or canonical VDR folder, without changing any episode metadata.
    const isEpisodeName = function (candidate) {
      return Boolean(candidate) && episodeNames.some(function (episodeName) {
        return candidate.toLocaleLowerCase() === episodeName.toLocaleLowerCase();
      });
    };
    const safeRichSeriesTitle = isEpisodeName(richSeriesTitle)
      ? '' : richSeriesTitle;
    const safeProviderSeriesTitle = isEpisodeName(providerSeriesTitle)
      ? '' : providerSeriesTitle;
    const seriesTitle = safeRichSeriesTitle || safeProviderSeriesTitle ||
      folderTitle || recordingTitle(recording);

    const providerSeriesId = text(sourceProvider.seriesId);
    const richProvider = text(rich.provider);
    const manualEpisode = richProvider === 'manual' &&
      richMediaType === 'episode';
    const manualSeriesPresentation = richProvider === 'manual' &&
      richMediaType === 'series';
    const embeddedSeriesMetadata =
      recording &&
      recording.seriesMetadata &&
      typeof recording.seriesMetadata === 'object'
        ? recording.seriesMetadata
        : {};
    const hierarchyMetadata =
      manualSeriesPresentation &&
      Object.keys(embeddedSeriesMetadata).length
        ? embeddedSeriesMetadata
        : rich;
    const parsedProviderId = Number(rich.providerId);
    const richProviderId = Number.isFinite(parsedProviderId) ? parsedProviderId : 0;
    const nativeMetadataAvailable = rich.available === true &&
      (richMediaType === 'episode' || richMediaType === 'series') &&
      Boolean(richProvider && (richProviderId !== 0 ||
        ((richProvider === 'manual' || richProvider === 'tvscraper') &&
          /^rec_[0-9a-f]{32}$/.test(text(rich.recordingId)))));
    let key = '';
    if (manualEpisode && folderPath) {
      key = 'folder:' + folderPath.toLowerCase();
    } else if (providerSeriesId) {
      key = 'provider:' + providerSeriesId;
    } else if (folderPath) {
      key = 'folder:' + folderPath.toLowerCase();
    } else if (richProvider && richProviderId !== 0) {
      key = 'native:' + richProvider + ':' + String(richProviderId);
    } else key = 'title:' + seriesTitle.toLowerCase();

    const seasonNumber = Number(
      hierarchyMetadata.seasonNumber ||
      sourceProvider.seasonNumber ||
      token.seasonNumber ||
      0
    );
    const episodeNumber = Number(
      hierarchyMetadata.episodeNumber ||
      sourceProvider.episodeNumber ||
      token.episodeNumber ||
      0
    );
    const metadataPosterUrl = recordingMetadataPosterUrl(rich);
    const nativeArtworkAvailable = rich.available === true && Boolean(metadataPosterUrl);
    const posterUrl = metadataPosterUrl || recordingPosterUrl(recording);
    const episodeTitle = text(
      hierarchyMetadata.episodeName ||
      rich.episodeName ||
      sourceProvider.episodeTitle ||
      episodeLeafTitle(recording) ||
      recordingSubtitle(recording)
    ) || 'Folge';

    return {
      recording: recording,
      backendId: recordingBackendId(recording, backendId),
      seriesKey: key,
      seriesTitle: seriesTitle,
      seriesPath: folderPath,
      posterUrl: posterUrl,
      nativeMetadataAvailable: nativeMetadataAvailable,
      nativeArtworkAvailable: nativeArtworkAvailable,
      seasonNumber: seasonNumber > 0 ? seasonNumber : 0,
      episodeNumber: episodeNumber > 0 ? episodeNumber : 0,
      episodeTitle: episodeTitle
    };
  }

  function seriesHierarchyOverride(recording) {
    const value = recording && recording.seriesHierarchyOverride;
    return value && typeof value === 'object' && value.available === true
      ? value
      : null;
  }

  function seriesHierarchySyntheticSeasonNumber(groupType, groupLabel) {
    const value = text(groupType) + '\n' + text(groupLabel);
    let hash = 2166136261;
    for (let index = 0; index < value.length; index += 1) {
      hash ^= value.charCodeAt(index);
      hash = Math.imul(hash, 16777619);
    }
    return -1 - ((hash >>> 0) % 1000000000);
  }

  function seriesHierarchySeasonSortOrder(member, seasonNumber) {
    const groupType = text(member && member.seriesHierarchyGroupType);
    if (groupType === 'special' || groupType === 'custom') {
      const configured = Number(member.seriesHierarchySortOrder);
      if (Number.isFinite(configured) && configured !== 0) return configured;
      return groupType === 'special' ? 500 : 750;
    }
    if (Number(seasonNumber) > 0) return Number(seasonNumber) * 10;
    return 1000000;
  }

  function applySeriesHierarchyOverride(member, recording) {
    if (!member) return member;

    const projected = Object.assign({}, member);
    const nativeSeason = Number(
      member.nativeSeasonNumber !== undefined
        ? member.nativeSeasonNumber
        : member.seasonNumber || 0
    );
    const nativeEpisode = Number(
      member.nativeEpisodeNumber !== undefined
        ? member.nativeEpisodeNumber
        : member.episodeNumber || 0
    );

    projected.nativeSeasonNumber =
      Number.isFinite(nativeSeason) && nativeSeason > 0 ? nativeSeason : 0;
    projected.nativeEpisodeNumber =
      Number.isFinite(nativeEpisode) && nativeEpisode > 0 ? nativeEpisode : 0;

    projected.seasonNumber = projected.nativeSeasonNumber;
    projected.episodeNumber = projected.nativeEpisodeNumber;
    projected.episodeEnd = 0;
    projected.seriesHierarchyOverrideAvailable = false;
    projected.seriesHierarchyGroupType = '';
    projected.seriesHierarchyGroupLabel = '';
    projected.seriesHierarchySortOrder = 0;
    projected.seriesHierarchyRevision = 0;

    const override = seriesHierarchyOverride(recording);
    if (!override) return projected;

    const groupType = text(override.groupType).toLowerCase();
    const seasonNumber = Number(override.seasonNumber || 0);
    const groupLabel = text(override.groupLabel);
    const episodeStart = Number(override.episodeStart || 0);
    const episodeEnd = Number(override.episodeEnd || 0);

    if (groupType === 'season' && seasonNumber > 0) {
      projected.seasonNumber = seasonNumber;
      projected.seriesHierarchyGroupLabel =
        'Staffel ' + String(seasonNumber);
    } else if (
      (groupType === 'special' || groupType === 'custom') &&
      groupLabel
    ) {
      projected.seasonNumber =
        seriesHierarchySyntheticSeasonNumber(groupType, groupLabel);
      projected.seriesHierarchyGroupLabel = groupLabel;
    } else {
      return projected;
    }

    projected.seriesHierarchyOverrideAvailable = true;
    projected.seriesHierarchyGroupType = groupType;
    projected.seriesHierarchySortOrder =
      Number.isFinite(Number(override.sortOrder))
        ? Number(override.sortOrder)
        : 0;
    projected.seriesHierarchyRevision =
      Number.isFinite(Number(override.revision))
        ? Number(override.revision)
        : 0;

    if (episodeStart > 0) projected.episodeNumber = episodeStart;
    if (episodeEnd > 0 && episodeEnd >= episodeStart) {
      projected.episodeEnd = episodeEnd;
    }

    return projected;
  }

  function seriesEpisodeNumberLabel(member) {
    const start = Number(member && member.episodeNumber || 0);
    const end = Number(member && member.episodeEnd || 0);
    if (start > 0 && end >= start && end !== start) {
      return 'Folge ' + String(start) + '–' + String(end);
    }
    return start > 0 ? 'Folge ' + String(start) : '';
  }

  function seriesHierarchyCanEdit(member) {
    if (!member || !member.recording) return false;
    if (!text(member.recording.resourceKey) && !isPublicHomeRecording(member.recording)) return false;
    return member.seriesHierarchyOverrideAvailable === true ||
      Number(member.nativeSeasonNumber || 0) <= 0;
  }

  function seriesHierarchyCsrfHeaders() {
    const session = global.VdrSuiteBrowserSession;
    if (!session || typeof session.csrfHeaders !== 'function') return {};
    const headers = session.csrfHeaders();
    return headers && typeof headers === 'object' ? headers : {};
  }

  function requestSeriesHierarchyOverride(client, backendId, recording, mutation) {
    if (!client || typeof client.requestJson !== 'function') {
      return Promise.reject(
        new Error('Client API für Serienzuordnung ist nicht verfügbar.')
      );
    }

    const resourceKey = text(recording && recording.resourceKey);
    const publicId = isPublicHomeRecording(recording) ? recordingId(recording) : '';
    if (!resourceKey && !publicId) {
      return Promise.reject(
        new Error('Die Aufnahme besitzt keine kanonische Identität.')
      );
    }

    // Current cards already have a Public-v1 identity. Older cards use the
    // established exact-backend/native-identity resolver before any write.
    const identity = publicId ? Promise.resolve(publicId) :
      Promise.resolve(global.VdrSuiteRecordings2Shared || ensureRecordings2()).then(function () {
        const shared = global.VdrSuiteRecordings2Shared;
        if (!shared || typeof shared.resolvePublicRecordingId !== 'function')
          throw new Error('Kanonische Aufnahme-ID nicht verfügbar.');
        return shared.resolvePublicRecordingId(recording, backendId, client);
      });

    return identity.then(function (id) {
      const payload = Object.assign({}, mutation || {}, {recordingId: id});
      return client.requestJson(
        '/api/v1/backends/' +
          encodeURIComponent(text(backendId) || 'default') +
          '/recordings/series-hierarchy',
        {
          method: 'POST',
          headers: Object.assign(
            {'Content-Type': 'application/json'},
            seriesHierarchyCsrfHeaders()
          ),
          body: JSON.stringify(payload),
          cache: 'no-store',
          credentials: 'same-origin'
        }
      );
    });
  }

  function ensureSeriesHierarchyStyles() {
    if (!doc || !doc.head || typeof doc.createElement !== 'function') return;
    if (typeof doc.getElementById === 'function' &&
        doc.getElementById('vdr-suite-home-series-hierarchy-style')) return;

    const style = doc.createElement('style');
    style.id = 'vdr-suite-home-series-hierarchy-style';
    style.textContent = [
      '.media-home-series-hierarchy-action{display:inline-flex;align-items:center;justify-content:center;margin-top:.35rem;padding:.28rem .48rem;border:1px solid rgba(96,165,250,.45);border-radius:.55rem;color:#bfdbfe;background:rgba(30,64,175,.18);font-size:.78rem;font-weight:650;cursor:pointer}',
      '.media-home-series-hierarchy-editor{display:grid;gap:.85rem;margin:1rem;padding:1rem;border:1px solid rgba(96,165,250,.35);border-radius:.9rem;background:rgba(15,23,42,.92);color:#e2e8f0}',
      '.media-home-series-hierarchy-editor h4{margin:0;color:#f8fafc;font-size:1.05rem}',
      '.media-home-series-hierarchy-editor p{margin:0;color:#94a3b8}',
      '.media-home-series-hierarchy-fields{display:grid;grid-template-columns:repeat(auto-fit,minmax(9rem,1fr));gap:.65rem}',
      '.media-home-series-hierarchy-fields label{display:grid;gap:.28rem;color:#cbd5e1;font-size:.82rem}',
      '.media-home-series-hierarchy-fields input{min-width:0;border:1px solid rgba(148,163,184,.3);border-radius:.55rem;background:#0f172a;color:#f8fafc;padding:.52rem .58rem}',
      '.media-home-series-hierarchy-actions{display:flex;flex-wrap:wrap;gap:.55rem}',
      '.media-home-series-hierarchy-actions button{border:1px solid rgba(148,163,184,.3);border-radius:.6rem;background:rgba(30,41,59,.95);color:#e2e8f0;padding:.5rem .7rem;cursor:pointer}',
      '.media-home-series-hierarchy-actions button.primary{border-color:rgba(96,165,250,.55);background:rgba(37,99,235,.32);color:#eff6ff}',
      '.media-home-series-hierarchy-status{min-height:1.2rem;color:#93c5fd}',
      '.media-home-series-hierarchy-status.error{color:#fecaca}'
    ].join('');
    doc.head.appendChild(style);
  }

  function closeSeriesHierarchyEditor(section) {
    if (!section) return false;
    const editor = section.__vdrSuiteSeriesHierarchyEditor;
    if (editor && typeof editor.remove === 'function') editor.remove();
    section.__vdrSuiteSeriesHierarchyEditor = null;
    return true;
  }

  function updateSeriesHierarchyProjection(member, response, backendId, surface) {
    if (!member || !member.recording || !response || typeof response !== 'object') {
      return false;
    }

    member.recording.seriesHierarchyOverride =
      response.available === true
        ? response
        : {available: false};

    const seriesIndex = state.seriesProjection.findIndex(function (candidate) {
      return candidate.key === member.seriesKey;
    });

    if (seriesIndex < 0) return false;

    const currentSeries = state.seriesProjection[seriesIndex];
    const rebuilt = buildSeriesProjection(currentSeries.episodes).find(function (candidate) {
      return candidate.key === currentSeries.key;
    });

    if (!rebuilt) return false;

    state.seriesProjection[seriesIndex] = rebuilt;
    state.seriesWarmBackendId = backendId;
    state.seriesWarmCompletedAt = Date.now();

    const recordingKey = JSON.stringify([
      member.backendId || backendId,
      recordingId(member.recording)
    ]);

    const updatedMember = rebuilt.episodes.find(function (candidate) {
      return JSON.stringify([
        candidate.backendId || backendId,
        recordingId(candidate.recording)
      ]) === recordingKey;
    }) || null;

    const selectedSeason = updatedMember
      ? rebuilt.seasons.find(function (season) {
          return season.number === updatedMember.seasonNumber;
        }) || null
      : null;

    const section = surface ? surface.section : sectionFor('series');
    closeSeriesHierarchyEditor(section);

    if (surface) {
      surface.seriesViewKey = rebuilt.key;
      surface.seriesSeasonNumber = selectedSeason ? selectedSeason.number : null;
      rerenderSeriesCoverPresentation(backendId);
      return true;
    }
    refreshFolderSeries(backendId);
    return renderSeriesDetail(
      rebuilt,
      selectedSeason,
      backendId
    );
  }


  function ensureSeriesHierarchySimpleUiStyle() {
    if (!doc ||
        !doc.head ||
        typeof doc.createElement !== 'function') {
      return;
    }

    const styleId =
      'vdr-suite-series-hierarchy-simple-ui';

    if (typeof doc.getElementById === 'function' &&
        doc.getElementById(styleId)) {
      return;
    }

    const style = doc.createElement('style');
    style.id = styleId;
    style.textContent = [
      '.media-home-series-hierarchy-action{',
      'display:flex!important;',
      'align-items:center;',
      'justify-content:center;',
      'box-sizing:border-box;',
      'width:calc(100% - 16px)!important;',
      'min-height:44px!important;',
      'margin:8px!important;',
      'padding:9px 12px!important;',
      'border:1px solid rgba(117,163,255,.6)!important;',
      'border-radius:8px!important;',
      'background:#13294f!important;',
      'font-weight:700!important;',
      'font-size:14px!important;',
      'cursor:pointer!important;',
      'user-select:none;',
      '}',
      '.media-home-series-hierarchy-action:focus-visible{',
      'outline:2px solid #8ab4ff;',
      'outline-offset:2px;',
      '}',
      '.media-home-series-hierarchy-modal{',
      'position:fixed!important;',
      'left:50%!important;',
      'top:50%!important;',
      'transform:translate(-50%,-50%)!important;',
      'z-index:10050!important;',
      'box-sizing:border-box!important;',
      'width:min(520px,calc(100vw - 32px))!important;',
      'max-height:calc(100vh - 32px)!important;',
      'overflow:auto!important;',
      'margin:0!important;',
      'padding:20px!important;',
      'border:1px solid rgba(117,163,255,.6)!important;',
      'border-radius:14px!important;',
      'background:#0e1729!important;',
      'box-shadow:',
      '0 0 0 100vmax rgba(1,8,20,.78),',
      '0 18px 60px rgba(0,0,0,.5)!important;',
      '}',
      '.media-home-series-hierarchy-modal button,',
      '.media-home-series-hierarchy-modal [role="button"]{',
      'display:flex;',
      'align-items:center;',
      'justify-content:center;',
      'box-sizing:border-box;',
      'width:100%;',
      'min-height:46px;',
      'margin:7px 0!important;',
      'padding:10px 14px!important;',
      'font-weight:700;',
      'cursor:pointer;',
      '}',
      '.media-home-series-hierarchy-simple-intro{',
      'margin:4px 0 14px;',
      'color:#aebbd1;',
      '}',
      '@media (max-width:720px){',
      '.media-home-series-hierarchy-modal{',
      'width:calc(100vw - 20px)!important;',
      'padding:16px!important;',
      '}',
      '}'
    ].join('');

    doc.head.appendChild(style);
  }

  function simplifySeriesHierarchyEditor(section) {
    ensureSeriesHierarchySimpleUiStyle();

    if (!doc ||
        typeof doc.querySelector !== 'function') {
      return;
    }

    const editor = section ? section.__vdrSuiteSeriesHierarchyEditor : doc.querySelector(
      '.media-home-series-hierarchy-modal'
    );

    if (!editor) return;

    editor.setAttribute(
      'role',
      'dialog'
    );
    editor.setAttribute(
      'aria-modal',
      'true'
    );
    editor.setAttribute(
      'aria-label',
      'Aufnahme zuordnen'
    );

    if (editor.dataset) {
      editor.dataset.simpleHierarchyUi = '1';
    }

    if (typeof editor.querySelectorAll !== 'function') {
      return;
    }

    Array.from(
      editor.querySelectorAll(
        'input, select, textarea'
      )
    ).forEach(function (field) {
      if ('value' in field) {
        field.value = '';
      }

      const label =
        typeof field.closest === 'function'
          ? field.closest('label')
          : null;

      const container =
        label ||
        (
          field.parentNode &&
          field.parentNode !== editor
            ? field.parentNode
            : field
        );

      if (container && container.style) {
        container.style.display = 'none';
      }
    });

    Array.from(
      editor.querySelectorAll(
        'button, [role="button"]'
      )
    ).forEach(function (control) {
      const label = text(
        control.textContent
      );

      if (
        label === 'Staffel zuordnen' ||
        label === 'Eigene Gruppe übernehmen'
      ) {
        if (control.style) {
          control.style.display = 'none';
        }
      }
    });

    Array.from(
      editor.querySelectorAll(
        'h1, h2, h3, strong'
      )
    ).forEach(function (heading) {
      if (
        text(heading.textContent) ===
        'Folge zuordnen'
      ) {
        heading.textContent =
          'Aufnahme zuordnen';
      }
    });

    Array.from(
      editor.querySelectorAll(
        'p, span, div'
      )
    ).forEach(function (element) {
      const label = text(
        element.textContent
      );

      if (
        label.indexOf(
          'automatische Hierarchie bleibt unverändert gespeichert'
        ) >= 0 &&
        !element.querySelector(
          'button, [role="button"]'
        )
      ) {
        if (element.style) {
          element.style.display = 'none';
        }
      }
    });

    if (!editor.querySelector(
          '.media-home-series-hierarchy-simple-intro'
        )) {
      const intro =
        doc.createElement('p');

      intro.className =
        'media-home-series-hierarchy-simple-intro';

      intro.textContent =
        'Wohin gehört diese Aufnahme?';

      editor.insertBefore(
        intro,
        editor.children &&
        editor.children.length > 1
          ? editor.children[1]
          : null
      );
    }

    const firstAction =
      Array.from(
        editor.querySelectorAll(
          'button, [role="button"]'
        )
      ).find(function (control) {
        return !control.style ||
          control.style.display !== 'none';
      });

    if (firstAction &&
        typeof firstAction.focus === 'function') {
      firstAction.focus();
    }
  }

  function openSeriesHierarchyEditor(member, series, backendId, surface) {
    if (!seriesHierarchyCanEdit(member)) return false;

    const section = surface ? surface.section : sectionFor('series');
    if (!section) return false;

    ensureSeriesHierarchyStyles();
    closeSeriesHierarchyEditor(section);

    const editor = doc.createElement('div');
    editor.className = 'media-home-series-hierarchy-editor media-home-series-hierarchy-modal';
    editor.dataset.recordingId = recordingId(member.recording);

    const heading = doc.createElement('h4');
    heading.textContent = 'Folge zuordnen';

    const description = doc.createElement('p');
    description.textContent =
      member.episodeTitle +
      ' · automatische Hierarchie bleibt unverändert gespeichert';

    const fields = doc.createElement('div');
    fields.className = 'media-home-series-hierarchy-fields';

    function field(labelText, type, value, min) {
      const label = doc.createElement('label');
      label.textContent = labelText;
      const input = doc.createElement('input');
      input.type = type;
      input.value = value === undefined || value === null ? '' : String(value);
      if (min !== undefined) input.min = String(min);
      label.appendChild(input);
      fields.appendChild(label);
      return input;
    }

    const seasonInput = field('Staffel', 'number', '', 1);
    const episodeStartInput = field(
      'Folge von',
      'number',
      member.episodeNumber > 0 ? member.episodeNumber : '',
      1
    );
    const episodeEndInput = field(
      'Folge bis (optional)',
      'number',
      member.episodeEnd > 0 ? member.episodeEnd : '',
      1
    );
    const customInput = field('Eigene Gruppe', 'text', '');

    const status = doc.createElement('div');
    status.className = 'media-home-series-hierarchy-status';

    const actions = doc.createElement('div');
    actions.className = 'media-home-series-hierarchy-actions';

    function rangePayload() {
      const start = Number(episodeStartInput.value || 0);
      const end = Number(episodeEndInput.value || 0);
      return {
        episodeStart: Number.isFinite(start) && start > 0 ? Math.floor(start) : 0,
        episodeEnd: Number.isFinite(end) && end > 0 ? Math.floor(end) : 0
      };
    }

    function setStatus(message, error) {
      status.textContent = message || '';
      status.className =
        'media-home-series-hierarchy-status' + (error ? ' error' : '');
    }

    function submit(mutation) {
      const client = clientApi();
      setStatus('Zuordnung wird gespeichert …', false);

      const expectedRevision =
        member.seriesHierarchyOverrideAvailable === true
          ? Number(member.seriesHierarchyRevision || 0)
          : 0;

      const payload = Object.assign(
        {},
        mutation,
        rangePayload(),
        expectedRevision > 0
          ? {expectedRevision: expectedRevision}
          : {}
      );

      return requestSeriesHierarchyOverride(
        client,
        backendId,
        member.recording,
        payload
      ).then(function (response) {
        if (!response || typeof response !== 'object') {
          throw new Error('Ungültige Antwort der Serienzuordnung.');
        }
        if (!updateSeriesHierarchyProjection(member, response, backendId, surface)) {
          throw new Error('Serienansicht konnte nicht aktualisiert werden.');
        }
        return true;
      }).catch(function (error) {
        setStatus(
          text(error && error.message) ||
            'Serienzuordnung konnte nicht gespeichert werden.',
          true
        );
        return false;
      });
    }

    function button(label, mutation, primary) {
      const control = doc.createElement('button');
      control.type = 'button';
      control.textContent = label;
      if (primary) control.className = 'primary';
      control.addEventListener('click', function (event) {
        if (event && typeof event.preventDefault === 'function') event.preventDefault();
        if (event && typeof event.stopPropagation === 'function') event.stopPropagation();
        submit(mutation);
      });
      actions.appendChild(control);
      return control;
    }

    const existingSeasonNumbers = [];
    (series && series.seasons || []).forEach(function (season) {
      if (Number(season.number) <= 0) return;
      if (existingSeasonNumbers.indexOf(Number(season.number)) >= 0) return;
      existingSeasonNumbers.push(Number(season.number));
    });

    existingSeasonNumbers.sort(function (left, right) {
      return left - right;
    }).forEach(function (seasonNumber) {
      button(
        'Staffel ' + String(seasonNumber),
        {
          operation: 'set',
          groupType: 'season',
          seasonNumber: seasonNumber,
          groupLabel: '',
          sortOrder: 0
        },
        false
      );
    });

    const manualSeason = doc.createElement('button');
    manualSeason.type = 'button';
    manualSeason.textContent = 'Staffel zuordnen';
    manualSeason.className = 'primary';
    manualSeason.addEventListener('click', function (event) {
      if (event && typeof event.preventDefault === 'function') event.preventDefault();
      if (event && typeof event.stopPropagation === 'function') event.stopPropagation();

      const seasonNumber = Number(seasonInput.value || 0);
      if (!Number.isFinite(seasonNumber) || seasonNumber <= 0) {
        setStatus('Bitte eine gültige Staffelnummer eingeben.', true);
        return;
      }

      submit({
        operation: 'set',
        groupType: 'season',
        seasonNumber: Math.floor(seasonNumber),
        groupLabel: '',
        sortOrder: 0
      });
    });
    actions.appendChild(manualSeason);

    button(
      'Pilot / Miniserie',
      {
        operation: 'set',
        groupType: 'special',
        seasonNumber: 0,
        groupLabel: 'Pilot / Miniserie',
        sortOrder: -100
      },
      true
    );

    button(
      'TV-Filme / Specials',
      {
        operation: 'set',
        groupType: 'special',
        seasonNumber: 0,
        groupLabel: 'TV-Filme / Specials',
        sortOrder: 1000
      },
      true
    );

    const custom = doc.createElement('button');
    custom.type = 'button';
    custom.textContent = 'Eigene Gruppe übernehmen';
    custom.addEventListener('click', function (event) {
      if (event && typeof event.preventDefault === 'function') event.preventDefault();
      if (event && typeof event.stopPropagation === 'function') event.stopPropagation();

      const groupLabel = text(customInput.value);
      if (!groupLabel) {
        setStatus('Bitte einen Gruppennamen eingeben.', true);
        return;
      }

      submit({
        operation: 'set',
        groupType: 'custom',
        seasonNumber: 0,
        groupLabel: groupLabel,
        sortOrder: 750
      });
    });
    actions.appendChild(custom);

    if (member.seriesHierarchyOverrideAvailable === true) {
      button(
        'Automatische Zuordnung',
        {
          operation: 'clear'
        },
        false
      );
    }

    const cancel = doc.createElement('button');
    cancel.type = 'button';
    cancel.textContent = 'Abbrechen';
    cancel.addEventListener('click', function (event) {
      if (event && typeof event.preventDefault === 'function') event.preventDefault();
      if (event && typeof event.stopPropagation === 'function') event.stopPropagation();
      closeSeriesHierarchyEditor(section);
    });
    actions.appendChild(cancel);

    editor.append(heading, description, fields, actions, status);
    section.appendChild(editor);
    section.__vdrSuiteSeriesHierarchyEditor = editor;

    if (typeof editor.scrollIntoView === 'function') {
      editor.scrollIntoView({block: 'nearest', behavior: 'smooth'});
    }

    return true;
  }

  function buildSeriesProjection(members) {
    const groups = new Map();
    (members || []).filter(Boolean).forEach(function (rawMember) {
      const member = applySeriesHierarchyOverride(
        rawMember,
        rawMember && rawMember.recording
      );
      let series = groups.get(member.seriesKey);
      if (!series) {
        series = {
          key: member.seriesKey,
          title: member.seriesTitle,
          titleRank: member.titleRank || 0,
          needsTitleRepair: Boolean(member.needsTitleRepair),
          path: member.seriesPath,
          posterUrl: member.posterUrl,
          nativeMetadataAvailable: Boolean(member.nativeMetadataAvailable),
          nativeArtworkAvailable: Boolean(member.nativeArtworkAvailable),
          episodes: [],
          seasons: []
        };
        groups.set(member.seriesKey, series);
      }
      if (member.titleRank > series.titleRank && member.seriesTitle) {
        series.title = member.seriesTitle;
        series.titleRank = member.titleRank;
        series.needsTitleRepair = Boolean(member.needsTitleRepair);
      }
      if (member.nativeMetadataAvailable && !series.nativeMetadataAvailable) {
        series.nativeMetadataAvailable = true;
        if (!series.titleRank && member.seriesTitle) series.title = member.seriesTitle;
      }
      if (member.nativeArtworkAvailable && !series.nativeArtworkAvailable) {
        series.nativeArtworkAvailable = true;
        if (member.posterUrl) series.posterUrl = member.posterUrl;
      } else if (!series.posterUrl && member.posterUrl) {
        series.posterUrl = member.posterUrl;
      }
      series.episodes.push(member);
    });

    const result = Array.from(groups.values());
    result.forEach(function (series) {
      const seasons = new Map();
      series.episodes.forEach(function (member) {
        const number = member.seasonNumber;
        const key = String(number);
        let season = seasons.get(key);
        if (!season) {
          season = {
            number: number,
            label: text(member.seriesHierarchyGroupLabel) ||
              (number > 0 ? 'Staffel ' + String(number) : 'Staffel unbekannt'),
            groupType: text(member.seriesHierarchyGroupType) ||
              (number > 0 ? 'season' : 'unknown'),
            sortOrder: seriesHierarchySeasonSortOrder(member, number),
            episodes: []
          };
          seasons.set(key, season);
        }
        season.episodes.push(member);
      });
      series.seasons = Array.from(seasons.values()).sort(function (left, right) {
        const leftOrder = Number(left.sortOrder);
        const rightOrder = Number(right.sortOrder);
        if (Number.isFinite(leftOrder) && Number.isFinite(rightOrder) &&
            leftOrder !== rightOrder) {
          return leftOrder - rightOrder;
        }
        if (left.number === 0 && right.number !== 0) return 1;
        if (right.number === 0 && left.number !== 0) return -1;
        return left.number - right.number;
      });
      series.seasons.forEach(function (season) {
        season.episodes.sort(function (left, right) {
          if (left.episodeNumber && right.episodeNumber && left.episodeNumber !== right.episodeNumber) {
            return left.episodeNumber - right.episodeNumber;
          }
          if (left.episodeNumber && !right.episodeNumber) return -1;
          if (!left.episodeNumber && right.episodeNumber) return 1;
          return left.episodeTitle.localeCompare(right.episodeTitle, 'de');
        });
      });
    });
    return result.sort(function (left, right) {
      return left.title.localeCompare(right.title, 'de');
    });
  }

  function seriesCountLabel(series) {
    const episodeCount = series.episodes.length;
    const seasonCount = series.seasons.length;
    return String(seasonCount) + (seasonCount === 1 ? ' Staffel' : ' Staffeln') +
      ' · ' + String(episodeCount) + (episodeCount === 1 ? ' Folge' : ' Folgen');
  }

  function appendSectionHeading(section, title, backLabel, onBack) {
    const heading = doc.createElement('div');
    heading.className = 'media-home-section-heading media-home-series-heading';
    if (backLabel && typeof onBack === 'function') {
      const back = doc.createElement('button');
      back.type = 'button';
      back.className = 'media-home-series-back';
      back.textContent = backLabel;
      back.addEventListener('click', onBack);
      heading.appendChild(back);
    }
    const name = doc.createElement('h3');
    name.textContent = title;
    heading.appendChild(name);
    section.appendChild(heading);
  }

  function reconcileSeriesChildren(parent, children) {
    const previous = Array.from(parent.children);
    if (previous.length === children.length && previous.every(function (child, index) {
      return child === children[index];
    })) return;
    const scrollLeft = parent.scrollLeft;
    const focused = doc.activeElement;
    const retained = new Set(children);
    previous.forEach(function (child) {
      if (!retained.has(child)) child.remove();
    });
    children.forEach(function (child, index) {
      if (parent.children[index] !== child) parent.insertBefore(child, parent.children[index] || null);
    });
    if (focused && children.indexOf(focused) >= 0 && doc.activeElement !== focused &&
        typeof focused.focus === 'function') focused.focus({preventScroll: true});
    if (Number.isFinite(scrollLeft)) parent.scrollLeft = scrollLeft;
  }

  function renderSeriesCoverPicker(
    view,
    series,
    backendId
  ) {
    const picker = view && view.coverPicker;

    if (!picker) return false;

    picker.hidden = false;
    picker.replaceChildren();

    const heading =
      doc.createElement('div');

    heading.className =
      'media-home-series-cover-heading';

    const title =
      doc.createElement('h4');

    title.textContent =
      'Seriencover suchen';

    heading.appendChild(title);

    const override =
      seriesCoverOverride(
        series,
        backendId
      );

    if (override) {
      const reset =
        doc.createElement('button');

      reset.type = 'button';
      reset.className =
        'media-home-series-cover-action';

      reset.textContent =
        'Automatisches Cover';

      reset.addEventListener(
        'click',
        function () {
          reset.disabled = true;

          updateSeriesCoverOverride(
            view.series,
            backendId,
            null
          ).catch(function (error) {
            reset.disabled = false;
            status.textContent =
              error && error.message
                ? error.message
                : 'Cover konnte nicht zurückgesetzt werden.';
          });
        }
      );

      heading.appendChild(reset);
    }

    const close =
      doc.createElement('button');

    close.type = 'button';
    close.className =
      'media-home-series-cover-action';

    close.textContent = 'Schließen';

    close.addEventListener(
      'click',
      function () {
        picker.hidden = true;
      }
    );

    heading.appendChild(close);
    picker.appendChild(heading);

    const searchRow =
      doc.createElement('div');

    searchRow.className =
      'media-home-series-cover-search';

    const input =
      doc.createElement('input');

    input.type = 'search';
    input.value = text(series.title);
    input.placeholder = 'Serie bei TMDB suchen';
    input.setAttribute(
      'aria-label',
      'Serientitel'
    );

    const searchButton =
      doc.createElement('button');

    searchButton.type = 'button';
    searchButton.className =
      'media-home-series-cover-action primary';

    searchButton.textContent = 'Suchen';

    searchRow.append(
      input,
      searchButton
    );

    picker.appendChild(searchRow);

    const status =
      doc.createElement('div');

    status.className =
      'media-home-series-cover-status';

    status.setAttribute(
      'data-series-cover-status',
      'true'
    );

    status.setAttribute(
      'role',
      'status'
    );

    picker.appendChild(status);

    const results =
      doc.createElement('div');

    results.className =
      'media-home-series-cover-results';

    picker.appendChild(results);

    function appendCandidate(
      candidate,
      label,
      details,
      action
    ) {
      const card =
        doc.createElement('button');

      card.type = 'button';
      card.className =
        'media-home-series-cover-search-result';

      const image =
        doc.createElement('img');

      image.loading = 'lazy';
      image.alt = '';
      image.src =
        seriesCoverCandidateImageUrl(
          backendId,
          candidate
        );

      card.appendChild(image);

      const copy =
        doc.createElement('span');

      const candidateTitle =
        doc.createElement('strong');

      candidateTitle.textContent =
        text(label) ||
        text(candidate && candidate.title) ||
        'Ohne Titel';

      copy.appendChild(
        candidateTitle
      );

      if (text(details)) {
        const small =
          doc.createElement('small');

        small.textContent =
          text(details);

        copy.appendChild(small);
      }

      card.appendChild(copy);

      card.addEventListener(
        'click',
        function () {
          action(card);
        }
      );

      results.appendChild(card);
    }

    function saveCandidate(
      candidate,
      card
    ) {
      card.disabled = true;

      status.textContent =
        text(candidate.externalNamespace) === 'tv-season'
          ? 'Staffelcover wird gespeichert …'
          : 'Seriencover wird gespeichert …';

      updateSeriesCoverOverride(
        view.series,
        backendId,
        candidate
      ).then(function () {
        picker.hidden = true;
      }).catch(function (error) {
        card.disabled = false;

        status.textContent =
          error && error.message
            ? error.message
            : 'Seriencover konnte nicht gespeichert werden.';
      });
    }

    function renderCoverChoices(
      seriesCandidate,
      seasons
    ) {
      results.replaceChildren();

      status.textContent =
        seasons.length
          ? 'Serienposter oder Staffelcover auswählen'
          : 'Serienposter auswählen';

      appendCandidate(
        seriesCandidate,
        'Serienposter',
        [
          text(seriesCandidate.title),
          text(seriesCandidate.releaseDate).slice(0, 4)
        ].filter(Boolean).join(' · '),
        function (card) {
          saveCandidate(
            seriesCandidate,
            card
          );
        }
      );

      seasons.forEach(function (candidate) {
        const number =
          Number(candidate.seasonNumber);

        appendCandidate(
          candidate,
          'Staffel ' + String(number),
          [
            text(candidate.title) !==
              'Staffel ' + String(number)
              ? text(candidate.title)
              : '',
            text(candidate.releaseDate).slice(0, 4)
          ].filter(Boolean).join(' · '),
          function (card) {
            saveCandidate(
              candidate,
              card
            );
          }
        );
      });
    }

    function renderSeriesResults(candidates) {
      results.replaceChildren();

      if (!candidates.length) {
        status.textContent =
          'Keine passende Serie mit Poster gefunden.';
        return;
      }

      status.textContent =
        String(candidates.length) +
        ' Serien-Treffer – Serie auswählen';

      candidates.forEach(
        function (candidate) {
          const details = [
            text(candidate.releaseDate)
              .slice(0, 4),
            text(candidate.originalTitle) &&
            text(candidate.originalTitle) !==
              text(candidate.title)
              ? text(candidate.originalTitle)
              : ''
          ].filter(Boolean).join(' · ');

          appendCandidate(
            candidate,
            text(candidate.title) ||
              'Ohne Titel',
            details,
            function (card) {
              card.disabled = true;

              status.textContent =
                'Staffelcover werden geladen …';

              loadSeriesCoverSeasons(
                backendId,
                candidate
              ).then(function (seasons) {
                renderCoverChoices(
                  candidate,
                  seasons
                );
              }).catch(function () {
                renderCoverChoices(
                  candidate,
                  []
                );
                status.textContent =
                  'Staffelcover konnten nicht geladen werden; das Serienposter bleibt auswählbar.';
              });
            }
          );
        }
      );

      const exactQuery =
        text(input.value).trim().toLocaleLowerCase('de-DE');

      const exactCandidate =
        candidates.find(function (candidate) {
          return text(candidate && candidate.title)
            .trim()
            .toLocaleLowerCase('de-DE') === exactQuery;
        });

      if (exactCandidate) {
        status.textContent =
          'Exakte Serie gefunden – Staffelcover werden geladen …';

        loadSeriesCoverSeasons(
          backendId,
          exactCandidate
        ).then(function (seasons) {
          renderCoverChoices(
            exactCandidate,
            seasons
          );
        }).catch(function () {
          renderCoverChoices(
            exactCandidate,
            []
          );
          status.textContent =
            'Staffelcover konnten nicht geladen werden; das Serienposter bleibt auswählbar.';
        });
      }
    }

    function runSearch() {
      const query =
        input.value.trim();

      searchButton.disabled = true;

      status.textContent =
        'TMDB wird durchsucht …';

      results.replaceChildren();

      searchSeriesCoverCandidates(
        backendId,
        query
      ).then(function (candidates) {
        searchButton.disabled = false;
        renderSeriesResults(candidates);
      }).catch(function (error) {
        searchButton.disabled = false;

        status.textContent =
          error && error.message
            ? error.message
            : 'Seriensuche fehlgeschlagen.';
      });
    }

    searchButton.addEventListener(
      'click',
      runSearch
    );

    input.addEventListener(
      'keydown',
      function (event) {
        if (event.key !== 'Enter') return;

        event.preventDefault();
        runSearch();
      }
    );

    runSearch();

    return true;
  }

  function toggleSeriesCoverPicker(
    view,
    backendId
  ) {
    if (!view ||
        !view.coverPicker ||
        !view.series) {
      return false;
    }

    if (!view.coverPicker.hidden) {
      view.coverPicker.hidden = true;
      return true;
    }

    return renderSeriesCoverPicker(
      view,
      view.series,
      backendId
    );
  }

  function openSeriesDetail(series, backendId, surface) {
    if (!series) return false;

    const client = clientApi();
    const generation = state.generation;
    const seriesRevision = seriesRefreshRevision;
    // Enrich the whole canonical group, even when the folder only shows a
    // subset. Never replace global membership with the folder projection.
    const canonical = surface && state.seriesProjection.find(item => item.key === series.key) || series;
    const recordings = (canonical.episodes || []).map(function (member) {
      return member && member.recording;
    }).filter(Boolean);
    // Public-v1 Home already projects complete cards in one bounded page.
    // Only the opened group's missing facts need a detail read; never fan
    // out across the complete catalog or reload successful cards.
    const candidates = (canonical.episodes || []).filter(function (member) {
      if (!member || !member.recording) return false;
      if (!hasPublicRecordingIdentity(member.recording))
        return Boolean(recordingBackendNativeId(member.recording));
      const incomplete = member.seriesHierarchyOverrideAvailable !== true &&
        (Number(member.seasonNumber) <= 0 || Number(member.episodeNumber) <= 0);
      return incomplete || !text(member.posterUrl);
    }).map(member => member.recording);
    const canEnrich = Boolean(
      client &&
      typeof client.requestJson === 'function' &&
      candidates.length &&
      current(generation, backendId)
    );
    const hierarchyIncomplete = (series.episodes || []).some(function (member) {
      if (!member) return true;
      if (member.seriesHierarchyOverrideAvailable === true) return false;
      return Number(member.seasonNumber) <= 0 ||
        Number(member.episodeNumber) <= 0;
    });

    const rendered = renderSeriesDetail(
      series,
      null,
      backendId,
      canEnrich && hierarchyIncomplete
        ? {metadataLoading: true}
        : null,
      surface
    );

    if (!canEnrich) return rendered;

    fetchSeriesRecordingMetadata(
      client,
      candidates,
      backendId,
      generation,
      null,
      {
        priority: true,
        foreground: true,
        refreshUnsettled: true,
        refreshIncompleteHierarchy: true,
        publicOnDemand: true
      }
    ).then(function () {
      const rich = resolvedSeriesMetadata(generation, backendId);
      if (!current(generation, backendId) || seriesRevision !== seriesRefreshRevision) return false;

      const members = recordings.map(function (recording) {
        const nativeId = seriesMetadataReadKey(recording);
        return seriesMemberProjection(
          recording,
          nativeId ? rich.get(nativeId) || null : null,
          backendId
        );
      });

      const projection = buildSeriesProjection(members);
      const enriched = projection.find(function (candidate) {
        return candidate.key === series.key;
      }) || projection[0];

      if (!enriched) return false;

      const index = state.seriesProjection.findIndex(function (candidate) {
        return candidate.key === series.key;
      });

      if (index >= 0) {
        state.seriesProjection[index] = enriched;
      }

      refreshFolderSeries(backendId);
      if (surface) {
        // The shared projection refresh only updates the still-mounted view.
        // Update the upper view only if it already displays this series.
        if (!state.seriesViewKey) return renderSeriesRail(state.seriesProjection, backendId);
        if (state.seriesViewKey !== series.key) return true;
      }
      if (state.seriesViewKey !== series.key) return true;
      const selectedSeason = state.seriesSeasonNumber === null
        ? null
        : enriched.seasons.find(function (season) {
          return season.number === state.seriesSeasonNumber;
        }) || null;

      const renderedDetail = renderSeriesDetail(
        enriched,
        selectedSeason,
        backendId
      );

      return renderedDetail;
    }).catch(function () {
      if (!current(generation, backendId) || seriesRevision !== seriesRefreshRevision) return false;
      if (surface) {
        if (surface.current() && surface.seriesViewKey === series.key)
          return renderSeriesDetail(series, null, backendId, null, surface);
        return false;
      }
      return state.seriesViewKey === series.key && renderSeriesDetail(series, null, backendId);
    });

    return rendered;
  }

  function renderSeriesRail(seriesEntries, backendId, surface) {
    const navigation = surface || state;
    if (!seriesEntries.length) {
      if (surface) surface.section.replaceChildren();
      else clearRail('series');
      return true;
    }
    navigation.seriesViewKey = '';
    navigation.seriesSeasonNumber = null;
    const section = surface ? surface.section : sectionFor('series');
    if (!section) return false;
    let rail = Array.from(section.children).find(function (child) {
      return child.className === 'media-home-discovery-rail series';
    });
    const saved = section.__vdrSuiteSeriesRail;
    let restore = null;
    if (!rail) {
      section.replaceChildren();
      appendSectionHeading(section, 'Serien');
      if (saved && saved.backendId === backendId) {
        rail = saved.rail;
        restore = saved;
      } else {
        rail = doc.createElement('div');
        rail.className = 'media-home-discovery-rail series';
      }
      section.appendChild(rail);
    }
    section.__vdrSuiteSeriesRail = {rail: rail, backendId: backendId};
    const previousScrollLeft = rail.scrollLeft;
    const existing = new Map(Array.from(rail.children).map(function (card) {
      return [card.dataset.seriesKey, card];
    }));
    const nextCards = [];
    seriesEntries.forEach(function (series) {
      const posterUrl = seriesCoverPosterUrl(series, backendId);
      const signature = JSON.stringify([backendId, series.title, posterUrl, seriesCountLabel(series)]);
      const artworkSignature = JSON.stringify([backendId, series.title, posterUrl]);
      let card = existing.get(series.key);
      const failedArtwork = Boolean(posterUrl && card && card.children[0] &&
        card.children[0].className === 'media-home-discovery-artwork no-artwork');
      const reuseArtwork = Boolean(card && !failedArtwork &&
        card.dataset.artworkSignature === artworkSignature &&
        card.children[1] && card.children[1].children[1]);
      if (!card || card.dataset.presentation !== signature || failedArtwork) {
        if (!card) {
          card = doc.createElement('button');
          card.addEventListener('click', function () {
            openSeriesDetail(card.__vdrSuiteSeries, card.dataset.backendId, surface);
          });
        }
        card.dataset.presentation = signature;
        if (reuseArtwork) {
          // A changed episode count must not detach or re-request the poster.
          card.children[1].children[1].textContent = seriesCountLabel(series);
        } else {
          card.replaceChildren();
          card.dataset.artworkSignature = artworkSignature;
          card.type = 'button';
          card.className = 'media-home-discovery-card series';
          card.dataset.seriesKey = series.key;
          card.dataset.backendId = backendId;
          card.appendChild(createPosterArtwork(series.title, posterUrl, series.title.slice(0, 1)));
          const copy = doc.createElement('span');
          copy.className = 'media-home-discovery-copy';
          const label = doc.createElement('strong');
          label.textContent = series.title;
          const detail = doc.createElement('span');
          detail.textContent = seriesCountLabel(series);
          copy.append(label, detail);
          card.appendChild(copy);
        }
      }
      card.__vdrSuiteSeries = series;
      nextCards.push(card);
    });
    reconcileSeriesChildren(rail, nextCards);
    prioritizeInlineRailArtwork(rail);
    if (surface && !surface.direct) appendOriginalFolderButton(surface);
    if (restore) {
      if (restore.focused && nextCards.indexOf(restore.focused) >= 0 &&
          typeof restore.focused.focus === 'function') restore.focused.focus({preventScroll: true});
      if (Number.isFinite(restore.scrollLeft)) rail.scrollLeft = restore.scrollLeft;
    }
    return true;
  }

  function seriesMetadataPendingForDetail(series, backendId) {
    const cache = state.seriesMetadataCache;

    if (!series ||
        !cache ||
        cache.generation !== state.generation ||
        cache.backendId !== backendId) {
      return false;
    }

    return (series.episodes || []).some(function (member) {
      if (!member) return false;

      const hierarchyComplete =
        Number(member.seasonNumber) > 0 &&
        Number(member.episodeNumber) > 0;

      if (hierarchyComplete) return false;

      const nativeId = seriesMetadataReadKey(member.recording);

      if (!nativeId) return false;

      // A hard failed or settled not-found result is no longer "loading".
      // It may legitimately remain unknown. Only unresolved/in-flight or
      // explicitly unsettled Metadata must keep provisional hierarchy hidden.
      if (cache.failedNativeIds.has(nativeId)) {
        return false;
      }

      if (cache.unsettledNativeIds.has(nativeId) ||
          cache.inflight.has(nativeId)) {
        return true;
      }

      return !cache.resolved.has(nativeId);
    });
  }

  // The original filename records the series premiere year, not the episode
  // air date. Foundation (2021) otherwise matches multiple catalog series.
  function seriesPremiereYearFromMember(member) {
    const recording = member && member.recording;
    const labels = [
      text(recording && recording.path),
      text(recording && recording.seriesGrouping && recording.seriesGrouping.folderTitle),
      text(recording && recording.title),
      text(member && member.episodeTitle)
    ];
    for (const label of labels) {
      const match = /\(((?:19|20)\d{2})\)/.exec(label);
      if (match) return Number(match[1]);
    }
    return 0;
  }

  // MT.META8: backfill already imported episodes using only the existing
  // Recording metadata search/episodes/assign API. The VDR recording is never
  // re-imported. Fully described episodes and selected assignments are retained.
  function missingSeriesEpisodeMetadata(member) {
    if (!member || !member.recording ||
        Number(member.seasonNumber) <= 0 || Number(member.episodeNumber) <= 0 ||
        (!recordingBackendNativeId(member.recording) && !isPublicHomeRecording(member.recording))) return false;
    const embedded = member.recording.seriesMetadata || {};
    if (embedded.manualAssignment && embedded.manualAssignment.active === true)
      return false;
    const title = text(member.episodeTitle);
    const rawTitle = /\bS\d{1,3}\s*E\d{1,4}\b/i.test(title) ||
      /^\s*(?:DE|EN)\s*[-–]\s*.+\(\d{4}\)/i.test(title);
    return rawTitle || !text(member.posterUrl);
  }

  function seriesMetadataBackfillTargets(series) {
    return ((series && series.episodes) || []).filter(missingSeriesEpisodeMetadata);
  }

  // Read-only resolution lives in the Metadata Core, not the Home view.
  // The subsequent already-existing assignment endpoint stays explicit and
  // continues to protect correctly selected and localized episode metadata.
  function backfillSeriesEpisodeMetadata(series, backendId, client, progress) {
    const targets = seriesMetadataBackfillTargets(series);
    const result = {total: targets.length, updated: 0, skipped: 0, failed: 0};
    if (!targets.length) return Promise.resolve(result);
    if (!client || typeof client.requestJson !== 'function')
      return Promise.reject(new Error('Recording-Metadaten-API nicht verfügbar.'));
    const title = text(series.title);
    if (!title || targets.length > SERIES_PAGE_LIMIT)
      return Promise.reject(new Error('Serienname oder Umfang nicht eindeutig.'));
    const endpoint = '/api/v1/backends/' + encodeURIComponent(backendId) +
      '/recordings/metadata/';
    const resolver = '/api/v1/backends/' + encodeURIComponent(backendId) +
      '/metadata/resolve';
    const session = global.VdrSuiteBrowserSession;
    const csrf = session && typeof session.csrfHeaders === 'function'
      ? session.csrfHeaders() : {};
    const post = function (route, payload) {
      return client.requestJson(route, {
        method: 'POST', cache: 'no-store', credentials: 'same-origin',
        headers: Object.assign({'Content-Type': 'application/json'}, csrf || {}),
        body: JSON.stringify(payload)
      });
    };
    const status = function (message) {
      if (typeof progress === 'function') progress(message, result);
    };
    let sequence = Promise.resolve();
    targets.forEach(function (member, index) {
      sequence = sequence.then(function () {
        const season = Number(member.seasonNumber);
        const episodeNumber = Number(member.episodeNumber);
        const recording = member.recording;
        const directId = isPublicHomeRecording(recording) &&
          recordingBackendId(recording) === backendId ? recordingId(recording) : '';
        // Old cached cards use the existing Recording identity resolver, never
        // a private metadata read or write. Current public cards need no lookup.
        const identity = directId ? Promise.resolve(directId) :
          Promise.resolve(global.VdrSuiteRecordings2Shared || ensureRecordings2()).then(function () {
            const shared = global.VdrSuiteRecordings2Shared;
            if (!shared || typeof shared.resolvePublicRecordingId !== 'function')
              throw new Error('Kanonische Aufnahme-ID nicht verfügbar.');
            return shared.resolvePublicRecordingId(recording, backendId, client);
          });
        status((index + 1) + '/' + targets.length + ': ' +
          text(member.episodeTitle) + ' – zentrale TMDb-Zuordnung …');
        const year = seriesPremiereYearFromMember(member);
        return identity.then(function (publicId) {
          return post(resolver, Object.assign({
          title: title, kind: 'series',
          seasonNumber: season, episodeNumber: episodeNumber
        }, year ? {year: year} : {})).then(function (resolved) {
          const foundSeries = resolved && resolved.series;
          const candidate = resolved && resolved.episode;
          if (!resolved || resolved.status !== 'matched' ||
              resolved.mediaType !== 'episode' ||
              !foundSeries || foundSeries.providerId !== 'tmdb' ||
              foundSeries.kind !== 'series' ||
              !candidate || candidate.providerId !== 'tmdb' ||
              candidate.kind !== 'episode' ||
              candidate.parentExternalId !== foundSeries.externalId ||
              candidate.seasonNumber !== season ||
              candidate.episodeNumber !== episodeNumber) {
            result.skipped += 1;
            return;
          }
          const manualRoute = endpoint + 'manual?recordingId=' + encodeURIComponent(publicId);
          return client.requestJson(manualRoute, {
              method: 'GET', cache: 'no-store', credentials: 'same-origin'
            }).then(function (existing) {
              if (!existing ||
                  existing.recordingId !== publicId || existing.backendId !== backendId ||
                  (existing.found !== false && existing.found !== true)) {
                result.skipped += 1;
                return;
              }
              const selected = existing.found === true;
              // A previous import may have selected the right TMDb episode
              // without all fields. Preserve unrelated manual assignments.
              if (selected && (
                  existing.providerId !== candidate.providerId ||
                  existing.externalNamespace !== candidate.externalNamespace ||
                  existing.externalId !== candidate.externalId ||
                  existing.mediaType !== 'episode' ||
                  Number(existing.seasonNumber) !== season ||
                  Number(existing.episodeNumber) !== episodeNumber)) {
                result.skipped += 1;
                return;
              }
              const currentTitle = text(selected
                ? existing.title : member.episodeTitle);
              const titleNeedsRepair = /\bS\d{1,3}\s*E\d{1,4}\b/i
                .test(currentTitle) ||
                /^\s*(?:DE|EN)\s*[-–]\s*.+\(\d{4}\)/i.test(currentTitle);
              const poster = text(foundSeries.posterReference ||
                candidate.posterReference);
              if (selected) {
                const missingPoster = existing.posterAvailable !== true &&
                  Boolean(poster);
                const missingOverview = !text(existing.overview) &&
                  Boolean(text(candidate.overview));
                // Existing selected artwork is not exposed as a writable
                // poster reference: never replace it with a catalog default.
                if (existing.posterAvailable === true ||
                    (!titleNeedsRepair && !missingPoster && !missingOverview)) {
                  result.skipped += 1;
                  return;
                }
              } else if (!titleNeedsRepair &&
                         (!poster || currentTitle.toLocaleLowerCase() !==
                           text(candidate.title).toLocaleLowerCase())) {
                result.skipped += 1;
                return;
              }
              return post(endpoint + 'assign', Object.assign({recordingId: publicId}, {
                providerId: 'tmdb',
                externalNamespace: candidate.externalNamespace,
                externalId: candidate.externalId, mediaType: 'episode',
                title: titleNeedsRepair ? candidate.title :
                  (selected ? currentTitle : candidate.title),
                seriesTitle: foundSeries.title,
                originalTitle: selected && text(existing.originalTitle) ||
                  candidate.originalTitle || '',
                overview: selected && text(existing.overview) ||
                  candidate.overview || '',
                releaseDate: selected && text(existing.releaseDate) ||
                  candidate.releaseDate || '',
                posterReference: poster,
                seasonNumber: season, episodeNumber: episodeNumber,
                expectedRevision: selected ? Number(existing.revision) : 0
              })).then(function (saved) {
                if (saved && saved.found === true) result.updated += 1;
                else result.failed += 1;
              });
            });
          });
        }).catch(function (error) {
          result.failed += 1;
          if (error && (error.status === 401 || error.status === 403))
            throw error;
        });
      });
    });
    return sequence.then(function () {
      status(result.updated + ' ergänzt, ' + result.skipped +
        ' unverändert, ' + result.failed + ' fehlgeschlagen.');
      return result;
    });
  }

  function renderSeriesDetail(series, selectedSeason, backendId, options, surface) {
    const config = options && typeof options === 'object' ? options : {};
    const metadataLoading =
      config.metadataLoading === true ||
      seriesMetadataPendingForDetail(series, backendId);
    const navigation = surface || state;
    navigation.seriesViewKey = series.key;
    navigation.seriesSeasonNumber = selectedSeason ? selectedSeason.number : null;
    const section = surface ? surface.section : sectionFor('series');
    if (!section) return false;
    let view = section.__vdrSuiteSeriesDetail;
    if (!view || view.key !== series.key || view.backendId !== backendId ||
        view.summary.parentNode !== section) {
      const saved = section.__vdrSuiteSeriesRail;
      if (saved && saved.rail.parentNode === section && saved.backendId === backendId) {
        saved.scrollLeft = saved.rail.scrollLeft;
        saved.focused = doc.activeElement;
      }
      section.replaceChildren();
      appendSectionHeading(section, series.title, '← Serien', function () {
        if (surface) {
          if (surface.direct) surface.back();
          else renderSeriesRail(surface.entries, backendId, surface);
        } else renderSeriesRail(state.seriesProjection, state.seriesBackendId || backendId);
      });
      const summary = doc.createElement('div');
      summary.className = 'media-home-series-summary';
      section.appendChild(summary);
      const coverPicker = doc.createElement('div');
      coverPicker.className = 'media-home-series-cover-picker';
      coverPicker.hidden = true;
      section.appendChild(coverPicker);
      const seasonTitle = doc.createElement('h4');
      seasonTitle.className = 'media-home-series-subheading';
      seasonTitle.textContent = 'Staffeln';
      section.appendChild(seasonTitle);
      const seasonRail = doc.createElement('div');
      seasonRail.className = 'media-home-series-season-rail';
      section.appendChild(seasonRail);
      const episodeTitle = doc.createElement('h4');
      episodeTitle.className = 'media-home-series-subheading';
      const episodeRail = doc.createElement('div');
      episodeRail.className = 'media-home-discovery-rail series-episodes';
      view = {key: series.key, backendId: backendId, summary: summary,
        heading: section.children[0].children[1],
        coverPicker: coverPicker, seasonRail: seasonRail,
        episodeTitle: episodeTitle, episodeRail: episodeRail};
      section.__vdrSuiteSeriesDetail = view;
    }
    // Bound controls resolve current owner data, including non-visual Recording changes.
    view.series = series;
    view.selectedSeason = selectedSeason;
    view.metadataLoading = metadataLoading;
    if (view.heading.textContent !== series.title) view.heading.textContent = series.title;
    const detailCount = metadataLoading
      ? String(series.episodes.length) +
        (series.episodes.length === 1 ? ' Folge' : ' Folgen') +
        ' · Staffeln werden geladen …'
      : seriesCountLabel(series);
    const detailPosterUrl =
      seriesCoverPosterUrl(series, backendId);
    const repairTargets = seriesMetadataBackfillTargets(series);
    const summarySignature = JSON.stringify([
      series.title,
      detailPosterUrl,
      detailCount,
      metadataLoading,
      repairTargets.length
    ]);
    if (view.summarySignature !== summarySignature) {
      view.summarySignature = summarySignature;
      view.summary.replaceChildren();
      view.summary.appendChild(createPosterArtwork(
        series.title,
        detailPosterUrl,
        series.title.slice(0, 1)
      ));
      const copy = doc.createElement('div');
      copy.className = 'media-home-series-summary-copy';
      const title = doc.createElement('strong');
      title.textContent = series.title;
      const count = doc.createElement('span');
      count.textContent = detailCount;
      copy.append(title, count);

      const coverButton = doc.createElement('button');
      coverButton.type = 'button';
      coverButton.className =
        'media-home-series-cover-change';
      coverButton.textContent = 'Cover ändern';
      coverButton.disabled = metadataLoading;
      coverButton.addEventListener('click', function () {
        toggleSeriesCoverPicker(
          view,
          backendId
        );
      });

      copy.appendChild(coverButton);
      if (repairTargets.length) {
        const repairButton = doc.createElement('button');
        repairButton.type = 'button';
        repairButton.className = 'media-home-series-cover-change';
        repairButton.textContent = 'Fehlende Folgen-Metadaten ergänzen (' +
          repairTargets.length + ')';
        repairButton.disabled = metadataLoading || view.backfillRunning === true;
        repairButton.addEventListener('click', function () {
          if (view.backfillRunning) return;
          view.backfillRunning = true;
          repairButton.disabled = true;
          const notify = function (message) {
            view.backfillMessage = message;
            if (view.backfillStatus) {
              view.backfillStatus.textContent = message;
              view.backfillStatus.hidden = false;
            }
          };
          backfillSeriesEpisodeMetadata(view.series, backendId, clientApi(),
            notify).then(function (result) {
              notify(result.updated + ' Folgen ergänzt; ' + result.skipped +
                ' bereits zugeordnet/nicht eindeutig; ' + result.failed +
                ' fehlgeschlagen. Aufnahmen bleiben erhalten.');
              if (result.updated > 0) {
                clearSeriesWarm();
                return refresh({reuseWarm: false, retainVisible: true});
              }
            }).catch(function (error) {
              notify('Metadaten-Nachtrag fehlgeschlagen: ' +
                (error && error.message || 'API nicht verfügbar'));
            }).finally(function () {
              view.backfillRunning = false;
              repairButton.disabled = false;
            });
        });
        copy.appendChild(repairButton);
      }
      const repairStatus = doc.createElement('span');
      repairStatus.className = 'media-home-series-metadata-backfill-status';
      repairStatus.setAttribute('role', 'status');
      repairStatus.textContent = view.backfillMessage || '';
      repairStatus.hidden = !view.backfillMessage;
      view.backfillStatus = repairStatus;
      copy.appendChild(repairStatus);
      view.summary.appendChild(copy);
    }

    if (view.coverPicker &&
        !view.coverPicker.hidden) {
      renderSeriesCoverPicker(
        view,
        series,
        backendId
      );
    }

    if (metadataLoading) {
      const loading = doc.createElement('div');
      loading.className = 'media-home-discovery-state';
      loading.setAttribute('role', 'status');
      loading.textContent = 'Staffeln werden geladen …';
      reconcileSeriesChildren(view.seasonRail, [loading]);
      view.episodeTitle.remove();
      view.episodeRail.remove();
      return true;
    }

    const seasons = new Map(Array.from(view.seasonRail.children).map(function (button) {
      return [button.dataset.seasonNumber, button];
    }));
    const nextSeasons = series.seasons.map(function (season) {
      const key = String(season.number);
      let button = seasons.get(key);
      if (!button) {
        button = doc.createElement('button');
        button.type = 'button';
        button.dataset.seasonNumber = key;
        button.addEventListener('click', function () {
          const currentSeason = view.series.seasons.find(function (item) {
            return String(item.number) === button.dataset.seasonNumber;
          });
          renderSeriesDetail(view.series, currentSeason || null, backendId, null, surface);
        });
      }
      const className = 'media-home-series-season' +
        (selectedSeason && selectedSeason.number === season.number ? ' selected' : '');
      if (button.className !== className) button.className = className;
      const label = season.label + ' · ' + String(season.episodes.length) +
        (season.episodes.length === 1 ? ' Folge' : ' Folgen');
      if (button.textContent !== label) button.textContent = label;
      return button;
    });
    reconcileSeriesChildren(view.seasonRail, nextSeasons);
    if (!selectedSeason) {
      view.episodeTitle.remove();
      view.episodeRail.remove();
      return true;
    }
    if (view.episodeTitle.textContent !== selectedSeason.label) view.episodeTitle.textContent = selectedSeason.label;
    if (view.episodeRail.parentNode !== section) section.append(view.episodeTitle, view.episodeRail);
    const episodes = new Map(Array.from(view.episodeRail.children).map(function (card) {
      return [JSON.stringify([card.dataset.backendId, card.dataset.recordingId]), card];
    }));
    const nextEpisodes = selectedSeason.episodes.map(function (member) {
      const recording = member.recording;
      const memberBackend = member.backendId || backendId;
      const id = recordingId(recording);
      const key = JSON.stringify([memberBackend, id]);
      let card = episodes.get(key);
      if (!card) {
        card = doc.createElement('button');
        card.type = 'button';
        card.className = 'media-home-discovery-card recording series-episode';
        card.dataset.recordingId = id;
        card.dataset.backendId = memberBackend;
        card.addEventListener('click', function () {
          const currentMember = card.__vdrSuiteSeriesMember;
          openRecording(currentMember.recording, currentMember.backendId || backendId, {
            backLabel: '← Zurück zur Staffel',
            onClose: function () {
              if (selectedBackendId() !== backendId || !selectShellModule('overview')) return;
              if (surface) {
                if (surface.current()) {
                  const returnedSeries = surface.entries.find(item => item.key === view.key);
                  if (returnedSeries) {
                    const returnedSeason = returnedSeries.seasons.find(item =>
                      view.selectedSeason && item.number === view.selectedSeason.number) || null;
                    renderSeriesDetail(returnedSeries, returnedSeason, backendId, null, surface);
                    if (typeof section.scrollIntoView === 'function')
                      section.scrollIntoView({block:'start', behavior:'auto'});
                  }
                }
                return;
              }
              const currentSeries = state.seriesProjection.find(function (item) {
                return item.key === view.key;
              });
              if (state.seriesBackendId === backendId && !currentSeries) {
                renderSeriesRail(state.seriesProjection, backendId);
                return;
              }
              const returnedSeries = currentSeries || view.series;
              const returnedSeason = returnedSeries.seasons.find(function (item) {
                return view.selectedSeason && item.number === view.selectedSeason.number;
              }) || null;
              renderSeriesDetail(returnedSeries, returnedSeason, backendId);
              const seriesSection = sectionFor('series');
              if (seriesSection && typeof seriesSection.scrollIntoView === 'function') {
                seriesSection.scrollIntoView({block: 'start', behavior: 'auto'});
              }
            }
          });
        });
      }
      card.__vdrSuiteSeriesMember = member;
      const poster = member.posterUrl || recordingPosterUrl(recording);
      const signature = JSON.stringify([
        member.episodeNumber,
        member.episodeEnd,
        member.episodeTitle,
        poster,
        member.seriesHierarchyOverrideAvailable === true,
        member.seriesHierarchyGroupType,
        member.seriesHierarchyGroupLabel,
        member.seriesHierarchyRevision
      ]);
      const failedArtwork = Boolean(poster && card.children[0] &&
        card.children[0].className === 'media-home-discovery-artwork no-artwork');
      if (card.dataset.presentation !== signature || failedArtwork) {
        card.dataset.presentation = signature;
        card.dataset.episodeNumber = String(member.episodeNumber);
        card.replaceChildren();
        card.appendChild(createPosterArtwork(member.episodeTitle, poster, member.episodeTitle.slice(0, 1).toUpperCase()));
        const copy = doc.createElement('span');
        copy.className = 'media-home-discovery-copy';
        const label = doc.createElement('strong');
        label.textContent = seriesEpisodeNumberLabel(member) || member.episodeTitle;
        const detail = doc.createElement('span');
        detail.textContent = member.episodeTitle;
        copy.append(label, detail);
        card.appendChild(copy);

        if (seriesHierarchyCanEdit(member)) {
          ensureSeriesHierarchySimpleUiStyle();
          const hierarchyAction = doc.createElement('span');
          hierarchyAction.className = 'media-home-series-hierarchy-action';
          hierarchyAction.setAttribute('role', 'button');
          hierarchyAction.setAttribute('tabindex', '0');
          hierarchyAction.textContent =
            member.seriesHierarchyOverrideAvailable === true
              ? 'Zuordnung ändern'
              : 'Zuordnen';

          function openHierarchyEditor(event) {
            if (event && typeof event.preventDefault === 'function') event.preventDefault();
            if (event && typeof event.stopPropagation === 'function') event.stopPropagation();
            openSeriesHierarchyEditor(
              card.__vdrSuiteSeriesMember,
              view.series,
              backendId,
              surface
            );
            simplifySeriesHierarchyEditor(surface && surface.section);
          }

          hierarchyAction.addEventListener('click', openHierarchyEditor);
          hierarchyAction.addEventListener('keydown', function (event) {
            const keyName = event && (event.key || event.code);
            if (keyName === 'Enter' || keyName === ' ' || keyName === 'Space') {
              openHierarchyEditor(event);
            }
          });

          card.appendChild(hierarchyAction);
        }
      }
      return card;
    });
    reconcileSeriesChildren(view.episodeRail, nextEpisodes);
    // Newly opened seasons and horizontal scrolling use the same
    // visible-first/adjacent-image coordinator as the folder rails.
    prioritizeInlineRailArtwork(view.episodeRail);
    return true;
  }

  let folderSeriesSurface = null;
  function folderSeriesPath(value) {
    // Same separator and leading-slash normalization as the browse repository.
    return text(value).replace(/\\/g, '/').split('/').filter(Boolean).join('/');
  }

  function isSeriesRootFolder(path) {
    return /^(?:serien|serie|series)$/i.test(folderSeriesPath(path));
  }

  function folderSeriesEntries(path, count, backendId, allowPartial = false, folderId = '') {
    const root = folderSeriesPath(path);
    const expected = Number(count);
    if (!root || !isSeriesRootFolder(root.split('/')[0]) ||
        !Number.isSafeInteger(expected) || expected <= 0 ||
        state.seriesBackendId !== backendId || selectedBackendId() !== backendId) return null;

    const members = [];
    const seen = new Set();
    const prefix = root + '/';
    for (const series of state.seriesProjection) {
      for (const member of series.episodes || []) {
        const recording = member.recording;
        const id = recordingId(recording);
        const path = recordingPath(recording) || recordingBackendNativeId(recording);
        const grouping = recording && recording.seriesGrouping;
        const inFolder = grouping && /^sg1_[0-9a-f]{32}$/.test(text(grouping.groupKey))
          ? Boolean(folderId && Array.isArray(grouping.ancestorFolderIds) &&
              grouping.ancestorFolderIds.includes(folderId))
          : folderSeriesPath(path).startsWith(prefix);
        if (!id || recordingBackendId(recording, backendId) !== backendId ||
            !inFolder || seen.has(id)) continue;
        seen.add(id);
        members.push(member);
      }
    }
    // The genre index and physical recording folder need not have identical
    // membership. Never let that disable a useful canonical Series overview.
    // A direct subfolder replacement still needs complete coverage.
    if (!members.length || (!allowPartial && members.length !== expected)) return null;
    const scoped = buildSeriesProjection(members);
    const canonical = new Map(state.seriesProjection.map(series => [series.key, series]));
    return scoped.map(series => {
      const shared = canonical.get(series.key);
      if (!shared) return series;
      if (shared.episodes.length === series.episodes.length) return shared;
      // Keep the exact same series title and selected image as the upper
      // rail, but retain only in-folder episodes and their season counts.
      return Object.assign({}, shared, {episodes:series.episodes, seasons:series.seasons});
    }).sort((a,b) => a.title.localeCompare(b.title, 'de'));
  }

  function appendOriginalFolderButton(surface) {
    const section = surface.section;
    let button = surface.originalFolderButton;
    if (!button) {
      button = doc.createElement('button');
      button.type = 'button';
      button.className = 'media-home-series-back media-home-series-original-folder';
      button.textContent = 'Alle Aufnahmen im Ordner';
      button.addEventListener('click', function () {
        if (surface.current()) surface.fallback();
      });
      surface.originalFolderButton = button;
    }
    if (button.parentNode !== section) section.appendChild(button);
  }

  function refreshFolderSeries(backendId, settled = false) {
    const surface = folderSeriesSurface;
    if (!surface) return false;
    if (!surface.current()) {
      if (surface.section.isConnected === false || selectedBackendId() !== surface.backendId)
        folderSeriesSurface = null;
      return false;
    }
    if (surface.backendId !== backendId) return false;
    const entries = folderSeriesEntries(surface.path, surface.count(), backendId, !surface.direct, surface.folderId);
    if (!entries || (surface.direct && entries.length !== 1)) {
      // An early auto-open may precede the first genre page. Keep the
      // same explicit Series surface until that existing request finishes.
      if (!surface.direct && !settled && state.seriesFolderSettledBackendId !== backendId) return false;
      folderSeriesSurface = null;
      surface.fallback();
      return false;
    }
    surface.entries = entries;
    const series = entries.find(item => item.key === surface.seriesViewKey);
    if (!series && surface.direct) {
      return renderSeriesDetail(entries[0], null, backendId, null, surface);
    }
    if (!series) return renderSeriesRail(entries, backendId, surface);
    const season = series.seasons.find(item => item.number === surface.seriesSeasonNumber) || null;
    return renderSeriesDetail(series, season, backendId, null, surface);
  }

  function mountFolderSeries(section, path, backendId, options) {
    const config = options || {};
    if (!section || typeof config.current !== 'function' || !config.current() ||
        typeof config.count !== 'function' || typeof config.fallback !== 'function' ||
        typeof config.back !== 'function') return false;
    const root = !config.direct && isSeriesRootFolder(path);
    if (!root && !config.direct) return false;
    const entries = folderSeriesEntries(path, config.count(), backendId, root, text(config.folderId));
    if (!entries && (!root || state.seriesFolderSettledBackendId === backendId)) return false;
    if (config.direct && (!entries || entries.length !== 1)) return false;
    const surface = {section, path, backendId, folderId:text(config.folderId),
      entries:entries || [], direct:config.direct === true,
      count:config.count, current:config.current, fallback:config.fallback, back:config.back,
      seriesViewKey:'', seriesSeasonNumber:null};
    folderSeriesSurface = surface;
    section.__stopFolderSeries = () => {
      if (folderSeriesSurface === surface) folderSeriesSurface = null;
    };
    if (surface.direct) return openSeriesDetail(entries[0], backendId, surface);
    if (entries) return renderSeriesRail(entries, backendId, surface);
    section.replaceChildren();
    appendSectionHeading(section, 'Serien');
    const notice = doc.createElement('div');
    notice.className = 'media-home-discovery-state';
    notice.textContent = 'Serien werden gruppiert …';
    section.appendChild(notice);
    appendOriginalFolderButton(surface);
    return true;
  }

  function folderSeriesCard(entry, backendId) {
    const path = text(entry && (entry.path || entry.folderPath || entry.name));
    const entries = folderSeriesEntries(path, folderEntryCount(entry), backendId, false, text(entry && entry.folderId));
    if (!entries || entries.length !== 1) return null;
    const series = entries[0];
    return {title: series.title, posterUrl:seriesCoverPosterUrl(series, backendId),
      subtitle:seriesCountLabel(series)};
  }

  function applySeriesProjection(recordings, backendId, richMetadataByNativeId, options) {
    const rich = richMetadataByNativeId instanceof Map ? richMetadataByNativeId : null;
    const config = options && typeof options === 'object' ? options : {};
    const members = recordings.map(function (recording) {
      const nativeId = seriesMetadataReadKey(recording);
      return seriesMemberProjection(
        recording,
        rich && nativeId ? rich.get(nativeId) || null : null,
        backendId
      );
    });
    let projection = buildSeriesProjection(members);
    if (config.requireRich === true && rich) {
      projection = projection.filter(function (series) {
        return series.episodes.some(function (member) {
          const nativeId = seriesMetadataReadKey(member.recording);
          return Boolean(nativeId && rich.has(nativeId));
        });
      });
    }
    if (!projection.length && config.requireRich === true) return false;

    state.seriesProjection = projection;
    state.seriesBackendId = backendId;
    refreshFolderSeries(backendId);
    if (!projection.length) {
      state.seriesViewKey = '';
      state.seriesSeasonNumber = null;
      clearRail('series');
      return false;
    }

    if (state.seriesViewKey) {
      const selectedSeries = projection.find(function (series) {
        return series.key === state.seriesViewKey;
      });
      if (selectedSeries) {
        const selectedSeason = state.seriesSeasonNumber === null
          ? null
          : selectedSeries.seasons.find(function (season) {
            return season.number === state.seriesSeasonNumber;
          }) || null;
        return renderSeriesDetail(selectedSeries, selectedSeason, backendId);
      }
    }
    return renderSeriesRail(projection, backendId);
  }

  function invalidateSeriesForHomeExit(generation) {
    if (generation !== state.generation || generation <= 0) return false;
    state.seriesInvalidatedGeneration = generation;
    if (state.refreshInFlight && state.refreshInFlight.generation === generation) {
      state.refreshInFlight.invalidated = true;
    }
    if (state.seriesCompletionInFlight &&
        state.seriesCompletionInFlight.generation === generation) {
      state.seriesCompletionInFlight.invalidated = true;
    }
    return true;
  }

  function current(generation, backendId) {
    const active = homeIsActive();
    if (!active) invalidateSeriesForHomeExit(generation);
    return generation === state.generation &&
      backendId === selectedBackendId() &&
      active;
  }

  function clearSeriesWarm() {
    state.seriesWarmBackendId = '';
    state.seriesWarmCompletedAt = 0;
  }

  function seriesWarm(backendId) {
    const completedAt = Number(state.seriesWarmCompletedAt || 0);
    return Boolean(
      state.seriesProjection.length &&
      state.seriesBackendId === backendId &&
      state.seriesWarmBackendId === backendId &&
      completedAt > 0 &&
      Date.now() - completedAt < SERIES_WARM_TTL_MS
    );
  }

  function markSeriesWarm(backendId) {
    if (!backendId || state.seriesBackendId !== backendId || !state.seriesProjection.length) {
      clearSeriesWarm();
      return false;
    }
    state.seriesWarmBackendId = backendId;
    state.seriesWarmCompletedAt = Date.now();
    return true;
  }

  function reuseWarmSeriesProjection(backendId) {
    const target = host();
    const section = target && typeof target.querySelector === 'function'
      ? target.querySelector('[data-home-discovery-rail="series"]')
      : null;
    if (section) return true;
    return renderSeriesRail(state.seriesProjection, backendId);
  }

  function seriesMetadataComplete(recordings, generation, backendId) {
    const cache = state.seriesMetadataCache;
    if (!cache || cache.generation !== generation || cache.backendId !== backendId) return false;
    if (state.seriesInvalidatedGeneration === generation) return false;
    if (state.refreshInFlight &&
        state.refreshInFlight.generation === generation &&
        state.refreshInFlight.invalidated === true) {
      return false;
    }
    if (state.seriesCompletionInFlight &&
        state.seriesCompletionInFlight.generation === generation &&
        state.seriesCompletionInFlight.invalidated === true) {
      return false;
    }
    const seen = new Set();
    for (let index = 0; index < (recordings || []).length; index += 1) {
      const recording = recordings[index];
      if (recordingBackendId(recording, backendId) !== backendId) continue;
      const nativeId = recordingBackendNativeId(recording);
      if (!nativeId || seen.has(nativeId)) continue;
      seen.add(nativeId);
      if (!cache.resolved.has(nativeId) ||
          cache.failedNativeIds.has(nativeId) ||
          cache.unsettledNativeIds.has(nativeId)) return false;
    }
    return true;
  }

  function cancelSeriesMetadataQueue(cache) {
    if (!cache) return;
    [cache.priorityQueue, cache.queue].forEach(function (queue) {
      if (!Array.isArray(queue)) return;
      while (queue.length) {
        const task = queue.shift();
        cache.inflight.delete(task.nativeId);
        task.resolve(null);
      }
    });
  }

  function seriesMetadataCache(generation, backendId) {
    const existing = state.seriesMetadataCache;
    if (existing && existing.generation === generation && existing.backendId === backendId) {
      return existing;
    }
    cancelSeriesMetadataQueue(existing);
    const cache = {
      generation: generation,
      backendId: backendId,
      resolved: new Map(),
      failedNativeIds: new Set(),
      unsettledNativeIds: new Set(),
      inflight: new Map(),
      representativePromises: new Map(),
      priorityQueue: [],
      queue: [],
      scheduledSeriesKeys: new Set(),
      readySeriesKeys: new Set(),
      active: 0
    };
    state.seriesMetadataCache = cache;
    return cache;
  }

  function seriesMetadataPriorityKey(recording, backendId) {
    const member = seriesMemberProjection(recording, null, backendId);
    return text(member && member.seriesKey);
  }

  function enqueuePrioritySeriesMetadataTask(cache, task) {
    // Preserve FIFO within each class; explicit detail interaction outranks
    // queued Home representative/rail work without interrupting active reads.
    const index = task.foreground
      ? cache.priorityQueue.findIndex(function (entry) { return !entry.foreground; })
      : -1;
    if (index < 0) cache.priorityQueue.push(task);
    else cache.priorityQueue.splice(index, 0, task);
  }

  function promoteSeriesMetadataTask(cache, nativeId, seriesKey, foreground) {
    if (!cache || !nativeId) return false;
    let index = cache.priorityQueue.findIndex(function (task) {
      return task.nativeId === nativeId;
    });
    if (index >= 0) {
      const task = cache.priorityQueue[index];
      if (seriesKey) task.seriesKey = seriesKey;
      if (foreground && !task.foreground) {
        cache.priorityQueue.splice(index, 1);
        task.foreground = true;
        enqueuePrioritySeriesMetadataTask(cache, task);
      }
      return true;
    }
    index = cache.queue.findIndex(function (task) {
      return task.nativeId === nativeId;
    });
    if (index < 0) return false;
    const task = cache.queue.splice(index, 1)[0];
    if (seriesKey) task.seriesKey = seriesKey;
    task.foreground = foreground;
    enqueuePrioritySeriesMetadataTask(cache, task);
    return true;
  }

  function readySeriesRecordings(recordings, generation, backendId) {
    const cache = state.seriesMetadataCache;
    if (!cache || cache.generation !== generation || cache.backendId !== backendId) return [];
    const nativeBySeries = new Map();
    (recordings || []).forEach(function (recording) {
      const key = seriesMetadataPriorityKey(recording, backendId);
      if (!key) return;
      if (!nativeBySeries.has(key)) nativeBySeries.set(key, false);
      if (recordingBackendNativeId(recording)) nativeBySeries.set(key, true);
    });
    const ready = new Set(cache.readySeriesKeys);
    (recordings || []).forEach(function (recording) {
      const nativeId = recordingBackendNativeId(recording);
      if (!nativeId || !cache.resolved.has(nativeId)) return;
      const key = seriesMetadataPriorityKey(recording, backendId);
      if (key) ready.add(key);
    });
    nativeBySeries.forEach(function (hasNativeId, key) {
      if (!hasNativeId) ready.add(key);
    });
    return (recordings || []).filter(function (recording) {
      const key = seriesMetadataPriorityKey(recording, backendId);
      return Boolean(key && ready.has(key));
    });
  }

  function waitForSeriesRepresentatives(client, recordings, backendId, generation) {
    const cache = seriesMetadataCache(generation, backendId);
    const representativeNativeIds = new Map();
    const recordingsByNativeId = new Map();
    (recordings || []).forEach(function (recording) {
      const key = seriesMetadataPriorityKey(recording, backendId);
      if (!key) return;
      if (!representativeNativeIds.has(key)) representativeNativeIds.set(key, []);
      const nativeId = recordingBackendNativeId(recording);
      const nativeIds = representativeNativeIds.get(key);
      if (nativeId && nativeIds.indexOf(nativeId) < 0) {
        nativeIds.push(nativeId);
        recordingsByNativeId.set(nativeId, recording);
      }
    });

    const pending = [];
    representativeNativeIds.forEach(function (nativeIds, seriesKey) {
      if (!nativeIds.length) {
        cache.readySeriesKeys.add(seriesKey);
        return;
      }
      if (cache.readySeriesKeys.has(seriesKey)) return;

      let promise = cache.representativePromises.get(seriesKey);
      if (!promise) {
        cache.scheduledSeriesKeys.add(seriesKey);
        promise = requestSeriesRecordingMetadata(
          client,
          backendId,
          nativeIds[0],
          generation,
          {priority: true, seriesKey: seriesKey, recording: recordingsByNativeId.get(nativeIds[0])}
        );
        cache.representativePromises.set(seriesKey, promise);
      }

      // The scan itself starts only one representative per Series. If that
      // representative is still unresolved after pagination has completed,
      // hedge it with at most one different member so one slow metadata read
      // cannot block progressive Series visibility.
      const fallbackNativeId = nativeIds.find(function (nativeId) {
        return !cache.resolved.has(nativeId) && !cache.inflight.has(nativeId);
      });
      if (fallbackNativeId) {
        const fallback = requestSeriesRecordingMetadata(
          client,
          backendId,
          fallbackNativeId,
          generation,
          {priority: true, seriesKey: seriesKey, recording: recordingsByNativeId.get(fallbackNativeId)}
        );
        pending.push(Promise.race([promise, fallback]));
        return;
      }

      pending.push(promise);
    });
    return Promise.allSettled(pending);
  }

  function pumpSeriesMetadataCache(cache) {
    if (!cache || state.seriesMetadataCache !== cache) return;
    if (!current(cache.generation, cache.backendId)) {
      cancelSeriesMetadataQueue(cache);
      return;
    }
    while (cache.active < SERIES_METADATA_TOTAL_CONCURRENCY &&
           (cache.priorityQueue.length || cache.queue.length)) {
      const task = cache.priorityQueue.length
        ? cache.priorityQueue.shift()
        : cache.queue.shift();
      cache.active += 1;
      readFreshRecordingMetadata(task.client, cache.backendId, task.nativeId, task.recording).then(function (value) {
        const active = current(cache.generation, cache.backendId) &&
          task.seriesRevision === seriesRefreshRevision;
        if (!active) { task.resolve(null); return; }
        const result = value && value.available === true ? value : null;
        cache.failedNativeIds.delete(task.nativeId);
        if (active && value && value.available !== true && value.settled === false) {
          cache.unsettledNativeIds.add(task.nativeId);
        } else {
          cache.unsettledNativeIds.delete(task.nativeId);
        }
        cache.resolved.set(task.nativeId, result);
        if (task.seriesKey) cache.readySeriesKeys.add(task.seriesKey);
        task.resolve(result);
      }).catch(function () {
        if (task.seriesRevision !== seriesRefreshRevision ||
            state.seriesMetadataCache !== cache) { task.resolve(null); return; }
        cache.failedNativeIds.add(task.nativeId);
        cache.unsettledNativeIds.delete(task.nativeId);
        cache.resolved.set(task.nativeId, null);
        if (task.seriesKey) cache.readySeriesKeys.add(task.seriesKey);
        task.resolve(null);
      }).then(function () {
        cache.active = Math.max(0, cache.active - 1);
        cache.inflight.delete(task.nativeId);
        pumpSeriesMetadataCache(cache);
      });
    }
  }

  function requestSeriesRecordingMetadata(client, backendId, nativeId, generation, options) {
    if (!client || typeof client.requestJson !== 'function' || !nativeId) {
      return Promise.resolve(null);
    }
    const cache = seriesMetadataCache(generation, backendId);
    const config = options && typeof options === 'object' ? options : {};
    const seriesKey = text(config.seriesKey);
    const refreshUnsettled = config.refreshUnsettled === true;
    const refreshIncompleteHierarchy =
      config.refreshIncompleteHierarchy === true;

    if (cache.resolved.has(nativeId)) {
      const cached = cache.resolved.get(nativeId);
      const unsettled = !cached ||
        (cached.available !== true && cached.settled === false);
      const cachedMediaType = text(cached && cached.mediaType).toLowerCase();
      const incompleteHierarchy = Boolean(
        cached &&
        cached.available === true &&
        (cachedMediaType === 'series' || cachedMediaType === 'episode') &&
        (
          Number(cached.seasonNumber || 0) <= 0 ||
          Number(cached.episodeNumber || 0) <= 0
        )
      );

      if ((!refreshUnsettled || !unsettled) &&
          (!refreshIncompleteHierarchy || !incompleteHierarchy)) {
        if (seriesKey) cache.readySeriesKeys.add(seriesKey);
        return Promise.resolve(cached);
      }

      cache.resolved.delete(nativeId);
      cache.failedNativeIds.delete(nativeId);
      cache.unsettledNativeIds.delete(nativeId);
    }
    if (cache.inflight.has(nativeId)) {
      const existing = cache.inflight.get(nativeId);
      if (config.priority === true) {
        if (seriesKey) cache.representativePromises.set(seriesKey, existing);
        if (!promoteSeriesMetadataTask(cache, nativeId, seriesKey, config.foreground === true) && seriesKey) {
          existing.then(function () {
            if (state.seriesMetadataCache === cache) cache.readySeriesKeys.add(seriesKey);
          });
        }
      }
      return existing;
    }

    let resolveTask = null;
    const promise = new Promise(function (resolve) {
      resolveTask = resolve;
    });
    const task = {
      client: client,
      nativeId: nativeId,
      recording: config.recording,
      seriesKey: config.priority === true ? seriesKey : '',
      foreground: config.foreground === true,
      seriesRevision: seriesRefreshRevision,
      resolve: resolveTask
    };
    cache.inflight.set(nativeId, promise);
    if (config.priority === true) {
      if (seriesKey) cache.representativePromises.set(seriesKey, promise);
      enqueuePrioritySeriesMetadataTask(cache, task);
    } else {
      cache.queue.push(task);
    }
    pumpSeriesMetadataCache(cache);
    return promise;
  }

  function prefetchSeriesRepresentativeMetadata(client, recordings, backendId, generation, onResolved) {
    if (!client || typeof client.requestJson !== 'function') return [];
    const cache = seriesMetadataCache(generation, backendId);
    const pending = [];
    const embeddedArtworkSeriesKeys = new Set();
    (recordings || []).forEach(function (recording) {
      if (recordingBackendId(recording, backendId) !== backendId) return;
      const embedded = recording.seriesMetadata;
      if (!embedded || embedded.available !== true) return;
      const nativeId = recordingBackendNativeId(recording);
      const key = seriesMetadataPriorityKey(recording, backendId);
      if (nativeId && !cache.resolved.has(nativeId)) cache.resolved.set(nativeId, embedded);
      if (nativeId && key && recordingMetadataPosterUrl(embedded)) {
        embeddedArtworkSeriesKeys.add(key);
        cache.scheduledSeriesKeys.add(key);
        cache.readySeriesKeys.add(key);
      }
    });

    const seenSeriesKeys = new Set();
    (recordings || []).forEach(function (recording) {
      if (recordingBackendId(recording, backendId) !== backendId) return;

      const nativeId = recordingBackendNativeId(recording);
      const seriesKey = seriesMetadataPriorityKey(recording, backendId);
      if (!nativeId || !seriesKey || seenSeriesKeys.has(seriesKey)) return;

      seenSeriesKeys.add(seriesKey);
      // Another episode may already carry the canonical Series poster.
      // Resolve missing episode detail only when the Series is opened.
      if (embeddedArtworkSeriesKeys.has(seriesKey)) return;
      cache.scheduledSeriesKeys.add(seriesKey);
      pending.push(requestSeriesRecordingMetadata(
        client,
        backendId,
        nativeId,
        generation,
        {priority: true, seriesKey: seriesKey, recording: recording}
      ).then(function (value) {
        if (typeof onResolved === 'function' && current(generation, backendId)) {
          onResolved(value, nativeId);
        }
        return value;
      }));
    });

    return pending;
  }

  function prefetchSeriesRecordingMetadata(client, recordings, backendId, generation, onResolved) {
    if (!client || typeof client.requestJson !== 'function') return [];
    const cache = seriesMetadataCache(generation, backendId);
    const seen = new Set();
    const pending = [];
    (recordings || []).forEach(function (recording) {
      if (recordingBackendId(recording, backendId) !== backendId) return;
      const nativeId = recordingBackendNativeId(recording);
      if (!nativeId || seen.has(nativeId)) return;
      seen.add(nativeId);
      const seriesKey = seriesMetadataPriorityKey(recording, backendId);
      const priority = Boolean(seriesKey && !cache.scheduledSeriesKeys.has(seriesKey));
      if (priority) cache.scheduledSeriesKeys.add(seriesKey);
      pending.push(requestSeriesRecordingMetadata(
        client,
        backendId,
        nativeId,
        generation,
        {priority: priority, seriesKey: priority ? seriesKey : '', recording: recording}
      ).then(function (value) {
        if (typeof onResolved === 'function' && current(generation, backendId)) {
          onResolved(value, nativeId);
        }
        return value;
      }));
    });
    return pending;
  }

  function resolvedSeriesMetadata(generation, backendId) {
    const cache = state.seriesMetadataCache;
    const resolved = new Map();
    if (!cache || cache.generation !== generation || cache.backendId !== backendId) return resolved;
    cache.resolved.forEach(function (value, nativeId) {
      if (value && value.available === true) resolved.set(nativeId, value);
    });
    return resolved;
  }

  function fetchAllSeriesRecordings(client, backendId, genreId, generation, onProgress, isRevisionCurrent, cache) {
    const recordings = [];
    const publicRead = typeof client.fetchPublicGenreRecordings === 'function';
    const read = publicRead ? client.fetchPublicGenreRecordings : client.fetchClientGenreRecordings;
    const seen = new Set();
    let expectedTotal = null;
    const scanCurrent = function () {
      return current(generation, backendId) &&
        (typeof isRevisionCurrent !== 'function' || isRevisionCurrent());
    };

    function requestPage(offset) {
      if (!scanCurrent()) return Promise.resolve(null);
      return Promise.resolve(read.call(client, {
        backendId: backendId,
        genreId: genreId,
        limit: SERIES_PAGE_LIMIT,
        offset: offset,
        cache: 'no-store',
        credentials: 'same-origin',
        onPage: function (raw) { if (cache && scanCurrent()) cache.accept(raw); }
      })).then(function (payload) {
        if (!scanCurrent()) return null;
        if (cache && !publicRead) cache.accept(payload);
        if (publicRead) {
          const page = payload && payload.page;
          const items = payload && payload.recordings;
          if (!page || !Array.isArray(items) || !Number.isSafeInteger(page.totalCount) ||
              page.totalCount < 0 || page.offset !== offset || page.limit !== SERIES_PAGE_LIMIT ||
              items.length !== Math.min(SERIES_PAGE_LIMIT, Math.max(0, page.totalCount - offset)) ||
              page.hasMore !== (offset + items.length < page.totalCount) ||
              (expectedTotal !== null && expectedTotal !== page.totalCount) ||
              items.some(item => !isPublicHomeRecording(item) || item.backendId !== backendId ||
                !/^sg1_[0-9a-f]{32}$/.test(text(item.seriesGrouping && item.seriesGrouping.groupKey)))) {
            throw new Error('Ungültige öffentliche Serienseite');
          }
          expectedTotal = page.totalCount;
        }
        return {
          offset: offset,
          payload: payload,
          rawPage: list(payload, 'recordings'),
          recordings: canonicalRecordings(payload, backendId)
        };
      });
    }

    function appendPage(page) {
      if (!page || !scanCurrent()) return false;
      if (publicRead) page.recordings.forEach(function (recording) {
        const id = recordingId(recording);
        if (seen.has(id)) throw new Error('Doppelte öffentliche Serienaufnahme');
        seen.add(id);
      });
      Array.prototype.push.apply(recordings, page.recordings);
      return true;
    }

    function requestSequential(offset) {
      return requestPage(offset).then(function (page) {
        if (!page) return [];
        appendPage(page);
        const nextOffset = offset + page.rawPage.length;
        const total = pageTotal(page.payload, nextOffset);
        const hasMore = pageHasMore(page.payload, nextOffset, total);
        if (typeof onProgress === 'function') {
          onProgress(recordings.slice(), !hasMore || nextOffset >= total);
        }
        if (!hasMore || nextOffset >= total) return recordings;
        if (!page.rawPage.length || nextOffset <= offset) {
          throw new Error('series pagination made no progress');
        }
        return requestSequential(nextOffset);
      });
    }

    return requestPage(0).then(function (firstPage) {
      if (!firstPage) return [];
      appendPage(firstPage);
      const nextOffset = firstPage.rawPage.length;
      const total = pageTotal(firstPage.payload, nextOffset);
      const hasMore = pageHasMore(firstPage.payload, nextOffset, total);
      if (typeof onProgress === 'function') {
        onProgress(recordings.slice(), !hasMore || nextOffset >= total);
      }
      if (!hasMore || nextOffset >= total) return recordings;
      if (!firstPage.rawPage.length || nextOffset <= 0) {
        throw new Error('series pagination made no progress');
      }

      const rawTotal = firstPage.payload && firstPage.payload.total !== undefined
        ? firstPage.payload.total
        : firstPage.payload && firstPage.payload.totalCount;
      const explicitTotal = Number(rawTotal);
      if (!Number.isFinite(explicitTotal) || explicitTotal <= nextOffset) {
        return requestSequential(nextOffset);
      }

      const offsets = [];
      for (let offset = nextOffset; offset < explicitTotal; offset += SERIES_PAGE_LIMIT) {
        offsets.push(offset);
      }

      function requestTailBatch(index) {
        if (!scanCurrent()) return Promise.resolve([]);
        if (index >= offsets.length) {
          if (typeof onProgress === 'function') onProgress(recordings.slice(), true);
          return Promise.resolve(recordings);
        }
        // Bound inventory fan-out so other Home rails and interaction requests
        // can use the transport while the large Series scan completes.
        const batch = offsets.slice(index, index + SERIES_TAIL_PAGE_CONCURRENCY);
        return Promise.all(batch.map(requestPage)).then(function (pages) {
          if (!scanCurrent()) return [];
          // Promise.all preserves offset order even when replies arrive out of order.
          pages.forEach(function (page) {
            if (!page || (!page.rawPage.length && page.offset < explicitTotal)) {
              throw new Error('series pagination made no progress');
            }
            appendPage(page);
          });
          return requestTailBatch(index + batch.length);
        });
      }
      return requestTailBatch(0);
    });
  }

  function fetchBoundedRandomGenreRecordings(client, backendId, genreId, generation) {
    // The production Genre browser already uses this same public membership
    // adapter. Retain the legacy-only client interface for older compositions.
    const read = typeof client.fetchPublicGenreRecordings === 'function'
      ? client.fetchPublicGenreRecordings : client.fetchClientGenreRecordings;
    return Promise.resolve(read.call(client, {
      backendId: backendId,
      genreId: genreId,
      limit: RANDOM_GENRE_LIMIT,
      offset: 0,
      cache: 'no-store',
      credentials: 'same-origin'
    })).then(function (payload) {
      if (!current(generation, backendId)) return [];
      return canonicalRecordings(payload, backendId).slice(0, RANDOM_GENRE_LIMIT);
    });
  }

  function fetchRootFolderProjection(client, backendId, generation, cache, onCategories) {
    const folders = [];
    const rootRecordings = [];
    let publicMode = typeof client.fetchPublicRecordingFolder === 'function';
    let categoriesPublished = false;

    function requestPage(offset) {
      const fetch = publicMode ? client.fetchPublicRecordingFolder : client.fetchClientRecordingFolder;
      let observedPage = false;
      return Promise.resolve(fetch.call(client, {
        backendId: backendId,
        query: Object.assign(publicMode ? {} : {path: ''}, {
          limit: FOLDER_LIMIT,
          offset: offset
        }),
        cache: 'no-store',
        credentials: 'same-origin',
        onPage: function (page) { observedPage = true; if (cache) cache.accept(page); }
      })).then(function (payload) {
        if (!current(generation, backendId)) return {folders: [], rootRecordings: []};
        if (cache && !observedPage) cache.accept(payload);
        if (payload && payload.publicFolder === true) {
          const projection = projectRootFolderPayload(payload, backendId);
          folders.push(...projection.folders);
          rootRecordings.push(...projection.rootRecordings);
          if (!payload.hasMore) return {
            folders: folders,
            rootRecordings: uniqueCanonicalRecordings(rootRecordings, backendId)
          };
          const nextOffset = Number(payload.nextOffset);
          if (!Number.isSafeInteger(nextOffset) || nextOffset <= offset)
            throw new Error('public root folder pagination made no progress');
          if (!categoriesPublished && folders.length && folders.length >= payload.folderCount &&
              typeof onCategories === 'function') {
            categoriesPublished = true;
            onCategories(folders.slice());
          }
          return requestPage(nextOffset);
        }
        publicMode = false;
        const rawPage = list(payload, 'recordings');
        if (offset === 0) {
          const firstProjection = projectRootFolderPayload(payload, backendId);
          Array.prototype.push.apply(folders, firstProjection.folders);
          Array.prototype.push.apply(rootRecordings, firstProjection.rootRecordings);
        } else {
          Array.prototype.push.apply(rootRecordings, canonicalRecordings(payload, backendId));
        }

        const nextOffset = offset + rawPage.length;
        const total = folderRecordingTotal(payload, nextOffset);
        if (nextOffset >= total) {
          return {
            folders: folders,
            rootRecordings: uniqueCanonicalRecordings(rootRecordings, backendId)
          };
        }
        if (!rawPage.length || nextOffset <= offset) {
          throw new Error('root folder pagination made no progress');
        }
        if (offset === 0 && folders.length && typeof onCategories === 'function')
          onCategories(folders.slice());
        return requestPage(nextOffset);
      });
    }

    return requestPage(0);
  }

  function fetchSeriesRecordingMetadata(
    client,
    recordings,
    backendId,
    generation,
    onProgress,
    requestOptions
  ) {
    const resolved = new Map();
    if (!client || typeof client.requestJson !== 'function') {
      return Promise.resolve(resolved);
    }

    const seen = new Set();
    let publishedSize = 0;
    function publishResolved() {
      if (!current(generation, backendId) ||
          typeof onProgress !== 'function' ||
          resolved.size <= publishedSize) {
        return;
      }
      publishedSize = resolved.size;
      onProgress(resolved);
    }

    const pending = [];
    (recordings || []).forEach(function (recording) {
      if (recordingBackendId(recording, backendId) !== backendId) return;
      const nativeId = requestOptions && requestOptions.publicOnDemand === true
        ? seriesMetadataReadKey(recording) : recordingBackendNativeId(recording);
      if (!nativeId || seen.has(nativeId)) return;
      seen.add(nativeId);
      pending.push(requestSeriesRecordingMetadata(
        client,
        backendId,
        nativeId,
        generation,
        Object.assign({}, requestOptions, {recording: recording})
      ).then(function (value) {
        if (current(generation, backendId) && value && value.available === true) {
          resolved.set(nativeId, value);
          publishResolved();
        }
      }));
    });
    return Promise.all(pending).then(function () { return resolved; });
  }

  function startSeriesCompletion(client, recordings, backendId, generation) {
    const entry = {
      backendId: backendId,
      generation: generation,
      invalidated: false,
      promise: null
    };
    state.seriesCompletionInFlight = entry;
    const completion = fetchSeriesRecordingMetadata(
      client,
      recordings,
      backendId,
      generation
    ).then(function () {
      if (!current(generation, backendId) || entry.invalidated === true) {
        return false;
      }
      if (!seriesMetadataComplete(recordings, generation, backendId)) {
        return false;
      }
      const rich = resolvedSeriesMetadata(generation, backendId);
      const rendered = applySeriesProjection(recordings, backendId, rich);
      if (rendered) markSeriesWarm(backendId);
      return rendered;
    }).catch(function () {
      return false;
    });
    entry.promise = completion.then(function (value) {
      if (state.seriesCompletionInFlight === entry) state.seriesCompletionInFlight = null;
      return value;
    }, function () {
      if (state.seriesCompletionInFlight === entry) state.seriesCompletionInFlight = null;
      return false;
    });
    return entry.promise;
  }

  function positionRandomGenreRail() {
    const target = host();
    if (!target || typeof target.querySelector !== 'function' ||
        typeof target.insertBefore !== 'function') return false;
    const recordings = target.querySelector('[data-home-discovery-rail="newly-recorded"]');
    const random = target.querySelector('[data-home-discovery-rail="random-genre"]');
    if (!recordings || !random || recordings === random) return false;
    if (recordings.nextElementSibling === random) return true;
    target.insertBefore(random, recordings.nextElementSibling || null);
    return true;
  }

  function beginCachedRail(rail, title, backendId, generation, extraCurrent) {
    const cache = global.VdrSuiteHomeCache;
    return cache ? cache.begin(rail, backendId, title, function () {
      return current(generation, backendId) &&
        (!extraCurrent || extraCurrent());
    }) : null;
  }

  function cachedRecordingCards(recordings) {
    return recordings.slice(0, 24).map(function (recording) {
      return {id: recordingId(recording), title: recordingTitle(recording),
        subtitle: recordingSubtitle(recording), posterUrl: recordingPosterUrl(recording)};
    });
  }

  function cachedFolderCards(projection) {
    const cards = projection.folders.slice(0, 24).map(function (folder) {
      const path = text(folder.path || folder.folderPath || folder.folderId || folder.name);
      const label = text(folder.name || folder.title) || path.split('/').filter(Boolean).pop() || path;
      const count = folderEntryCount(folder);
      return {id: 'folder:' + path, title: label, subtitle: count > 0 ? String(count) + ' Aufnahmen' : path};
    });
    if (projection.rootRecordings.length) cards.unshift({id: 'root-recordings', title: 'Hauptverzeichnis',
      subtitle: String(projection.rootRecordings.length) + ' Aufnahmen'});
    return cards;
  }

  function fetchNewlyPage(client, backendId, cache) {
    let observed = false;
    const options = {
      query: {backend: backendId, sort: 'startTime', order: 'desc', limit: NEW_LIMIT, offset: 0},
      cache: 'no-store', credentials: 'same-origin',
      onPage: function (payload) { observed = true; if (cache) cache.accept(payload); }
    };
    const fetch = typeof client.fetchPublicHomeNew === 'function'
      ? client.fetchPublicHomeNew : client.fetchClientRecordings;
    return Promise.resolve(fetch.call(client, options)).then(function (payload) {
      if (cache && !observed) cache.accept(payload);
      return payload;
    });
  }

  function updatePublicNewlyCovers(client, backendId, generation) {
    return loadSeriesCoverSettings(client, backendId, generation).then(function () {
      if (!current(generation, backendId)) return false;
      const rail = newlyRecordingRail();
      Array.from(rail && rail.children || []).forEach(function (card) {
        const recording = card && card.__vdrSuiteRecording;
        if (isPublicHomeRecording(recording) && publicNewlyCover(recording, backendId))
          updateNewlyRecordedTile(recording, backendId, null);
      });
      return true;
    }).catch(function () { return false; });
  }

  function loadNewly(client, backendId, generation, options) {
    const config = options && typeof options === 'object' ? options : {};
    const retainVisible = config.retainVisible === true &&
      hasVisibleRail('newly-recorded');
    if (!retainVisible) {
      renderState('newly-recorded', 'Neu aufgenommen', 'Aufnahmen werden geladen …', false);
    }
    const cache = beginCachedRail('newly-recorded', 'Neu aufgenommen', backendId, generation);
    const revision = recordingRefreshRevision;
    return fetchNewlyPage(client, backendId, cache).then(function (payload) {
      if (!current(generation, backendId) ||
          (payload && payload.publicView === 'new' && revision !== recordingRefreshRevision)) {
        if (cache) cache.cancel(); return false;
      }
      const recordings = canonicalRecordings(payload, backendId).slice(0, NEW_LIMIT);
      newlyPublicBackend = payload && payload.publicView === 'new' ? backendId : '';
      if (payload && payload.publicView === 'new') {
        const rendered = renderRecordingRail('newly-recorded', 'Neu aufgenommen', recordings, backendId);
        if (cache) cache.finish(cachedRecordingCards(recordings));
        if (recordings.length) updatePublicNewlyCovers(client, backendId, generation);
        return rendered;
      }
      const richMetadata = new Map();
      const initialRevisions = new Map();
      recordings.forEach(function (recording) {
        const nativeId = recordingBackendNativeId(recording);
        if (nativeId)
          initialRevisions.set(nativeId,
            recordingTileRevisions.get(recordingTileRevisionKey(backendId, nativeId)) || 0);
      });
      const rendered = renderRecordingRail(
        'newly-recorded', 'Neu aufgenommen', recordings, backendId
      );
      if (cache) cache.finish(cachedRecordingCards(recordings));
      if (recordings.length && client && typeof client.requestJson === 'function') {
        // One initial rail render. Subsequent metadata responses update only
        // their own Recording tile. No rail-wide re-render or status polling.
        fetchSeriesRecordingMetadata(
          client, recordings, backendId, generation, function (partial) {
            if (!current(generation, backendId)) return;
            partial.forEach(function (rich, nativeId) {
              if (richMetadata.has(nativeId) ||
                  (recordingTileRevisions.get(recordingTileRevisionKey(backendId, nativeId)) || 0) !==
                    initialRevisions.get(nativeId)) return;
              richMetadata.set(nativeId, rich);
              recordings.forEach(function (recording) {
                if (recordingBackendNativeId(recording) === nativeId)
                  updateNewlyRecordedTile(recording, backendId, rich);
              });
            });
          }, {priority: true}
        ).catch(function () { return false; });
        // Once persisted cover settings arrive, touch only tiles whose
        // effective Series presentation actually has an override.
        loadSeriesCoverSettings(client, backendId, generation)
          .then(function () {
            if (!current(generation, backendId)) return false;
            recordings.forEach(function (recording) {
              const nativeId = recordingBackendNativeId(recording);
              const rich = richMetadata.get(nativeId) || null;
              const initial = seriesMemberProjection(recording, null, backendId);
              const enriched = seriesMemberProjection(recording, rich, backendId);
              if (seriesCoverOverride({key: initial.seriesKey}, backendId) ||
                  seriesCoverOverride({key: enriched.seriesKey}, backendId))
                updateNewlyRecordedTile(recording, backendId, rich);
            });
            return true;
          }).catch(function () { return false; });
      }
      return rendered;
    }).catch(function () {
      if (cache) cache.cancel();
      if (!current(generation, backendId)) return false;
      if (retainVisible) return false;
      renderState(
        'newly-recorded',
        'Neu aufgenommen',
        'Neu aufgenommene Inhalte sind vorübergehend nicht verfügbar.',
        true
      );
      return false;
    });
  }

  function loadRandomGenre(client, backendId, generation, entry, options) {
    const id = text(entry && entry.id);
    const label = genreLabel(entry);
    const config = options && typeof options === 'object' ? options : {};
    const retainVisible = config.retainVisible === true &&
      hasVisibleRail('random-genre');
    if (!id) {
      clearRail('random-genre');
      return Promise.resolve(false);
    }

    function performLoad() {
      if (!current(generation, backendId)) return Promise.resolve(false);

      if (!retainVisible) {
        renderState(
          'random-genre',
          label,
          'Aufnahmen werden geladen …',
          false
        );
        positionRandomGenreRail();
      }

      return fetchBoundedRandomGenreRecordings(
        client,
        backendId,
        id,
        generation
      ).then(function (recordings) {
        if (!current(generation, backendId)) return false;

        if (!recordings.length) {
          clearRail('random-genre');
          return false;
        }

        const rendered = renderRecordingRail(
          'random-genre',
          label,
          recordings,
          backendId
        );
        positionRandomGenreRail();

        // A complete canonical card already contains the presentation
        // needed by this rail. Only incomplete cards need public detail;
        // never fetch cast/gallery data for every already resolved poster.
        const publicItems = recordings.filter(function (recording) {
          if (!isPublicHomeRecording(recording)) return false;
          const card = recording.cardMetadata || {};
          return !recordingPosterUrl(recording) || !text(card.title) ||
            (card.mediaType === 'series' && !text(card.episodeName));
        });
        if (publicItems.length && typeof client.requestJson === 'function') {
          const helpers = global.VdrSuiteFrontendHelpers;
          if (helpers && typeof helpers.publicRecordingMetadataView === 'function') {
            let cursor = 0;
            function worker() {
              if (!current(generation, backendId)) return Promise.resolve();
              const item = publicItems[cursor++];
              if (!item) return Promise.resolve();
              const id = recordingId(item);
              return Promise.resolve().then(function () {
                return client.requestJson('/api/v1/recordings/' + id, {
                  query: {backendId: backendId}, cache: 'no-store',
                  credentials: 'same-origin'
                });
              }).then(function (detail) {
                if (!current(generation, backendId) || !detail ||
                    detail.recordingId !== id || detail.backendId !== backendId) return;
                item.nativeCardMetadata = helpers.publicRecordingMetadataView(detail);
              }).catch(function () {
                // Optional enrichment must not remove a valid list member.
              }).then(worker);
            }
            Promise.all(Array.from({length: Math.min(SERIES_METADATA_CONCURRENCY,
              publicItems.length)}, worker)).then(function () {
                if (!current(generation, backendId)) return;
                renderRecordingRail('random-genre', label, recordings, backendId);
                positionRandomGenreRail();
              });
          }
        }
        const pendingRecordings = recordings.filter(function (recording) {
          return !isPublicHomeRecording(recording) &&
            (!recording.nativeCardMetadata || recording.nativeCardMetadata.available !== true);
        });
        if (pendingRecordings.length && client && typeof client.requestJson === 'function') {
          fetchSeriesRecordingMetadata(
            client,
            pendingRecordings,
            backendId,
            generation,
            function (rich) {
              if (!current(generation, backendId)) return;

              renderRecordingRail(
                'random-genre',
                label,
                recordings,
                backendId,
                {richMetadataByNativeId: rich}
              );
              positionRandomGenreRail();
            }
          ).then(function (rich) {
            if (!current(generation, backendId)) return false;

            renderRecordingRail(
              'random-genre',
              label,
              recordings,
              backendId,
              {richMetadataByNativeId: rich}
            );
            positionRandomGenreRail();
            return true;
          }).catch(function () {
            return false;
          });
        }

        return rendered;
      }).catch(function () {
        if (!current(generation, backendId)) return false;
        if (retainVisible) return false;

        const rendered = renderState(
          'random-genre',
          label,
          'Die Aufnahmen dieses Genres sind vorübergehend nicht verfügbar.',
          true
        );
        positionRandomGenreRail();
        return rendered;
      });
    }

    if (typeof global.setTimeout === 'function') {
      global.setTimeout(function () {
        performLoad();
      }, 0);
      return Promise.resolve(true);
    }

    return performLoad();
  }

  function loadSeries(client, backendId, generation, genreEntries, options) {
    const config = options && typeof options === 'object' ? options : {};
    const seriesRevision = seriesRefreshRevision;
    const seriesCurrent = function () {
      return current(generation, backendId) && seriesRevision === seriesRefreshRevision;
    };
    const seriesGenre = genreEntries.find(function (entry) {
      return text(entry.id).toLowerCase() === 'series';
    });

    if (!seriesGenre) {
      state.seriesFolderSettledBackendId = backendId;
      clearSeriesWarm();
      state.seriesProjection = [];
      state.seriesBackendId = '';
      state.seriesViewKey = '';
      state.seriesSeasonNumber = null;
      refreshFolderSeries(backendId, true);
      clearRail('series');
      return Promise.resolve(false);
    }

    if (client &&
        typeof client.requestJson === 'function') {
      loadSeriesCoverSettings(
        client,
        backendId,
        generation
      );
    }

    if (config.reuseWarm === true && seriesWarm(backendId)) {
      return Promise.resolve(
        reuseWarmSeriesProjection(backendId)
      );
    }

    clearSeriesWarm();
    state.seriesFolderSettledBackendId = '';

    const retainProjection =
      state.seriesBackendId === backendId &&
      state.seriesProjection.length > 0;

    if (!retainProjection) {
      state.seriesViewKey = '';
      state.seriesSeasonNumber = null;
      renderState(
        'series',
        'Serien',
        'Serien werden gruppiert …',
        false
      );
    }

    const cache = beginCachedRail('series', 'Serien', backendId, generation, seriesCurrent);
    return fetchAllSeriesRecordings(
      client,
      backendId,
      text(seriesGenre.id),
      generation,
      function (recordings, complete) {
        if (!seriesCurrent()) return;
        // The authoritative completion path below groups the final inventory.
        if (!recordings.length || complete) return;

        if (!retainProjection) {
          applySeriesProjection(
            recordings,
            backendId
          );
          if (cache) cache.dismiss(true);
        }
      },
      seriesCurrent,
      cache
    ).then(function (recordings) {
      if (!seriesCurrent()) { if (cache) cache.cancel(); return false; }
      state.seriesFolderSettledBackendId = backendId;
      if (!recordings.length) {
        if (cache) cache.finish([]);
        clearSeriesWarm();
        state.seriesProjection = [];
        state.seriesBackendId = '';
        state.seriesViewKey = '';
        state.seriesSeasonNumber = null;
        refreshFolderSeries(backendId, true);
        clearRail('series');
        // A successful empty collection is settled, not a failed load.
        return true;
      }

      // Domain-only invalidations carry no IDs. Compare canonical Series
      // membership to discover freshly imported episodes without a Home reload.
      const oldNativeIds = new Set();
      if (config.sse === true && state.seriesBackendId === backendId) {
        state.seriesProjection.forEach(function (series) {
          (series.episodes || []).forEach(function (member) {
            const id = recordingBackendNativeId(member.recording);
            if (id) oldNativeIds.add(id);
          });
        });
      }
      const explicitNativeIds = new Set(config.changedNativeIds || []);
      const changedRecordings = config.sse === true
        ? recordings.filter(function (recording) {
            const id = recordingBackendNativeId(recording);
            return id && (explicitNativeIds.has(id) || !oldNativeIds.has(id));
          })
        : [];

      // Membership/counts are authoritative as soon as the canonical list
      // returns; a slow metadata read must not delay the Series rail.
      const rendered = applySeriesProjection(
        recordings,
        backendId,
        resolvedSeriesMetadata(generation, backendId)
      );

      if (cache) cache.finish(state.seriesProjection.slice(0, 24).map(function (series) {
        return {id: series.key, title: series.title, subtitle: seriesCountLabel(series),
          posterUrl: seriesCoverPosterUrl(series, backendId)};
      }));
      if (rendered && seriesCurrent()) markSeriesWarm(backendId);
      if (recordings.every(isPublicHomeRecording)) {
        // Keep the immediate compact projection, then repair incomplete groups
        // through the existing bounded, authenticated metadata owner.
        const incomplete = state.seriesProjection.filter(function (series) {
          return !seriesCoverPosterUrl(series, backendId) || !series.nativeMetadataAvailable ||
            series.needsTitleRepair;
        });
        const representatives = incomplete.map(function (series) {
          const candidates = series.episodes.filter(function (item) {
            return item && item.recording && seriesMetadataReadKey(item.recording);
          });
          // During catalog recovery the first episode may not have metadata
          // yet. Prefer a confirmed member from the same authoritative group
          // instead of wasting the one bounded representative read.
          const member = candidates.find(function (item) {
            return item.nativeMetadataAvailable;
          }) || candidates[0];
          return member && member.recording;
        }).filter(Boolean);
        if (representatives.length) {
          fetchSeriesRecordingMetadata(client, representatives, backendId, generation,
            function () {
              if (seriesCurrent()) applySeriesProjection(recordings, backendId,
                resolvedSeriesMetadata(generation, backendId));
            }, {priority: true, publicOnDemand: true, refreshUnsettled: true});
        }
        return rendered;
      }

      if (client && typeof client.requestJson === 'function') {
        // Scoped corrections already have an authoritative fresh read below.
        // Do not schedule a second representative read for the same native ID.
        const representativeRecordings = explicitNativeIds.size
          ? recordings.filter(function (recording) {
              return !explicitNativeIds.has(recordingBackendNativeId(recording));
            })
          : recordings;
        prefetchSeriesRepresentativeMetadata(
          client, representativeRecordings, backendId, generation,
          function () {
            if (!seriesCurrent()) return;
            applySeriesProjection(
              recordings,
              backendId,
              resolvedSeriesMetadata(generation, backendId)
            );
          }
        );

        if (changedRecordings.length) {
          return Promise.allSettled(changedRecordings.map(function (recording) {
            const nativeId = recordingBackendNativeId(recording);
            if (!explicitNativeIds.has(nativeId)) {
              // Fresh member: reuse the bounded existing metadata queue.
              return requestSeriesRecordingMetadata(
                client, backendId, nativeId, generation,
                {priority: true, seriesKey: seriesMetadataPriorityKey(recording, backendId), recording: recording}
              );
            }
            // Known metadata mutation: bypass cached native presentation.
            const readChangedMetadata = typeof config.readChangedMetadata === 'function'
              ? config.readChangedMetadata
              : function (id, item) { return readFreshRecordingMetadata(client, backendId, id, item); };
            return readChangedMetadata(nativeId, recording).then(function (metadata) {
              if (!seriesCurrent() || !metadata) return false;
              const cache = seriesMetadataCache(generation, backendId);
              cache.failedNativeIds.delete(nativeId);
              if (metadata.available === true) {
                cache.resolved.set(nativeId, metadata);
                cache.unsettledNativeIds.delete(nativeId);
              } else if (metadata.settled === false) {
                // Keep a last confirmed projection, but remember that the
                // provider still owes a terminal result.
                if (!cache.resolved.has(nativeId)) cache.resolved.set(nativeId, null);
                cache.unsettledNativeIds.add(nativeId);
              } else {
                // Not-found is terminal too; stop showing a provisional
                // hierarchy as loading after the authoritative negative result.
                cache.resolved.set(nativeId, null);
                cache.unsettledNativeIds.delete(nativeId);
              }
              return true;
            }).catch(function () {
              if (seriesCurrent()) {
                const cache = seriesMetadataCache(generation, backendId);
                cache.failedNativeIds.add(nativeId);
              }
              return false;
            });
          })).then(function () {
            if (!seriesCurrent()) return false;
            return applySeriesProjection(
              recordings,
              backendId,
              resolvedSeriesMetadata(generation, backendId)
            );
          });
        }
      }
      return rendered;
    }).catch(function () {
      if (cache) cache.cancel();
      if (!seriesCurrent()) return false;

      clearSeriesWarm();
      state.seriesFolderSettledBackendId = backendId;

      if (retainProjection) {
        refreshFolderSeries(backendId, true);
        return false;
      }

      state.seriesProjection = [];
      state.seriesBackendId = '';
      state.seriesViewKey = '';
      state.seriesSeasonNumber = null;
      refreshFolderSeries(backendId, true);

      renderState(
        'series',
        'Serien',
        'Serien sind vorübergehend nicht verfügbar.',
        true
      );
      return false;
    });
  }

  function loadGenres(client, backendId, generation) {
    const options = arguments.length > 3 && arguments[3] && typeof arguments[3] === 'object'
      ? arguments[3]
      : {};
    const retainVisible = options.retainVisible === true &&
      hasVisibleRail('genres');
    if (!retainVisible) {
      renderState('genres', 'Genres', 'Genres werden geladen …', false);
    }
    const cache = beginCachedRail('genres', 'Genres', backendId, generation);
    let receivedPage = false;
    return Promise.resolve(client.fetchClientGenres({
      backendId: backendId,
      scope: 'recordings',
      locale: 'de',
      cache: 'no-store',
      credentials: 'same-origin',
      onPage: function (page) {
        receivedPage = true;
        if (cache) cache.accept(page);
      }
    })).then(function (payload) {
      if (!current(generation, backendId)) { if (cache) cache.cancel(); return false; }
      const entries = canonicalGenres(payload);
      if (cache) {
        if (!receivedPage) cache.accept(payload);
        cache.finish(entries.slice(0, GENRE_LIMIT).map(function (entry) {
          return {id: text(entry.id), title: genreLabel(entry), subtitle: String(Number(entry.count || 0)) + ' Aufnahmen'};
        }));
      }
      renderGenreRail(entries.slice(0, GENRE_LIMIT), backendId);
      const randomGenre = selectRandomGenre(entries, generation, Math.random());
      if (!randomGenre) clearRail('random-genre');
      return Promise.allSettled([
        randomGenre
          ? loadRandomGenre(client, backendId, generation, randomGenre, {
              retainVisible: options.retainVisible === true
            })
          : Promise.resolve(false)
      ]).then(function () { return true; });
    }).catch(function () {
      if (cache) cache.cancel();
      if (!current(generation, backendId)) return false;
      if (retainVisible) return false;
      state.randomGenreGeneration = generation;
      state.randomGenreId = '';
      clearRail('random-genre');
      renderState(
        'genres',
        'Genres',
        'Genres sind vorübergehend nicht verfügbar.',
        true
      );
      return false;
    });
  }

  function scheduleRandomFolderInline(entries, backendId, generation, randomValue) {
    const selected = selectRandomFolder(entries, generation, randomValue);
    if (!selected) return false;
    const selectedPath = text(selected.path || selected.folderPath || selected.folderId || selected.name);

    function openSelectedFolder() {
      if (!current(generation, backendId)) return false;
      const bootstrap = global.VdrSuiteHomeRecordingDiscoveryBootstrap;
      if (!bootstrap || typeof bootstrap.installMouseDrag !== 'function' ||
          typeof bootstrap.openRandomFolderInline !== 'function') return false;
      bootstrap.installMouseDrag();
      const section = sectionFor('folders');
      if (!section || typeof section.querySelectorAll !== 'function') return false;
      const cards = section.querySelectorAll('.media-home-discovery-card.folder');
      let selectedCard = null;
      Array.prototype.some.call(cards, function (card) {
        if (text(card && card.dataset && card.dataset.folderPath) !== selectedPath) return false;
        selectedCard = card;
        return true;
      });
      if (!selectedCard) return false;
      if (selectedCard.classList &&
          typeof selectedCard.classList.contains === 'function' &&
          selectedCard.classList.contains('inline-selected')) return true;
      if (typeof selectedCard.getAttribute === 'function' &&
          selectedCard.getAttribute('aria-expanded') === 'true') return true;
      bootstrap.openRandomFolderInline(selectedCard);
      return true;
    }

    if (typeof global.setTimeout === 'function') {
      global.setTimeout(openSelectedFolder, 0);
      return true;
    }
    return openSelectedFolder();
  }

  function loadFolders(client, backendId, generation, options) {
    const config = options && typeof options === 'object' ? options : {};
    const retainVisible = config.retainVisible === true &&
      hasVisibleRail('folders');
    if (!retainVisible) {
      renderState('folders', 'Aufnahmeordner', 'Aufnahmeordner werden geladen …', false);
    }
    const cache = beginCachedRail('folders', 'Aufnahmeordner', backendId, generation);
    let partial = false;
    return fetchRootFolderProjection(client, backendId, generation, cache, function (folders) {
      if (retainVisible || !current(generation, backendId)) return;
      // The first root page owns category entries. Never expose a partial
      // root-recording group or persist an incomplete projection.
      if (cache) cache.dismiss();
      state.folderProjection = {folders: folders, rootRecordings: []};
      state.folderBackendId = backendId;
      partial = renderFolderRail(folders, [], backendId);
      if (partial) scheduleRandomFolderInline(folders, backendId, generation, Math.random());
    }).then(function (projection) {
      if (!current(generation, backendId)) { if (cache) cache.cancel(); return false; }
      if (cache) cache.finish(cachedFolderCards(projection));
      state.folderProjection = projection;
      state.folderBackendId = backendId;
      const rendered = renderFolderRail(
        projection.folders,
        projection.rootRecordings,
        backendId
      );
      if (rendered && !partial) {
        scheduleRandomFolderInline(
          projection.folders,
          backendId,
          generation,
          Math.random()
        );
      }
      return rendered;
    }).catch(function () {
      if (cache) cache.cancel();
      if (!current(generation, backendId)) return false;
      if (retainVisible) return false;
      if (partial) {
        const target = sectionFor('folders');
        if (target) {
          const notice = doc.createElement('p');
          notice.className = 'media-home-discovery-state media-home-root-tail-notice error';
          notice.setAttribute('role', 'status');
          notice.textContent = 'Hauptverzeichnis ist vorübergehend nicht vollständig verfügbar.';
          target.appendChild(notice);
        }
        return false;
      }
      state.folderProjection = {folders: [], rootRecordings: []};
      state.folderBackendId = '';
      state.randomFolderGeneration = generation;
      state.randomFolderPath = '';
      renderState(
        'folders',
        'Aufnahmeordner',
        'Aufnahmeordner sind vorübergehend nicht verfügbar.',
        true
      );
      return false;
    });
  }

  function refresh(options) {
    if (!homeIsActive()) return Promise.resolve(false);
    const client = clientApi();
    const backendId = selectedBackendId();
    // Public Home must not depend on private Client API methods being
    // present. Keep the existing compatibility composition independently.
    if (!client ||
        (typeof client.fetchPublicHomeNew !== 'function' && typeof client.fetchClientRecordings !== 'function') ||
        typeof client.fetchClientGenres !== 'function' ||
        (typeof client.fetchPublicGenreRecordings !== 'function' && typeof client.fetchClientGenreRecordings !== 'function') ||
        (typeof client.fetchPublicRecordingFolder !== 'function' && typeof client.fetchClientRecordingFolder !== 'function')) {
      return Promise.resolve(false);
    }
    const config = options && typeof options === 'object' ? options : {};
    if (config.coalesce === true && state.refreshInFlight &&
        state.refreshInFlight.backendId === backendId &&
        state.refreshInFlight.generation === state.generation &&
        state.refreshInFlight.invalidated !== true) {
      return state.refreshInFlight.promise;
    }
    if (config.coalesce === true && state.seriesCompletionInFlight &&
        state.seriesCompletionInFlight.backendId === backendId &&
        state.seriesCompletionInFlight.generation === state.generation &&
        state.seriesCompletionInFlight.invalidated !== true &&
        state.seriesInvalidatedGeneration !== state.generation) {
      return state.seriesCompletionInFlight.promise;
    }
    const generation = ++state.generation;
    state.loadedBackendId = backendId;
    state.homeReadyBackendId = '';
    state.homeReadyGeneration = -1;
    state.homeReadyFence = null;
    // The existing shared SSE/cache owner tracks recording-domain changes
    // even while another module is visible. All four rails share that domain.
    const cache = global.VdrSuiteHomeCache;
    const captureFence = function () {
      return cache && typeof cache.captureRailFence === 'function'
        ? cache.captureRailFence('series', backendId) : null;
    };
    const initialFence = captureFence();
    const recordingRevision = recordingRefreshRevision;
    const seriesRevision = seriesRefreshRevision;
    const entry = {
      backendId: backendId,
      generation: generation,
      invalidated: false,
      promise: null
    };
    const loads = [
      loadNewly(client, backendId, generation, {
        retainVisible: config.retainVisible === true
      }),
      loadGenres(client, backendId, generation, {
        reuseWarm: config.reuseWarm === true,
        retainVisible: config.retainVisible === true
      }),
      loadSeries(client, backendId, generation, [{id: 'series'}], {
        reuseWarm: config.reuseWarm === true
      }),
      loadFolders(client, backendId, generation, {
        retainVisible: config.retainVisible === true
      })
    ];
    const loadPromise = Promise.allSettled(loads).then(function (results) {
      // Rendering an error notice is not a successful data load. Preserve
      // the public refresh completion contract, but do not certify a failed
      // generation as warm on the next existing Home activation.
      const complete = results.every(function (result) {
        return result.status === 'fulfilled' && result.value === true;
      });
      if (complete && generation === state.generation &&
          backendId === selectedBackendId() &&
          homeIsActive()) {
        state.homeReadyBackendId = backendId;
        state.homeReadyGeneration = generation;
        if (recordingRevision === recordingRefreshRevision &&
            seriesRevision === seriesRefreshRevision &&
            (!initialFence || initialFence())) {
          state.homeReadyFence = initialFence || captureFence();
        }
      }
      return true;
    });
    entry.promise = loadPromise.then(function (value) {
      if (state.refreshInFlight === entry) state.refreshInFlight = null;
      return value;
    }, function (error) {
      if (state.refreshInFlight === entry) state.refreshInFlight = null;
      throw error;
    });
    state.refreshInFlight = entry;
    return entry.promise;
  }

  // The committed recordings feed carries exact native identities when
  // available. Only unknown/inventory changes require a canonical list diff;
  // neither kind of SSE event remounts the Home rails.
  let recordingSource = null;
  let recordingSequence = 0;
  let recordingConnectionSequence = 0;
  let recordingDisconnected = false;
  let newlyPublicBackend = '';
  let recordingRefreshPending = false;
  let recordingRefreshScheduled = false;
  let recordingRefreshRevision = 0;
  let seriesRefreshRevision = 0;
  let seriesRefreshPending = false;
  let seriesRefreshScheduled = false;
  const seriesChangedNativeIds = new Set();
  let seriesChangeBackendId = '';
  const recordingTileRevisions = new Map();

  // On reconnect/resume, revalidate only previously unresolved metadata.
  // Normal completion comes from the existing recordings feed, which carries
  // both Found and NotFound commits from the Core enrichment worker.
  function scopeSeriesChanges() {
    const backendId = selectedBackendId();
    if (seriesChangeBackendId !== backendId) {
      seriesChangedNativeIds.clear();
      seriesChangeBackendId = backendId;
    }
  }

  function retainUnsettledSeriesChanges(inFlightOnly) {
    scopeSeriesChanges();
    const cache = state.seriesMetadataCache;
    if (!cache || cache.backendId !== selectedBackendId() ||
        cache.generation !== state.generation) return false;
    const ids = new Set(cache.inflight.keys());
    if (!inFlightOnly) {
      cache.unsettledNativeIds.forEach(id => ids.add(id));
      cache.failedNativeIds.forEach(id => ids.add(id));
    }
    ids.forEach(function (id) { seriesChangedNativeIds.add(id); });
    return ids.size > 0;
  }

  // Revalidate only canonical Series membership and its affected metadata.
  function scheduleSeriesChangeRefresh() {
    if (!seriesRefreshPending || seriesRefreshScheduled ||
        !homeIsActive() || (doc && doc.hidden)) return;
    seriesRefreshScheduled = true;
    Promise.resolve().then(function () {
      seriesRefreshScheduled = false;
      if (!seriesRefreshPending || !homeIsActive() || (doc && doc.hidden)) return;
      seriesRefreshPending = false;
      const client = clientApi();
      if (!client || (typeof client.fetchPublicGenreRecordings !== 'function' &&
          typeof client.fetchClientGenreRecordings !== 'function')) return;
      // Keep IDs until this revision has actually read back. A newer event
      // supersedes the older batch, but must carry its still-unconsumed IDs.
      scopeSeriesChanges();
      const changedNativeIds = Array.from(seriesChangedNativeIds);
      const backendId = selectedBackendId();
      const generation = state.generation;
      const revision = seriesRefreshRevision;
      // Share one fresh promise per ID across the two existing consumers.
      // Reconnect may have many unsettled IDs; bound its readback fan-out.
      const reads = new Map();
      const queued = [];
      let active = 0;
      const batchCurrent = function () {
        return current(generation, backendId) && revision === seriesRefreshRevision;
      };
      function pump() {
        while (active < SERIES_METADATA_TOTAL_CONCURRENCY && queued.length) {
          const task = queued.shift();
          if (!batchCurrent()) { task.resolve(null); continue; }
          active += 1;
          readFreshRecordingMetadata(client, backendId, task.nativeId, task.recording)
            .then(task.resolve, task.reject).finally(function () {
              active -= 1;
              pump();
            });
        }
      }
      function readChangedMetadata(nativeId, recording) {
        if (!reads.has(nativeId)) {
          const promise = new Promise(function (resolve, reject) {
            queued.push({nativeId: nativeId, recording: recording, resolve: resolve, reject: reject});
          });
          reads.set(nativeId, promise);
          pump();
        }
        return reads.get(nativeId);
      }
      if (newlyPublicBackend !== backendId) changedNativeIds.forEach(function (id) {
        refreshSpecificRecording(id, backendId, generation, readChangedMetadata);
      });
      clearSeriesWarm();
      loadSeries(client, backendId, generation, [{id: 'series'}], {
        sse: true,
        changedNativeIds: changedNativeIds,
        readChangedMetadata: readChangedMetadata
      }).then(function (rendered) {
        if (rendered && batchCurrent()) {
          changedNativeIds.forEach(function (id) { seriesChangedNativeIds.delete(id); });
        }
      });
    });
  }

  function recordingTileRevisionKey(backendId, nativeId) {
    return backendId + '\u001f' + nativeId;
  }

  function newlyRecordingRail() {
    const target = host();
    const section = target && typeof target.querySelector === 'function'
      ? target.querySelector('[data-home-discovery-rail="newly-recorded"]')
      : null;
    return directChildWithClass(section, 'media-home-discovery-rail');
  }

  function readFreshRecordingMetadata(client, backendId, nativeId, recording) {
    if (!client || typeof client.requestJson !== 'function') return Promise.resolve(null);
    // Reuse the canonical ID already projected by the Recording query/folder
    // owner. Never scan the inventory per metadata task or retry a denied
    // Public-v1 detail through the native compatibility transport.
    const publicCard = hasPublicRecordingIdentity(recording);
    if (publicCard && (recordingBackendId(recording) !== backendId ||
        recordingId(recording) !== nativeId))
      return Promise.reject(new Error('Ungültige öffentliche Aufnahme-Identität.'));
    const publicId = publicCard ? recordingId(recording) :
      recording && recordingBackendId(recording) === backendId &&
      recordingBackendNativeId(recording) === nativeId &&
      [recording.publicRecordingId, recording.recordingId, recording.id].map(text).find(function (id) {
        return /^rec_[0-9a-f]{32}$/.test(id);
      });
    if (publicId) {
      return Promise.resolve().then(function () {
        return client.requestJson('/api/v1/recordings/' + publicId, {
          query: {backendId: backendId}, cache: 'no-store', credentials: 'same-origin'
        });
      }).then(function (detail) {
        const helpers = global.VdrSuiteFrontendHelpers;
        if (!detail || detail.recordingId !== publicId || detail.backendId !== backendId ||
            !helpers || typeof helpers.publicRecordingMetadataView !== 'function')
          throw new Error('Ungültige öffentliche Aufnahme-Metadaten.');
        return helpers.publicRecordingMetadataView(detail);
      });
    }
    // Native-only historical cards still need the existing compatibility
    // transport until their identity has been reconciled. No new fallback
    // is introduced for a failed Public-v1 request.
    return Promise.resolve().then(function () {
      return client.requestJson('/api/vdr/recordings/metadata', {
        query: {backend: backendId, backendNativeId: nativeId},
        cache: 'no-store',
        credentials: 'same-origin'
      });
    });
  }

  function refreshSpecificRecording(nativeId, backendId, expectedGeneration, readChangedMetadata) {
    const client = clientApi();
    const rail = newlyRecordingRail();
    const card = rail && Array.from(rail.children || []).find(function (entry) {
      const recording = entry && entry.__vdrSuiteRecording;
      return text(entry && entry.dataset && entry.dataset.backendId) === backendId &&
        recordingBackendNativeId(recording) === nativeId;
    });
    if (!card || !client || typeof client.requestJson !== 'function')
      return Promise.resolve(false);
    const revisionKey = recordingTileRevisionKey(backendId, nativeId);
    const revision = (recordingTileRevisions.get(revisionKey) || 0) + 1;
    recordingTileRevisions.set(revisionKey, revision);
    const read = typeof readChangedMetadata === 'function'
      ? readChangedMetadata(nativeId, card.__vdrSuiteRecording)
      : readFreshRecordingMetadata(client, backendId, nativeId, card.__vdrSuiteRecording);
    return read.then(function (rich) {
      if (!current(expectedGeneration, backendId) ||
          recordingTileRevisions.get(revisionKey) !== revision ||
          !rich || rich.available !== true) return false;
      const recording = card.__vdrSuiteRecording;
      if (recordingBackendNativeId(recording) !== nativeId) return false;
      return updateNewlyRecordedTile(recording, backendId, rich);
    }).catch(function () { return false; });
  }

  // Legacy domain-only events cannot identify a Recording. Reconcile one
  // canonical snapshot, touching only genuinely added/changed/removed tiles.
  // Never rerun refresh(), loadGenres(), loadSeries() or loadFolders() here.
  function reconcileNewlyRecordingSnapshot(backendId, generation, revision) {
    const client = clientApi();
    if (!client || (typeof client.fetchPublicHomeNew !== 'function' &&
        typeof client.fetchClientRecordings !== 'function'))
      return Promise.resolve(false);
    const cacheOwner = global.VdrSuiteHomeCache;
    const cache = cacheOwner ? cacheOwner.begin('newly-recorded', backendId, 'Neu aufgenommen',
      function () { return current(generation, backendId) && revision === recordingRefreshRevision; }, false) : null;
    return fetchNewlyPage(client, backendId, cache).then(function (payload) {
      if (!current(generation, backendId) ||
          revision !== recordingRefreshRevision) { if (cache) cache.cancel(); return false; }
      const recordings = canonicalRecordings(payload, backendId).slice(0, NEW_LIMIT);
      newlyPublicBackend = payload && payload.publicView === 'new' ? backendId : '';
      if (cache) cache.finish(cachedRecordingCards(recordings));
      if (payload && payload.publicView === 'new') {
        const rendered = renderRecordingRail('newly-recorded', 'Neu aufgenommen', recordings, backendId);
        if (recordings.length) updatePublicNewlyCovers(client, backendId, generation);
        return rendered;
      }
      const rail = newlyRecordingRail();
      if (!rail) return renderRecordingRail(
        'newly-recorded', 'Neu aufgenommen', recordings, backendId
      );
      const previous = new Map();
      Array.from(rail.children || []).forEach(function (card) {
        if (card && card.__vdrSuiteRecording)
          previous.set(recordingCardKey(card.__vdrSuiteRecording, backendId), card);
      });
      const cards = [];
      const changed = [];
      recordings.forEach(function (recording) {
        const identity = recordingCardKey(recording, backendId);
        const old = previous.get(identity);
        if (old && JSON.stringify(old.__vdrSuiteRecording) === JSON.stringify(recording)) {
          cards.push(old);
          return;
        }
        const card = old || doc.createElement('button');
        card.type = 'button';
        card.className = 'media-home-discovery-card recording';
        const nativeId = recordingBackendNativeId(recording);
        if (nativeId) {
          const key = recordingTileRevisionKey(backendId, nativeId);
          recordingTileRevisions.set(key, (recordingTileRevisions.get(key) || 0) + 1);
        }
        const projected = recordingMetadataProjection(recording, null, backendId, true);
        updateRecordingCard(card, recording, backendId, projected);
        cards.push(card);
        if (nativeId) changed.push(nativeId);
      });
      reconcileDiscoveryChildren(rail, cards);
      changed.forEach(function (nativeId) {
        refreshSpecificRecording(nativeId, backendId, generation);
      });
      return true;
    }).catch(function () { if (cache) cache.cancel(); return false; });
  }

  function scheduleRecordingChangeRefresh() {
    if (!recordingRefreshPending || recordingRefreshScheduled ||
        !homeIsActive() || (doc && doc.hidden)) return;
    recordingRefreshScheduled = true;
    Promise.resolve().then(function () {
      recordingRefreshScheduled = false;
      if (!recordingRefreshPending || !homeIsActive() || (doc && doc.hidden)) return;
      recordingRefreshPending = false;
      const generation = state.generation;
      const revision = ++recordingRefreshRevision;
      reconcileNewlyRecordingSnapshot(selectedBackendId(), generation, revision);
    });
  }

  function stopRecordingChanges() {
    if (recordingSource) {
      recordingSource.close();
      recordingSource = null;
      // Catch up after returning, even if the finite feed has rolled over.
      recordingRefreshPending = true;
      if (retainUnsettledSeriesChanges() || seriesChangedNativeIds.size ||
          (doc && doc.hidden)) seriesRefreshPending = true;
    }
    recordingRefreshRevision += 1;
    seriesRefreshRevision += 1;
  }

  function subscribeRecordingChanges() {
    const client = clientApi();
    if (recordingSource || !homeIsActive() || (doc && doc.hidden) ||
        !client || typeof client.createClientLiveUpdateSource !== 'function') return;
    const source = client.createClientLiveUpdateSource();
    if (!source) return;
    recordingSource = source;
    scopeSeriesChanges();
    source.onopen = function () {
      if (recordingSource !== source) return;
      recordingConnectionSequence = 0;
      if (recordingDisconnected) {
        recordingDisconnected = false;
        if (retainUnsettledSeriesChanges() || seriesChangedNativeIds.size) {
          seriesRefreshRevision += 1;
          seriesRefreshPending = true;
          scheduleSeriesChangeRefresh();
        }
      }
    };
    source.addEventListener('update', function (event) {
      if (recordingSource !== source) return;
      let data;
      try { data = JSON.parse(event.data); } catch (_) { return; }
      const sequence = Number(data && data.sequenceNumber);
      if (!Number.isSafeInteger(sequence) || sequence < 1) return;
      recordingConnectionSequence = Math.max(recordingConnectionSequence, sequence);
      if (sequence <= recordingSequence) return;
      recordingSequence = sequence;
      if (String(data.backendId || 'default') !== selectedBackendId() ||
          !Array.isArray(data.changedDomains) ||
          !data.changedDomains.includes('recordings')) return;
      const ids = Array.isArray(data.recordingNativeIds)
        ? data.recordingNativeIds.filter(function (value) {
            return typeof value === 'string' && value.length > 0;
          })
        : [];
      // A public page has no native identities. Reconcile its one canonical
      // window on each coalesced recording event, including insert/delete;
      // the existing DOM owner preserves every unaffected card and image.
      if (!ids.length || newlyPublicBackend === selectedBackendId() ||
          (typeof client.fetchPublicHomeNew === 'function' && !newlyRecordingRail())) {
        recordingRefreshPending = true;
        scheduleRecordingChangeRefresh();
      }
      // This revision fences older in-flight metadata reads. Carry their
      // identities forward, but do not reread unrelated settled/pending IDs.
      retainUnsettledSeriesChanges(true);
      seriesRefreshRevision += 1;
      seriesRefreshPending = true;
      ids.forEach(function (id) { seriesChangedNativeIds.add(id); });
      scheduleSeriesChangeRefresh();
    });
    source.addEventListener('resync', function () {
      if (recordingSource !== source) return;
      recordingSequence = 0;
      recordingConnectionSequence = 0;
      retainUnsettledSeriesChanges();
      recordingRefreshPending = true;
      scheduleRecordingChangeRefresh();
      seriesRefreshRevision += 1;
      seriesRefreshPending = true;
      scheduleSeriesChangeRefresh();
    });
    source.onerror = function () {
      if (recordingSource !== source) return;
      recordingDisconnected = true;
      // Cursor replay handles ordinary reconnects; only previously unresolved
      // metadata is revalidated once when the connection returns.
      if (recordingConnectionSequence > 0 && recordingConnectionSequence < recordingSequence) {
        recordingSequence = recordingConnectionSequence;
        retainUnsettledSeriesChanges();
        recordingRefreshPending = true;
        scheduleRecordingChangeRefresh();
        seriesRefreshRevision += 1;
        seriesRefreshPending = true;
        scheduleSeriesChangeRefresh();
      }
    };
    scheduleRecordingChangeRefresh();
    scheduleSeriesChangeRefresh();
  }

  function refreshForHome() {
    subscribeRecordingChanges();
    const backendId = selectedBackendId();
    if (state.homeReadyBackendId === backendId &&
        state.homeReadyGeneration === state.generation) {
      if (state.seriesInvalidatedGeneration === state.generation) {
        state.seriesInvalidatedGeneration = -1;
      }
      return Promise.resolve(true);
    }
    return refresh({reuseWarm: true, coalesce: true});
  }

  function armLazyLoad() {
    if (state.armed) return true;
    if (!host()) return false;
    state.armed = true;
    global.setTimeout(function () {
      if (!state.armed) return;
      state.armed = false;
      refreshForHome();
    }, 0);
    return true;
  }

  function scheduleForHome() {
    if (!homeIsActive()) { stopRecordingChanges(); return; }
    subscribeRecordingChanges();
    const backendId = selectedBackendId();
    if (state.loadedBackendId && state.loadedBackendId !== backendId) {
      seriesRefreshRevision += 1;
      seriesRefreshPending = false;
      seriesChangedNativeIds.clear();
      state.generation += 1;
      state.loadedBackendId = '';
      state.homeReadyBackendId = '';
      state.homeReadyGeneration = -1;
      state.homeReadyFence = null;
      state.refreshInFlight = null;
      state.seriesCompletionInFlight = null;
      clearSeriesWarm();
      state.seriesProjection = [];
      state.seriesBackendId = '';
      state.seriesViewKey = '';
      state.seriesSeasonNumber = null;
      state.seriesFolderSettledBackendId = '';
      state.seriesCoverBackendId = '';
      state.seriesCoverSettingsLoaded = false;
      state.seriesCoverOverrides = new Map();
      state.seriesCoverSettingsInFlight = null;
      state.folderProjection = {folders: [], rootRecordings: []};
      state.folderBackendId = '';
      state.randomGenreGeneration = -1;
      state.randomGenreId = '';
      clearRandomGenreCardReuse();
      state.randomFolderGeneration = -1;
      state.randomFolderPath = '';
    }
    if (state.observer) {
      state.observer.disconnect();
      state.observer = null;
    }
    state.armed = false;
    armLazyLoad();
  }

  function installStyles() {
    if (!doc || !doc.head || doc.getElementById('vdr-suite-recording-discovery-style')) return;
    const style = doc.createElement('style');
    style.id = 'vdr-suite-recording-discovery-style';
    style.textContent =
      '.media-home-discovery{min-width:0;padding-bottom:.3rem}' +
      '.media-home-discovery-rail{display:grid;grid-auto-flow:column;grid-auto-columns:minmax(11rem,15rem);gap:.8rem;overflow-x:auto;padding:0 1rem 1.1rem;scroll-snap-type:x proximity;overscroll-behavior-inline:contain}' +
      '.media-home-discovery-card{scroll-snap-align:start;min-width:0;border:1px solid rgba(148,163,184,.2);border-radius:.95rem;background:rgba(15,23,42,.76);color:#e2e8f0;text-align:left;overflow:hidden;padding:0;cursor:pointer}' +
      '.media-home-discovery-card:focus-visible,.media-home-series-season:focus-visible,.media-home-series-back:focus-visible{outline:3px solid rgba(125,211,252,.86);outline-offset:2px}' +
      '.media-home-discovery-artwork{display:grid;place-items:center;width:100%;aspect-ratio:2/3;background:linear-gradient(135deg,#1e293b,#334155);font-size:2rem;font-weight:800}' +
      '.media-home-discovery-artwork img{display:block;width:100%;height:100%;object-fit:cover}' +
      '.media-home-discovery-copy{display:grid;gap:.25rem;padding:.7rem}.media-home-discovery-copy strong{color:#f8fafc}.media-home-discovery-copy span{color:#94a3b8;font-size:.8rem}' +
      '.media-home-discovery-card.genre,.media-home-discovery-card.folder,.media-home-discovery-card.folder-root{min-height:7rem;padding:.35rem;background:linear-gradient(145deg,rgba(30,41,59,.88),rgba(2,6,23,.94))}' +
      '.media-home-discovery-state{margin:0 1rem 1rem;padding:1rem;border:1px solid rgba(148,163,184,.16);border-radius:.9rem;color:#94a3b8;background:rgba(15,23,42,.5)}' +
      '.media-home-discovery-state.error{border-color:rgba(239,68,68,.48);color:#fecaca}' +
      '.media-home-series-heading{display:flex;align-items:center;gap:.7rem}.media-home-series-back{border:1px solid rgba(148,163,184,.25);border-radius:.7rem;background:rgba(15,23,42,.78);color:#e2e8f0;padding:.5rem .65rem;cursor:pointer}' +
      '.media-home-series-summary{display:grid;grid-template-columns:minmax(5rem,7rem) 1fr;gap:1rem;align-items:center;margin:0 1rem 1rem}.media-home-series-summary .media-home-discovery-artwork{border-radius:.8rem;overflow:hidden}.media-home-series-summary-copy{display:grid;gap:.35rem}.media-home-series-summary-copy strong{font-size:1.1rem;color:#f8fafc}.media-home-series-summary-copy span{color:#94a3b8}' +
      '.media-home-series-subheading{margin:.4rem 1rem .65rem;color:#f8fafc;font-size:1rem}.media-home-series-season-rail{display:flex;gap:.6rem;overflow-x:auto;padding:0 1rem 1rem}.media-home-series-season{flex:0 0 auto;border:1px solid rgba(148,163,184,.25);border-radius:.75rem;background:rgba(30,41,59,.86);color:#e2e8f0;padding:.65rem .8rem;cursor:pointer}.media-home-series-season.selected{border-color:rgba(125,211,252,.72);background:rgba(30,64,175,.45)}' +
      '.media-home-series-cover-change,.media-home-series-cover-action{width:max-content;border:1px solid rgba(125,211,252,.38);border-radius:.7rem;background:rgba(30,64,175,.32);color:#e0f2fe;padding:.48rem .68rem;cursor:pointer}.media-home-series-cover-change:disabled{opacity:.45;cursor:wait}' +
      '.media-home-series-cover-search{display:flex;gap:.55rem;align-items:center;margin:.65rem 0}.media-home-series-cover-search input{min-width:14rem;flex:1 1 22rem;padding:.58rem .7rem;border:1px solid rgba(148,163,184,.45);border-radius:.6rem;background:#0f172a;color:#f8fafc}.media-home-series-cover-results{display:grid;grid-template-columns:repeat(auto-fill,minmax(10rem,1fr));gap:.75rem;margin-top:.75rem}.media-home-series-cover-search-result{display:flex;flex-direction:column;overflow:hidden;padding:0;border:1px solid rgba(148,163,184,.28);border-radius:.8rem;background:rgba(15,23,42,.9);color:#f8fafc;text-align:left;cursor:pointer}.media-home-series-cover-search-result img{display:block;width:100%;aspect-ratio:2/3;object-fit:cover;background:#111827}.media-home-series-cover-search-result>span{display:flex;flex-direction:column;gap:.2rem;padding:.55rem}.media-home-series-cover-search-result small{color:#94a3b8}.media-home-series-cover-search-result:disabled{opacity:.55;cursor:wait}' +
      '.media-home-series-cover-picker{margin:0 1rem 1rem;padding:.8rem;border:1px solid rgba(148,163,184,.2);border-radius:.9rem;background:rgba(2,6,23,.72)}.media-home-series-cover-picker[hidden]{display:none!important}.media-home-series-cover-heading{display:flex;gap:.55rem;align-items:center;flex-wrap:wrap;margin-bottom:.7rem}.media-home-series-cover-heading h4{margin:0 auto 0 0;color:#f8fafc}.media-home-series-cover-status{min-height:1.3rem;margin-bottom:.55rem;color:#94a3b8}' +
      '.media-home-series-cover-rail{display:grid;grid-auto-flow:column;grid-auto-columns:minmax(7rem,9rem);gap:.7rem;overflow-x:auto;padding-bottom:.45rem}.media-home-series-cover-candidate{overflow:hidden;padding:0;border:2px solid transparent;border-radius:.8rem;background:rgba(15,23,42,.88);color:#e2e8f0;cursor:pointer;text-align:left}.media-home-series-cover-candidate.selected{border-color:#7dd3fc}.media-home-series-cover-candidate .media-home-discovery-artwork{border-radius:0}.media-home-series-cover-candidate>span{display:block;padding:.45rem .5rem;font-size:.72rem}' +
      '@media(max-width:46rem){.media-home-discovery-rail{grid-auto-columns:minmax(42vw,11rem);padding:0 .78rem 1rem}.media-home-discovery-state{margin:0 .78rem 1rem}.media-home-series-summary{margin:0 .78rem 1rem}.media-home-series-subheading{margin-left:.78rem;margin-right:.78rem}.media-home-series-season-rail{padding-left:.78rem;padding-right:.78rem}}';
    doc.head.appendChild(style);
  }

  function install() {
    if (!doc) return false;
    installStyles();
    if (canonicalBackendSelected()) armLazyLoad();
    if (typeof doc.addEventListener === 'function') {
      doc.addEventListener(HOME_RESUME_EVENT, function () {
        if (state.homeReadyBackendId === selectedBackendId() &&
            state.homeReadyGeneration === state.generation &&
            state.homeReadyFence && state.homeReadyFence()) {
          // A channel-only navigation does not invalidate recording data.
          // Keep the mounted cards and their images; the existing subscriber
          // still resumes any outstanding scoped recording work.
          refreshForHome();
          return;
        }
        subscribeRecordingChanges();
        state.homeReadyBackendId = '';
        state.homeReadyGeneration = -1;
        state.homeReadyFence = null;
        clearSeriesWarm();
        Promise.resolve(refresh({
          reuseWarm: false,
          retainVisible: true,
          coalesce: true
        })).catch(function () { return false; });
      });
      doc.addEventListener('visibilitychange', function () {
        if (doc.hidden || !homeIsActive()) stopRecordingChanges();
        else subscribeRecordingChanges();
      });
      doc.addEventListener('click', function (event) {
        const target = event && event.target;
        if (!target || typeof target.closest !== 'function') return;
        const moduleTarget = target.closest('.module-tab[data-module], [data-brand-module]');
        const requestedModule = text(
          moduleTarget && moduleTarget.dataset &&
          (moduleTarget.dataset.module || moduleTarget.dataset.brandModule)
        );
        if (requestedModule && requestedModule !== 'overview') {
          stopRecordingChanges();
          clearRandomGenreCardReuse();
          invalidateSeriesForHomeExit(state.generation);
          return;
        }
        if (target.closest('#backends')) {
          global.setTimeout(scheduleForHome, 0);
        }
      });
    }
    return true;
  }

  // History is an independent Home module. Share only artwork scheduling,
  // not the recording discovery lifecycle or data owner.
  global.VdrSuiteHomeArtwork = Object.freeze({deferImage: deferHomeArtworkImage});

  global.VdrSuiteHomeRecordingDiscovery = Object.freeze({
    install: install,
    refresh: refresh,
    prioritizeVisibleArtwork: prioritizeVisibleArtwork,
    prioritizeInlineRailArtwork: prioritizeInlineRailArtwork,
    deferHomeArtworkImage: deferHomeArtworkImage,
    reuseHomePreviewArtwork: reuseHomePreviewArtwork,
    mountFolderSeries: mountFolderSeries,
    folderSeriesCard: folderSeriesCard,
    _test: Object.freeze({
      selectedBackendId: selectedBackendId,
      canonicalRecordings: canonicalRecordings,
      canonicalGenres: canonicalGenres,
      canonicalFolders: canonicalFolders,
      embeddedLeafRecording: embeddedLeafRecording,
      projectRootFolderPayload: projectRootFolderPayload,
      uniqueCanonicalRecordings: uniqueCanonicalRecordings,
      selectRandomGenre: selectRandomGenre,
      selectRandomFolder: selectRandomFolder,
      folderEntryCount: folderEntryCount,
      genreLabel: genreLabel,
      recordingPosterUrl: recordingPosterUrl,
      recordingMetadataPosterUrl: recordingMetadataPosterUrl,
      recordingMetadataProjection: recordingMetadataProjection,
      recordingBackendNativeId: recordingBackendNativeId,
      canonicalSeriesPath: canonicalSeriesPath,
      seriesMemberProjection: seriesMemberProjection,
      buildSeriesProjection: buildSeriesProjection,
      missingSeriesEpisodeMetadata: missingSeriesEpisodeMetadata,
      seriesMetadataBackfillTargets: seriesMetadataBackfillTargets,
      backfillSeriesEpisodeMetadata: backfillSeriesEpisodeMetadata,
      seriesHierarchyOverride: seriesHierarchyOverride,
      applySeriesHierarchyOverride: applySeriesHierarchyOverride,
      seriesEpisodeNumberLabel: seriesEpisodeNumberLabel,
      requestSeriesHierarchyOverride: requestSeriesHierarchyOverride,
      setSeriesCoverSettingsSnapshot: setSeriesCoverSettingsSnapshot,
      seriesCoverPosterUrl: seriesCoverPosterUrl,
      seriesCoverStorageKey: seriesCoverStorageKey,
      seriesCoverCandidateImageUrl: seriesCoverCandidateImageUrl,
      searchSeriesCoverCandidates: searchSeriesCoverCandidates,
      loadSeriesCoverSeasons: loadSeriesCoverSeasons,
      applySeriesProjection: applySeriesProjection,
      fetchAllSeriesRecordings: fetchAllSeriesRecordings,
      fetchBoundedRandomGenreRecordings: fetchBoundedRandomGenreRecordings,
      fetchRootFolderProjection: fetchRootFolderProjection,
      fetchSeriesRecordingMetadata: fetchSeriesRecordingMetadata,
      requestSeriesRecordingMetadata: requestSeriesRecordingMetadata,
      prefetchSeriesRecordingMetadata: prefetchSeriesRecordingMetadata,
      prefetchSeriesRepresentativeMetadata: prefetchSeriesRepresentativeMetadata,
      resolvedSeriesMetadata: resolvedSeriesMetadata,
      readySeriesRecordings: readySeriesRecordings,
      waitForSeriesRepresentatives: waitForSeriesRepresentatives,
      seriesMetadataComplete: seriesMetadataComplete,
      seriesWarm: seriesWarm,
      refreshForHome: refreshForHome,
      renderRecordingRail: renderRecordingRail,
      renderFolderRail: renderFolderRail,
      renderSeriesRail: renderSeriesRail,
      renderSeriesDetail: renderSeriesDetail,
      folderSeriesEntries: folderSeriesEntries,
      positionRandomGenreRail: positionRandomGenreRail,
      scheduleRandomFolderInline: scheduleRandomFolderInline,
      openRecording: openRecording,
      openFolder: openFolder,
      openGenre: openGenre,
      loadNewly: loadNewly,
      loadRandomGenre: loadRandomGenre,
      loadGenres: loadGenres,
      loadFolders: loadFolders,
      armLazyLoad: armLazyLoad
    })
  });

  if (doc) {
    if (doc.readyState === 'loading') {
      doc.addEventListener('DOMContentLoaded', install, {once: true});
    } else {
      install();
    }
  }
}(window));