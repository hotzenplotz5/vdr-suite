'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const path = require('node:path');
const frames = [];
const window = {innerWidth: 800, innerHeight: 600, requestAnimationFrame: cb => frames.push(cb)};
vm.runInNewContext(fs.readFileSync(path.join(__dirname, '..', 'home-recording-discovery.js'), 'utf8'), {window});
const prioritize = window.VdrSuiteHomeRecordingDiscovery.prioritizeVisibleArtwork;
const image = (left, top, connected = true) => ({isConnected:connected, complete:false, loading:'lazy', getBoundingClientRect:()=>({left,top,right:left+100,bottom:top+150,width:100,height:150})});
const visible = image(15,20), offscreen = image(820,20), detached = image(15,20,false);
const extras = Array.from({length:15}, () => image(15,20));
for (const i of [visible,offscreen,detached,...extras]) prioritize(i);
assert.equal(frames.length,1);
frames.shift()();
assert.equal(visible.fetchPriority,'high');
assert.equal(visible.loading,'eager');
assert.equal(offscreen.loading,'lazy');
assert.equal(detached.loading,'lazy');
assert.equal(extras.filter(i=>i.fetchPriority==='high').length,11);
console.log('PWA.3 visible-first artwork contract PASS');

const prioritizeRail = window.VdrSuiteHomeRecordingDiscovery.prioritizeInlineRailArtwork;
const visibleRailImage = image(120, 40);
const next = [image(510,40), image(620,40), image(730,40), image(840,40), image(900,40)];
const far = image(1300,40);
const hidden = image(200,610);
const rail = {isConnected:true, getBoundingClientRect:()=>({left:100,top:0,right:500,bottom:300}),
  querySelectorAll:()=>[visibleRailImage,...next,far,hidden]};
prioritizeRail(rail); prioritizeRail(rail);
assert.equal(frames.length,1);
frames.shift()();
assert.equal(visibleRailImage.fetchPriority,'high');
assert.equal(next.filter(i=>i.fetchPriority==='low').length,0,
  'PWA.15.10: do not start speculative rail loads while a visible cover is pending');
assert(next.every(i=>i.loading==='lazy'),
  'clipped rail cards remain native lazy until current viewport settles');
visibleRailImage.complete=true;
prioritizeRail(rail); frames.shift()();
assert.equal(next.filter(i=>i.fetchPriority==='low').length,4,
  'adjacent warmup still runs on later rail demand after visible cover completes');
assert.equal(next[4].loading,'lazy');
assert.equal(far.loading,'lazy');
assert.equal(hidden.loading,'lazy');
// A formerly speculative image becomes visible on scrolling: promote it.
next[0].getBoundingClientRect=()=>({left:120,top:20,right:220,bottom:170,width:100,height:150});
window.navigator={connection:{saveData:true}};
prioritizeRail(rail); frames.shift()();
assert.equal(next[0].fetchPriority,'high');
assert.equal(next[4].loading,'lazy');
const removed = image(120,20);
prioritizeRail({isConnected:false,querySelectorAll:()=>[removed]}); frames.shift()();
assert.equal(removed.loading,'lazy');
console.log('PWA.14 inline rail visible and bounded lookahead artwork contract PASS');


// Cold Home: do not start image network traffic for horizontally or vertically
// clipped cards. The real scroll ancestor intersection fires on demand.
const deferred = [];
let observerInstance;
class FakeArtworkIntersectionObserver {
  constructor(callback, options) {
    this.callback = callback; this.options = options; this.targets = new Set();
    observerInstance = this; deferred.push(this);
  }
  observe(target) { this.targets.add(target); }
  unobserve(target) { this.targets.delete(target); }
  notify(target, isIntersecting) {
    this.callback([{target, isIntersecting}]);
  }
}
const deferredWindow = {IntersectionObserver: FakeArtworkIntersectionObserver};
vm.runInNewContext(fs.readFileSync(path.join(__dirname, '..', 'home-recording-discovery.js'), 'utf8'), {window:deferredWindow});
const assignArtwork = deferredWindow.VdrSuiteHomeRecordingDiscovery.deferHomeArtworkImage;
const deferredFirst = {src:'',loading:'lazy',getBoundingClientRect(){ return {left:0,right:100,top:0,bottom:100}; }};
const deferredSecond = {src:'',loading:'lazy',getBoundingClientRect(){ return {left:100,right:200,top:0,bottom:100}; }};
assignArtwork(deferredFirst, '/api/cover-one?variant=home');
assignArtwork(deferredSecond, '/api/cover-two?variant=home');
assert.equal(deferred.length, 1, 'one shared IntersectionObserver per Home document');
assert.equal(observerInstance.options.rootMargin, '120px 0px');
assert.equal(deferredFirst.src, '', 'offscreen posters have no request URL yet');
assert.equal(deferredSecond.src, '', 'offscreen posters stay unrequested');
observerInstance.notify(deferredFirst, false);
assert.equal(deferredFirst.src, '', 'nonintersecting cards stay deferred');
observerInstance.notify(deferredFirst, true);
assert.equal(deferredFirst.src, '/api/cover-one?variant=home');
assert.equal(deferredSecond.src, '');
assert.equal(observerInstance.targets.has(deferredFirst), false);
observerInstance.notify(deferredSecond, true);
assert.equal(deferredSecond.src, '/api/cover-two?variant=home');
assert.equal(observerInstance.targets.size, 0);
const withoutGeometry = {src:''};
assignArtwork(withoutGeometry, '/cover-no-geometry');
assert.equal(withoutGeometry.src, '/cover-no-geometry',
  'legacy/render-test image nodes without geometry use the ordinary image path');
const withoutObserver={};
vm.runInNewContext(fs.readFileSync(path.join(__dirname, '..', 'home-recording-discovery.js'), 'utf8'), {window:withoutObserver});
const fallbackImage={src:''};
withoutObserver.VdrSuiteHomeRecordingDiscovery.deferHomeArtworkImage(fallbackImage, '/cover-fallback');
assert.equal(fallbackImage.src, '/cover-fallback', 'unsupported browsers retain the ordinary native artwork path');
const sourceFiles=['home-recording-discovery.js','home-recording-discovery-bootstrap.js','home-recently-watched.js'];
for(const sourceFile of sourceFiles){
  const code = fs.readFileSync(path.join(__dirname, '..', sourceFile), 'utf8');
  assert(code.includes('deferHomeArtworkImage('), sourceFile+' must defer its canonical Home artwork requests');
}
console.log('PWA.15 cold Home artwork demand-first contract PASS');
// PWA.15.8: priority is fixed at the moment src starts the native request.
// The IO lookahead can report near images before visible ones; clipped
// images must not compete at high priority with the first visible posters.
const started = [];
let demandObserver;
class DemandObserver {
  constructor(callback, options) { this.callback = callback; this.options = options; }
  observe() {}
  unobserve() {}
  notify(entries) { this.callback(entries); }
}
const priorityWindow = {
  innerWidth: 800, innerHeight: 600,
  requestAnimationFrame() {},
  IntersectionObserver: class extends DemandObserver {
    constructor(callback, options) {
      super(callback, options); demandObserver = this;
    }
  }
};
vm.runInNewContext(fs.readFileSync(path.join(__dirname, '..', 'home-recording-discovery.js'), 'utf8'),
  {window: priorityWindow});
const requestPoster = priorityWindow.VdrSuiteHomeRecordingDiscovery.deferHomeArtworkImage;
const clippedRail = {
  getBoundingClientRect() { return {left:100,top:0,right:500,bottom:400}; }
};
function pendingPoster(id, left, top, rail) {
  const node = {
    isConnected: true, complete: false, loading:'lazy',
    closest() { return rail || null; },
    getBoundingClientRect() {
      return {left,top,right:left+100,bottom:top+150,width:100,height:150};
    }
  };
  let src = '';
  Object.defineProperty(node, 'src', {
    get() { return src; },
    set(value) {
      src = value;
      started.push({id,priority:this.fetchPriority,loading:this.loading});
    }
  });
  requestPoster(node, '/art/' + id + '?variant=home');
  return node;
}
const nearFirst = pendingPoster('near', 515, 10, clippedRail);
const firstVisible = pendingPoster('visible', 150, 10, clippedRail);
const belowViewport = pendingPoster('below', 180, 625, null);
const notIntersecting = pendingPoster('offscreen', 1200, 10, clippedRail);
assert.equal(started.length, 0, 'no speculative artwork network requests before IO demand');
demandObserver.notify([
  {target:nearFirst,isIntersecting:true},
  {target:belowViewport,isIntersecting:true},
  {target:notIntersecting,isIntersecting:false},
  {target:firstVisible,isIntersecting:true}
]);
assert.deepEqual(started.map(entry => entry.id), ['visible','near','below'],
  'real viewport request must be initiated before horizontal and vertical lookahead');
assert.deepEqual(started.map(entry => entry.priority), ['high','low','low'],
  'clipped and below-viewport artwork must not use high request priority');
assert.equal(started[0].loading, 'eager',
  'first visible img must be eager before the browser sees its src');
assert.equal(started[1].loading, 'lazy', 'lookahead retains normal lazy loading');
assert.equal(notIntersecting.src, '', 'nonintersecting artwork remains unrequested');
assert.equal(firstVisible.src, '/art/visible?variant=home');
assert.equal(demandObserver.options.rootMargin, '120px 0px');
console.log('PWA.15.8 cold Home request-time artwork priority contract PASS');

// PWA.15.10.1: deferred near-rail artwork has no src. When visible covers
// complete, the existing rAF rail owner must actually start low-priority
// image requests ahead of a horizontal swipe, not merely set loading=eager.
const aheadFrames = [];
let aheadObserver;
const aheadWindow = {innerWidth:800,innerHeight:600,
  requestAnimationFrame: fn => aheadFrames.push(fn),
  IntersectionObserver:class {
    constructor(callback,options){this.callback=callback;this.options=options;this.targets=new Set();aheadObserver=this;}
    observe(node){this.targets.add(node);}
    unobserve(node){this.targets.delete(node);}
    notify(entries){this.callback(entries);}
  }};
vm.runInNewContext(fs.readFileSync(path.join(__dirname,'..','home-recording-discovery.js'),'utf8'),{window:aheadWindow});
const aheadDiscovery=aheadWindow.VdrSuiteHomeRecordingDiscovery;
const aheadStarts=[];
const aheadRail={isConnected:true,
  getBoundingClientRect(){return {left:100,right:500,top:0,bottom:300};},
  querySelectorAll(){return [aheadVisible,aheadNearOne,aheadNearTwo,aheadFar];}};
function aheadImage(id,left){
  const callbacks={};let src='';
  const node={isConnected:true,complete:false,naturalWidth:0,loading:'lazy',
    closest(){return aheadRail;},
    addEventListener(type,callback){callbacks[type]=callback;},
    getBoundingClientRect(){return {left,right:left+100,top:20,bottom:170,width:100,height:150};},
    triggerLoad(){if(callbacks.load)callbacks.load();}};
  Object.defineProperty(node,'src',{get(){return src;},set(value){
    src=value; aheadStarts.push({id,priority:this.fetchPriority,loading:this.loading});
  }});
  aheadDiscovery.deferHomeArtworkImage(node,'/art/'+id+'?variant=home');
  return node;
}
const aheadVisible=aheadImage('visible',140);
const aheadNearOne=aheadImage('near-1',510);
const aheadNearTwo=aheadImage('near-2',650);
const aheadFar=aheadImage('far',1400);
aheadObserver.notify([{target:aheadVisible,isIntersecting:true}]);
while(aheadFrames.length)aheadFrames.shift()();
assert.deepEqual(aheadStarts.map(x=>x.id),['visible']);
aheadDiscovery.prioritizeInlineRailArtwork(aheadRail);
aheadFrames.shift()();
assert.equal(aheadNearOne.src,'',
  'not-yet-loaded viewport poster must prevent extra speculative requests');
aheadVisible.complete=true;aheadVisible.naturalWidth=100;
aheadVisible.triggerLoad(); // no scroll event needed for initial preload
assert.equal(aheadFrames.length,1);
aheadFrames.shift()();
assert.deepEqual(aheadStarts.map(x=>x.id),['visible','near-1','near-2'],
  'two near-rail deferred src values are assigned after visible load');
assert.deepEqual(aheadStarts.slice(1).map(x=>x.priority),['low','low']);
assert(aheadStarts.slice(1).every(x=>x.loading==='eager'),
  'warmup really requests adjacent posters, rather than only setting priority');
assert.equal(aheadFar.src,'','far unseen poster is still deferred');
assert.equal(aheadObserver.targets.has(aheadNearOne),false,
  'prefetched node is unobserved, preventing duplicate src assignment');
aheadObserver.notify([{target:aheadNearOne,isIntersecting:true}]);
assert.equal(aheadStarts.filter(x=>x.id==='near-1').length,1);
console.log('PWA.15.10.1 bounded near-rail src prewarm after visible load contract PASS');




// PWA.15.11 directional lookahead: exercise the same exported production
// coordinator and actual scroll geometry, including pending deferred src.
function scrollScene(initial){
  const frames=[],starts=[];
  let clock=50;
  const rail={isConnected:true,scrollLeft:initial,clientWidth:400,
    getBoundingClientRect(){return {left:100,right:500,top:0,bottom:350};},
    querySelectorAll(){return posters;}};
  const env={innerWidth:800,innerHeight:600,performance:{now(){return clock;}},
    requestAnimationFrame(fn){frames.push(fn);},
    IntersectionObserver:class{observe(){} unobserve(){}}};
  vm.runInNewContext(fs.readFileSync(path.join(__dirname,'..','home-recording-discovery.js'),'utf8'),{window:env});
  const discovery=env.VdrSuiteHomeRecordingDiscovery;
  function make(index){
    const callbacks={};let src='';
    const img={isConnected:true,complete:false,naturalWidth:0,loading:'lazy',
      closest(){return rail;},addEventListener(t,cb){callbacks[t]=cb;},
      getBoundingClientRect(){
        const left=160+110*index-rail.scrollLeft;
        return {left,right:left+100,top:20,bottom:170,width:100,height:150};
      },
      finish(){this.complete=true;this.naturalWidth=100;if(callbacks.load)callbacks.load();}};
    Object.defineProperty(img,'src',{get(){return src;},set(url){
      assert.equal(src,'','duplicate src start for '+index);
      src=url;starts.push({index,priority:this.fetchPriority,loading:this.loading});
    }});
    discovery.deferHomeArtworkImage(img,'/art/'+index+'?variant=home');
    return img;
  }
  const posters=Array.from({length:32},(_,i)=>make(i));
  const drain=()=>{while(frames.length)frames.shift()();};
  const completeOutstanding=()=>{
    starts.filter(x=>!posters[x.index].complete).forEach(x=>posters[x.index].finish());
    drain();
  };
  const schedule=()=>{discovery.prioritizeInlineRailArtwork(rail);drain();};
  return {rail,starts,posters,schedule,drain,completeOutstanding,advance(ms){clock+=ms;}};
}
const rightScene=scrollScene(0);
rightScene.schedule();
assert(rightScene.starts.length>=3);
assert(rightScene.starts.every(x=>x.priority==='high'),
  'initial visible requests precede speculation');
assert.equal(rightScene.posters[4].src,'','cold viewport remains protected');
rightScene.completeOutstanding();
assert(rightScene.starts.some(x=>x.index===4 && x.priority==='low'));
assert.equal(rightScene.posters[20].src,'','no full-collection initial loading');
rightScene.completeOutstanding();
const beforeRight=rightScene.starts.length;
rightScene.rail.scrollLeft=500;rightScene.schedule();
assert(rightScene.starts.some(x=>x.index>=9),
  'fast right scroll anticipates upcoming posters');
assert(rightScene.starts.slice(beforeRight).every(x=>x.index<18),
  'right lookahead remains within two visible widths');
assert.equal(rightScene.posters[25].src,'','far image remains deferred');
rightScene.schedule();
assert.equal(new Set(rightScene.starts.map(x=>x.index)).size,rightScene.starts.length,
  'repeat scheduling never reassigns src');
assert(rightScene.posters[4].complete && rightScene.posters[4].src,
  'loaded covers survive scrolling');
const leftScene=scrollScene(900);
leftScene.schedule();leftScene.completeOutstanding();leftScene.completeOutstanding();
leftScene.rail.scrollLeft=500;leftScene.schedule();
assert(leftScene.starts.some(x=>x.index===4 && x.priority==='high'),
  'newly visible images are started at high priority on reversal');
assert(leftScene.starts.some(x=>x.index===3 && x.priority==='low'),
  'reverse motion prefetches earlier left-hand cards');
assert.equal(leftScene.posters[25].src,'','left lookahead stays bounded');
assert.equal(new Set(leftScene.starts.map(x=>x.index)).size,leftScene.starts.length);
console.log('PWA.15.11 directional, rapid scroll, request reuse and bounded prefetch PASS');

// PWA.15.14: pending lookahead images that become visible must no longer
// occupy speculative slots while the user scrolls toward the next covers.
const demandScene = scrollScene(0);
demandScene.schedule();
demandScene.completeOutstanding(); // first viewport finishes; adjacent warmup begins
demandScene.schedule(); // fill another speculative slot, leave requests pending
const beforeDemandScroll = demandScene.starts.length;
assert(demandScene.starts.some(x => x.index === 4 && x.priority === 'low'));
assert.equal(demandScene.posters[4].complete, false);
demandScene.rail.scrollLeft = 500;
demandScene.schedule();
const demandAhead = demandScene.starts.slice(beforeDemandScroll)
  .filter(x => x.index >= 9 && x.priority === 'low');
assert(demandAhead.length >= 3,
  'visible pending prefetch must release lookahead slots for the next low-priority posters');
assert.equal(new Set(demandScene.starts.map(x => x.index)).size, demandScene.starts.length,
  'promoting a prefetched image must never assign the same src again');
console.log('PWA.15.14 scroll-demand prefetch budget release PASS');

// PWA.15.15: a smooth swipe has small per-frame distances but high
// velocity. Prewarm farther down its direction, using the same bounded
// coordinator and never loading the entire collection.
function settleInitial(scene) {
  scene.schedule();
  scene.completeOutstanding(); // initial viewport
  scene.completeOutstanding(); // first near-rail prefetch batch
  scene.completeOutstanding(); // remaining cold 1.5-width lookahead
}
const smoothScene=scrollScene(0);
settleInitial(smoothScene);
assert.equal(smoothScene.posters[12].src,'',
  'an untouched cold Home must not prefetch three screens ahead');
const beforeSmooth=smoothScene.starts.length;
smoothScene.advance(16);
smoothScene.rail.scrollLeft=18; // 1125px/s, but < half a rail width per frame
smoothScene.schedule();
const smoothStarts=smoothScene.starts.slice(beforeSmooth);
assert(smoothStarts.some(x=>x.index>=12 && x.priority==='low'),
  'a fast smooth swipe must begin covers beyond the previous 2-width bound');
assert(smoothStarts.length<=4,'no more than four new speculative starts per frame');
assert(smoothScene.starts.filter(x=>!smoothScene.posters[x.index].complete).length<=6,
  'no more than six outstanding speculative image requests');
assert.equal(smoothScene.posters[25].src,'',
  'even a fast swipe does not request distant posters');
const slowScene=scrollScene(0);
settleInitial(slowScene);
const beforeSlow=slowScene.starts.length;
slowScene.advance(1000);
slowScene.rail.scrollLeft=18;
slowScene.schedule();
const slowStarts=slowScene.starts.slice(beforeSlow);
assert(slowStarts.some(x=>x.index===9 && x.priority==='low'),
  'ordinary scrolling should start the next 2-width window');
assert.equal(slowScene.posters[12].src,'',
  'ordinary scrolling retains the smaller lookahead window');
assert.equal(new Set(smoothScene.starts.map(x=>x.index)).size,smoothScene.starts.length,
  'smooth scroll must never restart an assigned src');
console.log('PWA.15.15 velocity-aware, bounded directional prewarm PASS');

// PWA.15.25: use the actual four Home poster renderers, not only a
// source-level string assertion. A missing URL must never start HTTP; an
// image error changes the visual fallback only, without negative caching.
function artworkRenderer(sourceName, startName, stopName, bindingFactory, from) {
  const src=fs.readFileSync(path.join(__dirname,'..',sourceName),'utf8');
  const start=src.indexOf('  function '+startName+'(',from||0);
  const stop=src.indexOf('\n  function '+stopName+'(',start);
  assert(start>=0&&stop>start,sourceName+' renderer source exists');
  const harness=makeArtworkDoc();
  const bindings=bindingFactory(harness.doc);
  const fn=vm.runInNewContext(src.slice(start,stop)+'\n'+startName,
    bindings,{filename:sourceName+':'+startName});
  return {fn,harness};
}
function makeArtworkDoc(){
  const images=[];
  const doc={createElement(tag){
    const node={tagName:tag.toUpperCase(),className:'',textContent:'',children:[],
      listeners:{},parentNode:null,
      appendChild(child){child.parentNode=this;this.children.push(child);return child;},
      addEventListener(name,callback){this.listeners[name]=callback;},
      remove(){if(this.parentNode){
        this.parentNode.children=this.parentNode.children.filter(x=>x!==this);
        this.parentNode=null;
      }},
      fail(){if(this.listeners.error)this.listeners.error();}};
    if(tag==='img')images.push(node);
    return node;
  }};
  return {doc,images};
}
function assertNoArtwork(renderer,label){
  const {fn,harness}=renderer;
  const missing=fn({title:'Doku ohne Cover',posterUrl:''});
  assert.equal(missing.className,'media-home-discovery-artwork no-artwork',label+' no URL class');
  assert.equal(missing.textContent,'No Artwork',label+' missing artwork label');
  assert.equal(missing.children.length,0,label+' no image request for empty URL');
  const present=fn({title:'Doku mit Cover',posterUrl:'/image'});
  assert.equal(present.className,'media-home-discovery-artwork',label+' ordinary poster');
  assert.equal(present.children.length,1,label+' poster still uses native img');
  present.children[0].fail();
  assert.equal(present.className,'media-home-discovery-artwork no-artwork',label+' failed poster');
  assert.equal(present.textContent,'No Artwork',label+' failed poster text');
  assert.equal(present.children.length,0,label+' broken image removed');
  const retry=fn({title:'Doku mit Cover',posterUrl:'/image'});
  assert.equal(retry.children.length,1,label+' later render retries image, no negative cache');
  assert.equal(retry.className,'media-home-discovery-artwork');
  assert.equal(harness.images.length,2,label+' exactly two image attempts; none on missing URL');
}
const normalRenderer=artworkRenderer('home-recording-discovery.js',
  'createPosterArtwork','createArtwork',doc=>({
    doc,global:{},text:value=>String(value||''),publicPath:x=>x,homePreview:x=>x,
    deferHomeArtworkImage:(image,url)=>{image.src=url;},prioritizeVisibleArtwork:()=>{}
  }));
const normalWrap={fn:value=>normalRenderer.fn(value.title,value.posterUrl,value.title),
  harness:normalRenderer.harness};
assertNoArtwork(normalWrap,'discovery');
const bootstrapRenderer=artworkRenderer('home-recording-discovery-bootstrap.js',
  'createInlineArtwork','ensureRecordings2',doc=>({
    doc,global:{},recordingTitle:r=>r.title,recordingPosterUrl:r=>r.posterUrl,
    publicPath:x=>x
  }));
assertNoArtwork(bootstrapRenderer,'bootstrap inline');
const recentRenderer=artworkRenderer('home-recently-watched.js',
  'createArtwork','ensureRecordings2',doc=>({
    doc,global:{},title:item=>item.title,posterUrl:item=>item.posterUrl,
    publicPath:x=>x,homePreview:x=>x
  }));
assertNoArtwork(recentRenderer,'recently watched');
const movieSrc=fs.readFileSync(path.join(__dirname,'..','home-recently-watched.js'),'utf8');
const movieOffset=movieSrc.indexOf('  function posterUrl(recording)');
const movieRenderer=artworkRenderer('home-recently-watched.js',
  'createArtwork','createMovieCard',doc=>({
    doc,global:{},recordingTitle:r=>r.title,posterUrl:r=>r.posterUrl,
    publicPath:x=>x,homePreview:x=>x
  }),movieOffset);
assertNoArtwork(movieRenderer,'recent movies');
// Use the real helper and renderer code for a prefixed Public-v1 URL.
const helperWindow = {};
vm.runInNewContext(fs.readFileSync(path.join(__dirname,'..','platform/helpers.js'),'utf8'),{window:helperWindow});
const helpers = helperWindow.VdrSuiteFrontendHelpers;
const publicPoster = '/api/v1/recordings/rec_' + '1'.repeat(32) + '/artwork/' +
  'b'.repeat(32) + '?backendId=default';
const previewPoster = publicPoster + '&variant=home';
assert.equal(helpers.publicRecordingOriginalArtworkUrl(previewPoster), publicPoster);
assert.equal(helpers.publicRecordingOriginalArtworkUrl(publicPoster), '');
assert.equal(helpers.publicRecordingOriginalArtworkUrl('https://other.invalid' + previewPoster), '');
assert.equal(helpers.publicRecordingOriginalArtworkUrl(previewPoster + '&backendId=other'), '');
const publicBindings = doc=>({
  doc,global:helperWindow,text:value=>String(value||''),title:item=>item.title,
  recordingTitle:item=>item.title,posterUrl:item=>item.posterUrl,
  publicPath:x=>'/vdr-suite'+x,homePreview:helpers.homeArtworkPreviewUrl,
  deferHomeArtworkImage:(image,url)=>{image.src=url;},prioritizeVisibleArtwork:()=>{}
});
const publicDiscovery = artworkRenderer('home-recording-discovery.js',
  'createPosterArtwork','createArtwork',publicBindings);
const publicRecent = artworkRenderer('home-recently-watched.js',
  'createArtwork','ensureRecordings2',publicBindings);
const publicMovie = artworkRenderer('home-recently-watched.js',
  'createArtwork','createMovieCard',publicBindings,movieOffset);
for (const create of [
  item=>publicDiscovery.fn(item.title,item.posterUrl,'P'),
  item=>publicRecent.fn(item),
  item=>publicMovie.fn(item)
]) {
  const tile = create({title:'Chihiros Reise ins Zauberland',posterUrl:publicPoster});
  const image = tile.children[0];
  assert.equal(image.src,'/vdr-suite'+previewPoster);
  image.fail();
  assert.equal(tile.children[0],image,'one failed derivative must not remove the image');
  assert.equal(image.src,'/vdr-suite'+publicPoster,'same authorized original, not another identity');
  assert.equal(tile.className,'media-home-discovery-artwork');
  image.fail();
  assert.equal(tile.children.length,0,'no retry loop when original also fails');
  assert.equal(tile.textContent,'No Artwork');
}
const css=fs.readFileSync(path.join(__dirname,'..','style.css'),'utf8');
assert(css.includes('.media-home-discovery-artwork.no-artwork {') &&
  css.includes('background: #050505;') && css.includes('letter-spacing: .09em;'),
  'no-artwork class must show a styled black tile in the installed main stylesheet');
console.log('PWA.15.25 no-artwork fallback in all Home poster renderers PASS');

// PWA.15.25 compatibility: metadata refresh must preserve black fallback.
const updateMovie=artworkRenderer('home-recently-watched.js',
  'updateMovieCard','openRecording',doc=>({
    doc,recordingTitle:r=>r.title,posterUrl:r=>r.posterUrl,
    publicPath:x=>x,homePreview:x=>x,
    createArtwork:()=>{throw Error('unchanged URL must reuse artwork');},
    releaseYear:()=>2026
  }),movieOffset);
const noArtworkCard={
  __vdrSuiteMovieArtworkUrl:'',
  children:[
    {className:'media-home-discovery-artwork no-artwork',textContent:'No Artwork',children:[]},
    {children:[{textContent:'Doku alt'},{textContent:'2026'}]}
  ],
  dataset:{}
};
updateMovie.fn(noArtworkCard,{title:'Doku ohne Bild',posterUrl:''});
assert.equal(noArtworkCard.children[0].className,'media-home-discovery-artwork no-artwork');
assert.equal(noArtworkCard.children[0].textContent,'No Artwork',
  'reused missing-artwork card must preserve No Artwork on metadata refresh');
console.log('No Artwork survives recent-movie metadata refresh PASS');

// PWA.15.21-compatible on the fast PWA.15.17 owner: a nearby,
// clipped reverse-rail poster wins a slot over more distant forward
// candidates. This test does not rely on PWA.15.18's extra IO queue.
const compatibleFrames=[], compatibleStarts=[];
let compatibleClock=50, compatibleImages=[];
const compatibleWindow={
  innerWidth:800,innerHeight:600,
  performance:{now(){return compatibleClock;}},
  requestAnimationFrame(fn){compatibleFrames.push(fn);},
  IntersectionObserver:class{observe(){}unobserve(){}}
};
vm.runInNewContext(
  fs.readFileSync(path.join(__dirname,'..','home-recording-discovery.js'),'utf8'),
  {window:compatibleWindow});
const compatibleDiscovery=compatibleWindow.VdrSuiteHomeRecordingDiscovery;
const compatibleRail={
  isConnected:true,scrollLeft:0,clientWidth:400,
  getBoundingClientRect(){return {left:100,right:500,top:0,bottom:350};},
  querySelectorAll(){return compatibleImages;}
};
function compatiblePoster(id,left){
  let src='';
  const img={
    isConnected:true,complete:false,loading:'lazy',
    closest(){return compatibleRail;},
    addEventListener(){},
    getBoundingClientRect(){
      return {left,right:left+100,top:20,bottom:170,width:100,height:150};
    }
  };
  Object.defineProperty(img,'src',{get(){return src;},set(url){
    assert.equal(src,'','nearby preference cannot restart an artwork URL');
    src=url;compatibleStarts.push({id,priority:this.fetchPriority});
  }});
  compatibleDiscovery.deferHomeArtworkImage(img,'/art/'+id+'?variant=home');
  return img;
}
function runCompatibleRail(){
  compatibleDiscovery.prioritizeInlineRailArtwork(compatibleRail);
  while(compatibleFrames.length)compatibleFrames.shift()();
}
runCompatibleRail(); // establish old scroll position
compatibleImages=[
  compatiblePoster('far-forward',660),
  compatiblePoster('near-behind',-10),
  compatiblePoster('farther-forward',800)
];
compatibleClock+=16;
compatibleRail.scrollLeft=18;
runCompatibleRail();
assert.equal(compatibleStarts[0].id,'near-behind',
  'a near-viewport image must be preferred to far forward speculation');
assert(compatibleStarts.every(x=>x.priority==='low'),
  'nearby speculation cannot demote true visible high-priority requests');
assert(compatibleStarts.length<=4,
  'the original four-start frame budget remains unchanged');
assert.equal(new Set(compatibleStarts.map(x=>x.id)).size,compatibleStarts.length,
  'nearby preference cannot create a duplicate artwork request');
console.log('PWA.15.21 compatible near-rail prefetch preference PASS');

// A completed fast swipe must not hold a three-width lookahead forever.
// Image completion triggers the existing coordinator (no new timer).
const compatibleIdle=scrollScene(0);
settleInitial(compatibleIdle);
compatibleIdle.advance(16);
compatibleIdle.rail.scrollLeft=18;
compatibleIdle.schedule();
const beforeIdle=compatibleIdle.starts.length;
assert(compatibleIdle.starts.slice(Math.max(0,beforeIdle-4)).some(x=>x.index>=12),
  'fast swipe must initially retain long directional lookahead');
compatibleIdle.advance(300);
compatibleIdle.completeOutstanding();
compatibleIdle.schedule();
assert(compatibleIdle.starts.slice(beforeIdle).every(x=>x.index<12),
  'after 300ms idle no new three-width prefetch may start');
assert.equal(new Set(compatibleIdle.starts.map(x=>x.index)).size,compatibleIdle.starts.length);
console.log('PWA.15.21 compatible fast-swipe idle decay PASS');


// Initial DOM batch: start visible images before either frame or IO callback.
// Detached, clipped and distant images stay under the existing observer.
const firstMicrotasks=[], firstFrames=[], firstStarts=[];
const firstWindow={innerWidth:800,innerHeight:600,
  queueMicrotask:fn=>firstMicrotasks.push(fn),
  requestAnimationFrame:fn=>firstFrames.push(fn),
  IntersectionObserver:class{observe(){} unobserve(){}}};
vm.runInNewContext(fs.readFileSync(path.join(__dirname,'..','home-recording-discovery.js'),'utf8'),{window:firstWindow});
const firstOwner=firstWindow.VdrSuiteHomeRecordingDiscovery;
assert.equal(firstWindow.VdrSuiteHomeArtwork.deferImage,firstOwner.deferHomeArtworkImage,
  'history uses the same artwork scheduler without owning discovery');
const firstRail={getBoundingClientRect:()=>({left:0,right:500,top:0,bottom:400})};
function firstPoster(id,left,top,connected){
  const node={isConnected:connected,complete:false,loading:'lazy',naturalWidth:0,
    closest:selector=>selector==='.media-home-continue-rail'?firstRail:null,
    getBoundingClientRect:()=>({left,right:left+100,top,bottom:top+150,width:100,height:150})};
  let url='';
  Object.defineProperty(node,'src',{get:()=>url,set(value){
    url=value;firstStarts.push({id,priority:node.fetchPriority,loading:node.loading});
  }});
  firstOwner.deferHomeArtworkImage(node,'/art/'+id);
  return node;
}
const firstMounted=firstPoster('visible',20,30,false);
const firstClipped=firstPoster('clipped',510,30,true);
const firstBelow=firstPoster('below',20,620,true);
firstPoster('detached',20,30,false);
firstMounted.isConnected=true;
assert.equal(firstMicrotasks.length,1,'one demand batch for newly mounted cards');
assert.equal(firstStarts.length,0);
firstMicrotasks.shift()();
assert.deepEqual(firstStarts,[{id:'visible',priority:'high',loading:'eager'}]);
assert.equal(firstClipped.src,'');assert.equal(firstBelow.src,'');
firstPoster('second-batch',30,40,true);
assert.equal(firstMicrotasks.length,0,'at most one early layout pass per frame');
while(firstFrames.length)firstFrames.shift()();
assert.deepEqual(firstStarts.map(x=>x.id),['visible','second-batch'],
  'later same-frame cards start without duplicate requests');

// Exact authorized preview handoff keeps the loaded native IMG. An unrelated
// identity, changed URL or incomplete source must never replace a live image.
function previewNode(url,complete=true){
  return {complete,naturalWidth:complete?100:0,alt:'',getAttribute:()=>url,
    __vdrSuiteHomePreviewError:()=>{},removeEventListener(){},addEventListener(t,fn){this.failure=fn;}};
}
function liveCard(id,url){
  const image={__vdrSuiteDeferredArtworkUrl:url,alt:id};
  const art={image,replaceChild(next,old){
    assert.equal(this.image,old);this.image=next;next.parentNode=this;old.parentNode=null;
  }};
  image.parentNode=art;
  return {id,image,art,querySelector:()=>art.image};
}
const known=previewNode('/art/match'),changed=previewNode('/art/old'),unfinished=previewNode('/art/pending',false);
const matched=liveCard('same','/art/match'),changedLive=liveCard('changed','/art/new'),
  pendingLive=liveCard('pending','/art/pending'),unrelated=liveCard('foreign','/art/match');
firstOwner.reuseHomePreviewArtwork(
  {children:[{querySelector:()=>known},{querySelector:()=>changed},{querySelector:()=>unfinished}]},
  {children:[matched,changedLive,pendingLive,unrelated]},
  [{id:'same'},{id:'changed'},{id:'pending'}],card=>card.id);
assert.equal(matched.art.image,known,'the already loaded preview IMG is retained');
assert.equal(matched.image.__vdrSuiteDeferredArtworkUrl,'','cancel unstarted duplicate');
assert.equal(known.alt,'same');
assert.equal(changedLive.art.image,changedLive.image);
assert.equal(pendingLive.art.image,pendingLive.image);
assert.equal(unrelated.art.image,unrelated.image);
known.failure();
assert.equal(matched.art.image,matched.image,'restore the original live renderer on image failure');
assert.equal(matched.image.__vdrSuiteDeferredArtworkUrl,'/art/match');
console.log('Home first-paint demand and exact preview handoff PASS');
