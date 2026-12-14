'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

function deferred() {
  let resolve;
  let reject;
  const promise = new Promise((ok, fail) => {
    resolve = ok;
    reject = fail;
  });
  return {promise, resolve, reject};
}

const source = fs.readFileSync(
  path.join(__dirname, '..', 'modules', 'global-search.js'),
  'utf8'
);


function verifySearchLauncherOwnership() {
  const appSource = fs.readFileSync(path.join(__dirname, '..', 'app.js'), 'utf8');
  const shellStart = appSource.indexOf("document.querySelectorAll('[data-brand-module]').forEach");
  const shellEnd = appSource.indexOf('\nrefreshDetailButton.addEventListener', shellStart);
  const searchStart = source.indexOf('  function installLauncher()');
  const searchEnd = source.indexOf('\n  const api =', searchStart);
  assert(shellStart >= 0 && shellEnd > shellStart);
  assert(searchStart >= 0 && searchEnd > searchStart);

  function launcher(moduleName) {
    const listeners = {};
    return {
      dataset: {brandModule: moduleName},
      addEventListener(type, callback) {
        (listeners[type] ||= []).push(callback);
      },
      dispatch(type, key) {
        const event = {type, key, preventDefault() {}};
        for (const callback of listeners[type] || []) callback(event);
      }
    };
  }
  const searchButton = launcher('search');
  const recordingsButton = launcher('recordings2');
  const homeButton = launcher('overview');
  const selected = [];
  let dialogs = 0;
  let scrolls = 0;
  const context = {
    document: {
      querySelectorAll: () => [homeButton, recordingsButton, searchButton],
      querySelector: () => searchButton
    },
    selectedModule: 'overview',
    selectModule: name => selected.push(name),
    detailDataElement: {scrollIntoView: () => { scrolls += 1; }},
    window: {scrollTo() {}},
    openDialog: () => { dialogs += 1; }
  };
  // Production registration order: shell first, dialog on DOMContentLoaded.
  vm.runInNewContext(appSource.slice(shellStart, shellEnd), context);
  vm.runInNewContext(source.slice(searchStart, searchEnd) + '\ninstallLauncher();', context);
  searchButton.dispatch('click');
  searchButton.dispatch('keydown', 'Enter');
  searchButton.dispatch('keydown', ' ');
  searchButton.dispatch('keydown', 'Escape');
  assert.strictEqual(dialogs, 3);
  assert.deepStrictEqual(selected, [], 'search must not select a shell module');
  assert.strictEqual(scrolls, 0, 'search must not scroll the shell');
  recordingsButton.dispatch('click');
  recordingsButton.dispatch('keydown', 'Enter');
  homeButton.dispatch('click');
  assert.deepStrictEqual(selected, ['recordings2', 'recordings2']);
  assert.strictEqual(scrolls, 2);
}
verifySearchLauncherOwnership();

const document = {
  readyState: 'loading',
  addEventListener: function () {},
  getElementById: function () { return null; },
  querySelector: function () { return null; },
  head: {appendChild: function () {}},
  body: {appendChild: function () {}},
  createElement: function () { throw new Error('DOM creation is not expected in this contract test'); }
};

const selectedModules = [];
const scrollCalls = [];
const window = {
  AbortController,
  Promise,
  Date,
  Intl,
  setTimeout,
  clearTimeout,
  selectModule(moduleName) {
    selectedModules.push(moduleName);
  },
  scrollTo(options) {
    scrollCalls.push(options);
  }
};
window.window = window;

vm.runInNewContext(source, {
  window,
  document,
  console,
  Promise,
  Date,
  Intl,
  AbortController,
  setTimeout,
  clearTimeout
}, {filename: 'global-search.js'});

const testApi = window.VdrSuiteGlobalSearch.__test;
assert.strictEqual(testApi.minimumQueryLength, 2);
assert.strictEqual(testApi.debounceMs, 280);
assert.strictEqual(testApi.requestTimeoutMs, 12000);
assert(source.includes("homeLabel: '⌂ Home'"));
assert(source.includes('focusNavigation: true'));
assert(source.includes('onHome: returnHome'));
testApi.returnHome();
assert.deepStrictEqual(selectedModules, ['overview']);
assert.strictEqual(scrollCalls.length, 1);
assert.strictEqual(scrollCalls[0].top, 0);
assert.strictEqual(scrollCalls[0].left, 0);
assert.strictEqual(scrollCalls[0].behavior, 'auto');

const event = {backendId:'living-room',channelId:'S19.2E-1-2',eventId:'42',
  artwork:{available:true,url:'/api/epg/cache/artwork?backend=living-room&channelId=S19.2E-1-2&eventId=42'}};
const artworkSources = testApi.epgArtworkSources(event);
assert.strictEqual(artworkSources.length,2);
assert.strictEqual(artworkSources[0],'/api/v1/epg/artwork?backendId=living-room&channelId=S19.2E-1-2&eventId=42&variant=home');
assert.strictEqual(artworkSources[1],event.artwork.url);
assert.strictEqual(testApi.epgArtworkSources({artwork:{available:false}}).length,0);
assert.strictEqual(testApi.epgArtworkSources({artwork:event.artwork})[0],event.artwork.url);
let errorHandler = null;
let missing = 0;
const image = {src:'',addEventListener(name, handler, options) {
  assert.strictEqual(name,'error'); assert.strictEqual(options.once,true);
  errorHandler = handler;
}};
testApi.setEpgArtworkImage(image,artworkSources,()=>{missing+=1;});
assert.strictEqual(image.src,artworkSources[0]);
errorHandler();
assert.strictEqual(image.src,artworkSources[1]);
assert.strictEqual(missing,0);
errorHandler();
assert.strictEqual(missing,1);


async function verifySearchRecordingMount(searchSource) {
  const appSource = fs.readFileSync(path.join(__dirname, '..', 'app.js'), 'utf8');
  const ownerSource = fs.readFileSync(path.join(__dirname, '..', 'recordings2.js'), 'utf8');
  const start = appSource.indexOf('function selectModule(moduleName)');
  const end = appSource.indexOf('\nfunction markSelected(', start);
  const searchStart = searchSource.indexOf('  function returnHome()');
  const searchEnd = searchSource.indexOf('  function openEpg(', searchStart);
  assert(start >= 0 && end > start && searchStart >= 0 && searchEnd > searchStart);
  let visible = 'overview';
  let detail = null;
  let callbacks;
  let reopened = 0;
  let folderRequests = 0;
  const tab = {dataset:{module:'recordings2'},classList:{contains:()=>false,toggle(){}},
    addEventListener(){}};
  const document = {querySelector:()=>tab,querySelectorAll:()=>[tab],
    getElementById:()=>null,addEventListener(){}};
  const window = {
    setTimeout(){},scrollTo(){},
    VdrSuiteRecordings2Shared:{
      selectedBackendId:()=> 'default',
      platform:()=>({getSelectedModule:()=>window.getSelectedModule()}),
      mountTarget:()=>({classList:{remove(){}}})
    },
    VdrSuiteRecordings2BrowserView:{create(config){
      callbacks=config;
      return {renderDetail(){detail=config.getState().selectedRecording;visible='recordings2';},
        destroy(){detail=null;}};
    }},
    VdrSuiteRecordings2FolderRefresh:{create:()=>({
      stop(){},schedule(){},requestFolder(){folderRequests++;return Promise.resolve({});}
    })},
    VdrSuiteClientApi:{requestJson:()=>Promise.resolve({
      recordingId:'rec_0123456789abcdef0123456789abcdef',backendId:'default',title:'Die Blechtrommel'
    })}
  };
  const ctx={window,global:window,document,console,weatherOwner:null,selectedModule:'overview',
    placeMediaImportTab(){},placeImageGalleryTab(){},renderMediaToolsHomeShortcut(){},
    closeHomeHevcStream(){},clearMusicHome(){},clearImageGalleryHome(){},currentSnapshot:{},
    renderSelectedModule(){visible=window.getSelectedModule();},shouldPublishHomeResume(){return false;},
    rememberScroll(){},closeDialog(){},openDialog(){reopened++;},
    ensureDetailRuntimes:()=>Promise.resolve(),selectedBackendId:()=> 'default',
    showNavigationError(error){throw error;}
  };
  vm.runInNewContext(appSource.slice(start,end)+'\nwindow.selectModule=selectModule;window.getSelectedModule=()=>selectedModule;\n'+
    ownerSource+'\n'+searchSource.slice(searchStart,searchEnd)+'\nwindow.openSearchRecording=openRecording;',ctx);
  const hit={recordingId:'rec_0123456789abcdef0123456789abcdef',backendId:'default',title:'Blechtrommel'};
  await window.openSearchRecording(hit);
  assert.strictEqual(window.getSelectedModule(),'recordings2');
  assert.strictEqual(visible,'recordings2');
  assert.strictEqual(detail.title,'Die Blechtrommel','real Recording owner must render the resolved search hit');
  assert.strictEqual(folderRequests,0,'opening a hit must not fetch the recording folder');
  callbacks.closeDetail();
  assert.strictEqual(window.getSelectedModule(),'overview');
  assert.strictEqual(reopened,1,'Back must reopen the retained search');
  await window.openSearchRecording(hit);
  assert.strictEqual(detail.title,'Die Blechtrommel');
  callbacks.goHome();
  assert.strictEqual(window.getSelectedModule(),'overview');
  assert.strictEqual(reopened,1,'explicit Home must not reopen search');
}

(async function run() {
  await verifySearchRecordingMount(source);
  const first = deferred();
  const second = deferred();
  let calls = 0;
  const coordinator = testApi.createRequestCoordinator(function () {
    calls += 1;
    return calls === 1 ? first.promise : second.promise;
  });

  const oldRequest = coordinator.run('John');
  const newRequest = coordinator.run('John Travolta');
  second.resolve({query: 'John Travolta'});
  const newResult = await newRequest;
  assert.strictEqual(newResult.current, true);
  assert.strictEqual(newResult.payload.query, 'John Travolta');

  first.resolve({query: 'John'});
  const oldResult = await oldRequest;
  assert.strictEqual(oldResult.current, false);
  assert.strictEqual(oldResult.payload.query, 'John');

  const pending = deferred();
  const invalidated = testApi.createRequestCoordinator(function () { return pending.promise; });
  const invalidatedRequest = invalidated.run('Pulp Fiction');
  invalidated.invalidate();
  pending.resolve({query: 'Pulp Fiction'});
  const invalidatedResult = await invalidatedRequest;
  assert.strictEqual(invalidatedResult.current, false);


  const timedOut = testApi.createRequestCoordinator(function (_value, signal) {
    return new Promise(function (_resolve, reject) {
      signal.addEventListener('abort', function () {
        const error = new Error('aborted');
        error.name = 'AbortError';
        reject(error);
      }, {once: true});
    });
  }, 5);
  const timeoutResult = await timedOut.run('Langsame Suche');
  assert.strictEqual(timeoutResult.current, true);
  assert(timeoutResult.error);
  assert.match(timeoutResult.error.message, /dauerte zu lange/);


  // Exercise the actual Browser client wrapper, not a replacement matcher.
  const clientSource = fs.readFileSync(path.join(__dirname,'..','api','client-api.js'),'utf8');
  const clientWindow = {};
  const requests = [];
  let replies = [];
  const fetch = (url, options) => {
    requests.push({url:String(url),options});
    assert(replies.length, 'Unexpected global search request');
    const reply = replies.shift();
    return Promise.resolve({
      ok:reply.status >= 200 && reply.status < 300,
      status:reply.status,
      text:() => Promise.resolve(JSON.stringify(reply.data))
    });
  };
  vm.runInNewContext(clientSource,{window:clientWindow,fetch,console,Promise,Date,URLSearchParams},
    {filename:'client-api.js'});
  const api = clientWindow.VdrSuiteClientApi;
  const recId = 'rec_0123456789abcdef0123456789abcdef';
  const portraitId = 'rec_aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa';
  const artworkId = 'abcdef0123456789abcdef0123456789';
  const portrait = {recordingId:portraitId,artworkId};
  const rec = {kind:'recording',backendId:'living-room',recordingId:recId,
    title:'Manueller Titel',subtitle:'Folge',startTime:'1791565200',durationSeconds:3600,
    sizeMb:2048,preferredArtworkId:artworkId,personKey:'bruce willis\nactor',
    matchedPerson:'Bruce Willis',matchedRole:'actor',matchReason:'person',personPortrait:portrait};
  const e1 = {kind:'epg',backendId:'living-room',channelId:'C-1',eventId:'12',
    title:'EPG-Titel',subtitle:'Untertitel',startTime:'1791565200',endTime:'1791568800',
    artworkAvailable:true,personKey:'bruce willis\nactor',matchedPerson:'Bruce Willis',
    matchedRole:'actor',personPortrait:portrait};
  const e2 = Object.assign({},e1,{eventId:'13',personKey:'ewan mcgregor\nactor',
    matchedPerson:'Ewan McGregor'});
  const payload = {recordings:{items:[rec],personProjectionVersion:1,
    page:{offset:0,limit:24,totalCount:28,hasMore:true}},
    epg:{items:[e1,e2],personProjectionVersion:1,
    page:{offset:0,limit:24,totalCount:2,hasMore:false}}};
  const signal = new AbortController().signal;
  const options = {backendId:'living-room',query:{query:'Hobbit',limit:24,offset:0,_:123},
    cache:'no-store',signal};
  replies = [{status:200,data:payload}];
  const actual = await api.fetchClientGlobalSearch(options);
  assert.strictEqual(requests.length,1);
  assert.strictEqual(requests[0].url.split('?')[0],'/api/v1/search');
  const query = new URL(requests[0].url,'https://vdr-suite.test').searchParams;
  assert.strictEqual(query.get('backendId'),'living-room');
  assert.strictEqual(query.get('query'),'Hobbit');
  assert.strictEqual(query.get('limit'),'24');
  assert.strictEqual(query.get('offset'),'0');
  assert.strictEqual(query.has('_'),false);
  assert.strictEqual(requests[0].options.signal,signal);
  assert.strictEqual(actual.recordingTotal,28);
  assert.strictEqual(actual.epgTotal,2);
  assert.strictEqual(actual.hasMore,true);
  assert.strictEqual(actual.recordings[0].title,'Manueller Titel');
  assert.strictEqual(actual.recordings[0].recordedAt,'1791565200');
  assert.strictEqual(actual.recordings[0].metadata.subtitle,'Folge');
  assert.strictEqual(actual.recordings[0].preferredArtworkId,artworkId);
  assert.strictEqual(actual.recordings[0].backendNativeId,undefined);
  requests.length = 0;
  replies = [{status:200,data:payload}];
  await api.fetchClientGlobalSearch({...options,query:{query:'Hobbit',limit:50,offset:0,from:1791565200,until:1791572400}});
  assert.strictEqual(requests.length,1);
  const wide = new URL(requests[0].url,'https://vdr-suite.test');
  assert.strictEqual(wide.pathname,'/api/v1/search');
  assert.strictEqual(wide.searchParams.get('limit'),'50');
  assert.strictEqual(wide.searchParams.get('from'),'1791565200');
  assert.strictEqual(wide.searchParams.get('until'),'1791572400');
  // Open through the real public HTTP adapter and existing detail owner.
  const opened = [];
  window.VdrSuiteClientApi = api;
  window.VdrSuiteRecordings2 = {openRecording(value, options) {
    opened.push({value, options});
  }};
  requests.length = 0;
  replies = [{status:200,data:{
    recordingId:recId, backendId:'living-room', title:'Aktueller Titel',
    recordedAt:'2026-10-09T17:00:00Z', durationSeconds:3600,
    metadata:{state:'absent',source:'none',contentKind:'unknown'}
  }}];
  await testApi.openRecording(actual.recordings[0]);
  assert.strictEqual(requests.length,1);
  assert.strictEqual(requests[0].url.split('?')[0],'/api/v1/recordings/'+recId);
  assert.strictEqual(new URL(requests[0].url,'https://vdr-suite.test').searchParams.get('backendId'),'living-room');
  assert.strictEqual(opened.length,1);
  assert.strictEqual(opened[0].value.recordingId,recId);
  assert.strictEqual(opened[0].value.backendNativeId,undefined);
  assert.strictEqual(opened[0].value.path,undefined);
  assert.strictEqual(opened[0].value.title,'Aktueller Titel');
  assert.strictEqual(opened[0].options.backLabel,'← Zurück zur Suche');
  assert.strictEqual(opened[0].options.focusNavigation,true);
  // Older legacy search results keep their already established handoff.
  requests.length = 0;
  const oldCard = {id:'old',backendId:'living-room',backendNativeId:'/video/old.rec'};
  await testApi.openRecording(oldCard);
  assert.strictEqual(requests.length,0);
  assert.strictEqual(opened[1].value,oldCard);
  assert.strictEqual(actual.epg[0].id,'12');
  assert(testApi.epgArtworkSources(actual.epg[0]).length === 1);
  assert.strictEqual(actual.people.length,2);
  assert.strictEqual(actual.people[0].recordingCount,1);
  assert.strictEqual(actual.people[0].epgCount,1);
  assert.strictEqual(actual.people[1].recordingCount,0);
  assert.strictEqual(actual.people[1].epgCount,1);
  assert.strictEqual(actual.people[1].image.url,
    '/api/v1/recordings/'+portraitId+'/artwork/'+artworkId+'?backendId=living-room');
  assert(testApi.publicPersonImageUrl(actual.people[1].image.url));
  assert(!testApi.publicPersonImageUrl('https://foreign.invalid/image'));
  requests.length=0;
  replies=[{status:404,data:{code:'not_found'}},{status:200,data:{recordings:[],epg:[],status:'ready'}}];
  assert.strictEqual((await api.fetchClientGlobalSearch(options)).status,'ready');
  assert.strictEqual(requests.length,2);
  assert.strictEqual(requests[1].url.split('?')[0],'/api/search');
  for (const status of [401,503]) {
    requests.length=0;
    replies=[{status,data:{code:status===401?'authentication_required':'service_unavailable'}}];
    await assert.rejects(api.fetchClientGlobalSearch(options),error=>error.status===status);
    assert.strictEqual(requests.length,1);
  }
  requests.length=0;
  replies=[{status:403,data:{code:'permission_denied'}},{status:200,data:{recordings:[],epg:[],status:'ready'}}];
  await api.fetchClientGlobalSearch(options);
  assert.strictEqual(requests.length,2);
  assert.strictEqual(requests[1].url.split('?')[0],'/api/search');
  requests.length=0;
  replies=[{status:403,data:{code:'actor_revoked'}}];
  await assert.rejects(api.fetchClientGlobalSearch(options),error=>error.status===403);
  assert.strictEqual(requests.length,1);
  requests.length=0;
  const bad=JSON.parse(JSON.stringify(payload));
  bad.recordings.items[0].backendId='other';
  replies=[{status:200,data:bad}];
  await assert.rejects(api.fetchClientGlobalSearch(options),/Aufnahmeidentität/);
  assert.strictEqual(requests.length,1);

  console.log('global search frontend runtime tests passed');
})().catch(function (error) {
  console.error(error);
  process.exitCode = 1;
});
