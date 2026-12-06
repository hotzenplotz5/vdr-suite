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
console.log('test_media_transcode_settings_runtime passed');
