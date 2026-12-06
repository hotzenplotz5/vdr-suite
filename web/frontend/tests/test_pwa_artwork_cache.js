'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const code = fs.readFileSync(require('node:path').join(__dirname, '..', 'service-worker.js'), 'utf8');
async function run(prefix) {
  const scope = new URL('https://suite.test' + prefix + '/frontend/');
  const stores = new Map();
  const listeners = {};
  const scopeA = 'vsr-' + 'a'.repeat(64), scopeB = 'vsr-' + 'b'.repeat(64);
  const tagA = '"vsr-' + '1'.repeat(64) + '"', tagB = '"vsr-' + '2'.repeat(64) + '"';
  const url = 'https://suite.test' + prefix + '/api/vdr/recordings/metadata/image?backend=default&recordingId=7&variant=home';
  let partition = scopeA, tag = tagA, status = 200, content = 'poster-a', offline = false, fail = false, last;
  let holdImage = null, holdImageQueue = [], holdMutation = null, failDelete = false;
  let lowPriorityImageFetches = 0;
  let clock = 1700000000000, imageReads = 0, proofReads = 0, fullKeyReads = 0, candidateKeyReads = 0;
  let proofDelay = 0, epgAuthorized = false, recordingAuthorized = true, musicAuthorized = false, holdMusicProof = null;
  const deferred = () => {
    let resolve;
    const promise = new Promise(done => { resolve = done; });
    return {promise, resolve};
  };
  const keyUrl = key => typeof key === 'string' ? key : key.url;
  const caches = {async open(name) {
    if (fail) throw Error('quota');
    if (!stores.has(name)) stores.set(name, new Map());
    const rows = stores.get(name);
    return {async keys(key, options) {if (key === undefined) fullKeyReads++; if (options?.ignoreSearch) candidateKeyReads++; return [...rows.keys()].filter(k => key === undefined || (options?.ignoreSearch ? k.split('?')[0] === keyUrl(key).split('?')[0] : k === keyUrl(key))).map(url => ({url}));}, async put(key, response) {rows.set(keyUrl(key), response.clone());}, async match(key) {return rows.get(keyUrl(key))?.clone();}, async delete(key) {return rows.delete(keyUrl(key));}};
  }, async delete(name) {if (failDelete) throw Error('cache-delete-failed'); return stores.delete(name);}};
  const responseHeaders = () => ({'Content-Type':'image/jpeg', ETag:tag, 'X-VDR-Suite-Artwork-Scope':partition, 'X-VDR-Suite-Artwork-Bytes':String(Buffer.byteLength(content)), 'Cache-Control':'private, no-cache'});
  // Node's Request may ignore the priority hint: record the real RequestInit
  // passed by production artworkFetch, not a synthesized mock result.
  class PriorityRequest extends Request {
    constructor(input, init) {
      super(input, init);
      if (init && init.priority) this.artworkRequestedPriority = init.priority;
    }
  }
  const context = {scope, URL, Response, Request:PriorityRequest, Headers, caches, Date:{now:()=>clock}, self:{registration:{scope:scope.href},addEventListener:(name, cb)=>{listeners[name]=cb;}}, fetch:async request=>{
    last = request;
    if (offline) throw Error('offline');
    if (request.method === 'POST') {
      if (holdMutation) { const waiting = holdMutation; await waiting.promise; }
      return new Response(null, {status:204});
    }
    const requestPath = new URL(request.url).pathname;
    if(requestPath===prefix+'/api/v1/addons/music/capabilities') {
      proofReads++;
      const response=new Response('{}',{status,headers:{
        'Cache-Control':'private, no-store',
        ...(musicAuthorized?{'X-VDR-Suite-Home-Backend':'default','X-VDR-Suite-Home-Music-Scope':partition}:{})
      }});
      if(holdMusicProof){const pending=holdMusicProof;holdMusicProof=null;pending.entered.resolve();await pending.release.promise;}
      return response;
    }
    if (requestPath.endsWith('/snapshot') || requestPath.endsWith('/now-next-artwork') || requestPath.endsWith('/now-next') ||
        ['/api/v1/recordings', '/api/v1/genres', '/api/v1/genres/recordings'].some(path => requestPath === prefix + path)) {
      proofReads++;
      clock += proofDelay;
      return new Response('{}', {status, headers: {
        'Cache-Control':'private, no-store', 'X-VDR-Suite-Home-Backend':'default',
        ...(recordingAuthorized ? {'X-VDR-Suite-Home-Recording-Scope':partition} : {}),
        ...(epgAuthorized ? {'X-VDR-Suite-Home-Epg-Scope':partition} : {})
      }});
    }
    imageReads++;
    if (request.artworkRequestedPriority === 'low') lowPriorityImageFetches++;
    if (status !== 200) return new Response('failure', {status});
    const response = (request.headers.get('If-None-Match') || '').split(', ').includes(tag)
      ? new Response(null,{status:304,headers:responseHeaders()})
      : new Response(content,{headers:responseHeaders()});
    if (holdImage || holdImageQueue.length) {
      const waiting = holdImageQueue.length ? holdImageQueue.shift() : holdImage;
      if (waiting === holdImage) holdImage = null;
      waiting.entered.resolve(); await waiting.release.promise;
    }
    return response;
  }};
  vm.createContext(context); vm.runInContext(code, context);
  const invoke = (name, args) => {context.args = args; return vm.runInContext(name+'(...args)',context);};
  async function image(address = url, clientId, priorityHint) {
    const request = new Request(address,{credentials:'same-origin'});
    Object.defineProperty(request,'destination',{value:'image'});
    if (priorityHint !== undefined) Object.defineProperty(request,'priority',{value:priorityHint});
    assert.equal(invoke('artworkRequest',[request]),true);
    const pending = [];
    let result; listeners.fetch({request, clientId, waitUntil:p=>pending.push(p), respondWith:p=>{result=p;}});
    assert(result, 'production fetch handler must intercept Home previews');
    const response = await result;
    // Background validation can attach a cache write to the same extendable event.
    for (let offset = 0; offset < pending.length;) {
      const batch = pending.slice(offset); offset += batch.length; await Promise.all(batch);
    }
    return response;
  }
  assert.equal(await (await image()).text(),'poster-a');
  assert.equal(last.cache,'no-store');
  assert.equal(last.artworkRequestedPriority, undefined,
    'foreground images retain their original browser request priority');
  assert.equal((await image()).headers.get('X-VDR-Suite-Artwork-Cache'),'revalidated');
  assert.equal(last.headers.get('If-None-Match'),tagA);
  partition=scopeB; tag=tagB; content='poster-b';
  assert.equal(await (await image()).text(),'poster-b');
  assert.equal((await image()).headers.get('X-VDR-Suite-Artwork-Cache'),'revalidated');
  partition=scopeA; tag=tagA; content='poster-a';
  assert.equal(await (await image()).text(),'poster-a');
  const newTag='"vsr-'+'3'.repeat(64)+'"'; tag=newTag; content='new poster';
  assert.equal(await (await image()).text(),'new poster');
  offline=true; await assert.rejects(image(),/offline/); offline=false;
  status=404; assert.equal((await image()).status,404); status=200;
  await image(); assert.equal(last.headers.get('If-None-Match'),null);
  status=403; assert.equal((await image()).status,403); status=200;
  await image(); assert.equal(last.headers.get('If-None-Match'),null);
  {
    const pending=[], replies=[];
    listeners.message({data:{type:'vdr-suite-artwork-clear'},
      ports:[{postMessage:value=>replies.push(value)}],
      waitUntil:p=>pending.push(p)});
    await Promise.all(pending);
    assert.deepEqual(JSON.parse(JSON.stringify(replies)),[{schema:1,cleared:true}],
      'diagnostic clear acknowledges only completed worker cache deletion');
    assert.equal(stores.size,0);
  }
  await image(); assert.equal(last.headers.get('If-None-Match'),null);
  {
    const pending=[], replies=[];
    failDelete=true;
    listeners.message({data:{type:'vdr-suite-artwork-clear'},
      ports:[{postMessage:value=>replies.push(value)}],
      waitUntil:p=>pending.push(p)});
    await Promise.all(pending);
    failDelete=false;
    assert.deepEqual(JSON.parse(JSON.stringify(replies)),[{schema:1,cleared:false}],
      'a failed cache delete cannot be reported as a cold-cache preparation');
  }
  status=401; assert.equal((await image()).status,401); status=200;
  fail=true; assert.equal(await (await image()).text(),'new poster'); fail=false;
  content='x'.repeat(256*1024+1); await image(); assert.equal([...stores.values()].reduce((n,m)=>n+m.size,0),0);
  content='body';
  const scansBefore = fullKeyReads;
  for(let i=0;i<1025;i++) await image(url.replace('recordingId=7','recordingId='+i), 'capacity-tab');
  assert.equal([...stores.values()][0].size,1024);
  assert.ok(fullKeyReads - scansBefore <= 1, 'no full cache-key scan per image write');
  const keys = [...stores.values()][0];
  assert(![...keys.keys()].some(key => key.includes(encodeURIComponent('recordingId=0&'))), 'oldest entry is evicted');
  function measurement(id) {
    let value;
    listeners.message({data:{type:'vdr-suite-artwork-measurement',clientId:'forged'},
      source:{id},ports:[{postMessage:report=>{value=report;}}]});
    return value;
  }
  const capacity = measurement('capacity-tab');
  assert.equal(capacity.capacity,1024);
  assert.equal(capacity.counters.writes,1025);
  assert.equal(capacity.counters.evictions,1);
  assert.equal(measurement('unseen-tab').counters,null);
  assert(!JSON.stringify(capacity).includes('recordingId'));
  for (const address of [url.replace('variant=home','variant=full'),url+'&token=secret',url+'&backend=other',url.replace('suite.test','else.test')]) {
    const request=new Request(address); Object.defineProperty(request,'destination',{value:'image'});
    assert.equal(invoke('artworkRequest',[request]),false);
  }
  // A delayed old 304 must not reanimate stored bytes after a cookie change.
  tag=tagA; partition=scopeA; content='old-session';
  await image();
  const waiting = {entered:deferred(), release:deferred()};
  holdImage = waiting;
  const delayed = image();
  await waiting.entered.promise;
  assert.equal(last.headers.get('If-None-Match'),tagA);
  const logout = new Request('https://suite.test'+prefix+'/api/security/browser-sessions/logout',{method:'POST'});
  holdMutation = deferred();
  let result; listeners.fetch({request:logout,respondWith:p=>{result=p;}});
  assert(result);
  partition=scopeB; tag=tagB; content='new-session';
  waiting.release.resolve();
  const newImage = await delayed;
  assert.equal(await newImage.text(),'new-session');
  assert.equal(newImage.headers.get('X-VDR-Suite-Artwork-Cache'),null);
  assert.equal(last.headers.get('If-None-Match'),null);
  assert.equal(await (await image()).text(),'new-session');
  assert.equal(last.headers.get('If-None-Match'),null);
  holdMutation.resolve(); await result; holdMutation = null;
  assert(stores.size > 0, 'successful logout retains bounded scoped media bytes');
  await image();
  const claim = new Request('https://suite.test'+prefix+'/api/security/first-admin/claim',{method:'POST'});
  listeners.fetch({request:claim,respondWith:p=>{result=p;}}); await result;
  assert.equal(stores.size,0);
  await image();
  offline=true;
  listeners.fetch({request:logout,respondWith:p=>{result=p;}});
  await assert.rejects(result,/offline/); offline=false;
  assert.equal(stores.size,0,'failed session mutation still removes optional cached bytes');

  async function proof(clientId = 'tab-a', address = 'https://suite.test'+prefix+'/api/backends/default/snapshot') {
    const request = new Request(address,{credentials:'same-origin'});
    Object.defineProperty(request,'destination',{value:''});
    let result;
    const pending=[];
    listeners.fetch({request, clientId, waitUntil:p=>pending.push(p), respondWith:p=>{result=p;}});
    assert(result,'the normal server proof must pass through the production fetch handler');
    const response=await result; await Promise.all(pending); return response;
  }
  partition=scopeA; tag=tagA; content='warm-poster';
  await image(url);
  await proof();
  const before=imageReads;
  const local=await image(url,'tab-a');
  assert.equal(await local.text(),'warm-poster');
  assert.equal(local.headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  assert.equal(imageReads,before,'a fresh scoped cached image must not make an image HTTP request');
  assert.equal(proofReads,1);
  assert.equal(measurement('tab-a').counters.localHits,1);
  assert.equal(measurement('tab-a').counters.imageHttpRequests,0);
  assert.equal(measurement('tab-a').counters.acceptedProofs,1);

  // Two concurrent cold images of the exact same URL and authorized client
  // must share one HTTP response, with independent readable response bodies.
  const candidateLookupsBefore = candidateKeyReads;
  const concurrentUrl = url.replace('recordingId=7', 'recordingId=998877');
  const concurrentHold = {entered: deferred(), release: deferred()};
  holdImage = concurrentHold;
  const firstConcurrent = image(concurrentUrl, 'tab-a');
  await concurrentHold.entered.promise;
  const secondConcurrent = image(concurrentUrl, 'tab-a');
  for (let turn = 0; turn < 30 && !vm.runInContext(
    'Array.from(artworkInFlight.values()).some(value => value.followers > 0)', context
  ); turn++) await Promise.resolve();
  assert(vm.runInContext('Array.from(artworkInFlight.values()).some(value => value.followers > 0)', context),
    'the second request must join the first in-flight HTTP request');
  concurrentHold.release.resolve();
  const [firstResponse, secondResponse] = await Promise.all([firstConcurrent, secondConcurrent]);
  assert.equal(await firstResponse.text(), 'warm-poster');
  assert.equal(await secondResponse.text(), 'warm-poster');
  assert.equal(imageReads, before + 1, 'exact simultaneous requests use one image HTTP request');
  assert.equal(measurement('tab-a').counters.coalescedRequests, 1);
  assert.equal(candidateKeyReads, candidateLookupsBefore,
    'current-scope misses do not enumerate unrelated old cache partitions');
  const afterCoalescing = imageReads;

  await image(url,'other-tab');
  assert.equal(imageReads,afterCoalescing+1,'another tab needs its own fresh proof');
  clock+=30001;
  assert.equal((await image(url,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local',
    'artwork stays locally reusable after 30 seconds without a new read proof');
  assert.equal(imageReads,afterCoalescing+1,'elapsed time alone does not cause another HTTP artwork request');
  assert.equal(measurement('other-tab').counters.missingProof,1);
  assert.equal(measurement('other-tab').counters.missingProofBeforeAcceptedRead,1,
    'an unproven document uses the normal HTTP path, tracked without loosening auth');
  // Delay must not consume the post-response artwork window.
  proofDelay=9000;
  await proof();
  proofDelay=0;
  clock+=15000;
  assert.equal((await image(url,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  const direct = 'https://suite.test'+prefix+'/recording-artwork/default/'+'a'.repeat(32)+'?variant=home';
  await image(direct);
  const directReads=imageReads;
  assert.equal((await image(direct,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  assert.equal(imageReads,directReads);
  const otherDirect=direct.replace('/default/','/other/');
  await image(otherDirect);
  assert.notEqual((await image(otherDirect,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  for (const bad of [direct.replace('?variant=home',''), direct+'&token=bad', direct+'&backend=other',
      direct.replace('a'.repeat(32),'not-an-id'), direct.replace('/default/','/%64efault/'),
      direct.replace('suite.test','outside.test')]) {
    const req=new Request(bad); Object.defineProperty(req,'destination',{value:'image'});
    assert.equal(invoke('artworkRequest',[req]),false);
  }
  clock+=16000;
  assert.equal((await image(direct,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local',
    'direct artwork continues to use the authorized document scope');
  proofDelay=60001;
  await proof();
  proofDelay=0;
  assert.equal((await image(url,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local',
    'no new 60-second artwork-specific round-trip gate');
  await proof();
  partition=scopeB; tag=tagB; content='different-account';
  await proof();
  const different=await image(url,'tab-a');
  assert.equal(await different.text(),'different-account');
  assert.notEqual(different.headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  assert.equal(last.headers.get('If-None-Match'), null,
    'a new partition must not send ETags from another account');
  await image(url,'tab-a');
  const warmB=imageReads;
  assert.equal((await image(url,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  assert.equal(imageReads,warmB);
  clock+=5*60*1000+1;
  await proof();
  const stale=await image(url,'tab-a');
  assert.equal(await stale.text(),'different-account');
  assert.equal(stale.headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  assert.equal(imageReads,warmB+1,'stale visible poster is refreshed in the background');
  assert.equal(last.artworkRequestedPriority,'low',
    'stale-while-revalidate uses a low-priority HTTP hint');
  const refreshed=imageReads;
  assert.equal((await image(url,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  assert.equal(imageReads,refreshed,'successful 304 refresh renews local freshness');
  // PWA.15.16: a stale cache hit is served locally while its background
  // HTTP refresh overlaps an unrelated foreground image miss. Report
  // diagnostic timing and overlap, never image URLs or authorization scopes.
  clock+=5*60*1000+1;
  await proof();
  const heldRefresh = {entered:deferred(), release:deferred()};
  holdImage=heldRefresh;
  const refreshInProgress=image(url,'tab-a');
  await heldRefresh.entered.promise;
  const duringRefresh=image(url.replace('recordingId=7','recordingId=998899'),'tab-a');
  for(let turn=0;turn<40&&!measurement('tab-a').counters.foregroundHttpWhileBackgroundActive;turn++)
    await Promise.resolve();
  assert(measurement('tab-a').counters.foregroundHttpWhileBackgroundActive>0,
    'foreground requests started during an active background HTTP fetch are counted');
  assert.equal(last.artworkRequestedPriority, undefined,
    'a foreground cache miss must never inherit the background low-priority hint');
  clock+=1100;
  heldRefresh.release.resolve();
  await Promise.all([refreshInProgress,duringRefresh]);
  const timings=measurement('tab-a').counters;
  assert(timings.cacheLookupSamples>0 && timings.cacheHitResolveSamples>0,
    'scoped cache lookup and local-hit response phases are measured');
  assert(timings.backgroundHttpSamples>0 && timings.backgroundHttpMaxMs>=1100,
    'background HTTP duration to response headers is independently measured');
  assert(timings.foregroundHttpSamples>0 && timings.maxImageHttpInFlight>=2 &&
    timings.maxBackgroundHttpInFlight>=1,
    'worker measures simultaneous HTTP fetches without inferring causation');
  assert(!JSON.stringify(timings).includes('recordingId') &&
    !JSON.stringify(timings).includes('https://'),
    'no image URL or identity may enter artwork diagnostic counters');
  console.log('PWA.15.16 cache, HTTP-phase and background overlap diagnostics PASS');

  // Four stale posters may be served locally, but at most two optional
  // background HTTP refreshes may run at once; the others stay usable.
  const limitedUrls=[7101,7102,7103,7104].map(id=>
    url.replace('recordingId=7', 'recordingId='+id));
  for(const address of limitedUrls) await image(address,'tab-a');
  clock+=5*60*1000+1;
  await proof();
  const slowRefreshes=[{entered:deferred(),release:deferred()},
    {entered:deferred(),release:deferred()}];
  holdImageQueue=slowRefreshes.slice();
  const beforeLimitedReads=imageReads, beforeLowPriority=lowPriorityImageFetches;
  const limitedPending=limitedUrls.map(address=>image(address,'tab-a'));
  for(let turn=0;turn<200 && imageReads-beforeLimitedReads<2;turn++)
    await Promise.resolve();
  assert.equal(imageReads-beforeLimitedReads,2,
    'max two optional background HTTP refreshes despite four stale posters');
  assert.equal(vm.runInContext('artworkRefreshing.size',context),2,
    'background refresh concurrency is bounded while two requests are pending');
  assert.equal(lowPriorityImageFetches-beforeLowPriority,2,
    'every optional refresh carries a low-priority hint');
  slowRefreshes.forEach(item=>item.release.resolve());
  const served=await Promise.all(limitedPending);
  for(const response of served) {
    assert.equal(response.headers.get('X-VDR-Suite-Artwork-Cache'),'local',
      'skipped background work must never delay or deny a cached cover');
    await response.text();
  }
  assert.equal(vm.runInContext('artworkRefreshing.size',context),0,
    'all bounded background slots are released after completion');
  console.log('PWA.15.17 low-priority bounded background refresh contract PASS');

  clock+=24*60*60*1000+1;
  await proof();
  const beforeOldArtwork = imageReads;
  assert.equal((await image(url,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local',
    'even an aged cover paints from local cache before background revalidation');
  assert.equal(imageReads,beforeOldArtwork+1,'aged artwork revalidates in the background');
  assert.equal((await image(url,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  const epg = 'https://suite.test'+prefix+'/api/epg/cache/artwork?backend=default&channelId=C-1&eventId=17';
  const epgDetail = epg.replace('/artwork?', '/metadata/image?')+'&kind=preferred&index=0';
  const originalTag = tag, originalContent = content;
  const epgTag = '"vsr-'+'4'.repeat(64)+'"';
  tag=epgTag; content='x'.repeat(414*1024);
  await image(epg,'tab-a');
  assert.notEqual((await image(epg,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local', 'recording proof is not EPG authorization');
  await image(epgDetail);
  epgAuthorized=true; recordingAuthorized=false;
  await proof();
  const epgReads = imageReads;
  assert.equal((await image(epg,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local','canonical CSS Hero image uses current EPG proof');
  const detail = await image(epgDetail,'tab-a');
  assert.equal(detail.headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  assert.equal((await detail.text()).length,414*1024);
  assert.equal(imageReads,epgReads);
  assert.notEqual((await image(epg,'other-tab')).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  tag=originalTag; content=originalContent;
  assert.notEqual((await image(url,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local','EPG proof is not recording authorization');
  assert(measurement('tab-a').counters.missingProofOtherKind > 0,
    'an EPG-only proof must not authorize a recording poster, with cause counted');
  tag=epgTag; content='x'.repeat(414*1024);
  clock+=30001;
  assert.equal((await image(epg,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local',
    'EPG artwork also has no short-lived extra proof');
  for (const route of ['/api/epg/cache/now-next-artwork', '/api/v1/browser/epg/now-next', '/api/v1/browser/epg/now-next-artwork']) {
    await proof('tab-a','https://suite.test'+prefix+route+'?backend=default&channelIds=C-1');
    assert.equal((await image(epg,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  }
  assert.equal((await image(epg,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  clock+=5*60*1000+1;
  await proof();
  const beforeRefresh=imageReads;
  assert.equal((await image(epg,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  assert.equal(imageReads,beforeRefresh+1,'stale EPG image refreshes in background');
  const oversized=epg.replace('eventId=17','eventId=18'); content='x'.repeat(1024*1024+1);
  tag='"vsr-'+'5'.repeat(64)+'"';
  await image(oversized);
  assert.notEqual((await image(oversized,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  for (const bad of [epg+'&token=bad',epg+'&eventId=18',epg.replace('backend=','%62ackend='),
    epg.replace('C-1',''),epg+'&variant=full',epgDetail.replace('index=0','index=-1'),epg.replace('suite.test','other.test')]) {
    const req=new Request(bad); Object.defineProperty(req,'destination',{value:'image'});
    assert.equal(invoke('artworkRequest',[req]),false);
  }
  tag=originalTag; content=originalContent; epgAuthorized=false; recordingAuthorized=true;
  await proof();
  status=403;
  await proof(); status=200;
  assert.notEqual((await image(url,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  await proof();
  listeners.message({data:{type:'vdr-suite-artwork-proof-reset'}});
  assert.notEqual((await image(url,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  await proof();
  const selected = 'https://suite.test'+prefix+'/api/backends/default/settings/series-artwork/image?seriesKey=folder%3Aseries&revision=7&variant=home';
  await image(selected);
  const selectedReads = imageReads;
  assert.equal((await image(selected,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  assert.equal(imageReads,selectedReads,'selected cover uses the existing scoped cache');
  assert.notEqual((await image(selected,'other-tab')).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  for (const bad of [selected.replace('/image?','/candidate-image?'),
    selected.replace('&variant=home',''), selected.replace('revision=7','revision=0'),
    selected+'&revision=8',selected+'&token=secret',
    selected.replace('/default/','/default/nested/'),selected.replace('suite.test','other.test')]) {
    const req = new Request(bad); Object.defineProperty(req,'destination',{value:'image'});
    assert.equal(invoke('artworkRequest',[req]),false);
  }
  const changed = new Request('https://suite.test'+prefix+'/api/backends/default/settings/series-artwork',{method:'POST'});
  listeners.fetch({request:changed,respondWith:p=>{result=p;}}); await result;
  await proof();
  const afterChange = imageReads;
  assert.equal((await image(url,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local','ordinary covers survive a series mutation');
  assert.equal(imageReads,afterChange);
  assert.notEqual((await image(selected,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local','same revision cannot reuse pre-mutation bytes');
  assert.equal(imageReads,afterChange+1);
  await proof();
  const beforeSession = imageReads, beforeProofs = proofReads;
  listeners.fetch({request:logout,respondWith:p=>{result=p;}}); await result;
  assert(stores.size > 0, 'normal logout retains media, not proof');
  const login = new Request('https://suite.test'+prefix+'/api/security/browser-sessions',{method:'POST'});
  listeners.fetch({request:login,respondWith:p=>{result=p;}}); await result;
  assert.equal(imageReads,beforeSession,'session mutations add no image requests');
  assert.equal(proofReads,beforeProofs,'session mutations add no proof reads');
  await proof();
  const warmed = await image(url,'tab-a');
  assert.equal(warmed.headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  assert.equal(imageReads,beforeSession,'same-scope re-login reuses a fresh cover without HTTP');
  const pendingBoundary=[];
  listeners.message({data:{type:'vdr-suite-artwork-session-boundary'},waitUntil:p=>pendingBoundary.push(p)});
  await Promise.all(pendingBoundary);
  assert.notEqual((await image(url,'tab-a')).headers.get('X-VDR-Suite-Artwork-Cache'),'local',
    'old document proof cannot serve a local image after the boundary');
  await proof();

  // PWA.15.19: the *incoming* browser priority hint is observed, but
  // missing browser support is explicitly counted as unknown. Nothing
  // about scope, cache reuse or actual HTTP scheduling is inferred.
  const priorityBefore = {...measurement('tab-a').counters};
  for (const [priorityHint, recordingId] of [['high',901101],['low',901102],
    ['auto',901103],[undefined,901104]]) {
    await image(url.replace('recordingId=7','recordingId='+recordingId),
      'tab-a',priorityHint);
  }
  const priorityAfter = measurement('tab-a').counters;
  for (const [field, difference] of [['foregroundPriorityHigh',1],
    ['foregroundPriorityLow',1],['foregroundPriorityAuto',1],
    ['foregroundPriorityUnknown',1],['backgroundRefreshes',0]]) {
    assert.equal(priorityAfter[field]-priorityBefore[field],difference,
      field+' must only reflect the corresponding incoming browser request');
  }
  assert.equal(priorityAfter.foregroundHttpSamples-priorityBefore.foregroundHttpSamples,4);
  assert(!JSON.stringify(priorityAfter).includes('recordingId') &&
    !JSON.stringify(priorityAfter).includes('https://'),
    'priority diagnostics must not disclose image URLs or IDs');
  console.log('PWA.15.19 incoming HTTP priority classification PASS');

  // PWA.15.20: first unproven image precedes an accepted readback.
  // Only durations are reported; the internal wall-clock start must stay
  // absent from the diagnostic payload.
  const unprovenUrl = url.replace('recordingId=7','recordingId=901105');
  await image(unprovenUrl, 'timing-tab');
  const withoutProof = measurement('timing-tab').counters;
  assert.equal(withoutProof.missingProofBeforeAcceptedRead, 1);
  assert.equal(withoutProof.candidateLookupSamples, 1,
    'unproven first-use candidate lookup is measured separately from HTTP');
  assert.equal(withoutProof.firstProofGapSamples, 0,
    'no accepted readback means no reported first-proof gap yet');
  clock += 80;
  proofDelay = 17;
  await proof('timing-tab');
  proofDelay = 0;
  const withProof = measurement('timing-tab').counters;
  assert.equal(withProof.proofHttpSamples, 1);
  assert(withProof.proofHttpTotalMs >= 17,
    'real proof HTTP readback duration is recorded');
  assert.equal(withProof.firstProofGapSamples, 1);
  assert(withProof.firstProofGapTotalMs >= 97,
    'first unproven image -> accepted proof gap includes prior HTTP overlap');
  assert(!Object.keys(withProof).some(key => key.includes('UnprovenArtworkAt')),
    'internal first-miss timestamp must not be exported');
  assert.equal((await image(unprovenUrl,'timing-tab')).headers.get('X-VDR-Suite-Artwork-Cache'),
    'local', 'normal authorized cache behavior remains unchanged');
  // PWA.15.23: distinguish a snapshot that the controlling worker actually
  // observed from one that was already completed before the worker's first
  // image event. Uptime is relative only; no absolute timestamps or IDs.
  const firstUnprovenState = measurement('timing-tab').counters;
  assert.equal(firstUnprovenState.proofReadsAtFirstImage,0);
  assert.equal(firstUnprovenState.acceptedProofsAtFirstImage,0);
  assert.equal(firstUnprovenState.snapshotProofReads,1);
  assert.equal(firstUnprovenState.snapshotProofAccepted,1);
  assert.equal(firstUnprovenState.otherProofReads,0);
  assert(firstUnprovenState.firstImageWorkerUptimeMs >= 0);
  assert(firstUnprovenState.firstProofWorkerUptimeMs >= firstUnprovenState.firstImageWorkerUptimeMs);
  assert(firstUnprovenState.firstAcceptedProofWorkerUptimeMs >= firstUnprovenState.firstProofWorkerUptimeMs);
  await proof('proof-first-tab');
  const proofFirstUrl = url.replace('recordingId=7','recordingId=901106');
  await image(proofFirstUrl,'proof-first-tab');
  const proofFirst = measurement('proof-first-tab').counters;
  assert.equal(proofFirst.proofReadsAtFirstImage,1);
  assert.equal(proofFirst.acceptedProofsAtFirstImage,1);
  assert.equal(proofFirst.snapshotProofReads,1);
  assert.equal(proofFirst.snapshotProofAccepted,1);
  assert.equal(proofFirst.missingProofBeforeAcceptedRead,0);
  assert(!Object.keys(proofFirst).some(key => /At$|Url|clientId|partition/i.test(key)),
    'export only relative uptime durations and route-level counters');
  assert(!JSON.stringify(proofFirst).includes('https://'));
  console.log('PWA.15.23 worker proof ordering and relative lifetime counters PASS');

  // Public Home projections already carry the same server-issued partition.
  // Use the real worker fetch handler and prove no second artwork HTTP read.
  partition=scopeA; tag=tagA; recordingAuthorized=true; epgAuthorized=false;
  const publicRoot = 'https://suite.test'+prefix+'/api/v1/';
  const publicProofImage = 'https://suite.test'+prefix+'/recording-artwork/default/'+'e'.repeat(32)+'?variant=home';
  await image(publicProofImage);
  for (const [index, target] of [
    'recordings?backendId=default&view=movies&limit=30',
    'recordings?backendId=default&view=new&limit=12',
    'recordings?backendId=default&view=folders&limit=1',
    'genres?backendId=default',
    'genres/recordings?backendId=default&genreId=series'
  ].entries()) {
    const tab = 'public-proof-'+index;
    await proof(tab,publicRoot+target);
    const readsBefore=imageReads;
    assert.equal((await image(publicProofImage,tab)).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
    assert.equal(imageReads,readsBefore,'public Home proof must not add an artwork request');
  }
  for (const target of [
    'recordings?backendId=default',
    'recordings?backendId=default&view=movies&view=new',
    'recordings?backendId=default&backendId=other&view=new',
    'recordings?backendId=default&backend=other&view=new',
    'recordings?backend%49d=default&view=new',
    'genres?backendId=..',
    'genres/recordings?backendId=default&genreId=crime'
  ]) {
    const request = new Request(publicRoot+target,{credentials:'same-origin'});
    assert.equal(invoke('proofBackend',[request]),'','noncanonical read must not authorize artwork reuse');
  }
  recordingAuthorized=false;
  await proof('public-denied',publicRoot+'recordings?backendId=default&view=new');
  assert.notEqual((await image(publicProofImage,'public-denied')).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  // The public binary URLs participate in the same cache, not a second store.
  recordingAuthorized=true; epgAuthorized=true;
  await proof('public-images');
  const publicPoster = publicRoot+'recordings/rec_'+'a'.repeat(32)+'/artwork/'+'b'.repeat(32)+'?backendId=default&variant=home';
  const publicEpg = publicRoot+'epg/artwork?backendId=default&channelId=C-1&eventId=42&variant=home';
  const publicPreferred = publicEpg.replace('/artwork?', '/preferred-artwork?');
  for (const address of [publicPoster, publicEpg, publicPreferred]) {
    await image(address,'public-images');
    const readsBefore=imageReads;
    assert.equal((await image(address,'public-images')).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
    assert.equal(imageReads,readsBefore,'warm public image does not require another HTTP read');
    for (const invalid of [address+'&backendId=other',address+'&variant=home',
        address+'&unknown=1',address.replace('&variant=home','')]) {
      const req=new Request(invalid,{credentials:'same-origin'});
      Object.defineProperty(req,'destination',{value:'image'});
      assert.equal(invoke('artworkRequest',[req]),false);
    }
  }
  // Production Home now starts with the Public-v1 snapshot. It must
  // admit both existing cache partitions before the later recording reads.
  const snapshotTab = 'public-snapshot-images';
  const publicSnapshot = publicRoot+'backends/default/snapshot';
  await proof(snapshotTab, publicSnapshot);
  const snapshotReadsBefore = imageReads;
  for (const address of [publicPoster, publicEpg, publicPreferred])
    assert.equal((await image(address,snapshotTab)).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  assert.equal(imageReads,snapshotReadsBefore,'public snapshot must restore warm recording and EPG artwork');
  assert.equal(measurement(snapshotTab).counters.snapshotProofReads,1);
  assert.equal(measurement(snapshotTab).counters.snapshotProofAccepted,1);
  assert.equal(measurement(snapshotTab).counters.imageHttpRequests,0);
  assert.equal(invoke('proofBackend',[new Request(publicSnapshot+'?backendId=other',{credentials:'same-origin'})]),'');
  recordingAuthorized=false; epgAuthorized=true;
  await proof(snapshotTab, publicSnapshot);
  assert.notEqual((await image(publicPoster,snapshotTab)).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  assert.equal((await image(publicEpg,snapshotTab)).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  await proof('public-images');
  assert.notEqual((await image(publicPoster,'public-images')).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  assert.equal((await image(publicEpg,'public-images')).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  console.log('Public-v1 Home cache proof and image parity PASS');
  console.log('PWA.15.20 proof readback and candidate lookup phases PASS');
  // Music needs its own enabled-provider proof; the warm cover is served
  // from the existing storage without an HTTP request on a new document.
  const musicCap='https://suite.test'+prefix+'/api/v1/addons/music/capabilities?backendId=default';
  const musicCover='https://suite.test'+prefix+'/api/v1/addons/music/artwork?backendId=default&trackId=17';
  content='x'.repeat(512*1024);tag=tagA;
  await image(musicCover,'music-first');
  musicAuthorized=true;
  await proof('music-next',musicCap);
  const musicBefore=imageReads;
  const warmMusic=await image(musicCover,'music-next');
  assert.equal(warmMusic.headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  assert.equal((await warmMusic.text()).length,512*1024);
  assert.equal(imageReads,musicBefore);
  musicAuthorized=false;
  await proof('music-next',musicCap);
  assert.notEqual((await image(musicCover,'music-next')).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
  assert(imageReads>musicBefore);
  for(const invalid of [musicCover+'&backendId=other',musicCover.replace('trackId=17','trackId=0'),musicCover+'&token=x']) {
    const req=new Request(invalid);Object.defineProperty(req,'destination',{value:'image'});
    assert.equal(invoke('artworkRequest',[req]),false);
  }
  console.log('MUSIC full-size scoped artwork reuse PASS');
  {
    musicAuthorized=true;recordingAuthorized=true;
    const musicTab='music-parallel';
    await proof(musicTab,musicCap);
    const coldA=musicCover.replace('trackId=17','trackId=18');
    const coldB=musicCover.replace('trackId=17','trackId=19');
    const musicWait={entered:deferred(),release:deferred()};
    holdImage=musicWait;
    const firstCold=image(coldA,musicTab);
    await musicWait.entered.promise;
    const beforeParallel=imageReads;
    const secondCold=image(coldB,musicTab);
    const cachedMusic=await image(musicCover,musicTab);
    assert.equal(cachedMusic.headers.get('X-VDR-Suite-Artwork-Cache'),'local');
    assert.equal(imageReads,beforeParallel,'distinct native miss stays queued while warm cover resolves');
    musicWait.release.resolve();
    await Promise.all([firstCold,secondCold]);
    assert.equal(imageReads,beforeParallel+1);
    const proofWait={entered:deferred(),release:deferred()};
    holdMusicProof=proofWait;
    const concurrentTab='music-proof-race';
    const slowProof=proof(concurrentTab,musicCap);
    await proofWait.entered.promise;
    await proof(concurrentTab,publicSnapshot);
    proofWait.release.resolve();await slowProof;
    const beforeRace=imageReads;
    assert.equal((await image(musicCover,concurrentTab)).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
    assert.equal(imageReads,beforeRace);
    // Older conflicting scope cannot replace a newer grant.
    const conflict={entered:deferred(),release:deferred()};
    holdMusicProof=conflict;
    const conflictTab='music-proof-conflict';
    const oldProof=proof(conflictTab,musicCap);
    await conflict.entered.promise;
    partition=partition===scopeA?scopeB:scopeA;
    await proof(conflictTab,publicSnapshot);
    conflict.release.resolve();await oldProof;
    assert.notEqual((await image(musicCover,conflictTab)).headers.get('X-VDR-Suite-Artwork-Cache'),'local');
    console.log('MUSIC warm cache bypass, serial native misses and concurrent scoped proof PASS');
  }
}
(async()=>{await run('');await run('/vdr-suite');console.log('PWA.3 artwork cache contract PASS');})().catch(e=>{console.error(e);process.exitCode=1;});
