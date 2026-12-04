'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const source = fs.readFileSync(
  path.resolve(__dirname, '..', 'epg-searchtimer-actions.js'),
  'utf8'
);

const hookSource = fs.readFileSync(
  path.resolve(__dirname, '..', 'epg-metadata-detail-hook.js'), 'utf8'
);
const scheduled = [];
const readyListeners = [];
let enhanced = 0;
const document = {
  readyState: 'loading',
  documentElement: {dataset: {}},
  head: {
    children: [],
    appendChild(element) {
      this.children.push(element);
    }
  },
  getElementById(id) {
    return this.head.children.find(element => element.id === id) || null;
  },
  createElement() {
    return {
      id: '',
      dataset: {},
      style: {},
      classList: {add() {}},
      appendChild() {},
      setAttribute() {},
      addEventListener() {},
      querySelector() { return null; },
      querySelectorAll() { return []; }
    };
  },
  querySelector() { return null; },
  addEventListener(name, callback, options) {
    if (name === 'DOMContentLoaded') {
      assert.strictEqual(options.once, true);
      readyListeners.push(callback);
    }
  }
};
const window = {
  VdrSuiteEpgMetadataDetail: {enhance(detail) { enhanced += 1; detail.metadata = true; }},
  VdrSuitePlatform: {
    getSelectedBackendId() {
      return 'default';
    }
  },
  VdrSuiteClientApi: null,
  setTimeout(callback) {
    scheduled.push(callback);
    return scheduled.length;
  },
  alert() {}
};

const context = vm.createContext({
  Array,
  Boolean,
  Date,
  Error,
  Event: function Event() {},
  Map,
  Math,
  Number,
  Object,
  Promise,
  Set,
  String,
  console,
  document,
  window
});

vm.runInContext(source, context, {filename: 'epg-searchtimer-actions.js'});
assert.ok(window.VdrSuiteEpgSearchTimerActions);
assert.strictEqual(window.VdrSuiteEpgSearchTimerActions.timelineEnhancementsReady(), false);
vm.runInContext(hookSource, context, {filename: 'epg-metadata-detail-hook.js'});
assert.strictEqual(window.VdrSuiteEpgMetadataDetailHook.installed(), false);
assert.strictEqual(scheduled.length, 0);
assert.strictEqual(readyListeners.length, 2);

vm.runInContext(`
  let epgChannelOffset = 0;
  let selectedEpgDetail = null;
  const EPG_VISIBLE_CHANNEL_LIMIT = 15;
  const detailDataElement = document.createElement('section');
  function visibleEpgChannelsFromData(data) { return data.channels || []; }
  function createEpgEventDetailCard() { return document.createElement('article'); }
  function renderEpgTimeView() {}
  function loadEpgTimeline() {}
`, context);

document.readyState = 'interactive';
readyListeners.splice(0).forEach(listener => listener());
assert.strictEqual(window.VdrSuiteEpgMetadataDetailHook.installed(), true);
assert.strictEqual(document.documentElement.dataset.epgMetadataDetailHook, 'true');
const detail = vm.runInContext('createEpgEventDetailCard({}, {})', context);
assert.strictEqual(detail.metadata, true);
assert.strictEqual(enhanced, 1);
assert.strictEqual(window.VdrSuiteEpgSearchTimerActions.timelineEnhancementsReady(), true);
assert.strictEqual(document.documentElement.dataset.epgTimelineEnhancements, 'true');
assert.strictEqual(document.documentElement.dataset.epgVerticalQuarterScale, undefined);
assert.strictEqual(scheduled.length, 0);

console.log('test_epg_timeline_deferred_install passed');
