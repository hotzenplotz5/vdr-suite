'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const restartSeekSource = fs.readFileSync(
  path.join(__dirname, '..', 'api', 'recording-fallback-restart-seek.js'),
  'utf8'
);
const fallbackSource = fs.readFileSync(
  path.join(__dirname, '..', 'api', 'recording-fallback-controls.js'),
  'utf8'
);

const lifecycleSource = fs.readFileSync(path.join(__dirname, '..', 'api', 'playback-owner-lifecycle.js'), 'utf8');

const observers = [];

function descendants(root) {
  const result = [];
  (function walk(value) {
    if (!value) return;
    result.push(value);
    (value.children || []).forEach(walk);
  }(root));
  return result;
}

function isWithin(node, root) {
  let current = node;
  while (current) {
    if (current === root) return true;
    current = current.parentNode;
  }
  return false;
}

function notifyChildList(target) {
  observers.forEach(observer => observer.notify(target));
}

function element(tagName) {
  const listeners = {};
  let disabled = false;
  let textContentValue = '';
  const node = {
    tagName: String(tagName || '').toUpperCase(),
    children: [], style: {}, dataset: {}, className: '',
    hidden: false, focused: false, type: '', title: '', value: '', min: '', max: '', step: '',
    currentTime: 0, paused: true, controls: true, firstChild: null, parentNode: null,
    classList: {toggle() {}},
    appendChild(child) {
      child.parentNode = this;
      this.children.push(child);
      this.firstChild = this.children[0] || null;
      notifyChildList(this);
      return child;
    },
    replaceChildren() {
      this.children.forEach(child => { child.parentNode = null; });
      this.children = [];
      Array.from(arguments).forEach(child => this.appendChild(child));
      this.firstChild = this.children[0] || null;
      notifyChildList(this);
    },
    removeChild(child) {
      this.children = this.children.filter(value => value !== child);
      child.parentNode = null;
      this.firstChild = this.children[0] || null;
      notifyChildList(this);
    },
    setAttribute(name, value) { this[name] = String(value); },
    addEventListener(name, callback) {
      if (!listeners[name]) listeners[name] = [];
      listeners[name].push(callback);
    },
    dispatch(name, event) {
      const payload = event || {target: this};
      (listeners[name] || []).slice().forEach(callback => callback(payload));
    },
    click() { this.dispatch('click', {target: this}); },
    focus() { if (!disabled) this.focused = true; },
    play() { this.paused = false; this.dispatch('play', {target: this}); return Promise.resolve(); },
    pause() { this.paused = true; this.dispatch('pause', {target: this}); },
    querySelector(selector) {
      const all = descendants(this);
      if (selector === 'video') return all.find(value => value.tagName === 'VIDEO') || null;
      if (selector === 'button.recordings2-primary') {
        return all.find(value => value.tagName === 'BUTTON' && value.className === 'recordings2-primary') || null;
      }
      if (selector.charAt(0) === '.') {
        const className = selector.slice(1);
        return all.find(value => String(value.className || '').split(/\s+/).includes(className)) || null;
      }
      const aria = selector.match(/^(button|input)\[aria-label="([^"]+)"\]$/);
      if (aria) {
        return all.find(value =>
          value.tagName === aria[1].toUpperCase() && value['aria-label'] === aria[2]
        ) || null;
      }
      return null;
    }
  };
  Object.defineProperty(node, 'textContent', {
    enumerable: true,
    configurable: true,
    get() { return textContentValue; },
    set(value) {
      textContentValue = value === undefined || value === null ? '' : String(value);
      // Browser MutationObserver reports textContent replacement as childList.
      notifyChildList(node);
    }
  });
  Object.defineProperty(node, 'disabled', {
    enumerable: true,
    configurable: true,
    get() { return disabled; },
    set(value) {
      disabled = Boolean(value);
      if (disabled) node.focused = false;
    }
  });
  return node;
}

class MutationObserver {
  constructor(callback) {
    this.callback = callback;
    this.connected = false;
    this.target = null;
    this.options = null;
    this.notifications = 0;
    observers.push(this);
  }
  observe(target, options) {
    this.target = target;
    this.options = options;
    this.connected = true;
  }
  disconnect() { this.connected = false; }
  notify(target) {
    if (!this.connected || !this.target || !target) return;
    const subtree = Boolean(this.options && this.options.subtree);
    if (target !== this.target && !(subtree && isWithin(target, this.target))) return;
    this.notifications += 1;
    if (this.notifications > 1000) {
      throw new Error('runaway fallback timeline MutationObserver feedback loop');
    }
    this.callback([{type: 'childList', target: target}]);
  }
}

function flush() {
  let chain = Promise.resolve();
  for (let index = 0; index < 12; index += 1) chain = chain.then(() => Promise.resolve());
  return chain;
}

const requests = [];
let createSequence = 0;
let indexReady = false;
const indexSources = [], timers = [];
const document = {createElement: element};
const window = {
  document, MutationObserver, console, Object, Number, String, Math, Promise, Error, Array,
  VdrSuiteBrowserSession: {csrfHeaders() { return {'X-CSRF-Token': 'csrf-test'}; }},
  VdrSuiteClientApi: {
    createClientLiveUpdateSource() {
      const source = {closed: false, handlers: {},
        addEventListener(name, fn) { this.handlers[name] = fn; },
        close() { this.closed = true; },
        emit() { this.handlers.update({data: JSON.stringify({backendId: 'default', changedDomains: ['recordingIndex']})}); }};
      indexSources.push(source);
      return source;
    },
    requestJson(requestPath, options) {
      const body = JSON.parse(options.body);
      requests.push({path: requestPath, body});
      if (body.operation === 'playback-status') {
        return Promise.resolve({mediaSession: {
          id: body.sessionId,
          state: 'ready',
          playback: {
            positionSeconds: 0,
            durationSeconds: indexReady ? 7134 : null,
            seek: {supported: false, preparing: false},
            resume: {supported: indexReady, preparing: !indexReady}
          }
        }});
      }
      createSequence += 1;
      const start = Number(body.startPositionSeconds) || 0;
      return Promise.resolve({mediaSession: {
        id: 'hls-session-' + createSequence,
        state: 'ready',
        presentationProfileId: 'hls-fmp4',
        mediaPath: '/api/media/sessions/hls-session-' + createSequence + '/hls/master.m3u8',
        playback: {
          positionSeconds: start,
          durationSeconds: indexReady ? 7134 : null,
          seek: {supported: false, preparing: false},
          resume: {supported: indexReady, preparing: !indexReady}
        }
      }});
    }
  },
  setTimeout(callback, delay) { timers.push({callback, delay}); return timers.length; },
  clearTimeout() {}
};
window.window = window;

let currentPlayback = {};
Object.defineProperty(window, 'VdrSuiteRecordings2Playback', {
  configurable: true, enumerable: true,
  get() { return currentPlayback; },
  set(value) { currentPlayback = value; }
});

const context = vm.createContext({
  window, document, MutationObserver, console, Object, Number, String, Math, Promise, Error, Array
});
vm.runInContext(lifecycleSource, context, {filename: 'playback-owner-lifecycle.js'});
vm.runInContext(fs.readFileSync(path.join(__dirname, '..', 'recordings2-shared.js'), 'utf8'), context);
vm.runInContext(restartSeekSource, context, {filename: 'recording-fallback-restart-seek.js'});
vm.runInContext(fallbackSource, context, {filename: 'recording-fallback-controls.js'});

assert.strictEqual(window.__vdrSuiteRecordingFallbackRestartSeekBound, true);
assert.strictEqual(window.VdrSuiteRecordingFallbackRestartSeek.__test.parseTime('01:02:03'), 3723);

let creates = 0;
let starts = 0;
let destroys = 0;
const startOptionsSeen = [];
window.VdrSuiteRecordings2Playback = {
  createPanel(recording, backendId, options) {
    creates += 1;
    assert.ok(options && typeof options.createSession === 'function');
    const panel = element('section');
    const startButton = element('button');
    startButton.className = 'recordings2-primary';
    panel.appendChild(startButton);
    const video = element('video');
    panel.appendChild(video);
    let sessionId = '';
    return {
      element: panel,
      start(startOptions) {
        starts += 1;
        startOptionsSeen.push(startOptions);
        return Promise.resolve(options.createSession()).then(session => {
          sessionId = session.mediaSession.id;
          const shouldAutoPlay = !startOptions || startOptions.autoPlay !== false;
          video.paused = !shouldAutoPlay;
          if (shouldAutoPlay) video.dispatch('play', {target: video});
          return sessionId;
        });
      },
      destroy() { destroys += 1; sessionId = ''; video.paused = true; },
      sessionId() { return sessionId; }
    };
  }
};

(async function () {
  const factory = window.VdrSuiteRecordings2Playback;
  assert.strictEqual(factory.__vdrSuiteFallbackRestartSeekDecorated, true);
  const playback = factory.createPanel({id: 'rec_11111111111111111111111111111111'}, 'default');
  assert.ok(playback && playback.element);
  assert.strictEqual(typeof playback.seekAbsolute, 'function');
  assert.strictEqual(typeof playback.seekRelative, 'function');

  const back10Button = playback.element.querySelector('button[aria-label="10 Sekunden zurück"]');
  const forward60Button = playback.element.querySelector('button[aria-label="60 Sekunden vor"]');
  const timeline = playback.element.querySelector('input[aria-label="Wiedergabeposition"]');
  const directTime = playback.element.querySelector('input[aria-label="Direkte Wiedergabezeit"]');
  const directButton = playback.element.querySelector('button[aria-label="Zur eingegebenen Wiedergabezeit springen"]');
  const positionLabel = playback.element.querySelector('.recordings2-playback-position');
  assert.ok(back10Button && forward60Button && timeline && directTime && directButton && positionLabel);
  assert.strictEqual(timeline.disabled, true, 'restart-seek stays closed before playback is active');
  assert.strictEqual(
    timeline.style.minHeight,
    '2.75rem',
    'compatibility timeline must expose the same mobile-sized touch target as the accepted volume range'
  );
  assert.strictEqual(
    timeline.style.touchAction,
    'pan-y',
    'compatibility timeline must reserve horizontal drag for the native range control on touch browsers'
  );

  assert.strictEqual(await playback.start({autoPlay: false}), 'hls-session-1');
  assert.strictEqual(startOptionsSeen.length, 1);
  assert.strictEqual(startOptionsSeen[0].autoPlay, false,
    'no-autoplay intent must survive restart-seek and fallback-control decorators');
  assert.strictEqual(
    playback.element.querySelector('video').paused,
    true,
    'decorated HLS prewarm must not begin playback before the user presses Play'
  );
  await flush();
  assert.strictEqual(playback.canResume(), false);
  assert.strictEqual(timeline.disabled, true);
  assert.strictEqual(indexSources.length, 1);
  assert.strictEqual(timers.length, 0, 'waiting for index creates no capability timers');
  indexReady = true;
  indexSources[0].emit();
  await flush();
  assert.strictEqual(indexSources[0].closed, true);
  assert.strictEqual(playback.canResume(), true);
  assert.strictEqual(playback.duration(), 7134);
  assert.strictEqual(timeline.disabled, false, 'indexed HLS restart-seek must enable the timeline');
  assert.strictEqual(forward60Button.disabled, false);
  assert.strictEqual(directButton.disabled, false);
  assert.strictEqual(timeline.max, '7133');

  let video = playback.element.querySelector('video');
  directTime.focus();
  assert.strictEqual(directTime.focused, true, 'direct seek input must accept focus when restart-seek is available');
  video.currentTime = 120;
  video.dispatch('timeupdate', {target: video});
  assert.strictEqual(playback.position(), 120);
  assert.strictEqual(directTime.disabled, false);
  assert.strictEqual(
    directTime.focused,
    true,
    'fallback timeupdate must not transiently disable and blur the restart-seek input'
  );

  assert.strictEqual(await playback.seekRelative(60), true);
  assert.strictEqual(creates, 2, 'HLS seek must create a fresh transport owner');
  assert.strictEqual(destroys, 1, 'HLS seek must release the previous transport owner');
  let createRequests = requests.filter(entry => !entry.body.operation);
  assert.strictEqual(createRequests[1].body.startPositionSeconds, 180);
  assert.strictEqual(playback.position(), 180);

  video = playback.element.querySelector('video');
  video.currentTime = 5;
  video.dispatch('timeupdate', {target: video});
  back10Button.click();
  await flush();
  createRequests = requests.filter(entry => !entry.body.operation);
  assert.strictEqual(createRequests[2].body.startPositionSeconds, 175, '−10 must use absolute Recording time');

  directTime.value = '00:10:00';
  directButton.click();
  await flush();
  createRequests = requests.filter(entry => !entry.body.operation);
  assert.strictEqual(createRequests[3].body.startPositionSeconds, 600, 'direct time seek must restart at requested time');

  // Real Android regression: while the user drags the range input, playback
  // continues to emit timeupdate. Browser textContent replacement also emits
  // childList mutations, so the replacement observer must not feed the preview
  // update back into syncControls indefinitely.
  const observer = observers[0];
  assert.ok(observer && observer.connected, 'fallback timeline must model the production replacement observer');
  const notificationsBeforeDrag = observer.notifications;
  timeline.value = '1200';
  timeline.dispatch('input', {target: timeline});
  assert.ok(
    observer.notifications - notificationsBeforeDrag < 20,
    'timeline preview must not create a MutationObserver feedback loop'
  );
  assert.strictEqual(positionLabel.textContent, '00:20:00 / 01:58:54');
  video = playback.element.querySelector('video');
  video.currentTime = 12;
  video.dispatch('timeupdate', {target: video});
  await flush();
  assert.strictEqual(
    timeline.value,
    '1200',
    'timeupdate must not overwrite the user-selected timeline value while dragging'
  );
  assert.strictEqual(
    positionLabel.textContent,
    '00:20:00 / 01:58:54',
    'timeupdate must preserve the timeline preview while dragging'
  );
  timeline.dispatch('change', {target: timeline});
  await flush();
  createRequests = requests.filter(entry => !entry.body.operation);
  assert.strictEqual(createRequests[4].body.startPositionSeconds, 1200, 'timeline change must restart HLS at absolute time');
  assert.strictEqual(playback.position(), 1200);
  assert.strictEqual(starts, 5);

  // Real browser regression: restart-seek may be requested while the active
  // HLS video still reports local currentTime 0. Recording resume capability
  // comes from the indexed Recording contract and must survive stop().
  const zeroPlayback = factory.createPanel({id: 'rec_55555555555555555555555555555555'}, 'default');
  assert.ok(zeroPlayback && zeroPlayback.element);
  assert.strictEqual(await zeroPlayback.start({autoPlay: false}), 'hls-session-6');
  await flush();
  assert.strictEqual(zeroPlayback.position(), 0);
  assert.strictEqual(zeroPlayback.canResume(), true);
  const createCountBeforeZeroSeek = requests.filter(entry => !entry.body.operation).length;
  assert.strictEqual(await zeroPlayback.seekRelative(60), true);
  const zeroCreateRequests = requests.filter(entry => !entry.body.operation);
  assert.strictEqual(zeroCreateRequests.length, createCountBeforeZeroSeek + 1);
  assert.strictEqual(
    zeroCreateRequests.at(-1).body.startPositionSeconds,
    60,
    'positive restart-seek from local position 0 must preserve resume capability'
  );
  assert.strictEqual(zeroPlayback.position(), 60);

  console.log('phase65d2 HLS fallback restart-seek controls and focus ownership ok');
}()).catch(error => {
  console.error(error);
  process.exitCode = 1;
});
