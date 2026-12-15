'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const frontendRoot = path.join(__dirname, '..');
const repoRoot = path.join(frontendRoot, '..', '..');
const remote = fs.readFileSync(path.join(frontendRoot, 'modules', 'remote.js'), 'utf8');
const appSource = fs.readFileSync(path.join(frontendRoot, 'app.js'), 'utf8');
const epgSource = fs.readFileSync(path.join(frontendRoot, 'epg-cache.js'), 'utf8');
const discoverySource = fs.readFileSync(path.join(frontendRoot, 'home-recording-discovery.js'), 'utf8');
const continueSource = fs.readFileSync(path.join(frontendRoot, 'home-continue-watching.js'), 'utf8');
const historySource = fs.readFileSync(path.join(frontendRoot, 'home-recently-watched.js'), 'utf8');
const heroSource = fs.readFileSync(path.join(frontendRoot, 'home-live-hero.js'), 'utf8');
const serverPaths = fs.readFileSync(path.join(repoRoot, 'core/http/src/TestHttpServerPaths.inc'), 'utf8');
const serverAssets = fs.readFileSync(path.join(repoRoot, 'core/http/src/TestHttpServerAssets.inc'), 'utf8');

assert(
  serverPaths.includes('{"/frontend/app.js", "app.js", "application/javascript; charset=utf-8", "modules/remote.js"}'),
  'production app.js must continue to compose the existing remote addon'
);
assert(serverAssets.includes('content += "\\n\\n";'));
assert(serverAssets.includes('content += addon;'));

assert(
  remote.includes('function installHomeNavigationRetention()'),
  'the existing app addon must fence Home navigation before data-owner click listeners'
);
assert(
  remote.includes(".module-tab[data-module=\\\"overview\\\"], [data-brand-module=\\\"overview\\\"]") ||
    remote.includes(".module-tab[data-module=\"overview\"], [data-brand-module=\"overview\"]"),
  'both canonical Home launchers must use the same navigation fence'
);
assert(
  remote.includes("g.selectModule('overview')"),
  'the fence must delegate navigation to the canonical app.js owner'
);
assert(
  remote.includes("if(typeof v.stopPropagation==='function')v.stopPropagation()"),
  'Home navigation must not bubble into independent Home data refresh listeners'
);
assert(
  appSource.includes("'vdr-suite:home-resume'") &&
    appSource.includes('function publishHomeResume(previousModule)'),
  'the canonical app shell must publish one Home resume lifecycle signal'
);
assert(
  !remote.includes("'vdr-suite:home-resume'"),
  'the capture fence must not duplicate app-owned Home lifecycle publication'
);
assert(
  appSource.includes('function shouldPublishHomeResume(previousModule)'),
  'the app shell must distinguish real Home entry from same-Home data refresh'
);
assert(
  !epgSource.includes("selectedModule === 'overview' && typeof loadBackendDetails === 'function'"),
  'snapshot polling must not restart the whole Home lifecycle'
);
assert(
  epgSource.includes("domains.has('channels')") &&
    epgSource.includes("typeof hero.refresh === 'function'") &&
    epgSource.includes("domains.has('events')") &&
    epgSource.includes("typeof hero.refreshPrograms === 'function'"),
  'Home snapshot polling must refresh only the affected Live Hero owner'
);
assert(
  heroSource.includes('channelLoadInFlight') &&
    heroSource.includes('refreshPrograms: () => sync(false, {'),
  'Live Hero must coalesce channel reads and expose targeted programme revalidation'
);
assert(discoverySource.includes('Promise.allSettled(loads)'));
assert(discoverySource.includes("loadSeries(client, backendId, generation, [{id: 'series'}]"));
assert(!discoverySource.includes('parallelHomeResume'));
assert(!discoverySource.includes('recordingRefreshBusy'));
assert(discoverySource.includes('retainVisible: true'));
assert(!discoverySource.includes('refreshRecordingPresentationDependents'));
assert(continueSource.includes('refresh({retainVisible: true});'));
assert.strictEqual(
  (historySource.match(/doc\.addEventListener\(HOME_RESUME_EVENT/g) || []).length,
  2,
  'Recently Watched and Recent Movies must subscribe independently'
);
assert(
  heroSource.includes('scheduleSync(false, {') &&
    heroSource.includes('retainVisible: true') &&
    heroSource.includes('revalidatePrograms: true'),
  'Home resume must defer Live Hero revalidation behind synchronous primary Home owners'
);
assert(
  remote.includes("document.addEventListener('click',homeNavigationClick,true)"),
  'the fence must run in capture phase before the existing bubble listeners'
);
assert(
  remote.includes('installHomeNavigationRetention();styles();preloadRemoteImage();'),
  'the production remote/app addon setup must install the Home navigation fence eagerly'
);

const navigationStart = remote.indexOf('function homeNavigationTarget(');
const navigationEnd = remote.indexOf('\nfunction stop()', navigationStart);
assert(navigationStart >= 0 && navigationEnd > navigationStart);
const navigationSource = remote.slice(navigationStart, navigationEnd);

let captureListener = null;
let selectCount = 0;
let prevented = 0;
let stopped = 0;
let scrolled = 0;
const document = {
  __vdrSuiteHomeNavigationRetentionBound: false,
  addEventListener(type, listener, capture) {
    assert.strictEqual(type, 'click');
    assert.strictEqual(capture, true);
    captureListener = listener;
  }
};
const g = {
  selectModule(moduleName) {
    selectCount += 1;
    assert.strictEqual(moduleName, 'overview');
  },
  scrollTo(options) {
    scrolled += 1;
    assert.strictEqual(options.top, 0);
    assert.strictEqual(options.left, 0);
    assert.strictEqual(options.behavior, 'auto');
  }
};

vm.runInNewContext(
  navigationSource + '\ninstallHomeNavigationRetention();',
  {document, g}
);
assert.strictEqual(typeof captureListener, 'function');

const homeTab = {
  dataset: {module: 'overview'},
  closest(selector) {
    assert(selector.includes('.module-tab[data-module="overview"]'));
    return this;
  }
};
captureListener({
  target: homeTab,
  preventDefault() { prevented += 1; },
  stopPropagation() { stopped += 1; }
});
assert.strictEqual(selectCount, 1, 'bottom Home must delegate exactly once to app.js');
assert.strictEqual(prevented, 1);
assert.strictEqual(stopped, 1, 'bottom Home must not reach refresh listeners');
assert.strictEqual(scrolled, 1, 'bottom Home must scroll to page top inside the capture fence');

const brandHome = {
  dataset: {brandModule: 'overview'},
  closest() { return this; }
};
captureListener({
  target: brandHome,
  preventDefault() { prevented += 1; },
  stopPropagation() { stopped += 1; }
});
assert.strictEqual(selectCount, 2, 'top Home launcher must delegate exactly once to app.js');
assert.strictEqual(prevented, 2);
assert.strictEqual(stopped, 2, 'top Home launcher must not reach refresh listeners');
assert.strictEqual(scrolled, 2, 'top Home launcher must scroll to page top inside the capture fence');

const otherTarget = {closest() { return null; }};
captureListener({target: otherTarget});
assert.strictEqual(selectCount, 2, 'non-Home clicks must remain untouched');
assert.strictEqual(stopped, 2);

console.log('post-Phase-66 canonical Home navigation retention contract ok');
 // Exercise the real app navigation owner and real deferred Recordings2
 // runtime. A captured Home click bypasses the old bubble listener.
 async function verifyRecordingMountRelease() {
   const runtimeSource = fs.readFileSync(path.join(frontendRoot, 'recordings2.js'), 'utf8');
   const start = appSource.indexOf('function selectModule(moduleName)');
   const end = appSource.indexOf('\nfunction markSelected(', start);
   assert(start >= 0 && end > start);
   let requests = 0, renders = 0, stops = 0, destroys = 0, resume = 0;
   let resolveFolder;
   let selected = 'recordings2';
   let mountOwner = '';
   let capture;
   const pending = [];
   const tab = {dataset:{module:'recordings2'}, classList:{contains:()=>true,toggle(){}},
     addEventListener(name, fn) { if (name === 'click') this.click = fn; }};
   const home = {dataset:{module:'overview'}, classList:{toggle(){}}, addEventListener() {},
     closest(){return this;}};
   const document = {querySelector:()=>tab, querySelectorAll:()=>[tab,home],
     getElementById:()=>null, addEventListener(name, fn){if (name === 'click') capture=fn;}};
   const window = {
     setTimeout(fn){pending.push(fn);},
     VdrSuiteRecordings2Shared:{selectedBackendId:()=> 'default', normalizePath:x=>x||'',
       platform:()=>({getSelectedModule:()=>selected}), mountTarget:()=>({classList:{remove(){}}})},
     VdrSuiteRecordings2BrowserView:{create:()=>({
       renderLoading(){renders++; mountOwner='recordings2';},
       renderFolder(){renders++; mountOwner='recordings2';},
       destroy(){destroys++;}
     })},
     VdrSuiteRecordings2FolderRefresh:{create:()=>({
       stop(){stops++;}, schedule(){}, requestFolder(){requests++; return new Promise(r=>{resolveFolder=r;});},
       applyFolderData(){}, resolveLeaves(){return Promise.resolve();}
     })}
   };
   const context = vm.createContext({window,document,console,weatherOwner:null, selectedModule:'recordings2',
     placeMediaImportTab(){}, placeImageGalleryTab(){}, renderMediaToolsHomeShortcut(){},
     closeHomeHevcStream(){}, clearImageGalleryHome(){}, currentSnapshot:{},
     renderSelectedModule(){selected=context.selectedModule; mountOwner=selected;},
     shouldPublishHomeResume(){return true;}, publishHomeResume(){resume++;}
   });
   vm.runInContext(appSource.slice(start,end),context);
   window.selectModule = name=>context.selectModule(name);
   vm.runInContext(runtimeSource,context);
   assert.strictEqual(requests,1);
   assert.strictEqual(mountOwner,'recordings2');
   // The existing click listener has an activation queued behind navigation.
   tab.click();
   vm.runInNewContext(navigationSource+'\ninstallHomeNavigationRetention();',{document,g:window});
   capture({target:home, preventDefault(){}, stopPropagation(){}});
   assert.strictEqual(mountOwner,'overview');
   assert.strictEqual(destroys,1);
   assert.strictEqual(resume,1);
   assert(stops>0);
   pending.splice(0).forEach(fn=>fn());
   resolveFolder({});
   for(let i=0;i<8;i++) await Promise.resolve();
   assert.strictEqual(requests,1,'late activation must not start another folder request');
   assert.strictEqual(renders,1,'late response must not repaint the shared Home mount');
   assert.strictEqual(mountOwner,'overview');
   // Normal selection still activates the existing Recording owner.
   selected='recordings2'; context.selectedModule='recordings2';
   window.VdrSuiteRecordings2.activate();
   assert.strictEqual(requests,2);
 }
 verifyRecordingMountRelease().catch(error=>{console.error(error);process.exitCode=1;});
