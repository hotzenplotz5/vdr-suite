'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const source = fs.readFileSync(
  path.join(__dirname, '..', 'api', 'continue-watching-sync.js'),
  'utf8'
);

assert(source.includes('waitForResumeReady'));
assert(source.includes('owner.canResume() === true'));
assert(source.includes('return waitForResumeReady(owner);'));
assert(!source.includes('RESUME_READY_POLL_MS'));
assert(!source.includes('recordingPlaybackStatus'), 'Continue Watching must not create a second index-status poll');

const scheduled = [];
let assignedPlayback = {};
function setTimeoutFake(callback, delay) {
  scheduled.push({callback, delay});
  return scheduled.length;
}

const window = {
  window: null,
  console,
  Date,
  setTimeout: setTimeoutFake,
  clearTimeout(id) { scheduled[id - 1].cancelled = true; },
  fetch: async () => ({ok: true}),
  VdrSuiteBrowserSession: {csrfHeaders() { return {}; }}
};
window.window = window;
Object.defineProperty(window, 'VdrSuiteRecordings2Playback', {
  configurable: true,
  enumerable: true,
  get() { return assignedPlayback; },
  set(value) { assignedPlayback = value; }
});

const context = vm.createContext({
  window,
  console,
  Date,
  Promise,
  Object,
  String,
  Number,
  Boolean,
  Math,
  Error,
  setTimeout: setTimeoutFake,
  clearTimeout() {}
});
vm.runInContext(source, context, {filename: 'continue-watching-sync.js'});

const api = window.VdrSuiteContinueWatchingSync;
assert(api && api.__test && typeof api.__test.startAtAbsolute === 'function');

function flush(count = 8) {
  let promise = Promise.resolve();
  for (let index = 0; index < count; index += 1) promise = promise.then(() => Promise.resolve());
  return promise;
}

(async function () {
  const calls = [];
  let resumeReady = false;
  let resolveSeek = null, listener = null, unsubscribed = 0;
  const fastOwner = {
    start(options) {
      calls.push('start:' + (options && options.autoPlay === false ? 'paused' : 'autoplay'));
      return Promise.resolve('fast-session');
    },
    canResume() {
      calls.push('canResume:' + String(resumeReady));
      return resumeReady;
    },
    state() { return 'playing'; },
    subscribe(callback) {
      listener = callback;
      callback({state: 'playing', sessionId: 'fast-session'});
      return () => { listener = null; unsubscribed += 1; };
    },
    seekAbsolute(position) {
      calls.push('seek:' + position);
      return new Promise(function (resolve) { resolveSeek = resolve; });
    },
    play() {
      calls.push('play');
      return Promise.resolve(true);
    }
  };

  const resume = api.__test.startAtAbsolute(fastOwner, 82);
  await flush();
  assert.strictEqual(calls[0], 'start:paused',
    'Continue Watching must not autoplay progressive playback at zero before seeking');
  assert.strictEqual(calls.includes('seek:82'), false, 'seek must not run before canonical resume truth is ready');
  assert.strictEqual(scheduled.length, 1, 'only a terminal deadline, not a local readiness polling timer');
  assert.strictEqual(scheduled[0].delay, 30000);
  assert.strictEqual(typeof listener, 'function');
  const before = calls.length;
  await flush();
  assert.strictEqual(calls.length, before, 'idle waiting does not inspect capability repeatedly');

  resumeReady = true;
  listener({state: 'playing', sessionId: 'fast-session'});
  await flush();
  assert.strictEqual(calls.includes('seek:82'), true,
    'seek must run after the canonical owner reports resume readiness');
  assert.ok(calls.indexOf('seek:82') > calls.indexOf('canResume:true'));
  assert.strictEqual(calls.includes('play'), false,
    'no first frame can play while the absolute resume seek is pending');
  assert.strictEqual(typeof resolveSeek, 'function');
  assert.strictEqual(unsubscribed, 1);
  assert.strictEqual(scheduled[0].cancelled, true);
  resolveSeek(true);
  await resume;
  assert.ok(calls.indexOf('play') > calls.indexOf('seek:82'),
    'the canonical player may play only after its absolute seek succeeds');

  const hlsCalls = [];
  await api.__test.startAtAbsolute({
    startAtAbsolute(position) {
      hlsCalls.push(position);
      return Promise.resolve('hls-session');
    }
  }, 82);
  assert.deepStrictEqual(hlsCalls, [82], 'HLS keeps its canonical server-side absolute-start path');

  await assert.rejects(
    api.__test.startAtAbsolute({
      start() { return Promise.resolve('stopped-session'); },
      canResume() { return false; },
      state() { return 'stopped'; },
      seekAbsolute() { throw new Error('must not seek'); },
      play() { throw new Error('must not play'); }
    }, 82),
    /stopped before resume became ready/
  );

  let terminalListener, terminalState = 'playing', terminalUnsubscribed = false;
  const waitingOwner = {
    canResume: () => false, state: () => terminalState,
    subscribe(callback) { terminalListener = callback; callback({state: terminalState}); return () => { terminalUnsubscribed = true; }; }
  };
  const stopped = api.__test.waitForResumeReady(waitingOwner);
  terminalState = 'stopped';
  terminalListener({state: 'stopped'});
  await assert.rejects(stopped, /stopped before resume became ready/);
  assert.strictEqual(terminalUnsubscribed, true);
  assert.strictEqual(scheduled[1].cancelled, true);
  terminalState = 'playing'; terminalUnsubscribed = false;
  const timeout = api.__test.waitForResumeReady(waitingOwner);
  scheduled[2].callback();
  await assert.rejects(timeout, /did not become ready in time/);
  assert.strictEqual(terminalUnsubscribed, true);

  console.log('phase66 Continue Watching waits for canonical fast-owner resume readiness');
}()).catch(error => {
  console.error(error);
  process.exitCode = 1;
});