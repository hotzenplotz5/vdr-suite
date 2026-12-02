'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const source = fs.readFileSync(
  path.join(__dirname, '..', 'api', 'session-frontend-sync.js'),
  'utf8'
);
const lifecycleSource = fs.readFileSync(
  path.join(__dirname, '..', 'api', 'playback-owner-lifecycle.js'),
  'utf8'
);
const failureClassificationSource = fs.readFileSync(
  path.join(__dirname, '..', 'api', 'playback-failure-classification.js'),
  'utf8'
);

const connectRecordingStart = source.indexOf('function connectRecordingStream(autoPlay, initialConnection)');
const pageHideStart = source.indexOf('\n    function pageHide()', connectRecordingStart);
assert.ok(connectRecordingStart >= 0 && pageHideStart > connectRecordingStart, 'Recording stream connection owner must exist');
const connectRecordingSource = source.slice(connectRecordingStart, pageHideStart);
assert.ok(
  connectRecordingSource.includes('if (initialConnection && !firstMediaReported) activateFallback(error, shouldPlay);'),
  'continuous-fMP4 fallback must remain a startup-only rescue before first media'
);
assert.ok(
  !connectRecordingSource.includes('if (initialConnection) activateFallback(error, shouldPlay);'),
  'a late continuous-fMP4 failure must not silently switch an already-playing Recording to HLS'
);
assert.ok(
  connectRecordingSource.includes('classifyClientTransportError(error)'),
  'post-start continuous-fMP4 failures must publish classified transport/buffer evidence'
);
assert.ok(
  connectRecordingSource.includes('else failStartedPlayback('),
  'post-start continuous-fMP4 failures must remain terminal owner actions'
);
assert.ok(
  source.includes("? 'Aufnahme-Wiedergabe wurde nach dem Start unterbrochen: ' + error.message"),
  'ordinary post-start playback failures must not claim that a seek happened'
);
assert.ok(
  source.includes("? 'Seek wurde serverseitig ausgeführt, aber der neue Stream konnte nicht wiedergegeben werden: ' + error.message"),
  'a stream failure after an actually confirmed seek must retain specific reposition diagnostics'
);
assert.ok(
  !source.includes('automatisch zurückgesetzt'),
  'cleanup/reset consequences must not be presented as the Recording failure cause'
);

function node(tagName) {
  const listeners = {};
  const classes = new Set();
  const value = {
    tagName: String(tagName || '').toUpperCase(),
    children: [],
    className: '',
    classList: {
      toggle(name, force) {
        const enabled = force === undefined ? !classes.has(name) : Boolean(force);
        if (enabled) classes.add(name);
        else classes.delete(name);
        return enabled;
      },
      add(name) { classes.add(name); },
      remove(name) { classes.delete(name); },
      contains(name) { return classes.has(name); }
    },
    style: {},
    dataset: {},
    textContent: '',
    title: '',
    hidden: false,
    disabled: false,
    controls: false,
    autoplay: false,
    playsInline: false,
    preload: '',
    src: '',
    currentTime: 0,
    paused: true,
    value: '',
    type: '',
    min: '',
    max: '',
    step: '',
    placeholder: '',
    inputMode: '',
    error: null,
    parentNode: null,
    appendChild(child) { child.parentNode = this; this.children.push(child); return child; },
    setAttribute(name, val) { this[name] = String(val); },
    removeAttribute(name) { if (name === 'src') this.src = ''; },
    addEventListener(name, callback) {
      if (!listeners[name]) listeners[name] = [];
      listeners[name].push(callback);
    },
    removeEventListener() {},
    dispatch(name, event) {
      (listeners[name] || []).forEach(callback => callback(event || {target: this}));
    },
    click() { this.dispatch('click', {target: this}); },
    replaceWith(replacement) { this.replacement = replacement; },
    pause() { this.paused = true; this.dispatch('pause', {target: this}); },
    load() { this.loaded = (this.loaded || 0) + 1; },
    play() {
      this.paused = false;
      this.played = (this.played || 0) + 1;
      this.dispatch('play', {target: this});
      return Promise.resolve();
    }
  };
  return value;
}

function descendants(root) {
  const values = [];
  (function walk(item) {
    if (!item) return;
    values.push(item);
    (item.children || []).forEach(walk);
  }(root));
  return values;
}

function find(root, predicate) {
  return descendants(root).find(predicate);
}

function flush() {
  return Promise.resolve().then(() => Promise.resolve()).then(() => Promise.resolve());
}

function createRuntime(options) {
  const settings = Object.assign({
    seekSupported: true,
    durationSeconds: 5530,
    indexPreparing: false,
    immediateTimers: false,
    indexReadyAfterStatusCalls: 1,
    seekFailureCode: ''
  }, options || {});
  const requests = [];
  const videos = [];
  const fallbackStarts = [];
  const indexSources = [];
  let sessionSequence = 0;
  let playbackStatusCalls = 0;

  const schedule = settings.immediateTimers
    ? function (callback) { Promise.resolve().then(callback); return 1; }
    : setTimeout;
  const cancelSchedule = settings.immediateTimers
    ? function () {}
    : clearTimeout;

  const document = {
    readyState: 'complete',
    visibilityState: 'visible',
    createElement(tagName) {
      const value = node(tagName);
      if (value.tagName === 'VIDEO') videos.push(value);
      return value;
    },
    addEventListener() {}
  };

  function playback(position, indexReady) {
    if (settings.indexPreparing && !indexReady) {
      return {
        positionSeconds: position || 0,
        durationSeconds: null,
        resume: {supported: false, preparing: true},
        seek: {supported: false, preparing: true}
      };
    }
    if (!settings.seekSupported) {
      return {
        positionSeconds: position || 0,
        durationSeconds: null,
        seek: {supported: false, preparing: false}
      };
    }
    return {
      positionSeconds: position || 0,
      durationSeconds: settings.durationSeconds,
      resume: {supported: true, preparing: false},
      seek: {
        supported: true,
        preparing: false,
        window: {startSeconds: 0, endSeconds: settings.durationSeconds}
      }
    };
  }

  function recordingSession(id, backendId, recordingId, playbackValue) {
    return {
      mediaSession: {
        id,
        state: 'ready',
        backendId,
        recordingId,
        presentationProfileId: 'progressive-fmp4',
        growing: false,
        mediaPath: '/api/v1/media/sessions/' + id + '/recording/stream.mp4',
        playback: playbackValue
      }
    };
  }

  const window = {
    console,
    document,
    performance: {now() { return 1000; }},
    Date,
    setTimeout: schedule,
    clearTimeout: cancelSchedule,
    VdrSuitePublicUrl: {
      resolvePath(path) { return '/vdr-suite' + path; }
    },
    VdrSuiteBrowserSession: {
      subscribe() {},
      csrfHeaders() { return {'X-CSRF-Token': 'csrf-test'}; }
    },
    VdrSuiteRecordings2Playback: Object.freeze({
      createPanel() {
        return Object.freeze({
          element: node('section'),
          start() { return Promise.resolve('legacy-session'); },
          startAtAbsolute(positionSeconds, options) {
            fallbackStarts.push({positionSeconds, autoPlay: options && options.autoPlay});
            return Promise.resolve('fresh-hls-session');
          },
          destroy() {},
          sessionId() { return 'legacy-session'; }
        });
      }
    }),
    VdrSuiteClientApi: {
      createClientLiveUpdateSource() {
        const listeners = {};
        const source = {
          closed: false,
          addEventListener(type, fn) { listeners[type] = fn; },
          emit(type, payload) {
            if (this.closed) return;
            if (type === 'open' && this.onopen) this.onopen();
            else if (listeners[type]) listeners[type]({data: JSON.stringify(payload || {})});
          },
          close() { this.closed = true; }
        };
        indexSources.push(source);
        return source;
      },
      requestJson(path, requestOptions) {
        const body = JSON.parse(requestOptions.body);
        requests.push({path, options: requestOptions, body});
        if (body.operation === 'stop') {
          return Promise.resolve({mediaSession: {id: body.sessionId, state: 'ended'}});
        }
        if (body.operation === 'seek') {
          if (settings.seekFailureCode) {
            return Promise.reject(new Error(settings.seekFailureCode));
          }
          return Promise.resolve(recordingSession(
            body.sessionId,
            body.backendId,
            'recording-42',
            playback(body.positionSeconds, true)
          ));
        }
        if (body.operation === 'playback-status') {
          playbackStatusCalls += 1;
          const ready = playbackStatusCalls >= settings.indexReadyAfterStatusCalls;
          return Promise.resolve(recordingSession(
            body.sessionId,
            body.backendId,
            'recording-42',
            playback(0, ready)
          ));
        }
        sessionSequence += 1;
        const id = 'recording_session_' + sessionSequence;
        return Promise.resolve(recordingSession(
          id,
          body.backendId,
          body.recordingId,
          playback(0, !settings.indexPreparing)
        ));
      }
    },
    fetch() { return Promise.resolve({ok: true}); },
    addEventListener() {},
    removeEventListener() {}
  };
  window.window = window;

  const context = vm.createContext({
    window,
    document,
    console,
    Object,
    String,
    Number,
    Array,
    Boolean,
    Promise,
    RegExp,
    Error,
    JSON,
    Math,
    Uint8Array,
    Date,
    Set,
    setTimeout: schedule,
    clearTimeout: cancelSchedule
  });
  vm.runInContext(lifecycleSource, context, {filename: 'playback-owner-lifecycle.js'});
  vm.runInContext(
    failureClassificationSource,
    context,
    {filename: 'playback-failure-classification.js'}
  );
  vm.runInContext(fs.readFileSync(path.join(__dirname, '..', 'recordings2-shared.js'), 'utf8'), context);
  vm.runInContext(source, context, {filename: 'session-frontend-sync.js'});

  return {window, requests, videos, fallbackStarts, indexSources};
}

(async function () {
  const runtime = createRuntime();
  const playback = runtime.window.VdrSuiteRecordings2Playback.createPanel(
    {id: 'recording-42', publicRecordingId: 'rec_' + 'a'.repeat(32), title: 'Seek Test'},
    'living-room'
  );

  assert.strictEqual(typeof playback.play, 'function');
  assert.strictEqual(typeof playback.pause, 'function');
  assert.strictEqual(typeof playback.stop, 'function');
  assert.strictEqual(typeof playback.position, 'function');
  assert.strictEqual(typeof playback.duration, 'function');
  assert.strictEqual(typeof playback.state, 'function');
  assert.strictEqual(typeof playback.seekAbsolute, 'function');
  assert.strictEqual(typeof playback.seekRelative, 'function');

  const canonicalButtons = descendants(playback.element).filter(
    item => item.tagName === 'BUTTON'
  );
  const playPauseControl = canonicalButtons.find(
    item => item.title === 'Wiedergabe pausieren oder fortsetzen'
  );
  const stopControl = canonicalButtons.find(
    item => item.textContent === 'Stop'
  );
  const canonicalControls = find(
    playback.element,
    item => item.className === 'recordings2-playback-controls'
  );

  assert.ok(
    playPauseControl,
    'legacy-first playback must be wrapped by the canonical Play/Pause control'
  );
  assert.ok(
    stopControl,
    'legacy-first playback must be wrapped by the canonical Stop control'
  );
  assert.ok(
    canonicalControls,
    'legacy-first playback must contain the canonical control surface'
  );
  assert.ok(
    descendants(playback.element).some(
      item => item.tagName === 'INPUT' && item.type === 'range'
    ),
    'legacy-first playback must expose the canonical seek timeline'
  );

  const id = await playback.start();
  const initialCreate = runtime.requests.find(entry => !entry.body.operation);
  assert.strictEqual(initialCreate.path, '/api/v1/browser/recording-playback-sessions');
  assert.strictEqual(initialCreate.body.recordingId, 'rec_' + 'a'.repeat(32));

  assert.strictEqual(
    canonicalControls.hidden,
    false,
    'canonical Recording controls must become visible after playback starts'
  );
  assert.strictEqual(
    playPauseControl.textContent,
    'Pause',
    'playing canonical Recording must expose Pause after startup'
  );
  assert.strictEqual(
    stopControl.disabled,
    false,
    'canonical Stop control must be enabled while Recording playback is active'
  );
  assert.strictEqual(id, 'recording_session_1');
  assert.strictEqual(playback.sessionId(), id);
  assert.strictEqual(playback.duration(), 5530);
  assert.strictEqual(playback.position(), 0);
  assert.strictEqual(
    playback.state(),
    'starting',
    'play() alone must not claim playing before the browser confirms first media'
  );
  assert.strictEqual(runtime.videos.length, 1);
  const video = runtime.videos[0];
  assert.strictEqual(video.src, '/vdr-suite/api/v1/media/sessions/' + id + '/recording/stream.mp4');
  video.dispatch('playing');
  assert.strictEqual(
    playback.state(),
    'playing',
    'the canonical owner becomes playing only after the real media playing event'
  );

  const timeline = find(playback.element, item => item.tagName === 'INPUT' && item.type === 'range');
  assert.ok(timeline, 'timeline must exist');
  assert.strictEqual(timeline.disabled, false);
  assert.strictEqual(timeline.min, '0');
  assert.strictEqual(timeline.max, '5529');
  const directTime = find(playback.element, item => item.tagName === 'INPUT' && item.type === 'text');
  const directButton = find(playback.element, item => item.tagName === 'BUTTON' && item.textContent === 'Springen');
  assert.ok(directTime && directButton, 'direct time seek controls must exist');
  const positionLabel = find(playback.element, item => item.className === 'recordings2-playback-position');
  assert.strictEqual(positionLabel.textContent, '00:00:00 / 01:32:10');

  video.currentTime = 18;
  video.dispatch('timeupdate');
  assert.strictEqual(playback.position(), 18);
  assert.strictEqual(positionLabel.textContent, '00:00:18 / 01:32:10');

  await playback.seekRelative(10);
  let seekRequests = runtime.requests.filter(entry => entry.body.operation === 'seek');
  assert.strictEqual(seekRequests.length, 1);
  assert.strictEqual(seekRequests[0].path, '/api/v1/browser/recording-playback-sessions/control');
  assert.strictEqual(seekRequests[0].body.sessionId, id);
  assert.strictEqual(seekRequests[0].body.positionSeconds, 28);
  assert.strictEqual(playback.sessionId(), id, 'seek must preserve the MediaSession identity');
  assert.strictEqual(playback.position(), 28);
  assert.strictEqual(video.src, '/vdr-suite/api/v1/media/sessions/' + id + '/recording/stream.mp4');

  assert.strictEqual(playback.pause(), true);
  assert.strictEqual(playback.state(), 'paused');
  const playCountBeforePausedSeek = video.played;
  await playback.seekAbsolute(2530);
  assert.strictEqual(playback.position(), 2530);
  assert.strictEqual(playback.state(), 'paused', 'seek must preserve paused state');
  assert.strictEqual(video.played, playCountBeforePausedSeek, 'paused seek must not autoplay a new transport');
  assert.strictEqual(playback.sessionId(), id);

  await playback.play();
  assert.strictEqual(playback.state(), 'playing');
  video.currentTime = 10;
  await playback.seekRelative(-60);
  seekRequests = runtime.requests.filter(entry => entry.body.operation === 'seek');
  assert.strictEqual(seekRequests.at(-1).body.positionSeconds, 2480);

  await playback.seekAbsolute(5);
  await playback.seekRelative(-10);
  seekRequests = runtime.requests.filter(entry => entry.body.operation === 'seek');
  assert.strictEqual(seekRequests.at(-1).body.positionSeconds, 0, 'relative rewind must clamp at window start');

  await playback.seekAbsolute(5529);
  const requestCountBeforeInvalidEnd = runtime.requests.length;
  await assert.rejects(playback.seekAbsolute(5530));
  assert.strictEqual(runtime.requests.length, requestCountBeforeInvalidEnd, 'window end is exclusive');

  timeline.value = '42';
  timeline.dispatch('change');
  await flush();
  seekRequests = runtime.requests.filter(entry => entry.body.operation === 'seek');
  assert.strictEqual(seekRequests.at(-1).body.positionSeconds, 42, 'timeline change must call server seek');

  directTime.value = '00:42:30';
  directButton.click();
  await flush();
  seekRequests = runtime.requests.filter(entry => entry.body.operation === 'seek');
  assert.strictEqual(seekRequests.at(-1).body.positionSeconds, 2550, 'direct time input must call server seek');
  assert.strictEqual(playback.position(), 2550);

  const stopResult = await playback.stop();
  assert.strictEqual(stopResult, true);
  assert.strictEqual(playback.state(), 'stopped');
  const stopRequests = runtime.requests.filter(entry => entry.body.operation === 'stop');
  assert.strictEqual(stopRequests.at(-1).path, '/api/v1/browser/recording-playback-sessions/control');
  assert.strictEqual(stopRequests.at(-1).body.sessionId, id);

  const unsupported = createRuntime({seekSupported: false});
  const unsupportedPlayback = unsupported.window.VdrSuiteRecordings2Playback.createPanel(
    {id: 'rec_99999999999999999999999999999999'},
    'living-room'
  );
  await unsupportedPlayback.start();
  assert.strictEqual(unsupportedPlayback.duration(), null);
  const unsupportedTimeline = find(
    unsupportedPlayback.element,
    item => item.tagName === 'INPUT' && item.type === 'range'
  );
  assert.strictEqual(unsupportedTimeline.disabled, true);
  const beforeUnsupportedSeek = unsupported.requests.length;
  await assert.rejects(unsupportedPlayback.seekAbsolute(10));
  assert.strictEqual(unsupported.requests.length, beforeUnsupportedSeek);
  unsupportedPlayback.destroy();

  const unavailableIndex = createRuntime({
    indexPreparing: true,
    seekSupported: false,
    immediateTimers: true
  });
  const unavailableIndexPlayback =
    unavailableIndex.window.VdrSuiteRecordings2Playback.createPanel(
      {id: 'rec_aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa'},
      'living-room'
    );
  await unavailableIndexPlayback.start();
  await flush();
  await flush();
  const unavailableIndexStatus = find(
    unavailableIndexPlayback.element,
    item => item.className === 'recordings2-playback-status'
  );
  assert.strictEqual(
    unavailableIndexPlayback.state(),
    'starting',
    'a successful play request without first media must remain starting'
  );
  assert.strictEqual(
    unavailableIndexStatus.textContent,
    'Wiedergabe startet · Spulen/Springen derzeit nicht verfügbar.',
    'missing seek/index capability must not fabricate active playback'
  );
  assert.strictEqual(
    unavailableIndexStatus.classList.contains('error'),
    false,
    'missing seek capability is a control limitation, not a playback failure'
  );
  assert.ok(
    !unavailableIndexStatus.textContent.includes('Index'),
    'user-facing seek limitation must not expose internal index terminology'
  );
  unavailableIndex.videos[0].dispatch('playing');
  assert.ok(
    unavailableIndexStatus.textContent.startsWith('Aufnahme läuft'),
    'real playing event must still promote the visible status'
  );
  unavailableIndexPlayback.destroy();

  const preparing = createRuntime({indexPreparing: true, immediateTimers: true, indexReadyAfterStatusCalls: 2});
  const preparingPlayback = preparing.window.VdrSuiteRecordings2Playback.createPanel(
    {id: 'rec_bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb'},
    'living-room'
  );
  const preparingId = await preparingPlayback.start();
  await flush();
  await flush();
  const createRequests = preparing.requests.filter(entry => !entry.body.operation);
  const indexRequests = () => preparing.requests.filter(entry => entry.body.operation === 'playback-status');
  assert.strictEqual(createRequests.length, 1, 'lazy index activation must not create a second MediaSession');
  assert.strictEqual(indexRequests().length, 1, 'pending index gets only its initial readback');
  assert.strictEqual(preparing.indexSources.length, 1);
  const resumeChanges = [];
  const releaseResume = preparingPlayback.subscribe(snapshot => {
    if (preparingPlayback.canResume()) resumeChanges.push(snapshot);
  });
  assert.strictEqual(resumeChanges.length, 0);
  const indexSource = preparing.indexSources[0];
  indexSource.emit('update', {backendId: 'other', changedDomains: ['recordingIndex']});
  indexSource.emit('update', {backendId: 'living-room', changedDomains: ['recordings']});
  await flush(); await flush();
  assert.strictEqual(indexRequests().length, 1, 'unrelated events and idle time must not read index status');
  indexSource.emit('update', {backendId: 'living-room', changedDomains: ['recordingIndex']});
  indexSource.emit('update', {backendId: 'living-room', changedDomains: ['recordingIndex']});
  await flush(); await flush();
  const statusRequests = indexRequests();
  assert.strictEqual(statusRequests.length, 2, 'completion burst gets one owned readback');
  assert.strictEqual(indexSource.closed, true, 'terminal capability releases the subscription');
  assert.strictEqual(statusRequests[0].path, '/api/v1/browser/recording-playback-sessions/control');
  assert.strictEqual(statusRequests[0].body.sessionId, preparingId);
  assert.strictEqual(preparingPlayback.sessionId(), preparingId, 'index activation must preserve MediaSession identity');
  assert.strictEqual(preparingPlayback.duration(), 5530, 'duration must become available after index activation');
  assert.strictEqual(resumeChanges.length, 1, 'canonical lifecycle publishes index capability readiness');
  assert.strictEqual(resumeChanges[0].sessionId, preparingId);
  assert.strictEqual(resumeChanges[0].transition, 'state-changed');
  releaseResume();
  const preparingTimeline = find(
    preparingPlayback.element,
    item => item.tagName === 'INPUT' && item.type === 'range'
  );
  assert.strictEqual(preparingTimeline.disabled, false, 'timeline must activate without reload');
  assert.strictEqual(preparingTimeline.max, '5529');
  await preparingPlayback.seekAbsolute(60);
  const preparingSeek = preparing.requests.filter(entry => entry.body.operation === 'seek').at(-1);
  assert.strictEqual(preparingSeek.body.sessionId, preparingId);
  assert.strictEqual(preparingSeek.body.positionSeconds, 60);
  preparingPlayback.destroy();

  // A reconnect/resync recovers a missed completion for the implicit default
  // backend using the same normalized backend identity as the HTTP API.
  const recovery = createRuntime({indexPreparing: true, immediateTimers: true, indexReadyAfterStatusCalls: 3});
  const recoveryPlayback = recovery.window.VdrSuiteRecordings2Playback.createPanel(
    {id: 'rec_dddddddddddddddddddddddddddddddd'}
  );
  await recoveryPlayback.start();
  await flush(); await flush();
  const recoveryReads = () => recovery.requests.filter(entry => entry.body.operation === 'playback-status');
  const recoverySource = recovery.indexSources[0];
  assert.strictEqual(recoveryReads().length, 1);
  assert.strictEqual(recoveryReads()[0].body.backendId, 'default');
  recoverySource.emit('update', {backendId: 'default', changedDomains: ['recordingIndex']});
  await flush(); await flush();
  assert.strictEqual(recoveryReads().length, 2, 'default backend completion hint reaches the owner');
  recoverySource.emit('resync');
  recoverySource.emit('open');
  await flush(); await flush();
  assert.strictEqual(recoveryReads().length, 3, 'reconnect/resync burst has one authoritative read');
  assert.strictEqual(recoveryPlayback.duration(), 5530);
  assert.strictEqual(recoverySource.closed, true);
  recoveryPlayback.destroy();

  const cancelledIndex = createRuntime({indexPreparing: true, immediateTimers: true, indexReadyAfterStatusCalls: 2});
  const cancelledPlayback = cancelledIndex.window.VdrSuiteRecordings2Playback.createPanel(
    {id: 'rec_eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee'}, 'living-room'
  );
  await cancelledPlayback.start();
  await flush(); await flush();
  const cancelledSource = cancelledIndex.indexSources[0];
  await cancelledPlayback.stop();
  assert.strictEqual(cancelledSource.closed, true, 'Stop releases pending index event subscription');
  cancelledSource.emit('update', {backendId: 'living-room', changedDomains: ['recordingIndex']});
  await flush();
  assert.strictEqual(cancelledIndex.requests.filter(entry => entry.body.operation === 'playback-status').length, 1);
  cancelledPlayback.destroy();

  const startupFailure = createRuntime();
  const startupPlayback = startupFailure.window.VdrSuiteRecordings2Playback.createPanel(
    {id: 'rec_cccccccccccccccccccccccccccccccc'},
    'living-room'
  );
  await startupPlayback.start();
  const startupVideo = startupFailure.videos[0];
  startupVideo.error = {code: 3, message: 'decode before first frame'};
  startupVideo.dispatch('error');
  await flush();
  assert.strictEqual(startupPlayback.state(), 'fallback', 'failure before first media must still activate startup fallback');
  assert.strictEqual(
    startupPlayback.snapshot().failure,
    null,
    'classification must not turn the existing startup fallback decision into a terminal failure publication'
  );

  const lateFailure = createRuntime();
  const latePlayback = lateFailure.window.VdrSuiteRecordings2Playback.createPanel(
    {id: 'rec_dddddddddddddddddddddddddddddddd'},
    'living-room'
  );
  const lateId = await latePlayback.start();
  const lateVideo = lateFailure.videos[0];
  lateVideo.dispatch('playing');
  lateVideo.error = {code: 3, message: 'decoder stopped'};
  lateVideo.dispatch('error');
  await flush();
  const lateStatus = find(latePlayback.element, item => item.className === 'recordings2-playback-status');
  assert.ok(lateStatus.textContent.includes('Aufnahme-Wiedergabe wurde nach dem Start unterbrochen'));
  assert.ok(lateStatus.textContent.includes('decoder stopped'), 'media/browser cause must remain visible');
  assert.ok(!lateStatus.textContent.includes('Seek wurde'), 'ordinary late playback failure must not invent a seek');
  assert.ok(!lateStatus.textContent.includes('Cleanup'), 'cleanup must not be presented as the playback cause');
  assert.ok(!lateStatus.textContent.includes('zurückgesetzt'), 'reset/cleanup consequences must not be presented as the cause');
  assert.strictEqual(latePlayback.state(), 'stopped');
  assert.deepStrictEqual(
    JSON.parse(JSON.stringify(latePlayback.snapshot().failure)),
    {
      category: 'decoder',
      origin: 'platform-player',
      stage: 'decode',
      terminal: true,
      recoveryClass: 'none',
      reasonCode: 'client_media_decode_error'
    },
    'post-start platform decoder error must publish canonical Slice-4 failure evidence'
  );
  assert.ok(
    lateFailure.requests.some(entry => entry.body.operation === 'stop' && entry.body.sessionId === lateId),
    'failure-stop must still clean up the active MediaSession'
  );
  assert.strictEqual(
    lateFailure.requests.filter(entry => !entry.body.operation).length,
    1,
    'failure classification must not create a replacement MediaSession'
  );

  // A 20-second Recording can finish its accelerated fMP4 worker while
  // buffered playback remains visible. The reaper has ended the old session,
  // so an explicit seek must start a newly authorized HLS session at the
  // requested absolute position, not retry the already-ended session.
  const workerEnded = createRuntime({
    durationSeconds: 20,
    seekFailureCode: 'media_session_not_active'
  });
  const shortPlayback = workerEnded.window.VdrSuiteRecordings2Playback.createPanel(
    {id: 'rec_eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee'}, 'living-room'
  );
  await shortPlayback.start();
  workerEnded.videos[0].dispatch('playing');
  shortPlayback.pause();
  assert.strictEqual(await shortPlayback.seekAbsolute(13), true);
  assert.strictEqual(shortPlayback.state(), 'fallback');
  assert.deepStrictEqual(workerEnded.fallbackStarts, [{
    positionSeconds: 13, autoPlay: false
  }], 'paused explicit seek uses the original absolute position without autoplay');
  assert.strictEqual(
    workerEnded.requests.filter(entry => !entry.body.operation).length, 1,
    'no second progressive request or unverified silent replay'
  );
  assert.strictEqual(
    workerEnded.requests.filter(entry => entry.body.operation === 'stop').length, 0,
    'an already-terminal MediaSession needs no stale STOP that could expire the new HLS cookie'
  );

  // Other seek errors must not trigger a hidden stream/profile replacement.
  const otherFailure = createRuntime({seekFailureCode: 'recording_seek_outside_window'});
  const rejectedPlayback = otherFailure.window.VdrSuiteRecordings2Playback.createPanel(
    {id: 'rec_ffffffffffffffffffffffffffffffff'}, 'living-room'
  );
  await rejectedPlayback.start();
  otherFailure.videos[0].dispatch('playing');
  await assert.rejects(rejectedPlayback.seekAbsolute(15), /recording_seek_outside_window/);
  assert.strictEqual(rejectedPlayback.state(), 'playing');
  assert.strictEqual(otherFailure.fallbackStarts.length, 0);

  const seekFailure = createRuntime();
  const seekFailurePlayback = seekFailure.window.VdrSuiteRecordings2Playback.createPanel(
    {id: 'rec_00000000000000000000000000000000'},
    'living-room'
  );
  const seekFailureId = await seekFailurePlayback.start();
  const seekFailureVideo = seekFailure.videos[0];
  seekFailureVideo.dispatch('playing');
  await seekFailurePlayback.seekAbsolute(90);
  seekFailureVideo.error = {code: 3, message: 'repositioned stream decode failed'};
  seekFailureVideo.dispatch('error');
  await flush();
  const seekFailureStatus = find(
    seekFailurePlayback.element,
    item => item.className === 'recordings2-playback-status'
  );
  assert.ok(seekFailureStatus.textContent.includes('Seek wurde serverseitig ausgeführt'));
  assert.ok(seekFailureStatus.textContent.includes('repositioned stream decode failed'));
  assert.strictEqual(seekFailurePlayback.state(), 'stopped');
  assert.deepStrictEqual(
    JSON.parse(JSON.stringify(seekFailurePlayback.snapshot().failure)),
    {
      category: 'decoder',
      origin: 'platform-player',
      stage: 'decode',
      terminal: true,
      recoveryClass: 'none',
      reasonCode: 'client_media_decode_error'
    }
  );
  assert.ok(
    seekFailure.requests.some(entry => entry.body.operation === 'stop' && entry.body.sessionId === seekFailureId),
    'post-seek stream failure must still clean up the active MediaSession'
  );

  console.log('phase65d2 recording playback controls, truthful seek, lazy index and classified failure semantics ok');
}()).catch(error => {
  console.error(error);
  process.exitCode = 1;
});
