(function (global) {
  'use strict';

  let bound = false;
  let initialized = false;
  let previousAuthenticated = false;
  let reloadScheduled = false;

  function pageIsLeaving() {
    return Boolean(
      global.document &&
      global.document.visibilityState === 'hidden'
    );
  }

  function refreshBackendSelection() {
    if (typeof global.loadBackendSelection === 'function') {
      global.loadBackendSelection();
    }
  }

  function reloadFrontend() {
    if (reloadScheduled || pageIsLeaving()) {
      return;
    }

    reloadScheduled = true;

    if (global.location && typeof global.location.reload === 'function') {
      global.location.reload();
    }
  }

  function sessionChanged(state) {
    const authenticated = Boolean(state && state.authenticated);

    if (!initialized) {
      initialized = true;
      previousAuthenticated = authenticated;
      return;
    }

    const wasAuthenticated = previousAuthenticated;
    previousAuthenticated = authenticated;

    if (!wasAuthenticated && authenticated) {
      refreshBackendSelection();
      return;
    }

    if (wasAuthenticated && !authenticated) {
      reloadFrontend();
    }
  }

  function bindSession() {
    if (bound) {
      return true;
    }

    const session = global.VdrSuiteBrowserSession;
    if (!session || typeof session.subscribe !== 'function') {
      return false;
    }

    bound = true;
    session.subscribe(sessionChanged);
    return true;
  }

  function start() {
    // The production client-api bundle publishes BrowserSession synchronously,
    // before the channel-day/playback bundle. DOMContentLoaded covers early
    // shell execution; later deferred loads can subscribe immediately.
    bindSession();
  }

  if (global.document && global.document.readyState === 'loading') {
    global.document.addEventListener('DOMContentLoaded', start, {once: true});
  } else {
    start();
  }
}(window));

// Phase-65.B Live-TV and the first Phase-65.C completed-Recording startup
// vertical use Suite-owned continuous fMP4 streams. Browsers that expose MSE
// plus streaming Fetch consume that exact stream through SourceBuffer so the
// platform does not have to treat an open-ended fMP4 HTTP response as a native
// progressive file. This is capability based (not UA based) and keeps exactly
// one MediaSession / Gateway stream owner. The existing Recording HLS/MSE
// player remains the compatibility fallback when even the continuous MSE path
// cannot consume the selected stream.
(function (global) {
  'use strict';

  const CONTINUOUS_INIT_LIMIT_BYTES = 1024 * 1024;
  const CONTINUOUS_PENDING_LIMIT_BYTES = 8 * 1024 * 1024;
  const CONTINUOUS_BUFFER_HISTORY_SECONDS = 90;
  const CONTINUOUS_BUFFER_FORWARD_SECONDS = 12;
  const CONTINUOUS_BUFFER_EPSILON_SECONDS = 0.25;
  const RECORDING_INDEX_STATUS_MAX_FAILURES = 5;
  const RECORDING_POST_START_WAITING_LIVENESS_MS = 8000;
  const RECORDING_LIVENESS_PROBE_TIMEOUT_MS = 3000;
  const RECORDING_LIVENESS_PROBE_PATH = '/api/vdr/health';
  const LIVE_STALL_CHECK_MS = 5000;
  const LIVE_STOP_SETTLE_MS = 5000;
  const LIVE_STALL_THRESHOLD_MS = 20000;
  const LIVE_RECOVERY_STABLE_MS = 60000;
  const LIVE_RECOVERY_BACKOFF_MS = [1000, 2000, 4000];

  function text(value) {
    return value === undefined || value === null ? '' : String(value);
  }

  function safeSessionId(value) {
    const id = text(value).trim();
    return id && id.length <= 128 && /^[A-Za-z0-9._:-]+$/.test(id) ? id : '';
  }

  function channelId(channel) {
    if (!channel || typeof channel !== 'object') return '';
    return text(channel.channelId || channel.id || channel.nativeId).trim();
  }

  // This is a presentation mapping, not a second tuner allocator. The
  // native receiver-unavailable reason does not prove which owner is busy.
  function liveFailureKind(error, channel) {
    const message = text(error && error.message);
    const code = text(error && error.code);
    const has = function (reason) {
      return code === reason || message.includes(reason);
    };
    if (has('live_source_independent_unsupported')) return 'unsupported';
    if (!has('live_source_receiver_unavailable')) return '';

    const keys = ['encrypted', 'scrambled', 'isEncrypted', 'isScrambled'];
    const metadata = channel && typeof channel === 'object' ? channel : {};
    const key = keys.find(function (name) {
      return Object.prototype.hasOwnProperty.call(metadata, name);
    });
    let encrypted;
    if (key !== undefined) {
      encrypted = /^(true|1|yes|ja|on)$/i.test(text(metadata[key]));
    } else {
      const caids = metadata.caids || metadata.CAIDs || metadata.caid || metadata.CAID;
      encrypted = Array.isArray(caids) ? caids.length > 0 :
        Boolean(caids !== undefined && caids !== null && text(caids) !== '');
    }
    return encrypted ? 'encrypted' : 'tuner';
  }

  function tunerFailureText(recordingConfirmed) {
    return 'Für diesen Sender ist derzeit kein freier, geeigneter TV-Tuner verfügbar. ' +
      (recordingConfirmed
        ? 'Mindestens eine Aufnahme läuft auf diesem VDR. Laufende Aufnahmen werden nicht unterbrochen. '
        : 'Laufende Aufnahmen oder andere TV-Wiedergaben können Tuner belegen. ') +
      'Bitte später erneut versuchen oder einen anderen Sender wählen.';
  }

  function hasActiveNativeRecording(data) {
    const timers = Array.isArray(data) ? data :
      data && Array.isArray(data.timers) ? data.timers :
      data && Array.isArray(data.items) ? data.items : [];
    return timers.some(function (timer) {
      if (!timer || typeof timer !== 'object') return false;
      if (timer.recording !== undefined && timer.recording !== null) {
        return /^(true|1)$/i.test(text(timer.recording));
      }
      const flags = Number(timer.flags);
      return Number.isSafeInteger(flags) && flags >= 0 && (flags & 8) !== 0;
    });
  }

  function safeLiveMediaPath(value, iptv) {
    const path = text(value).trim();
    if (!path || path.indexOf('?') !== -1 || path.indexOf('#') !== -1) return '';
    const pattern = iptv
      ? /^\/api\/v1\/media\/sessions\/[A-Za-z0-9._:-]+\/live\/stream\.mp4$/
      : /^\/api\/media\/sessions\/[A-Za-z0-9._:-]+\/live\/stream\.mp4$/;
    return pattern.test(path) ? path : '';
  }

  function safeRecordingMediaPath(value) {
    const path = text(value).trim();
    if (!path || path.indexOf('?') !== -1 || path.indexOf('#') !== -1) return '';
    return /^\/api\/(?:v1\/)?media\/sessions\/[A-Za-z0-9._:-]+\/recording\/stream\.mp4$/.test(path)
      ? path
      : '';
  }

  function publicMediaPath(canonical) {
    if (!canonical) return '';
    const publicUrl = global.VdrSuitePublicUrl;
    if (!publicUrl || typeof publicUrl.resolvePath !== 'function') return canonical;

    try {
      return text(publicUrl.resolvePath(canonical)).trim();
    } catch (error) {
      return '';
    }
  }

  function publicLiveMediaPath(value, iptv) {
    return publicMediaPath(safeLiveMediaPath(value, iptv));
  }

  function liveSessionPath(iptv) {
    return iptv ? '/api/v1/addons/iptv/playback-sessions' : '/api/media/sessions';
  }

  function publicRecordingMediaPath(value) {
    return publicMediaPath(safeRecordingMediaPath(value));
  }

  function browserProgressiveCapabilities() {
    return {
      protocols: ['progressive'],
      containers: ['fmp4'],
      videoCodecs: ['h264'],
      audioCodecs: ['aac'],
      supportsByteRanges: false,
      maxVideoWidth: 1920,
      maxVideoHeight: 1080,
      maxAudioChannels: 2
    };
  }

  function liveCapabilities() {
    return browserProgressiveCapabilities();
  }

  function recordingCapabilities() {
    return browserProgressiveCapabilities();
  }

  function supportsContinuousFmp4Mse() {
    const MediaSource = global.MediaSource;
    return Boolean(
      MediaSource &&
      typeof MediaSource.isTypeSupported === 'function' &&
      typeof global.fetch === 'function' &&
      typeof global.AbortController === 'function' &&
      typeof global.ReadableStream === 'function' &&
      global.URL &&
      typeof global.URL.createObjectURL === 'function' &&
      typeof global.URL.revokeObjectURL === 'function'
    );
  }

  function classifyClientTransportError(error) {
    const classifier = global.VdrSuitePlaybackFailureClassification;
    return classifier && typeof classifier.classifyClientTransportError === 'function'
      ? classifier.classifyClientTransportError(error)
      : null;
  }

  function classifyPlatformMediaError(mediaError) {
    const classifier = global.VdrSuitePlaybackFailureClassification;
    return classifier && typeof classifier.classifyPlatformMediaError === 'function'
      ? classifier.classifyPlatformMediaError(mediaError)
      : null;
  }

  function probeRecordingOriginReachability() {
    if (typeof global.fetch !== 'function') return Promise.resolve(true);

    let controller = null;
    let timeout = null;
    if (typeof global.AbortController === 'function') {
      try { controller = new global.AbortController(); } catch (error) { controller = null; }
    }
    if (controller && typeof global.setTimeout === 'function') {
      timeout = global.setTimeout(function () {
        try { controller.abort(); } catch (error) {}
      }, RECORDING_LIVENESS_PROBE_TIMEOUT_MS);
    }

    const requestOptions = {
      method: 'GET',
      credentials: 'same-origin',
      cache: 'no-store',
      headers: {'X-VDR-Suite-Playback-Liveness-Probe': '1'}
    };
    if (controller) requestOptions.signal = controller.signal;

    return Promise.resolve(global.fetch(
      RECORDING_LIVENESS_PROBE_PATH + '?playbackLivenessProbe=' + String(Date.now()),
      requestOptions
    )).then(function () {
      return true;
    }, function () {
      return false;
    }).then(function (reachable) {
      if (timeout !== null && typeof global.clearTimeout === 'function') {
        try { global.clearTimeout(timeout); } catch (error) {}
      }
      return reachable;
    });
  }

  function bytesView(value) {
    if (!value || typeof value.byteLength !== 'number') return null;
    try {
      if (value.buffer && typeof value.byteOffset === 'number') {
        return new Uint8Array(value.buffer, value.byteOffset, value.byteLength);
      }
      return new Uint8Array(value);
    } catch (error) {
      return null;
    }
  }

  function concatBytes(left, right) {
    const first = bytesView(left);
    const second = bytesView(right);
    if (!first || !second) throw new Error('Ungültige fMP4-Bytedaten.');
    const combined = new Uint8Array(first.byteLength + second.byteLength);
    combined.set(first, 0);
    combined.set(second, first.byteLength);
    return combined;
  }

  function uint32At(bytes, offset) {
    if (offset < 0 || offset + 4 > bytes.length) return 0;
    return (((bytes[offset] << 24) >>> 0) +
      (bytes[offset + 1] << 16) +
      (bytes[offset + 2] << 8) +
      bytes[offset + 3]) >>> 0;
  }

  function boxTypeAt(bytes, offset) {
    if (offset < 0 || offset + 4 > bytes.length) return '';
    return String.fromCharCode(
      bytes[offset],
      bytes[offset + 1],
      bytes[offset + 2],
      bytes[offset + 3]
    );
  }

  function findCompleteInitEnd(value) {
    const bytes = bytesView(value);
    if (!bytes) return 0;
    let offset = 0;
    while (offset + 8 <= bytes.length) {
      const size = uint32At(bytes, offset);
      const type = boxTypeAt(bytes, offset + 4);
      if (size === 1) {
        throw new Error('64-Bit-fMP4-Boxen sind im Browser-Startpfad nicht unterstützt.');
      }
      if (size === 0) return 0;
      if (size < 8) throw new Error('Ungültige fMP4-Boxgröße.');
      if (offset + size > bytes.length) return 0;
      offset += size;
      if (type === 'moov') return offset;
    }
    return 0;
  }

  function completeMediaPrefix(value) {
    const bytes = bytesView(value);
    if (!bytes) return 0;
    let offset = 0;
    let lastMdatEnd = 0;
    while (offset + 8 <= bytes.length) {
      const size = uint32At(bytes, offset);
      const type = boxTypeAt(bytes, offset + 4);
      if (size === 1) {
        throw new Error('64-Bit-fMP4-Boxen sind im Browser-Stream nicht unterstützt.');
      }
      if (size === 0) break;
      if (size < 8) throw new Error('Ungültige fMP4-Boxgröße.');
      if (offset + size > bytes.length) break;
      offset += size;
      if (type === 'mdat') lastMdatEnd = offset;
    }
    return lastMdatEnd;
  }

  function hexByte(value) {
    return Number(value).toString(16).padStart(2, '0');
  }

  function findBox(bytes, type) {
    for (let typeOffset = 4; typeOffset + 4 <= bytes.length; typeOffset += 1) {
      if (boxTypeAt(bytes, typeOffset) !== type) continue;
      const start = typeOffset - 4;
      const size = uint32At(bytes, start);
      if (size < 8 || start + size > bytes.length) continue;
      return {payloadStart: start + 8, end: start + size};
    }
    return null;
  }

  function avcCodecFromInit(value) {
    const bytes = bytesView(value);
    if (!bytes) return '';
    const box = findBox(bytes, 'avcC');
    if (!box || box.payloadStart + 4 > box.end || bytes[box.payloadStart] !== 1) return '';
    return 'avc1.' +
      hexByte(bytes[box.payloadStart + 1]) +
      hexByte(bytes[box.payloadStart + 2]) +
      hexByte(bytes[box.payloadStart + 3]);
  }

  function descriptorLength(bytes, offset, end) {
    let length = 0;
    for (let count = 0; count < 4 && offset < end; count += 1, offset += 1) {
      const value = bytes[offset];
      length = (length << 7) | (value & 0x7f);
      if ((value & 0x80) === 0) return {length: length, next: offset + 1};
    }
    return null;
  }

  function audioObjectType(bytes, offset, end) {
    if (offset >= end) return 0;
    let type = bytes[offset] >> 3;
    if (type === 31) {
      if (offset + 1 >= end) return 0;
      type = 32 + (((bytes[offset] & 0x07) << 3) | (bytes[offset + 1] >> 5));
    }
    return type;
  }

  function aacCodecFromInit(value) {
    const bytes = bytesView(value);
    if (!bytes) return '';
    const box = findBox(bytes, 'esds');
    if (!box) return '';
    for (let offset = box.payloadStart + 4; offset < box.end; offset += 1) {
      if (bytes[offset] !== 0x05) continue;
      const descriptor = descriptorLength(bytes, offset + 1, box.end);
      if (!descriptor || descriptor.length < 2 || descriptor.next + descriptor.length > box.end) continue;
      const type = audioObjectType(bytes, descriptor.next, descriptor.next + descriptor.length);
      if (type > 0 && type <= 63) return 'mp4a.40.' + String(type);
    }
    return '';
  }

  function mimeTypeFromContinuousInit(value) {
    const bytes = bytesView(value);
    if (!bytes || !findBox(bytes, 'moov')) return '';
    const videoCodec = avcCodecFromInit(bytes);
    const audioCodec = aacCodecFromInit(bytes);
    if (!videoCodec && !audioCodec) return '';
    const codecs = [];
    if (videoCodec) codecs.push(videoCodec);
    if (audioCodec) codecs.push(audioCodec);
    return (videoCodec ? 'video/mp4' : 'audio/mp4') + '; codecs="' + codecs.join(',') + '"';
  }

  function waitForSourceOpen(mediaSource, setCancel) {
    if (mediaSource.readyState === 'open') return Promise.resolve();
    return new Promise(function (resolve, reject) {
      function opened() {
        cleanup();
        resolve();
      }
      function closed() {
        cleanup();
        reject(new Error('MediaSource wurde vor dem Öffnen geschlossen.'));
      }
      function cleanup() {
        mediaSource.removeEventListener('sourceopen', opened);
        mediaSource.removeEventListener('sourceclose', closed);
        setCancel(null);
      }
      setCancel(closed);
      mediaSource.addEventListener('sourceopen', opened);
      mediaSource.addEventListener('sourceclose', closed);
    });
  }

  function sourceBufferOperation(sourceBuffer, action, setCancel) {
    return new Promise(function (resolve, reject) {
      function done() {
        cleanup();
        resolve();
      }
      function failed() {
        cleanup();
        reject(new Error('Browser konnte kontinuierliche fMP4-Daten nicht verarbeiten.'));
      }
      function cleanup() {
        sourceBuffer.removeEventListener('updateend', done);
        sourceBuffer.removeEventListener('error', failed);
        setCancel(null);
      }
      setCancel(done);
      sourceBuffer.addEventListener('updateend', done);
      sourceBuffer.addEventListener('error', failed);
      try {
        action();
      } catch (error) {
        cleanup();
        reject(error);
      }
    });
  }

  function appendBytes(sourceBuffer, value, setCancel) {
    const bytes = bytesView(value);
    if (!bytes || bytes.byteLength === 0) return Promise.resolve();
    return sourceBufferOperation(sourceBuffer, function () {
      sourceBuffer.appendBuffer(bytes);
    }, setCancel);
  }

  function trimContinuousHistory(sourceBuffer, video, setCancel) {
    const currentTime = Math.max(0, Number(video && video.currentTime) || 0);
    const removeUntil = currentTime - CONTINUOUS_BUFFER_HISTORY_SECONDS;
    if (removeUntil <= 0 || !sourceBuffer.buffered || sourceBuffer.buffered.length === 0) {
      return Promise.resolve();
    }
    const start = Number(sourceBuffer.buffered.start(0));
    const end = Math.min(removeUntil, Number(sourceBuffer.buffered.end(0)));
    if (!Number.isFinite(start) || !Number.isFinite(end) || !(end > start)) {
      return Promise.resolve();
    }
    return sourceBufferOperation(sourceBuffer, function () {
      sourceBuffer.remove(start, end);
    }, setCancel);
  }

  function continuousBufferedAheadSeconds(sourceBuffer, video) {
    const buffered = sourceBuffer && sourceBuffer.buffered;
    if (!buffered || buffered.length === 0) return 0;
    const currentTime = Math.max(0, Number(video && video.currentTime) || 0);

    for (let index = 0; index < buffered.length; index += 1) {
      const start = Number(buffered.start(index));
      const end = Number(buffered.end(index));
      if (!Number.isFinite(start) || !Number.isFinite(end) || !(end > start)) continue;
      if (currentTime + CONTINUOUS_BUFFER_EPSILON_SECONDS >= start && currentTime <= end) {
        return Math.max(0, end - Math.max(currentTime, start));
      }
    }

    const firstStart = Number(buffered.start(0));
    const firstEnd = Number(buffered.end(0));
    if (Number.isFinite(firstStart) && Number.isFinite(firstEnd) && currentTime < firstStart) {
      return Math.max(0, firstEnd - firstStart);
    }
    return 0;
  }

  function createContinuousFmp4Mse(
    video,
    mediaPath,
    onFailure,
    autoPlay,
    forwardBufferBackpressure,
    isLiveBroadcast,
    requireFiniteInitialization,
    initialPlayback,
    onFiniteEnd
  ) {
    if (!supportsContinuousFmp4Mse()) return null;

    const shouldAutoPlay = autoPlay !== false;
    // Completed Recordings can outrun playback and therefore need the bounded
    // forward high-water mark introduced by PR #219. Broadcast Live-TV is
    // already paced by the real-time provider and has bounded upstream
    // buffering; propagating a browser/MSE pause upstream can otherwise fill
    // that provider and terminate the Live session as backpressure_overflow.
    const shouldBoundForwardBuffer = forwardBufferBackpressure !== false;
    const MediaSource = global.MediaSource;
    const mediaSource = new MediaSource();
    const abortController = new global.AbortController();
    const objectUrl = global.URL.createObjectURL(mediaSource);
    let reader = null;
    let sourceBuffer = null;
    let pending = new Uint8Array(0);
    let destroyed = false;
    let initAppended = false;
    let mediaAppended = false;
    let initialPositionReady = !initialPlayback;
    let bufferRoomWait = null;
    let cancelSourceOpen = null;
    let cancelSourceOperation = null;
    const setOpenCancel = function (cancel) { cancelSourceOpen = cancel; };
    const setOperationCancel = function (cancel) { cancelSourceOperation = cancel; };

    function cancelReader(value) {
      if (!value || typeof value.cancel !== 'function') return;
      try {
        const cancellation = value.cancel();
        if (cancellation && typeof cancellation.catch === 'function') {
          cancellation.catch(function () {});
        }
      } catch (error) {}
    }

    function releaseBufferRoomWait() {
      const wait = bufferRoomWait;
      if (!wait) return;
      bufferRoomWait = null;
      if (video && typeof video.removeEventListener === 'function') {
        video.removeEventListener('timeupdate', wait.check);
        video.removeEventListener('seeking', wait.check);
      }
      wait.resolve();
    }

    function waitForContinuousBufferRoom() {
      if (!shouldBoundForwardBuffer || destroyed || !sourceBuffer || !initialPositionReady ||
          continuousBufferedAheadSeconds(sourceBuffer, video) + CONTINUOUS_BUFFER_EPSILON_SECONDS <
            CONTINUOUS_BUFFER_FORWARD_SECONDS) {
        return Promise.resolve();
      }
      if (bufferRoomWait) return bufferRoomWait.promise;

      let resolveWait = null;
      const promise = new Promise(function (resolve) { resolveWait = resolve; });
      const wait = {
        promise: promise,
        resolve: resolveWait,
        check: null
      };
      wait.check = function () {
        if (destroyed ||
            continuousBufferedAheadSeconds(sourceBuffer, video) + CONTINUOUS_BUFFER_EPSILON_SECONDS <
              CONTINUOUS_BUFFER_FORWARD_SECONDS) {
          releaseBufferRoomWait();
        }
      };
      bufferRoomWait = wait;
      if (video && typeof video.addEventListener === 'function') {
        video.addEventListener('timeupdate', wait.check);
        video.addEventListener('seeking', wait.check);
      }
      return promise;
    }

    function destroy() {
      if (destroyed) return;
      destroyed = true;
      releaseBufferRoomWait();
      if (cancelSourceOpen) cancelSourceOpen();
      if (cancelSourceOperation) cancelSourceOperation();
      try { abortController.abort(); } catch (error) {}
      const closingReader = reader;
      reader = null;
      cancelReader(closingReader);
      pending = new Uint8Array(0);
      try { global.URL.revokeObjectURL(objectUrl); } catch (error) {}
    }

    function fail(error) {
      if (destroyed) return;
      // Only ignore an AbortError caused by our own teardown. A browser
      // transport can also abort unexpectedly and must report lost Live TV.
      if (error && error.name === 'AbortError' &&
          abortController.signal && abortController.signal.aborted) return;
      // Settle local resources even if the caller only reports the error
      // (e.g. HbbTV). The existing owner still chooses recovery/STOP.
      destroy();
      if (typeof onFailure === 'function') onFailure(error);
    }

    function startAtBufferedPosition() {
      if (destroyed || initialPositionReady || !sourceBuffer?.buffered) return;
      const target = initialPlayback.positionSeconds;
      const buffered = sourceBuffer.buffered;
      for (let i=0;i<buffered.length;++i) {
        const start=buffered.start(i), end=buffered.end(i);
        // Keep decoder preroll in MSE, but never start playback there.
        // Tolerate a sub-frame/packet gap at the beginning of a range.
        if (start<=target+CONTINUOUS_BUFFER_EPSILON_SECONDS && end>target) {
          video.currentTime=Math.max(start,target);
          initialPositionReady=true;
          initialPlayback.onReady?.();
          if (shouldAutoPlay && !destroyed) {
            const request=video.play();
            request?.catch?.(()=>{}); // Native controls still allow user activation.
          }
          return;
        }
      }
    }

    function appendAvailableMedia() {
      if (destroyed || !sourceBuffer || pending.byteLength === 0) return Promise.resolve();
      const prefixLength = completeMediaPrefix(pending);
      if (prefixLength <= 0) {
        if (pending.byteLength > CONTINUOUS_PENDING_LIMIT_BYTES) {
          return Promise.reject(new Error('Kontinuierlicher fMP4-Puffer enthält kein vollständiges Medienfragment.'));
        }
        return Promise.resolve();
      }
      const ready = pending.slice(0, prefixLength);
      pending = pending.slice(prefixLength);
      return trimContinuousHistory(sourceBuffer, video, setOperationCancel).then(function () {
        if (destroyed) return;
        return appendBytes(sourceBuffer, ready, setOperationCancel).then(function () {
          if (!destroyed) mediaAppended=true;
          startAtBufferedPosition();
        });
      });
    }

    function initializeSourceBuffer() {
      if (destroyed || initAppended) return Promise.resolve();
      const initEnd = findCompleteInitEnd(pending);
      if (initEnd <= 0) {
        if (pending.byteLength > CONTINUOUS_INIT_LIMIT_BYTES) {
          return Promise.reject(new Error('Kontinuierlicher fMP4-Stream liefert kein begrenztes Init-Segment.'));
        }
        return Promise.resolve();
      }

      const initBytes = pending.slice(0, initEnd);
      const mimeType = mimeTypeFromContinuousInit(initBytes);
      if (!mimeType || !MediaSource.isTypeSupported(mimeType)) {
        return Promise.reject(new Error(
          'Browser-MSE unterstützt die tatsächliche kontinuierliche fMP4-Codec-Konfiguration nicht' +
          (mimeType ? ' (' + mimeType + ')' : '') + '.'
        ));
      }

      sourceBuffer = mediaSource.addSourceBuffer(mimeType);
      sourceBuffer.mode = 'segments';
      if(initialPlayback)sourceBuffer.timestampOffset=initialPlayback.timestampOffsetSeconds;
      pending = pending.slice(initEnd);
      return appendBytes(sourceBuffer, initBytes, setOperationCancel).then(function () {
        if (destroyed) return;
        initAppended = true;
        return appendAvailableMedia();
      });
    }

    function pump() {
      if (destroyed || !reader) return Promise.resolve();
      return waitForContinuousBufferRoom().then(function () {
        if (destroyed || !reader) return;
        return reader.read();
      }).then(function (result) {
        if (destroyed || !result) return;
        if (result.done) {
          // Broadcast Live-TV has no natural EOF. Ending MSE without signalling
          // failure leaves its last frame frozen and the status falsely "läuft".
          // Completed recordings and finite HbbTV media still end normally.
          if (isLiveBroadcast) {
            fail(new Error('Live-TV-Verbindung unerwartet beendet (HTTP-Stream EOF).'));
            return;
          }
          if (requireFiniteInitialization && !initAppended) {
            fail(new Error('Kompatibilitätsstream ohne gültige Initialisierung beendet.'));
            return;
          }
          return appendAvailableMedia().then(function () {
            if (!destroyed && !initialPositionReady) {
              fail(new Error('Gespeicherte Position ist im Kompatibilitätsstream nicht erreichbar.'));
              return;
            }
            if (!destroyed && mediaSource.readyState === 'open' && sourceBuffer && !sourceBuffer.updating) {
              // FFmpeg's finite fragmented MP4 ends with the complete mfra
              // index and its mfro size footer. A bare HTTP EOF or a partial
              // final box is not evidence that the whole presentation arrived.
              const n=pending.byteLength;
              const completeTrailer=mediaAppended&&n>=24&&uint32At(pending,0)===n&&
                boxTypeAt(pending,4)==='mfra'&&uint32At(pending,n-16)===16&&
                boxTypeAt(pending,n-12)==='mfro'&&uint32At(pending,n-4)===n;
              try {
                mediaSource.endOfStream();
                if(completeTrailer&&typeof onFiniteEnd==='function'){
                  // EOS resolves MSE duration from the media that was
                  // actually appended, including the applied timestamp
                  // offset. Never use an in-progress Infinity or an estimate.
                  const duration=mediaSource.duration;
                  const ranges=sourceBuffer.buffered;
                  const last=ranges?.length?ranges.end(ranges.length-1):null;
                  const measured=Number.isFinite(duration)&&duration>0&&Number.isFinite(last)&&
                    last>0&&Math.abs(duration-last)<=CONTINUOUS_BUFFER_EPSILON_SECONDS?duration:null;
                  onFiniteEnd(measured);
                }
              } catch (error) {}
            }
          });
        }

        const chunk = bytesView(result.value);
        if (!chunk || chunk.byteLength === 0) return pump();
        pending = concatBytes(pending, chunk);
        return initializeSourceBuffer().then(function () {
          if (!initAppended) return pump();
          return appendAvailableMedia().then(pump);
        });
      });
    }

    video.src = objectUrl;
    video.hidden = false;
    if (typeof video.load === 'function') video.load();
    const playRequest = shouldAutoPlay && initialPositionReady ? video.play() : null;

    Promise.all([
      waitForSourceOpen(mediaSource, setOpenCancel),
      global.fetch(mediaPath, {
        method: 'GET',
        credentials: 'same-origin',
        cache: 'no-store',
        signal: abortController.signal
      }).then(function (response) {
        if (!response || !response.ok) {
          const error = new Error('Kontinuierlicher fMP4-Stream konnte nicht geladen werden (' +
            (response ? response.status : 'network') + ').');
          // Preserve the structured transport response for fail-closed
          // recovery: never retry revoked/unauthorized 401/403 streams.
          error.status = response ? Number(response.status) || 0 : 0;
          throw error;
        }
        if (!response.body || typeof response.body.getReader !== 'function') {
          throw new Error('Browser stellt für den kontinuierlichen fMP4-Stream keinen Streaming-Reader bereit.');
        }
        // A fetch can resolve before sourceopen, or after teardown.
        // Own its reader immediately so it cannot outlive this transport.
        const incoming = response.body.getReader();
        if (destroyed) {
          cancelReader(incoming);
          return null;
        }
        reader = incoming;
        return incoming;
      })
    ]).then(function (results) {
      if (destroyed || !results[1]) return;
      return pump();
    }).catch(fail);

    return Object.freeze({
      playRequest: playRequest,
      destroy: destroy,
      objectUrl: objectUrl
    });
  }

  function csrfHeaders() {
    const session = global.VdrSuiteBrowserSession;
    if (!session || typeof session.csrfHeaders !== 'function') return {};
    const headers = session.csrfHeaders();
    return headers && typeof headers === 'object' ? headers : {};
  }

  function afterBrowserSessionRestore(action) {
    const session = global.VdrSuiteBrowserSession;
    if (!session || typeof session.restore !== 'function') {
      return Promise.resolve().then(action);
    }

    return Promise.resolve(session.restore()).then(action);
  }

  function createLiveSession(backendId, channel, replacesSessionId, iptv, hlsQuality) {
    const api = global.VdrSuiteClientApi;
    const id = channelId(channel);
    const replacement = replacesSessionId ? safeSessionId(replacesSessionId) : '';
    if (!api || typeof api.requestJson !== 'function') {
      return Promise.reject(new Error('Client API für Live-TV ist nicht verfügbar.'));
    }
    if (!id || (iptv && !/^iptv:[0-9a-f]{32}:[0-9a-f]{32}:iptv_[0-9a-f]{32}$/.test(id)))
      return Promise.reject(new Error('Der Kanal besitzt keine gültige Channel-ID.'));
    if (replacesSessionId && !replacement) {
      return Promise.reject(new Error('Die zu ersetzende Live-Session-ID ist ungültig.'));
    }

    const body = {
      resourceKind: 'live-channel',
      backendId: text(backendId || 'default'),
      channelId: id,
      capabilities: liveCapabilities()
    };
    if (iptv && (hlsQuality === '720p' || hlsQuality === '480p')) body.hlsQuality = hlsQuality;
    if (replacement) body.replacesSessionId = replacement;

    return afterBrowserSessionRestore(function () {
      return api.requestJson(liveSessionPath(iptv), {
        method: 'POST',
        headers: Object.assign({'Content-Type': 'application/json'}, csrfHeaders()),
        body: JSON.stringify(body),
        cache: 'no-store',
        credentials: 'same-origin'
      });
    });
  }

  function createRecordingSession(backendId, recording) {
    const api = global.VdrSuiteClientApi;
    const shared = global.VdrSuiteRecordings2Shared;
    if (!api || typeof api.requestJson !== 'function') {
      return Promise.reject(new Error('Client API für Aufnahme-Wiedergabe ist nicht verfügbar.'));
    }
    if (!shared || typeof shared.resolvePublicRecordingId !== 'function') {
      return Promise.reject(new Error('Die öffentliche Recording-ID ist nicht verfügbar.'));
    }

    return afterBrowserSessionRestore(function () {
      return shared.resolvePublicRecordingId(recording, backendId, api, function (id) {
        return api.requestJson('/api/v1/browser/recording-playback-sessions', {
          method: 'POST',
          headers: Object.assign({'Content-Type': 'application/json'}, csrfHeaders()),
          body: JSON.stringify({
            backendId: text(backendId || 'default'),
            recordingId: id,
            capabilities: recordingCapabilities()
          }),
          cache: 'no-store',
          credentials: 'same-origin'
        });
      });
    });
  }

  function stopLiveSession(backendId, sessionId, keepalive, iptv, resourceKind) {
    const id = safeSessionId(sessionId);
    if (!id) return Promise.resolve(null);
    const body = JSON.stringify({
      resourceKind: resourceKind || 'live-channel',
      backendId: text(backendId || 'default'),
      sessionId: id,
      operation: 'stop'
    });

    if (keepalive && typeof global.fetch === 'function') {
      return global.fetch(resourceKind ? publicMediaPath(liveSessionPath(iptv)) : liveSessionPath(iptv), {
        method: 'POST',
        headers: Object.assign({'Content-Type': 'application/json'}, csrfHeaders()),
        body: body,
        cache: 'no-store',
        credentials: 'same-origin',
        keepalive: true
      }).catch(function () { return null; });
    }

    const api = global.VdrSuiteClientApi;
    if (!api || typeof api.requestJson !== 'function') return Promise.resolve(null);
    return api.requestJson(liveSessionPath(iptv), {
      method: 'POST',
      headers: Object.assign({'Content-Type': 'application/json'}, csrfHeaders()),
      body: body,
      cache: 'no-store',
      credentials: 'same-origin'
    });
  }

  function stopRecordingSession(backendId, sessionId, keepalive) {
    const id = safeSessionId(sessionId);
    if (!id) return Promise.resolve(null);
    const body = JSON.stringify({
      backendId: text(backendId || 'default'),
      sessionId: id,
      operation: 'stop'
    });

    if (keepalive && typeof global.fetch === 'function') {
      return global.fetch('/api/v1/browser/recording-playback-sessions/control', {
        method: 'POST',
        headers: Object.assign({'Content-Type': 'application/json'}, csrfHeaders()),
        body: body,
        cache: 'no-store',
        credentials: 'same-origin',
        keepalive: true
      }).catch(function () { return null; });
    }

    const api = global.VdrSuiteClientApi;
    if (!api || typeof api.requestJson !== 'function') return Promise.resolve(null);
    return api.requestJson('/api/v1/browser/recording-playback-sessions/control', {
      method: 'POST',
      headers: Object.assign({'Content-Type': 'application/json'}, csrfHeaders()),
      body: body,
      cache: 'no-store',
      credentials: 'same-origin'
    });
  }

  function seekRecordingSession(backendId, sessionId, positionSeconds) {
    const api = global.VdrSuiteClientApi;
    const id = safeSessionId(sessionId);
    const position = Number(positionSeconds);
    if (!api || typeof api.requestJson !== 'function') {
      return Promise.reject(new Error('Client API für Aufnahme-Wiedergabe ist nicht verfügbar.'));
    }
    if (!id || !Number.isFinite(position) || position < 0 || Math.floor(position) !== position) {
      return Promise.reject(new Error('Ungültige Recording-Seek-Anforderung.'));
    }

    return api.requestJson('/api/v1/browser/recording-playback-sessions/control', {
      method: 'POST',
      headers: Object.assign({'Content-Type': 'application/json'}, csrfHeaders()),
      body: JSON.stringify({
        backendId: text(backendId || 'default'),
        sessionId: id,
        operation: 'seek',
        positionSeconds: position
      }),
      cache: 'no-store',
      credentials: 'same-origin'
    });
  }

  function recordingPlaybackStatus(backendId, sessionId) {
    const api = global.VdrSuiteClientApi;
    const id = safeSessionId(sessionId);
    if (!api || typeof api.requestJson !== 'function') {
      return Promise.reject(new Error('Client API für Aufnahme-Wiedergabe ist nicht verfügbar.'));
    }
    if (!id) {
      return Promise.reject(new Error('Ungültige Recording-MediaSession-ID.'));
    }
    return api.requestJson('/api/v1/browser/recording-playback-sessions/control', {
      method: 'POST',
      headers: Object.assign({'Content-Type': 'application/json'}, csrfHeaders()),
      body: JSON.stringify({
        backendId: text(backendId || 'default'),
        sessionId: id,
        operation: 'playback-status'
      }),
      cache: 'no-store',
      credentials: 'same-origin'
    });
  }

  // Finite direct presentation on the same playback facade. No tuner, MSE,
  // live recovery or provider URL in the browser.
  function formatTime(value) {
    const seconds = Math.max(0, Math.floor(Number(value) || 0));
    const hours = Math.floor(seconds / 3600);
    const minutes = Math.floor((seconds % 3600) / 60);
    const remaining = seconds % 60;
    return String(hours).padStart(2, '0') + ':' +
      String(minutes).padStart(2, '0') + ':' +
      String(remaining).padStart(2, '0');
  }

  function parseTime(value) {
    const raw = text(value).trim();
    if (!raw) return null;
    if (/^\d+$/.test(raw)) return Number(raw);
    const parts = raw.split(':');
    if (parts.length < 2 || parts.length > 3 ||
        parts.some(function (part) { return !/^\d+$/.test(part); })) {
      return null;
    }
    const numbers = parts.map(Number);
    const hours = parts.length === 3 ? numbers[0] : 0;
    const minutes = parts.length === 3 ? numbers[1] : numbers[0];
    const seconds = parts.length === 3 ? numbers[2] : numbers[1];
    if (minutes >= 60 || seconds >= 60) return null;
    return hours * 3600 + minutes * 60 + seconds;
  }

  function createVodPanel(resource, backendId) {
    const panel = global.document.createElement('section');
    panel.className = 'recordings2-playback';
    const title = global.document.createElement('h4');
    title.textContent = text(resource.title);
    const video = global.document.createElement('video');
    video.controls = true;
    video.playsInline = true;
    video.preload = 'metadata';
    const status = global.document.createElement('p');
    status.setAttribute('role', 'status');
    panel.appendChild(title);
    panel.appendChild(video);
    panel.appendChild(status);
    const progressStatus=global.document.createElement('p');
    progressStatus.setAttribute('role','status');progressStatus.hidden=true;
    panel.appendChild(progressStatus);
    const compatibilityButton=global.document.createElement('button');
    compatibilityButton.type='button';
    compatibilityButton.textContent='Kompatibilitätsmodus · von Anfang';
    compatibilityButton.hidden=true;
    panel.appendChild(compatibilityButton);
    const seekRow=global.document.createElement('div');
    seekRow.className='recordings2-playback-direct-seek';seekRow.hidden=true;
    const seekClock=global.document.createElement('span');
    const seekInput=global.document.createElement('input');
    seekInput.type='text';seekInput.placeholder='HH:MM:SS';seekInput.setAttribute('aria-label','VOD-Zielzeit');
    const seekSlider=global.document.createElement('input');
    seekSlider.type='range';seekSlider.min='0';seekSlider.step='1';seekSlider.hidden=true;
    seekSlider.setAttribute('aria-label','VOD-Zeitleiste');
    seekSlider.addEventListener('input',()=>{sliderEditing=true;seekClock.textContent=seekClockLabel(Number(seekSlider.value));});
    seekSlider.addEventListener('change',()=>{sliderEditing=false;seekTo(Number(seekSlider.value));});
    seekSlider.addEventListener('blur',()=>{sliderEditing=false;updateSeekControls();});
    function seekButton(label,action){
      const button=global.document.createElement('button');button.type='button';button.textContent=label;
      button.addEventListener('click',action);return button;
    }
    const seekBack=seekButton('−30 s',()=>seekTo(Math.max(0,currentSeekPosition()-30)));
    const seekForward=seekButton('+30 s',()=>seekTo(currentSeekPosition()+30));
    const seekGo=seekButton('Springen',()=>seekTo(parseTime(seekInput.value)));
    for(const element of [seekClock,seekSlider,seekBack,seekForward,seekInput,seekGo])seekRow.appendChild(element);
    panel.appendChild(seekRow);
    let destroyed = false, keepalive = false, activeId = '', pending = null, stopping = Promise.resolve();
    let progress = null, progressWritable = false, progressTail = Promise.resolve(), scheduled = null;
    let played = false, metadataReady = false, ended = false, serial = 0;
    let compatibility=false, attempted=false, switching=false, continuousTransport=null, sourceType='';
    let resumeCompatibility=false, allowRestart=false, presentationBase=0, resumePositionReady=true;
    let seekAvailable=false,seekTarget=null,seekPosition=0;
    let finiteEnd=false,completionAttempted=false,completionConfirmed=false;
    // Duration evidence belongs to this exact presentation only. A
    // replacement may resolve a different provider timeline.
    let measuredEndSeconds=null,verifiedEndSeconds=null,declaredSeekEnd=null,sliderEditing=false;
    function currentSeekPosition(){
      if(played&&metadataReady&&resumePositionReady){
        const position=Math.floor(presentationBase+video.currentTime);
        if(Number.isSafeInteger(position)&&position>=0&&position<=2147483647)return position;
      }
      return seekPosition;
    }
    function seekClockLabel(position){
      if(Number.isFinite(verifiedEndSeconds)){
        const limit=Number.isFinite(declaredSeekEnd)&&declaredSeekEnd<Math.ceil(verifiedEndSeconds)?
          ' (Playlist-Sprungbereich bis '+formatTime(declaredSeekEnd-1)+')':'';
        return formatTime(position)+' / '+formatTime(verifiedEndSeconds)+limit;
      }
      return formatTime(position)+(Number.isFinite(declaredSeekEnd)?
        ' / ca. '+formatTime(declaredSeekEnd)+' (Playlist)':'');
    }
    function updateSeekControls(){
      seekRow.hidden=!compatibility||!seekAvailable||destroyed;
      const position=currentSeekPosition();
      const end=Math.min(verifiedEndSeconds??Infinity,declaredSeekEnd??Infinity);
      const known=Number.isFinite(end)&&end>0;
      const lastTarget=known?Math.ceil(end)-1:0;
      if(!sliderEditing)seekClock.textContent=seekClockLabel(position);
      seekSlider.hidden=!known||lastTarget<=0||seekRow.hidden;
      if(known){
        seekSlider.max=String(lastTarget);
        if(!sliderEditing)seekSlider.value=String(Math.min(lastTarget,position));
      }
      for(const element of [seekBack,seekForward,seekInput,seekGo,seekSlider])element.disabled=switching||!activeId||destroyed;
    }
    function supportsVodCompatibility(){
      return supportsContinuousFmp4Mse()&&global.MediaSource.isTypeSupported('video/mp4; codecs="avc1.42E01E,mp4a.40.2"');
    }
    function canCompatibility(){
      return !attempted&&(sourceType==='video/webm'||sourceType==='video/x-matroska')&&supportsVodCompatibility();
    }
    const lifecycle = global.VdrSuitePlaybackOwnerLifecycle?.create({state:'idle',sessionId:null,transport:'none'});
    function publish(transition, state, id) {
      lifecycle?.publish({transition,state,sessionId:id||null,transport:id?(compatibility?'progressive-fmp4':'vod-progressive-direct'):'none'});
    }
    function validProgress(value) {
      return value && Number.isSafeInteger(value.positionSeconds) && value.positionSeconds>=0 &&
        typeof value.completed==='boolean' && Number.isSafeInteger(value.revision) && value.revision>=0 &&
        (!value.completed || value.positionSeconds===0);
    }
    function sameProgress(a,b) { return !!a&&!!b&&a.positionSeconds===b.positionSeconds&&a.completed===b.completed; }
    function sampleProgress() {
      if(!played||!metadataReady||!resumePositionReady)return null;
      const position=Math.floor(presentationBase+video.currentTime);
      if(ended&&(!compatibility||completionConfirmed))return {positionSeconds:0,completed:true};
      if(!Number.isSafeInteger(position)||position<=0||position>2147483647)return null;
      return {positionSeconds:position,completed:false};
    }
    function progressRequest(id,sample,operation,unloading) {
      const body=JSON.stringify({resourceKind:'iptv-vod',backendId:text(backendId||'default'),
        sessionId:id,operation,positionSeconds:sample.positionSeconds,completed:sample.completed,
        expectedRevision:progress.revision,operationId:id+'-p-'+(++serial)});
      const options={method:'POST',headers:Object.assign({'Content-Type':'application/json'},csrfHeaders()),
        body,cache:'no-store',credentials:'same-origin'};
      if(unloading&&typeof global.fetch==='function'){
        return global.fetch(publicMediaPath(liveSessionPath(true)),{...options,keepalive:true})
          .then(response=>{if(!response.ok)throw Object.assign(new Error('progress_failed'),{status:response.status});return response.json();});
      }
      return global.VdrSuiteClientApi.requestJson(liveSessionPath(true),options);
    }
    function acceptProgress(result,sample) {
      if(validProgress(result?.progress)&&sameProgress(result.progress,sample)&&result.progress.revision===progress.revision+1){
        progress=result.progress;progressStatus.hidden=true;resource.onProgress?.(progress);
        return true;
      }else{
        progressWritable=false;progressStatus.textContent='Fortschritt konnte nicht bestätigt werden.';progressStatus.hidden=false;
        return false;
      }
    }
    function reportProgressFailure(error) {
      // Never replay a stale CAS over another player. A later real action
      // can retry transient errors, with the original session revision.
      if([400,401,403,404,409].includes(error?.status))progressWritable=false;
      if(!destroyed){progressStatus.hidden=false;progressStatus.textContent=error?.status===409?
        'Fortschritt wurde auf einem anderen Gerät aktualisiert.':'Fortschritt konnte nicht gespeichert werden.';}
      scheduled=null;
    }
    function save(force=false) {
      const sample=sampleProgress();
      const completionProbe=compatibility&&ended&&finiteEnd&&!completionAttempted&&sample&&!sample.completed;
      if(!activeId||!progressWritable||!sample||(!completionProbe&&sameProgress(sample,scheduled||progress)))return progressTail;
      if(!force&&!sample.completed&&Math.abs(sample.positionSeconds-(scheduled||progress).positionSeconds)<30)return progressTail;
      if(completionProbe)completionAttempted=true;
      scheduled=sample;
      const id=activeId;
      progressTail=progressTail.then(()=>{
        if(!progressWritable)return;
        return progressRequest(id,sample,'progress',false).then(r=>{
          if(!acceptProgress(r,sample))return;
          if(!destroyed&&!switching&&activeId===id&&finiteEnd&&r.presentationCompleted===true&&
              Number.isFinite(measuredEndSeconds)&&measuredEndSeconds>0){
            verifiedEndSeconds=measuredEndSeconds;updateSeekControls();
          }
          if(!completionProbe)return;
          // Only the canonical owner may promote a real browser end after
          // receiving a complete trailer AND the server's successful exit.
          // An unconfirmed worker leaves the actual played position intact.
          if(destroyed||switching||activeId!==id||!ended)return;
          if(r.presentationCompleted!==true){
            status.textContent='Filmende nicht bestätigt. Fortschritt gespeichert.';
            return;
          }
          const completed={positionSeconds:0,completed:true};
          return progressRequest(id,completed,'progress',false).then(result=>{
            if(acceptProgress(result,completed)){
              completionConfirmed=ended;scheduled=completed;
              if(!destroyed&&!switching&&ended&&activeId===id)status.textContent='Wiedergabe beendet · Gesehen';
            }
          });
        }).catch(reportProgressFailure);
      }).catch(reportProgressFailure);
      return progressTail;
    }
    function stop(finalSample=null,confirmRelease=false) {
      const id=activeId;
      activeId='';
      if(!id)return stopping;
      const release=()=>{
        if(progressWritable&&finalSample&&!sameProgress(finalSample,progress)&&!(compatibility&&ended&&completionConfirmed)){
          return progressRequest(id,finalSample,'progress-stop',keepalive)
            .then(r=>acceptProgress(r,finalSample)).catch(reportProgressFailure);
        }
        return stopLiveSession(backendId,id,keepalive,true,'iptv-vod');
      };
      // On pagehide dispatch an atomic final write+stop immediately, rather
      // than relying on a Promise continuation after the page is gone.
      // An in-flight writer may win CAS; it must never be overwritten blindly.
      if(keepalive){
        try{stopping=Promise.resolve(release()).catch(()=>null);}catch(_){stopping=Promise.resolve(null);}
        progressWritable=false;
      }else stopping=progressTail.then(release).then(result=>{
        if(!confirmRelease)return result;
        return result?.mediaSession?.id===id&&result.mediaSession.state==='ended';
      }).catch(()=>confirmRelease?false:null);
      return stopping;
    }
    function destroy() {
      if (!destroyed) {
        const finalSample=sampleProgress();
        destroyed = true;updateSeekControls();
        global.removeEventListener?.('pagehide', pagehide);
        continuousTransport?.destroy();continuousTransport=null;
        video.pause();
        video.removeAttribute('src');
        video.load();
        stop(finalSample);
        publish('destroyed','destroyed',null);
      }
      return Promise.resolve(pending).catch(() => null).then(() => stopping);
    }
    function pagehide() { keepalive = true; void destroy(); }
    global.addEventListener?.('pagehide', pagehide);
    video.addEventListener('loadedmetadata',()=>{
      if(destroyed||switching||metadataReady)return;
      metadataReady=true;
      const pos=progress?.positionSeconds||0;
      if(!compatibility&&resource.resume!==false&&pos>0&&Number.isFinite(video.duration)&&pos<video.duration){
        try{video.currentTime=pos;}catch(_){}
      }
    });
    video.addEventListener('playing', () => {
      if (!destroyed&&!switching&&!resumePositionReady){video.pause();return;}
      if (!destroyed&&!switching) {if(ended){completionAttempted=false;completionConfirmed=false;}played=true;ended=false;status.textContent = '';publish('playing','playing',activeId);}
    });
    video.addEventListener('timeupdate',()=>{if(!destroyed&&!switching){updateSeekControls();if(!ended)void save();}});
    video.addEventListener('pause',()=>{if(!destroyed&&!switching&&!ended)void save(true);});
    video.addEventListener('ended', () => {
      if (!destroyed&&!switching) {ended=true;status.textContent = compatibility?'Kompatibilitätsstream beendet.':'Wiedergabe beendet.';publish('ended','ended',activeId);void save(true);}
    });
    function resetCompatibility(resume,target){
      compatibility=true;resumeCompatibility=resume;seekTarget=target;seekPosition=target??0;
      seekAvailable=false;presentationBase=0;resumePositionReady=true;switching=false;
      progress=null;progressWritable=false;scheduled=null;progressTail=Promise.resolve();
      played=false;metadataReady=false;ended=false;finiteEnd=false;completionAttempted=false;completionConfirmed=false;
      measuredEndSeconds=null;verifiedEndSeconds=null;declaredSeekEnd=null;sliderEditing=false;updateSeekControls();
    }
    function seekTo(target){
      if(destroyed||switching||!activeId||!compatibility||!seekAvailable)return;
      if(!Number.isSafeInteger(target)||target<0||target>2147483647){
        status.textContent='Bitte eine gültige Zielzeit eingeben.';return;
      }
      if(Number.isFinite(verifiedEndSeconds)&&target>=verifiedEndSeconds){
        status.textContent='Zielzeit liegt hinter dem bestätigten Filmende.';return;
      }
      const previousId=activeId;
      seekPosition=currentSeekPosition();
      void save(true);switching=true;
      const released=stop(null,true);
      continuousTransport?.destroy();continuousTransport=null;
      video.pause();video.removeAttribute('src');video.load();
      played=false;metadataReady=false;ended=false;
      updateSeekControls();
      status.textContent='Sprung zu '+formatTime(target)+' wird vorbereitet …';
      pending=Promise.resolve(released).then(confirmed=>{
        if(destroyed){
          if(!confirmed){activeId=previousId;return stop();}
          return;
        }
        if(!confirmed){
          // An uncertain stop must not launch a second worker. Retain the
          // old identity for an explicit retry or closing the player.
          activeId=previousId;switching=false;updateSeekControls();
          status.textContent='Beenden der bisherigen Sitzung nicht bestätigt. Bitte erneut versuchen oder Wiedergabe schließen.';
          return;
        }
        resetCompatibility(false,target);
        return requestSession();
      });
      return pending;
    }
    function beginCompatibility(resume=false, explicitRestart=false){
      if(destroyed||switching||(!canCompatibility()&&!(explicitRestart&&allowRestart)))return;
      attempted=true;allowRestart=false;switching=true;compatibilityButton.hidden=true;
      const finalSample=sampleProgress();
      const released=stop(finalSample);
      video.pause();video.removeAttribute('src');video.load();
      status.textContent='Kompatibilitätswiedergabe wird vorbereitet …';
      pending=Promise.resolve(released).then(()=>{
        if(destroyed)return;
        resetCompatibility(resume,null);
        return requestSession();
      });
      return pending;
    }
    compatibilityButton.addEventListener('click',()=>beginCompatibility(false,true));
    video.addEventListener('error', () => {
      if(destroyed||switching)return;
      const code=Number(video.error?.code);
      if((code===3||code===4)&&canCompatibility()){
        void beginCompatibility(resource.resume!==false&&(progress?.positionSeconds||0)>0);
        return;
      }
      status.textContent = 'Die VOD-Datei konnte nicht abgespielt werden. Format oder Codec wird möglicherweise vom Browser nicht unterstützt.';
      void destroy();
    });
    function requestSession() {
      status.textContent = compatibility?'Kompatibilitätswiedergabe wird geöffnet …':'VOD wird geöffnet …';
      publish('starting','starting',null);
      const body={resourceKind:'iptv-vod',backendId:text(backendId||'default'),resourceId:resource.id};
      if(compatibility){
        body.presentationProfileId='progressive-fmp4';
        if(seekTarget!==null)body.positionSeconds=seekTarget;
        else if(resumeCompatibility)body.resume=true;
      }
      return afterBrowserSessionRestore(() => global.VdrSuiteClientApi.requestJson(liveSessionPath(true), {
        method: 'POST',
        headers: Object.assign({'Content-Type': 'application/json'}, csrfHeaders()),
        body: JSON.stringify(body),
        cache: 'no-store', credentials: 'same-origin'
      })).then(response => {
        const session = response && response.mediaSession;
        const id = safeSessionId(session && session.id);
        if (!id) throw new Error('invalid_session');
        activeId = id;
        if (destroyed) return stop();
        if (session.backendId !== text(backendId || 'default') || session.resourceKind !== 'iptv-vod' ||
            session.resourceId !== resource.id || session.presentationProfileId !== (compatibility?'progressive-fmp4':'vod-progressive-direct') ||
            session.playbackContract?.resourceMode !== 'vod' || session.playbackContract?.contractVersion !== 1 ||
            session.mediaPath !== '/api/v1/media/sessions/' + id + (compatibility?'/vod/stream.mp4':'/vod/video')) throw new Error('invalid_session');
        const path = publicMediaPath(session.mediaPath);
        if (!path) throw new Error('invalid_path');
        let initialPlayback=null;
        if(compatibility){
          const contract=session.playbackContract.playback, base=contract?.presentationBasePositionSeconds;
          const offset=contract?.presentationTimestampOffsetSeconds;
          // A new HLS title may honor resume intent at zero even if a
          // replacement seek is supported. Never silently rewind a checkpoint.
          const freshAtStart=base===0&&
            ((offset===undefined&&contract.positionSeconds==null)||contract.positionSeconds===0)&&
            validProgress(session.progress)&&(session.progress.completed||session.progress.positionSeconds===0);
          if(resumeCompatibility&&!freshAtStart&&(!validProgress(session.progress)||session.progress.completed||
            session.progress.positionSeconds<=0))throw new Error('invalid_vod_timeline');
          const target=seekTarget??(resumeCompatibility&&!freshAtStart?session.progress.positionSeconds:0);
          if(!Number.isSafeInteger(base)||base<0||base>2147483647||
            (seekTarget!==null&&contract.positionSeconds!==target))throw new Error('invalid_vod_timeline');
          if(offset!==undefined){
            // Timestamp-preserving streams retain source-relative PTS with an encoding bias.
            // Normalize at the MSE boundary; progress remains source time.
            if(target<0||!Number.isSafeInteger(offset)||offset>=0||base!==0||
              contract.positionSeconds!==target)throw new Error('invalid_vod_timeline');
            resumePositionReady=false;
            presentationBase=0;
            initialPlayback={positionSeconds:target,timestampOffsetSeconds:offset,
              onReady:()=>{resumePositionReady=true;}};
          }else{
            if(base!==target)throw new Error('invalid_vod_timeline');
            presentationBase=base;
          }
          seekPosition=target;
          seekAvailable=session.playbackContract.seek?.supported===true&&
            session.playbackContract.seek.mode==='replacement-session-restart';
          const window=session.playbackContract.seek?.window;
          // Optional declared target range; do not treat it as media duration.
          // Malformed or absent evidence leaves the existing time controls.
          if(seekAvailable&&window?.startSeconds===0&&Number.isSafeInteger(window.endSeconds)&&
              window.endSeconds>0&&window.endSeconds<=2147483647)
            declaredSeekEnd=window.endSeconds;
          updateSeekControls();
        }
        if(validProgress(session.progress)){progress=session.progress;progressWritable=true;resource.onProgress?.(progress);}
        else{progressStatus.textContent='Wiedergabefortschritt derzeit nicht verfügbar.';progressStatus.hidden=false;}
        publish('session-started','ready',activeId);
        if(compatibility){
          continuousTransport=createContinuousFmp4Mse(video,path,error=>{
            if(!destroyed&&!switching){status.textContent='Kompatibilitätsstream fehlgeschlagen: '+text(error?.message);void destroy();}
          },true,true,false,true,initialPlayback,measured=>{
            if(destroyed||switching)return;
            finiteEnd=true;
            const sourceEnd=Number.isFinite(measured)?presentationBase+measured:null;
            measuredEndSeconds=Number.isFinite(sourceEnd)&&sourceEnd>0&&sourceEnd<=2147483647?sourceEnd:null;
            // A browser may enqueue ended in the same turn as EOS.
            if(ended)void save(true);
          });
          if(!continuousTransport)throw new Error('compatibility_transport_unavailable');
          status.textContent='Kompatibilitätswiedergabe wird geladen …';
        }else{
          sourceType=text(session.contentType);
          video.src=path;
          status.textContent='Zum Abspielen Play drücken.';
          Promise.resolve().then(() => !destroyed && video.play()).catch(() => null);
        }
      }).catch(error => {
        if(!destroyed&&!compatibility&&!activeId&&!attempted&&error?.status===422&&
            error.code==='iptv_vod_direct_mp4_unavailable'&&supportsVodCompatibility()){
          attempted=true;
          resetCompatibility(resource.resume!==false,null);
          return requestSession();
        }
        if(!destroyed&&seekTarget!==null&&!activeId){
          allowRestart=true;compatibilityButton.hidden=false;
          status.textContent='Sprung zu '+formatTime(seekTarget)+' nicht möglich. Der letzte bestätigte Fortschritt bleibt erhalten.';
          publish('failed','failed',null);
          return stop();
        }
        if(!destroyed&&resumeCompatibility&&error?.status===422&&!activeId){
          allowRestart=true;compatibilityButton.hidden=false;
          status.textContent='Fortsetzen im Kompatibilitätsmodus ist für dieses Format noch nicht möglich. Der gespeicherte Fortschritt bleibt erhalten.';
          publish('failed','failed',null);
          return stop();
        }
        if (!destroyed) status.textContent = compatibility?'Kompatibilitätswiedergabe nicht verfügbar. Encoder- oder Formatunterstützung prüfen.':'VOD nicht verfügbar. Direktwiedergabe benötigt MP4, WebM oder Matroska mit Bereichsabruf.';
        if(!destroyed)publish('failed','failed',null);
        return stop();
      });
    }
    function start(){
      if(pending||destroyed)return pending||Promise.resolve();
      pending=requestSession();
      return pending;
    }
    return Object.freeze({element: panel, start, destroy, snapshot:()=>lifecycle?.snapshot(), subscribe:listener=>lifecycle?.subscribe(listener)});
  }

  function createLivePanel(channel, backendId, options) {
    const settings = options && typeof options === 'object' ? options : {};
    const iptv = settings.iptv === true;
    const replacement = settings.replacesSessionId
      ? safeSessionId(settings.replacesSessionId)
      : '';

    const panel = global.document.createElement('section');
    panel.className = 'recordings2-playback recordings2-live-playback';
    panel.setAttribute('aria-label', iptv ? 'IPTV wiedergeben' : 'Live-TV wiedergeben');

    const heading = global.document.createElement('div');
    heading.className = 'recordings2-section-title';
    const title = global.document.createElement('h4');
    title.textContent = (iptv ? 'IPTV · ' : 'Live-TV · ') + text(
      channel && (channel.name || channel.channelName || channel.title || channelId(channel))
    );
    heading.appendChild(title);
    panel.appendChild(heading);

    const status = global.document.createElement('p');
    status.className = 'recordings2-playback-status';
    status.setAttribute('role', 'status');
    status.textContent = 'Live-TV wird vorbereitet …';
    panel.appendChild(status);

    const video = global.document.createElement('video');
    video.controls = true;
    video.autoplay = true;
    video.playsInline = true;
    video.preload = 'auto';
    video.style.width = '100%';
    video.style.maxHeight = '70vh';
    video.style.background = '#000';
    video.setAttribute('aria-label', iptv ? 'IPTV' : 'VDR Live-TV');
    panel.appendChild(video);

    let destroyed = false;
    let destroyPromise = Promise.resolve(null);
    let lastStopPromise = Promise.resolve(null);
    let started = false;
    let playbackFailed = false;
    let activeSessionId = '';
    let continuousTransport = null;
    let sessionCreationPromise = Promise.resolve('');
    let sourceSwitchPromise = Promise.resolve(true);
    let sourceMode = 'broadcast';
    let liveStartup = null;
    const stoppedSessions = Object.create(null);
    let transportGeneration = 0;
    let recoveryEpoch = 0;
    let recoveryAttempts = 0;
    let recoveryTimer = null;
    let recovering = false;
    let stallTimer = null;
    let lastProgressAt = 0;
    let lastPosition = 0;
    let stableProgressSince = 0;
    let resumeRecoveryPending = false;
    let resumeRecoveryInFlight = false;
    let resumeReplacementId = '';
    let resumeStopPromise = Promise.resolve(null);
    let statusRevision = 0;

    function setStatus(message, error) {
      statusRevision += 1;
      status.textContent = message;
      status.classList.toggle('error', Boolean(error));
    }

    function stopBroadcastSession(sessionId, keepalive) {
      const id = safeSessionId(sessionId);
      if (!id || stoppedSessions[id]) return Promise.resolve(null);
      stoppedSessions[id] = true;
      if (activeSessionId === id) activeSessionId = '';
      const request = stopLiveSession(backendId, id, keepalive, iptv);
      const pending = request && typeof request.then === 'function'
        ? request.catch(function () { return null; })
        : Promise.resolve(request || null);
      lastStopPromise = Promise.all([lastStopPromise, pending]).then(function () { return null; });
      return pending;
    }

    function stopActive(keepalive) {
      return stopBroadcastSession(activeSessionId, keepalive);
    }

    function clearStallTimer() {
      if (stallTimer !== null && typeof global.clearTimeout === 'function') {
        global.clearTimeout(stallTimer);
      }
      stallTimer = null;
    }

    function cancelRecovery() {
      recoveryEpoch += 1;
      if (recoveryTimer !== null && typeof global.clearTimeout === 'function') {
        global.clearTimeout(recoveryTimer);
      }
      recoveryTimer = null;
      recovering = false;
      resumeRecoveryPending = false;
      resumeRecoveryInFlight = false;
      resumeReplacementId = '';
      clearStallTimer();
    }

    function noteFrameProgress() {
      if (destroyed || sourceMode !== 'broadcast' || recovering ||
          playbackFailed || !activeSessionId) return;
      const position = Number(video.currentTime);
      if (Number.isFinite(position) && position > lastPosition + 0.25) {
        lastPosition = position;
        lastProgressAt = Date.now();
        if (!stableProgressSince) stableProgressSince = lastProgressAt;
        // A single decoded frame must not erase the retry budget, otherwise
        // an FFmpeg worker that fails every second creates a restart storm.
        if (lastProgressAt - stableProgressSince >= LIVE_RECOVERY_STABLE_MS) {
          recoveryAttempts = 0;
        }
      }
    }

    function armStallCheck(delay) {
      clearStallTimer();
      if (destroyed || sourceMode !== 'broadcast' || playbackFailed ||
          recovering || !activeSessionId || typeof global.setTimeout !== 'function') return;
      stallTimer = global.setTimeout(checkLiveProgress, delay || LIVE_STALL_CHECK_MS);
    }

    function checkLiveProgress() {
      stallTimer = null;
      if (destroyed || sourceMode !== 'broadcast' || playbackFailed ||
          recovering || !activeSessionId) return;
      noteFrameProgress();
      if (global.document && global.document.visibilityState === 'hidden') {
        if (!video.paused && lastProgressAt &&
            Date.now() - lastProgressAt >= LIVE_STALL_THRESHOLD_MS) {
          // Stop the stalled native owner, but do not restart workers while
          // a frozen tab cannot drain MSE. Resume will initiate recovery.
          failPlayback(new Error('Live-TV im Hintergrund ohne Bildfortschritt.'));
          return;
        }
        armStallCheck();
        return;
      }
      if (!video.paused && lastProgressAt &&
          Date.now() - lastProgressAt >= LIVE_STALL_THRESHOLD_MS) {
        failPlayback(new Error('Live-TV-Bild steht seit mindestens 20 Sekunden still.'));
        return;
      }
      armStallCheck();
    }

    function waitForBoundedStop(stopPromise) {
      // A lost control response must not keep a foreground resume pending
      // forever. The eventual new-session request still server-fences A.
      return new Promise(function (resolve) {
        let settled = false;
        const timer = global.setTimeout(done, LIVE_STOP_SETTLE_MS);
        function done() {
          if (settled) return;
          settled = true;
          if (typeof global.clearTimeout === 'function') global.clearTimeout(timer);
          resolve();
        }
        Promise.resolve(stopPromise).then(done, done);
      });
    }

    function resumed() {
      if (destroyed || sourceMode !== 'broadcast') return;
      if (global.document && global.document.visibilityState === 'hidden') return;
      if (resumeRecoveryPending && !resumeRecoveryInFlight) {
        resumeRecoveryInFlight = true;
        const token = recoveryEpoch;
        waitForBoundedStop(resumeStopPromise).then(function () {
          if (destroyed || sourceMode !== 'broadcast' || token !== recoveryEpoch) return;
          resumeRecoveryPending = false;
          resumeRecoveryInFlight = false;
          recovering = false;
          scheduleRecovery(new Error('Live-TV wird nach Hintergrundpause neu verbunden.'));
        });
        return;
      }
      if (!activeSessionId) return;
      noteFrameProgress();
      if (!recovering && !playbackFailed) {
        if (Date.now() - lastProgressAt >= LIVE_STALL_THRESHOLD_MS) {
          // A background page can be suspended. Allow one grace check.
          lastProgressAt = Date.now() - LIVE_STALL_THRESHOLD_MS + LIVE_STALL_CHECK_MS;
        }
        armStallCheck();
      }
    }

    function releaseVideo() {
      transportGeneration += 1;
      liveStartup = null;
      clearStallTimer();
      if (continuousTransport) {
        continuousTransport.destroy();
        continuousTransport = null;
      }
      try { video.pause(); } catch (error) {}
      try {
        video.removeAttribute('src');
        if (typeof video.load === 'function') video.load();
      } catch (error) {}
    }

    function externalFailure(error) {
      if (destroyed || sourceMode !== 'external') return;
      setStatus(
        error && error.message
          ? 'HbbTV-Medium konnte nicht wiedergegeben werden: ' + error.message
          : 'HbbTV-Medium konnte nicht wiedergegeben werden.',
        true
      );
    }

    function connectMediaPath(
      mediaPath,
      label,
      autoPlay,
      onFailure,
      forwardBufferBackpressure,
      startup = null
    ) {
      releaseVideo();
      liveStartup = startup;
      const shouldAutoPlay = autoPlay !== false;
      const generation = transportGeneration;
      const guardedFailure = function (error) {
        if (!destroyed && generation === transportGeneration &&
            typeof onFailure === 'function') onFailure(error);
      };
      continuousTransport = createContinuousFmp4Mse(
        video,
        mediaPath,
        guardedFailure,
        shouldAutoPlay,
        forwardBufferBackpressure,
        sourceMode === 'broadcast'
      );

      let playRequest = null;
      if (continuousTransport) {
        playRequest = continuousTransport.playRequest;
        setStatus(
          label + ' verbunden · Browser-MSE wartet auf ersten Frame …',
          false
        );
      }
      else {
        video.src = mediaPath;
        video.hidden = false;
        if (typeof video.load === 'function') video.load();
        setStatus(
          label + ' verbunden · warte auf ersten decodierbaren Frame …',
          false
        );
        playRequest = shouldAutoPlay ? video.play() : null;
      }
      return playRequest;
    }

    function terminalPlaybackFailure(error) {
      cancelRecovery();
      playbackFailed = true;
      started = false;
      releaseVideo();
      stopActive(false);
      if (iptv) {
        const detail = text(error && (error.code || error.message));
        const message = detail.includes('iptv_hls_no_segments')
          ? 'Die Quelle liefert momentan keine Videosegmente. Bitte später erneut verbinden oder einen anderen Sender wählen.'
          : detail.includes('iptv_hls_input_not_available')
          ? 'Diese HLS-Quelle wird noch nicht unterstützt.'
          : detail.includes('iptv_stream_tls_verification_failed')
            ? 'Das Zertifikat der IPTV-Quelle konnte nicht bestätigt werden.'
          : detail.includes('iptv_catalog_changed')
            ? 'Die Playlist wurde geändert. Bitte den Sender erneut auswählen.'
            : 'IPTV konnte nicht wiedergegeben werden' + (detail ? ': ' + detail : '.');
        setStatus(message, true);
        video.hidden = true;
        if (typeof settings.onIptvFailure === 'function') settings.onIptvFailure(detail);
        return;
      }
      const kind = liveFailureKind(error, channel);
      if (kind) {
        if (global.console && typeof global.console.warn === 'function') {
          global.console.warn('live playback failed', {
            backendId: text(backendId || 'default'),
            channelId: channelId(channel),
            reason: kind === 'unsupported'
              ? 'live_source_independent_unsupported'
              : 'live_source_receiver_unavailable'
          });
        }
        if (kind === 'unsupported') {
          setStatus('Für unabhängiges Live-TV muss SuiteBridge auf dem VDR aktualisiert werden.', true);
          return;
        }
        if (kind === 'encrypted') {
          setStatus('Dieser Sender ist verschlüsselt. VDR konnte aktuell keinen Live-Empfang dafür bereitstellen.', true);
          return;
        }

        // Show an actionable, neutral message immediately. Enrich it only
        // through the existing authorized, live native-timer read on the
        // exact same backend; no extra owner, retry, polling or timer write.
        setStatus(tunerFailureText(false), true);
        const revision = statusRevision;
        const api = global.VdrSuiteClientApi;
        if (api && typeof api.fetchClientTimers === 'function') {
          Promise.resolve().then(function () {
            if (destroyed || revision !== statusRevision) return null;
            return api.fetchClientTimers({
              backendId: text(backendId || 'default'),
              cache: 'no-store'
            });
          }).then(function (data) {
            if (!destroyed && sourceMode === 'broadcast' &&
                playbackFailed && revision === statusRevision &&
                hasActiveNativeRecording(data)) {
              setStatus(tunerFailureText(true), true);
            }
          }).catch(function () {
            // Missing permission, offline backend or unsupported read:
            // the neutral error remains valid and is never replaced by
            // another technical error or an unconfirmed recording claim.
          });
        }
        return;
      }

      setStatus(error && error.message
        ? 'Live-TV beendet: ' + error.message
        : 'Live-TV konnte nicht wiedergegeben werden.', true);
    }

    function retryableLiveError(error) {
      if (error && error.name === 'NotSupportedError') return false;
      const statusCode = Number(error && (error.status || error.statusCode));
      if ([400, 401, 403, 404].indexOf(statusCode) !== -1) return false;
      const message = text(error && error.message);
      return !/unauthorized|forbidden|permission|revoked|not_owned|invalid_|unsupported/i.test(message);
    }

    function scheduleRecovery(error) {
      if (destroyed || sourceMode !== 'broadcast' || playbackFailed ||
          recoveryTimer !== null) return;
      const oldId = activeSessionId || resumeReplacementId;
      if (!started || !oldId || !retryableLiveError(error) ||
          recoveryAttempts >= LIVE_RECOVERY_BACKOFF_MS.length) {
        terminalPlaybackFailure(error);
        return;
      }
      recovering = true;
      stableProgressSince = 0;
      releaseVideo();
      if (global.document && global.document.visibilityState === 'hidden') {
        // The stalled tab cannot make forward progress. Close its native
        // owner once, then retry only after a real foreground resumption.
        resumeReplacementId = oldId;
        resumeRecoveryPending = true;
        resumeRecoveryInFlight = false;
        resumeStopPromise = stopActive(false);
        setStatus('Live-TV im Hintergrund unterbrochen · Wiederaufnahme beim Öffnen des Tabs …', false);
        return;
      }
      const token = ++recoveryEpoch;
      const attempt = recoveryAttempts + 1;
      setStatus('Live-TV unterbrochen · Wiederverbindung ' + attempt + '/' +
        LIVE_RECOVERY_BACKOFF_MS.length + ' …', false);
      recoveryTimer = global.setTimeout(function () {
        recoveryTimer = null;
        if (destroyed || sourceMode !== 'broadcast' || token !== recoveryEpoch) return;
        recoveryAttempts = attempt;
        openBroadcastSession(activeSessionId || resumeReplacementId, token);
      }, LIVE_RECOVERY_BACKOFF_MS[recoveryAttempts]);
    }

    function failPlayback(error) {
      if (destroyed || playbackFailed || sourceMode !== 'broadcast' || recovering) return;
      scheduleRecovery(error);
    }

    function openBroadcastSession(replacesSessionId, recoveryToken) {
      if (destroyed) return Promise.resolve('');
      sourceMode = 'broadcast';
      playbackFailed = false;
      setStatus(iptv ? 'IPTV-Stream wird geöffnet …' : 'Live-Receiver wird geöffnet …', false);
      const requestStarted = nowMilliseconds();

      const promise = createLiveSession(
        backendId,
        channel,
        replacesSessionId || '',
        iptv, settings.hlsQuality
      ).then(function (session) {
        const mediaSession = session && session.mediaSession;
        const id = safeSessionId(mediaSession && mediaSession.id);
        const mediaPath = publicLiveMediaPath(
          mediaSession && mediaSession.mediaPath, iptv
        );
        if (!id || !mediaPath || !mediaSession || mediaSession.state !== 'ready') {
          throw new Error(
            'Live-MediaSession wurde nicht direkt wiedergabebereit bereitgestellt.'
          );
        }

        if (destroyed || sourceMode !== 'broadcast' ||
            (recoveryToken && recoveryToken !== recoveryEpoch)) {
          return stopBroadcastSession(id, false).then(function () { return ''; });
        }

        // Server-side replacesSessionId stops the old worker before opening
        // the new one. Do not STOP the old id after a successful replacement.
        if (activeSessionId && activeSessionId !== id) {
          stoppedSessions[activeSessionId] = true;
        }
        delete stoppedSessions[id];
        activeSessionId = id;
        resumeReplacementId = '';
        recovering = false;
        const playRequest = connectMediaPath(
          mediaPath,
          'Direktstream',
          true,
          function (error) { failPlayback(error); },
          false,
          {sessionId: id, requestStarted, sessionReady: nowMilliseconds()}
        );
        lastPosition = Math.max(0, Number(video.currentTime) || 0);
        lastProgressAt = Date.now();
        stableProgressSince = 0;
        armStallCheck();
        const playGeneration = transportGeneration;

        if (playRequest && typeof playRequest.catch === 'function') {
          playRequest.catch(function (error) {
            if (destroyed || playGeneration !== transportGeneration) return;
            if (error && error.name === 'NotSupportedError') {
              failPlayback(error);
              return;
            }
            if (!destroyed && !playbackFailed && sourceMode === 'broadcast') {
              setStatus(
                'Direktstream bereit · Wiedergabe über Player starten.',
                false
              );
            }
          });
        }
        return id;
      }).catch(function (error) {
        if (!destroyed && sourceMode === 'broadcast' &&
            (!recoveryToken || recoveryToken === recoveryEpoch)) {
          if (recoveryToken) {
            recovering = false;
            scheduleRecovery(error);
          } else {
            terminalPlaybackFailure(error);
          }
        }
        return '';
      });

      sessionCreationPromise = promise;
      return promise;
    }

    function pageHide(event) {
      // BFCache suspension is not a permanent tab close.
      if (event && event.persisted) return;
      if (destroyed) return;
      cancelRecovery();
      if (sourceMode === 'broadcast') stopActive(true);
      destroy();
    }

    function startPlayback() {
      if (destroyed) return Promise.resolve('');
      if (started) return sessionCreationPromise;
      // A fresh explicit user start has a fresh retry budget; automatic
      // recovery never takes this path.
      cancelRecovery();
      recoveryAttempts = 0;
      stableProgressSince = 0;
      started = true;
      return openBroadcastSession(replacement);
    }

    function switchToExternalStream(mediaPath, options) {
      cancelRecovery();
      const settings =
        options && typeof options === 'object' ? options : {};
      const path = publicLiveMediaPath(mediaPath);
      if (!path) {
        return Promise.reject(
          new Error('Ungültiger HbbTV-MediaSession-Pfad.')
        );
      }

      sourceSwitchPromise = Promise.resolve(sourceSwitchPromise)
        .catch(function () { return false; })
        .then(function () {
          return Promise.resolve(sessionCreationPromise)
            .catch(function () { return ''; });
        })
        .then(function () {
          if (destroyed) return false;
          const stopping = sourceMode === 'broadcast'
            ? stopActive(false)
            : Promise.resolve(null);
          return Promise.resolve(stopping).then(function () {
            if (destroyed) return false;
            sourceMode = 'external';
            playbackFailed = false;
            // HbbTV arrives through a paced native TS producer with bounded
            // buffering, just like broadcast. Do not propagate the recording
            // forward-buffer high-water pause into that producer. Unlike
            // broadcast, HbbTV retains its natural finite-media EOF semantics.
            const playRequest = connectMediaPath(
              path,
              text(settings.label || 'HbbTV-Medium'),
              settings.paused !== true,
              externalFailure,
              false
            );
            if (playRequest && typeof playRequest.catch === 'function') {
              playRequest.catch(function (error) {
                if (error && error.name === 'NotSupportedError') {
                  externalFailure(error);
                  return;
                }
                if (!destroyed && sourceMode === 'external') {
                  setStatus(
                    'HbbTV-Medium bereit · Wiedergabe über Player starten.',
                    false
                  );
                }
              });
            }
            return true;
          });
        });
      return sourceSwitchPromise;
    }

    function restoreBroadcastStream() {
      cancelRecovery();
      sourceSwitchPromise = Promise.resolve(sourceSwitchPromise)
        .catch(function () { return false; })
        .then(function () {
          if (destroyed) return '';
          if (sourceMode === 'broadcast' && activeSessionId) {
            return activeSessionId;
          }
          releaseVideo();
          sourceMode = 'broadcast';
          playbackFailed = false;
          recoveryAttempts = 0;
          stableProgressSince = 0;
          return openBroadcastSession('');
        });
      return sourceSwitchPromise;
    }

    function releaseExternalStream() {
      if (destroyed || sourceMode !== 'external') return false;
      releaseVideo();
      sourceMode = 'external-released';
      setStatus('HbbTV-Medium beendet.', false);
      return true;
    }

    function setExternalPaused(paused) {
      if (destroyed || sourceMode !== 'external') return false;
      if (paused) {
        try { video.pause(); } catch (error) { return false; }
        setStatus('HbbTV-Medium pausiert.', false);
        return true;
      }

      const request = video.play();
      if (request && typeof request.catch === 'function') {
        request.catch(function (error) {
          if (!destroyed && sourceMode === 'external') {
            externalFailure(error);
          }
        });
      }
      setStatus('HbbTV-Medium läuft.', false);
      return true;
    }

    function destroy() {
      if (destroyed) return destroyPromise;
      cancelRecovery();
      destroyed = true;
      if (typeof global.removeEventListener === 'function') {
        global.removeEventListener('pagehide', pageHide);
        global.removeEventListener('pageshow', resumed);
        global.removeEventListener('resume', resumed);
      }
      if (global.document && typeof global.document.removeEventListener === 'function') {
        global.document.removeEventListener('visibilitychange', resumed);
      }
      const stopping = sourceMode === 'broadcast' ? stopActive(false) : Promise.resolve(null);
      releaseVideo();
      destroyPromise = Promise.all([stopping, lastStopPromise, sessionCreationPromise]);
      return destroyPromise;
    }

    function relinquishForReplacement() {
      cancelRecovery();
      if (!started || destroyed) {
        destroy();
        return Promise.resolve('');
      }

      return Promise.resolve(sourceSwitchPromise)
        .catch(function () { return false; })
        .then(function () {
          return Promise.resolve(sessionCreationPromise)
            .catch(function () { return ''; });
        })
        .then(function () {
          const id =
            sourceMode === 'broadcast'
              ? safeSessionId(activeSessionId)
              : '';
          destroyed = true;
          if (typeof global.removeEventListener === 'function') {
            global.removeEventListener('pagehide', pageHide);
            global.removeEventListener('pageshow', resumed);
            global.removeEventListener('resume', resumed);
          }
          if (global.document && typeof global.document.removeEventListener === 'function') {
            global.document.removeEventListener('visibilitychange', resumed);
          }
          if (id) {
            stoppedSessions[id] = true;
            activeSessionId = '';
          }
          releaseVideo();
          return id;
        });
    }

    video.addEventListener('playing', function () {
      if (destroyed || playbackFailed || recovering) return;
      if (sourceMode === 'broadcast') {
        if (liveStartup && liveStartup.sessionId === activeSessionId) {
          const timing = liveStartup;
          liveStartup = null;
          const playingAt = nowMilliseconds();
          if (global.console && typeof global.console.info === 'function') {
            global.console.info('live playback first-media', {
              sessionId: timing.sessionId,
              transport: continuousTransport ? 'mse' : 'native',
              sessionMs: Math.round(Math.max(0, timing.sessionReady - timing.requestStarted)),
              mediaMs: Math.round(Math.max(0, playingAt - timing.sessionReady)),
              startupMs: Math.round(Math.max(0, playingAt - timing.requestStarted))
            });
          }
        }
        // A deliberate pause may last longer than the stall threshold.
        // Restart the observation window when playback resumes.
        if (Date.now() - lastProgressAt >= LIVE_STALL_THRESHOLD_MS) {
          lastProgressAt = Date.now();
        }
        noteFrameProgress();
        armStallCheck();
      }
      setStatus(
        sourceMode === 'external'
          ? 'HbbTV-Medium läuft.'
          : 'Live-TV läuft.',
        false
      );
    });
    video.addEventListener('waiting', function () {
      if (destroyed || playbackFailed || recovering) return;
      setStatus(
        sourceMode === 'external'
          ? 'HbbTV-Medium wartet auf Daten …'
          : 'Live-TV wartet auf Daten …',
        false
      );
    });
    // Retain PR #289's protection: HTMLMediaElement.ended must never
    // implicitly STOP a Live session. For non-MSE fallback it is nonetheless
    // evidence of an unexpected broadcast end and belongs in fenced recovery.
    video.addEventListener('ended', function () {
      if (destroyed || playbackFailed || recovering || sourceMode !== 'broadcast') return;
      failPlayback(new Error('Live-TV-Wiedergabe wurde unerwartet beendet.'));
    });
    video.addEventListener('error', function () {
      if (destroyed || playbackFailed || recovering) return;
      const mediaError = video.error;
      const detail =
        mediaError && mediaError.message ? ': ' + mediaError.message : '';
      if (sourceMode === 'external') {
        externalFailure(
          new Error(
            'Browser konnte das HbbTV-Medium nicht wiedergeben' + detail
          )
        );
        return;
      }
      failPlayback(
        new Error(
          'Browser konnte den Live-Stream nicht wiedergeben' + detail
        )
      );
    });

    video.addEventListener('timeupdate', noteFrameProgress);
    video.addEventListener('stalled', function () {
      if (sourceMode === 'broadcast') armStallCheck();
    });
    video.addEventListener('pause', function () {
      if (destroyed || playbackFailed || sourceMode !== 'broadcast' || recovering) return;
      setStatus('Live-TV pausiert.', false);
    });
    if (typeof global.addEventListener === 'function') {
      global.addEventListener('pagehide', pageHide);
      global.addEventListener('pageshow', resumed);
      global.addEventListener('resume', resumed);
    }
    if (global.document && typeof global.document.addEventListener === 'function') {
      global.document.addEventListener('visibilitychange', resumed);
    }

    return Object.freeze({
      element: panel,
      destroy: destroy,
      start: startPlayback,
      sessionId: function () { return activeSessionId; },
      sourceMode: function () { return sourceMode; },
      switchToExternalStream: switchToExternalStream,
      restoreBroadcastStream: restoreBroadcastStream,
      releaseExternalStream: releaseExternalStream,
      setExternalPaused: setExternalPaused,
      relinquishForReplacement: relinquishForReplacement
    });
  }

  function nowMilliseconds() {
    if (global.performance && typeof global.performance.now === 'function') {
      return Number(global.performance.now()) || 0;
    }
    if (global.Date && typeof global.Date.now === 'function') {
      return Number(global.Date.now()) || 0;
    }
    return 0;
  }

  function createRecordingPanel(recording, backendId, legacyFactory) {
    const panel = global.document.createElement('section');
    panel.className = 'recordings2-playback recordings2-recording-fast-playback';
    panel.setAttribute('aria-label', 'Aufnahme wiedergeben');

    const heading = global.document.createElement('div');
    heading.className = 'recordings2-section-title';
    const title = global.document.createElement('h4');
    title.textContent = 'Wiedergabe';
    heading.appendChild(title);
    panel.appendChild(heading);

    const status = global.document.createElement('p');
    status.className = 'recordings2-playback-status';
    status.setAttribute('role', 'status');
    status.textContent = 'Bereit zum Starten.';
    panel.appendChild(status);

    const startButton = global.document.createElement('button');
    startButton.type = 'button';
    startButton.className = 'recordings2-primary';
    startButton.textContent = '▶ Aufnahme abspielen';
    panel.appendChild(startButton);

    const video = global.document.createElement('video');
    video.controls = true;
    video.playsInline = true;
    video.preload = 'auto';
    video.hidden = true;
    video.style.width = '100%';
    video.style.maxHeight = '70vh';
    video.style.background = '#000';
    video.setAttribute('aria-label', 'VDR-Aufnahme');
    panel.appendChild(video);

    const controls = global.document.createElement('div');
    controls.className = 'recordings2-playback-controls';
    controls.hidden = true;
    controls.style.display = 'grid';
    controls.style.gap = '0.65rem';
    controls.style.marginTop = '0.75rem';

    const transportRow = global.document.createElement('div');
    transportRow.className = 'recordings2-playback-transport';
    transportRow.style.display = 'flex';
    transportRow.style.flexWrap = 'wrap';
    transportRow.style.gap = '0.5rem';

    function transportButton(label, titleText) {
      const button = global.document.createElement('button');
      button.type = 'button';
      button.textContent = label;
      button.title = titleText;
      button.setAttribute('aria-label', titleText);
      return button;
    }

    const back60Button = transportButton('−60', '60 Sekunden zurück');
    const back10Button = transportButton('−10', '10 Sekunden zurück');
    const playPauseButton = transportButton('Pause', 'Wiedergabe pausieren oder fortsetzen');
    const forward10Button = transportButton('+10', '10 Sekunden vor');
    const forward60Button = transportButton('+60', '60 Sekunden vor');
    const stopButton = transportButton('Stop', 'Wiedergabe stoppen');
    [back60Button, back10Button, playPauseButton, forward10Button, forward60Button, stopButton]
      .forEach(function (button) { transportRow.appendChild(button); });
    controls.appendChild(transportRow);

    const positionLabel = global.document.createElement('div');
    positionLabel.className = 'recordings2-playback-position';
    positionLabel.setAttribute('aria-live', 'polite');
    positionLabel.textContent = '00:00:00 / --:--:--';
    controls.appendChild(positionLabel);

    const timeline = global.document.createElement('input');
    timeline.type = 'range';
    timeline.min = '0';
    timeline.max = '0';
    timeline.step = '1';
    timeline.value = '0';
    timeline.disabled = true;
    timeline.setAttribute('aria-label', 'Wiedergabeposition');
    timeline.style.width = '100%';
    controls.appendChild(timeline);

    const directRow = global.document.createElement('div');
    directRow.className = 'recordings2-playback-direct-seek';
    directRow.style.display = 'flex';
    directRow.style.flexWrap = 'wrap';
    directRow.style.gap = '0.5rem';
    const directTime = global.document.createElement('input');
    directTime.type = 'text';
    directTime.inputMode = 'numeric';
    directTime.placeholder = 'HH:MM:SS';
    directTime.setAttribute('aria-label', 'Direkte Wiedergabezeit');
    const directButton = transportButton('Springen', 'Zur eingegebenen Wiedergabezeit springen');
    directRow.appendChild(directTime);
    directRow.appendChild(directButton);
    controls.appendChild(directRow);
    panel.appendChild(controls);

    let destroyed = false;
    let started = false;
    let stopIssued = false;
    let stopped = false;
    let activeSessionId = '';
    let activeMediaPath = '';
    let startupStartedAt = 0;
    let firstMediaReported = false;
    let fallbackPanel = null;
    let fallbackActivation = null;
    let fallbackLifecycleUnsubscribe = null;
    let continuousTransport = null;
    let sessionCreationPromise = Promise.resolve('');
    let durationSeconds = 0;
    let resumeSupported = false;
    let stoppedPositionSeconds = 0;
    let stoppedResumeSupported = false;
    let seekSupported = false;
    let seekPreparing = false;
    let seekStartSeconds = 0;
    let seekEndSeconds = 0;
    let seekBaseSeconds = 0;
    let seekInFlight = false;
    let repositionedStream = false;
    let indexStatusOwner = null;
    let waitingLivenessTimer = null;
    let waitingLivenessEpoch = 0;
    let waitingLivenessStartPosition = null;
    let publishedSessionCount = 0;

    const lifecycleApi = global.VdrSuitePlaybackOwnerLifecycle;
    const lifecycle = lifecycleApi && typeof lifecycleApi.create === 'function'
      ? lifecycleApi.create({state: 'idle', sessionId: null, transport: 'none', failure: null})
      : null;

    function lifecycleSnapshot() {
      if (lifecycle) return lifecycle.snapshot();
      return Object.freeze({
        lifecycleVersion: 1,
        lifecycleRevision: 0,
        state: playbackState(),
        sessionId: safeSessionId(activeSessionId) || null,
        transport: fallbackPanel ? 'hls-compatibility' : (activeSessionId ? 'progressive-fmp4' : 'none'),
        transition: 'snapshot',
        failure: null
      });
    }

    function publishLifecycle(transition, change) {
      if (!lifecycle) return lifecycleSnapshot();
      return lifecycle.publish(Object.assign({transition: transition}, change || {}));
    }

    function subscribeLifecycle(listener) {
      if (lifecycle) return lifecycle.subscribe(listener);
      if (typeof listener === 'function') {
        try { listener(lifecycleSnapshot()); } catch (error) {}
      }
      return function () {};
    }

    function publishSession(sessionId, transport, stateValue) {
      const id = safeSessionId(sessionId);
      if (!id) return;
      const transition = publishedSessionCount === 0 ? 'session-started' : 'session-replaced';
      publishedSessionCount += 1;
      publishLifecycle(transition, {
        state: stateValue || playbackState(),
        sessionId: id,
        transport: transport || 'progressive-fmp4'
      });
    }

    function clearFallbackLifecycle() {
      if (typeof fallbackLifecycleUnsubscribe === 'function') {
        try { fallbackLifecycleUnsubscribe(); } catch (error) {}
      }
      fallbackLifecycleUnsubscribe = null;
    }

    function followFallbackLifecycle(owner) {
      clearFallbackLifecycle();
      if (!owner || typeof owner.subscribe !== 'function') return;
      fallbackLifecycleUnsubscribe = owner.subscribe(function (snapshot) {
        if (!snapshot || snapshot.transition === 'snapshot') return;
        const childId = safeSessionId(snapshot.sessionId);
        const current = lifecycle ? lifecycle.snapshot() : null;
        const currentId = safeSessionId(current && current.sessionId);
        let transition = text(snapshot.transition) || 'state-changed';
        if (childId && childId !== currentId) {
          transition = publishedSessionCount === 0 ? 'session-started' : 'session-replaced';
          publishedSessionCount += 1;
        }
        publishLifecycle(transition, {
          state: text(snapshot.state) || 'fallback',
          sessionId: childId || null,
          transport: 'hls-compatibility'
        });
      });
    }

    function localPositionSeconds() {
      const value = Number(video.currentTime);
      return Number.isFinite(value) && value > 0 ? value : 0;
    }

    function positionSeconds() {
      if (stopped || destroyed) return stoppedPositionSeconds;
      if (!started) return seekBaseSeconds;
      return seekBaseSeconds + localPositionSeconds();
    }

    function seekMaximum() {
      if (!seekSupported || seekEndSeconds <= seekStartSeconds) return 0;
      return Math.max(seekStartSeconds, Math.ceil(seekEndSeconds) - 1);
    }

    function clampSeekTarget(value) {
      const position = Math.floor(Number(value));
      if (!Number.isFinite(position) || !seekSupported) return null;
      const maximum = seekMaximum();
      if (position < seekStartSeconds || position > maximum) return null;
      return position;
    }

    function updatePositionDisplay(previewPosition) {
      const current = previewPosition === undefined
        ? Math.floor(positionSeconds())
        : Math.floor(Number(previewPosition) || 0);
      positionLabel.textContent = formatTime(current) + ' / ' +
        (durationSeconds > 0 ? formatTime(durationSeconds) : '--:--:--');
      if (!timeline.disabled && previewPosition === undefined) {
        timeline.value = String(Math.max(seekStartSeconds, Math.min(seekMaximum(), current)));
      }
    }

    function updateControls() {
      const active = started && !destroyed && !fallbackPanel && !stopped;
      const canSeek = active && seekSupported && !seekInFlight;
      back60Button.disabled = !canSeek;
      back10Button.disabled = !canSeek;
      forward10Button.disabled = !canSeek;
      forward60Button.disabled = !canSeek;
      timeline.disabled = !canSeek;
      directTime.disabled = !canSeek;
      directButton.disabled = !canSeek;
      playPauseButton.disabled = !active || seekInFlight;
      stopButton.disabled = !active;
      playPauseButton.textContent = video.paused ? 'Play' : 'Pause';
      timeline.min = String(seekStartSeconds);
      timeline.max = String(seekMaximum());
      updatePositionDisplay();
    }

    function applyPlaybackContract(mediaSession) {
      const playback = mediaSession && mediaSession.playback;
      const duration = Number(playback && playback.durationSeconds);
      durationSeconds = Number.isFinite(duration) && duration > 0 ? Math.floor(duration) : 0;
      const resume = playback && playback.resume;
      resumeSupported = Boolean(resume && resume.supported === true && durationSeconds > 0);
      const seek = playback && playback.seek;
      const windowValue = seek && seek.window;
      const start = Number(windowValue && windowValue.startSeconds);
      const end = Number(windowValue && windowValue.endSeconds);
      seekSupported = Boolean(
        seek && seek.supported === true && durationSeconds > 0 &&
        Number.isFinite(start) && Number.isFinite(end) && start >= 0 && end > start
      );
      seekPreparing = Boolean(seek && seek.preparing === true && !seekSupported);
      seekStartSeconds = seekSupported ? Math.floor(start) : 0;
      seekEndSeconds = seekSupported ? Math.min(durationSeconds, Math.floor(end)) : 0;
      if (seekSupported && seekEndSeconds <= seekStartSeconds) {
        seekSupported = false;
        seekStartSeconds = 0;
        seekEndSeconds = 0;
      }
      if (seekSupported) seekPreparing = false;
      const position = Number(playback && playback.positionSeconds);
      seekBaseSeconds = Number.isFinite(position) && position >= 0 ? Math.floor(position) : 0;
      updateControls();
    }

    function setStatus(message, error) {
      status.textContent = message;
      status.classList.toggle('error', Boolean(error));
    }

    function playbackActivityLabel() {
      if (!firstMediaReported) {
        return video.paused ? 'Wiedergabe bereit' : 'Wiedergabe startet';
      }
      return video.paused ? 'Aufnahme pausiert' : 'Aufnahme läuft';
    }

    function setSeekCapabilityStatus(message) {
      setStatus(
        playbackActivityLabel() + (message ? ' · ' + message : ''),
        false
      );
    }

    function clearIndexStatusEvents() {
      const owner = indexStatusOwner;
      indexStatusOwner = null;
      if (owner && owner.source && typeof owner.source.close === 'function') {
        owner.source.close();
      }
    }

    function clearWaitingLiveness() {
      waitingLivenessEpoch += 1;
      if (waitingLivenessTimer !== null && typeof global.clearTimeout === 'function') {
        try { global.clearTimeout(waitingLivenessTimer); } catch (error) {}
      }
      waitingLivenessTimer = null;
      waitingLivenessStartPosition = null;
    }

    function waitingStillStalled(startPosition) {
      if (destroyed || fallbackPanel || stopped || !firstMediaReported || seekInFlight || video.paused) {
        return false;
      }
      const current = positionSeconds();
      return Math.abs(current - startPosition) < 0.5;
    }

    function scheduleWaitingLivenessCheck() {
      if (destroyed || fallbackPanel || stopped || !firstMediaReported || seekInFlight || video.paused ||
          waitingLivenessTimer !== null || waitingLivenessStartPosition !== null ||
          typeof global.setTimeout !== 'function') {
        return;
      }

      const startPosition = positionSeconds();
      const epoch = waitingLivenessEpoch + 1;
      waitingLivenessEpoch = epoch;
      waitingLivenessStartPosition = startPosition;
      waitingLivenessTimer = global.setTimeout(function () {
        waitingLivenessTimer = null;
        if (epoch !== waitingLivenessEpoch || !waitingStillStalled(startPosition)) {
          if (epoch === waitingLivenessEpoch) waitingLivenessStartPosition = null;
          return;
        }

        probeRecordingOriginReachability().then(function (reachable) {
          if (epoch !== waitingLivenessEpoch) return;
          if (reachable || !waitingStillStalled(startPosition)) {
            clearWaitingLiveness();
            return;
          }

          clearWaitingLiveness();
          const error = new Error(
            'Kontinuierlicher Recording-Stream liefert nach nachgewiesenem Netzwerkverlust keine Daten mehr.'
          );
          failStartedPlayback(
            error,
            repositionedStream,
            classifyClientTransportError(error)
          );
        });
      }, RECORDING_POST_START_WAITING_LIVENESS_MS);
    }

    function indexStatusCurrent(owner) {
      return indexStatusOwner === owner && seekPreparing && !destroyed &&
        !stopped && !fallbackPanel && owner.sessionId === activeSessionId &&
        owner.mediaPath === activeMediaPath;
    }

    function kickIndexStatus(owner) {
      if (!indexStatusCurrent(owner)) return;
      owner.pending = true;
      if (owner.reading || owner.scheduled) return;
      owner.scheduled = true;
      Promise.resolve().then(function () {
        owner.scheduled = false;
        if (!indexStatusCurrent(owner) || !owner.pending || owner.reading) return;
        owner.pending = false;
        owner.reading = true;
        return recordingPlaybackStatus(owner.backendId, owner.sessionId).then(function (session) {
          if (!indexStatusCurrent(owner)) return false;
          const mediaSession = session && session.mediaSession;
          const returnedId = safeSessionId(mediaSession && mediaSession.id);
          const returnedPath = publicRecordingMediaPath(mediaSession && mediaSession.mediaPath);
          if (!mediaSession || mediaSession.state !== 'ready' ||
              returnedId !== owner.sessionId ||
              text(mediaSession.backendId) !== owner.backendId ||
              mediaSession.presentationProfileId !== 'progressive-fmp4' ||
              !returnedPath || returnedPath !== owner.mediaPath) {
            throw new Error('MediaSession hat während der Index-Erstellung ihre Playback-Identität geändert.');
          }

          const previousResume = resumeSupported;
          applyPlaybackContract(mediaSession);
          owner.failures = 0;
          if (seekSupported) {
            clearIndexStatusEvents();
            setSeekCapabilityStatus('Spulen/Springen bereit.');
          }
          else if (seekPreparing) {
            setSeekCapabilityStatus(owner.source
              ? 'Spulen/Springen wird vorbereitet …'
              : 'Spulen/Springen wird vorbereitet · Live-Status nicht verfügbar.');
          }
          else {
            clearIndexStatusEvents();
            setSeekCapabilityStatus('Spulen/Springen derzeit nicht verfügbar.');
          }
          updateControls();
          if (resumeSupported !== previousResume) {
            publishLifecycle('state-changed', {
              state: playbackState(), sessionId: activeSessionId, transport: 'progressive-fmp4'
            });
          }
          return seekSupported;
        }).catch(function () {
          if (!indexStatusCurrent(owner)) return false;
          owner.failures += 1;
          if (owner.failures >= RECORDING_INDEX_STATUS_MAX_FAILURES) {
            seekPreparing = false;
            clearIndexStatusEvents();
            setSeekCapabilityStatus('Spulen/Springen derzeit nicht verfügbar.');
            updateControls();
            return false;
          }
          setSeekCapabilityStatus('Spulen/Springen · Status vorübergehend nicht verfügbar.');
          return false;
        }).finally(function () {
          owner.reading = false;
          // A completion arriving during the initial read must not be lost.
          if (owner.pending && indexStatusCurrent(owner)) kickIndexStatus(owner);
        });
      });
    }

    function startIndexStatusEvents() {
      if (!seekPreparing || destroyed || stopped || fallbackPanel || !activeSessionId) return;
      if (indexStatusOwner && indexStatusCurrent(indexStatusOwner)) return;
      clearIndexStatusEvents();
      const owner = {
        sessionId: activeSessionId, mediaPath: activeMediaPath, source: null,
        backendId: text(backendId || 'default'),
        pending: false, reading: false, scheduled: false, failures: 0
      };
      indexStatusOwner = owner;
      const api = global.VdrSuiteClientApi;
      const source = api && typeof api.createClientLiveUpdateSource === 'function'
        ? api.createClientLiveUpdateSource() : null;
      if (source && typeof source.addEventListener === 'function') {
        owner.source = source;
        source.onopen = function () { kickIndexStatus(owner); };
        source.addEventListener('resync', function () { kickIndexStatus(owner); });
        source.addEventListener('update', function (event) {
          if (!indexStatusCurrent(owner)) return;
          let data;
          try { data = JSON.parse(event.data); } catch (_) { return; }
          if (data && data.backendId === owner.backendId && Array.isArray(data.changedDomains) &&
              data.changedDomains.includes('recordingIndex')) kickIndexStatus(owner);
        });
      }
      // Subscribe before the initial canonical read, including when the
      // physical shared EventSource is already open and has no new open event.
      kickIndexStatus(owner);
    }

    function releaseVideo() {
      clearWaitingLiveness();
      if (continuousTransport) {
        continuousTransport.destroy();
        continuousTransport = null;
      }
      try { video.pause(); } catch (error) {}
      try {
        video.removeAttribute('src');
        if (typeof video.load === 'function') video.load();
        video.currentTime = 0;
      } catch (error) {}
    }

    function stopActive(keepalive) {
      if (stopIssued || !activeSessionId) return Promise.resolve(null);
      stopIssued = true;
      const request = stopRecordingSession(backendId, activeSessionId, keepalive);
      if (!request || typeof request.then !== 'function') return Promise.resolve(request || null);
      if (keepalive) return request.catch(function () { return null; });
      return request;
    }

    function replaceWithFallback() {
      if (fallbackPanel || typeof legacyFactory !== 'function') return fallbackPanel;
      fallbackPanel = legacyFactory(recording, backendId);
      if (!fallbackPanel || !fallbackPanel.element) {
        fallbackPanel = null;
        return null;
      }
      followFallbackLifecycle(fallbackPanel);
      if (typeof panel.replaceWith === 'function') {
        panel.replaceWith(fallbackPanel.element);
      }
      else if (panel.parentNode && typeof panel.parentNode.replaceChild === 'function') {
        panel.parentNode.replaceChild(fallbackPanel.element, panel);
      }
      publishLifecycle('transport-replaced', {
        state: 'starting',
        sessionId: null,
        transport: 'hls-compatibility'
      });
      return fallbackPanel;
    }

    function activateFallback(error, autoPlay, requestedStartSeconds) {
      if (destroyed) return Promise.resolve('');
      if (fallbackActivation) return fallbackActivation;

      seekPreparing = false;
      clearIndexStatusEvents();
      clearWaitingLiveness();
      publishLifecycle('transport-replacing', {
        state: 'replacing',
        sessionId: activeSessionId || null,
        transport: activeSessionId ? 'progressive-fmp4' : 'none'
      });
      // A terminal session has already been revoked by the server. Do not
      // send another STOP that could expire its media cookie after the newly
      // authorized HLS session has been issued.
      if (text(error && error.message).includes('media_session_not_active')) {
        stopIssued = true;
      }
      else {
        stopActive(false).catch(function () {});
      }
      releaseVideo();
      const legacy = replaceWithFallback();
      if (!legacy || typeof legacy.start !== 'function') {
        setStatus(
          error && error.message
            ? error.message
            : 'Schneller Aufnahme-Pfad ist nicht verfügbar.',
          true
        );
        publishLifecycle('stopped', {state: 'stopped', sessionId: null, transport: 'none'});
        return Promise.resolve('');
      }

      // A short completed Recording can reach worker EOF while the browser
      // still plays buffered fMP4. Seek then receives media_session_not_active.
      // Only an explicit user seek may replace that terminal session with a
      // newly authorized HLS session starting at the requested absolute time.
      const requestedStart = Math.max(0, Math.floor(Number(requestedStartSeconds) || 0));
      const startRequest = requestedStart > 0 && typeof legacy.startAtAbsolute === 'function'
        ? legacy.startAtAbsolute(requestedStart, {autoPlay: autoPlay !== false})
        : requestedStart > 0
          ? Promise.reject(new Error('Zeit-Sprung kann auf dem Kompatibilitätspfad nicht fortgesetzt werden.'))
          : legacy.start({autoPlay: autoPlay !== false});
      fallbackActivation = Promise.resolve(startRequest).catch(function () {
        return '';
      });
      return fallbackActivation;
    }

    function failStartedPlayback(error, afterSeek, failure) {
      if (destroyed || stopped || fallbackPanel) return;
      stoppedPositionSeconds = Math.max(0, Math.floor(positionSeconds()));
      stoppedResumeSupported = Boolean(resumeSupported && stoppedPositionSeconds > 0);
      stopped = true;
      seekInFlight = false;
      seekPreparing = false;
      clearIndexStatusEvents();
      clearWaitingLiveness();
      stopActive(false).catch(function () {});
      releaseVideo();
      if (afterSeek) {
        setStatus(
          error && error.message
            ? 'Seek wurde serverseitig ausgeführt, aber der neue Stream konnte nicht wiedergegeben werden: ' + error.message
            : 'Seek wurde serverseitig ausgeführt, aber der neue Stream konnte nicht wiedergegeben werden.',
          true
        );
      }
      else {
        setStatus(
          error && error.message
            ? 'Aufnahme-Wiedergabe wurde nach dem Start unterbrochen: ' + error.message
            : 'Aufnahme-Wiedergabe wurde nach dem Start unterbrochen.',
          true
        );
      }
      updateControls();
      publishLifecycle('stopped', {
        state: 'stopped',
        sessionId: activeSessionId || null,
        transport: 'progressive-fmp4',
        failure: failure || null
      });
    }

    function connectRecordingStream(autoPlay, initialConnection) {
      const shouldPlay = autoPlay !== false;
      continuousTransport = createContinuousFmp4Mse(
        video,
        activeMediaPath,
        function (error) {
          if (initialConnection && !firstMediaReported) activateFallback(error, shouldPlay);
          else failStartedPlayback(
            error,
            repositionedStream,
            classifyClientTransportError(error)
          );
        },
        shouldPlay
      );

      if (continuousTransport) return continuousTransport.playRequest;

      video.src = activeMediaPath;
      video.hidden = false;
      if (typeof video.load === 'function') video.load();
      return shouldPlay ? video.play() : null;
    }

    function pageHide() {
      if (destroyed) return;
      seekPreparing = false;
      clearIndexStatusEvents();
      clearWaitingLiveness();
      publishLifecycle('page-teardown', {
        state: 'stopping',
        sessionId: safeSessionId(activeSessionId) || null,
        transport: fallbackPanel ? 'hls-compatibility' : (activeSessionId ? 'progressive-fmp4' : 'none')
      });
      if (fallbackPanel && typeof fallbackPanel.destroy === 'function') {
        fallbackPanel.destroy();
        return;
      }
      stopActive(true);
    }

    function claimRecordingPlayback() {
      const shell = global.VdrSuitePlaybackShell;
      if (shell && typeof shell.claimRecording === 'function') shell.claimRecording(destroy);
    }

    function releaseRecordingPlayback() {
      const shell = global.VdrSuitePlaybackShell;
      if (shell && typeof shell.releaseRecording === 'function') shell.releaseRecording(destroy);
    }

    function startPlayback(options) {
      if ((started && !stopped) || destroyed) return sessionCreationPromise;
      const settings = options && typeof options === 'object' ? options : {};
      const shouldAutoPlay = settings.autoPlay !== false;
      if (shouldAutoPlay) claimRecordingPlayback();
      started = true;
      stopped = false;
      stopIssued = false;
      firstMediaReported = false;
      repositionedStream = false;
      resumeSupported = false;
      stoppedPositionSeconds = 0;
      stoppedResumeSupported = false;
      clearWaitingLiveness();
      startButton.disabled = true;
      startupStartedAt = nowMilliseconds();
      setStatus('MediaSession wird vorbereitet …', false);
      publishLifecycle('start-requested', {
        state: 'starting',
        sessionId: null,
        transport: 'none',
        failure: null
      });

      const promise = createRecordingSession(backendId, recording).then(function (session) {
        const mediaSession = session && session.mediaSession;
        const id = safeSessionId(mediaSession && mediaSession.id);
        if (destroyed) {
          // The user left Playback while the HTTP request was in flight.
          // The server has already allocated this session; dropping the
          // response without STOP leaves a background playback resource.
          if (!id) return '';
          return stopRecordingSession(backendId, id, false).then(function () {
            return '';
          }, function () {
            return '';
          });
        }
        if (!id || !mediaSession || mediaSession.state !== 'ready') {
          throw new Error('Schnelle Recording-MediaSession wurde nicht bereitgestellt.');
        }
        // Own any successfully issued session before validating the fast-path
        // presentation. If the server legitimately selected HLS instead, the
        // fallback must STOP this provisional session before opening its own.
        activeSessionId = id;
        activeMediaPath = publicRecordingMediaPath(mediaSession.mediaPath);
        if (!activeMediaPath || mediaSession.presentationProfileId !== 'progressive-fmp4') {
          throw new Error('Schnelle Recording-MediaSession wurde nicht bereitgestellt.');
        }

        applyPlaybackContract(mediaSession);
        publishSession(id, 'progressive-fmp4', 'starting');
        video.hidden = false;
        startButton.hidden = true;
        controls.hidden = false;
        updateControls();
        const playRequest = connectRecordingStream(shouldAutoPlay, true);

        if (seekPreparing) {
          setStatus('Direktstream verbunden · Spulen/Springen wird vorbereitet …', false);
          startIndexStatusEvents();
        }
        else if (!shouldAutoPlay) {
          setStatus('Direktstream verbunden · Wiederherstellungsposition wird vorbereitet …', false);
        }
        else if (continuousTransport) {
          setStatus('Direktstream verbunden · Browser-MSE wartet auf ersten Frame …', false);
        }
        else {
          setStatus('Direktstream verbunden · warte auf ersten decodierbaren Frame …', false);
        }

        if (playRequest && typeof playRequest.catch === 'function') {
          playRequest.catch(function () {
            activateFallback(new Error('Browser hat den schnellen Recording-Start abgelehnt.'), shouldAutoPlay);
          });
        }
        return id;
      }).catch(function (error) {
        return activateFallback(error, shouldAutoPlay);
      });

      sessionCreationPromise = promise;
      return promise;
    }

    function playPlayback() {
      if (!started) return startPlayback();
      if (destroyed || stopped || seekInFlight) return Promise.resolve(false);
      claimRecordingPlayback();
      if (fallbackPanel) {
        return typeof fallbackPanel.play === 'function'
          ? fallbackPanel.play()
          : Promise.resolve(false);
      }
      const request = video.play();
      updateControls();
      return request && typeof request.then === 'function'
        ? request.then(function () { return true; })
        : Promise.resolve(true);
    }

    function pausePlayback() {
      if (!started || destroyed || stopped || fallbackPanel || seekInFlight) return false;
      clearWaitingLiveness();
      try { video.pause(); } catch (error) { return false; }
      setStatus(
        seekPreparing
          ? 'Aufnahme pausiert · Spulen/Springen wird vorbereitet …'
          : 'Aufnahme pausiert.',
        false
      );
      updateControls();
      publishLifecycle('pause', {state: 'paused', sessionId: activeSessionId, transport: 'progressive-fmp4'});
      return true;
    }

    function stopPlayback() {
      releaseRecordingPlayback();
      // The fast owner remains the public canonical owner after switching to
      // HLS. Navigation must delegate Stop to that active child, otherwise
      // only destroy() runs and the final HLS checkpoint is lost.
      if (fallbackPanel) {
        return typeof fallbackPanel.stop === 'function'
          ? Promise.resolve(fallbackPanel.stop())
          : Promise.resolve(false);
      }
      if (!started || destroyed || stopped) return Promise.resolve(false);
      stoppedPositionSeconds = Math.max(0, Math.floor(positionSeconds()));
      stoppedResumeSupported = Boolean(resumeSupported && stoppedPositionSeconds > 0);
      stopped = true;
      seekInFlight = false;
      seekPreparing = false;
      clearIndexStatusEvents();
      clearWaitingLiveness();
      publishLifecycle('stop-requested', {
        state: 'stopping',
        sessionId: activeSessionId,
        transport: 'progressive-fmp4'
      });
      try { video.pause(); } catch (error) {}
      const stopRequest = stopActive(false);
      startButton.textContent = '▶ Wiedergabe erneut starten';
      startButton.hidden = false;
      startButton.disabled = true;
      controls.hidden = true;
      video.hidden = true;
      setStatus('Wiedergabe wird gestoppt …', false);
      updateControls();
      return Promise.resolve(stopRequest).then(function () {
        releaseVideo();
        activeSessionId = '';
        activeMediaPath = '';
        startButton.disabled = false;
        setStatus('Wiedergabe gestoppt · erneut starten möglich.', false);
        publishLifecycle('stopped', {state: 'stopped', sessionId: null, transport: 'none'});
        return true;
      }).catch(function (error) {
        releaseVideo();
        startButton.disabled = true;
        setStatus(
          error && error.message
            ? 'Wiedergabe lokal gestoppt · Server-Cleanup fehlgeschlagen: ' + error.message
            : 'Wiedergabe lokal gestoppt · Server-Cleanup fehlgeschlagen.',
          true
        );
        publishLifecycle('stopped', {
          state: 'stopped',
          sessionId: activeSessionId || null,
          transport: 'progressive-fmp4'
        });
        throw error;
      });
    }

    function seekAbsolute(position) {
      const target = clampSeekTarget(position);
      if (target === null || destroyed || stopped || fallbackPanel || !activeSessionId) {
        return Promise.reject(new Error('Seek ist für diese Wiedergabe oder Position nicht verfügbar.'));
      }
      if (seekInFlight) {
        return Promise.reject(new Error('Ein Seek läuft bereits.'));
      }

      clearWaitingLiveness();
      const shouldResume = !video.paused;
      seekInFlight = true;
      publishLifecycle('seek-started', {
        state: 'seeking',
        sessionId: activeSessionId,
        transport: 'progressive-fmp4'
      });
      updateControls();
      setStatus('Springe zu ' + formatTime(target) + ' …', false);

      return seekRecordingSession(backendId, activeSessionId, target).then(function (session) {
        if (destroyed || stopped) return false;
        const mediaSession = session && session.mediaSession;
        const returnedId = safeSessionId(mediaSession && mediaSession.id);
        const returnedPath = publicRecordingMediaPath(mediaSession && mediaSession.mediaPath);
        if (!mediaSession || mediaSession.state !== 'ready' ||
            returnedId !== activeSessionId ||
            mediaSession.presentationProfileId !== 'progressive-fmp4' ||
            !returnedPath || returnedPath !== activeMediaPath) {
          throw new Error('MediaSession hat nach dem Seek ihre Playback-Identität geändert.');
        }

        releaseVideo();
        applyPlaybackContract(mediaSession);
        if (!seekSupported || seekBaseSeconds !== target) {
          throw new Error('MediaSession hat den angeforderten Seek nicht bestätigt.');
        }

        repositionedStream = true;
        const playRequest = connectRecordingStream(shouldResume, false);
        seekInFlight = false;
        setStatus(
          shouldResume
            ? 'Seek abgeschlossen · Wiedergabe wird fortgesetzt.'
            : 'Seek abgeschlossen · Wiedergabe bleibt pausiert.',
          false
        );
        updateControls();
        publishLifecycle('seek-completed', {
          state: shouldResume ? 'playing' : 'paused',
          sessionId: activeSessionId,
          transport: 'progressive-fmp4'
        });
        if (playRequest && typeof playRequest.catch === 'function') {
          playRequest.catch(function () {
            setStatus('Seek abgeschlossen · Wiedergabe über Play fortsetzen.', false);
            updateControls();
          });
        }
        return true;
      }).catch(function (error) {
        seekInFlight = false;
        // The finished progressive FFmpeg worker is reaped and ends its
        // MediaSession even when the browser still has buffered frames.
        // Never seek the terminal session again. Use the existing HLS owner
        // to create one fresh, authorized MediaSession at the requested time.
        if (!destroyed && !stopped && !fallbackPanel &&
            text(error && error.message).includes('media_session_not_active')) {
          setStatus('Wiedergabe-Session beendet · starte Zeit-Sprung über den Kompatibilitätspfad …', false);
          return activateFallback(error, shouldResume, target).then(function (sessionId) {
            if (!sessionId) throw new Error('Neue MediaSession für Zeit-Sprung nicht verfügbar.');
            return true;
          });
        }
        setStatus(
          error && error.message ? 'Seek fehlgeschlagen: ' + error.message : 'Seek fehlgeschlagen.',
          true
        );
        updateControls();
        publishLifecycle('state-changed', {
          state: playbackState(),
          sessionId: activeSessionId,
          transport: 'progressive-fmp4'
        });
        throw error;
      });
    }

    function seekRelative(deltaSeconds) {
      const delta = Number(deltaSeconds);
      if (!Number.isFinite(delta)) {
        return Promise.reject(new Error('Ungültiger relativer Zeitsprung.'));
      }
      const maximum = seekMaximum();
      const target = Math.max(
        seekStartSeconds,
        Math.min(maximum, Math.floor(positionSeconds() + delta))
      );
      return seekAbsolute(target);
    }

    function playbackState() {
      if (destroyed) return 'destroyed';
      if (fallbackPanel) return 'fallback';
      if (stopped) return 'stopped';
      if (seekInFlight) return 'seeking';
      if (!started) return 'idle';
      if (video.paused) return 'paused';
      return firstMediaReported ? 'playing' : 'starting';
    }

    function destroy() {
      if (destroyed) return;
      releaseRecordingPlayback();
      if (!stopped && started && !fallbackPanel) {
        stoppedPositionSeconds = Math.max(0, Math.floor(positionSeconds()));
        stoppedResumeSupported = Boolean(resumeSupported && stoppedPositionSeconds > 0);
      }
      destroyed = true;
      seekPreparing = false;
      clearIndexStatusEvents();
      clearWaitingLiveness();
      clearFallbackLifecycle();
      if (typeof global.removeEventListener === 'function') {
        global.removeEventListener('pagehide', pageHide);
      }
      if (fallbackPanel && typeof fallbackPanel.destroy === 'function') {
        fallbackPanel.destroy();
      }
      else {
        stopActive(false).catch(function () {});
        releaseVideo();
      }
      publishLifecycle('destroyed', {state: 'destroyed', sessionId: null, transport: 'none'});
      if (lifecycle) lifecycle.clear();
    }

    video.addEventListener('playing', function () {
      if (destroyed || fallbackPanel || stopped) return;
      clearWaitingLiveness();
      publishLifecycle('play', {
        state: 'playing',
        sessionId: activeSessionId,
        transport: 'progressive-fmp4'
      });
      if (!firstMediaReported) {
        firstMediaReported = true;
        const elapsed = Math.max(0, nowMilliseconds() - startupStartedAt);
        setStatus(
          seekPreparing
            ? 'Aufnahme läuft · Start ' + (elapsed / 1000).toFixed(2) + ' s · Spulen/Springen wird vorbereitet …'
            : 'Aufnahme läuft · Start ' + (elapsed / 1000).toFixed(2) + ' s',
          false
        );
        if (global.console && typeof global.console.info === 'function') {
          global.console.info(
            'recording playback first-media',
            {sessionId: activeSessionId, profile: 'progressive-fmp4', startupMs: Math.round(elapsed)}
          );
        }
      }
      else {
        setStatus(
          seekPreparing
            ? 'Aufnahme läuft · Spulen/Springen wird vorbereitet …'
            : 'Aufnahme läuft.',
          false
        );
      }
      updateControls();
    });
    video.addEventListener('play', function () {
      updateControls();
      if (!destroyed && !fallbackPanel && !stopped) {
        claimRecordingPlayback();
        publishLifecycle('play-requested', {
          state: firstMediaReported ? 'playing' : 'starting',
          sessionId: activeSessionId,
          transport: 'progressive-fmp4'
        });
      }
    });
    video.addEventListener('pause', function () {
      clearWaitingLiveness();
      if (!destroyed && !fallbackPanel && !stopped && !seekInFlight) {
        updateControls();
        publishLifecycle('pause', {state: 'paused', sessionId: activeSessionId, transport: 'progressive-fmp4'});
      }
    });
    video.addEventListener('timeupdate', function () {
      if (waitingLivenessStartPosition !== null &&
          positionSeconds() > waitingLivenessStartPosition + 0.5) {
        clearWaitingLiveness();
      }
      if (!destroyed && !fallbackPanel && !stopped) updatePositionDisplay();
    });
    video.addEventListener('waiting', function () {
      if (!destroyed && !fallbackPanel && !stopped && firstMediaReported) {
        setStatus(
          seekPreparing
            ? 'Aufnahme wartet auf Daten · Spulen/Springen wird vorbereitet …'
            : 'Aufnahme wartet auf Daten …',
          false
        );
        scheduleWaitingLivenessCheck();
      }
    });
    video.addEventListener('stalled', function () {
      if (!destroyed && !fallbackPanel && !stopped && !firstMediaReported && !continuousTransport) {
        activateFallback(new Error('Schneller Recording-Stream ist vor dem ersten Frame stehen geblieben.'));
      }
    });
    video.addEventListener('ended', function () {
      if (!destroyed && !fallbackPanel && !stopped) {
        stoppedPositionSeconds = Math.max(0, Math.floor(positionSeconds()));
        if (durationSeconds > 0 && stoppedPositionSeconds < durationSeconds) {
          // A partial transport EOF is not a finished Recording.
          stoppedResumeSupported = Boolean(resumeSupported && stoppedPositionSeconds > 0);
        } else {
          stoppedResumeSupported = false;
        }
        stopped = true;
        releaseRecordingPlayback();
        seekPreparing = false;
        clearIndexStatusEvents();
        clearWaitingLiveness();
        stopActive(false).catch(function () {});
        updateControls();
        publishLifecycle('stopped', {state: 'stopped', sessionId: null, transport: 'none'});
      }
    });
    video.addEventListener('error', function () {
      if (!destroyed && !fallbackPanel && !stopped) {
        clearWaitingLiveness();
        const mediaError = video.error;
        const detail = mediaError && mediaError.message ? ': ' + mediaError.message : '';
        if (firstMediaReported) {
          failStartedPlayback(
            new Error('Browser konnte den Recording-Stream nicht wiedergeben' + detail),
            repositionedStream,
            classifyPlatformMediaError(mediaError)
          );
        }
        else {
          activateFallback(new Error('Browser konnte den schnellen Recording-Stream nicht wiedergeben' + detail));
        }
      }
    });

    startButton.addEventListener('click', startPlayback);
    playPauseButton.addEventListener('click', function () {
      if (video.paused) {
        playPlayback().catch(function () {});
      }
      else {
        pausePlayback();
      }
    });
    stopButton.addEventListener('click', function () {
      stopPlayback().catch(function () {});
    });
    back60Button.addEventListener('click', function () { seekRelative(-60).catch(function () {}); });
    back10Button.addEventListener('click', function () { seekRelative(-10).catch(function () {}); });
    forward10Button.addEventListener('click', function () { seekRelative(10).catch(function () {}); });
    forward60Button.addEventListener('click', function () { seekRelative(60).catch(function () {}); });
    timeline.addEventListener('input', function () {
      if (!timeline.disabled) updatePositionDisplay(Number(timeline.value));
    });
    timeline.addEventListener('change', function () {
      if (timeline.disabled) return;
      seekAbsolute(Number(timeline.value)).catch(function () { updatePositionDisplay(); });
    });
    directButton.addEventListener('click', function () {
      const target = parseTime(directTime.value);
      if (target === null) {
        setStatus('Ungültige Zeit. Erwartet werden Sekunden, MM:SS oder HH:MM:SS.', true);
        return;
      }
      seekAbsolute(target).then(function () {
        directTime.value = formatTime(target);
      }).catch(function () {});
    });
    directTime.addEventListener('keydown', function (event) {
      if (event && event.key === 'Enter' && typeof directButton.click === 'function') {
        directButton.click();
      }
    });
    if (typeof global.addEventListener === 'function') {
      global.addEventListener('pagehide', pageHide);
    }

    updateControls();

    return Object.freeze({
      element: panel,
      destroy: destroy,
      start: startPlayback,
      play: playPlayback,
      pause: pausePlayback,
      stop: stopPlayback,
      position: function () {
        if (fallbackPanel) {
          return typeof fallbackPanel.position === 'function'
            ? Math.max(0, Math.floor(Number(fallbackPanel.position()) || 0))
            : 0;
        }
        return Math.floor(positionSeconds());
      },
      duration: function () {
        if (fallbackPanel) {
          if (typeof fallbackPanel.duration !== 'function') return null;
          const fallbackDuration = Number(fallbackPanel.duration());
          return Number.isFinite(fallbackDuration) && fallbackDuration > 0
            ? Math.floor(fallbackDuration)
            : null;
        }
        return durationSeconds > 0 ? durationSeconds : null;
      },
      canResume: function () {
        if (fallbackPanel) {
          return typeof fallbackPanel.canResume === 'function' && fallbackPanel.canResume() === true;
        }
        return (stopped || destroyed) ? stoppedResumeSupported : resumeSupported;
      },
      state: playbackState,
      snapshot: lifecycleSnapshot,
      subscribe: subscribeLifecycle,
      seekAbsolute: seekAbsolute,
      seekRelative: seekRelative,
      sessionId: function () {
        if (fallbackPanel && typeof fallbackPanel.sessionId === 'function') {
          return fallbackPanel.sessionId();
        }
        return activeSessionId;
      },
      relinquishForReplacement: function () {
        publishLifecycle('relinquishing', {
          state: 'replacing',
          sessionId: safeSessionId(activeSessionId) || null,
          transport: fallbackPanel ? 'hls-compatibility' : (activeSessionId ? 'progressive-fmp4' : 'none')
        });
        destroy();
        return Promise.resolve('');
      }
    });
  }

  const liveOnlyFacade = Object.freeze({createLivePanel: createLivePanel, createVodPanel: createVodPanel});
  let currentPlayback = global.VdrSuiteRecordings2Playback || liveOnlyFacade;

  function wrapPlayback(value) {
    const source = value && typeof value === 'object' ? value : {};
    const wrapped = {};
    Object.keys(source).forEach(function (key) { wrapped[key] = source[key]; });
    if (typeof source.createPanel === 'function') {
      const legacyFactory = source.createPanel;
      wrapped.createPanel = function (recording, backendId) {
        return createRecordingPanel(recording, backendId, legacyFactory);
      };
    }
    wrapped.createLivePanel = createLivePanel;
    wrapped.createVodPanel = createVodPanel;
    return Object.freeze(wrapped);
  }

  currentPlayback = wrapPlayback(currentPlayback);
  try {
    Object.defineProperty(global, 'VdrSuiteRecordings2Playback', {
      configurable: true,
      enumerable: true,
      get: function () { return currentPlayback; },
      set: function (value) { currentPlayback = wrapPlayback(value); }
    });
  } catch (error) {
    global.VdrSuiteRecordings2Playback = currentPlayback;
  }

  global.VdrSuiteLivePlayback = Object.freeze({
    createLivePanel: createLivePanel,
    createVodPanel: createVodPanel,
    __test: Object.freeze({
      liveCapabilities: liveCapabilities,
      safeLiveMediaPath: safeLiveMediaPath,
      publicLiveMediaPath: publicLiveMediaPath,
      safeSessionId: safeSessionId,
      channelId: channelId,
      supportsContinuousFmp4Mse: supportsContinuousFmp4Mse,
      findCompleteInitEnd: findCompleteInitEnd,
      completeMediaPrefix: completeMediaPrefix,
      mimeTypeFromContinuousInit: mimeTypeFromContinuousInit
    })
  });

  global.VdrSuiteRecordingFastPlayback = Object.freeze({
    __test: Object.freeze({
      recordingCapabilities: recordingCapabilities,
      safeRecordingMediaPath: safeRecordingMediaPath,
      publicRecordingMediaPath: publicRecordingMediaPath,
      recordingPlaybackStatus: recordingPlaybackStatus,
      supportsContinuousFmp4Mse: supportsContinuousFmp4Mse
    })
  });
}(window));
