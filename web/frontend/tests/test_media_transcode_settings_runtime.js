'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const sourcePath = path.resolve(
  __dirname,
  '..',
  'settings-media-transcode.js'
);
const source = fs.readFileSync(sourcePath, 'utf8');
const settingsBootstrapPath = path.resolve(
  __dirname,
  '..',
  'settings-series-artwork.js'
);
const settingsBootstrapSource = fs.readFileSync(settingsBootstrapPath, 'utf8');

new vm.Script(source, {filename: sourcePath});
new vm.Script(settingsBootstrapSource, {filename: settingsBootstrapPath});

assert.ok(source.includes("'/settings/media-transcode'"));
assert.ok(source.includes("['deployment'"));
assert.ok(source.includes("['auto'"));
assert.ok(source.includes("['software'"));
assert.ok(source.includes("['vaapi'"));
assert.ok(source.includes('clearManagedOverride = true'));
assert.ok(source.includes('payload.videoEncoderMode = selected'));
assert.ok(source.includes('VdrSuiteBrowserSession'));
assert.ok(source.includes('csrfHeaders()'));
assert.ok(source.includes('Running sessions keep their encoder'));
assert.ok(source.includes('no silent software fallback'));
assert.ok(source.includes('minimumRealtimeThreshold'));
assert.ok(source.includes('softwareCalibrated'));
assert.ok(source.includes('vaapi.suitable'));
assert.ok(!source.includes('/dev/dri/'));
assert.ok(!source.includes('ffmpegArguments'));
assert.ok(!source.includes('VDR_SUITE_MEDIA_VAAPI_DEVICE'));

assert.ok(settingsBootstrapSource.includes('/frontend/settings-media-transcode.js'));
assert.ok(settingsBootstrapSource.includes('VdrSuiteMediaTranscodeSettings'));
assert.ok(settingsBootstrapSource.includes('loadMediaTranscodeSettingsRuntime()'));

const document = {
  readyState: 'loading',
  documentElement: {lang: 'de'},
  listeners: {},
  addEventListener(name, listener) {
    this.listeners[name] = listener;
  }
};
const window = {};
vm.runInNewContext(source, {
  Boolean,
  Date,
  Error,
  JSON,
  MutationObserver: function () {},
  Number,
  Object,
  Promise,
  String,
  document,
  fetch() {
    return Promise.reject(new Error('not used'));
  },
  window
}, {filename: sourcePath});

assert.ok(window.VdrSuiteMediaTranscodeSettings);
assert.strictEqual(typeof window.VdrSuiteMediaTranscodeSettings.start, 'function');
assert.strictEqual(typeof window.VdrSuiteMediaTranscodeSettings.mount, 'function');
assert.strictEqual(typeof document.listeners.DOMContentLoaded, 'function');

// Validate the actual UI decision helper for MLD calibration outcomes.
const guidanceStart = source.indexOf('function autoCalibrationGuidance(');
const guidanceEnd = source.indexOf('function liveCalibrationRows(', guidanceStart);
assert(guidanceStart >= 0 && guidanceEnd > guidanceStart);
const guidance = new Function('text',
  source.slice(guidanceStart, guidanceEnd) + '\nreturn autoCalibrationGuidance;')(
    function(de) {return de;});
assert(guidance({effectiveMode:'auto',calibration:{profilePresent:false}})
  .includes('vdr-suite-media-calibrate'));
assert(guidance({effectiveMode:'auto',
  calibration:{profilePresent:true,profileValid:false}})
  .includes('Versionen 3 und 4'));
assert(guidance({effectiveMode:'auto', calibration:{
  profilePresent:true,profileValid:true,softwareSuitable:false},vaapi:{suitable:false}})
  .includes('Video-Workload'));
assert(guidance({effectiveMode:'auto', calibration:{
  profilePresent:true,profileValid:true,softwareSuitable:true},vaapi:{suitable:false}})
  .includes('Live-TV'));
assert(guidance({effectiveMode:'software'}).includes('x264'));
assert.strictEqual(guidance({effectiveMode:'vaapi'}), '');
assert(source.includes('data-media-transcode-guidance'));

const rowsStart = source.indexOf('function liveCalibrationRows(');
const rowsEnd = source.indexOf('function renderLiveCalibration(', rowsStart);
assert(rowsStart >= 0 && rowsEnd > rowsStart);
const liveRows = new Function('text',
  source.slice(rowsStart, rowsEnd) + '\nreturn liveCalibrationRows;')(
    function(de) {return de;});
assert.strictEqual(liveRows({}).length, 0);
const samples = [
  {key:'live-native.h264.720x576.main.30.50-1.vaapi',speed:13.3},
  {key:'live-native.h264.704x576.main.30.25-1.vaapi',speed:1.1},
  {key:'invalid',speed:NaN}
];
const rows = liveRows({liveVaapiSamples:samples,minimumRealtimeThreshold:1.25,vaapi:{available:true}});
assert.strictEqual(rows.length, 2);
assert.strictEqual(rows[0].value, '13.300× · Echtzeitfähig');
assert.strictEqual(rows[1].value, '1.100× · Unter Echtzeit-Schwelle');
assert(liveRows({liveVaapiSamples:samples,minimumRealtimeThreshold:1.25,
  vaapi:{available:false}})[0].value.includes('Hardware nicht verfügbar'));
assert(source.includes('data-media-transcode-live-samples'));

const statusStart = source.indexOf('function calibratorStatusText(');
const statusEnd = source.indexOf('function renderLiveCalibration(', statusStart);
assert(statusStart >= 0 && statusEnd > statusStart);
const toolStatus = new Function('text',
  source.slice(statusStart, statusEnd) + '\nreturn calibratorStatusText;')(
    function(de) {return de;});
assert(toolStatus('ready').includes('Kompatibles Werkzeug'));
assert(toolStatus('missing').includes('fehlt'));
assert(toolStatus('incompatible').includes('veraltet'));
assert(toolStatus(undefined).includes('unbekannt'));
const lifecycleStart = source.indexOf('function calibrationRunning(');
const lifecycleEnd = source.indexOf('function bindCalibration(', lifecycleStart);
const lifecycle = new Function('text',
  source.slice(lifecycleStart, lifecycleEnd) + '\nreturn {calibrationRunning,calibrationStateText};')(de => de);
assert(lifecycle.calibrationRunning('dispatching'));
assert(lifecycle.calibrationStateText({operationId:'op_1',state:'dispatching',completedFixtures:2,totalFixtures:6}).includes('2/6'));
assert(lifecycle.calibrationRunning('executed_unverified'));
assert(!lifecycle.calibrationRunning('succeeded'));
assert(lifecycle.calibrationStateText({operationId:'op_1',state:'succeeded',candidateAvailable:true,
  liveStatus:'partial'}).includes('Teilweise'));
assert(source.includes('createClientOperationUpdateSource(nextId)'));
assert(source.includes("events.addEventListener('hello', read)"));
assert(source.includes("events.addEventListener('resync', read)"));
assert(source.includes("'Idempotency-Key': key"));
assert(source.includes('previewOperationId: previewId'));
assert(source.includes('data-media-transcode-apply'));
assert(lifecycle.calibrationStateText({operationId:'op_1',state:'succeeded',
  candidateAvailable:true,profileActive:true}).includes('ist aktiv'));
assert(!source.includes('setInterval('));
// Exercise the real card controller with a minimal DOM and the shared
// Operation SSE interface. No timers drive production status updates.
async function exerciseCalibrationCard() {
  class Node {
    constructor(tag, attrs, content) {
      this.tag = tag; this.attrs = attrs || {}; this.children = [];
      this.listeners = {}; this.value = content || ''; this.disabled = false;
    }
    appendChild(child) { child.parent = this; this.children.push(child); return child; }
    set textContent(value) { this.value = value; this.children = []; }
    get textContent() { return this.value; }
    addEventListener(name, callback) { this.listeners[name] = callback; }
    remove() { if (this.parent) this.parent.children = this.parent.children.filter(x => x !== this); }
    find(predicate) {
      if (predicate(this)) return this;
      for (const child of this.children) {
        const result = child.find(predicate);
        if (result) return result;
      }
    }
  }
  class Events {
    constructor(id) { this.id = id; this.handlers = {}; this.closed = false; }
    addEventListener(name, callback) { this.handlers[name] = callback; }
    close() { this.closed = true; }
    emit(name, data) { if (this.handlers[name]) this.handlers[name]({data:JSON.stringify(data)}); }
  }
  const sources = [], requests = [];
  let activeReads = 0, ids = 0;
  let remote = {operationId:'',state:'',candidateAvailable:false};
  const op = 'op_' + 'a'.repeat(32);
  const api = {
    createClientOperationUpdateSource(id) {
      const events = new Events(id); sources.push(events); return events;
    }
  };
  const host = {VdrSuiteClientApi:api, crypto:{randomUUID:()=> 'key-' + (++ids)}};
  const fetcher = (url, options) => {
    requests.push({url, options});
    if (options.method === 'POST') {
      const body = JSON.parse(options.body);
      if (body.previewOperationId) {
        assert.strictEqual(body.previewOperationId, op);
        remote = Object.assign({}, remote, {profileActive:true});
      } else {
        remote = {operationId:op,state:'accepted',candidateAvailable:false};
      }
    }
    return Promise.resolve(Object.assign({}, remote));
  };
  const begin = source.indexOf('function calibrationRunning(');
  const end = source.indexOf('function settingsMount(', begin);
  const bind = new Function('text','element','apiPath','global','fetch','parseResponse',
    'csrfHeaders','liveCalibrationRows','requestSettings','applySnapshot',
    source.slice(begin,end) + '\nreturn bindCalibration;')(
    de=>de, (tag,attrs,content)=>new Node(tag,attrs,content),
    id=>'/api/backends/'+id+'/settings/media-transcode', host, fetcher, x=>x,
    ()=>({'X-CSRF-Token':'test-csrf'}), ()=>[],
    ()=>{++activeReads; return Promise.resolve({});}, ()=>{});
  const drain = () => new Promise(resolve => setImmediate(resolve));
  const card = new Node('article');
  let dispose = bind(card,'backend-a');
  await drain();
  const button = label => card.find(n => n.tag === 'button' && n.textContent === label);
  const status = () => card.find(n => n.attrs.role === 'status').textContent;
  button('Kalibrierung starten').listeners.click();
  await drain();
  assert.strictEqual(requests.filter(r=>r.options.method==='POST').length,1);
  const post = requests.find(r=>r.options.method==='POST').options;
  assert.strictEqual(post.headers['X-CSRF-Token'],'test-csrf');
  assert.strictEqual(post.headers['Idempotency-Key'],'key-1');
  assert.strictEqual(sources.length,1);
  remote = {operationId:op,state:'dispatching',completedFixtures:2,totalFixtures:6};
  sources[0].emit('operation',{operationId:op});
  await drain();
  assert(status().includes('2/6'));
  const count = requests.length;
  sources[0].onerror();
  await drain();
  assert.strictEqual(requests.length,count);
  remote.completedFixtures = 3;
  sources[0].emit('hello',{});
  await drain();
  assert(status().includes('3/6'));
  dispose();
  assert(sources[0].closed);
  remote = {operationId:op,state:'succeeded',candidateAvailable:true,
    liveStatus:'complete',profileActive:false};
  dispose = bind(card,'backend-a');
  await drain();
  assert.strictEqual(requests.filter(r=>r.options.method==='POST').length,1);
  assert(button('Profil übernehmen'));
  button('Profil übernehmen').listeners.click();
  await drain();
  assert(status().includes('ist aktiv'));
  assert.strictEqual(activeReads,1);
  assert.strictEqual(requests.filter(r=>r.options.method==='POST').length,2);
  assert(!button('Profil übernehmen'));
  dispose();
}
exerciseCalibrationCard().then(() => {
  console.log('test_media_transcode_settings_runtime passed');
}).catch(error => { console.error(error); process.exitCode = 1; });
