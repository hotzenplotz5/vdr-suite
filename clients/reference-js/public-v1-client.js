'use strict';

(function (root, factory) {
  const exported = factory(root);

  if (typeof module === 'object' && module.exports) {
    module.exports = exported;
  }

  if (root) {
    root.VdrSuitePublicV1Client = exported;
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function (root) {
  class VdrSuitePublicClientError extends Error {
    constructor(path, status, payload, response) {
      const detail = payload && typeof payload === 'object'
        ? (payload.detail || payload.title || payload.message || payload.code)
        : null;
      super(detail ? String(detail) : ('HTTP ' + String(status) + ' from ' + path));
      this.name = 'VdrSuitePublicClientError';
      this.path = path;
      this.status = Number(status) || 0;
      this.code = payload && payload.code ? String(payload.code) : 'http_error';
      this.requestId = payload && payload.requestId
        ? String(payload.requestId)
        : headerValue(response, 'X-Request-ID');
      this.correlationId = payload && payload.correlationId
        ? String(payload.correlationId)
        : headerValue(response, 'X-Correlation-ID');
      this.payload = payload && typeof payload === 'object' ? payload : null;
    }
  }

  function headerValue(response, name) {
    if (!response || !response.headers || typeof response.headers.get !== 'function') {
      return null;
    }
    const value = response.headers.get(name);
    return value === null || value === undefined || value === '' ? null : String(value);
  }

  function copyHeaders(source) {
    const headers = {};
    if (!source) return headers;

    if (typeof source.forEach === 'function') {
      source.forEach(function (value, name) {
        headers[name] = value;
      });
      return headers;
    }

    Object.keys(source).forEach(function (name) {
      headers[name] = source[name];
    });
    return headers;
  }

  function normalizeBaseUrl(value) {
    if (value === undefined || value === null || value === '') return '';
    const text = String(value);
    if (text.indexOf('?') >= 0 || text.indexOf('#') >= 0) {
      throw new Error('baseUrl must not contain query or fragment');
    }
    return text.replace(/\/+$/, '');
  }

  function buildUrl(baseUrl, path) {
    return baseUrl + path;
  }

  function parseJsonBody(response) {
    return response.text().then(function (text) {
      if (text === '') return null;
      try {
        return JSON.parse(text);
      } catch (error) {
        throw new Error('Invalid JSON response');
      }
    });
  }

  function isPublicClientError(error) {
    return error instanceof VdrSuitePublicClientError
      || Boolean(error && error.name === 'VdrSuitePublicClientError');
  }

  function backendQuery(query) {
    if (query === undefined || query === null) return '';
    if (typeof query !== 'object' || Array.isArray(query)) {
      throw new Error('backend query must be an object');
    }

    const allowed = new Set(['limit', 'cursor', 'sort', 'order']);
    Object.keys(query).forEach(function (key) {
      if (!allowed.has(key)) {
        throw new Error('unsupported backend query field: ' + key);
      }
    });

    const params = new URLSearchParams();

    if (query.limit !== undefined) {
      if (!Number.isInteger(query.limit) || query.limit < 1 || query.limit > 100) {
        throw new Error('backend query limit must be an integer from 1 to 100');
      }
      params.set('limit', String(query.limit));
    }

    if (query.cursor !== undefined) {
      if (typeof query.cursor !== 'string' || query.cursor === '') {
        throw new Error('backend query cursor must be a non-empty string');
      }
      params.set('cursor', query.cursor);
    }

    if (query.sort !== undefined) {
      if (query.sort !== 'backendId') {
        throw new Error('backend query sort must be backendId');
      }
      params.set('sort', query.sort);
    }

    if (query.order !== undefined) {
      if (query.order !== 'asc') {
        throw new Error('backend query order must be asc');
      }
      params.set('order', query.order);
    }

    const encoded = params.toString();
    return encoded === '' ? '' : ('?' + encoded);
  }



  function deviceCollectionQuery(query) {
    if (query === undefined || query === null) return '';
    if (typeof query !== 'object' || Array.isArray(query)) {
      throw new Error('Device collection query must be an object');
    }
    const allowed = new Set(['limit', 'cursor']);
    Object.keys(query).forEach(function(key) {
      if (!allowed.has(key)) throw new Error('unsupported Device query: ' + key);
    });
    const params = new URLSearchParams();
    if (query.limit !== undefined) {
      if (!Number.isInteger(query.limit) || query.limit < 1 || query.limit > 100)
        throw new Error('Device limit must be 1..100');
      params.set('limit', String(query.limit));
    }
    if (query.cursor !== undefined) {
      if (typeof query.cursor !== 'string' ||
          !/^dv1_[A-Za-z0-9_.-]{1,128}$/.test(query.cursor))
        throw new Error('Device cursor is invalid');
      params.set('cursor', query.cursor);
    }
    const result = params.toString();
    return result ? '?' + result : '';
  }

  function accountQuery(query) {
    if (query === undefined || query === null) return '';
    if (typeof query !== 'object' || Array.isArray(query)) {
      throw new Error('account query must be an object');
    }

    const allowed = new Set(['limit', 'cursor', 'sort', 'order']);
    Object.keys(query).forEach(function (key) {
      if (!allowed.has(key)) {
        throw new Error('unsupported account query field: ' + key);
      }
    });

    const params = new URLSearchParams();

    if (query.limit !== undefined) {
      if (!Number.isInteger(query.limit) || query.limit < 1 || query.limit > 100) {
        throw new Error('account query limit must be an integer from 1 to 100');
      }
      params.set('limit', String(query.limit));
    }

    if (query.cursor !== undefined) {
      if (typeof query.cursor !== 'string' || query.cursor === '') {
        throw new Error('account query cursor must be a non-empty string');
      }
      params.set('cursor', query.cursor);
    }

    if (query.sort !== undefined) {
      if (query.sort !== 'accountId') {
        throw new Error('account query sort must be accountId');
      }
      params.set('sort', query.sort);
    }

    if (query.order !== undefined) {
      if (query.order !== 'asc') {
        throw new Error('account query order must be asc');
      }
      params.set('order', query.order);
    }

    const encoded = params.toString();
    return encoded === '' ? '' : ('?' + encoded);
  }



  function channelQuery(query) {
    if (!query || typeof query !== 'object' || Array.isArray(query)) {
      throw new Error('channel query must be an object');
    }

    const allowed = new Set(['backendIds', 'limit', 'cursor', 'sort', 'order', 'view']);
    Object.keys(query).forEach(function (key) {
      if (!allowed.has(key)) {
        throw new Error('unsupported channel query field: ' + key);
      }
    });

    if (!Array.isArray(query.backendIds)
        || query.backendIds.length < 1
        || query.backendIds.length > 16) {
      throw new Error('channel query backendIds must contain 1 to 16 backends');
    }

    const parts = [];
    query.backendIds.forEach(function (backendId) {
      if (typeof backendId !== 'string' || backendId === '') {
        throw new Error('channel query backendIds must contain non-empty strings');
      }
      parts.push('backendId=' + encodeURIComponent(backendId));
    });

    if (query.view !== undefined) {
      if (query.view !== 'catalog' || query.backendIds.length !== 1 ||
          ['limit','cursor','sort','order'].some(key => query[key] !== undefined)) {
        throw new Error('Channel catalog requires one backend and no paging or sorting options');
      }
      return '?' + parts.concat('view=catalog').join('&');
    }

    if (query.limit !== undefined) {
      if (!Number.isInteger(query.limit) || query.limit < 1 || query.limit > 100) {
        throw new Error('channel query limit must be an integer from 1 to 100');
      }
      parts.push('limit=' + String(query.limit));
    }

    if (query.cursor !== undefined) {
      if (typeof query.cursor !== 'string' || query.cursor === '') {
        throw new Error('channel query cursor must be a non-empty string');
      }
      parts.push('cursor=' + encodeURIComponent(query.cursor));
    }

    if (query.sort !== undefined) {
      if (query.sort !== 'backendId,channelId' &&
          query.sort !== 'backendId,channelNumber,channelId') {
        throw new Error('unsupported Channel collection ordering');
      }
      parts.push('sort=' + query.sort);
    }

    if (query.order !== undefined) {
      if (query.order !== 'asc') {
        throw new Error('channel query order must be asc');
      }
      parts.push('order=asc');
    }

    return '?' + parts.join('&');
  }




  // F3: Public-v1 read-only EPG and search queries. No browser-private fallback.
  function f3CanonicalId(value, label, maxLength) {
    if (typeof value !== 'string' || value.length > maxLength ||
        !/^[A-Za-z0-9._-]+$/.test(value)) {
      throw new Error(label + ' must be a canonical identifier');
    }
    return value;
  }

  function f3UnixSeconds(value, label) {
    const text = typeof value === 'number' && Number.isSafeInteger(value)
      ? String(value) : value;
    if (typeof text !== 'string' || !/^[1-9][0-9]{9,11}$/.test(text)) {
      throw new Error(label + ' must be Unix seconds (10..12 digits)');
    }
    return text;
  }

  function f3EpgEventQuery(query) {
    if (!query || typeof query !== 'object' || Array.isArray(query) ||
        Object.keys(query).some(key => !['backendId','channelId','eventId'].includes(key)))
      throw new Error('EPG event requires exact backend, channel and event IDs');
    const backend = f3CanonicalId(query.backendId, 'EPG backendId', 128);
    const eventIdentity = (value) => {
      if (typeof value !== 'string' || !/^[A-Za-z0-9._:-]{1,160}$/.test(value))
        throw new Error('Invalid EPG event identity');
      return value;
    };
    return '?backendId=' + backend + '&channelId=' + eventIdentity(query.channelId) +
      '&eventId=' + eventIdentity(query.eventId);
  }

  function f3EpgGenreQuery(query, events) {
    const allowed = ['backendId','locale','limit','offset','fromTime','untilTime'];
    if (events) allowed.push('contentClass','genreId');
    if (!query || typeof query !== 'object' || Array.isArray(query) ||
        Object.keys(query).some(key => !allowed.includes(key)))
      throw new Error('Invalid EPG genre query');
    const fields = ['backendId=' + f3CanonicalId(query.backendId, 'EPG backendId', 128)];
    if (events) {
      if (!['movie','series','documentary','sports'].includes(query.contentClass))
        throw new Error('Invalid EPG contentClass');
      fields.push('contentClass=' + query.contentClass);
      if (query.genreId !== undefined) {
        if (query.contentClass !== 'movie') throw new Error('genreId requires movie');
        fields.push('genreId=' + f3CanonicalId(query.genreId, 'EPG genreId', 128));
      }
    }
    if (query.locale !== undefined) {
      if (!['de','en'].includes(query.locale)) throw new Error('Invalid EPG locale');
      fields.push('locale=' + query.locale);
    }
    if (query.fromTime !== undefined || query.untilTime !== undefined) {
      const from = f3UnixSeconds(query.fromTime, 'EPG genre fromTime');
      const until = f3UnixSeconds(query.untilTime, 'EPG genre untilTime');
      if (Number(until) <= Number(from) || Number(until) - Number(from) > 604800)
        throw new Error('Invalid EPG genre window');
      fields.push('fromTime=' + from, 'untilTime=' + until);
    }
    for (const [key, min, max] of [['limit',1,events ? 48 : 30],['offset',0,1000000]]) {
      if (query[key] === undefined) continue;
      if (!Number.isInteger(query[key]) || query[key] < min || query[key] > max)
        throw new Error('Invalid EPG genre ' + key);
      fields.push(key + '=' + query[key]);
    }
    return '?' + fields.join('&');
  }

  function f3EpgQuery(query, window) {
    if (!query || typeof query !== 'object' || Array.isArray(query))
      throw new Error('Public EPG query must be an object');
    const permitted = window
      ? ['backendId', 'channelId', 'fromTime', 'untilTime', 'limit', 'cursor']
      : ['backendId', 'channelId', 'fromTime', 'limit'];
    Object.keys(query).forEach(function (field) {
      if (!permitted.includes(field))
        throw new Error('unsupported Public EPG query field: ' + field);
    });
    const backend = f3CanonicalId(query.backendId, 'EPG backendId', 128);
    const channel = f3CanonicalId(query.channelId, 'EPG channelId', 256);
    const from = f3UnixSeconds(query.fromTime, 'EPG fromTime');
    const fields = [
      'backendId=' + encodeURIComponent(backend),
      'channelId=' + encodeURIComponent(channel),
      'fromTime=' + from
    ];
    if (window) {
      const until = f3UnixSeconds(query.untilTime, 'EPG untilTime');
      if (Number(until) <= Number(from))
        throw new Error('EPG untilTime must follow fromTime');
      fields.push('untilTime=' + until);
    }
    if (query.limit !== undefined) {
      const maximum = window ? 192 : 2;
      if (!Number.isInteger(query.limit) ||
          query.limit < 1 || query.limit > maximum)
        throw new Error('EPG limit must be an integer from 1 to ' + maximum);
      fields.push('limit=' + query.limit);
    }
    if (window && query.cursor !== undefined) {
      if (typeof query.cursor !== 'string' ||
          query.cursor.length < 5 || query.cursor.length > 4200)
        throw new Error('EPG cursor must be a non-empty opaque cursor');
      fields.push('cursor=' + encodeURIComponent(query.cursor));
    }
    return '?' + fields.join('&');
  }

  function f3SearchQuery(query, allowPersonOnly = false) {
    if (!query || typeof query !== 'object' || Array.isArray(query))
      throw new Error('Public search query must be an object');
    const allowed = ['backendId', 'query', 'limit', 'offset'];
    if (allowPersonOnly) allowed.push('match');
    Object.keys(query).forEach(function (key) {
      if (!allowed.includes(key))
        throw new Error('unsupported Public search field: ' + key);
    });
    const backend = f3CanonicalId(query.backendId, 'Search backendId', 128);
    if (typeof query.query !== 'string' ||
        query.query.length < 2 || query.query.length > 240)
      throw new Error('Search text must contain 2..240 characters');
    const params = [
      'backendId=' + encodeURIComponent(backend),
      'query=' + encodeURIComponent(query.query)
    ];
    if (query.match !== undefined) {
      if (!allowPersonOnly || query.match !== 'person') throw new Error('Invalid recording search match');
      params.push('match=person');
    }
    if (query.limit !== undefined) {
      if (!Number.isInteger(query.limit) ||
          query.limit < 1 || query.limit > 30)
        throw new Error('Public search limit must be 1..30');
      params.push('limit=' + query.limit);
    }
    if (query.offset !== undefined) {
      if (!Number.isInteger(query.offset) ||
          query.offset < 0 || query.offset > 1000000)
        throw new Error('Public search offset must be 0..1000000');
      params.push('offset=' + query.offset);
    }
    return '?' + params.join('&');
  }

  function f3AdjacentChannelQuery(query) {
    if (!query || typeof query !== 'object' || Array.isArray(query))
      throw new Error('Adjacent Channel query must be an object');
    Object.keys(query).forEach(function (field) {
      if (!['backendId', 'relativeTo', 'direction'].includes(field))
        throw new Error('unsupported adjacent Channel field: ' + field);
    });
    const backend = f3CanonicalId(query.backendId, 'Channel backendId', 128);
    const current = f3CanonicalId(query.relativeTo, 'Current channelId', 256);
    if (query.direction !== 'up' && query.direction !== 'down')
      throw new Error('Adjacent Channel direction must be up or down');
    return '?backendId=' + encodeURIComponent(backend) +
      '&limit=1&relativeTo=' + encodeURIComponent(current) +
      '&direction=' + query.direction;
  }

  function recordingCollectionQuery(query) {
    if (!query || typeof query !== 'object' || Array.isArray(query)) {
      throw new Error('Recording collection query must be an object');
    }
    const allowed = new Set(['backendId', 'limit', 'cursor', 'sort', 'order']);
    Object.keys(query).forEach(function (key) {
      if (!allowed.has(key)) {
        throw new Error('unsupported Recording query field: ' + key);
      }
    });
    if (typeof query.backendId !== 'string'
        || !/^[A-Za-z0-9._-]{1,128}$/.test(query.backendId)) {
      throw new Error('Recording collection requires canonical backendId');
    }
    const params = new URLSearchParams();
    params.set('backendId', query.backendId);
    if (query.limit !== undefined) {
      if (!Number.isInteger(query.limit) || query.limit < 1 || query.limit > 100) {
        throw new Error('Recording collection limit must be 1..100');
      }
      params.set('limit', String(query.limit));
    }
    if (query.cursor !== undefined) {
      if (typeof query.cursor !== 'string' || !/^rc1_[a-f0-9]+$/.test(query.cursor)) {
        throw new Error('Recording cursor is invalid');
      }
      params.set('cursor', query.cursor);
    }
    if (query.sort !== undefined) {
      if (query.sort !== 'recordingId') throw new Error('Recording sort must be recordingId');
      params.set('sort', query.sort);
    }
    if (query.order !== undefined) {
      if (query.order !== 'asc') throw new Error('Recording order must be asc');
      params.set('order', query.order);
    }
    return '?' + params.toString();
  }


  // F4: Public Recording IDs are not native VDR paths.
  function f4Id(value, label, pattern) {
    if (typeof value !== 'string' || !pattern.test(value))
      throw new Error(label + ' is invalid');
    return value;
  }

  function f4RecordingDetailPath(input) {
    const id = f4Id(input.recordingId, 'recordingId', /^rec_[0-9a-f]{32}$/);
    const backend = f4Id(input.backendId, 'backendId', /^[A-Za-z0-9._-]{1,128}$/);
    return '/api/v1/recordings/' + id + '?backendId=' + encodeURIComponent(backend);
  }

  // Public-v1 native Recording editing shares the authoritative VDR
  // Recording identity and the existing native Cut/Marks core.
  function f6RecordingEditPath(input, suffix) {
    if (!input || typeof input !== 'object' || Array.isArray(input))
      throw new Error('Recording edit options must be an object');
    if (suffix !== 'marks' && suffix !== 'cut')
      throw new Error('Unsupported native Recording editing resource');
    const id = f4Id(input.recordingId, 'recordingId', /^rec_[0-9a-f]{32}$/);
    const backend = f4Id(input.backendId, 'backendId', /^[A-Za-z0-9._-]{1,128}$/);
    if (backend === '.' || backend === '..')
      throw new Error('Invalid Recording edit backend');
    return '/api/v1/recordings/' + id + '/' + suffix +
      '?backendId=' + encodeURIComponent(backend);
  }

  function f4PagedQuery(input, kind) {
    if (!input || typeof input !== 'object' || Array.isArray(input))
      throw new Error('Public Recording query must be an object');
    const folder = kind === 'folders', membership = kind === 'membership';
    const allowed = folder ? ['backendId', 'folderId', 'limit', 'offset']
      : membership ? ['backendId', 'genreId', 'locale', 'limit', 'offset']
      : ['backendId', 'locale', 'limit', 'offset'];
    Object.keys(input).forEach(function (name) {
      if (!allowed.includes(name))
        throw new Error('Unsupported Recording query field: ' + name);
    });
    const backend = f4Id(input.backendId, 'backendId', /^[A-Za-z0-9._-]{1,128}$/);
    const values = ['backendId=' + encodeURIComponent(backend)];
    if (folder) {
      values.push('view=folders');
      if (input.folderId !== undefined) {
        const id = f4Id(input.folderId, 'folderId', /^fld1_[0-9a-f]{32}$/);
        values.push('folderId=' + encodeURIComponent(id));
      }
    } else {
      if (membership) {
        const id = f4Id(input.genreId, 'genreId', /^[A-Za-z0-9._-]{1,128}$/);
        values.push('genreId=' + encodeURIComponent(id));
      }
      if (input.locale !== undefined) {
        if (input.locale !== 'de' && input.locale !== 'en')
          throw new Error('Genre locale must be de or en');
        values.push('locale=' + input.locale);
      }
    }
    if (input.limit !== undefined) {
      const max = folder || membership ? 100 : 30;
      if (!Number.isInteger(input.limit) || input.limit < 1 || input.limit > max)
        throw new Error('Recording/Genre limit is invalid');
      values.push('limit=' + input.limit);
    }
    if (input.offset !== undefined) {
      if (!Number.isInteger(input.offset) ||
          input.offset < 0 || input.offset > 1000000)
        throw new Error('Recording/Genre offset is invalid');
      values.push('offset=' + input.offset);
    }
    return '?' + values.join('&');
  }
  function recordingArtworkPath(options, binary) {
    if (!options || typeof options !== 'object' ||
        typeof options.recordingId !== 'string' ||
        !/^rec_[0-9a-f]{32}$/.test(options.recordingId) ||
        typeof options.backendId !== 'string' ||
        !/^[A-Za-z0-9._-]{1,128}$/.test(options.backendId))
      throw new Error('Artwork requires public rec_ ID and exact backendId');
    if (binary && (typeof options.artworkId !== 'string' ||
        !/^[0-9a-f]{32}$/.test(options.artworkId)))
      throw new Error('Artwork requires opaque 32-hex artworkId');
    if (options.variant !== undefined && (!binary || options.variant !== 'home'))
      throw new Error('Artwork variant home is supported only for binary images');
    return '/api/v1/recordings/' + options.recordingId + '/artwork' +
      (binary ? '/' + options.artworkId : '') +
      '?backendId=' + encodeURIComponent(options.backendId) +
      (options.variant === 'home' ? '&variant=home' : '');
  }

  function epgArtworkPath(options, preferred) {
    if (!options || typeof options !== 'object' ||
        typeof options.backendId !== 'string' ||
        !/^[A-Za-z0-9._-]{1,128}$/.test(options.backendId) ||
        typeof options.channelId !== 'string' ||
        !/^[A-Za-z0-9._:-]{1,256}$/.test(options.channelId) ||
        typeof options.eventId !== 'string' ||
        !/^[A-Za-z0-9._:-]{1,256}$/.test(options.eventId))
      throw new Error('EPG artwork requires valid backend/channel/event IDs');
    const p = new URLSearchParams();
    p.set('backendId', options.backendId);
    p.set('channelId', options.channelId);
    p.set('eventId', options.eventId);
    if (options.variant !== undefined) {
      if (options.variant !== 'home' && !(preferred && options.variant === 'genre'))
        throw new Error('Unsupported artwork variant');
      p.set('variant', options.variant);
    }
    return '/api/v1/epg/' + (preferred ? 'preferred-artwork' : 'artwork') +
      '?' + p.toString();
  }

  // A distinct post-Phase69 VDR SearchTimer collection. Never send
  // native IDs or transfer TimerAssignment semantics to SearchTimers.
  function searchTimerCollectionQuery(query) {
    if (!query || typeof query !== 'object' || Array.isArray(query))
      throw new Error('SearchTimer query must be an object');
    const allowed = new Set(['backendId','limit','cursor']);
    Object.keys(query).forEach(function (key) {
      if (!allowed.has(key)) throw new Error('unsupported SearchTimer field: ' + key);
    });
    if (typeof query.backendId !== 'string' ||
        !/^[A-Za-z0-9._-]{1,128}$/.test(query.backendId))
      throw new Error('SearchTimer backendId must be canonical and scoped');
    const params = new URLSearchParams();
    params.set('backend', query.backendId);
    if (query.limit !== undefined) {
      if (!Number.isInteger(query.limit) || query.limit < 1 || query.limit > 30)
        throw new Error('SearchTimer limit must be an integer from 1 to 30');
      params.set('limit', String(query.limit));
    }
    if (query.cursor !== undefined) {
      if (typeof query.cursor !== 'string' ||
          !/^st1_[0-9a-f]{2,508}$/.test(query.cursor))
        throw new Error('SearchTimer cursor must be an opaque st1_ cursor');
      params.set('cursor', query.cursor);
    }
    return '?' + params.toString();
  }

  // EPG text matches are a preview, never a recording forecast or a write.
  function searchTimerDraftPreviewQuery(query) {
    if (!query || typeof query !== 'object' || Array.isArray(query))
      throw new Error('SearchTimer draft preview query must be an object');
    const allowed = new Set(['backendId','query','mode','tolerance',
      'compareTitle','compareSubtitle','compareSummary','limit',
      'useChannel','channels','channelMin','channelMax','useDuration',
      'durationMinMinutes','durationMaxMinutes','useTime','startTime','stopTime',
      'useDayOfWeek','dayOfWeek']);
    Object.keys(query).forEach(function (key) {
      if (!allowed.has(key)) throw new Error('unsupported draft preview field: ' + key);
    });
    if (typeof query.backendId !== 'string' ||
        !/^[A-Za-z0-9._-]{1,128}$/.test(query.backendId) ||
        typeof query.query !== 'string' ||
        query.query.length < 1 || query.query.length > 240 ||
        ![0,1,2,3,4,5].includes(query.mode) ||
        typeof query.compareTitle !== 'boolean' ||
        typeof query.compareSubtitle !== 'boolean' ||
        typeof query.compareSummary !== 'boolean' ||
        !(query.compareTitle || query.compareSubtitle || query.compareSummary))
      throw new Error('invalid SearchTimer draft preview');
    const tolerance = query.tolerance === undefined ? 0 : query.tolerance;
    if (!Number.isInteger(tolerance) || tolerance < 0 || tolerance > 3 ||
        (query.mode !== 5 && tolerance !== 0))
      throw new Error('invalid SearchTimer draft tolerance');
    if (query.limit !== undefined &&
        (!Number.isInteger(query.limit) || query.limit < 1 || query.limit > 40))
      throw new Error('invalid SearchTimer preview limit');
    const params = new URLSearchParams();
    params.set('backend',query.backendId);
    params.set('query',query.query);
    params.set('mode',String(query.mode));
    params.set('compareTitle',query.compareTitle ? '1' : '0');
    params.set('compareSubtitle',query.compareSubtitle ? '1' : '0');
    params.set('compareSummary',query.compareSummary ? '1' : '0');
    if (tolerance !== 0) params.set('tolerance',String(tolerance));
    if (query.limit !== undefined) params.set('limit',String(query.limit));
    for (const key of ['useChannel','durationMinMinutes','durationMaxMinutes',
      'startTime','stopTime','dayOfWeek']) {
      if (query[key] === undefined) continue;
      if (!Number.isInteger(query[key]) ||
          (key === 'dayOfWeek' ? query[key] < -127 || query[key] > 127 :
            query[key] < 0 || (key === 'useChannel' && query[key] > 3)))
        throw new Error('invalid SearchTimer preview ' + key);
      params.set(key,String(query[key]));
    }
    for (const key of ['useDuration','useTime','useDayOfWeek']) {
      if (query[key] === undefined) continue;
      if (typeof query[key] !== 'boolean') throw new Error('invalid SearchTimer preview ' + key);
      params.set(key,query[key] ? '1' : '0');
    }
    for (const key of ['channels','channelMin','channelMax']) {
      if (query[key] === undefined) continue;
      if (typeof query[key] !== 'string') throw new Error('invalid SearchTimer preview ' + key);
      params.set(key,query[key]);
    }
    // Preserve spaces as percent-encoded bytes, never form-urlencoded '+'.
    return '?' + params.toString().replace(/\+/g, '%20');
  }

  function searchTimerDetailPath(options) {
    if (!options || typeof options !== 'object' || Array.isArray(options))
      throw new Error('SearchTimer detail options must be an object');
    if (typeof options.searchTimerId !== 'string' ||
        !/^st_[0-9a-f]{32}$/.test(options.searchTimerId))
      throw new Error('SearchTimer ID must be opaque st_ followed by 32 hex digits');
    if (typeof options.backendId !== 'string' ||
        !/^[A-Za-z0-9._-]{1,128}$/.test(options.backendId))
      throw new Error('SearchTimer backendId must be canonical');
    return '/api/v1/search-timers/' + options.searchTimerId +
      '?backend=' + encodeURIComponent(options.backendId);
  }

  function timerAssignmentCollectionQuery(query) {
    if (!query || typeof query !== 'object' || Array.isArray(query)) {
      throw new Error('TimerAssignment collection query must be an object');
    }

    const allowed = new Set(['backendId', 'limit', 'cursor', 'sort', 'order']);
    Object.keys(query).forEach(function (key) {
      if (!allowed.has(key)) {
        throw new Error('unsupported TimerAssignment collection query field: ' + key);
      }
    });

    if (typeof query.backendId !== 'string' || query.backendId === '') {
      throw new Error('TimerAssignment collection backendId must be a non-empty string');
    }

    const params = new URLSearchParams();
    params.set('backend', query.backendId);

    if (query.limit !== undefined) {
      if (!Number.isInteger(query.limit) || query.limit < 1 || query.limit > 100) {
        throw new Error('TimerAssignment collection limit must be an integer from 1 to 100');
      }
      params.set('limit', String(query.limit));
    }

    if (query.cursor !== undefined) {
      if (typeof query.cursor !== 'string' || query.cursor === '') {
        throw new Error('TimerAssignment collection cursor must be a non-empty string');
      }
      params.set('cursor', query.cursor);
    }

    if (query.sort !== undefined) {
      if (query.sort !== 'timerAssignmentId') {
        throw new Error('TimerAssignment collection sort must be timerAssignmentId');
      }
      params.set('sort', query.sort);
    }

    if (query.order !== undefined) {
      if (query.order !== 'asc') {
        throw new Error('TimerAssignment collection order must be asc');
      }
      params.set('order', query.order);
    }

    return '?' + params.toString();
  }



  function accountItemPath(options) {
    if (!options || typeof options !== 'object' || Array.isArray(options)) {
      throw new Error('Account item options must be an object');
    }
    if (typeof options.accountId !== 'string' || options.accountId === '') {
      throw new Error('Account item accountId must be a non-empty string');
    }
    if (/[\/?#]/.test(options.accountId)) {
      throw new Error('Account item accountId contains a path delimiter');
    }
    return '/api/v1/accounts/' + options.accountId;
  }


  function deviceLifecyclePath(options, credential) {
    if (!options || typeof options.deviceId !== 'string' ||
        !/^[A-Za-z0-9_-]{1,128}$/.test(options.deviceId)) {
      throw new Error('deviceId must be a bounded canonical identifier');
    }
    const base = '/api/v1/devices/' + options.deviceId;
    if (!credential) return base + '/lifecycle';
    if (typeof options.credentialId !== 'string' ||
        !/^[A-Za-z0-9_-]{1,128}$/.test(options.credentialId)) {
      throw new Error('credentialId must be a bounded canonical identifier');
    }
    return base + '/credentials/' + options.credentialId + '/lifecycle';
  }

  function deviceGrantPath(options) {
    if (!options || typeof options.deviceId !== 'string'
        || !/^[A-Za-z0-9_-]{1,128}$/.test(options.deviceId)) {
      throw new Error('deviceId must be a bounded canonical identifier');
    }
    return '/api/v1/devices/' + options.deviceId + '/grants';
  }

  function accountGrantPath(options) {
    return accountItemPath(options) + '/grants';
  }

  function accountCredentialPath(options) {
    return accountItemPath(options) + '/credentials';
  }

  function accountSessionPath(options) {
    return accountItemPath(options) + '/sessions';
  }

  function accountCredentialItemPath(options) {
    if (!options || typeof options !== 'object' || Array.isArray(options)) {
      throw new Error('Account Credential item options must be an object');
    }
    if (typeof options.credentialId !== 'string' || options.credentialId === '') {
      throw new Error('Account Credential item credentialId must be a non-empty string');
    }
    if (/[\/?#]/.test(options.credentialId)) {
      throw new Error('Account Credential item credentialId contains a path delimiter');
    }
    return accountCredentialPath(options) + '/' + options.credentialId;
  }

  function accountSessionItemPath(options) {
    if (!options || typeof options !== 'object' || Array.isArray(options)) {
      throw new Error('Account Session item options must be an object');
    }
    if (typeof options.sessionId !== 'string' || options.sessionId === '') {
      throw new Error('Account Session item sessionId must be a non-empty string');
    }
    if (/[\/?#]/.test(options.sessionId)) {
      throw new Error('Account Session item sessionId contains a path delimiter');
    }
    return accountSessionPath(options) + '/' + options.sessionId;
  }


  function timerAssignmentItemPath(options) {
    if (!options || typeof options !== 'object' || Array.isArray(options)) {
      throw new Error('TimerAssignment item options must be an object');
    }
    if (typeof options.timerAssignmentId !== 'string' || options.timerAssignmentId === '') {
      throw new Error('TimerAssignment item timerAssignmentId must be a non-empty string');
    }
    if (/[\/?#]/.test(options.timerAssignmentId)) {
      throw new Error('TimerAssignment item timerAssignmentId contains a path delimiter');
    }
    if (typeof options.backendId !== 'string' || options.backendId === '') {
      throw new Error('TimerAssignment item backendId must be a non-empty string');
    }
    return '/api/v1/timer-assignments/' + options.timerAssignmentId
      + '?backend=' + encodeURIComponent(options.backendId);
  }



  // Global administrator view: pending, unexpired pairings only.
  function devicePairingAdministrationQuery(query) {
    const input = query && typeof query === 'object' && !Array.isArray(query)
      ? query : {};
    const allowed = new Set(['limit', 'cursor', 'sort', 'order']);
    Object.keys(input).forEach(function (key) {
      if (!allowed.has(key)) throw new Error('unsupported pairing query field: ' + key);
    });
    const params = new URLSearchParams();
    if (input.limit !== undefined) {
      if (!Number.isInteger(input.limit) || input.limit < 1 || input.limit > 100)
        throw new Error('pairing limit must be 1–100');
      params.set('limit', String(input.limit));
    }
    if (input.cursor !== undefined) {
      if (typeof input.cursor !== 'string' ||
          !/^dp1_[A-Za-z0-9_-]{1,1024}$/.test(input.cursor))
        throw new Error('invalid opaque pairing cursor');
      params.set('cursor', input.cursor);
    }
    if (input.sort !== undefined) {
      if (input.sort !== 'pairingRequestId') throw new Error('invalid pairing sort');
      params.set('sort', input.sort);
    }
    if (input.order !== undefined) {
      if (input.order !== 'asc') throw new Error('invalid pairing order');
      params.set('order', input.order);
    }
    const encoded = params.toString();
    return encoded ? '?' + encoded : '';
  }

  function devicePairingItemPath(options) {
    if (!options || typeof options !== 'object' || Array.isArray(options)) {
      throw new Error('Device Pairing options must be an object');
    }
    if (typeof options.pairingRequestId !== 'string'
        || options.pairingRequestId === '') {
      throw new Error('pairingRequestId must be a non-empty string');
    }
    if (/[\/?#]/.test(options.pairingRequestId)) {
      throw new Error('pairingRequestId contains a path delimiter');
    }
    return '/api/v1/device-pairings/' + options.pairingRequestId;
  }


  function mediaImportPath(options, suffix) {
    if (!options || typeof options !== 'object' ||
        typeof options.backendId !== 'string' ||
        !/^[A-Za-z0-9._-]{1,128}$/.test(options.backendId)) {
      throw new Error('Media Import requires canonical backendId');
    }
    return '/api/v1/backends/' + options.backendId + '/' + suffix;
  }

  function imageGalleryPath(options, resource) {
    if (!options || typeof options.backendId !== 'string' ||
        !/^[A-Za-z0-9._-]{1,128}$/.test(options.backendId))
      throw new Error('Image Gallery requires canonical backendId');
    let path = '/api/v1/addons/image/' + resource + '?backendId=' +
      encodeURIComponent(options.backendId);
    if (resource === 'library' && options.sample === true) path += '&sample=1';
    if (resource !== 'library') {
      if (typeof options.sourceId !== 'string' || !options.sourceId ||
          typeof options.path !== 'string')
        throw new Error('Image Gallery requires sourceId and relative path');
      path += '&sourceId=' + encodeURIComponent(options.sourceId) +
        '&path=' + encodeURIComponent(options.path);
    }
    if (resource === 'preview' && options.variant === 'fullscreen') path += '&variant=fullscreen';
    return path;
  }

  // Music uses backend-scoped provider identities. Keep 64-bit IDs opaque.
  function iptvPath(options,resource) {
    if (!options || typeof options.backendId !== 'string' ||
        !/^[A-Za-z0-9._-]{1,128}$/.test(options.backendId) || ['.','..'].includes(options.backendId) ||
        !['library','sources','groups','channels'].includes(resource))
      throw new Error('Invalid IPTV backend or resource');
    const query=options.query===undefined?{}:options.query;
    if(!query||typeof query!=='object'||Array.isArray(query)) throw new Error('Invalid IPTV query');
    const paged=resource==='groups'||resource==='channels';
    const selection=resource==='sources'&&Object.keys(query).length>0;
    const vod=resource==='channels'&&Object.prototype.hasOwnProperty.call(query,'vod');
    const allowed=vod?['sourceId','generation','vod','seriesId','season','loadEpisodes','offset','limit','search','group']:selection?['sourceId','generation','guidePreview','guideDiscovery','publicationPreview','expectedRevision','guideVersion','providerVersion','nativeIds']:paged?['sourceId','generation','search','limit','after',...(resource==='channels'?['group','entries','matches','nativeOnly','catalogQuery','catalogBrowse','catalogCountry','catalogLanguage','catalogCategory','catalogOffset']:[])]:[];
    if(Object.keys(query).some(key=>!allowed.includes(key))) throw new Error('Unknown IPTV query field');
    const pairs=['backendId='+options.backendId];
    if(paged||selection) {
      for(const field of ['sourceId','generation']) {
        if(typeof query[field]!=='string'||!/^[0-9a-f]{32}$/.test(query[field])) throw new Error('Invalid IPTV identity');
        pairs.push(field+'='+query[field]);
      }
      if(vod){
        if(!['movie','series','seasons','episode'].includes(query.vod))throw new Error('Invalid IPTV VOD type');
        const series=query.vod==='seasons'||query.vod==='episode';
        if(series?(typeof query.seriesId!=='string'||query.seriesId.length>128||
           !query.seriesId.startsWith('vod_'+query.sourceId+'_s_')||!/^[A-Za-z0-9_]+$/.test(query.seriesId)):
           (query.seriesId!==undefined||query.loadEpisodes!==undefined))
          throw new Error('Invalid IPTV VOD series');
        if(query.vod==='episode'?(!Number.isSafeInteger(query.season)||query.season<0||query.season>9999):query.season!==undefined)
          throw new Error('Invalid IPTV VOD season');
        if(query.loadEpisodes!==undefined&&query.loadEpisodes!=='1')throw new Error('Invalid IPTV episode expansion');
        for(const key of ['offset','limit']){
          if(query[key]!==undefined&&(!Number.isSafeInteger(query[key])||query[key]<(key==='limit'?1:0)||
             query[key]>(key==='limit'?100:500000)))throw new Error('Invalid IPTV VOD page');
        }
        for(const key of ['search','group']){
          if(query[key]!==undefined&&(typeof query[key]!=='string'||query[key].includes('\0')||query[key].length>(key==='search'?256:4096)))
            throw new Error('Invalid IPTV VOD text filter');
        }
        for(const key of ['vod','seriesId','season','loadEpisodes','offset','limit','search','group'])
          if(query[key]!==undefined)pairs.push(key+'='+encodeURIComponent(query[key]));
        return '/api/v1/addons/iptv/channels?'+pairs.join('&');
      }
      if(selection&&Object.prototype.hasOwnProperty.call(query,'guideDiscovery')){
        if(query.guideDiscovery!=='1'||!Number.isSafeInteger(query.expectedRevision)||query.expectedRevision<1||
           Object.keys(query).some(k=>!['sourceId','generation','guideDiscovery','expectedRevision'].includes(k)))
          throw new Error('Invalid IPTV guide discovery');
        pairs.push('guideDiscovery=1','expectedRevision='+query.expectedRevision);
      } else if(selection&&Object.prototype.hasOwnProperty.call(query,'publicationPreview')){
        if(query.publicationPreview!=='1'||!Number.isSafeInteger(query.expectedRevision)||query.expectedRevision<1||
           !Number.isSafeInteger(query.guideVersion)||query.guideVersion<0||
           typeof query.providerVersion!=='string'||query.providerVersion.length>128||
           !/^configured:[0-9:-]+$/.test(query.providerVersion)||
           Object.keys(query).some(k=>!['sourceId','generation','publicationPreview','expectedRevision','guideVersion','providerVersion'].includes(k)))
          throw new Error('Invalid IPTV publication preview');
        for(const key of ['publicationPreview','expectedRevision','guideVersion','providerVersion'])
          pairs.push(key+'='+encodeURIComponent(query[key]));
      } else if(selection&&Object.keys(query).some(k=>!['sourceId','generation'].includes(k))){
        if(query.guidePreview!=='1'||!Number.isSafeInteger(query.expectedRevision)||query.expectedRevision<1||
           !Number.isSafeInteger(query.guideVersion)||query.guideVersion<0||
           typeof query.providerVersion!=='string'||query.providerVersion.length>128||
           !/^configured:[0-9:-]+$/.test(query.providerVersion)||typeof query.nativeIds!=='string'||
           !/^I-1-[1-6][0-9]{4}-1(,I-1-[1-6][0-9]{4}-1){0,99}$/.test(query.nativeIds)||
           query.nativeIds.split(',').some(id=>Number(id.split('-')[2])>65535)||
           new Set(query.nativeIds.split(',')).size!==query.nativeIds.split(',').length)
          throw new Error('Invalid IPTV guide preview');
        for(const key of ['guidePreview','expectedRevision','guideVersion','providerVersion','nativeIds'])
          pairs.push(key+'='+encodeURIComponent(query[key]));
      }
      for(const key of ['search','group','limit','after','entries','matches','nativeOnly','catalogQuery','catalogBrowse','catalogCountry','catalogLanguage','catalogCategory','catalogOffset']) {
        if(!Object.prototype.hasOwnProperty.call(query,key)) continue;
        const value=query[key];
        if(key==='entries'&&(typeof value!=='string'||value.length>3299||!/^[a-f0-9]{32}(,[a-f0-9]{32}){0,99}$/.test(value)))
          throw new Error('Invalid IPTV entries');
        if(key==='catalogOffset') {
          if(!Number.isSafeInteger(value)||value<0||value>500000)throw new Error('Invalid IPTV catalog page');
        } else if(key==='nativeOnly') {
          if(value!=='1'||query.catalogBrowse!==undefined)throw new Error('Invalid IPTV native filter');
        } else if(key==='catalogBrowse') {
          if(value!=='1')throw new Error('Invalid IPTV catalog browse');
        } else if(key==='catalogCountry'||key==='catalogLanguage'||key==='catalogCategory') {
          const pattern=key==='catalogCountry'?/^[A-Z]{2}$/:key==='catalogLanguage'?/^[a-z]{2,3}$/:/^[a-z0-9_-]{1,32}$/;
          if(typeof value!=='string'||!pattern.test(value))throw new Error('Invalid IPTV catalog filter');
        } else if(key==='limit'||(key==='after'&&resource==='channels')) {
          if(!Number.isSafeInteger(value)||value<(key==='limit'?1:0)||(key==='limit'&&value>100))
            throw new Error('Invalid IPTV page');
        } else if(typeof value!=='string'||value.includes('\0')||value.length>(key==='search'?256:4096)) {
          throw new Error('Invalid IPTV text filter');
        }
        pairs.push(key+'='+encodeURIComponent(value));
      }
    }
    return '/api/v1/addons/iptv/'+resource+'?'+pairs.join('&');
  }
  function iptvSourcePayload(options,body) {
    iptvPath(options,'sources');
    if(body&&body.kind==='mapping'){
      const {generation,entryId,...fields}=body;
      if(!fields.sourceId||typeof generation!=='string'||!/^[0-9a-f]{32}$/.test(generation)||
         typeof entryId!=='string'||!/^iptv_[0-9a-f]{32}$/.test(entryId)||
         typeof fields.input!=='string'||!/^[A-Za-z0-9._@-]{1,256}$/.test(fields.input))throw new Error('Invalid IPTV mapping');
      const base=iptvSourcePayload(options,{...fields,kind:'m3u-url'});
      return {...base,kind:'mapping',generation,entryId};
    }
    if(body&&body.kind==='catalog'){
      const {version,...fields}=body;
      if(fields.sourceId!==''||!Number.isSafeInteger(version)||version<0||
         typeof fields.input!=='string'||!/^(off|on(\+logos)?(:[A-Z,]{0,256})?)$/.test(fields.input))throw new Error('Invalid IPTV catalog setting');
      const base=iptvSourcePayload(options,{...fields,kind:'m3u-url'});
      return {...base,kind:'catalog',version};
    }
    if(body&&body.kind==='schedule'){
      const {generation,version,...fields}=body;
      if(!fields.sourceId||typeof generation!=='string'||!/^[0-9a-f]{32}$/.test(generation)||
         !Number.isSafeInteger(version)||version<0||!['0','6','12','24'].includes(fields.input))
        throw new Error('Invalid playlist schedule');
      const base=iptvSourcePayload(options,{...fields,kind:'m3u-url'});
      return {...base,kind:'schedule',generation,version};
    }
    if(body&&body.kind==='guide-provider'){
      const {generation,providerVersion,...fields}=body;
      if(!fields.sourceId||typeof generation!=='string'||!/^[0-9a-f]{32}$/.test(generation)||
         typeof providerVersion!=='string'||providerVersion.length>128||
         !/^(none|configured:[0-9:-]+)$/.test(providerVersion)||typeof fields.input!=='string'||
         fields.input.length>8192||!(fields.input==='off'||/^https:\/\/[A-Za-z0-9.-]+(?::443)?(?:[/?][!-~]*)?$/.test(fields.input))||
         /[#\\]/.test(fields.input)||/^https:\/\/[^/?]+\/\//.test(fields.input))
        throw new Error('Invalid IPTV guide provider');
      const base=iptvSourcePayload(options,{...fields,kind:'m3u-url'});
      return {...base,kind:'guide-provider',generation,providerVersion};
    }
    if(body&&body.kind==='guide'){
      const {generation,version,...fields}=body;
      if(!fields.sourceId||typeof generation!=='string'||!/^[0-9a-f]{32}$/.test(generation)||
         !Number.isSafeInteger(version)||version<0||typeof fields.input!=='string'||fields.input.length>32768||
         !/^(0|6|12|24)\|-?[0-9]{1,4}\|[A-Za-z0-9_=.,@-]*(\|(server|extepg|epgd))?$/.test(fields.input))throw new Error('Invalid IPTV guide');
      const mapping=fields.input.split('|')[2];
      if(mapping&&mapping.split(',').some(pair=>!/^I-1-[0-9]{5}-1=(?=.{1,128}$)[A-Za-z0-9_][A-Za-z0-9_.-]*(?:@[A-Za-z0-9_][A-Za-z0-9_.-]*)?$/.test(pair)))
        throw new Error('Invalid IPTV guide');
      const base=iptvSourcePayload(options,{...fields,kind:'m3u-url'});
      return {...base,kind:'guide',generation,version};
    }
    if(body&&body.kind==='selection'){
      const {generation,version,corrections,...fields}=body;
      if(!fields.sourceId||typeof generation!=='string'||!/^[0-9a-f]{32}$/.test(generation)||
         !Number.isSafeInteger(version)||version<0||!Array.isArray(corrections)||corrections.length>256||
         corrections.some(pair=>!Array.isArray(pair)||pair.length!==2||typeof pair[0]!=='string'||
           typeof pair[1]!=='string'||!/^([a-z]{2})?$/.test(pair[1])))throw new Error('Invalid IPTV selection');
      const base=iptvSourcePayload(options,{...fields,kind:'m3u-url'});
      return {...base,kind:'selection',generation,version,corrections};
    }
    if(!body||typeof body!=='object'||Array.isArray(body)||
       Object.keys(body).some(key=>!['sourceId','expectedRevision','name','kind','input'].includes(key))||
       typeof body.sourceId!=='string'||!Number.isSafeInteger(body.expectedRevision)||
       (body.sourceId===''?body.expectedRevision!==0:! /^[0-9a-f]{32}$/.test(body.sourceId)||body.expectedRevision<=0)||
       typeof body.name!=='string'||!body.name||body.name.length>256||/[\x00-\x1f\x7f]/.test(body.name)||
       !['m3u-url','xtream','xtream-live'].includes(body.kind)||typeof body.input!=='string'||!body.input||body.input.length>65536||/[\x00-\x20\x7f]/.test(body.input))
      throw new Error('Invalid IPTV source definition');
    return {backendId:options.backendId,sourceId:body.sourceId,expectedRevision:body.expectedRevision,
      name:body.name,kind:body.kind,input:body.input};
  }
  function weatherPath(options,resource) {
    if(!options||typeof options.backendId!=='string'||
       !/^[A-Za-z0-9._-]{1,128}$/.test(options.backendId)||
       ['.','..'].includes(options.backendId)||!['forecast','settings'].includes(resource))
      throw new Error('Invalid weather backend or resource');
    return '/api/v1/addons/weather/'+resource+'?backendId='+encodeURIComponent(options.backendId);
  }
  function musicPath(options, resource) {
    if (!options || typeof options.backendId !== 'string' ||
        !/^[A-Za-z0-9._-]{1,128}$/.test(options.backendId))
      throw new Error('Music requires canonical backendId');
    const fields = {
      capabilities: [], playback: [], artwork: ['trackId'],
      artists: ['limit', 'offset', 'search', 'genre'],
      albums: ['limit', 'offset', 'search', 'artist', 'genre', 'sample'],
      tracks: ['limit', 'offset', 'search', 'artist', 'genre', 'albumId', 'playlistId', 'favorites'],
      genres: ['limit', 'offset', 'search'],
      playlists: ['limit', 'offset', 'search'],
      queue: ['limit', 'offset'], lyrics: ['limit', 'offset', 'trackId'], history: ['limit'],
      control: [], play: [], edit: [], scan: [], session: []
    };
    if (!Object.prototype.hasOwnProperty.call(fields, resource))
      throw new Error('Unknown Music resource');
    const query = options.query === undefined ? {} : options.query;
    if (!query || typeof query !== 'object' || Array.isArray(query))
      throw new Error('Music query must be an object');
    const pairs = ['backendId=' + encodeURIComponent(options.backendId)];
    Object.keys(query).forEach(key => {
      if (!fields[resource].includes(key)) throw new Error('Unknown Music query field: ' + key);
      const value = query[key];
      if (key === 'limit' || key === 'offset') {
        if (!Number.isSafeInteger(value) || value < (key === 'limit' ? 1 : 0) ||
            value > (key === 'limit' ? 12 : 2147483519))
          throw new Error('Invalid Music page');
      } else if (key === 'trackId' || key === 'playlistId') {
        if (typeof value !== 'string' || !/^[1-9][0-9]*$/.test(value))
          throw new Error('Music ID must be an opaque decimal string');
      } else if (key === 'favorites' || key === 'sample') {
        if (value !== true) throw new Error('Music boolean filter must be true');
      } else if (typeof value !== 'string' || !value) {
        throw new Error('Music filter must be a non-empty string');
      }
      pairs.push(encodeURIComponent(key) + '=' + encodeURIComponent(key === 'favorites' || key === 'sample' ? '1' : value));
    });
    if (query.sample === true && query.offset) throw new Error('Music album samples are not paginated');
    if (['artwork','lyrics'].includes(resource) && !Object.prototype.hasOwnProperty.call(query,'trackId'))
      throw new Error('Music requires current trackId');
    return '/api/v1/addons/music/' + resource + '?' + pairs.join('&');
  }

  function operationItemPath(options) {
    if (!options || typeof options !== 'object' || Array.isArray(options)) {
      throw new Error('Operation item options must be an object');
    }
    if (typeof options.operationId !== 'string' || options.operationId === '') {
      throw new Error('Operation item operationId must be a non-empty string');
    }
    if (/[\/?#]/.test(options.operationId)) {
      throw new Error('Operation item operationId contains a path delimiter');
    }
    return '/api/v1/operations/' + options.operationId;
  }

  function createClient(config) {
    const normalized = config && typeof config === 'object' ? config : {};
    const baseUrl = normalizeBaseUrl(normalized.baseUrl);
    const fetchImpl = normalized.fetch
      || (root && typeof root.fetch === 'function' ? root.fetch.bind(root) : null);
    const defaultHeaders = copyHeaders(normalized.headers);

    if (typeof fetchImpl !== 'function') {
      throw new Error('A fetch implementation is required');
    }

    function request(path, options) {
      const requestOptions = options && typeof options === 'object' ? options : {};
      const headers = Object.assign(
        {Accept: 'application/json'},
        defaultHeaders,
        copyHeaders(requestOptions.headers)
      );

      return fetchImpl(buildUrl(baseUrl, path), {
        method: 'GET',
        headers: headers,
        credentials: requestOptions.credentials !== undefined
          ? requestOptions.credentials
          : normalized.credentials,
        cache: requestOptions.cache,
        signal: requestOptions.signal
      }).then(function (response) {
        return parseJsonBody(response).then(function (payload) {
          if (!response.ok) {
            throw new VdrSuitePublicClientError(path, response.status, payload, response);
          }
          return payload;
        });
      });
    }


    // Common transport for documented Public-v1 POST resources. The server
    // remains the DTO/permission authority; callers own CSRF and preconditions.
    function requestPublicJsonPost(path, input, body, extraHeaders) {
      const headers = Object.assign({Accept:'application/json'},
        defaultHeaders, copyHeaders(input.headers));
      const controlled = Object.assign({'Content-Type':'application/json'}, extraHeaders || {});
      Object.keys(headers).forEach(name => {
        if (Object.keys(controlled).some(key => key.toLowerCase() === name.toLowerCase()))
          delete headers[name];
      });
      Object.assign(headers, controlled);
      return fetchImpl(buildUrl(baseUrl,path), {
        method:'POST',headers,cache:'no-store',
        credentials:input.credentials !== undefined ? input.credentials : normalized.credentials,
        signal:input.signal,body:JSON.stringify(body)
      }).then(response => parseJsonBody(response).then(data => {
        if (!response.ok)
          throw new VdrSuitePublicClientError(path,response.status,data,response);
        return {status:response.status,etag:headerValue(response,'ETag'),
          location:headerValue(response,'Location'),data};
      }));
    }

    // DVB uses a bounded metadata line and raw Blob parts, preserving gzipped
    // XMLTV without base64 or a second decoded copy. The server owns inventory.
    function requestDvbGuide(input, body, publish) {
      iptvPath(input,'sources');
      const hex=(v,n)=>typeof v==='string'&&v.length===n&&/^[0-9a-f]+$(?![\s\S])/.test(v);
      if(!body||Object.keys(body).some(k=>!['sourceId','target','profileId','approval','mapping','xmltv','ownerExport'].includes(k))||
         !hex(body.sourceId,32)||!['epgd','extepg'].includes(body.target)||
         (body.profileId!==''&&!hex(body.profileId,32))||
         (publish?!hex(body.approval,64):body.approval!=='')||
         typeof body.mapping!=='string'||typeof Blob!=='function'||!(body.xmltv instanceof Blob)||
         body.xmltv.size<1||body.xmltv.size>64*1024*1024||
         (body.target==='extepg'?!(body.ownerExport instanceof Blob)||body.ownerExport.size>16*1024*1024:body.ownerExport!=null)||
         (publish&&(typeof input.idempotencyKey!=='string'||!/^[!-~]{1,160}$(?![\s\S])/.test(input.idempotencyKey))))
        throw new Error('Invalid DVB guide upload');
      const mapping=new Blob([body.mapping]);
      if(mapping.size<1||mapping.size>1024*1024)throw new Error('Invalid DVB guide mapping size');
      const owner=body.ownerExport||new Blob([]);
      const meta=JSON.stringify({backendId:input.backendId,sourceId:body.sourceId,target:body.target,
        profileId:body.profileId,approval:body.approval,mappingBytes:mapping.size,
        xmltvBytes:body.xmltv.size,ownerBytes:owner.size})+'\n';
      const headers=Object.assign({Accept:'application/json'},defaultHeaders,copyHeaders(input.headers));
      for(const name of Object.keys(headers))
        if(['content-type','content-length','transfer-encoding','idempotency-key'].includes(name.toLowerCase()))delete headers[name];
      headers['Content-Type']='application/octet-stream';
      if(publish)headers['Idempotency-Key']=input.idempotencyKey;
      const path='/api/v1/addons/iptv/dvb-guide-'+(publish?'publish':'preview');
      return fetchImpl(buildUrl(baseUrl,path),{
        method:'POST',headers,cache:'no-store',signal:input.signal,
        credentials:input.credentials!==undefined?input.credentials:normalized.credentials,
        body:new Blob([meta,mapping,body.xmltv,owner],{type:'application/octet-stream'})
      }).then(response=>parseJsonBody(response).then(data=>{
        if(!response.ok)throw new VdrSuitePublicClientError(path,response.status,data,response);
        return data;
      }));
    }

    function submitEpgTimer(input) {
      const p = input.payload;
      // Same identity grammar as EPG event GET; no legacy event ID guessing.
      f3EpgEventQuery(p);
      if (typeof input.ifMatch !== 'string' || !/^"epg1:sha256:[0-9a-f]{64}"$/.test(input.ifMatch) ||
          typeof input.idempotencyKey !== 'string' || !/^[!-~]{1,160}$/.test(input.idempotencyKey))
        throw new Error('EPG TimerIntent requires event ETag and caller-owned Idempotency-Key');
      return requestPublicJsonPost('/api/v1/epg/timer-intents',input,p,
        {'If-Match':input.ifMatch,'Idempotency-Key':input.idempotencyKey});
    }

    function recordingAction(input, execute) {
      const p = input.payload;
      recordingProgressIdentity(p);
      if (!['RENAME','MOVE','DELETE'].includes(p.action))
        throw new Error('Invalid public Recording action');
      const headers = {};
      if (input.ifMatch !== undefined) headers['If-Match'] = input.ifMatch;
      return requestPublicJsonPost('/api/v1/recordings/actions/' +
        (execute ? 'execute' : 'validate'),input,p,headers);
    }

    function recordingMetadataPath(input, operation) {
      return mediaImportPath(input,'recordings/metadata/' + operation);
    }

    function readRecordingMetadata(input, operation) {
      const identity = recordingProgressIdentity(input);
      return request(recordingMetadataPath(input,operation) +
        '?recordingId=' + identity.recordingId,input);
    }

    function postRecordingMetadata(input, operation, recordingScoped) {
      const body = input.payload;
      if (!body || typeof body !== 'object' || Array.isArray(body))
        throw new Error('Metadata payload must be an object');
      if (recordingScoped && (typeof body.recordingId !== 'string' ||
          !/^rec_[0-9a-f]{32}$/.test(body.recordingId)))
        throw new Error('Metadata mutation requires canonical rec_ ID');
      return requestPublicJsonPost(recordingMetadataPath(input,operation),input,body)
        .then(result => result.data);
    }

    function requestRecordingEditMutation(options, suffix) {
      const o = options && typeof options === 'object' ? options : {};
      const path = f6RecordingEditPath(o, suffix);
      const body = o.payload;
      if (!body || typeof body !== 'object' || Array.isArray(body) ||
          body.backendId !== o.backendId ||
          body.recordingId !== o.recordingId ||
          typeof body.operationId !== 'string' ||
          !/^[A-Za-z0-9_.:-]{1,192}$/.test(body.operationId) ||
          typeof body.operationRevision !== 'string' ||
          !/^[A-Za-z0-9_.:-]{1,192}$/.test(body.operationRevision) ||
          typeof body.expectedMarksRevision !== 'string' ||
          !/^[0-9a-f]{32}$/.test(body.expectedMarksRevision)) {
        throw new Error('Recording edit requires matching backend/Recording ID and native operation revision');
      }
      // Single user-intended POST; transport never retries an uncertain cut.
      const headers = Object.assign(
        {Accept: 'application/json'},
        defaultHeaders,
        copyHeaders(o.headers),
        {'Content-Type': 'application/json'}
      );
      return fetchImpl(buildUrl(baseUrl, path), {
        method: 'POST', headers,
        credentials: o.credentials !== undefined
          ? o.credentials : normalized.credentials,
        cache: 'no-store', signal: o.signal,
        body: JSON.stringify(body)
      }).then(function (response) {
        return parseJsonBody(response).then(function (payload) {
          if (!response.ok)
            throw new VdrSuitePublicClientError(path, response.status, payload, response);
          return payload;
        });
      });
    }

    // Return the actual incremental stream, never buffer an SSE response.
    // Callers own parsing, resync and cancellation of the existing protocol.
    function requestEventStream(path, options) {
      const input = options && typeof options === 'object' ? options : {};
      const headers = Object.assign({Accept: 'text/event-stream'},
        defaultHeaders, copyHeaders(input.headers));
      return fetchImpl(buildUrl(baseUrl, path), {
        method: 'GET', headers: headers,
        credentials: input.credentials !== undefined ? input.credentials : normalized.credentials,
        cache: 'no-store', signal: input.signal
      }).then(function (response) {
        if (!response.ok) {
          return parseJsonBody(response).then(function (payload) {
            throw new VdrSuitePublicClientError(path, response.status, payload, response);
          });
        }
        const type = headerValue(response, 'Content-Type');
        if (!type || type.split(';')[0].trim().toLowerCase() !== 'text/event-stream' ||
            !response.body || typeof response.body.getReader !== 'function') {
          if (response.body && typeof response.body.cancel === 'function')
            Promise.resolve(response.body.cancel()).catch(function () {});
          throw new Error('Incremental event stream unavailable');
        }
        return response;
      });
    }

    function requestMusicMutation(resource, input, body) {
      const path = musicPath(input, resource);
      const headers = Object.assign({Accept: 'application/json'}, defaultHeaders,
        copyHeaders(input.headers), {'Content-Type': 'application/json'});
      return fetchImpl(buildUrl(baseUrl, path), {
        method: 'POST', headers,
        credentials: input.credentials !== undefined ? input.credentials : normalized.credentials,
        cache: input.cache, signal: input.signal, ...(input.keepalive===true?{keepalive:true}:{}), body: JSON.stringify(body)
      }).then(response => parseJsonBody(response).then(payload => {
        if (!response.ok) throw new VdrSuitePublicClientError(path,response.status,payload,response);
        return payload;
      }));
    }

    function requestArtworkImage(path, options) {
      const input = options && typeof options === 'object' ? options : {};
      const headers = Object.assign(
        {Accept: 'image/png, image/jpeg, image/webp'},
        defaultHeaders, copyHeaders(input.headers));
      return fetchImpl(buildUrl(baseUrl, path), {
        method: 'GET', headers: headers,
        credentials: input.credentials !== undefined
          ? input.credentials : normalized.credentials,
        cache: input.cache, signal: input.signal
      }).then(function (response) {
        if (!response.ok) {
          return parseJsonBody(response).then(function (payload) {
            throw new VdrSuitePublicClientError(path, response.status, payload, response);
          });
        }
        const type = headerValue(response, 'Content-Type');
        if (!['image/png', 'image/jpeg', 'image/webp'].includes(type))
          throw new Error('Unexpected artwork Content-Type');
        return response.arrayBuffer().then(function (bytes) {
          return {contentType: type, bytes: bytes};
        });
      });
    }

    // Public-v1 single metadata identity resolver for Web, TV and other clients.
    // Pure read despite POST: no assignment, import or native writer action.
    function requestMetadataResolve(options) {
      const o = options && typeof options === 'object' ? options : {};
      const path = mediaImportPath(o, 'metadata/resolve');
      if (!['series', 'movie'].includes(o.kind) ||
          typeof o.title !== 'string' || o.title.length < 2 ||
          o.title.length > 160)
        throw new Error('Metadata resolve requires kind and title');
      if (o.seriesOnly === true &&
          (o.kind !== 'series' || o.seasonNumber !== undefined ||
           o.episodeNumber !== undefined || o.episodeTitle !== undefined))
        throw new Error('Series-only metadata does not take episode coordinates');
      if (o.kind === 'series' && o.seriesOnly !== true &&
          (!Number.isInteger(o.seasonNumber) || o.seasonNumber < 1 ||
           !Number.isInteger(o.episodeNumber) || o.episodeNumber < 1))
        throw new Error('Metadata episode resolve requires season and episode');
      const payload = {kind: o.kind, title: o.title};
      if (o.seriesOnly === true) payload.seriesOnly = 1;
      else if (o.kind === 'series') {
        payload.seasonNumber = o.seasonNumber;
        payload.episodeNumber = o.episodeNumber;
        if (typeof o.episodeTitle === 'string' && o.episodeTitle.length)
          payload.episodeTitle = o.episodeTitle;
      }
      if (o.year !== undefined) {
        if (!Number.isInteger(o.year) || o.year < 1900 || o.year > 9999)
          throw new Error('Metadata release year is invalid');
        payload.year = o.year;
      }
      const headers = Object.assign({Accept:'application/json'},
        defaultHeaders, copyHeaders(o.headers),
        {'Content-Type': 'application/json'});
      return fetchImpl(buildUrl(baseUrl, path), {
        method: 'POST', headers,
        credentials: o.credentials !== undefined
          ? o.credentials : normalized.credentials,
        signal: o.signal, body: JSON.stringify(payload)
      }).then(function (response) {
        return parseJsonBody(response).then(function (data) {
          if (!response.ok)
            throw new VdrSuitePublicClientError(path,
              response.status, data, response);
          return data;
        });
      });
    }

    // Map one already selected VOD projection to the existing resolver.
    // No implicit catalog-wide enrichment, private locator, or provider ID
    // is sent to TMDb; the existing Core matcher owns identity decisions.
    function requestIptvVodMetadata(options) {
      const o=options&&typeof options==='object'?options:{};
      const item=o.item;
      const identity=item&&typeof item.id==='string'&&item.id.match(/^vod_([a-f0-9]{32})_([mse])_[A-Za-z0-9_]+$/);
      if(!identity||item.id.length>128)throw new Error('Invalid IPTV VOD identity');
      const input={backendId:o.backendId,headers:o.headers,credentials:o.credentials,signal:o.signal};
      const type=identity[2];
      if(type==='e'){
        const series=o.series;
        if(!series||series.id!==item.seriesId||typeof series.id!=='string'||
           !series.id.startsWith('vod_'+identity[1]+'_s_')||
           !Number.isSafeInteger(item.season)||item.season<1||
           !Number.isSafeInteger(item.episode)||item.episode<1)
          throw new Error('IPTV episode metadata requires the exact parent series and coordinates');
        input.kind='series';input.title=series.title;
        input.seasonNumber=item.season;input.episodeNumber=item.episode;
        if(typeof item.title==='string'&&item.title.length)input.episodeTitle=item.title;
        if(Number.isInteger(series.year)&&series.year>=1900&&series.year<=9999)input.year=series.year;
      }else{
        input.kind=type==='m'?'movie':'series';input.title=item.title;
        if(type==='s')input.seriesOnly=true;
        if(Number.isInteger(item.year)&&item.year>=1900&&item.year<=9999)input.year=item.year;
      }
      return requestMetadataResolve(input);
    }

    function requestMetadataArtwork(options) {
      const o=options&&typeof options==='object'?options:{};
      const c=o.candidate;
      if(!c||c.providerId!=='tmdb'||!['movie','tv','tv-season','tv-episode'].includes(c.externalNamespace)||
         typeof c.externalId!=='string'||!/^[0-9]{1,16}$/.test(c.externalId)||
         typeof c.posterReference!=='string'||!/^\/[A-Za-z0-9_.-]{5,255}$/.test(c.posterReference)||
         c.posterReference.includes('..'))
        throw new Error('Metadata artwork requires a valid TMDb candidate');
      const path=mediaImportPath(o,'metadata/artwork')+'?externalNamespace='+encodeURIComponent(c.externalNamespace)+
        '&externalId='+encodeURIComponent(c.externalId)+'&posterReference='+encodeURIComponent(c.posterReference);
      return requestArtworkImage(path,o);
    }

    function requestMediaImport(options) {
      const requestOptions = options && typeof options === 'object' ? options : {};
      const path = mediaImportPath(requestOptions, 'media-imports');
      if (typeof requestOptions.sourceId !== 'string' ||
          !/^[A-Za-z0-9_-]{16,64}$/.test(requestOptions.sourceId)) {
        throw new Error('Media Import requires opaque sourceId');
      }
      if (typeof requestOptions.idempotencyKey !== 'string' ||
          !/^[!-~]{1,160}$/.test(requestOptions.idempotencyKey)) {
        throw new Error('Media Import requires valid Idempotency-Key');
      }
      if (requestOptions.videoDecision !== undefined &&
          !['local', 'desktop', 'skip', 'release', 'duplicate', 'delete_duplicate'].includes(requestOptions.videoDecision)) {
        throw new Error('Media Import requires an explicit supported video decision');
      }
      if (requestOptions.metadata !== undefined &&
          (typeof requestOptions.metadata !== 'string' ||
           requestOptions.metadata.length > 4096 ||
           !/^v(?:1|2)\|(episode|movie)\|/.test(requestOptions.metadata)))
        throw new Error('Invalid Media Import metadata snapshot');
      if (requestOptions.historicalRetry !== undefined &&
          (typeof requestOptions.historicalRetry !== 'string' ||
           !/^op_[0-9a-f]{32}:[1-9][0-9]{0,18}$/.test(requestOptions.historicalRetry) ||
           requestOptions.metadata !== undefined ||
           (requestOptions.videoDecision !== undefined && requestOptions.videoDecision !== 'local')))
        throw new Error('Invalid historical Media Import repeat confirmation');
      const headers = Object.assign(
        {Accept: 'application/json'},
        defaultHeaders,
        copyHeaders(requestOptions.headers),
        {'Content-Type': 'application/json',
          'Idempotency-Key': requestOptions.idempotencyKey}
      );
      return fetchImpl(buildUrl(baseUrl, path), {
        method: 'POST',
        headers: headers,
        credentials: requestOptions.credentials !== undefined
          ? requestOptions.credentials : normalized.credentials,
        cache: 'no-store',
        signal: requestOptions.signal,
        body: JSON.stringify(Object.assign(
          {sourceId: requestOptions.sourceId},
          requestOptions.videoDecision
            ? {videoDecision: requestOptions.videoDecision} : {},
          requestOptions.metadata
            ? {metadata: requestOptions.metadata} : {},
          requestOptions.historicalRetry
            ? {historicalRetry: requestOptions.historicalRetry} : {}))
      }).then(function (response) {
        const location = headerValue(response, 'Location');
        const entityTag = headerValue(response, 'ETag');
        return parseJsonBody(response).then(function (payload) {
          if (!response.ok) {
            throw new VdrSuitePublicClientError(path, response.status, payload, response);
          }
          return {status: response.status, location: location,
            etag: entityTag, data: payload};
        });
      });
    }



    function requestMediaImportBatch(options) {
      const value = options && typeof options === 'object' ? options : {};
      const path = mediaImportPath(value, 'media-imports');
      if (typeof value.idempotencyKey !== 'string' ||
          !/^mb1_[0-9a-f]{32}$/.test(value.idempotencyKey) ||
          !Array.isArray(value.batch) ||
          value.batch.length < 2 || value.batch.length > 100 ||
          value.batch.some(function (item) {
            return !item || typeof item.sourceId !== 'string' ||
              !/^[A-Za-z0-9_-]{16,64}$/.test(item.sourceId) ||
              (item.metadata !== undefined && item.metadata !== '' &&
               (typeof item.metadata !== 'string' ||
                item.metadata.length > 4096 ||
                !/^v(?:1|2)\|(episode|movie)\|/.test(item.metadata)));
          }))
        throw new Error('Media Import batch requires confirmed opaque sources');
      const headers = Object.assign(
        {Accept: 'application/json'}, defaultHeaders,
        copyHeaders(value.headers),
        {'Content-Type': 'application/json',
         'Idempotency-Key': value.idempotencyKey});
      return fetchImpl(buildUrl(baseUrl, path), {
        method: 'POST', headers: headers,
        credentials: value.credentials !== undefined
          ? value.credentials : normalized.credentials,
        cache: 'no-store',
        body: JSON.stringify({batch: value.batch.map(function (item) {
          return Object.assign({sourceId: item.sourceId},
            item.metadata ? {metadata: item.metadata} : {});
        })})
      }).then(function (response) {
        const location = headerValue(response, 'Location');
        return parseJsonBody(response).then(function (payload) {
          if (!response.ok)
            throw new VdrSuitePublicClientError(path, response.status, payload, response);
          return {status: response.status, location: location, data: payload};
        });
      });
    }

    function requestMediaShrinkPlan(options) {
      const value = options && typeof options === 'object' ? options : {};
      const path = mediaImportPath(value, 'media-shrink-plans');
      if (typeof value.recordingId !== 'string' ||
          !/^rec_[0-9a-f]{32}$/.test(value.recordingId)) {
        throw new Error('HEVC plan requires canonical recordingId');
      }
      const headers = Object.assign(
        {Accept: 'application/json'}, defaultHeaders, copyHeaders(value.headers),
        {'Content-Type': 'application/json'}
      );
      return fetchImpl(buildUrl(baseUrl, path), {
        method: 'POST', headers: headers,
        credentials: value.credentials !== undefined
          ? value.credentials : normalized.credentials,
        cache: 'no-store', signal: value.signal,
        body: JSON.stringify({recordingId: value.recordingId})
      }).then(function (response) {
        return parseJsonBody(response).then(function (payload) {
          if (!response.ok) {
            throw new VdrSuitePublicClientError(
              path, response.status, payload, response);
          }
          return payload;
        });
      });
    }

    // Stage and Publish are distinct, explicitly idempotent Core mutations.
    // Browser requests never carry a native recording/candidate path.
    function requestMediaShrinkMutation(options, action) {
      const value = options && typeof options === 'object' ? options : {};
      if (typeof value.idempotencyKey !== 'string' ||
          !/^[A-Za-z0-9_.:-]{8,128}$/.test(value.idempotencyKey)) {
        throw new Error('HEVC mutation requires a stable Idempotency-Key');
      }
      let payload;
      let suffix;
      if (action === 'stage') {
        if (typeof value.recordingId !== 'string' ||
            !/^rec_[0-9a-f]{32}$/.test(value.recordingId) ||
            !['software', 'vaapi', 'qsv', 'nvenc'].includes(value.encoder) ||
            !Number.isInteger(value.maxHeight) ||
            (value.maxHeight !== 0 &&
              (value.maxHeight < 480 || value.maxHeight > 2160)) ||
            typeof value.nightMode !== 'boolean') {
          throw new Error('Invalid HEVC stage selection');
        }
        payload = {recordingId: value.recordingId, encoder: value.encoder,
          maxHeight: value.maxHeight, nightMode: value.nightMode};
        if (value.autoPublish === true) payload.autoPublish = true;
        suffix = 'media-shrink-stages';
      } else if (action === 'publish') {
        if (typeof value.reviewId !== 'string' ||
            !/^shk_[0-9a-f]{32}$/.test(value.reviewId) ||
            value.revision !== 1) {
          throw new Error('HEVC publish requires reviewed candidate revision 1');
        }
        payload = {reviewId: value.reviewId, revision: 1};
        suffix = 'media-shrink-publications';
      } else {
        throw new Error('Unknown HEVC mutation');
      }
      const path = mediaImportPath(value, suffix);
      const headers = Object.assign(
        {Accept: 'application/json'}, defaultHeaders, copyHeaders(value.headers),
        {'Content-Type': 'application/json',
          'Idempotency-Key': value.idempotencyKey}
      );
      return fetchImpl(buildUrl(baseUrl, path), {
        method: 'POST', headers: headers,
        credentials: value.credentials !== undefined
          ? value.credentials : normalized.credentials,
        cache: 'no-store', signal: value.signal,
        body: JSON.stringify(payload)
      }).then(function (response) {
        return parseJsonBody(response).then(function (body) {
          if (!response.ok) {
            throw new VdrSuitePublicClientError(
              path, response.status, body, response);
          }
          return body;
        });
      });
    }

    function requestMediaCheck(options) {
      const value = options && typeof options === 'object' ? options : {};
      const path = mediaImportPath(value, 'media-checks');
      if (typeof value.recordingId !== 'string' ||
          !/^rec_[0-9a-f]{32}$/.test(value.recordingId)) {
        throw new Error('Media Check requires canonical recordingId');
      }
      if (value.mode !== 'structure' && value.mode !== 'decode') {
        throw new Error('Media Check mode must be structure or decode');
      }
      const headers = Object.assign(
        {Accept: 'application/json'}, defaultHeaders, copyHeaders(value.headers),
        {'Content-Type': 'application/json'}
      );
      return fetchImpl(buildUrl(baseUrl, path), {
        method: 'POST', headers: headers,
        credentials: value.credentials !== undefined
          ? value.credentials : normalized.credentials,
        cache: 'no-store', signal: value.signal,
        body: JSON.stringify({recordingId: value.recordingId, mode: value.mode})
      }).then(function (response) {
        return parseJsonBody(response).then(function (payload) {
          if (!response.ok) {
            throw new VdrSuitePublicClientError(path, response.status, payload, response);
          }
          return payload;
        });
      });
    }

    function requestDevicePairingCreate(payload, options) {
      const requestOptions = options && typeof options === 'object' ? options : {};
      const headers = Object.assign(
        {Accept: 'application/json'},
        defaultHeaders,
        copyHeaders(requestOptions.headers)
      );
      headers['Content-Type'] = 'application/json';

      return fetchImpl(buildUrl(baseUrl, '/api/v1/device-pairings'), {
        method: 'POST',
        headers: headers,
        credentials: requestOptions.credentials !== undefined
          ? requestOptions.credentials
          : normalized.credentials,
        signal: requestOptions.signal,
        body: JSON.stringify(payload)
      }).then(function (response) {
        const location = headerValue(response, 'Location');
        return parseJsonBody(response).then(function (responsePayload) {
          if (!response.ok) {
            throw new VdrSuitePublicClientError(
              '/api/v1/device-pairings',
              response.status,
              responsePayload,
              response
            );
          }
          return {
            status: response.status,
            location: location,
            data: responsePayload
          };
        });
      });
    }


    function requestDeviceCredentialIssue(options) {
      const path = devicePairingItemPath(options) + '/credential';
      return fetchImpl(buildUrl(baseUrl, path), {
        method: 'POST',
        headers: {
          Accept: 'application/json',
          'X-VDR-Suite-Pairing-Token': options.pairingToken
        },
        credentials: 'omit',
        cache: 'no-store',
        signal: options.signal
      }).then(function (response) {
        return parseJsonBody(response).then(function (payload) {
          if (!response.ok) {
            throw new VdrSuitePublicClientError(
              path, response.status, payload, response
            );
          }
          return {
            status: response.status,
            data: payload
          };
        });
      });
    }

    function nativeSearchTimerPath(options, suffix) {
      const o = options && typeof options === 'object' ? options : {};
      if (typeof o.backendId !== 'string' ||
          !/^[A-Za-z0-9._-]{1,128}$/.test(o.backendId) ||
          typeof o.searchTimerId !== 'string' ||
          !/^st_[0-9a-f]{32}$/.test(o.searchTimerId))
        throw new Error('canonical public SearchTimer ID and backendId required');
      return '/api/v1/search-timers/' + o.searchTimerId + '/' + suffix +
        '?backend=' + encodeURIComponent(o.backendId);
    }

    function nativeSearchTimerMutation(options) {
      const o = options && typeof options === 'object' ? options : {};
      const booleans = ['matchCase','compareTitle','compareSubtitle','compareSummary','useDayOfWeek','useSeriesRecording','useVps','useExtendedEpgInfo','avoidRepeats','repeatCompareTitle','repeatCompareSummary','useInFavorites','unmuteSoundOnSwitch','repeatCompareSubtitle','compareTime','useTime','useDuration','compareCategories','ignoreMissingEpgCategories'];
      const integers = ['mode','dayOfWeek','priority','lifetime','marginStartMinutes','marginStopMinutes','searchTimerAction','allowedRepeats','repeatsWithinDays','deleteRecordingsAfterDays','keepRecordings','switchMinutesBefore','pauseOnRecordings','tolerance','deleteMode','deleteAfterCountRecordings','deleteAfterDaysOfFirstRecording','summaryMatch','repeatCompareSubtitleMode','repeatCompareTimeMode','useChannel','startTime','stopTime','durationMinMinutes','durationMaxMinutes','blacklistMode','activeMode'];
      const strings = ['directory','channels','channelMin','channelMax','blacklistIds','extendedEpgInfo','contentDescriptors','activeFrom','activeUntil','repeatCompareCategoriesMask'];
      const settingFields = [...booleans,...integers,...strings];
      const allowed = new Set(['backendId','searchTimerId','action','query',
        'confirmed','previewAcknowledged','ifMatch','idempotencyKey',
        'headers','credentials','signal',...settingFields]);
      Object.keys(o).forEach(function (key) {
        if (!allowed.has(key))
          throw new Error('unsupported native SearchTimer mutation option: ' + key);
      });
      const path = nativeSearchTimerPath(o, 'mutations');
      if (!['update','activate','deactivate','delete'].includes(o.action) ||
          o.confirmed !== true ||
          typeof o.ifMatch !== 'string' ||
          !/^"sr_[0-9a-f]{32}"$/.test(o.ifMatch) ||
          typeof o.idempotencyKey !== 'string' ||
          !/^[A-Za-z0-9._:-]{1,160}$/.test(o.idempotencyKey))
        throw new Error('guarded SearchTimer mutation confirmation, revision and idempotency key required');
      if (o.action === 'activate' && o.previewAcknowledged !== true)
        throw new Error('activation requires explicit fresh EPG preview acknowledgement');
      const suppliedSettings = settingFields.filter(key => o[key] !== undefined);
      if (o.action === 'update') {
        if (o.query !== undefined && (typeof o.query !== 'string' || o.query.length === 0 ||
            o.query.length > 200 || /[\x00-\x1f\x7f]/.test(o.query)))
          throw new Error('invalid SearchTimer update query');
        if (o.query === undefined && !suppliedSettings.length)
          throw new Error('SearchTimer update needs a query or settings');
        for (const key of suppliedSettings) {
          if ((booleans.includes(key) && typeof o[key] !== 'boolean') ||
              (integers.includes(key) && (!Number.isInteger(o[key]) || o[key] < -2147483648 || o[key] > 2147483647)) ||
              (strings.includes(key) && typeof o[key] !== 'string'))
            throw new Error('invalid SearchTimer update setting: ' + key);
        }
      } else if (o.query !== undefined || suppliedSettings.length) {
        throw new Error('query and settings are allowed only for update');
      }
      const headers = Object.assign({Accept:'application/json'},
        defaultHeaders,copyHeaders(o.headers));
      headers['Content-Type'] = 'application/json';
      headers['If-Match'] = o.ifMatch;
      headers['Idempotency-Key'] = o.idempotencyKey;
      const payload = {action:o.action,confirmed:true};
      if (o.action === 'update') {
        if (o.query !== undefined) payload.query = o.query;
        suppliedSettings.forEach(key => { payload[key] = o[key]; });
      }
      return fetchImpl(buildUrl(baseUrl,path), {
        method:'POST',headers,
        credentials:o.credentials !== undefined ? o.credentials : normalized.credentials,
        signal:o.signal,body:JSON.stringify(payload)
      }).then(function (response) {
        const location = headerValue(response,'Location');
        return parseJsonBody(response).then(function (data) {
          if (!response.ok) throw new VdrSuitePublicClientError(path,response.status,data,response);
          return {status:response.status,location,data};
        });
      });
    }

    // Full provider vocabulary, shared by Samsung/VIDAA/Browser consumers.
    // There is only one native CREATE route: POST /api/v1/search-timers.
    function requestSearchTimerCreate(options) {
      const o = options && typeof options === 'object' ? options : {};
      const allowed = new Set([
        'name',
        'query',
        'active',
        'directory',
        'priority',
        'lifetime',
        'marginStartMinutes',
        'marginStopMinutes',
        'useVps',
        'useChannel',
        'channels',
        'channelMin',
        'channelMax',
        'useTime',
        'startTime',
        'stopTime',
        'useDuration',
        'durationMinMinutes',
        'durationMaxMinutes',
        'useDayOfWeek',
        'dayOfWeek',
        'avoidRepeats',
        'allowedRepeats',
        'repeatsWithinDays',
        'compareTitle',
        'compareSubtitle',
        'compareSummary',
        'repeatCompareTitle',
        'repeatCompareSubtitle',
        'repeatCompareSummary',
        'compareCategories',
        'compareTime',
        'useSeriesRecording',
        'keepRecordings',
        'deleteMode',
        'searchTimerAction',
        'blacklistMode',
        'blacklistIds',
        'matchCase',
        'summaryMatch',
        'useExtendedEpgInfo',
        'extendedEpgInfo',
        'ignoreMissingEpgCategories',
        'contentDescriptors',
        'useInFavorites',
        'activeFrom',
        'activeUntil',
        'pauseOnRecordings',
        'switchMinutesBefore',
        'unmuteSoundOnSwitch',
        'deleteRecordingsAfterDays',
        'deleteAfterCountRecordings',
        'deleteAfterDaysOfFirstRecording',
        'mode',
        'tolerance',
        'confirmed',
        'backendId',
        'idempotencyKey',
        'headers',
        'credentials',
        'signal'
      ]);
      Object.keys(o).forEach(function (key) {
        if (!allowed.has(key)) throw new Error('unsupported SearchTimer field: ' + key);
      });
      if (typeof o.backendId !== 'string' ||
          !/^[A-Za-z0-9._-]{1,128}$/.test(o.backendId) ||
          typeof o.name !== 'string' || o.name !== o.query ||
          o.name.length < 2 || o.name.length > 240 ||
          typeof o.active !== 'boolean' || o.confirmed !== true ||
          !Number.isInteger(o.mode) || o.mode < 0 || o.mode > 5 ||
          typeof o.compareTitle !== 'boolean' ||
          typeof o.compareSubtitle !== 'boolean' ||
          typeof o.compareSummary !== 'boolean' ||
          !(o.compareTitle || o.compareSubtitle || o.compareSummary) ||
          typeof o.idempotencyKey !== 'string' ||
          !/^[A-Za-z0-9._:-]{1,160}$/.test(o.idempotencyKey))
        throw new Error('SearchTimer CREATE requires validated scope, settings, confirmation and idempotency key');
      const tolerance = o.tolerance === undefined ? 0 : o.tolerance;
      if (!Number.isInteger(tolerance) || tolerance < 0 ||
          tolerance > 3 || (o.mode !== 5 && tolerance !== 0))
        throw new Error('invalid SearchTimer tolerance');
      const payload = {name:o.name,query:o.query,active:o.active,
        confirmed:true,mode:o.mode,tolerance:tolerance,
        compareTitle:o.compareTitle,compareSubtitle:o.compareSubtitle,
        compareSummary:o.compareSummary};
      const optional = [
        'directory',
        'priority',
        'lifetime',
        'marginStartMinutes',
        'marginStopMinutes',
        'useVps',
        'useChannel',
        'channels',
        'channelMin',
        'channelMax',
        'useTime',
        'startTime',
        'stopTime',
        'useDuration',
        'durationMinMinutes',
        'durationMaxMinutes',
        'useDayOfWeek',
        'dayOfWeek',
        'avoidRepeats',
        'allowedRepeats',
        'repeatsWithinDays',
        'repeatCompareTitle',
        'repeatCompareSubtitle',
        'repeatCompareSummary',
        'compareCategories',
        'compareTime',
        'useSeriesRecording',
        'keepRecordings',
        'deleteMode',
        'searchTimerAction',
        'blacklistMode',
        'blacklistIds',
        'matchCase',
        'summaryMatch',
        'useExtendedEpgInfo',
        'extendedEpgInfo',
        'ignoreMissingEpgCategories',
        'contentDescriptors',
        'useInFavorites',
        'activeFrom',
        'activeUntil',
        'pauseOnRecordings',
        'switchMinutesBefore',
        'unmuteSoundOnSwitch',
        'deleteRecordingsAfterDays',
        'deleteAfterCountRecordings',
        'deleteAfterDaysOfFirstRecording'
      ];
      optional.forEach(function (key) {
        if (o[key] !== undefined) payload[key] = o[key];
      });
      const strings = new Set(['name','query','directory','channels','channelMin','channelMax','blacklistIds','extendedEpgInfo','contentDescriptors','activeFrom','activeUntil']);
      const booleans = new Set(['active','useVps','useTime','useDuration','useDayOfWeek','avoidRepeats','compareTitle','compareSubtitle','compareSummary','repeatCompareTitle','repeatCompareSubtitle','repeatCompareSummary','compareCategories','compareTime','useSeriesRecording','matchCase','useExtendedEpgInfo','ignoreMissingEpgCategories','useInFavorites','pauseOnRecordings','unmuteSoundOnSwitch','confirmed']);
      const integers = new Set(['priority','lifetime','marginStartMinutes','marginStopMinutes','useChannel','startTime','stopTime','durationMinMinutes','durationMaxMinutes','dayOfWeek','allowedRepeats','repeatsWithinDays','keepRecordings','deleteMode','searchTimerAction','blacklistMode','summaryMatch','switchMinutesBefore','deleteRecordingsAfterDays','deleteAfterCountRecordings','deleteAfterDaysOfFirstRecording','mode','tolerance']);
      Object.keys(payload).forEach(function (key) {
        const value = payload[key];
        if (strings.has(key) &&
            (typeof value !== 'string' || value.length > (key === 'name' ||
                key === 'query' ? 240 : 4096)))
          throw new Error('invalid SearchTimer text option: ' + key);
        if (booleans.has(key) && typeof value !== 'boolean')
          throw new Error('invalid SearchTimer boolean option: ' + key);
        if (integers.has(key) && (!Number.isInteger(value) ||
            value < -2147483648 || value > 2147483647))
          throw new Error('invalid SearchTimer integer option: ' + key);
      });
      if (payload.useChannel !== undefined &&
          ![0,1,2,3].includes(payload.useChannel))
        throw new Error('invalid SearchTimer channel filter');
      if (payload.useTime === true &&
          ['startTime','stopTime'].some(function (key) {
            const t = payload[key];
            return !Number.isInteger(t) || t < 0 || t > 2359 || t % 100 >= 60;
          }))
        throw new Error('invalid SearchTimer HHMM time range');
      const path = '/api/v1/search-timers?backend=' +
        encodeURIComponent(o.backendId);
      const headers = Object.assign({Accept:'application/json'},
        defaultHeaders,copyHeaders(o.headers));
      if (headers['If-Match'] !== undefined ||
          headers['if-match'] !== undefined)
        throw new Error('SearchTimer CREATE cannot have If-Match');
      headers['Content-Type'] = 'application/json';
      headers['Idempotency-Key'] = o.idempotencyKey;
      return fetchImpl(buildUrl(baseUrl,path), {
        method:'POST',headers,
        credentials:o.credentials !== undefined ? o.credentials :
          normalized.credentials,
        signal:o.signal,
        body:JSON.stringify(payload)
      }).then(function (response) {
        const location = headerValue(response,'Location');
        return parseJsonBody(response).then(function (data) {
          if (!response.ok)
            throw new VdrSuitePublicClientError(path,response.status,data,response);
          return {status:response.status,location,data};
        });
      });
    }

    // Backward-compatible convenience wrapper; no separate writer or route.
    function requestInactiveSearchTimerCreate(options) {
      const o = options && typeof options === 'object' ? options : {};
      const allowed = new Set(['backendId','name','query','active','mode',
        'tolerance','compareTitle','compareSubtitle','compareSummary',
        'idempotencyKey','previewAcknowledged','confirmed','headers',
        'credentials','signal']);
      Object.keys(o).forEach(function (key) {
        if (!allowed.has(key))
          throw new Error('unsupported SearchTimer staging field: ' + key);
      });
      if (o.active !== false || o.previewAcknowledged !== true ||
          o.confirmed !== true || ![0,1,2,3,5].includes(o.mode))
        throw new Error('Legacy staging wrapper requires inactive, preview acknowledgement and confirmation');
      const staged = Object.assign({},o);
      delete staged.previewAcknowledged;
      return requestSearchTimerCreate(staged);
    }

    function requestRevisioned(path, options) {
      const requestOptions = options && typeof options === 'object' ? options : {};
      if (requestOptions.ifNoneMatch !== undefined
          && (typeof requestOptions.ifNoneMatch !== 'string'
              || requestOptions.ifNoneMatch === '')) {
        throw new Error('ifNoneMatch must be a non-empty string');
      }

      const headers = Object.assign(
        {Accept: 'application/json'},
        defaultHeaders,
        copyHeaders(requestOptions.headers)
      );
      if (requestOptions.ifNoneMatch !== undefined) {
        headers['If-None-Match'] = requestOptions.ifNoneMatch;
      }

      return fetchImpl(buildUrl(baseUrl, path), {
        method: 'GET',
        headers: headers,
        credentials: requestOptions.credentials !== undefined
          ? requestOptions.credentials
          : normalized.credentials,
        cache: requestOptions.cache,
        signal: requestOptions.signal
      }).then(function (response) {
        const entityTag = headerValue(response, 'ETag');
        if (response.status === 304) {
          return {
            status: 304,
            etag: entityTag,
            data: null
          };
        }

        return parseJsonBody(response).then(function (payload) {
          if (!response.ok) {
            throw new VdrSuitePublicClientError(path, response.status, payload, response);
          }
          return {
            status: response.status,
            etag: entityTag,
            data: payload
          };
        });
      });
    }



    function requestAccountCreate(payload, options) {
      const requestOptions = options && typeof options === 'object' ? options : {};
      if (typeof requestOptions.idempotencyKey !== 'string'
          || requestOptions.idempotencyKey === '') {
        throw new Error('idempotencyKey must be a non-empty caller-owned key');
      }

      const headers = Object.assign(
        {Accept: 'application/json'},
        defaultHeaders,
        copyHeaders(requestOptions.headers)
      );
      headers['Content-Type'] = 'application/json';
      headers['Idempotency-Key'] = requestOptions.idempotencyKey;

      return fetchImpl(buildUrl(baseUrl, '/api/v1/accounts'), {
        method: 'POST',
        headers: headers,
        credentials: requestOptions.credentials !== undefined
          ? requestOptions.credentials
          : normalized.credentials,
        signal: requestOptions.signal,
        body: JSON.stringify(payload)
      }).then(function (response) {
        const entityTag = headerValue(response, 'ETag');
        const location = headerValue(response, 'Location');
        return parseJsonBody(response).then(function (responsePayload) {
          if (!response.ok) {
            throw new VdrSuitePublicClientError(
              '/api/v1/accounts',
              response.status,
              responsePayload,
              response
            );
          }
          return {
            status: response.status,
            location: location,
            etag: entityTag,
            data: responsePayload
          };
        });
      });
    }


    function requestAccountMutation(path, payload, options) {
      const requestOptions = options && typeof options === 'object' ? options : {};
      if (typeof requestOptions.ifMatch !== 'string' || requestOptions.ifMatch === '') {
        throw new Error('ifMatch must be a non-empty opaque ETag');
      }

      const headers = Object.assign(
        {Accept: 'application/json'},
        defaultHeaders,
        copyHeaders(requestOptions.headers)
      );
      headers['Content-Type'] = 'application/json';
      headers['If-Match'] = requestOptions.ifMatch;

      return fetchImpl(buildUrl(baseUrl, path), {
        method: 'POST',
        headers: headers,
        credentials: requestOptions.credentials !== undefined
          ? requestOptions.credentials
          : normalized.credentials,
        signal: requestOptions.signal,
        body: JSON.stringify(payload)
      }).then(function (response) {
        const entityTag = headerValue(response, 'ETag');
        return parseJsonBody(response).then(function (responsePayload) {
          if (!response.ok) {
            throw new VdrSuitePublicClientError(
              path,
              response.status,
              responsePayload,
              response
            );
          }
          return {
            status: response.status,
            etag: entityTag,
            data: responsePayload
          };
        });
      });
    }


    function requestTimerCreate(path, options) {
      const requestOptions = options && typeof options === 'object' ? options : {};
      if (typeof requestOptions.ifMatch !== 'string' || requestOptions.ifMatch === '') {
        throw new Error('ifMatch must be a non-empty opaque ETag');
      }
      if (typeof requestOptions.idempotencyKey !== 'string'
          || requestOptions.idempotencyKey === '') {
        throw new Error('idempotencyKey must be a non-empty caller-owned key');
      }

      const headers = Object.assign(
        {Accept: 'application/json'},
        defaultHeaders,
        copyHeaders(requestOptions.headers)
      );
      headers['Content-Type'] = 'application/json';
      headers['If-Match'] = requestOptions.ifMatch;
      headers['Idempotency-Key'] = requestOptions.idempotencyKey;

      return fetchImpl(buildUrl(baseUrl, path), {
        method: 'POST',
        headers: headers,
        credentials: requestOptions.credentials !== undefined
          ? requestOptions.credentials
          : normalized.credentials,
        signal: requestOptions.signal,
        body: '{}'
      }).then(function (response) {
        const entityTag = headerValue(response, 'ETag');
        const location = headerValue(response, 'Location');
        return parseJsonBody(response).then(function (payload) {
          if (!response.ok) {
            throw new VdrSuitePublicClientError(path, response.status, payload, response);
          }
          return {
            status: response.status,
            location: location,
            etag: entityTag,
            data: payload
          };
        });
      });
    }



    // F5.6: Submit a manual one-shot or VDR-weekly native TimerIntent. This is an
    // Operation resource, NOT a synchronous Timer-creation confirmation.
    // Preserve the caller's key on a retry; never replay a native write here.
    function submitManualTimerIntent(input) {
      const o = input && typeof input === 'object' ? input : {};
      const p = o.payload;
      const path = '/api/v1/manual/timer-intents';
      const fields = ['backendId', 'channelId', 'title', 'directory',
        'startAt', 'stopAt', 'priority', 'lifetime', 'enabled', 'vps'];
      const hasWeekdays = !!p && Object.prototype.hasOwnProperty.call(p, 'weekdays');
      const hasAux = !!p && Object.prototype.hasOwnProperty.call(p, 'aux');
      const allowed = fields.concat(hasWeekdays ? ['weekdays'] : [], hasAux ? ['aux'] : []);
      // C++ JSON Cursor rejects isolated UTF-16 surrogates in escaped JSON.
      const invalidSurrogate = /[\uD800-\uDBFF](?![\uDC00-\uDFFF])|(^|[^\uD800-\uDBFF])[\uDC00-\uDFFF]/;
      if (!p || typeof p !== 'object' || Array.isArray(p) ||
          Object.keys(p).length !== allowed.length ||
          Object.keys(p).some(key => !allowed.includes(key)) ||
          fields.some(key => !Object.prototype.hasOwnProperty.call(p, key)) ||
          typeof p.backendId !== 'string' ||
          !/^[A-Za-z0-9._-]{1,128}$/.test(p.backendId) ||
          typeof p.channelId !== 'string' ||
          !/^[A-Za-z0-9._:-]{1,160}$/.test(p.channelId) ||
          typeof p.title !== 'string' || p.title.length < 1 ||
          new TextEncoder().encode(p.title).length > 1024 ||
          typeof p.directory !== 'string' ||
          new TextEncoder().encode(p.directory).length > 1024 ||
          invalidSurrogate.test(p.title) || invalidSurrogate.test(p.directory) ||
          (hasAux && (typeof p.aux !== 'string' ||
            new TextEncoder().encode(p.aux).length > 1024 ||
            invalidSurrogate.test(p.aux) || /[\0\r\n]/.test(p.aux) ||
            p.aux.includes('<vdr-suite-managed-timer'))) ||
          !Number.isSafeInteger(p.startAt) || p.startAt <= 0 ||
          !Number.isSafeInteger(p.stopAt) ||
          p.stopAt <= p.startAt || p.stopAt - p.startAt >= 86400 ||
          !Number.isInteger(p.priority) || p.priority < 0 || p.priority > 99 ||
          !Number.isInteger(p.lifetime) || p.lifetime < 0 || p.lifetime > 99 ||
          typeof p.enabled !== 'boolean' || typeof p.vps !== 'boolean' ||
          (hasWeekdays && (typeof p.weekdays !== 'string' ||
            !/^[M-][T-][W-][T-][F-][S-][S-]$/.test(p.weekdays))) ||
          typeof o.idempotencyKey !== 'string' ||
          !/^[!-~]{1,160}$/.test(o.idempotencyKey))
        throw new Error('Manual TimerIntent requires exact one-shot/weekly payload and Idempotency-Key');

      const requestBody = JSON.stringify(p);
      if (new TextEncoder().encode(requestBody).length > 4096)
        throw new Error('Manual TimerIntent JSON body exceeds 4096 UTF-8 bytes');

      const headers = Object.assign({Accept: 'application/json'},
        defaultHeaders, copyHeaders(o.headers));
      if (Object.keys(headers).some(name => name.toLowerCase() === 'if-match'))
        throw new Error('Manual TimerIntent CREATE has no EPG If-Match');
      // Fetch Headers treats names case-insensitively. Avoid two conflicting
      // copies of transport-owned fields from caller/default headers.
      Object.keys(headers).forEach(name => {
        const lower = name.toLowerCase();
        if (lower === 'content-type' || lower === 'idempotency-key')
          delete headers[name];
      });
      headers['Content-Type'] = 'application/json';
      headers['Idempotency-Key'] = o.idempotencyKey;
      return fetchImpl(buildUrl(baseUrl, path), {
        method: 'POST', headers,
        credentials: o.credentials !== undefined
          ? o.credentials : normalized.credentials,
        cache: 'no-store', signal: o.signal,
        body: requestBody
      }).then(response => parseJsonBody(response).then(data => {
        if (!response.ok)
          throw new VdrSuitePublicClientError(path, response.status, data, response);
        // HTTP 202 acknowledges only the durable Operation, not a Timer.
        return {status: response.status, data,
          location: headerValue(response, 'Location')};
      }));
    }

    // Native timers are current VDR snapshot resources, not TimerAssignments.
    // Keep their backendId/offset paging distinct from SearchTimer/Assignment
    // cursors and preserve the server's conditional ETag semantics on detail.
    function nativeTimerListQuery(query) {
      if (!query || typeof query !== 'object' || Array.isArray(query) ||
          typeof query.backendId !== 'string' ||
          !/^[A-Za-z0-9._-]{1,128}$/.test(query.backendId))
        throw new Error('Native Timer backendId required');
      const allowed = new Set(['backendId', 'offset', 'limit']);
      Object.keys(query).forEach(key => {
        if (!allowed.has(key))
          throw new Error('Unsupported native Timer query: ' + key);
      });
      const params = new URLSearchParams();
      params.set('backendId', query.backendId);
      if (query.offset !== undefined) {
        if (!Number.isInteger(query.offset) ||
            query.offset < 0 || query.offset > 100000)
          throw new Error('Native Timer offset must be 0..100000');
        params.set('offset', String(query.offset));
      }
      if (query.limit !== undefined) {
        if (!Number.isInteger(query.limit) ||
            query.limit < 1 || query.limit > 30)
          throw new Error('Native Timer limit must be 1..30');
        params.set('limit', String(query.limit));
      }
      return '?' + params.toString();
    }

    function nativeTimerItemPath(options, suffix) {
      if (!options || typeof options !== 'object' ||
          typeof options.backendId !== 'string' ||
          !/^[A-Za-z0-9._-]{1,128}$/.test(options.backendId) ||
          typeof options.timerId !== 'string' ||
          !/^[A-Za-z0-9._:-]{1,160}$/.test(options.timerId))
        throw new Error('Canonical native Timer ID and backendId required');
      return '/api/v1/native-timers/' + options.timerId +
        (suffix || '') + '?backendId=' + encodeURIComponent(options.backendId);
    }

    // Native VDR editor CREATE and external/unbound actions: one direct,
    // synchronous native action via the existing controller, not a durable Operation.
    // No auto retry after a transport failure or uncertain native outcome.
    function submitDirectNativeTimerAction(input, action) {
      const options = input && typeof input === 'object' ? input : {};
      if (!['create', 'update', 'delete'].includes(action))
        throw new Error('Unsupported direct native Timer action');
      const create = action === 'create';
      if (create && (typeof options.backendId !== 'string' ||
          !/^[A-Za-z0-9._-]{1,128}$/.test(options.backendId) || options.timerId))
        throw new Error('Canonical backendId and no timerId required for CREATE');
      const uri = create ? '/api/v1/native-timers/actions/create' :
        nativeTimerItemPath(options, '/direct-' + action);
      const source = options.payload && typeof options.payload === 'object' &&
        !Array.isArray(options.payload) ? options.payload : {};
      if ((source.backendId !== undefined && source.backendId !== options.backendId) ||
          (create ? !!source.timerId :
            source.timerId !== undefined && source.timerId !== options.timerId))
        throw new Error('Native Timer request identity mismatch');
      const payload = action === 'delete'
        ? {backendId: options.backendId, timerId: options.timerId}
        : Object.assign({}, source,
            {backendId: options.backendId, timerId: create ? '' : options.timerId});
      if (action !== 'delete' &&
          (!options.payload || typeof options.payload !== 'object' ||
           Array.isArray(options.payload)))
        throw new Error('Native Timer direct CREATE/UPDATE requires payload');
      const headers = Object.assign({Accept:'application/json'}, defaultHeaders,
        copyHeaders(options.headers), {'Content-Type':'application/json'});
      return fetchImpl(buildUrl(baseUrl, uri), {
        method:'POST', headers,
        credentials: options.credentials !== undefined
          ? options.credentials : normalized.credentials,
        signal: options.signal, body: JSON.stringify(payload)
      }).then(response => parseJsonBody(response).then(data => {
        if (!response.ok)
          throw new VdrSuitePublicClientError(uri,response.status,data,response);
        return {status:response.status, data};
      }));
    }

    function submitNativeTimerMutation(input, method) {
      const options = input && typeof input === 'object' ? input : {};
      const path = nativeTimerItemPath(options,
        method === 'POST' ? '/modifications' : '');
      if (typeof options.ifMatch !== 'string' || options.ifMatch.length === 0 ||
          typeof options.idempotencyKey !== 'string' ||
          options.idempotencyKey.length === 0)
        throw new Error('Native Timer mutation requires If-Match and Idempotency-Key');
      if (method === 'POST' &&
          (!options.payload || typeof options.payload !== 'object' ||
           Array.isArray(options.payload)))
        throw new Error('Native Timer modification requires caller-owned JSON payload');
      // Uncertain writes are never dispatched a second time.
      const headers = Object.assign({Accept: 'application/json'}, defaultHeaders,
        copyHeaders(options.headers), {
          'If-Match': options.ifMatch,
          'Idempotency-Key': options.idempotencyKey
        });
      const requestOptions = {
        method, headers,
        credentials: options.credentials !== undefined
          ? options.credentials : normalized.credentials,
        signal: options.signal
      };
      if (method === 'POST') {
        headers['Content-Type'] = 'application/json';
        requestOptions.body = JSON.stringify(options.payload);
      }
      return fetchImpl(buildUrl(baseUrl, path), requestOptions).then(
        response => parseJsonBody(response).then(data => {
          if (!response.ok)
            throw new VdrSuitePublicClientError(path,response.status,data,response);
          return {status: response.status, data,
            location: headerValue(response,'Location')};
        })
      );
    }

    function playbackAccountAdminPath(input) {
      if (!input || typeof input.deviceId !== 'string' ||
          !/^[A-Za-z0-9._-]{1,128}$/.test(input.deviceId))
        throw new Error('Exact Device ID required');
      return '/api/v1/devices/' + input.deviceId + '/playback-account';
    }

    function setPlaybackAccountForDevice(input) {
      const path = playbackAccountAdminPath(input);
      if (typeof input.accountId !== 'string' ||
          !/^[A-Za-z0-9._-]{0,128}$/.test(input.accountId) ||
          !Number.isSafeInteger(input.expectedRevision) ||
          input.expectedRevision < 0)
        throw new Error('Explicit accountId and current binding revision required');
      const headers = Object.assign({Accept: 'application/json'}, defaultHeaders,
        copyHeaders(input.headers), {'Content-Type':'application/json'});
      return fetchImpl(buildUrl(baseUrl, path), {
        method:'POST', headers,
        credentials:input.credentials !== undefined ? input.credentials : normalized.credentials,
        signal:input.signal,
        body:JSON.stringify({accountId:input.accountId,
          expectedRevision:input.expectedRevision})
      }).then(response => parseJsonBody(response).then(data => {
        if (!response.ok)
          throw new VdrSuitePublicClientError(path,response.status,data,response);
        return data;
      }));
    }

    function recordingPlaybackSessionId(input) {
      if (!input || typeof input !== 'object' ||
          typeof input.sessionId !== 'string' ||
          !/^ms_[0-9a-f]{32}$/.test(input.sessionId))
        throw new Error('Canonical Device recording sessionId required');
      return input.sessionId;
    }

    function recordingPlaybackCapabilities(input) {
      const capabilities = input.capabilities;
      const protocols = new Set(['hls', 'progressive']);
      const containers = new Set(['mpeg-ts', 'fmp4', 'mp4']);
      const codecs = new Set(['h264','h265','hevc','mpeg2video','aac',
        'ac3','eac3','mpeg-audio','mp2','mp3']);
      const supported = (name, allowed, nonempty) =>
        Array.isArray(capabilities[name]) &&
        (!nonempty || capabilities[name].length > 0) &&
        capabilities[name].every(x => typeof x === 'string' && allowed.has(x));
      if (!capabilities || typeof capabilities !== 'object' ||
          !supported('protocols', protocols, true) ||
          !supported('containers', containers, true) ||
          !supported('videoCodecs', codecs, false) ||
          !supported('audioCodecs', codecs, false) ||
          typeof capabilities.supportsByteRanges !== 'boolean' ||
          !Number.isInteger(capabilities.maxVideoWidth) ||
          capabilities.maxVideoWidth < 0 || capabilities.maxVideoWidth > 16384 ||
          !Number.isInteger(capabilities.maxVideoHeight) ||
          capabilities.maxVideoHeight < 0 || capabilities.maxVideoHeight > 16384 ||
          !Number.isInteger(capabilities.maxAudioChannels) ||
          capabilities.maxAudioChannels < 0 || capabilities.maxAudioChannels > 32)
        throw new Error('Explicit, measured Device codec and protocol capabilities required');
      return capabilities;
    }

    function startDeviceRecordingPlayback(input, browser = false) {
      const identity = recordingProgressIdentity(input);
      if (browser && (input.nativeMediaAccess !== undefined || input.capabilityProfile !== undefined))
        throw new Error('Device media options are not Browser playback options');
      const capabilities = recordingPlaybackCapabilities(input);
      const body = {...identity, capabilities};
      if (input.startPositionSeconds !== undefined) {
        if (!Number.isInteger(input.startPositionSeconds) ||
            input.startPositionSeconds < 0 ||
            input.startPositionSeconds > 2147483647)
          throw new Error('Invalid index-backed startPositionSeconds');
        body.startPositionSeconds = input.startPositionSeconds;
      }
      if (input.capabilityProfile !== undefined) {
        if (!input.capabilityProfile ||
            typeof input.capabilityProfile !== 'object' ||
            Array.isArray(input.capabilityProfile))
          throw new Error('Invalid verified Device capability profile');
        body.capabilityProfile = input.capabilityProfile;
      }
      // Both options are already supported by the existing Device MediaSession
      // owner; neither enables a second media path or changes the defaults.
      if (input.audioTrackId !== undefined) {
        if (typeof input.audioTrackId !== 'string' ||
            !/^audio-[1-9][0-9]{0,9}$/.test(input.audioTrackId))
          throw new Error('Invalid canonical audioTrackId');
        body.audioTrackId = input.audioTrackId;
      }
      if (input.nativeMediaAccess !== undefined) {
        if (typeof input.nativeMediaAccess !== 'boolean')
          throw new Error('nativeMediaAccess must be a boolean');
        body.nativeMediaAccess = input.nativeMediaAccess;
      }
      const path = browser ? '/api/v1/browser/recording-playback-sessions' : '/api/v1/recording-playback-sessions';
      return fetchImpl(buildUrl(baseUrl, path), {
        method: 'POST',
        headers: Object.assign({Accept: 'application/json'}, defaultHeaders,
          copyHeaders(input.headers), {'Content-Type':'application/json'}),
        credentials: input.credentials !== undefined ? input.credentials : normalized.credentials,
        signal: input.signal, body: JSON.stringify(body)
      }).then(response => parseJsonBody(response).then(data => {
        if (!response.ok)
          throw new VdrSuitePublicClientError(path, response.status, data, response);
        return data;
      }));
    }

    function browserRecordingSessionId(input) {
      if (!input || typeof input !== 'object' ||
          typeof input.sessionId !== 'string' ||
          !/^[A-Za-z0-9._:-]{1,128}$/.test(input.sessionId))
        throw new Error('Browser Recording sessionId required');
      return input.sessionId;
    }

    function browserRecordingControl(input, operation) {
      const sessionId = browserRecordingSessionId(input);
      if (typeof input.backendId !== 'string' ||
          !/^[A-Za-z0-9._-]{1,128}$/.test(input.backendId))
        throw new Error('Exact backendId required');
      const body = {operation, backendId: input.backendId, sessionId};
      if (operation === 'seek' || operation === 'select-audio-track') {
        if (!Number.isInteger(input.positionSeconds) || input.positionSeconds < 0 ||
            input.positionSeconds > 2147483647)
          throw new Error('Valid absolute positionSeconds required');
        body.positionSeconds = input.positionSeconds;
      }
      if (operation === 'select-audio-track') {
        if (typeof input.audioTrackId !== 'string' ||
            !/^audio-[1-9][0-9]{0,9}$/.test(input.audioTrackId))
          throw new Error('Invalid canonical audioTrackId');
        body.audioTrackId = input.audioTrackId;
        body.capabilities = recordingPlaybackCapabilities(input);
      }
      const path = '/api/v1/browser/recording-playback-sessions/control';
      return fetchImpl(buildUrl(baseUrl, path), {
        method: 'POST',
        headers: Object.assign({Accept: 'application/json'}, defaultHeaders,
          copyHeaders(input.headers), {'Content-Type':'application/json'}),
        credentials: input.credentials !== undefined ? input.credentials : normalized.credentials,
        signal: input.signal, body: JSON.stringify(body)
      }).then(response => parseJsonBody(response).then(data => {
        if (!response.ok)
          throw new VdrSuitePublicClientError(path, response.status, data, response);
        return data;
      }));
    }

    function deviceSessionRead(input) {
      const sessionId = recordingPlaybackSessionId(input);
      return request('/api/v1/recording-playback-sessions/' + sessionId, input);
    }

    function deviceSessionStop(input) {
      const sessionId = recordingPlaybackSessionId(input);
      if (typeof input.backendId !== 'string' ||
          !/^[A-Za-z0-9._-]{1,128}$/.test(input.backendId))
        throw new Error('Exact backendId required');
      const path = '/api/v1/recording-playback-sessions/' + sessionId + '/stop';
      return fetchImpl(buildUrl(baseUrl, path), {
        method: 'POST',
        headers: Object.assign({Accept: 'application/json'}, defaultHeaders,
          copyHeaders(input.headers), {'Content-Type':'application/json'}),
        credentials: input.credentials !== undefined ? input.credentials : normalized.credentials,
        signal: input.signal,
        body: JSON.stringify({operation:'stop',backendId:input.backendId,sessionId})
      }).then(response => parseJsonBody(response).then(data => {
        if (!response.ok)
          throw new VdrSuitePublicClientError(path, response.status, data, response);
        return data;
      }));
    }

    function playbackBackend(input) {
      return f3CanonicalId(input.backendId, 'Playback backendId', 128);
    }

    function playbackPost(path, body, input, accept) {
      return fetchImpl(buildUrl(baseUrl, path), {
        method: 'POST',
        headers: Object.assign({Accept: accept || 'application/json'}, defaultHeaders,
          copyHeaders(input.headers), {'Content-Type':'application/json'}),
        credentials: input.credentials !== undefined ? input.credentials : normalized.credentials,
        signal: input.signal, body: JSON.stringify(body)
      }).then(function (response) {
        if (!response.ok) {
          return parseJsonBody(response).then(function (data) {
            throw new VdrSuitePublicClientError(path, response.status, data, response);
          });
        }
        return response;
      });
    }

    function liveSessionCreate(input) {
      const backendId = playbackBackend(input);
      if (typeof input.channelId !== 'string' || !/^[A-Za-z0-9._:-]{1,128}$/.test(input.channelId) ||
          !input.capabilities || typeof input.capabilities !== 'object' ||
          Array.isArray(input.capabilities))
        throw new Error('Live playback requires exact channel and explicit capabilities');
      if (input.replacesSessionId !== undefined)
        throw new Error('Device live session switching uses STOP then CREATE');
      return playbackPost('/api/v1/live-playback-sessions', {
        resourceKind:'live-channel', backendId, channelId:input.channelId,
        capabilities:input.capabilities
      }, input).then(parseJsonBody);
    }

    function liveSessionStop(input) {
      const sessionId = recordingPlaybackSessionId(input);
      return playbackPost('/api/v1/live-playback-sessions/' + sessionId + '/stop', {
        operation:'stop', resourceKind:'live-channel', backendId:playbackBackend(input), sessionId
      }, input).then(parseJsonBody);
    }

    function recordingTrickplay(input) {
      const sessionId = recordingPlaybackSessionId(input);
      if (!Number.isInteger(input.seconds) || input.seconds < 0 || input.seconds > 43199)
        throw new Error('Trickplay seconds must be an integer from 0 to 43199');
      const path = '/api/v1/recording-playback-sessions/' + sessionId + '/trickplay?seconds=' + input.seconds;
      return fetchImpl(buildUrl(baseUrl, path), {
        method:'GET', headers:Object.assign({Accept:'image/jpeg'},defaultHeaders,copyHeaders(input.headers)),
        credentials:input.credentials !== undefined ? input.credentials : normalized.credentials,
        cache:'no-store',signal:input.signal
      }).then(function (response) {
        if (!response.ok)
          return parseJsonBody(response).then(data => {
            throw new VdrSuitePublicClientError(path, response.status, data, response);
          });
        const contentType = headerValue(response,'Content-Type');
        const sample = headerValue(response,'X-Trickplay-Sample-Seconds');
        if (contentType !== 'image/jpeg' || sample === null || !/^\d+$/.test(sample))
          throw new Error('Invalid trickplay image response');
        return response.arrayBuffer().then(bytes => ({
          contentType, sampleSeconds:Number(sample), bytes
        }));
      });
    }

    function selectRecordingSubtitle(input, browser = false) {
      const sessionId = browser
        ? browserRecordingSessionId(input) : recordingPlaybackSessionId(input);
      const backendId = playbackBackend(input);
      if (typeof input.subtitleTrackId !== 'string' ||
          !/^(off|subtitle-[1-9][0-9]*)$/.test(input.subtitleTrackId) ||
          !Number.isInteger(input.streamBasePositionSeconds) ||
          input.streamBasePositionSeconds < 0 || input.streamBasePositionSeconds > 2147483647)
        throw new Error('Subtitle selection requires a canonical track and stream base');
      if (input.deliveryFormat !== undefined && !['webvtt','bitmap-png'].includes(input.deliveryFormat))
        throw new Error('Unsupported subtitle delivery format');
      const path = browser ? '/api/v1/browser/recording-playback-sessions/control'
        : '/api/v1/recording-playback-sessions/' + sessionId + '/subtitles';
      return playbackPost(path, {
        operation:'select-subtitle-track',backendId,sessionId,
        subtitleTrackId:input.subtitleTrackId,
        streamBasePositionSeconds:input.streamBasePositionSeconds,
        ...(input.deliveryFormat !== undefined ? {deliveryFormat:input.deliveryFormat} : {})
      }, input, 'text/vtt, application/json').then(function(response) {
        const contentType = headerValue(response,'Content-Type');
        if (input.subtitleTrackId === 'off' && contentType &&
            contentType.split(';')[0].trim() === 'application/json')
          return parseJsonBody(response).then(data => ({contentType,data}));
        if (input.subtitleTrackId !== 'off' && input.deliveryFormat === 'bitmap-png') {
          if (!contentType || contentType.split(';')[0].trim() !== 'application/json')
            throw new Error('Unexpected bitmap subtitle Content-Type');
          return parseJsonBody(response).then(data => {
            const expected = '/api/v1/media/sessions/' + sessionId + '/recording/subtitles/' + input.subtitleTrackId + '/';
            if (!data || data.deliveryFormat !== 'bitmap-png' || data.basePath !== expected ||
                data.windowDurationMs !== 60000 || !data.mediaSession ||
                data.mediaSession.id !== sessionId || data.mediaSession.subtitleTrackId !== input.subtitleTrackId)
              throw new Error('Invalid bitmap subtitle manifest');
            return {contentType,data};
          });
        }
        if (input.subtitleTrackId !== 'off' && contentType &&
            contentType.split(';')[0].trim() === 'text/vtt')
          return response.text().then(text => {
            if (!text.startsWith('WEBVTT')) throw new Error('Invalid WebVTT response');
            return {contentType,text};
          });
        throw new Error('Unexpected subtitle Content-Type');
      });
    }

    function recordingProgressIdentity(input) {
      if (!input || typeof input !== 'object' ||
          typeof input.backendId !== 'string' ||
          !/^[A-Za-z0-9._-]{1,128}$/.test(input.backendId) ||
          input.backendId === '.' || input.backendId === '..' ||
          typeof input.recordingId !== 'string' ||
          !/^rec_[0-9a-f]{32}$/.test(input.recordingId))
        throw new Error('Public recording progress requires backendId and canonical rec_ ID');
      return {backendId: input.backendId, recordingId: input.recordingId};
    }

    function listBrowserRecordingHistory(input, activity) {
      const backendId = playbackBackend(input);
      const path = activity ? '/api/v1/browser/recording-playback-sessions/activity' : '/api/v1/browser/recording-playback-sessions/progress';
      return playbackPost(path, {operation:'list', backendId}, input).then(parseJsonBody);
    }

    function browserRecordingHistory(input, operation) {
      const identity = recordingProgressIdentity(input);
      const body = {operation, ...identity};
      if (operation !== 'revision') {
        if (typeof input.operationId !== 'string' || !/^[!-~]{1,128}$/.test(input.operationId))
          throw new Error('Confirmed operationId required');
        body.operationId = input.operationId;
      }
      if (operation === 'progress' || operation === 'clear') {
        if (!Number.isSafeInteger(input.expectedRevision) || input.expectedRevision < 0)
          throw new Error('Current progress revision required');
        body.expectedRevision = input.expectedRevision;
      }
      if (operation === 'progress' || (operation === 'activity' && input.positionSeconds !== undefined)) {
        if (!Number.isInteger(input.positionSeconds) || input.positionSeconds < 0 ||
            input.positionSeconds > 2147483647)
          throw new Error('Observed positionSeconds required');
        body.positionSeconds = input.positionSeconds;
      }
      const flags = operation === 'progress' ? ['resumeSupported','notifyLive']
        : operation === 'activity' ? ['resumeSupportKnown','resumeSupported','ended'] : [];
      for (const name of flags) {
        if (input[name] !== undefined) {
          if (typeof input[name] !== 'boolean') throw new Error('Invalid history flag: ' + name);
          body[name] = input[name];
        }
      }
      const path = operation === 'activity' ? '/api/v1/browser/recording-playback-sessions/activity' : '/api/v1/browser/recording-playback-sessions/progress';
      return playbackPost(path, body, input).then(parseJsonBody);
    }

    function listDevicePlaybackHistory(input, resource) {
      if (!input || typeof input.backendId !== 'string' ||
          !/^[A-Za-z0-9._-]{1,128}$/.test(input.backendId) ||
          input.backendId === '.' || input.backendId === '..')
        throw new Error('Continue Watching requires exact backendId');
      return request('/api/v1/recording-playback-sessions/' + resource + '?backendId=' +
        encodeURIComponent(input.backendId), input);
    }

    function readRecordingProgress(input) {
      const identity = recordingProgressIdentity(input);
      return request('/api/v1/recording-playback-sessions/progress?backendId=' +
        encodeURIComponent(identity.backendId) + '&recordingId=' +
        encodeURIComponent(identity.recordingId), input);
    }

    function saveRecordingProgress(input) {
      const identity = recordingProgressIdentity(input);
      if (!Number.isSafeInteger(input.expectedRevision) ||
          input.expectedRevision < 0 ||
          !Number.isInteger(input.positionSeconds) ||
          input.positionSeconds < 0 || input.positionSeconds > 2147483647 ||
          typeof input.operationId !== 'string' ||
          !/^[!-~]{1,128}$/.test(input.operationId) ||
          (input.positionSeconds > 0 &&
            (typeof input.sessionId !== 'string' ||
             !/^[!-~]{1,128}$/.test(input.sessionId))))
        throw new Error('Confirmed position, current revision and operationId required');
      const path = '/api/v1/recording-playback-sessions/progress';
      const headers = Object.assign({Accept: 'application/json'}, defaultHeaders,
        copyHeaders(input.headers), {'Content-Type': 'application/json'});
      const payload = Object.assign({}, identity, {
        positionSeconds: input.positionSeconds,
        expectedRevision: input.expectedRevision,
        operationId: input.operationId
      });
      if (input.sessionId !== undefined) payload.sessionId = input.sessionId;
      // No automatic resubmission: on 409 re-read the current revision and let the
      // client decide whether it really observed a newer playback position.
      return fetchImpl(buildUrl(baseUrl, path), {
        method: 'POST', headers: headers,
        credentials: input.credentials !== undefined ? input.credentials : normalized.credentials,
        signal: input.signal,
        body: JSON.stringify(payload)
      }).then(function (response) {
        return parseJsonBody(response).then(function (data) {
          if (!response.ok) {
            throw new VdrSuitePublicClientError(path, response.status, data, response);
          }
          return data;
        });
      });
    }

    return Object.freeze({
      getApiRoot(options) {
        return request('/api/v1', options);
      },
      getCapabilities(options) {
        return request('/api/v1/capabilities', options);
      },
      createDevicePairing(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        if (typeof normalizedOptions.displayName !== 'string'
            || normalizedOptions.displayName === '') {
          throw new Error('displayName must be a non-empty string');
        }
        if (typeof normalizedOptions.clientKind !== 'string'
            || normalizedOptions.clientKind === '') {
          throw new Error('clientKind must be a non-empty string');
        }
        if (normalizedOptions.appVersion !== undefined
            && typeof normalizedOptions.appVersion !== 'string') {
          throw new Error('appVersion must be a string when provided');
        }

        const payload = {
          displayName: normalizedOptions.displayName,
          clientKind: normalizedOptions.clientKind
        };
        if (normalizedOptions.appVersion !== undefined) {
          payload.appVersion = normalizedOptions.appVersion;
        }

        return requestDevicePairingCreate(payload, normalizedOptions);
      },
      listDevicePairingsForAdmin(options) {
        const input = options && typeof options === 'object' ? options : {};
        return request('/api/v1/device-pairings' +
          devicePairingAdministrationQuery(input.query), input);
      },
      getDevicePairingForAdmin(options) {
        const input = options && typeof options === 'object' ? options : {};
        if (input.pairingToken !== undefined)
          throw new Error('administrator pairing read must not carry a bootstrap token');
        return requestRevisioned(devicePairingItemPath(input), input);
      },
      decideDevicePairingForAdmin(options) {
        const input = options && typeof options === 'object' ? options : {};
        if (input.pairingToken !== undefined ||
            (input.decision !== 'approve' && input.decision !== 'reject'))
          throw new Error('invalid administrator pairing decision');
        return requestAccountMutation(devicePairingItemPath(input),
          {decision: input.decision}, input);
      },
      getDevicePairing(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        if (typeof normalizedOptions.pairingToken !== 'string'
            || normalizedOptions.pairingToken === '') {
          throw new Error('pairingToken must be a non-empty string');
        }

        const requestOptions = Object.assign({}, normalizedOptions, {
          headers: Object.assign(
            {},
            copyHeaders(normalizedOptions.headers),
            {'X-VDR-Suite-Pairing-Token': normalizedOptions.pairingToken}
          )
        });

        return request(
          devicePairingItemPath(normalizedOptions),
          requestOptions
        );
      },
      issueDeviceCredential(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        if (typeof normalizedOptions.pairingToken !== 'string'
            || normalizedOptions.pairingToken === '') {
          throw new Error('pairingToken must be a non-empty string');
        }
        // A lost response is terminal. Callers must not automatically repeat issuance.
        return requestDeviceCredentialIssue(normalizedOptions);
      },
      getBackends(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return request('/api/v1/backends' + backendQuery(normalizedOptions.query), normalizedOptions);
      },
      getDevices(options) {
        const input = options && typeof options === 'object' ? options : {};
        return request('/api/v1/devices' +
          deviceCollectionQuery(input.query), input);
      },
      getAccounts(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return request('/api/v1/accounts' + accountQuery(normalizedOptions.query), normalizedOptions);
      },
      getAccount(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return requestRevisioned(
          accountItemPath(normalizedOptions),
          normalizedOptions
        );
      },
      createAccount(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        if (typeof normalizedOptions.loginName !== 'string'
            || normalizedOptions.loginName === '') {
          throw new Error('loginName must be a non-empty string');
        }
        if (typeof normalizedOptions.displayName !== 'string'
            || normalizedOptions.displayName === '') {
          throw new Error('displayName must be a non-empty string');
        }
        if (typeof normalizedOptions.password !== 'string'
            || normalizedOptions.password === '') {
          throw new Error('password must be a non-empty string');
        }
        return requestAccountCreate(
          {
            loginName: normalizedOptions.loginName,
            displayName: normalizedOptions.displayName,
            password: normalizedOptions.password
          },
          normalizedOptions
        );
      },
      getDeviceLifecycle(options) {
        const input = options && typeof options === 'object' ? options : {};
        return requestRevisioned(deviceLifecyclePath(input, false), input);
      },
      revokeDevice(options) {
        const input = options && typeof options === 'object' ? options : {};
        return requestAccountMutation(deviceLifecyclePath(input, false), {}, input);
      },
      getDeviceCredentialLifecycle(options) {
        const input = options && typeof options === 'object' ? options : {};
        return requestRevisioned(deviceLifecyclePath(input, true), input);
      },
      revokeDeviceCredential(options) {
        const input = options && typeof options === 'object' ? options : {};
        return requestAccountMutation(deviceLifecyclePath(input, true), {}, input);
      },
      rotateDeviceCredential(options) {
        const input = options && typeof options === 'object' ? options : {};
        const lifecycle = deviceLifecyclePath(input, true);
        return requestAccountMutation(
          lifecycle.slice(0, -'/lifecycle'.length) + '/rotate', {}, input);
      },
      getDeviceGrants(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return requestRevisioned(deviceGrantPath(normalizedOptions), normalizedOptions);
      },
      setDeviceGrant(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        if (typeof normalizedOptions.permission !== 'string' ||
            normalizedOptions.permission === '' ||
            typeof normalizedOptions.backendId !== 'string' ||
            normalizedOptions.backendId === '' ||
            typeof normalizedOptions.active !== 'boolean') {
          throw new Error('Device Grant permission, backendId and active are required');
        }
        // Mirror DeviceGrantAdministrationService's exact-backend fence
        // before issuing HTTP, while preserving wildcard read grants.
        if ([
          'recordings.edit',
          'timers.create', 'timers.modify', 'timers.delete',
          'searchtimers.create', 'searchtimers.modify',
          'searchtimers.execute', 'searchtimers.delete'
        ].includes(normalizedOptions.permission) &&
            (['*', '.', '..'].includes(normalizedOptions.backendId) ||
              !/^[A-Za-z0-9_.-]{1,128}$/.test(normalizedOptions.backendId))) {
          throw new Error('Device Grant requires a concrete backendId');
        }
        return requestAccountMutation(
          deviceGrantPath(normalizedOptions),
          {permission: normalizedOptions.permission,
           backendId: normalizedOptions.backendId,
           active: normalizedOptions.active},
          normalizedOptions);
      },
      getAccountGrants(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return requestRevisioned(
          accountGrantPath(normalizedOptions),
          normalizedOptions
        );
      },
      getAccountCredentials(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return request(accountCredentialPath(normalizedOptions), normalizedOptions);
      },
      getAccountCredential(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return requestRevisioned(
          accountCredentialItemPath(normalizedOptions),
          normalizedOptions
        );
      },
      revokeAccountCredential(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return requestAccountMutation(
          accountCredentialItemPath(normalizedOptions),
          {},
          normalizedOptions
        );
      },
      getAccountSessions(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return request(accountSessionPath(normalizedOptions), normalizedOptions);
      },
      getAccountSession(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return requestRevisioned(
          accountSessionItemPath(normalizedOptions),
          normalizedOptions
        );
      },
      revokeAccountSession(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return requestAccountMutation(
          accountSessionItemPath(normalizedOptions),
          {},
          normalizedOptions
        );
      },
      setAccountGrant(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        if (typeof normalizedOptions.permission !== 'string'
            || normalizedOptions.permission === '') {
          throw new Error('permission must be a non-empty string');
        }
        if (typeof normalizedOptions.backendId !== 'string'
            || normalizedOptions.backendId === '') {
          throw new Error('backendId must be a non-empty string');
        }
        if (typeof normalizedOptions.active !== 'boolean') {
          throw new Error('active must be a boolean');
        }
        return requestAccountMutation(
          accountGrantPath(normalizedOptions),
          {
            permission: normalizedOptions.permission,
            backendId: normalizedOptions.backendId,
            active: normalizedOptions.active
          },
          normalizedOptions
        );
      },
      updateAccountDisplayName(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        if (typeof normalizedOptions.displayName !== 'string'
            || normalizedOptions.displayName === '') {
          throw new Error('displayName must be a non-empty string');
        }
        return requestAccountMutation(
          accountItemPath(normalizedOptions),
          {displayName: normalizedOptions.displayName},
          normalizedOptions
        );
      },
      activateAccount(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return requestAccountMutation(
          accountItemPath(normalizedOptions),
          {active: true},
          normalizedOptions
        );
      },
      deactivateAccount(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return requestAccountMutation(
          accountItemPath(normalizedOptions),
          {active: false},
          normalizedOptions
        );
      },
      getDevicePlaybackAccount(options) {
        return request(playbackAccountAdminPath(options), options);
      },
      setDevicePlaybackAccount(options) {
        return setPlaybackAccountForDevice(options);
      },
      getRecordingPlaybackCapabilities(options) {
        const input = options && typeof options === 'object' ? options : {};
        const keys = ['appVersion', 'firmwareVersion', 'playerVersion', 'engine'];
        if (!keys.every(key => typeof input[key] === 'string' && input[key].length > 0))
          throw new Error('Exact Device playback profile key required');
        const query = new URLSearchParams();
        keys.forEach(key => query.set(key, input[key]));
        return request('/api/v1/recording-playback-sessions/capabilities?' +
          query.toString(), input);
      },
      createRecordingPlaybackSession(options) {
        return startDeviceRecordingPlayback(options);
      },
      createBrowserRecordingPlaybackSession(options) {
        return startDeviceRecordingPlayback(options, true);
      },
      stopBrowserRecordingPlaybackSession(options) {
        return browserRecordingControl(options, 'stop');
      },
      seekBrowserRecordingPlaybackSession(options) {
        return browserRecordingControl(options, 'seek');
      },
      getBrowserRecordingPlaybackStatus(options) {
        return browserRecordingControl(options, 'playback-status');
      },
      getBrowserRecordingPlaybackTracks(options) {
        return browserRecordingControl(options, 'track-status');
      },
      selectBrowserRecordingAudioTrack(options) {
        return browserRecordingControl(options, 'select-audio-track');
      },
      selectBrowserRecordingSubtitle(options) {
        return selectRecordingSubtitle(options, true);
      },
      getBrowserContinueWatching(options) {
        return listBrowserRecordingHistory(options, false);
      },
      getBrowserRecentlyWatched(options) {
        return listBrowserRecordingHistory(options, true);
      },
      getBrowserRecordingProgress(options) {
        return browserRecordingHistory(options, 'revision');
      },
      updateBrowserRecordingProgress(options) {
        return browserRecordingHistory(options, 'progress');
      },
      clearBrowserRecordingProgress(options) {
        return browserRecordingHistory(options, 'clear');
      },
      recordBrowserRecordingActivity(options) {
        return browserRecordingHistory(options, 'activity');
      },
      getRecordingPlaybackSession(options) {
        return deviceSessionRead(options);
      },
      getRecordingPlaybackTracks(options) {
        return request('/api/v1/recording-playback-sessions/' +
          recordingPlaybackSessionId(options) + '/tracks', options);
      },
      stopRecordingPlaybackSession(options) {
        return deviceSessionStop(options);
      },
      getContinueWatching(options) {
        return listDevicePlaybackHistory(options, 'continue-watching');
      },
      getRecentlyWatched(options) {
        return listDevicePlaybackHistory(options, 'recently-watched');
      },
      createLivePlaybackSession(options) {
        return liveSessionCreate(options);
      },
      getLivePlaybackSession(options) {
        return request('/api/v1/live-playback-sessions/' + recordingPlaybackSessionId(options), options);
      },
      stopLivePlaybackSession(options) {
        return liveSessionStop(options);
      },
      getRecordingTrickplay(options) {
        return recordingTrickplay(options);
      },
      selectRecordingSubtitle(options) {
        return selectRecordingSubtitle(options);
      },
      getRecordingProgress(options) {
        return readRecordingProgress(options);
      },
      updateRecordingProgress(options) {
        return saveRecordingProgress(options);
      },
      clearRecordingProgress(options) {
        const input = options && typeof options === 'object' ? options : {};
        return saveRecordingProgress(Object.assign({}, input, {positionSeconds: 0}));
      },
      getRecordings(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return request(
          '/api/v1/recordings' + recordingCollectionQuery(normalizedOptions.query),
          normalizedOptions
        );
      },

      validateRecordingAction(options) {
        return recordingAction(options,false);
      },
      executeRecordingAction(options) {
        return recordingAction(options,true);
      },
      searchRecordingMetadata(options) {
        return postRecordingMetadata(options,'search',false);
      },
      getRecordingMetadataSeasons(options) {
        return postRecordingMetadata(options,'seasons',false);
      },
      getRecordingMetadataEpisodes(options) {
        return postRecordingMetadata(options,'episodes',false);
      },
      assignRecordingMetadata(options) {
        return postRecordingMetadata(options,'assign',true);
      },
      getBackendSnapshot(options) {
        const input = options && typeof options === 'object' ? options : {};
        const backendId = f3CanonicalId(input.backendId, 'Snapshot backendId', 128);
        if (backendId === '.' || backendId === '..')
          throw new Error('Invalid snapshot backendId');
        return request('/api/v1/backends/' + encodeURIComponent(backendId) + '/snapshot', input);
      },
      moveChannel(options) {
        const input = options && typeof options === 'object' ? options : {};
        if (typeof input.backendId !== 'string' ||
            !/^[A-Za-z0-9._-]{1,128}$/.test(input.backendId) ||
            input.backendId === '.' || input.backendId === '..')
          throw new Error('Channel move requires backendId');
        for (const key of ['sourceNumber', 'targetNumber']) {
          if (!Number.isInteger(input[key]) || input[key] < 1 || input[key] > 2147483647)
            throw new Error('Invalid channel number: ' + key);
        }
        if (input.sourceNumber === input.targetNumber)
          throw new Error('Channel move requires distinct positions');
        const body = {sourceNumber:input.sourceNumber,targetNumber:input.targetNumber};
        if (input.dryRun !== undefined) {
          if (typeof input.dryRun !== 'boolean') throw new Error('Invalid dryRun');
          body.dryRun = input.dryRun;
        }
        return requestPublicJsonPost('/api/v1/channels/actions/move?backendId=' +
          encodeURIComponent(input.backendId),input,body).then(result => result.data);
      },
      refreshSearchTimerPreviewCache(options) {
        const input = options && typeof options === 'object' ? options : {};
        if (typeof input.backendId !== 'string' ||
            !/^[A-Za-z0-9._-]{1,128}$/.test(input.backendId))
          throw new Error('Preview cache refresh requires backendId');
        const query = ['backendId=' + encodeURIComponent(input.backendId)];
        for (const key of ['from','timespan','start','limit','channelEventLimit']) {
          if (input[key] === undefined) continue;
          if (!Number.isInteger(input[key]) || input[key] < -2147483648 || input[key] > 2147483647)
            throw new Error('Invalid preview refresh integer: ' + key);
          query.push(key + '=' + input[key]);
        }
        const path = '/api/v1/search-timers/preview-cache/refresh?' + query.join('&');
        return fetchImpl(buildUrl(baseUrl,path), {
          method:'POST', headers:Object.assign({Accept:'application/json'},defaultHeaders,copyHeaders(input.headers)),
          cache:'no-store', credentials:input.credentials !== undefined ? input.credentials : normalized.credentials,
          signal:input.signal
        }).then(response => parseJsonBody(response).then(data => {
          if (!response.ok) throw new VdrSuitePublicClientError(path,response.status,data,response);
          return data;
        }));
      },
      setRecordingSeriesHierarchy(options) {
        const input = options && typeof options === 'object' ? options : {};
        const body = input.payload;
        if (!body || typeof body !== 'object' || Array.isArray(body) ||
            !/^rec_[0-9a-f]{32}$/.test(body.recordingId || '') ||
            (body.operation !== 'set' && body.operation !== 'clear') ||
            Object.prototype.hasOwnProperty.call(body, 'resourceKey'))
          throw new Error('Series hierarchy requires canonical rec_ ID and set or clear');
        return requestPublicJsonPost(mediaImportPath(input,'recordings/series-hierarchy'),input,body)
          .then(result => result.data);
      },
      withdrawRecordingMetadata(options) {
        return postRecordingMetadata(options,'withdraw',true);
      },
      getRecordingMetadataTrailer(options) {
        return readRecordingMetadata(options,'trailer');
      },
      getRecordingMetadataGenre(options) {
        return readRecordingMetadata(options,'genre');
      },
      setRecordingMetadataGenre(options) {
        return postRecordingMetadata(options,'genre',true);
      },
      getRecordingDetail(options) {
        const o = options && typeof options === 'object' ? options : {};
        return request(f4RecordingDetailPath(o), o);
      },
      getRecordingMarks(options) {
        const o = options && typeof options === 'object' ? options : {};
        return request(f6RecordingEditPath(o, 'marks'), o);
      },
      getRecordingCutState(options) {
        const o = options && typeof options === 'object' ? options : {};
        return request(f6RecordingEditPath(o, 'cut'), o);
      },
      submitRecordingMarksMutation(options) {
        return requestRecordingEditMutation(options, 'marks');
      },
      submitRecordingCut(options) {
        return requestRecordingEditMutation(options, 'cut');
      },
      getRecordingFolders(options) {
        const o = options && typeof options === 'object' ? options : {};
        return request('/api/v1/recordings' + f4PagedQuery(o.query, 'folders'), o);
      },
      getRecordingGenres(options) {
        const o = options && typeof options === 'object' ? options : {};
        return request('/api/v1/genres' + f4PagedQuery(o.query, 'genres'), o);
      },
      getGenreRecordings(options) {
        const o = options && typeof options === 'object' ? options : {};
        return request('/api/v1/genres/recordings' +
          f4PagedQuery(o.query, 'membership'), o);
      },
      getRecordingArtwork(options) {
        const input = options && typeof options === 'object' ? options : {};
        return request(recordingArtworkPath(input, false), input);
      },
      getRecordingArtworkImage(options) {
        const input = options && typeof options === 'object' ? options : {};
        return requestArtworkImage(recordingArtworkPath(input, true), input);
      },
      getEpgArtworkImage(options) {
        const input = options && typeof options === 'object' ? options : {};
        return requestArtworkImage(epgArtworkPath(input, false), input);
      },
      getEpgPreferredArtworkImage(options) {
        const input = options && typeof options === 'object' ? options : {};
        return requestArtworkImage(epgArtworkPath(input, true), input);
      },
      getChannels(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return request('/api/v1/channels' + channelQuery(normalizedOptions.query), normalizedOptions);
      },
      // F3: explicit, backend-scoped Public-v1 reads; no Web route substitution.
      getAdjacentChannel(options) {
        const input = options && typeof options === 'object' ? options : {};
        return request('/api/v1/channels' + f3AdjacentChannelQuery(input.query), input);
      },
      getEpgWindow(options) {
        const input = options && typeof options === 'object' ? options : {};
        return request('/api/v1/epg/window' + f3EpgQuery(input.query, true), input);
      },
      getEpgNowNext(options) {
        const input = options && typeof options === 'object' ? options : {};
        return request('/api/v1/epg/now-next' + f3EpgQuery(input.query, false), input);
      },
      getEpgEvent(options) {
        const input = options && typeof options === 'object' ? options : {};
        return requestRevisioned('/api/v1/epg/event' + f3EpgEventQuery(input.query), input);
      },
      getEpgGenres(options) {
        const input = options && typeof options === 'object' ? options : {};
        return request('/api/v1/genres/epg' + f3EpgGenreQuery(input.query, false), input);
      },
      getEpgGenreEvents(options) {
        const input = options && typeof options === 'object' ? options : {};
        return request('/api/v1/genres/epg/events' + f3EpgGenreQuery(input.query, true), input);
      },
      searchCombined(options) {
        const input = options && typeof options === 'object' ? options : {};
        return request('/api/v1/search' + f3SearchQuery(input.query), input);
      },
      searchEpg(options) {
        const input = options && typeof options === 'object' ? options : {};
        return request('/api/v1/search/epg' + f3SearchQuery(input.query), input);
      },
      searchRecordings(options) {
        const input = options && typeof options === 'object' ? options : {};
        return request('/api/v1/search/recordings' + f3SearchQuery(input.query, true), input);
      },
      getSearchTimers(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return request(
          '/api/v1/search-timers' + searchTimerCollectionQuery(normalizedOptions.query),
          normalizedOptions
        );
      },
      previewSavedSearchTimer(options) {
        const input = options && typeof options === 'object' ? options : {};
        const detail = searchTimerDetailPath(input);
        const queryStart = detail.indexOf('?');
        const limit = input.limit;
        if (limit !== undefined && (!Number.isInteger(limit) || limit < 1 || limit > 30))
          throw new Error('SearchTimer preview limit must be 1..30');
        return request(detail.slice(0,queryStart) + '/preview' +
          detail.slice(queryStart) + (limit === undefined ? '' : '&limit=' + limit),input);
      },
      previewSearchTimerDraft(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return request(
          '/api/v1/search-timers/draft-preview' +
          searchTimerDraftPreviewQuery(normalizedOptions.query),
          normalizedOptions
        );
      },
      createInactiveSearchTimer(options) {
        return requestInactiveSearchTimerCreate(options);
      },
      createSearchTimer(options) {
        return requestSearchTimerCreate(options);
      },
      getSearchTimerVersion(options) {
        const o = options && typeof options === 'object' ? options : {};
        return request(nativeSearchTimerPath(o,'version'), o);
      },
      mutateSearchTimer(options) {
        return nativeSearchTimerMutation(options);
      },
      getSearchTimer(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return request(searchTimerDetailPath(normalizedOptions), normalizedOptions);
      },
      getNativeTimers(options) {
        const input = options && typeof options === 'object' ? options : {};
        return request('/api/v1/native-timers' +
          nativeTimerListQuery(input.query), input);
      },
      getNativeTimer(options) {
        const input = options && typeof options === 'object' ? options : {};
        return requestRevisioned(nativeTimerItemPath(input), input);
      },
      // Opaque VDR Aux changes independently of the Timer Binding ETag.
      // This unconditional snapshot read deliberately uses request(), not
      // requestRevisioned(), and cannot return a misleading 304.
      getNativeTimerAux(options) {
        const input = options && typeof options === 'object' ? options : {};
        return request(nativeTimerItemPath(input, '/aux'), input);
      },
      modifyNativeTimer(options) {
        return submitNativeTimerMutation(options, 'POST');
      },
      deleteNativeTimer(options) {
        return submitNativeTimerMutation(options, 'DELETE');
      },
      createNativeTimer(options) {
        return submitDirectNativeTimerAction(options, 'create');
      },
      getLiveNativeTimers(options) {
        const input = options && typeof options === 'object' ? options : {};
        if (typeof input.backendId !== 'string' ||
            !/^[A-Za-z0-9._-]{1,128}$/.test(input.backendId))
          throw new Error('Canonical backendId required');
        return request('/api/v1/native-timers/live/list?backendId=' +
          encodeURIComponent(input.backendId), input);
      },
      getNativeTimerConflicts(options) {
        const input = options && typeof options === 'object' ? options : {};
        if (typeof input.backendId !== 'string' ||
            !/^[A-Za-z0-9._-]{1,128}$/.test(input.backendId))
          throw new Error('Canonical backendId required');
        return request('/api/v1/native-timers/conflicts/live?backendId=' +
          encodeURIComponent(input.backendId), input);
      },
      updateExternalNativeTimer(options) {
        return submitDirectNativeTimerAction(options, 'update');
      },
      deleteExternalNativeTimer(options) {
        return submitDirectNativeTimerAction(options, 'delete');
      },
      getTimerAssignments(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return request(
          '/api/v1/timer-assignments' + timerAssignmentCollectionQuery(normalizedOptions.query),
          normalizedOptions
        );
      },
      getTimerAssignment(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return requestRevisioned(
          timerAssignmentItemPath(normalizedOptions),
          normalizedOptions
        );
      },
      submitEpgTimerIntent(options) {
        return submitEpgTimer(options);
      },
      submitManualTimerIntent(options) {
        return submitManualTimerIntent(options);
      },
      submitTimerCreate(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return requestTimerCreate(
          timerAssignmentItemPath(normalizedOptions),
          normalizedOptions
        );
      },
      getMediaShrinkCapability(options) {
        const value = options && typeof options === 'object' ? options : {};
        return request(mediaImportPath(value, 'capabilities/media-shrink'), value);
      },
      // Read only: restores the last durable HEVC candidate for a recording
      // even when this browser has no sessionStorage operation reference.
      getMediaShrinkRecording(options) {
        const value = options && typeof options === 'object' ? options : {};
        if (typeof value.recordingId !== 'string' ||
            !/^rec_[0-9a-f]{32}$/.test(value.recordingId)) {
          throw new Error('HEVC recording requires canonical recordingId');
        }
        return request(mediaImportPath(value,
          'media-shrink-recordings/' + value.recordingId), value);
      },
      getMediaShrinkReview(options) {
        const value = options && typeof options === 'object' ? options : {};
        if (typeof value.reviewId !== 'string' ||
            !/^shk_[0-9a-f]{32}$/.test(value.reviewId)) {
          throw new Error('HEVC review requires opaque reviewId');
        }
        return request(mediaImportPath(value,
          'media-shrink-reviews/' + value.reviewId), value);
      },
      submitMediaShrinkPlan(options) {
        return requestMediaShrinkPlan(options);
      },
      submitMediaShrinkStage(options) {
        return requestMediaShrinkMutation(options, 'stage');
      },
      submitMediaShrinkPublish(options) {
        return requestMediaShrinkMutation(options, 'publish');
      },
      getMediaShrinkOperation(options) {
        const value = options && typeof options === 'object' ? options : {};
        if (typeof value.operationId !== 'string' ||
            !/^op_[0-9a-f]{32}$/.test(value.operationId)) {
          throw new Error('HEVC operation requires opaque operationId');
        }
        return request(mediaImportPath(value,
          'media-shrink-operations/' + value.operationId), value);
      },
      getMediaCheckCapability(options) {
        const value = options && typeof options === 'object' ? options : {};
        return request(mediaImportPath(value, 'capabilities/media-check'), value);
      },
      submitMediaCheck(options) {
        return requestMediaCheck(options);
      },
      getMediaCheckStatus(options) {
        const value = options && typeof options === 'object' ? options : {};
        if (typeof value.checkId !== 'string' ||
            !/^chk_[0-9a-f]{32}$/.test(value.checkId)) {
          throw new Error('Media Check requires opaque checkId');
        }
        return request(mediaImportPath(value, 'media-checks/' + value.checkId), value);
      },
      getIptvLibrary(options) {
        return request(iptvPath(options,'library'),options);
      },
      getIptvSources(options) {
        return request(iptvPath(options,'sources'),options);
      },
      getIptvGroups(options) {
        return request(iptvPath(options,'groups'),options);
      },
      getIptvChannels(options) {
        return request(iptvPath(options,'channels'),options);
      },
      saveIptvSource(options,body) {
        return requestPublicJsonPost('/api/v1/addons/iptv/sources',options,
          iptvSourcePayload(options,body)).then(result=>result.data);
      },
      previewDvbGuide(options,body) {return requestDvbGuide(options,body,false);},
      publishDvbGuide(options,body) {return requestDvbGuide(options,body,true);},
      publishIptvGuide(options,body) {
        iptvPath(options,'sources');
        if(!body||Object.keys(body).some(k=>!['sourceId','expectedRevision','generation','guideVersion','providerVersion','digest','switchBackend'].includes(k))||
           ![body.sourceId,body.generation].every(v=>typeof v==='string'&&/^[0-9a-f]{32}$/.test(v))||
           !Number.isSafeInteger(body.expectedRevision)||body.expectedRevision<=0||
           !Number.isSafeInteger(body.guideVersion)||body.guideVersion<0||
           typeof body.providerVersion!=='string'||body.providerVersion.length>128||!/^configured:[0-9:-]+$/.test(body.providerVersion)||
           typeof body.digest!=='string'||!/^[0-9a-f]{64}$/.test(body.digest)||typeof body.switchBackend!=='boolean'||
           typeof options.idempotencyKey!=='string'||!/^[!-~]{1,160}$/.test(options.idempotencyKey))
          throw new Error('Invalid IPTV guide publication');
        return requestPublicJsonPost('/api/v1/addons/iptv/guide-publish',options,
          {backendId:options.backendId,sourceId:body.sourceId,expectedRevision:body.expectedRevision,
            generation:body.generation,guideVersion:body.guideVersion,providerVersion:body.providerVersion,
            digest:body.digest,switchBackend:body.switchBackend},
          {'Idempotency-Key':options.idempotencyKey}).then(result=>result.data);
      },
      importIptvChannel(options,body) {
        iptvPath(options,'sources');
        if(!body||Object.keys(body).some(k=>!['sourceId','expectedRevision','generation','entryId','selectionVersion'].includes(k))||
           ![body.sourceId,body.generation].every(v=>typeof v==='string'&&/^[0-9a-f]{32}$/.test(v))||
           typeof body.entryId!=='string'||!/^iptv_[0-9a-f]{32}$/.test(body.entryId)||
           !Number.isSafeInteger(body.expectedRevision)||body.expectedRevision<=0||
           !Number.isSafeInteger(body.selectionVersion)||body.selectionVersion<0||
           typeof options.idempotencyKey!=='string'||!/^[!-~]{1,160}$/.test(options.idempotencyKey))
          throw new Error('Invalid IPTV channel import');
        return requestPublicJsonPost('/api/v1/addons/iptv/import',options,
          {backendId:options.backendId,sourceId:body.sourceId,expectedRevision:body.expectedRevision,
            generation:body.generation,entryId:body.entryId,selectionVersion:body.selectionVersion},
          {'Idempotency-Key':options.idempotencyKey}).then(result=>result.data);
      },
      refreshIptvSource(options,body) {
        iptvPath(options,'sources');
        if(!body||typeof body!=='object'||Array.isArray(body)||
           Object.keys(body).some(key=>!['sourceId','expectedRevision'].includes(key))||
           typeof body.sourceId!=='string'||!/^[0-9a-f]{32}$/.test(body.sourceId)||
           !Number.isSafeInteger(body.expectedRevision)||body.expectedRevision<=0||
           typeof options.idempotencyKey!=='string'||!/^[!-~]{1,160}$/.test(options.idempotencyKey))
          throw new Error('Invalid IPTV refresh request');
        return requestPublicJsonPost('/api/v1/addons/iptv/refresh',options,
          {backendId:options.backendId,sourceId:body.sourceId,expectedRevision:body.expectedRevision},
          {'Idempotency-Key':options.idempotencyKey}).then(result=>result.data);
      },
      getWeatherForecast(options) {
        return request(weatherPath(options,'forecast'),options);
      },
      getWeatherSettings(options) {
        return request(weatherPath(options,'settings'),options);
      },
      saveWeatherSettings(options,body) {
        return requestPublicJsonPost(weatherPath(options,'settings'),options,body).then(result=>result.data);
      },
      getMusicCapabilities(options) {
        return request(musicPath(options, 'capabilities'), options);
      },
      getMusicPlayback(options) {
        return request(musicPath(options, 'playback'), options);
      },
      getMusicCatalog(resource, options) {
        if (!['artists','albums','tracks','genres','playlists','queue','lyrics'].includes(resource))
          throw new Error('Unknown Music collection');
        return request(musicPath(options, resource), options);
      },
      getMusicHistory(options) {
        return request(musicPath(options,'history'),options);
      },
      musicArtworkUrl(options) {
        return buildUrl(baseUrl, musicPath(options, 'artwork'));
      },
      controlMusic(options, body) {
        return requestMusicMutation('control', options, body);
      },
      playMusic(options, body) {
        return requestMusicMutation('play', options, body);
      },
      editMusic(options, body) {
        return requestMusicMutation('edit', options, body);
      },
      scanMusic(options, body) {
        return requestMusicMutation('scan', options, body);
      },
      createMusicSession(options, trackId) {
        if(typeof trackId!=='string' || !/^[1-9][0-9]*$/.test(trackId))
          throw new Error('Music requires opaque trackId');
        return requestMusicMutation('session',options,{action:'create',trackId});
      },
      stopMusicSession(options, sessionId) {
        if(typeof sessionId!=='string' || !/^ms_[0-9a-f]{32}$/.test(sessionId))
          throw new Error('Music requires opaque mediaSessionId');
        return requestMusicMutation('session',options,{action:'stop',sessionId});
      },
      markMusicHeard(options, sessionId) {
        if(typeof sessionId!=='string' || !/^ms_[0-9a-f]{32}$/.test(sessionId))
          throw new Error('Music requires opaque mediaSessionId');
        return requestMusicMutation('session',options,{action:'heard',sessionId});
      },
      musicAudioUrl(session) {
        if(!session || typeof session.id!=='string' || !/^ms_[0-9a-f]{32}$/.test(session.id) ||
            session.streamUrl!=='/api/v1/media/sessions/'+session.id+'/music/audio')
          throw new Error('Invalid Music media-session URL');
        return buildUrl(baseUrl,session.streamUrl);
      },
      getImageGalleryLibrary(options) {
        return request(imageGalleryPath(options, 'library'), options);
      },
      getImageGalleryFolder(options) {
        return request(imageGalleryPath(options, 'browse'), options);
      },
      imageGalleryPhotoUrl(options) {
        return buildUrl(baseUrl, imageGalleryPath(options, 'photo'));
      },
      imageGalleryPreviewUrl(options) {
        return buildUrl(baseUrl, imageGalleryPath(options, 'preview'));
      },
      getMediaImportCapability(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return request(mediaImportPath(normalizedOptions,
          'capabilities/media-import'), normalizedOptions);
      },
      getRecentMediaImports(options) {
        const value = options && typeof options === 'object' ? options : {};
        return request(mediaImportPath(value, 'media-imports'), value);
      },
      getMediaImportSources(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        const cursor = normalizedOptions.cursor;
        if (cursor !== undefined && (typeof cursor !== 'string' ||
            !/^mi1_[0-9]{1,20}_[0-9]{1,3}$/.test(cursor))) {
          throw new Error('Media Import source cursor is invalid');
        }
        return request(mediaImportPath(normalizedOptions,
          'media-import-sources') +
          (cursor === undefined ? '' : '?cursor=' + encodeURIComponent(cursor)),
          normalizedOptions);
      },
      getMediaImportSourcePreview(options) {
        const value = options && typeof options === 'object' ? options : {};
        if (typeof value.sourceId !== 'string' ||
            !/^[A-Za-z0-9_-]{16,64}$/.test(value.sourceId)) {
          throw new Error('Media Import preview requires one opaque sourceId');
        }
        return request(mediaImportPath(value,
          'media-import-sources/' + value.sourceId + '/preview') +
          (value.refresh === true ? '?refresh=1' :
            value.cached === true ? '?cached=1' : ''), value);
      },
      resolveMetadata(options) {
        return requestMetadataResolve(options);
      },
      resolveIptvVodMetadata(options) {
        return requestIptvVodMetadata(options);
      },
      getMetadataArtworkImage(options) {
        return requestMetadataArtwork(options);
      },
      submitMediaImport(options) {
        return requestMediaImport(options);
      },
      submitMediaImportBatch(options) {
        return requestMediaImportBatch(options);
      },
      openDeviceEvents(options) {
        const input = options && typeof options === 'object' ? options : {};
        const query = input.query;
        if (!query || typeof query !== 'object' || Array.isArray(query) ||
            Object.keys(query).some(key => !['backendId','domain'].includes(key)) ||
            !['timers','recordings','continueWatching'].includes(query.domain))
          throw new Error('Device event stream requires one backend and one domain');
        return requestEventStream('/api/v1/events?backendId=' +
          f3CanonicalId(query.backendId, 'event backendId', 128) +
          '&domain=' + query.domain, input);
      },
      openOperationEvents(options) {
        const input = options && typeof options === 'object' ? options : {};
        if (typeof input.operationId !== 'string' ||
            !/^op_[A-Za-z0-9_-]{1,157}$/.test(input.operationId))
          throw new Error('Operation stream requires a public op_ identity');
        return requestEventStream(operationItemPath(input) + '/events', input);
      },
      getOperation(options) {
        const normalizedOptions = options && typeof options === 'object' ? options : {};
        return requestRevisioned(
          operationItemPath(normalizedOptions),
          normalizedOptions
        );
      }
    });
  }

  return Object.freeze({
    createClient: createClient,
    PublicClientError: VdrSuitePublicClientError,
    isClientError: isPublicClientError
  });
});
