'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const frontendRoot = path.join(__dirname, '..');
const source = fs.readFileSync(path.join(frontendRoot, 'home-recently-watched.js'), 'utf8');

const requests = [];
const observers = [];
let selectedModule = 'recordings2';

const overviewTab = {
  dataset: {module: 'overview'},
  classList: {
    contains(name) {
      return name === 'active' && selectedModule === 'overview';
    }
  }
};

const moduleNav = {};
class Element {
  constructor(tagName) {
    this.tagName = tagName.toUpperCase();
    this.className = '';
    this.children = [];
    this.dataset = {};
    this.attributes = {};
    this.listeners = {};
    this.textContent = '';
    this.scrollLeft = 0;
    this.parentNode = null;
  }
  get lastElementChild() { return this.children.at(-1) || null; }
  appendChild(node) {
    node.remove();
    node.parentNode = this;
    this.children.push(node);
    return node;
  }
  insertBefore(node, before) {
    node.remove();
    node.parentNode = this;
    this.children.splice(this.children.indexOf(before), 0, node);
    return node;
  }
  remove() {
    if (!this.parentNode) return;
    this.parentNode.children = this.parentNode.children.filter(child => child !== this);
    this.parentNode = null;
  }
  setAttribute(name, value) { this.attributes[name] = value; }
  addEventListener(name, callback) { this.listeners[name] = callback; }
  querySelector(selector) {
    return selector === '[data-home-recently-watched]'
      ? this.children.find(node => node.attributes['data-home-recently-watched']) || null : null;
  }
}
const additionalSections = new Element('div');
let items = [];
let sessionChanged;
let authenticated = true;
const opened = [];

class FakeMutationObserver {
  constructor(callback) {
    this.callback = callback;
    this.target = null;
    this.options = null;
    observers.push(this);
  }

  observe(target, options) {
    this.target = target;
    this.options = options;
  }

  disconnect() {}
}

const document = {
  readyState: 'loading',
  createElement: tag => new Element(tag),
  addEventListener() {},
  querySelector(selector) {
    if (selector === '#module-nav') return moduleNav;
    if (selector === '[data-home-zone="additional-sections"]') return additionalSections;
    return null;
  }
};

const window = {
  document,
  MutationObserver: FakeMutationObserver,
  setTimeout(callback) {
    callback();
    return 1;
  },
  clearTimeout() {},
  fetch: async (requestPath, options) => {
    requests.push({path: requestPath, options});
    return {ok: true, json: async () => ({items: items.slice()})};
  },
  VdrSuitePlatform: {
    getSelectedModule() { return selectedModule; },
    getSelectedBackendId() { return 'default'; }
  },
  selectModule(name) { selectedModule = name; },
  VdrSuiteRecordings2: {openRecording(recording) { opened.push(recording); }},
  VdrSuiteBrowserSession: {
    isAuthenticated() { return authenticated; },
    subscribe(callback) { sessionChanged = callback; },
    csrfHeaders() { return {'X-VDR-Suite-CSRF': 'phase66-history-navigation'}; }
  }
};
window.window = window;

const context = {
  window,
  document,
  fetch: window.fetch,
  console,
  setTimeout: window.setTimeout,
  clearTimeout: window.clearTimeout,
  MutationObserver: FakeMutationObserver
};

vm.createContext(context);
vm.runInContext(source, context);

const history = window.VdrSuiteHomeRecentlyWatched;
assert(history && history._test);
assert.strictEqual(typeof history._test.installModuleObserver, 'function');

history._test.installModuleObserver();

const moduleObserver = observers.find(observer => observer.target === moduleNav);
assert(moduleObserver, 'History must observe the canonical module navigation state');
assert.strictEqual(moduleObserver.options.attributes, true);
assert.strictEqual(moduleObserver.options.subtree, true);
assert.deepStrictEqual(Array.from(moduleObserver.options.attributeFilter), ['class']);

requests.length = 0;
selectedModule = 'overview';
moduleObserver.callback([{target: overviewTab, attributeName: 'class'}]);

assert.strictEqual(requests.length, 1,
  'Programmatic return to the canonical Home module must refresh Recently Watched');
assert.strictEqual(requests[0].path, '/api/v1/browser/recording-playback-sessions/activity');
assert.strictEqual(requests[0].options.credentials, 'same-origin');
assert.strictEqual(requests[0].options.headers['X-VDR-Suite-CSRF'], 'phase66-history-navigation');
assert.deepStrictEqual(JSON.parse(requests[0].options.body), {
  operation: 'list',
  backendId: 'default'
});

requests.length = 0;
selectedModule = 'recordings2';
moduleObserver.callback([{target: overviewTab, attributeName: 'class'}]);
assert.strictEqual(requests.length, 0,
  'Leaving Home must not trigger a Recently Watched refresh');

(async function () {
  await new Promise(resolve => setImmediate(resolve));
  history.install();
  selectedModule = 'overview';
  const item = (id, position, title = id, poster = '/poster-' + id) => ({
    backendId: 'default', recordingId: id, title, posterUrl: poster,
    positionKnown: true, positionSeconds: position, resumeRelevanceKnown: true, resumeRelevant: true,
    recording: {id, backendId: 'default', title}
  });
  items = [item('one', 42), item('two', 80)];
  await history.refresh();
  const section = additionalSections.querySelector('[data-home-recently-watched]');
  const rail = section.children[1];
  const first = rail.children[0], second = rail.children[1];
  const artwork = first.children[0], image = artwork.children[0];
  rail.scrollLeft = 123;
  items = [item('two', 82), item('one', 100, 'New title')];
  await history.refresh();
  assert.strictEqual(rail.children[0], second);
  assert.strictEqual(rail.children[1], first);
  assert.strictEqual(first.children[0], artwork);
  assert.strictEqual(artwork.children[0], image);
  assert.strictEqual(image.alt, 'Poster zu New title');
  assert.strictEqual(rail.scrollLeft, 123);
  assert.strictEqual(first.__vdrSuiteHistoryView.activity.textContent, 'Fortsetzbar · 1:40');
  items = [item('one', 100, 'New title', '/new-poster')];
  await history.refresh();
  assert.strictEqual(rail.children[0], first);
  assert.notStrictEqual(first.children[0], artwork);
  assert.strictEqual(first.children[0].children[0].src, '/new-poster');
  assert.strictEqual(rail.children.length, 1);
  first.children[0].children[0].listeners.error();
  await history.refresh();
  assert.strictEqual(rail.children[0], first);
  assert.strictEqual(first.children[0].children[0].src, '/new-poster', 'failed covers retry without replacing the card');
  first.listeners.click();
  await new Promise(resolve => setImmediate(resolve));
  assert.strictEqual(opened[0].title, 'New title', 'card opens latest canonical item');
  authenticated = false;
  sessionChanged({authenticated: false});
  assert.strictEqual(additionalSections.querySelector('[data-home-recently-watched]'), null);
  console.log('phase66 recently watched canonical Home lifecycle refresh and card reuse ok');
}()).catch(error => { console.error(error); process.exitCode = 1; });
