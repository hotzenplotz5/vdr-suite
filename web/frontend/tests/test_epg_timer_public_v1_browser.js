'use strict';
const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');
const root = path.resolve(__dirname, '..');
const clientSource = fs.readFileSync(path.join(root,'api','client-api.js'),'utf8');
const appSource = fs.readFileSync(path.join(root,'app.js'),'utf8');
const channelSource = fs.readFileSync(path.join(root,'channel-day-program.js'),'utf8');
const calls=[];
let etag='"epg1:sha256:0123"';
let readStatus=200, createStatus=202, channel='C-1';
const window={
  crypto:{getRandomValues(bytes){bytes.fill(7);return bytes;}},
  VdrSuiteBrowserSession:{csrfHeaders(){return {'X-CSRF-Token':'session-proof'};}}
};
const context={window, URLSearchParams, Uint8Array, Promise, Error, Array, Object,
  Number, String, JSON,
  fetch(url,options){
    calls.push({url,options});
    const read=url.startsWith('/api/v1/epg/event?');
    return Promise.resolve({
      ok:read ? readStatus===200 : createStatus===202,
      status:read ? readStatus : createStatus,
      headers:{get(name){return name==='ETag'?etag:null;}},
      text(){return Promise.resolve(JSON.stringify(read
        ? (readStatus===200 ? {backendId:'home',channelId:channel,eventId:'81234',
            title:'News',startTime:'1792222800',endTime:'1792226400'} : {detail:'EPG offline'})
        : (createStatus===202
            ? {operation:{operationId:'op_0123456789abcdef0123456789abcdef',state:'accepted'}}
            : {detail:'revision conflict'})));
      }
    });
  }
};
vm.runInNewContext(clientSource,context,{filename:'client-api.js'});
const client=window.VdrSuiteClientApi;
const identity={backendId:'home',channelId:'C-1',eventId:'81234'};


// Existing app owner, with actual one-shot scheduling and in-flight handling.
async function testEventDrivenDetailTimerReadback() {
  const declarations = appSource.slice(appSource.indexOf('let epgTimerDetailSyncInFlight = null;'),
    appSource.indexOf('function epgTimerDetailCards()'));
  const begin = appSource.indexOf('function syncEpgTimerDetailStates()');
  const end = appSource.indexOf('function buildEpgTimerCreatePayload(', begin);
  assert(begin >= 0 && end > begin);
  assert(!appSource.includes('EPG_TIMER_DETAIL_SYNC_INTERVAL_MS'));
  const reads = [], applied = [];
  let backend = 'home';
  let cards = [];
  const document = {hidden: false};
  const scope = vm.createContext({Promise, document,
    browserSessionFrontendActive: true, selectedEpgBackendId: () => backend,
    epgTimerDetailCards: () => cards, epgTimerFromResponse: data => data.timers,
    syncEpgTimerDetailWithTimers: (detail,timers) => applied.push([detail,timers]),
    window: {VdrSuiteClientApi: {fetchClientTimers(options) {
      assert.strictEqual(options.cache, 'no-store');
      return new Promise((resolve,reject) => reads.push({resolve,reject}));
    }}}});
  vm.runInContext(declarations + appSource.slice(begin,end),scope);
  const hint = () => vm.runInContext('syncEpgTimerDetailStatesSoon()',scope);
  const flush = async () => { for (let i=0;i<8;i++) await Promise.resolve(); };
  hint(); await flush(); assert.strictEqual(reads.length,0,'no mounted detail');
  const first = {dataset:{epgTimerBackendId:'home'}};
  hint(); cards=[first]; hint(); await flush();
  assert.strictEqual(reads.length,1,'two mount hints coalesce');
  hint(); hint(); await flush();
  assert.strictEqual(reads.length,1,'no competing read');
  reads[0].resolve({timers:[{id:'1'}]}); await flush();
  assert.strictEqual(reads.length,2,'in-flight hints retained');
  assert.strictEqual(applied[0][0],first);
  backend='other'; const second={dataset:{epgTimerBackendId:'other'}};
  cards=[second]; hint(); await flush();
  reads[1].resolve({timers:[{id:'old'}]}); await flush();
  assert.strictEqual(applied.length,1,'old backend cannot modify new detail');
  assert.strictEqual(reads.length,3);
  reads[2].resolve({timers:[{id:'new'}]}); await flush();
  assert.strictEqual(applied[1][0],second);
  assert.strictEqual(applied[1][1][0].id,'new');
  document.hidden=true; hint(); await flush(); assert.strictEqual(reads.length,3);
  document.hidden=false; hint(); await flush(); assert.strictEqual(reads.length,4);
  reads[3].reject(new Error('offline')); await flush();
  assert.strictEqual(reads.length,4,'failed read has no retry timer');
  cards=[]; hint(); await flush(); assert.strictEqual(reads.length,4);
}

async function testNativeReadbackCompletesPendingButton() {
  const start = appSource.indexOf('function clearEpgTimerSuccessFeedback(');
  const end = appSource.indexOf('function syncEpgTimerDetailWithTimers(', start);
  const createStart = appSource.indexOf('function createEpgTimerFromDetail(');
  const createEnd = appSource.indexOf('function createEpgDetailAction(', createStart);
  const classes = new Set();
  const button = {textContent:'Timer erstellen',disabled:false,classList:{
    contains: key => classes.has(key), add: key => classes.add(key),
    remove: key => classes.delete(key)
  }};
  const detail = {dataset:{epgTimerState:'unknown'},querySelector:()=>button,querySelectorAll:()=>[]};
  const outcomes = [];
  let resolvePost, rejectPost, reads = 0, posts = 0;
  const scope = vm.createContext({Promise, detail, button,
    firstValue: (object,keys,fallback) => {
      for (const key of keys) if (object[key] !== undefined) return object[key];
      return fallback;
    },
    buildEpgTimerCreatePayload:()=>identity,
    validateEpgTimerPayload:()=>[],
    clearEpgTimerFeedback:()=>{},
    showEpgTimerStatus:(...args)=>outcomes.push(args),
    syncEpgTimerDetailStatesSoon:()=>{reads++;},
    window:{VdrSuiteClientApi:{fetchClientEpgTimerIntentCreate(){
      posts++;
      return new Promise((resolve,reject)=>{resolvePost=resolve;rejectPost=reject;});
    }}}
  });
  vm.runInContext(appSource.slice(start,end)+appSource.slice(createStart,createEnd),scope);
  const run = code => vm.runInContext(code,scope);
  const work = run('createEpgTimerFromDetail(detail, {}, {}, button)');
  assert.strictEqual(button.textContent,'Erstelle …');
  run('setEpgTimerDetailState(detail, null)');
  assert.strictEqual(button.textContent,'Erstelle …','empty in-flight read must not allow another POST');
  await run('createEpgTimerFromDetail(detail, {}, {}, button)');
  assert.strictEqual(posts,1);
  run("setEpgTimerDetailState(detail, {timerId:'native-7',recording:false})");
  assert.strictEqual(button.textContent,'Timer vorhanden');
  assert.strictEqual(button.disabled,true);
  assert.strictEqual(classes.has('pending'),false);
  assert.strictEqual(detail.dataset.epgTimerSubmissionPending,'false');
  resolvePost({operation:{operationId:'op-7',state:'accepted'}});
  await work;
  assert.strictEqual(button.textContent,'Timer vorhanden','late acceptance must not overwrite native confirmation');
  assert.strictEqual(outcomes.length,0);
  run("setEpgTimerDetailState(detail, {timerId:'native-7',flags:8})");
  assert.strictEqual(button.textContent,'Nimmt auf');
  run('setEpgTimerDetailState(detail, null)');
  assert.strictEqual(button.textContent,'Timer erstellen');
  const uncertain = run('createEpgTimerFromDetail(detail, {}, {}, button)');
  rejectPost(new Error('response lost'));
  await uncertain;
  assert.strictEqual(button.textContent,'Auftrag prüfen');
  assert.strictEqual(reads,1,'uncertain response must trigger native readback once');
  run("setEpgTimerDetailState(detail, {timerId:'native-8',recording:true})");
  assert.strictEqual(button.textContent,'Nimmt auf');
  assert.strictEqual(posts,2,'no automatic resubmission');
}

async function testNestedTechnicalDisclosureDoesNotBreakCreateFeedback() {
  const feedbackStart = appSource.indexOf('function clearEpgTimerFeedback(');
  const feedbackEnd = appSource.indexOf('function showEpgTimerPayloadPreview(', feedbackStart);
  const statusStart = appSource.indexOf('function showEpgTimerStatus(');
  const statusEnd = appSource.indexOf('function parseEpgTimerCreateResponse(', statusStart);
  const createStart = appSource.indexOf('function createEpgTimerFromDetail(');
  const createEnd = appSource.indexOf('function createEpgDetailAction(', createStart);
  function node(tag) {
    return {tag, dataset:{}, children:[], parentNode:null,
      appendChild(child) { this.children.push(child); child.parentNode=this; return child; },
      insertBefore(child,anchor) {
        assert.strictEqual(anchor.parentNode,this,'insertBefore requires direct child');
        this.children.splice(this.children.indexOf(anchor),0,child);
        child.parentNode=this; return child;
      },
      remove() {
        const parent=this.parentNode;
        if(parent) parent.children.splice(parent.children.indexOf(this),1);
        this.parentNode=null;
      }
    };
  }
  const detail=node('article'), disclosure=node('details'), line=node('p');
  detail.appendChild(disclosure); disclosure.appendChild(line);
  detail.querySelector=selector=>selector==='.epg-event-technical' ? line : null;
  detail.querySelectorAll=()=>detail.children.filter(child=>child.dataset.epgTimerStatus);
  const classes=new Set();
  const button={textContent:'Timer erstellen',disabled:false,classList:{
    add: key=>classes.add(key),remove:key=>classes.delete(key)
  }};
  let fail=false, readbacks=0;
  const scope=vm.createContext({Promise, detail, button, document:{createElement:node},
    addText:(element,value)=>{element.textContent=value;return element;},
    buildEpgTimerCreatePayload:()=>identity,
    validateEpgTimerPayload:()=>[],
    syncEpgTimerDetailStatesSoon:()=>{readbacks++;},
    window:{VdrSuiteClientApi:{fetchClientEpgTimerIntentCreate(){
      return fail ? Promise.reject(new Error('response lost')) :
        Promise.resolve({operation:{operationId:'op-7',state:'accepted'}});
    }}}
  });
  vm.runInContext(appSource.slice(feedbackStart,feedbackEnd)+
    appSource.slice(statusStart,statusEnd)+appSource.slice(createStart,createEnd),scope);
  const create=()=>vm.runInContext('createEpgTimerFromDetail(detail, {}, {}, button)',scope);
  await create();
  assert.strictEqual(button.textContent,'Auftrag prüfen');
  assert.strictEqual(classes.has('pending'),false);
  assert.strictEqual(detail.children[0].className,'epg-timer-status success');
  assert.strictEqual(detail.children[1],disclosure);
  assert.strictEqual(readbacks,1);
  // A separate submission whose response was lost must also render feedback
  // without throwing or making the uncertain mutation repeatable.
  detail.dataset.epgTimerSubmissionPending='false';
  fail=true;
  await create();
  assert.strictEqual(button.textContent,'Auftrag prüfen');
  assert.strictEqual(classes.has('pending'),false);
  assert.strictEqual(detail.children[0].className,'epg-timer-status error');
  assert.strictEqual(detail.children[1],disclosure);
  assert.strictEqual(readbacks,2);
}

(async()=>{
  const start=appSource.indexOf('async function iptvProgrammeDetail(');
  const end=appSource.indexOf('function renderSelectedModule(',start);
  assert(start>=0&&end>start);
  let removed=0,loaded=0;
  const scope={selectedModule:'iptv',browserSessionFrontendActive:true,iptvBackend:'home',
    selectedEpgBackendId:()=> 'home',document:{createElement:()=>({})},addText:()=>({}),
    window:{VdrSuiteDeferredFrontendRuntimes:{loadEpgDetail:async()=>{++loaded;}}},
    createEpgEventDetailCard:()=>({querySelector:()=>({remove(){++removed;}}),appendChild(){},addEventListener(){}})};
  vm.runInNewContext(appSource.slice(start,end),scope);
  const native={channelId:'I-1-10001-1'};
  const programme={...native,eventId:'81234',endTime:Math.floor(Date.now()/1000)+3600};
  assert.strictEqual(await scope.iptvProgrammeDetail(programme,native,'other',()=>true),null);
  assert.strictEqual(loaded,0);
  const card=await scope.iptvProgrammeDetail(programme,native,'home',()=>true);
  assert(card.iptvProgrammeCurrent());assert.strictEqual(removed,0);
  await scope.iptvProgrammeDetail({...programme,eventId:''},native,'home',()=>true);
  assert.strictEqual(removed,1);
  scope.selectedModule='overview';
  assert(!card.iptvProgrammeCurrent());
  const result=await client.fetchClientEpgTimerIntentCreate(identity);
  assert.strictEqual(result.operation.state,'accepted');
  assert.strictEqual(calls.length,2);
  const first=calls[0], second=calls[1];
  assert.strictEqual(first.options.method,'GET');
  assert.strictEqual(first.options.cache,'no-store');
  const q=new URLSearchParams(first.url.split('?')[1]);
  assert.strictEqual(q.get('backendId'),'home');
  assert.strictEqual(q.get('channelId'),'C-1');
  assert.strictEqual(q.get('eventId'),'81234');
  assert.strictEqual(second.url,'/api/v1/epg/timer-intents');
  assert.strictEqual(second.options.method,'POST');
  assert.strictEqual(second.options.headers['If-Match'],etag);
  assert.strictEqual(second.options.headers['X-CSRF-Token'],'session-proof');
  assert.match(second.options.headers['Idempotency-Key'],/^epg-web-[0-9a-f]{32}$/);
  assert.deepStrictEqual(JSON.parse(second.options.body),identity);
  assert.strictEqual(second.options.credentials,'same-origin');

  calls.length=0;
  await assert.rejects(client.fetchClientEpgTimerIntentCreate({...identity,eventId:''}));
  assert.strictEqual(calls.length,0);

  calls.length=0;
  const expectedProgramme={startTime:1792222800,endTime:1792226400,title:'News',current:()=>true};
  for(const change of [{title:'Other'},{startTime:1792222900},{endTime:1792226500},{current:()=>false}]){
    await assert.rejects(client.fetchClientEpgTimerIntentCreate({...identity,expectedProgramme:{...expectedProgramme,...change}}),/Programm/);
    assert.strictEqual(calls.length,1);
    calls.length=0;
  }
  await client.fetchClientEpgTimerIntentCreate({...identity,expectedProgramme});
  assert.deepStrictEqual(JSON.parse(calls[1].options.body),identity);
  calls.length=0;
  readStatus=503;
  await assert.rejects(client.fetchClientEpgTimerIntentCreate(identity),/EPG offline/);
  assert.strictEqual(calls.length,1);
  readStatus=200;

  calls.length=0;
  etag='W/"weak"';
  await assert.rejects(client.fetchClientEpgTimerIntentCreate(identity),/ETag/);
  assert.strictEqual(calls.length,1);
  etag='"epg1:sha256:0123"';

  calls.length=0;
  channel='C-2';
  await assert.rejects(client.fetchClientEpgTimerIntentCreate(identity),/EPG-Ereignis/);
  assert.strictEqual(calls.length,1);
  channel='C-1';

  calls.length=0;
  createStatus=409;
  await assert.rejects(client.fetchClientEpgTimerIntentCreate(identity),/revision conflict/);
  assert.strictEqual(calls.length,2);
  assert.strictEqual(calls.filter(c=>c.url==='/api/v1/epg/timer-intents').length,1);

  assert.ok(appSource.includes('fetchClientEpgTimerIntentCreate(payload)'));
  assert.ok(channelSource.includes('fetchClientEpgTimerIntentCreate(identity)'));
  assert.ok(!appSource.includes('window.VdrSuiteClientApi.fetchClientTimerCreateAction({'));
  assert.ok(!channelSource.includes('client.fetchClientTimerCreateAction({payload: timerPayload('));
  assert.ok(appSource.includes('Timerauftrag angenommen'));
  assert.ok(channelSource.includes('Auftrag prüfen'));
  await testEventDrivenDetailTimerReadback();
  await testNativeReadbackCompletesPendingButton();
  await testNestedTechnicalDisclosureDoesNotBreakCreateFeedback();
  console.log('EPG browser public-v1 GET/ETag/POST contract passed');
})().catch(e=>{console.error(e);process.exitCode=1;});
