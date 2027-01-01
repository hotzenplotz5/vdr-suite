'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const frontendRoot = path.join(__dirname, '..');
const indexSource = fs.readFileSync(path.join(frontendRoot, 'index.html'), 'utf8');
const appSource = fs.readFileSync(path.join(frontendRoot, 'app.js'), 'utf8');
const discoverySource = fs.readFileSync(path.join(frontendRoot, 'home-recording-discovery.js'), 'utf8');

function occurrences(source, needle) {
  return source.split(needle).length - 1;
}

// Slice 1 must extend the installed browser composition root, not create a
// parallel Home application or a second navigation/state owner.
assert(indexSource.includes('<body class="media-app-shell vss-auth-required">'));
assert(indexSource.includes('body.vss-auth-required > main'));
assert.strictEqual(occurrences(indexSource, 'id="module-nav"'), 1);
assert.strictEqual(occurrences(indexSource, 'id="detail-data"'), 1);
assert(indexSource.includes('data-brand-module="overview"'));
assert(indexSource.includes('data-brand-module="channels2"'));
assert(indexSource.includes('data-brand-module="recordings2"'));
assert(indexSource.includes('data-brand-module="search"'));
assert(indexSource.includes('data-brand-module="settings"'));
assert(indexSource.includes('class="module-tab active" data-module="overview"'));

// The semantic Home zones are static composition only. Later Phase-66 media
// semantics must not be fabricated in Slice 1.
assert(indexSource.includes('data-home-zone="hero"'));
assert(indexSource.includes('data-home-zone="primary-rail"'));
assert(indexSource.includes('data-home-zone="additional-sections"'));
assert(indexSource.includes('class="media-home-only media-home-hero"'));
assert(indexSource.includes('class="media-home-only media-home-additional-sections"'));
assert(!indexSource.includes('<video'));
assert(!indexSource.includes('<audio'));
assert(!indexSource.includes('continue-watching'));
assert(!indexSource.includes('MediaSession'));
assert(!indexSource.includes('startPositionSeconds'));

// Production app.js remains the sole view/navigation state owner.
assert(appSource.includes("let selectedModule = 'overview';"));
assert(appSource.includes('function selectModule(moduleName)'));
assert(appSource.includes("document.querySelectorAll('.module-tab').forEach(button =>"));
assert(appSource.includes("button.addEventListener('click', () => {"));
assert(appSource.includes("const moduleName = button.dataset.module;"));
assert(appSource.includes("if (moduleName === 'overview' && typeof window.scrollTo === 'function')"));
assert(appSource.includes("window.scrollTo({ top: 0, left: 0, behavior: 'auto' });"));
assert(!discoverySource.includes("target.closest('[data-brand-module=\"overview\"], .module-tab[data-module=\"overview\"], #backends')"),
  'Home clicks must not re-arm discovery after app.js scrolls to top');
assert(discoverySource.includes("target.closest('#backends')"),
  'backend selection may still schedule Home discovery');
assert(appSource.includes("document.querySelectorAll('[data-brand-module]').forEach(button =>"));
assert(appSource.includes('selectModule(moduleName);'));
assert(appSource.includes("button.classList.toggle('active', button.dataset.module === moduleName);"));
assert(appSource.includes("if (selectedModule === 'overview')"));
assert(appSource.includes('renderSnapshotMetrics(data);'));
// Execute the production metric owner: unknown data is pending, not zero.
const metricsStart = appSource.indexOf('function renderSnapshotMetrics(data)');
const metricsEnd = appSource.indexOf('let renderChannelList', metricsStart);
assert(metricsStart >= 0 && metricsEnd > metricsStart);
const metrics = [];
const metricContext = vm.createContext({
  detailDataElement: {
    replaceChildren() { metrics.length = 0; },
    appendChild(metric) { metrics.push(metric); }
  },
  createMetric(label, value) { return {label, value}; },
  valueOrZero(value) { return Number.isFinite(Number(value)) ? Number(value) : 0; },
  Date: class extends Date { constructor() { super(2026,10,27,13,16,0); } }
});
function checkMetrics(data, expected) {
  metricContext.input = data;
  vm.runInContext(appSource.slice(metricsStart, metricsEnd) +
    '\nrenderSnapshotMetrics(input);', metricContext);
  assert.deepStrictEqual(metrics.map(metric => [metric.label, metric.value]), expected);
  assert.strictEqual(metrics[1].id, 'home-recording-count');
  assert.strictEqual(metrics[4].id, 'home-local-clock');
}
const clockMetric = ['27.11.2026', '13:16'];
checkMetrics(null, [['Freier Aufnahmespeicher', '…'], ['Aufnahmen', '…'],
  ['Kanäle', '…'], ['Timer', '…'], clockMetric]);
checkMetrics({snapshotAvailable: true, channelCount: 42, eventCount: 100,
  timerCount: 3, recordingCountPending: true, diskFreeMb:1572864},
  [['Freier Aufnahmespeicher', '1,5 TiB'], ['Aufnahmen', '…'],
  ['Kanäle', 42], ['Timer', 3], clockMetric]);
checkMetrics({snapshotAvailable: true, channelCount: 42, eventCount: 100,
  timerCount: 3, recordingCount: 0, diskFreeMb:0},
  [['Freier Aufnahmespeicher', '0 GiB'], ['Aufnahmen', 0],
  ['Kanäle', 42], ['Timer', 3], clockMetric]);
checkMetrics({snapshotAvailable: true, channelCount: 42, timerCount: 3,
  recordingCount: 0, recordingCountUnavailable: true, diskFreeMb:0},
  [['Freier Aufnahmespeicher', '0 GiB'], ['Aufnahmen', '–'],
  ['Kanäle', 42], ['Timer', 3], clockMetric]);
checkMetrics({channelCount: 42, timerCount: 3, recordingCount: 9},
  [['Freier Aufnahmespeicher', '–'], ['Aufnahmen', 9], ['Kanäle', 42], ['Timer', 3], clockMetric]);

// Home composition is driven only by that existing UI state. The primary
// content shell reuses real snapshot data as a horizontal rail rather than
// inventing Continue Watching, preview or demo media data.
assert(indexSource.includes('#detail:has(.module-tab.active[data-module="overview"])'));
assert(indexSource.includes('#detail:has(.module-tab.active[data-module="overview"]) #detail-data'));
assert(indexSource.includes('overflow-x: auto;'));
assert(indexSource.includes('scroll-snap-type: x proximity;'));

// Responsive recomposition: distinct desktop/tablet/mobile/landscape geometry,
// touch-sized controls, no page-wide horizontal scrolling, and reduced motion.
assert(indexSource.includes('@media (min-width: 72.01rem)'));
assert(indexSource.includes('@media (min-width: 46.01rem) and (max-width: 72rem)'));
assert(indexSource.includes('@media (max-width: 46rem)'));
assert(indexSource.includes('@media (max-height: 34rem) and (min-width: 40rem) and (max-width: 64rem)'));
assert(indexSource.includes('@media (prefers-reduced-motion: reduce)'));
assert(indexSource.includes('overflow-x: hidden;'));
assert(indexSource.includes('min-height: 2.75rem;'));
assert(indexSource.includes('min-width: min(78vw, 19rem);'));

// Composition-root regression: build the navigation nodes from the production
// index markup, then execute the exact selectModule() and event-wiring source
// from production app.js. This proves a user-style click/keyboard action reaches
// the canonical production navigation owner and mutates the real module state.
function classList(initial) {
  const values = new Set(String(initial || '').split(/\s+/).filter(Boolean));
  return {
    contains(name) { return values.has(name); },
    add(name) { values.add(name); },
    remove(name) { values.delete(name); },
    toggle(name, enabled) {
      if (enabled === undefined) {
        enabled = !values.has(name);
      }
      if (enabled) values.add(name); else values.delete(name);
      return enabled;
    }
  };
}

function productionNodes(source, tag, attribute) {
  const expression = new RegExp(`<${tag}[^>]*class="([^"]*)"[^>]*${attribute}="([^"]+)"[^>]*>`, 'g');
  const nodes = [];
  let match;
  while ((match = expression.exec(source)) !== null) {
    const listeners = Object.create(null);
    nodes.push({
      hidden: /\shidden(?:\s|>)/.test(match[0]),
      disabled: /\sdisabled(?:\s|>)/.test(match[0]),
      dataset: {[attribute.replace('data-', '').replace(/-([a-z])/g, (_, c) => c.toUpperCase())]: match[2]},
      classList: classList(match[1]),
      addEventListener(type, listener) {
        (listeners[type] ||= []).push(listener);
      },
      dispatch(type, event = {}) {
        (listeners[type] || []).forEach(listener => listener(Object.assign({preventDefault() {}}, event)));
      }
    });
  }
  return nodes;
}

const moduleTabs = productionNodes(indexSource, 'button', 'data-module');
const brandButtons = productionNodes(indexSource, 'article', 'data-brand-module');
assert(moduleTabs.length >= 8);
assert.deepStrictEqual(moduleTabs.slice(1,6).map(node => node.dataset.module),
  ['channels2', 'iptv', 'recordings2', 'media-import', 'online-videothek'],
  'IPTV Live follows channels; Online-Videothek follows local Media Tools');
assert.deepStrictEqual(moduleTabs.slice(-3).map(node => node.dataset.module),
  ['searchtimers', 'music', 'image-gallery']);
assert(indexSource.includes('data-module="online-videothek" data-i18n="module.onlineVideothek" hidden disabled'));
assert(indexSource.includes('data-module="iptv" hidden disabled'),
  'the optional IPTV tab must start hidden and disabled until discovery');
assert(indexSource.includes('data-module="music" data-i18n="module.music" hidden disabled'),
  'the optional Music tab must start hidden and disabled until discovery');
const additionalZone = indexSource.indexOf('<section class="media-home-only media-home-additional-sections" data-home-zone="additional-sections"');
const galleryZone = indexSource.indexOf('<section class="media-home-only media-home-discovery" data-home-zone="image-gallery"');
const musicZone = indexSource.indexOf('<section class="media-home-only media-home-discovery" data-home-zone="music"');
assert(additionalZone >= 0 && musicZone > additionalZone && galleryZone > musicZone,
  'Music and gallery rails follow the existing additional Home sections in that order');
assert(!moduleTabs.some(node=>node.dataset.module==='weather'),'Weather details use header/rail, not a tab');
assert(indexSource.indexOf('data-home-zone="weather" hidden')>galleryZone,'Weather follows gallery');
assert(/\[data-home-zone="weather"\]\s*\{\s*order:\s*130/.test(indexSource),'Weather follows all Home sections including metrics');
// Optional Image Gallery injects its own CSS after the shell has loaded.
// Compare the actual runtime order, not just the static sibling positions.
const gallerySource = fs.readFileSync(path.join(frontendRoot, 'modules/image-gallery.js'), 'utf8');
const continueSource = fs.readFileSync(path.join(frontendRoot, 'home-continue-watching.js'), 'utf8');
function homeOrder(source, zone) {
  const match=source.match(new RegExp('\\[data-home-zone="'+zone+'"\\]\\s*\\{\\s*order:\\s*(\\d+)'));
  assert(match, 'Missing Home order: '+zone);return Number(match[1]);
}
assert(homeOrder(indexSource,'music') < homeOrder(gallerySource,'image-gallery'));
assert.strictEqual(homeOrder(indexSource,'image-gallery'),homeOrder(gallerySource,'image-gallery'));
assert(homeOrder(continueSource,'additional-sections') < homeOrder(indexSource,'music'));
assert(homeOrder(gallerySource,'image-gallery') < homeOrder(continueSource,'primary-rail'));
assert(brandButtons.length >= 5);

const shortcutStart = appSource.indexOf('function renderMediaToolsHomeShortcut()');
const shortcutEnd = appSource.indexOf('function resetMediaImportVisibility(', shortcutStart);
assert(shortcutStart >= 0 && shortcutEnd > shortcutStart);
const selectStart = appSource.indexOf('function publishHomeResume(previousModule)');
const selectEnd = appSource.indexOf('\nfunction markSelected(', selectStart);
const bindingStart = appSource.indexOf("document.querySelectorAll('.module-tab').forEach(button =>", selectEnd);
const bindingEnd = appSource.indexOf('\nrefreshDetailButton.addEventListener(', bindingStart);
assert(selectStart >= 0 && selectEnd > selectStart);
assert(bindingStart >= 0 && bindingEnd > bindingStart);

let detailDataScrolls = 0;
let homeTopScrolls = 0;
const detailDataElement = {
  scrollIntoView() { detailDataScrolls += 1; }
};
let homeResumeEvents = 0;
let renderSelectedModuleCalls = 0;
let homeHevcCloseCalls = 0;
let iptvDisposeCalls = 0;
let iptvSettingsDisposeCalls = 0;
const document = {
  dispatchEvent(event) {
    if (event && event.type === 'vdr-suite:home-resume') homeResumeEvents += 1;
    return true;
  },
  // This navigation-only fixture has no mounted additional-sections zone.
  // Execute the real shortcut owner, including its no-host early return.
  querySelector() { return null; },
  querySelectorAll(selector) {
    if (selector === '.module-tab') return moduleTabs;
    if (selector === '[data-brand-module]') return brandButtons;
    return [];
  }
};
const context = {
  window: {
    VdrSuiteChannels2: null,
    scrollTo(options) {
      assert.strictEqual(options.top, 0);
      assert.strictEqual(options.left, 0);
      assert.strictEqual(options.behavior, 'auto');
      homeTopScrolls += 1;
    },
    CustomEvent: function CustomEvent(type, options) {
      this.type = type;
      this.detail = options && options.detail;
    }
  },
  document,
  detailDataElement,
  currentSnapshot: null,
  browserSessionFrontendActive: true,
  selectedBackend: {backendId: 'default'},
  selectedBackendId: 'default',
  selectedModule: 'overview',
  homeResumeBackendId: '',
  weatherOwner: null,
  iptvTab: moduleTabs.find(node => node.dataset.module === 'iptv'),
  disposeIptv() { iptvDisposeCalls += 1; },
  disposeIptvSettings() { iptvSettingsDisposeCalls += 1; },
  renderSelectedModule() { renderSelectedModuleCalls += 1; },
  closeHomeHevcStream() { homeHevcCloseCalls += 1; },
  // Media Import tab placement is covered by its own real-DOM composition
  // test. This isolated Phase-66 Home navigation fixture has no module-nav.
  placeMediaImportTab() {},
  placeImageGalleryTab() {},
  clearMusicHome() {},
  clearImageGalleryHome() {},
  renderMediaToolsHomeShortcut() {}
};
vm.createContext(context);
vm.runInContext(
  `var selectedModule = 'overview';\n${appSource.slice(shortcutStart, shortcutEnd)}\n${appSource.slice(selectStart, selectEnd)}\n${appSource.slice(bindingStart, bindingEnd)}`,
  context
);

function moduleTab(name) {
  return moduleTabs.find(node => node.dataset.module === name);
}
function brandButton(name) {
  return brandButtons.find(node => node.dataset.brandModule === name);
}

brandButton('recordings2').dispatch('click');
assert.strictEqual(renderSelectedModuleCalls, 1,
  'authenticated navigation must work before the backend snapshot arrives');
assert.strictEqual(homeHevcCloseCalls, 1,
  'leaving Home must stop the Home HEVC stream');
assert(moduleTab('recordings2').classList.contains('active'));
assert(!moduleTab('overview').classList.contains('active'));
assert.strictEqual(detailDataScrolls, 1);

brandButton('overview').dispatch('keydown', {key: 'Enter'});
assert(moduleTab('overview').classList.contains('active'));
assert(!moduleTab('recordings2').classList.contains('active'));
assert.strictEqual(homeResumeEvents, 1,
  'canonical Home navigation must publish exactly one Home-resume lifecycle event');
assert.strictEqual(homeTopScrolls, 1,
  'Home navigation must scroll to the top of Home');
assert.strictEqual(detailDataScrolls, 1,
  'Home navigation must not scroll the lower detail-data region into view');

const rendersBeforeBrandHomeReselect = renderSelectedModuleCalls;
brandButton('overview').dispatch('click');
assert.strictEqual(
  homeResumeEvents,
  1,
  'reselecting already-active Home must not publish another Home-resume lifecycle event'
);
assert.strictEqual(homeTopScrolls, 2,
  'reselecting Home must still return the user to the top');
assert.strictEqual(detailDataScrolls, 1,
  'reselecting Home must never jump to the lower Home detail-data region');
assert.strictEqual(
  renderSelectedModuleCalls,
  rendersBeforeBrandHomeReselect,
  'reselecting active Home from the brand launcher must not rebuild Home'
);

moduleTab('recordings2').dispatch('click');
assert(moduleTab('recordings2').classList.contains('active'));
moduleTab('overview').dispatch('click');
assert(moduleTab('overview').classList.contains('active'));
assert.strictEqual(homeTopScrolls, 3,
  'the visible Home module tab must return to the top too');
assert.strictEqual(detailDataScrolls, 1,
  'the visible Home module tab must never reveal lower detail-data');

const rendersBeforeModuleHomeReselect = renderSelectedModuleCalls;
moduleTab('overview').dispatch('click');
assert.strictEqual(homeTopScrolls, 4,
  'reselecting the visible Home tab must return to the top');
assert.strictEqual(
  renderSelectedModuleCalls,
  rendersBeforeModuleHomeReselect,
  'reselecting the visible Home tab must not rebuild Home before scrolling'
);

brandButton('settings').dispatch('keydown', {key: ' '});
assert(!moduleTab('overview').classList.contains('active'));
assert(moduleTabs.every(node => !node.classList.contains('active')));
// The optional tab starts unavailable, then is mounted by the real navigation
// owner after discovery; leaving it must release the IPTV and settings owners.
const rendersBeforeIptv = renderSelectedModuleCalls;
moduleTab('iptv').dispatch('click');
assert.strictEqual(renderSelectedModuleCalls, rendersBeforeIptv);
assert(!moduleTab('iptv').classList.contains('active'));
moduleTab('iptv').hidden = false;
moduleTab('iptv').disabled = false;
moduleTab('iptv').dispatch('click');
assert(moduleTab('iptv').classList.contains('active'));
assert.strictEqual(iptvSettingsDisposeCalls, 1);
moduleTab('recordings2').dispatch('click');
assert.strictEqual(iptvDisposeCalls, 1);
assert(!moduleTab('iptv').classList.contains('active'));
const rendersBeforeLogout = renderSelectedModuleCalls;
context.browserSessionFrontendActive = false;
context.selectedBackend = null;
moduleTab('timers').dispatch('click');
assert.strictEqual(renderSelectedModuleCalls, rendersBeforeLogout,
  'no independent module request without an authenticated backend');

console.log('phase66 home shell production composition ok');

const pathsSource = fs.readFileSync(path.join(frontendRoot, '../../core/http/src/TestHttpServerPaths.inc'), 'utf8');
assert(pathsSource.includes('"channel-logos.js", "application/javascript; charset=utf-8", "epg-cache.js"'));
assert(indexSource.indexOf('src="../frontend/app.js"') < indexSource.indexOf('src="../frontend/channel-logos.js"'),
  'the EPG addon must load after the application functions it decorates');

// Legacy EPG placement regression: snapshot refresh must not append the
// obsolete vertical now-overview into the Media Home inventory rail.
const legacyEpgSource = fs.readFileSync(path.join(frontendRoot, 'epg-cache.js'), 'utf8');
assert(!legacyEpgSource.includes('renderSnapshotMetricsWithoutCachedEpg'));
assert(!legacyEpgSource.includes('renderCachedEpgNowOverviewIfCurrent'));
assert(!legacyEpgSource.includes('renderCachedEpgNowOverview();'));
assert(!legacyEpgSource.includes('setTimeout(renderCachedEpgNowOverview'));
assert(legacyEpgSource.includes('function renderCachedChannelEpgDetail(channel)'));
assert(legacyEpgSource.includes('function openCachedChannelEpgDetail(channel)'));
assert(legacyEpgSource.includes('function renderCachedEpgNowOverview()'));
assert(indexSource.includes('id="detail-data"'));
assert(appSource.includes('renderSnapshotMetrics(data);'));
console.log('legacy EPG Home placement regression ok');