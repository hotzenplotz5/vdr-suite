'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),vm=require('node:vm');
class El{
  constructor(doc,tag){this.ownerDocument=doc;this.tagName=tag;this.children=[];this.dataset={};this.handlers={};this.textContent='';}
  appendChild(e){this.children.push(e);e.parentNode=this;return e;}
  append(...els){els.forEach(e=>this.appendChild(e));}
  replaceChildren(...els){this.children.forEach(e=>e.parentNode=null);this.children=[];this.append(...els);}
  setAttribute(k,v){this[k]=v;}
  removeAttribute(k){delete this[k];}
  pause(){this.paused=true;}
  play(){this.paused=false;return Promise.resolve();}
  load(){}
  addEventListener(k,f){(this.handlers[k]||=[]).push(f);}
  emit(k,event={}){for(const f of this.handlers[k]||[])f({preventDefault(){},...event});}
  contains(el){return this===el||this.children.some(e=>e.contains(el));}
  find(fn){if(fn(this))return this;for(const e of this.children){const found=e.find(fn);if(found)return found;}return null;}
  focus(){this.ownerDocument.activeElement=this;this.emit('focus');}
  remove(){if(this.parentNode){this.parentNode.children=this.parentNode.children.filter(e=>e!==this);this.parentNode=null;}}
}
const doc={createElement(tag){return new El(this,tag);},getElementById(id){return this.head.find(e=>e.id===id);}};
doc.head=doc.createElement('head');const host=doc.createElement('main'),window={};
vm.runInNewContext(fs.readFileSync('web/frontend/modules/music.js','utf8'),{window});
const flush=()=>new Promise(r=>setImmediate(r));
async function run(){
  const calls=[],handlers={},source={closed:false,addEventListener(k,f){handlers[k]=f;},close(){this.closed=true;}};
  let playback={mode:'playing',trackId:'9223372036854775807',title:'Current',artist:'Artist',positionAnchorMs:1000,durationMs:60000,selected:1,count:2,queueRevision:'1',libraryRevision:'1',scan:'idle'},fail=false;
  const api={
    getMusicPlayback:async o=>{calls.push(['state',o.backendId]);return {playback};},
    getMusicCatalog:async(kind,o)=>{calls.push([kind,o.backendId,{...o.query}]);if(fail)throw Error('offline');return kind==='lyrics'?{state:'ready',lines:[{timeMs:1000,text:'Line'}]}:kind==='albums'?{items:[{title:'Album',albumArtist:'Artist',albumId:'opaque',artworkTrackId:'5',trackCount:2}],more:true}:kind==='playlists'?{items:[{title:'Mix',playlistId:'opaque-list',trackCount:1}],more:false}:kind==='queue'?{queueRevision:playback.queueRevision,selected:1,items:[{title:'Queued',position:1}],more:false}:{items:[{title:'Song',trackId:'9223372036854775807',favorite:false}],more:false};},
    musicArtworkUrl:o=>'/art/'+o.query.trackId,
    playMusic:async(o,b)=>calls.push(['play',o.backendId,{...b},o.headers]),
    controlMusic:async(o,b)=>calls.push(['control',o.backendId,{...b},o.headers]),
    editMusic:async(o,b)=>calls.push(['edit',o.backendId,{...b},o.headers]),
    scanMusic:async(o,b)=>calls.push(['scan',o.backendId,{...b},o.headers])
  };
  const mounted=window.VdrSuiteMusic.mount(host,{api,backendId:'local',locale:'en',providerFeatures:{scan:true,catalog:true,catalogEdit:true,nativeControl:true,artwork:true,catalogPlay:true,albumIdentity:true,albumPlay:true,filteredAlbums:true,queue:true,lyrics:true},createSource:()=>source,mutationHeaders:()=>({'X-CSRF-Token':'fixture'})});
  const byText=t=>host.find(e=>e.tagName==='button'&&e.textContent===t);
  await flush();assert.equal(calls.filter(c=>c[0]==='albums').length,1);
  const album=byText('Album · Artist · 2 tracks');assert(album);album.focus();
  const playerCover=host.find(e=>e.tagName==='img'&&e.className==='suite-music-cover');
  const albumCover=host.find(e=>e.tagName==='img'&&e.className.includes('suite-music-album-preview'));
  assert.equal(playerCover.src,'/art/9223372036854775807','browsing albums cannot replace the playing track artwork');
  assert.equal(albumCover.src,'/art/5');
  const progress=host.find(e=>e.tagName==='progress');assert.equal(progress.value,1000);assert.equal(progress.max,60000);
  const transport=byText('Previous').parentNode.children.map(e=>e.textContent);
  assert.deepEqual(transport,['Previous','−10 s','Pause','Stop','+10 s','Next']);
  const views=byText('Player').parentNode.children.map(e=>e.textContent);
  assert.deepEqual(views,['Player','Lyrics','Cover','Music','Repeat','Shuffle']);
  album.emit('click');await flush();assert.equal(calls.at(-1)[2].albumId,'opaque');assert.equal(albumCover.hidden,true);
  byText('Song').emit('click');await flush();assert(calls.some(c=>c[0]==='play'&&c[2].trackId==='9223372036854775807'&&c[3]['X-CSRF-Token']==='fixture'));
  const count=calls.length;handlers.update({data:JSON.stringify({backendId:'other',changedDomains:['music']})});await flush();assert.equal(calls.length,count);
  byText('Queue').emit('click');await flush();assert(byText('▶ 1. Queued'));
  playback={...playback,queueRevision:'2'};handlers.update({data:JSON.stringify({backendId:'local',changedDomains:['music']})});await flush();assert.equal(calls.at(-1)[0],'queue');
  byText('Lyrics').emit('click');await flush();assert(host.find(e=>e.textContent==='0:01  Line'&&e['aria-current']==='true'));
  fail=true;handlers.resync({});await flush();assert(host.find(e=>e.textContent==='0:01  Line'),'retain successful lyrics on transient failure');
  fail=false;byText('Stop').emit('click');await flush();assert(calls.some(c=>c[0]==='control'&&c[2].action==='stop'));assert(byText('Song'),'stop restores library context');
  byText('Player').emit('click');await flush();
  byText('Cover').emit('click');await flush();assert.equal(host.children[0].dataset.musicView,'cover');
  byText('Stop').emit('click');await flush();assert(byText('Song'),'stop from cover/player returns to the preceding library');
  byText('Playlists').emit('click');await flush();
  const name=host.find(e=>e['aria-label']==='Playlist name');
  name.value='New mix';byText('Create playlist').emit('click');await flush();
  assert(calls.some(c=>c[0]==='edit'&&c[2].action==='createPlaylist'&&c[2].name==='New mix'&&c[3]['X-CSRF-Token']==='fixture'));
  name.value='Renamed';byText('Rename').emit('click');await flush();
  assert(calls.some(c=>c[0]==='edit'&&c[2].action==='renamePlaylist'&&c[2].playlistId==='opaque-list'&&c[2].name==='Renamed'));
  byText('Mix · 1 tracks').emit('click');await flush();name.value='Mix';
  byText('Add to playlist').emit('click');await flush();
  assert(calls.some(c=>c[0]==='edit'&&c[2].action==='appendTrack'&&c[2].trackId==='9223372036854775807'&&c[2].name==='Mix'));
  for(const [label,action] of [['Move up','moveUp'],['Move down','moveDown'],['Remove','removeTrack']]){
    byText(label).emit('click');await flush();assert(calls.some(c=>c[0]==='edit'&&c[2].action===action&&c[2].playlistId==='opaque-list'&&c[2].trackId==='9223372036854775807'));
  }
  byText('Playlists').emit('click');await flush();window.confirm=()=>true;
  byText('Delete').emit('click');await flush();assert(calls.some(c=>c[0]==='edit'&&c[2].action==='deletePlaylist'&&c[2].playlistId==='opaque-list'));
  byText('Update library').emit('click');await flush();
  assert(calls.some(c=>c[0]==='scan'&&c[2].action==='incremental'&&c[3]['X-CSRF-Token']==='fixture'));
  playback={...playback,scan:'running'};handlers.update({data:JSON.stringify({backendId:'local',changedDomains:['music']})});await flush();
  assert(host.find(e=>e.textContent==='Scan running'));
  byText('Cancel scan').emit('click');await flush();assert(calls.some(c=>c[0]==='scan'&&c[2].action==='cancel'));
  playback={...playback,scan:'cancelled'};handlers.update({data:JSON.stringify({backendId:'local',changedDomains:['music']})});await flush();
  assert(host.find(e=>e.textContent==='Scan cancelled'));
  byText('Full scan').emit('click');await flush();assert(calls.some(c=>c[0]==='scan'&&c[2].action==='full'));
  mounted.dispose();assert(source.closed);assert.equal(host.children.length,0);
  const before=calls.length;handlers.resync({});await flush();assert.equal(calls.length,before);
  const unsupported=window.VdrSuiteMusic.mount(host,{api,backendId:'local',locale:'en',providerFeatures:{scan:false,catalog:true}});await flush();
  assert.equal(byText('Update library'),null);byText('Tracks').emit('click');await flush();assert.equal(byText('Add to playlist'),null);assert.equal(byText('Queue'),null);assert.equal(byText('Lyrics'),null);unsupported.dispose();
  const noCatalog=window.VdrSuiteMusic.mount(host,{api,backendId:'local',locale:'en',providerFeatures:{nativeControl:true}});const noCatalogBefore=calls.length;await flush();assert.equal(byText('Albums'),null);assert.equal(byText('Tracks'),null);assert(calls.slice(noCatalogBefore).every(c=>c[0]==='state'));noCatalog.dispose();
  // Exercise the real administrator card, including exact revision and CSRF.
  const settingsHost=doc.createElement('section'), requests=[],notifications=[];
  doc.documentElement={lang:'en'};
  let intent={backendId:'local',revision:4,desiredEnabled:false,installationState:'present'};
  window.document=doc;window.CustomEvent=class {constructor(type,init){this.type=type;this.detail=init.detail;}};
  window.dispatchEvent=e=>notifications.push(e);
  window.VdrSuiteBrowserSession={restore:async()=>{},csrfHeaders:()=>({'X-CSRF-Token':'fixture'})};
  window.fetch=async(url,init)=>{
    requests.push({url,init});
    if(init.method==='POST') {assert.equal(url,'/api/v1/addons/music/activation');assert.equal(init.headers['X-CSRF-Token'],'fixture');
      const body=JSON.parse(init.body);assert.equal(body.expectedRevision,4);assert.equal(body.backendId,'local');
      intent={...intent,desiredEnabled:body.desiredEnabled,revision:5};
    }else assert.equal(url,'/api/v1/addons/music/activation?backendId=local');
    return {ok:true,status:200,text:async()=>JSON.stringify(intent)};
  };
  vm.runInNewContext(fs.readFileSync('web/frontend/settings-addons.js','utf8'),{window});
  const card=window.VdrSuiteAddonSettings.renderMusic(settingsHost,'local');await flush();
  assert.equal(card.hidden,false);card.find(e=>e.tagName==='button').emit('click');await flush();
  assert.equal(requests.length,2);assert.equal(intent.desiredEnabled,true);
  assert.equal(notifications[0].type,'vdr-suite:music-activation-changed');
  assert.equal(notifications[0].detail.backendId,'local');
  // Exercise the real shell functions, not a second composition implementation.
  const app=fs.readFileSync('web/frontend/app.js','utf8');
  function extract(from,to){const a=app.indexOf(from),b=app.indexOf(to,a);assert(a>=0&&b>a);return app.slice(a,b);}
  const tab={hidden:true,disabled:true}, shellSource={closed:false,addEventListener(){},close(){this.closed=true;}};
  let capability=()=>Promise.resolve({enabled:true,providerFeatures:{scan:true,catalog:true,catalogEdit:true,nativeControl:true,artwork:true,catalogPlay:true,albumIdentity:true,albumPlay:true,filteredAlbums:true,queue:true,lyrics:true}});
  const localCalls=[],created=[];
  let delayedCreate=null;
  const shellApi={...api,getMusicCapabilities:()=>capability(),
    createMusicSession:async(o,id)=>{localCalls.push(['create',id,o.headers]);const session={id:'ms_'+String(created.length+1).padStart(32,'0'),trackId:id};created.push(session);if(delayedCreate)await delayedCreate;return {mediaSession:session};},
    stopMusicSession:async(o,id)=>localCalls.push(['stop',id,o.keepalive]),
    musicAudioUrl:session=>'/audio/'+session.id};
  const baseCapability=capability;
  capability=async()=>{const value=await baseCapability();value.providerFeatures.independentAudio=true;return value;};
  const shellWindow={...window,location:{origin:'https://suite.invalid'},VdrSuitePublicV1Client:{createClient:()=>shellApi},
    VdrSuiteClientApi:{createClientLiveUpdateSource:()=>shellSource}};
  const ctx={window:shellWindow,document:{documentElement:{lang:'en'},querySelector:()=>tab,querySelectorAll:()=>[]},
    selectedBackendId:'local',selectedModule:'overview',selectedBackend:{id:'local'},currentSnapshot:{},
    browserSessionFrontendActive:true,detailDataElement:host,
    placeMediaImportTab(){},placeImageGalleryTab(){},closeHomeHevcStream(){},clearImageGalleryHome(){},
    renderMediaToolsHomeShortcut(){},shouldPublishHomeResume(){return false;},disposeImageGallery(){},mediaImportModule(){return null;}};
  vm.createContext(ctx);
  vm.runInContext(extract('const musicTab =','let imageGalleryMount =')+
    extract('function renderSelectedModule(data) {',"  if (selectedModule === 'image-gallery') {")+'}\n'+
    extract('function selectModule(moduleName)','function markSelected(backendId)'),ctx);
  ctx.refreshMusicVisibility('local');await flush();assert.equal(tab.hidden,false);
  ctx.selectModule('music');await flush();assert.equal(ctx.selectedModule,'music');
  assert(byText('Album · Artist · 2 tracks'),'production selection mounts actual Music view');
  const shellBefore=calls.length;byText('Album · Artist · 2 tracks').emit('click');await flush();
  assert(calls.slice(shellBefore).some(c=>c[0]==='tracks'&&c[2].albumId==='opaque'));
  const nativeBefore=calls.filter(c=>c[0]==='play'||c[0]==='control').length;
  byText('Play here').emit('click');await flush();await flush();
  const audio=host.find(e=>e.tagName==='audio');assert(audio && !audio.paused);
  assert.equal(audio.src,'/audio/'+created[0].id);
  const localCover=host.find(e=>e.className==='suite-music-cover suite-music-browser-cover');
  assert.equal(localCover.src,'/art/9223372036854775807');assert.equal(localCover.hidden,false);
  localCover.emit('error');assert.equal(localCover.hidden,true);
  byText('Shuffle local').emit('click');assert.equal(byText('Shuffle local')['aria-pressed'],'true');
  assert.equal(localCalls[0][1],'9223372036854775807');
  assert.equal(localCalls[0][2]['X-CSRF-Token'],'fixture');
  byText('Queue here').emit('click');await flush();
  byText('Local next').emit('click');await flush();await flush();
  assert(localCalls.some(c=>c[0]==='stop'&&c[1]===created[0].id));
  assert.equal(audio.src,'/audio/'+created[1].id);
  byText('Stop local').emit('click');await flush();await flush();
  assert(audio.paused && audio.src===undefined);
  assert.equal(localCover.hidden,true);assert.equal(localCover.src,undefined);
  byText('Shuffle local').emit('click');assert.equal(byText('Shuffle local')['aria-pressed'],'false');
  assert(localCalls.some(c=>c[0]==='stop'&&c[1]===created[1].id));
  byText('Play here').emit('click');await flush();await flush();
  assert.equal(calls.filter(c=>c[0]==='play'||c[0]==='control').length,nativeBefore);
  capability=()=>Promise.reject(Object.assign(Error('offline'),{status:503}));
  ctx.refreshMusicVisibility('local');await flush();assert.equal(tab.hidden,false);
  assert(byText('Song'),'transient capability failure leaves the mounted view intact');
  ctx.selectModule('overview');assert(shellSource.closed);assert.equal(host.children.length,0);await flush();
  assert(localCalls.some(c=>c[0]==='stop'&&c[1]===created[2].id&&c[2]===true));
  // Late create after disposal must also be retired without starting audio.
  let releaseCreate;delayedCreate=new Promise(resolve=>{releaseCreate=resolve;});
  const late=window.VdrSuiteMusic.mount(host,{api:shellApi,backendId:'local',locale:'en',providerFeatures:{catalog:true,independentAudio:true}});
  await flush();byText('Tracks').emit('click');await flush();byText('Play here').emit('click');await flush();
  late.dispose();releaseCreate();await flush();await flush();
  assert(localCalls.some(c=>c[0]==='stop'&&c[1]===created[3].id&&c[2]===true));
  // A separate real mount with Web Audio verifies output gain, including
  // album fallback, missing peaks and independent native playback.
  const gainNodes=[];
  window.AudioContext=class {
    constructor(){this.state='running';this.destination={};}
    createGain(){const node={gain:{value:1},connect(){}};gainNodes.push(node);return node;}
    createMediaElementSource(element){assert.equal(element.tagName,'audio');return {connect(){}};}
    resume(){return Promise.resolve();}
    close(){this.state='closed';return Promise.resolve();}
  };
  delayedCreate=null;
  const gainApi={...shellApi,createMusicSession:async(o,id)=>({mediaSession:{
    id:'ms_'+'f'.repeat(32),trackId:id,replayGain:{trackGainMilliDb:-6000,trackPeakMillionths:750000,albumGainMilliDb:6000,albumPeakMillionths:2000000}
  }})};
  const gainMount=window.VdrSuiteMusic.mount(host,{api:gainApi,backendId:'local',locale:'en',providerFeatures:{catalog:true,independentAudio:true,replayGain:true}});
  await flush();byText('Tracks').emit('click');await flush();
  byText('ReplayGain track').emit('click');byText('Play here').emit('click');await flush();
  assert(Math.abs(gainNodes[0].gain.value-Math.pow(10,-0.3))<1e-8);
  byText('ReplayGain album').emit('click');assert.equal(gainNodes[0].gain.value,0.4995);
  byText('ReplayGain off').emit('click');assert.equal(gainNodes[0].gain.value,1);
  gainMount.dispose();delete window.AudioContext;
  let resolveOld;
  capability=()=>new Promise(resolve=>{resolveOld=resolve;});
  ctx.refreshMusicVisibility('local');ctx.resetMusicVisibility();ctx.selectedBackendId='other';
  resolveOld({enabled:true,providerFeatures:{}});await flush();
  assert.equal(tab.hidden,true,'old backend response must not restore tab');
  console.log('test_music_mount passed');
}
run().catch(e=>{console.error(e);process.exitCode=1;});
