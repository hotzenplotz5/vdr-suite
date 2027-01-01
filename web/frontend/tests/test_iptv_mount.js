'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),vm=require('node:vm');
class El {
  constructor(doc,tag){this.ownerDocument=doc;this.tagName=tag;this.children=[];this.handlers={};this.textContent='';this.value='';}
  appendChild(e){this.children.push(e);return e;}
  removeAttribute(k){delete this[k];}
  play(){return Promise.resolve();}
  pause(){}
  load(){}
  replaceChildren(...e){this.children=e;}
  setAttribute(k,v){this[k]=v;}
  addEventListener(k,f){(this.handlers[k]||=[]).push(f);}
  emit(k,event={}){for(const f of this.handlers[k]||[])f(event);}
  find(fn){if(fn(this))return this;for(const e of this.children){const found=e.find(fn);if(found)return found;}return null;}
}
const doc={createElement(tag){return new El(this,tag);}};
const window={crypto:{randomUUID:()=> 'fixture-key'}};
vm.runInNewContext(fs.readFileSync(process.argv[2]||'web/frontend/modules/iptv.js','utf8'),{window,AbortController,URL});
const flush=()=>new Promise(r=>setImmediate(r));
function events(){return {handlers:{},addEventListener(k,f){this.handlers[k]=f;},close(){this.closed=true;},emit(k,data){this.handlers[k]({data:JSON.stringify(data)});}};}
async function runShell(){
  // Exercise the real discovery, mount dispatch and navigation lifecycle from
  // app.js independently of unrelated Home layout assertions.
  const source=fs.readFileSync('web/frontend/app.js','utf8');
  const html=fs.readFileSync('web/frontend/index.html','utf8');
  const tabs=['iptv','online-videothek'].map(name=>{
    assert(new RegExp('data-module="'+name+'"[^>]*hidden disabled').test(html));
    return {hidden:true,disabled:true,dataset:{module:name},classList:{toggle(){}}};
  });
  const [iptvTab,onlineVodTab]=tabs, mounts=[];
  let reads=0,enabled=true,error=null,disposed=0,resolveDiscovery=null;
  const api={getIptvLibrary:async()=>{++reads;
    if(resolveDiscovery)return new Promise(r=>{const callback=resolveDiscovery;resolveDiscovery=null;callback(r);});
    if(error)throw {status:error};
    return {backendId:'local',enabled,sources:[]};
  }};
  const scope={iptvTab,onlineVodTab,iptvEpoch:0,iptvMount:null,iptvSettings:null,
    iptvClient:null,iptvBackend:'',iptvSetupBackend:'',iptvNeedsSetup:false,
    selectedBackendId:'local',selectedBackend:{backendId:'local'},selectedModule:'overview',
    browserSessionFrontendActive:true,currentSnapshot:null,detailDataElement:{},weatherOwner:null,
    window:{location:{origin:'https://fixture.invalid'},VdrSuitePublicV1Client:{createClient:()=>api},
      VdrSuiteIptv:{mount(_parent,options){mounts.push(options);return {dispose(){++disposed;}};}}},
    document:{querySelector:()=>null,querySelectorAll:()=>tabs},
    renderIptvHome(){},placeMediaImportTab(){},placeImageGalleryTab(){},
    closeHomeHevcStream(){},clearMusicHome(){},clearImageGalleryHome(){},renderMediaToolsHomeShortcut(){},
    shouldPublishHomeResume:()=>false,iptvProgrammeDetail(){},renderOtherModule(){}};
  const slice=(start,end)=>source.slice(source.indexOf(start),source.indexOf(end,source.indexOf(start)));
  vm.createContext(scope);
  vm.runInContext(slice('function disposeIptv()','if(typeof window.addEventListener')+
    slice('function renderSelectedModule(data)',"  if(selectedModule==='weather')")+
    'renderOtherModule();}\n'+slice('function selectModule(moduleName)','\nfunction markSelected('),scope);
  scope.selectModule('online-videothek');assert.equal(scope.selectedModule,'overview');
  scope.refreshIptvVisibility('local');await flush();
  assert.equal(reads,1);assert(tabs.every(t=>!t.hidden&&!t.disabled));
  scope.selectModule('iptv');assert.equal(mounts.at(-1).section,'live');
  scope.selectModule('online-videothek');assert.equal(mounts.at(-1).section,'vod');assert.equal(disposed,1);
  scope.selectModule('online-videothek');assert.equal(mounts.length,2);
  enabled=false;scope.refreshIptvVisibility('local');await flush();
  assert.equal(scope.selectedModule,'overview');assert.equal(disposed,2);assert(tabs.every(t=>t.hidden&&t.disabled));
  enabled=true;scope.refreshIptvVisibility('local');await flush();
  scope.selectModule('online-videothek');
  error=403;scope.refreshIptvVisibility('local');await flush();
  assert.equal(scope.selectedModule,'overview');assert.equal(disposed,3);assert(tabs.every(t=>t.hidden&&t.disabled));
  error=null;let finish;resolveDiscovery=r=>{finish=r;};
  scope.refreshIptvVisibility('local');scope.resetIptvVisibility();
  finish({backendId:'local',enabled:true,sources:[]});await flush();
  assert(tabs.every(t=>t.hidden&&t.disabled),'late discovery cannot reveal tabs after reset');
  console.log('IPTV shared shell discovery, Online-Videothek navigation and revoke/reset: PASS');
}
async function run(){
  const urls=[];window.EventSource=class{constructor(url){urls.push(url);}};
  const shared=events();window.VdrSuiteClientApi={createClientLiveUpdateSource:()=>shared};
  assert.equal(window.VdrSuiteIptv.catalogEvents(),shared);assert.equal(urls.length,0);
  delete window.VdrSuiteClientApi;
  window.VdrSuiteIptv.catalogEvents();window.VdrSuiteIptv.operationEvents('op_'+'c'.repeat(32));
  assert.equal(window.VdrSuiteIptv.operationEvents('../bad'),null);
  assert.deepEqual(urls,['/api/v1/browser/events','/api/v1/operations/op_'+'c'.repeat(32)+'/events']);
  const parent=doc.createElement('main'),stream=events(),opStream=events();
  const sourceId='a'.repeat(32),generation='b'.repeat(32),operationId='op_'+'c'.repeat(32);
  let libraryReads=0,state='dispatching';const reads=[],writes=[],plays=[];
  window.VdrSuiteLivePlayback={createLivePanel(channel,backend,opts){const play={channel,backend,opts,started:0,destroyed:0};plays.push(play);
    const video=doc.createElement('video');video.volume=1;video.muted=false;video.requestFullscreen=()=>{play.full=true;};
    play.video=video;video.querySelector=q=>q==='video'?video:null;
    return {element:video,start(){++play.started;},destroy(){++play.destroyed;return play.release||Promise.resolve();}};}};
  const source={sourceId,generation,name:'Test',revision:1,catalogCurrent:true};
  let delayedCatalog=null;
  const api={getIptvLibrary:async()=>{++libraryReads;return {backendId:'local',enabled:true,sources:[source]};},
    getIptvGroups:async()=>({sourceId,generation,items:[{name:'News',count:2},{name:'',count:1}],nextAfter:null}),
    getEpgNowNext:async({query:q})=>({backendId:q.backendId,channelId:q.channelId,
      items:[{channelId:q.channelId,startTime:String(q.fromTime-30),endTime:String(q.fromTime+90),title:'<Live>'}]}),
    getIptvChannels:async(o)=>{reads.push(o.query);
      if(o.query.catalogBrowse==='1'){
        if(delayedCatalog)return delayedCatalog;
        return {sourceId,generation,catalogState:'ready',items:[],catalogFacets:{countries:['DE','AT'],languages:['deu','eng'],categories:['news','sports']},
          catalogResults:[{channelId:'Meta.de',name:o.query.catalogOffset===20?'Second catalog sender':'Metadata only',country:'DE',languages:['deu'],categories:['news']}],
          catalogNextOffset:o.query.catalogOffset===20?null:20};
      }
      return {sourceId,generation,items:[{name:'<News>',nativeChannelId:'I-1-10001-1',entryId:'iptv_'+'d'.repeat(32),kind:'unknown'}],nextAfter:0};},
    getIptvSources:async o=>o.query?{sourceId,generation,version:0,refreshVersion:1,refreshHours:6,refreshDue:0,guide:'6|-60|',guideStatus:'sent|1791565200',guideVersion:3,guideProviderVersion:'none',choices:'*|*|*',items:[
      {tag:'ATsp:de:en:',group:'Sport',count:2,correction:''},
      {tag:'DEne:de:',group:'News',count:1,correction:''},
      {tag:'ZZot:xx:',group:'Other',count:1,correction:''}]}:({backendId:'local',sources:[source]}),
    saveIptvSource:async(o,b)=>{writes.push({o,b});return {sourceId};},
    refreshIptvSource:async(o,b)=>{writes.push({o,b});return {operationId};},
    getOperation:async()=>({data:{operationId,backendId:'local',state}})};
  const opened=[],cards=[];
  let unavailable=false,midnight=false;
  api.getLiveNativeTimers=async opts=>{
    assert.equal(opts.backendId,'local');
    const event=cards.at(-1).event,start=event.startTime;
    if(midnight)return {timers:[{channelId:'I-1-77-1',enabled:true,day:'2035-01-03',
      startTime:'2350',endTime:'0030',weekdays:'-------'}]};
    const timer=(channelId,a,b)=>({channelId,enabled:true,startTime:start+a,endTime:start+b});
    return {timers:[{...timer(event.channelId,0,3600),recording:true,eventId:'81234'},
      timer('I-1-2-1',0,600),timer('I-1-2-1',1,600),timer('I-1-3-1',600,900),
      timer('C-1',1,500),{...timer('I-1-4-1',0,500),enabled:false},
      {...timer('I-1-5-1',1,20),weekdays:'MTWTFSS'}]};
  };
  api.getNativeTimerConflicts=async()=>{if(unavailable)throw new Error();
    return {available:true,count:1,conflicts:[{conflictTime:1}]};};
  let windows=0,partial=false;
  api.getEpgWindow=async({query:q})=>{
    ++windows;
    assert.equal(q.untilTime-q.fromTime,43200);
    assert.equal(q.channelId,'I-1-10001-1');
    const base={channelId:q.channelId,startTime:String(q.fromTime),endTime:String(q.fromTime+3600)};
    return {backendId:q.backendId,channelId:q.channelId,meta:{partial},items:[
      {...base,title:'Movie',eventId:'81234'},{...base,title:'No ID',id:'secret'},
      {...base,title:'Foreign',channelId:'C-1'}]};
  };
  const view=window.VdrSuiteIptv.mount(parent,{api,backendId:'local',createSource:()=>stream,
    openModule:name=>opened.push(name),programmeDetail:async(event,channel,backend,valid)=>{
      cards.push({event,channel,backend,valid});return doc.createElement('article');
    }});await flush();
  assert.equal(windows,0);
  const catalogToggle=parent.find(e=>e.textContent==='Senderkatalog');
  catalogToggle.emit('click');await flush();
  assert.equal(reads.at(-1).catalogBrowse,'1');
  assert(parent.find(e=>e.textContent==='Metadata only'));
  assert.equal(plays.length,0);assert.equal(writes.length,0);
  const catalogCountry=parent.find(e=>e.tagName==='select'&&e.children.some(x=>x.value==='DE'));
  catalogCountry.value='DE';catalogCountry.emit('change');await flush();
  assert.equal(reads.at(-1).catalogCountry,'DE');
  const catalogLanguage=parent.find(e=>e.tagName==='select'&&e.children.some(x=>x.value==='deu'));
  catalogLanguage.value='deu';catalogLanguage.emit('change');await flush();
  const catalogCategory=parent.find(e=>e.tagName==='select'&&e.children.some(x=>x.value==='news'));
  catalogCategory.value='news';catalogCategory.emit('change');await flush();
  assert.equal(reads.at(-1).catalogLanguage,'deu');assert.equal(reads.at(-1).catalogCategory,'news');
  parent.find(e=>e.textContent==='Weitere Katalogsender').emit('click');await flush();
  assert.equal(reads.at(-1).catalogOffset,20);assert(parent.find(e=>e.textContent==='Second catalog sender'));
  assert(parent.find(e=>e.textContent==='Weitere Katalogsender').disabled);
  let resolveCatalog;
  delayedCatalog=new Promise(r=>{resolveCatalog=r;});
  parent.find(e=>e.textContent==='Vorherige Katalogseite').emit('click');await flush();
  catalogToggle.emit('click');
  resolveCatalog({sourceId,generation,catalogState:'ready',catalogResults:[{name:'Stale metadata'}]});
  await flush();delayedCatalog=null;
  assert(!parent.find(e=>e.textContent==='Stale metadata'));
  assert.equal(plays.length,0);assert.equal(writes.length,0);

  const pressProgramme=async label=>{parent.find(e=>e.textContent.endsWith(label)).emit('click');await flush();};
  await pressProgramme('Aufnahme planen');
  assert(!parent.find(e=>e.textContent.endsWith('Foreign')));
  await pressProgramme('· Movie');
  assert.equal(cards[0].event.eventId,'81234');assert.equal(cards[0].channel.channelId,'I-1-10001-1');
  assert.equal(cards[0].backend,'local');assert(cards[0].valid());
  await pressProgramme('Aufnahmestatus und Konflikte prüfen');
  assert(parent.find(e=>e.textContent.includes('VDR nimmt diese Sendung auf.')&&
    e.textContent.includes('bis zu 2 IPTV-Sender')&&e.textContent.includes('1 Timer nicht auswertbar')&&
    e.textContent.includes('insgesamt 1 Konflikt')));
  midnight=true;
  const previousStart=cards[0].event.startTime;
  cards[0].event.startTime=new Date(2035,0,4,0,5).getTime()/1000;
  cards[0].event.endTime=cards[0].event.startTime+3600;
  await pressProgramme('Aufnahmestatus und Konflikte prüfen');
  assert(parent.find(e=>e.textContent.startsWith('Mit dieser Sendung bis zu 2 IPTV-Sender')));
  cards[0].event.startTime=previousStart;cards[0].event.endTime=previousStart+3600;
  midnight=false;
  unavailable=true;
  await pressProgramme('Aufnahmestatus und Konflikte prüfen');
  assert(parent.find(e=>e.textContent.includes('Konfliktbericht nicht verfügbar')));
  await pressProgramme('· No ID');assert.equal(cards[1].event.eventId,'');assert(!cards[0].valid());
  await pressProgramme('Timer und Konflikte');await pressProgramme('Suchtimer');await pressProgramme('Aufnahmen');
  assert.deepEqual(opened,['timers','searchtimers','recordings2']);
  await pressProgramme('Programm schließen');assert(!cards[1].valid());
  partial=true;await pressProgramme('Aufnahme planen');
  assert(parent.find(e=>e.textContent==='Programm nicht verfügbar.'));
  assert(!parent.find(e=>e.textContent.endsWith('· Movie')));
  assert.equal(parent.find(e=>e.tagName==='progress').max,120);
  assert(parent.find(e=>e.textContent==='Jetzt · <Live>'));
  assert(parent.find(e=>e.textContent==='<News>'));assert.equal(reads[0].limit,50);
  parent.find(e=>e.textContent==='<News>').emit('click');await flush();
  assert(parent.find(e=>e.className==='iptv-player').find(e=>e.textContent==='Jetzt · <Live>'));
  const slider=parent.find(e=>e.type==='range');
  slider.value='36';slider.emit('input');plays[0].video.emit('volumechange');
  assert.equal(plays[0].video.volume,0.36);
  parent.find(e=>e.textContent==='Ton aus').emit('click');assert(plays[0].video.muted);
  parent.find(e=>e.textContent==='Vollbild').emit('click');assert(plays[0].full);
  assert.equal(plays[0].started,1);assert.equal(plays[0].backend,'local');assert.equal(plays[0].opts.iptv,true);
  assert.equal(plays[0].channel.channelId,'iptv:'+sourceId+':'+generation+':iptv_'+'d'.repeat(32));
  parent.find(e=>e.textContent==='Wiedergabe stoppen').emit('click');await flush();
  assert.equal(plays[0].destroyed,1);
  parent.find(e=>e.textContent==='<News>').emit('click');await flush();
  assert.equal(plays[1].video.volume,0.36);
  assert.equal(plays[1].started,1);
  const quality=parent.find(e=>e.tagName==='select'&&e.children.some(x=>x.value==='720p'));
  assert.equal(plays[0].opts.hlsQuality,'auto');
  quality.value='720p';quality.emit('change');await flush();
  assert.equal(plays.length,2);
  parent.find(e=>e.textContent==='<News>').emit('click');await flush();
  assert.equal(plays[1].destroyed,1);
  assert.equal(plays[2].opts.hlsQuality,'720p');
  const group=parent.find(e=>e.tagName==='select'&&e.children.some(x=>x.value==='g:'));
  group.value='g:';group.emit('change');await flush();assert.equal(reads.at(-1).group,'');
  parent.find(e=>e.textContent==='Weitere Sender').emit('click');await flush();assert.equal(reads.at(-1).after,0);
  stream.emit('update',{backendId:'foreign',changedDomains:['iptv']});await flush();assert.equal(libraryReads,1);
  stream.emit('update',{backendId:'local',changedDomains:['iptv']});await flush();assert.equal(libraryReads,2);
  view.dispose();assert(stream.closed&&parent.children.length===0);assert.equal(plays[2].destroyed,1);
  // Page cursors and switching follow the filtered catalog, skipping VOD.
  const row=(name,id,kind='live')=>({name,entryId:'iptv_'+id.repeat(32),kind});
  const first={sourceId,generation,items:[row('One','1'),row('Movie','9','vod'),row('Two','2')],nextAfter:2};
  const second={sourceId,generation,items:[row('Three','3')],nextAfter:null};
  let delayed=null;
  const paged={...api,getIptvChannels:async o=>o.query.after===2?(delayed||second):first,
    getIptvGroups:async o=>o.query.after==='A'?{sourceId,generation,items:[{name:'B',count:1}],nextAfter:null}:
      {sourceId,generation,items:[{name:'A',count:2}],nextAfter:'A'}};
  const nav=window.VdrSuiteIptv.mount(parent,{api:paged,backendId:'local'});await flush();
  const byName=text=>parent.find(e=>e.textContent===text);
  const click=async text=>{const el=byName(text);assert(el&&!el.disabled,text);el.emit('click');await flush();};
  const star=parent.find(e=>e['aria-label']==='Favorit · One');
  assert.equal(star['aria-pressed'],'false');
  star.emit('click');assert.equal(star['aria-pressed'],'true');
  assert(byName('Favoriten (1)'));
  star.emit('click');assert.equal(star['aria-pressed'],'false');
  assert(parent.find(e=>e.className==='iptv-badge'));
  await click('Weitere Gruppen');assert(byName('B (1)'));
  await click('Vorherige Gruppen');assert(byName('A (2)'));
  await click('One');assert.equal(byName('One')['aria-current'],'true');
  assert(byName('Vorheriger Sender').disabled);
  await click('Nächster Sender');assert.equal(plays.at(-1).channel.name,'Two');
  await click('Nächster Sender');assert.equal(plays.at(-1).channel.name,'Three');
  assert(byName('Nächster Sender').disabled);
  await click('Vorheriger Sender');assert.equal(plays.at(-1).channel.name,'Two');
  const before=plays.length;
  parent.find(e=>e['aria-label']==='Favorit · One').emit('click');
  await click('Weitere Sender');
  assert(byName('Favoriten (1)'));
  await click('Vorherige Sender');assert.equal(plays.length,before);
  const restored=parent.find(e=>e['aria-label']==='Favorit · One');
  assert.equal(restored['aria-pressed'],'true');restored.emit('click');
  let release;
  plays.at(-1).release=new Promise(resolve=>{release=resolve;});
  await click('One');await click('Two');assert.equal(plays.length,before);
  release();await flush();assert.equal(plays.length,before+1);assert.equal(plays.at(-1).channel.name,'Two');
  await click('Neu verbinden');assert.equal(plays.length,before+2);
  let finish;
  delayed=new Promise(resolve=>{finish=resolve;});
  await click('Nächster Sender');await click('Wiedergabe stoppen');finish(second);await flush();
  assert.equal(plays.length,before+2);assert(plays.every(play=>play.destroyed===1));nav.dispose();

  // Reload in the same browser without storing names, provider URLs or guide data.
  const store=new Map(),requests=[];
  window.localStorage={getItem:k=>store.get(k),setItem:(k,v)=>store.set(k,v)};
  const station={...row('WDR Fernsehen Bonn (720p) [Geo-blocked]','8'),group:'General'};
  const favoriteApi={...api,getIptvChannels:async o=>{
    requests.push(o.query);
    return {sourceId,generation,items:[station],total:o.query.entries?1:65,nextAfter:1};
  }};
  let browser=window.VdrSuiteIptv.mount(parent,{api:favoriteApi,backendId:'local'});await flush();
  assert(byName('Seite 1 von 2 · 65 Sender'));
  assert(byName('WDR Fernsehen Bonn')&&byName('720p')&&byName('Regional beschränkt')&&byName('Allgemein'));
  await click('☆');assert.equal([...store.values()][0],JSON.stringify([station.entryId]));
  browser.dispose();
  browser=window.VdrSuiteIptv.mount(parent,{api:favoriteApi,backendId:'local'});await flush();
  await click('Favoriten (1)');assert.equal(requests.at(-1).entries,'8'.repeat(32));
  assert(byName('Seite 1 von 1 · 1 Sender'));
  assert(parent.find(e=>e.className==='iptv-pagination').hidden);
  const preview=doc.createElement('div');
  let initialFavorite;
  await window.VdrSuiteIptv.homeFavorites(preview,{api:favoriteApi,backendId:'local',current:()=>true},
    value=>{initialFavorite=value;});
  assert.equal(preview.children[0].className,'iptv-home-tile');
  preview.children[0].emit('click');
  assert.equal(initialFavorite.entryId,station.entryId);
  browser.dispose();
  browser=window.VdrSuiteIptv.mount(parent,{api:favoriteApi,backendId:'local',initialFavorite});await flush();
  assert(plays.at(-1).channel.channelId.endsWith(station.entryId));
  await click('★');assert(!requests.at(-1).entries);assert(byName('Favoriten (0)').disabled);
  browser.dispose();
  const zdfApi={...api,getIptvChannels:async()=>({sourceId,generation,nextAfter:null,
    items:[row('ZDF HD (540p)','1'),row('ZDF','2'),row('ZDFneo','3'),row('ZDF SD','4','vod')]})};
  browser=window.VdrSuiteIptv.mount(parent,{api:zdfApi,backendId:'local'});await flush();
  await click('ZDF HD');
  const failure=plays.at(-1).opts.onIptvFailure;
  failure('iptv_hls_no_segments');await flush();
  assert.equal(byName('ZDF HD')['aria-current'],'false');
  assert(!byName('Ähnlichen Sender starten · ZDFneo · Test')&&!byName('Ähnlichen Sender starten · ZDF SD · Test'));
  assert(parent.find(e=>e.textContent.includes('Senderidentität nicht bestätigt')));
  await click('Ähnlichen Sender starten · ZDF · Test');
  assert.equal(plays.at(-1).channel.name,'ZDF');
  failure('iptv_hls_no_segments');await flush();
  assert(!byName('Ähnlichen Sender starten · ZDF · Test'));
  browser.dispose();
  // Real alternative choices use exact trusted channel/feed identities, even
  // across the already authorized playlists. Names alone cannot qualify.
  const secondSource={sourceId:'e'.repeat(32),generation:'f'.repeat(32),name:'Backup',catalogCurrent:true};
  const staleSource={sourceId:'9'.repeat(32),generation:'8'.repeat(32),name:'Alt',catalogCurrent:false};
  const match=(name,id,feed='',state='strong',kind='live',channelId='WDR.de')=>({...row(name,id,kind),
    catalog:{match:state,total:1,candidates:[{channelId,feedId:feed,name:'WDR Fernsehen'}]}});
  const anchor=match('WDR Köln HD','1','Koln');
  const same=match('WDR Köln SD','2','Koln');
  const wrongRegion=match('WDR Köln HD','3','Aachen');
  const weak=match('WDR Köln','4','Koln','suggested');
  const noFeed=match('WDR Köln','5','');
  const backup=match('Regional TV','6','Koln','manual');
  const closed=match('WDR Köln Film','7','Koln','strong','vod');
  const alias=match('Unbekannter Alias','8','Koln');
  const ambiguous={...match('WDR Köln','9','Koln'),catalog:{match:'ambiguous',total:2,
    candidates:[{channelId:'WDR.de',feedId:'Koln'},{channelId:'WDR.de',feedId:'Aachen'}]}};
  const altReads=[];let changeBackup=false,delayAlt=null;
  const altApi={...api,getIptvLibrary:async()=>({backendId:'local',enabled:true,sources:[source,secondSource,staleSource]}),
    getIptvGroups:async({query:q})=>({sourceId:q.sourceId,generation:q.generation,items:[],nextAfter:null}),
    getIptvChannels:async({query:q})=>{
      altReads.push(q);
      const other=q.sourceId===secondSource.sourceId;
      assert(q.sourceId!==staleSource.sourceId);
      const all=other?[backup,alias]:[anchor,same,wrongRegion,weak,noFeed,closed,ambiguous];
      let items=all,nextAfter=null;
      if(q.entries)items=all.filter(x=>x.entryId.slice(5)===q.entries).map(x=>
        other&&changeBackup?match(x.name,'6','Aachen','manual'):x);
      else if(q.matches==='1'){
        if(delayAlt)return delayAlt;
        if(!q.search&&other&&q.after===undefined){items=[backup];nextAfter=0;}
        else if(!q.search&&other&&q.after===0){items=[alias];}
        else if(other)items=[backup];
      }
      return {sourceId:q.sourceId,generation:q.generation,items,nextAfter};
    }};
  browser=window.VdrSuiteIptv.mount(parent,{api:altApi,backendId:'local'});await flush();
  await click('WDR Köln HD');
  const playing=plays.at(-1),beforeChoices=plays.length;
  await click('Alternative Streams');
  assert.equal(plays.length,beforeChoices);assert.equal(playing.destroyed,0);
  assert(byName('Alternative starten · WDR Köln SD · Test'));
  assert(byName('Alternative starten · Regional TV · Backup'));
  for(const name of ['WDR Köln HD','WDR Köln','WDR Köln Film'])
    assert(!byName('Alternative starten · '+name+' · Test'));
  assert(altReads.some(q=>q.entries==='1'.repeat(32)&&q.matches==='1'));
  assert(altReads.some(q=>q.sourceId===secondSource.sourceId&&q.matches==='1'));
  await click('Alle Playlist-Einträge prüfen');
  assert(byName('Alternative starten · Unbekannter Alias · Backup'));
  assert.equal(plays.length,beforeChoices);
  changeBackup=true;
  await click('Alternative starten · Regional TV · Backup');
  assert.equal(plays.length,beforeChoices);assert.equal(playing.destroyed,0);
  assert(parent.find(e=>e.textContent.includes('Zuordnung oder Playlist geändert')));
  changeBackup=false;
  await click('Alternative Streams'); // close
  let releaseAlt;
  delayAlt=new Promise(resolve=>{releaseAlt=resolve;});
  await click('Alternative Streams');
  await click('Alternative Streams'); // close while reading
  releaseAlt({sourceId,generation,items:[same],nextAfter:null});
  await flush();delayAlt=null;
  assert(!byName('Alternative starten · WDR Köln SD · Test'));
  assert.equal(plays.length,beforeChoices);
  await click('Alternative Streams');
  await click('Alternative starten · Regional TV · Backup');
  assert.equal(plays.length,beforeChoices+1);assert.equal(playing.destroyed,1);
  assert.equal(plays.at(-1).channel.channelId,'iptv:'+secondSource.sourceId+':'+secondSource.generation+':'+backup.entryId);
  assert(!byName('Alternative starten · Regional TV · Backup'));
  browser.dispose();
  // Large catalogs: at most four result pages per click, with an explicit
  // continuation. A foreign generation response cannot contribute an offer.
  const scanReads=[];
  const scanApi={...api,getIptvChannels:async({query:q})=>{
    if(q.entries)return {sourceId,generation,items:[anchor],nextAfter:null};
    if(q.matches==='1'){
      scanReads.push(q);
      return {sourceId,generation:q.after===2?'0'.repeat(32):generation,items:[same],nextAfter:(q.after??-1)+1};
    }
    return {sourceId,generation,items:[anchor],nextAfter:null};
  }};
  browser=window.VdrSuiteIptv.mount(parent,{api:scanApi,backendId:'local'});await flush();
  await click('WDR Köln HD');await click('Alternative Streams');
  assert.equal(scanReads.length,4); // two search terms, round-robin pagination
  assert(byName('Weitere Treffer suchen'));
  await click('Weitere Treffer suchen');
  assert(scanReads.length>4&&scanReads.length<=8);
  assert(byName('Alternative starten · WDR Köln SD · Test'));
  browser.dispose();
  const guideApi={...api,getChannels:async()=>({meta:{partial:false},page:{hasMore:false},
    items:[{backendId:'local',channelId:'C-1',name:'ZDF HD'}]}),
    getIptvChannels:async()=>({sourceId,generation,nextAfter:null,items:[row('ZDF (540p)','1')]}),
    getEpgNowNext:async({query:q})=>({backendId:'local',channelId:q.channelId,
      items:[{channelId:'C-1',startTime:q.fromTime-10,endTime:q.fromTime+90,title:'Heute'},
        {channelId:'C-1',startTime:q.fromTime+90,endTime:q.fromTime+300,title:'Wetter'}]})};
  browser=window.VdrSuiteIptv.mount(parent,{api:guideApi,backendId:'local'});await flush();
  assert(byName('Jetzt · Heute')&&byName('VDR-Programm nach Sendername'));
  assert(parent.find(e=>e.textContent.endsWith(' · Wetter')));
  assert.equal(parent.find(e=>e.tagName==='progress').max,100);
  browser.dispose();
  const original=guideApi.getChannels;
  guideApi.getChannels=async()=>{const data=await original();
    data.items.push({backendId:'local',channelId:'C-2',name:'ZDF'});return data;};
  browser=window.VdrSuiteIptv.mount(parent,{api:guideApi,backendId:'local'});await flush();
  assert(!byName('Jetzt · Heute'));browser.dispose();
  const regional={...station,name:'NDR Fernsehen Hamburg (720p)'};
  const regionalApi={...guideApi,
    getIptvChannels:async()=>({sourceId,generation,items:[regional],nextAfter:null}),
    getChannels:async()=>({meta:{partial:false},page:{hasMore:false},items:[
      {backendId:'local',channelId:'C-2',name:'NDR FS SH HD'},
      {backendId:'local',channelId:'C-1',name:'NDR FS HH HD'}]})};
  store.set('vdr-suite.iptv.favorites.v1.local.'+sourceId,JSON.stringify([regional.entryId]));
  const home=doc.createElement('div'),homeOwner=new AbortController();
  await window.VdrSuiteIptv.homeFavorites(home,{api:regionalApi,backendId:'local',
    current:()=>true,signal:homeOwner.signal},()=>{throw new Error('stale favorite');});
  await flush();
  assert(home.find(e=>e.textContent==='Jetzt · Heute'));
  assert(home.find(e=>e.tagName==='progress'));
  assert(!home.find(e=>e.textContent.endsWith(' · Wetter')));
  homeOwner.abort();home.children[0].emit('click');
  regional.name='NDR Fernsehen Niedersachsen';
  browser=window.VdrSuiteIptv.mount(parent,{api:regionalApi,backendId:'local'});await flush();
  assert(!byName('Jetzt · Heute'));browser.dispose();
  const orderKey='vdr-suite.iptv.favorites.v1.local.'+sourceId;
  const stations=Array.from({length:51},(_,i)=>({name:'Sender '+i,kind:'live',
    entryId:'iptv_'+i.toString(16).padStart(32,'0')}));
  let mapped=false,readOnly=false;
  const sortedApi={...api,getIptvSources:async o=>{if(readOnly&&!o.query)throw new Error('403');return api.getIptvSources(o);},getIptvChannels:async({query})=>{
    const ids=query.entries?.split(',');
    assert(!ids||ids.length<=50);
    const items=stations.filter(x=>!ids||ids.includes(x.entryId.slice(5))).slice(0,50);
    const catalog={match:'ambiguous',total:2,candidates:[{channelId:'A.de',name:'<A>',feedName:''},{channelId:'B.de',name:'B',feedId:'Nord',feedName:'Nord'}]};
    const view=mapped?{match:'manual',mapped:true,candidates:catalog.candidates.slice(0,1)}:catalog;
    return {sourceId,generation,items:query.matches?items.map(x=>({...x,catalog:view})):items,
      ...(query.catalogQuery?{catalogResults:[{channelId:'WDR.de',name:'WDR'}]}:{}),
      total:items.length,nextAfter:null,...(query.matches?{catalogState:'ready'}:{})};
  }};
  store.set(orderKey,JSON.stringify(stations.map(x=>x.entryId).reverse()));
  browser=window.VdrSuiteIptv.mount(parent,{api:sortedApi,backendId:'local',mutationHeaders:()=>({'X-CSRF-Token':'admin'})});await flush();
  await click('Listenansicht');await click('Favoriten (51)');
  const stationList=()=>parent.find(e=>e.className==='iptv-stations');
  assert.equal(stationList()['data-compact'],'true');
  assert.equal(stationList().children.length,51);
  assert(stationList().children[0].find(e=>e.textContent==='Sender 50'));
  await click('↓');
  assert(stationList().children[0].find(e=>e.textContent==='Sender 49'));
  assert.equal(JSON.parse(store.get(orderKey))[0],stations[49].entryId);
  const rail=doc.createElement('div');
  await window.VdrSuiteIptv.homeFavorites(rail,{api:sortedApi,backendId:'local',current:()=>true},()=>{});
  assert.equal(rail.children.length,51);
  assert(rail.children[0].find(e=>e.textContent==='Sender 49'));
  const matchBox=()=>stationList().find(e=>e.className==='iptv-match');
  assert(!matchBox());
  await click('Senderzuordnung');
  assert.equal(matchBox().children[0].textContent,'Mehrdeutig: <A> (A.de), B · Nord (B.de)');
  // Accept, then correct through the catalog search; both write the mapping route.
  const act=async(text)=>{matchBox().find(e=>e.textContent===text).emit('click');await flush();await flush();};
  const written=writes.length;
  await act('Übernehmen: B · Nord (B.de)');
  assert.deepEqual(writes[written].b.input,'B.de@Nord');
  assert.deepEqual([writes[written].b.kind,writes[written].b.expectedRevision,writes[written].b.generation],['mapping',1,generation]);
  assert.equal(writes[written].o.headers['X-CSRF-Token'],'admin');
  matchBox().find(e=>e.tagName==='input').value=' wdr ';
  await act('Anderen Sender suchen');
  await act('Zuordnen: WDR (WDR.de)');
  assert.equal(writes[written+1].b.input,'WDR.de');
  mapped=true;await click('Senderzuordnung');await click('Senderzuordnung');
  await act('Zuordnung aufheben');
  assert.equal(writes[written+2].b.input,'-');
  // Without the admin inventory the suggestions are read-only.
  mapped=false;readOnly=true;await click('Senderzuordnung');await click('Senderzuordnung');
  assert.equal(matchBox().children.length,1);
  await click('Senderzuordnung');assert(!matchBox());
  writes.length=written;
  await click('Sender 49');
  assert(byName('Zuletzt gesehen (0)').disabled);
  const played=plays.at(-1).video;played.emit('playing');
  await click('Zuletzt gesehen (1)');
  assert.equal(stationList().children.length,1);
  assert(byName('Sender 49'));await click('Verlauf leeren');
  played.emit('playing');assert(byName('Zuletzt gesehen (0)').disabled);
  browser.dispose();store.delete(orderKey);
  // A read-only native comparison must never infer a binding from a display name.
  const plan=doc.createElement('article'),nativeReads=[];
  let scenario='normal',revision=0,unblock;
  const local=(channelId,channelNumber,name)=>({backendId:'local',channelId,channelNumber,name});
  const imports=[];
  const planning={
    importIptvChannel:async(o,b)=>{imports.push({o,b});return {operationId};},
    ...api,
    getIptvSources:async o=>({...await api.getIptvSources(o),version:revision}),
    getIptvChannels:async o=>({sourceId,generation,items:o.query.after===1?
      [row('  NEWS  ','5'),row('Jazz','6','unknown')]:[row('News','1'),row('Film','2','vod'),row('Radio','3','radio'),row('Music','4')],nextAfter:o.query.after===1?null:1}),
    getChannels:async o=>{
      nativeReads.push(o);assert.equal(o.query.backendIds.join(','),'local');assert.equal(o.cache,'no-store');
      if(scenario==='delay')await new Promise(resolve=>{unblock=resolve;});
      const items=o.query.cursor?[local('I-1-2-3',5,'news')]:
        scenario==='changed'?[local('D-1',4,'Regional'),local('D-3',8,'New')]:[local('D-1',1,'Local'),local('D-2',2,'Other')];
      if(scenario==='foreign')items[0].backendId='wrong';
      return {items,meta:{partial:scenario==='partial'},page:{hasMore:!o.query.cursor||scenario==='cycle',nextCursor:'ch2_next'}};
    }
  };
  const planner=window.VdrSuiteIptv.renderSettings(plan,{api:planning,backendId:'local',activation:{desiredEnabled:true,revision:1}});
  await flush();
  const pick=plan.find(e=>e.tagName==='select');pick.value=sourceId;pick.emit('change');await flush();
  assert(plan.find(e=>e.textContent.startsWith('EPG-Daten übergeben (Import nicht bestätigt)')));
  const originalDiscoverySources=planning.getIptvSources;
  let discoveryCalls=0,resolveDiscovery;
  const observed={automaticSwitch:false,sourcePublication:'epgd_checkpoint',extepg:{state:'api_ready',importVerified:false},
    epgd:{state:'running_observed',xmltvPlugin:'observed',importVerified:false,publication:'owner_integration_required'}};
  planning.getIptvSources=async o=>{
    if(!o.query?.guideDiscovery)return originalDiscoverySources(o);
    ++discoveryCalls;
    assert.equal(o.query.expectedRevision,1);assert.equal(o.query.sourceId,sourceId);
    return discoveryCalls===2?new Promise(r=>{resolveDiscovery=r;}):observed;
  };
  const guideDetails=plan.find(e=>e.tagName==='details'&&e.find(child=>child.textContent==='Fernsehprogramm (XMLTV)'));
  assert(guideDetails);guideDetails.open=true;guideDetails.emit('toggle');await flush();
  assert.equal(discoveryCalls,1);
  assert(plan.find(e=>e.textContent==='ExtEPG (lokale Standard-API): API bereit'));
  assert(plan.find(e=>e.textContent==='epgd: Laufender Dienst erkannt · XMLTV-Plugin erkannt'));
  assert(plan.find(e=>e.textContent==='Letzter Übergabestand dieser Quelle: epgd'));
  guideDetails.emit('toggle');await flush();assert.equal(discoveryCalls,1);
  plan.find(e=>e.textContent==='EPG-Server erneut prüfen').emit('click');await flush();
  assert.equal(discoveryCalls,2);
  guideDetails.open=false;pick.value='';pick.emit('change');await flush();
  resolveDiscovery(observed);await flush();
  assert(!plan.find(e=>e.textContent==='ExtEPG (lokale Standard-API): API bereit'));
  planning.getIptvSources=originalDiscoverySources;
  pick.value=sourceId;pick.emit('change');await flush();
  const providerInput=plan.find(e=>e.placeholder==='https://anbieter.example/guide.xml.gz');
  const providerSave=plan.find(e=>e.textContent==='XMLTV-Adresse speichern');
  const providerRemove=plan.find(e=>e.textContent==='XMLTV-Adresse entfernen');
  assert(providerInput&&providerInput.type==='password'&&providerInput.value==='');
  assert(providerRemove.disabled);
  const oldSave=planning.saveIptvSource;
  planning.saveIptvSource=async(o,b)=>{writes.push({o,b});return {sourceId,generation,revision:1,
    guideProviderVersion:b.input==='off'?'none':'configured:1:2:3'};};
  providerInput.value='off';providerSave.emit('click');await flush();assert.equal(writes.length,0);
  providerInput.value='http://private';providerSave.emit('click');await flush();assert.equal(writes.length,0);
  const providerDraft=plan.find(e=>e.tagName==='textarea');providerDraft.value='I-1-10001-1=Draft.de';
  providerInput.value='https://guide.example/a?key=private';providerSave.emit('click');await flush();
  assert.equal(writes.pop().b.kind,'guide-provider');
  assert.equal(providerInput.value,'');assert.equal(providerDraft.value,'I-1-10001-1=Draft.de');
  assert(!providerRemove.disabled);assert(plan.find(e=>e.textContent==='Private XMLTV-Adresse gespeichert.'));
  providerRemove.emit('click');await flush();
  const removed=writes.pop().b;assert.equal(removed.input,'off');assert.equal(removed.providerVersion,'configured:1:2:3');
  assert(providerRemove.disabled);
  planning.saveIptvSource=oldSave;

  plan.find(e=>e.textContent==='Zeitplan speichern').emit('click');await flush();
  const scheduled=writes.pop().b;
  assert.equal(scheduled.kind,'schedule');assert.equal(scheduled.version,1);assert.equal(scheduled.input,'6');
  const manual=plan.find(e=>e.tagName==='textarea');
  const applyGuide=plan.find(e=>e.textContent==='EPG-Einstellungen speichern');
  manual.value='http://private';applyGuide.emit('click');await flush();assert.equal(writes.length,0);
  const backendChoice=plan.find(e=>e.tagName==='select'&&e.children.some(child=>child.value==='epgd'));
  assert(backendChoice);assert.equal(backendChoice.value,'server');backendChoice.value='epgd';
  manual.value='I-1-10001-1=One.de@Koln';applyGuide.emit('click');await flush();
  const savedGuide=writes.pop().b;
  assert.equal(savedGuide.kind,'guide');assert.equal(savedGuide.version,3);
  assert.equal(savedGuide.input,'6|-60|I-1-10001-1=One.de@Koln|epgd');
  // Guide settings use a bounded, native-only channel page. Do not fetch
  // a complete playlist or infer mappings from names/weak matches.
  const originalSources=planning.getIptvSources;
  let previewReads=0,badPreview=false;
  planning.getIptvSources=async o=>{
    if(!o.query?.guidePreview)return {...await originalSources(o),guideProviderVersion:'configured:1:2:3'};
    ++previewReads;
    assert.equal(o.query.guideVersion,3);assert.equal(o.query.expectedRevision,1);
    assert.equal(o.query.providerVersion,'configured:1:2:3');
    const ids=o.query.nativeIds.split(',');
    assert.equal(ids.length,4);assert(!ids.includes('I-1-10005-1'));
    return {source:badPreview?'foreign':sourceId,generation,revision:1,guideVersion:3,provider:'https',
      rows:ids.map((nativeId,i)=>({nativeId,currentId:i===0?'One.de':null,currentState:i===0?'valid':'missing',
        currentOrigin:i===0?'manual':null,catalogId:i===3?'Strong.de':null,catalogState:i===3?'suggested':'none',conflict:false}))};
  };
  pick.value=sourceId;pick.emit('change');await flush();
  const originalGuideChannels=planning.getIptvChannels;
  let guideRead,releaseGuide;
  const guideRow=(n,name,catalog)=>({entryId:'iptv_'+String(n).repeat(32),name,kind:'live',
    nativeChannelId:'I-1-1000'+n+'-1',catalog});
  const candidates=[
    guideRow(1,'One',{match:'manual',mapped:true,candidates:[{channelId:'One.de',feedId:''}]}),
    guideRow(2,'Regional',{match:'strong',candidates:[{channelId:'WDR.de',feedId:'Koeln'}]}),
    guideRow(3,'Ambiguous',{match:'ambiguous',candidates:[]}),
    guideRow(4,'Strong',{match:'strong',candidates:[{channelId:'Strong.de',feedId:''}]}),
    {...guideRow(5,'Unbound',{}),nativeChannelId:''}];
  planning.getIptvChannels=async o=>{
    if(!o.query.nativeOnly)return originalGuideChannels(o);
    guideRead=o;assert.equal(o.query.nativeOnly,'1');assert.equal(o.query.matches,'1');assert.equal(o.query.limit,50);
    if(releaseGuide)await new Promise(r=>{releaseGuide=r;});
    return {sourceId,generation,items:candidates,nextAfter:null,catalogState:'ready'};
  };
  plan.find(e=>e.textContent==='Zuordnungen anzeigen').emit('click');await flush();
  assert(guideRead);assert.equal(writes.length,0);
  assert(plan.find(e=>e.textContent.includes('One.de (im XMLTV-Angebot noch nicht geprüft)')));
  assert(plan.find(e=>e.textContent.includes('WDR.de@Koeln')));
  assert(plan.find(e=>e.textContent.includes('Mehrdeutige Katalogzuordnung')));
  assert(!plan.find(e=>e.textContent==='Unbound'));
  assert.equal(previewReads,0);
  const verifyGuide=plan.find(e=>e.textContent==='XMLTV-Angebot prüfen');
  assert(!verifyGuide.disabled);verifyGuide.emit('click');await flush();
  assert.equal(previewReads,1);assert.equal(writes.length,0);
  assert(plan.find(e=>e.textContent==='XMLTV (gespeichert): One.de – vorhanden'));
  assert(plan.find(e=>e.textContent==='XMLTV-Katalog-ID: Strong.de – verfügbar'));
  badPreview=true;verifyGuide.emit('click');await flush();
  assert(!plan.find(e=>e.textContent==='XMLTV (gespeichert): One.de – vorhanden'));
  assert(plan.find(e=>e.textContent.startsWith('XMLTV-Prüfung nicht bestätigt')));
  badPreview=false;

  const currentManual=plan.find(e=>e.tagName==='textarea');
  currentManual.value='I-1-10001-1=Existing.de';
  plan.find(e=>e.textContent==='Vorschlag übernehmen').emit('click');
  assert.equal(currentManual.value,'I-1-10001-1=Existing.de');
  assert(plan.find(e=>e.textContent.includes('Vorhandene EPG-Zuordnung bleibt erhalten')));
  const strong=plan.find(e=>e.children.some(c=>c.textContent==='Strong'));
  strong.find(e=>e.textContent==='Vorschlag übernehmen').emit('click');
  assert.equal(currentManual.value,'I-1-10001-1=Existing.de\nI-1-10004-1=Strong.de');
  assert.equal(writes.length,0);
  plan.find(e=>e.textContent==='EPG-Einstellungen speichern').emit('click');await flush();
  assert.equal(writes.pop().b.input,'6|-60|I-1-10001-1=Existing.de,I-1-10004-1=Strong.de');
  releaseGuide=true;
  plan.find(e=>e.textContent==='Zuordnungen anzeigen').emit('click');await flush();
  pick.value='';pick.emit('change');releaseGuide();await flush();
  assert(guideRead.signal.aborted);
  assert(!plan.find(e=>e.textContent.includes('One.de (im XMLTV-Angebot')));
  releaseGuide=null;pick.value=sourceId;pick.emit('change');await flush();
  planning.getIptvChannels=originalGuideChannels;
  const panel=plan.find(e=>e.tagName==='details'&&e.children.some(c=>c.textContent==='VDR-Import vorbereiten'));
  assert(!panel.hidden);panel.open=true;panel.emit('toggle');await flush();
  const contains=s=>panel.find(e=>e.textContent.includes(s));
  const press=async s=>{const el=panel.find(e=>e.textContent===s);assert(el&&!el.disabled,s);el.emit('click');await flush();};
  assert(!contains('Film')&&!contains('Radio'));await press('Seite auswählen');await press('Weitere Kandidaten');await press('Seite auswählen');
  assert(contains('4 von maximal 100'));
  await press('Mit VDR abgleichen');assert.equal(nativeReads.length,2);
  assert(contains('3 VDR-Sender geprüft · 3 von 4'));assert(contains('Nr. 5 news'));assert(contains('Live-Typ prüfen'));
  assert(contains('Name mehrfach ausgewählt'));assert(contains('Music — Kein gleicher Name'));
  assert(!contains('An VDR anhängen: News'));assert(!contains('An VDR anhängen: Jazz'));
  window.confirm=()=>false;
  await press('An VDR anhängen: Music');assert.equal(imports.length,0);
  scenario='changed';await press('Mit VDR abgleichen');assert(contains('1 neu, 1 entfernt, 1 umbenannt'));
  await press('Entfernen: Music');assert(!contains('Kein gleicher Name'));
  for(scenario of ['partial','cycle','foreign']){
    await press('Mit VDR abgleichen');assert(contains('Abgleich unvollständig'));assert(!contains('Nr. 5 news'));
  }
  scenario='normal';revision=1;await press('Mit VDR abgleichen');assert(contains('Katalog geändert'));
  assert(contains('0 von maximal 100'));
  pick.emit('change');await flush();panel.open=true;panel.emit('toggle');await flush();await press('Seite auswählen');
  scenario='delay';await press('Mit VDR abgleichen');pick.value='';pick.emit('change');unblock();await flush();
  assert(nativeReads.at(-1).signal.aborted);assert(panel.hidden);assert(!contains('VDR-Sender geprüft'));
  scenario='normal';pick.value=sourceId;pick.emit('change');await flush();panel.open=true;panel.emit('toggle');await flush();
  await press('Seite auswählen');await press('Mit VDR abgleichen');
  window.confirm=()=>true;state='succeeded';await press('An VDR anhängen: Music');
  assert.equal(imports.length,1);assert.equal(imports[0].b.entryId,'iptv_'+'4'.repeat(32));
  assert.equal(imports[0].b.selectionVersion,1);assert(plan.find(e=>e.textContent==='VDR-Kanal bestätigt.'));
  state='dispatching';
  assert.equal(writes.length,0);planner.dispose();

  {
    const host=doc.createElement('article'),published=[],stream=events();
    let incomplete=true,foreign=false,delay=false,resolvePreview,publicationReads=0;
    const owner=window.VdrSuiteIptv.renderSettings(host,{backendId:'local',activation:{desiredEnabled:true,revision:1},
      createOperationSource:()=>stream,api:{...api,
        getIptvSources:async o=>{
          if(o.query?.publicationPreview){
            ++publicationReads;
            const result={source:foreign?'f'.repeat(32):sourceId,generation,revision:1,guideVersion:3,
              backend:'epgd',previousBackend:'extepg',mapped:incomplete?0:1,total:1,digest:incomplete?'':'d'.repeat(64)};
            return delay?new Promise(r=>{resolvePreview=()=>r(result);}):result;
          }
          return {...await api.getIptvSources(o),guideProviderVersion:'configured:1:2:3'};
        },
        publishIptvGuide:async(o,b)=>{published.push({o,b});return {operationId};}
      }});
    await flush();
    const picker=host.find(e=>e.tagName==='select');picker.value=sourceId;picker.emit('change');await flush();
    const press=async name=>{const el=host.find(e=>e.textContent===name);assert(el);el.emit('click');await flush();};
    const approval=()=>host.find(e=>e.textContent==='EPG übergeben');
    assert(approval().disabled);assert.equal(publicationReads,0);
    await press('EPG-Übergabe prüfen');assert(approval().disabled);
    incomplete=false;foreign=true;await press('EPG-Übergabe prüfen');assert(approval().disabled);
    foreign=false;await press('EPG-Übergabe prüfen');assert(!approval().disabled);
    window.confirm=()=>false;await press('EPG übergeben');assert.equal(published.length,0);
    delay=true;await press('EPG-Übergabe prüfen');
    picker.value='';picker.emit('change');resolvePreview();await flush();
    assert(!approval());
    delay=false;picker.value=sourceId;picker.emit('change');await flush();
    await press('EPG-Übergabe prüfen');assert(!approval().disabled);
    window.confirm=()=>true;state='dispatching';
    await press('EPG übergeben');assert.equal(published.length,1);
    assert.deepEqual(JSON.parse(JSON.stringify(published[0].b)),{sourceId,expectedRevision:1,generation,
      guideVersion:3,providerVersion:'configured:1:2:3',digest:'d'.repeat(64),switchBackend:true});
    assert(host.find(e=>e.textContent==='EPG-Übergabe läuft …'));
    state='succeeded';stream.emit('operation',{operationId});await flush();
    assert(host.find(e=>e.textContent.includes('Nativen Import nicht bestätigt.')));
    state='dispatching';owner.dispose();
  }

  {
    const host=doc.createElement('article'),saved=[];
    let catalog={enabled:false,countries:'',version:0,state:'disabled'};
    const owner=window.VdrSuiteIptv.renderSettings(host,{backendId:'local',activation:{desiredEnabled:true,revision:1},
      api:{...api,getIptvSources:async()=>({backendId:'local',sources:[],catalog}),
        saveIptvSource:async(o,b)=>{saved.push(b);catalog={enabled:b.input!=='off',countries:'DE,AT',version:b.version+1,
          state:b.input==='off'?'disabled':'loading'};return {backendId:'local',catalog};}}});
    await flush();
    const box=()=>host.find(e=>e.type==='checkbox'&&e.className!=='iptv-logo-consent');
    const consent=()=>host.find(e=>e.className==='iptv-logo-consent');
    assert.equal(consent().checked,false);
    const apply=async()=>{host.find(e=>e.textContent==='Senderkatalog speichern').emit('click');await flush();};
    box().checked=true;host.find(e=>e.placeholder==='DE,AT,CH (leer = alle)').value='de, at';await apply();
    assert.deepEqual([saved[0].kind,saved[0].input,saved[0].version,saved[0].sourceId],['catalog','on:DE,AT',0,'']);
    assert(host.find(e=>e.textContent==='Wird geladen …'));
    assert.equal(consent().checked,false);consent().checked=true;await apply();
    assert.equal(saved[1].input,'on+logos:DE,AT');saved.splice(1,1);
    box().checked=false;await apply();
    assert.deepEqual([saved[1].input,saved[1].version],['off',2]);
    owner.dispose();
  }
  const card=doc.createElement('article');const owner=window.VdrSuiteIptv.renderSettings(card,{api,backendId:'local',activation:{desiredEnabled:true,revision:1},mutationHeaders:()=>({'X-CSRF-Token':'fixture'}),createOperationSource:()=>opStream});await flush();
  const picker=card.find(e=>e.tagName==='select');picker.value=sourceId;picker.emit('change');
  const url=card.find(e=>e.type==='password');assert.equal(url.value,'');url.value='https://example.test/playlist?token=fixture';
  card.find(e=>e.textContent==='Quelle speichern').emit('click');await flush();assert.equal(writes[0].b.expectedRevision,1);assert.equal(url.value,'');
  assert.equal(writes[0].o.headers['X-CSRF-Token'],'fixture');
  card.find(e=>e.textContent==='Playlist aktualisieren').emit('click');await flush();assert.equal(writes[1].o.idempotencyKey,'fixture-key');assert.equal(writes[1].b.sourceId,sourceId);
  state='succeeded';opStream.emit('operation',{operationId});await flush();assert(card.find(e=>e.textContent==='Playlist aktualisiert.'));assert(opStream.closed);
  assert(card.find(e=>e.tagName==='details'&&e.open));
  assert(card.find(e=>e.textContent==='4 von 4 Sendern ausgewählt'));
  const control=label=>card.find(e=>e.tagName==='label'&&e.textContent===label+' ').children[0];
  const mode=control('Eingabe'),server=control('Server-Adresse'),user=control('Benutzername'),password=control('Passwort');
  const save=card.find(e=>e.textContent==='Quelle speichern');
  url.value='private';mode.value='xtream';mode.emit('change');assert.equal(url.value,'');
  assert.equal(password.type,'password');assert.equal(user.type,'password');
  user.value='ä+ &';password.value='p?#/=';
  for(const invalid of ['ftp://example.test','https://a@b','https://example.test?a','https://example.test#x','https://host:99999']){
    server.value=invalid;save.emit('click');await flush();assert.equal(writes.length,2);
  }
  server.value='https://example.test:8443/path/';control('Ausgabe').value='m3u8';
  save.emit('click');await flush();assert.equal(writes.length,3);
  assert.equal(writes[2].b.input,'https://example.test:8443/path/get.php?username=%C3%A4%2B%20%26&password=p%3F%23%2F%3D&type=m3u_plus&output=m3u8');
  assert.equal(writes[2].b.sourceId,sourceId);assert.equal(writes[2].b.expectedRevision,1);
  assert.equal(writes[2].b.kind,'xtream');assert.equal(user.value+password.value+server.value,'');
  source.kind='xtream';source.account={state:'active',activeConnections:0,maxConnections:3,categoryCount:7,ts:true,hls:true,checkedAt:1700000000};
  picker.value=sourceId;picker.emit('change');assert.equal(mode.value,'xtream');
  const summary=card.find(e=>e.textContent.includes('Xtream-Konto: Aktiv'));
  assert(summary.textContent.includes('Verbindungen: 0 von 3')&&summary.textContent.includes('Live-Kategorien: 7'));
  source.account={state:'denied'};picker.emit('change');assert(summary.textContent.includes('Anmeldung abgelehnt'));
  picker.value='';picker.emit('change');assert.equal(summary.textContent,'');control('Name').value='Sport';
  mode.value='xtream-live';mode.emit('change');server.value='http://example.test';user.value='u';password.value='p';
  save.emit('click');await flush();assert.equal(writes[3].b.expectedRevision,0);assert.equal(writes[3].b.kind,'xtream-live');
  assert.equal(writes[3].b.input,'http://example.test/get.php?username=u&password=p&type=m3u_plus&output=ts');
  const unknown=card.find(e=>e.type==='checkbox'&&e.value==='xx');
  unknown.checked=false;unknown.emit('change');
  assert(card.find(e=>e.textContent==='3 von 4 Sendern ausgewählt'));
  const country=card.find(e=>e.type==='checkbox'&&e.value==='AT');
  country.checked=false;country.emit('change');
  assert(card.find(e=>e.textContent==='1 von 4 Sendern ausgewählt'));
  const groups=control('Anbietergruppe');groups.value='Other';groups.emit('change');
  const override=control('Sprache der Gruppe');override.value='de';override.emit('change');
  assert(card.find(e=>e.textContent==='2 von 4 Sendern ausgewählt'));
  card.find(e=>e.textContent==='Auswahl speichern').emit('click');await flush();
  assert.equal(writes[4].b.kind,'selection');assert.equal(writes[4].b.input,'de,en|DE,ZZ|*');
  assert.equal(writes[4].b.corrections[0][0],'Other');assert.equal(writes[4].b.corrections[0][1],'de');
  password.value='private';picker.emit('change');assert.equal(password.value,'');
  password.value='private';owner.dispose();assert.equal(password.value,'');console.log('IPTV mount and settings: PASS');
}
async function runVod(){
  const parent=doc.createElement('main'),stream=events(),reads=[],metadata=[],images=[],revoked=[];
  const id='a'.repeat(32),id2='c'.repeat(32),liveGeneration='b'.repeat(32),vodGeneration='d'.repeat(32),vodGeneration2='e'.repeat(32);
  const movie={id:'vod_'+id+'_m_p1',title:'Film <Original>',year:2021,category:'Kino',plot:'Originaltext'};
  const show={id:'vod_'+id+'_s_p9',title:'Serie',year:2022};
  const ep={id:'vod_'+id+'_e_p10',seriesId:show.id,title:'Erwachen',season:1,episode:1};
  const special={id:'vod_'+id+'_e_p11',seriesId:show.id,title:'Special',season:0,episode:1};
  const other={id:'vod_'+id2+'_m_p7',title:'Anderer Film',year:0};
  let sources=[
    {sourceId:id,name:'Xtream',kind:'xtream',generation:liveGeneration,catalogCurrent:true,vodGeneration,vodCurrent:true},
    {sourceId:id2,name:'M3U',kind:'m3u-file',generation:liveGeneration,catalogCurrent:true,vodGeneration:vodGeneration2,vodCurrent:false}
  ];
  let expanded=false,delayed=null,delayedMetadata=null,revokedAccess=false,loadFailure=false;
  let nextMode=false,delayEpisodePage=null;
  const numbered=(number,season=1)=>({id:'vod_'+id+'_e_p'+(season*1000+number),seriesId:show.id,title:'Test '+season+'-'+number,season,episode:number});
  const duplicate={...ep,id:'vod_'+id+'_e_p99',title:'Erwachen zweite Fassung'};
  const firstPage=[ep,duplicate,...Array.from({length:48},(_,index)=>numbered(index+2))];
  let serial=0,liveStarted=0,liveDestroyed=0;
  window.document=doc;
  const pageHandlers=new Set();
  window.addEventListener=(name,handler)=>{if(name==='pagehide')pageHandlers.add(handler);};
  window.removeEventListener=(name,handler)=>{if(name==='pagehide')pageHandlers.delete(handler);};
  const keepaliveRequests=[];
  window.fetch=async(path,options)=>{
    keepaliveRequests.push({path,body:JSON.parse(options.body),keepalive:options.keepalive});
    try{const result=await window.VdrSuiteClientApi.requestJson(path,options);return {ok:true,json:async()=>result};}
    catch(error){return {ok:false,status:error.status||503};}
  };
  const mutations=[],progressReads=[],saved=new Map();let delayedCreate=null,currentResource=null;
  const stateFor=resource=>saved.get(resource)||{positionSeconds:0,completed:false,revision:0};
  let vodContentType='video/mp4', resumeAvailable=false, copyResume=false,failStop=false,seekSerial=0,workerFinished=false;
  const sessionFor=body=>{
    currentResource=body.resourceId;
    const adapted=body.presentationProfileId==='progressive-fmp4';
    const explicitSeek=body.positionSeconds!==undefined;
    const target=explicitSeek?body.positionSeconds:body.resume?stateFor(body.resourceId).positionSeconds:0;
    const copy=copyResume&&target>0;
    const sessionId=explicitSeek?'ms_seek_'+(++seekSerial):adapted?'ms_compat':'ms_fixture';
    return {mediaSession:{id:sessionId,backendId:body.backendId,resourceKind:body.resourceKind,
      resourceId:body.resourceId,presentationProfileId:adapted?'progressive-fmp4':'vod-progressive-direct',
      contentType:adapted?'video/mp4':vodContentType,
      playbackContract:{contractVersion:1,resourceMode:'vod',seek:{supported:adapted&&resumeAvailable,mode:'replacement-session-restart'},playback:{
        presentationBasePositionSeconds:copy?0:target,
        positionSeconds:explicitSeek||copy?target:null,
        ...(copy?{presentationTimestampOffsetSeconds:-60}:{})}},progress:stateFor(body.resourceId),
      mediaPath:'/api/v1/media/sessions/'+sessionId+(adapted?'/vod/stream.mp4':'/vod/video')}};
  };
  window.VdrSuiteClientApi={requestJson:async(path,options)=>{
    assert.equal(path,'/api/v1/addons/iptv/playback-sessions');
    const body=JSON.parse(options.body);
    if(body.operation==='state'){
      progressReads.push(body);return {resourceId:body.resourceId,progress:stateFor(body.resourceId)};
    }
    if(body.operation==='history'){
      progressReads.push(body);
      const items=[...saved].filter(([key,value])=>key.startsWith('iptv-vod:'+body.sourceId+':'+body.generation+':')&&value.positionSeconds>0&&!value.completed)
        .map(([key,progress])=>{const parts=key.split(':');return {id:parts[4],type:parts[3],title:parts[4]===movie.id?movie.title:'Folge',progress};});
      return {sourceId:body.sourceId,generation:body.generation,items};
    }
    mutations.push(body);
    if(body.operation==='progress'||body.operation==='progress-stop'){
      const old=stateFor(currentResource);
      if(body.expectedRevision!==old.revision)throw Object.assign(new Error('conflict'),{status:409});
      const progress={positionSeconds:body.positionSeconds,completed:body.completed,revision:old.revision+1};
      saved.set(currentResource,progress);
      return {progress,...(workerFinished?{presentationCompleted:true}:{})};
    }
    if(body.operation==='stop'){
      if(failStop){failStop=false;throw new Error('stop not confirmed');}
      return {mediaSession:{id:body.sessionId,state:'ended'}};
    }
    if(body.resume&&!resumeAvailable)throw Object.assign(new Error('resume unavailable'),{status:422});
    return delayedCreate||sessionFor(body);
  }};
  vm.runInNewContext(fs.readFileSync('web/frontend/api/playback-owner-lifecycle.js','utf8'),{window});
  vm.runInNewContext(fs.readFileSync('web/frontend/api/session-frontend-sync.js','utf8'),{window});
  const realVod=window.VdrSuiteLivePlayback.createVodPanel;
  window.VdrSuiteLivePlayback={createVodPanel:realVod,createLivePanel(){return {element:doc.createElement('video'),start(){++liveStarted;},destroy(){++liveDestroyed;return Promise.resolve();}};}};
  window.Blob=Blob;window.URL={createObjectURL:()=> 'blob:fixture-'+(++serial),revokeObjectURL:url=>revoked.push(url)};
  const api={
    getIptvLibrary:async()=>{if(revokedAccess)throw Object.assign(new Error(),{status:403});
      return {backendId:'local',enabled:true,sources:sources.map(s=>({...s}))};},
    getIptvGroups:async()=>({sourceId:id,generation:liveGeneration,items:[],nextAfter:null}),
    getIptvChannels:async({query:q,signal})=>{
      reads.push({...q,signal});
      const result={sourceId:q.sourceId,generation:q.generation,items:[],nextOffset:null,total:0};
      if(!q.vod)return {...result,items:[{entryId:'iptv_'+'f'.repeat(32),name:'Live fixture',kind:'live'}],nextAfter:null};
      if(q.vod==='movie'){
        if(delayed&&q.sourceId===id)return delayed;
        return {...result,items:[q.sourceId===id?movie:other],total:q.sourceId===id?25:1,nextOffset:q.sourceId===id&&q.offset===0?24:null};
      }
      if(q.vod==='series')return {...result,items:q.sourceId===id?[show]:[],total:q.sourceId===id?1:0};
      if(q.vod==='seasons'){
        if(q.loadEpisodes==='1'){
          if(loadFailure)return {...result,items:[0,1],episodeRefreshFailed:true};
          expanded=true;
        }
        return {...result,items:expanded?(nextMode?[0,1,3]:[0,1]):[]};
      }
      if(q.vod==='episode'){
        if(nextMode&&q.season===1){
          if(q.offset===50&&delayEpisodePage)return delayEpisodePage;
          return {...result,items:q.offset===50?[numbered(50),numbered(51)]:firstPage,
            nextOffset:q.offset===0?50:null,total:52};
        }
        if(nextMode&&q.season===3)return {...result,items:[numbered(1,3)],total:1};
        return {...result,items:q.season===1?[ep]:q.season===0?[special]:[],total:1};
      }
      throw new Error('unexpected VOD query');
    },
    resolveIptvVodMetadata:async o=>{
      metadata.push(o);
      if(delayedMetadata)return delayedMetadata;
      const candidate={providerId:'tmdb',externalNamespace:o.series?'tv-episode':o.item.id.includes('_s_')?'tv':'movie',externalId:'1',posterReference:'/poster.jpg',overview:'TMDB plot'};
      return {status:'matched',movie:candidate,series:candidate,episode:candidate};
    },
    getMetadataArtworkImage:async o=>{images.push(o);return {contentType:'image/jpeg',bytes:new Uint8Array([255,216,255]).buffer};}
  };
  // The separate Online-Videothek uses the same VOD owner directly, without
  // a preliminary live catalog request or a second simultaneous mount.
  const scopedParent=doc.createElement('main'),vodStream=events(),liveStream=events();
  let groupReads=0,libraryReads=0;
  const scopedApi={...api,
    getIptvGroups:async o=>{++groupReads;return api.getIptvGroups(o);},
    getIptvLibrary:async o=>{++libraryReads;return api.getIptvLibrary(o);}};
  const online=window.VdrSuiteIptv.mount(scopedParent,{api:scopedApi,backendId:'local',section:'vod',createSource:()=>vodStream});
  await flush();
  assert(scopedParent.find(e=>e.tagName==='h3'&&e.textContent==='Online-Videothek'));
  assert(!scopedParent.find(e=>e.tagName==='button'&&e.textContent==='Live-TV'));
  assert(scopedParent.find(e=>e.tagName==='button'&&e.textContent==='Filme')['aria-pressed']==='true');
  assert.equal(libraryReads,1);
  assert.equal(groupReads,0);
  assert.deepEqual(reads.map(r=>r.vod),['movie']);
  assert(scopedParent.find(e=>e.className==='iptv-vod-card'&&e.children.some(x=>x.textContent===movie.title)));
  scopedParent.find(e=>e.tagName==='button'&&e.textContent==='Serien').emit('click');await flush();
  assert.deepEqual(reads.map(r=>r.vod),['movie','series']);
  assert.equal(groupReads,0);
  online.dispose();assert(vodStream.closed);assert.equal(scopedParent.children.length,0);
  const live=window.VdrSuiteIptv.mount(scopedParent,{api:scopedApi,backendId:'local',section:'live',createSource:()=>liveStream});
  await flush();
  assert(!scopedParent.find(e=>e.tagName==='button'&&['Filme','Serien'].includes(e.textContent)));
  assert.equal(reads.at(-1).vod,undefined);assert.equal(groupReads,1);assert.equal(libraryReads,2);
  assert(scopedParent.find(e=>e.textContent==='Live fixture'));
  live.dispose();assert(liveStream.closed);
  reads.length=0;
  const view=window.VdrSuiteIptv.mount(parent,{api,backendId:'local',createSource:()=>stream,mutationHeaders:()=>({'X-CSRF-Token':'fixture'})});
  const press=async label=>{const el=parent.find(e=>e.tagName==='button'&&e.textContent===label);assert(el,label);el.emit('click');await flush();};
  const card=title=>parent.find(e=>e.className==='iptv-vod-card'&&e.children.some(x=>x.textContent===title));
  const select=title=>parent.find(e=>e.tagName==='select'&&e.children.some(x=>x.value===title));
  await flush();assert.equal(reads.filter(r=>r.vod).length,0);assert.equal(metadata.length,0);
  await press('Live fixture');assert.equal(liveStarted,1);
  await press('Senderkatalog');
  await press('Filme');
  assert.equal(liveDestroyed,0,'opening VOD must not interrupt active live TV');
  assert(parent.find(e=>e.tagName==='fieldset'&&e.children.some(x=>x.textContent==='Senderkatalog (IPTV-org)')).hidden);
  assert.equal(reads.at(-1).vod,'movie');assert.equal(reads.at(-1).generation,vodGeneration);
  assert(card(movie.title));assert.equal(metadata.length,0);assert.equal(images.length,0);
  assert(parent.find(e=>e.className==='iptv-stations').hidden);
  assert(parent.find(e=>e.textContent==='25 Titel'));
  await press('Weitere Titel');assert.equal(reads.at(-1).offset,24);
  await press('Vorherige Titel');assert.equal(reads.at(-1).offset,0);
  card(movie.title).emit('click');await flush();
  assert.equal(metadata.length,1);assert.equal(metadata[0].item.id,movie.id);assert.equal(metadata[0].headers['X-CSRF-Token'],'fixture');
  assert.equal(images.length,1);assert(parent.find(e=>e.tagName==='img'&&e.src==='blob:fixture-1'));
  assert(parent.find(e=>e.textContent==='Originaltext'));
  card(movie.title).emit('click');await flush();assert.equal(metadata.length,1,'same selection does not repeat lookup');
  await press('Abspielen');
  assert.equal(liveDestroyed,1);
  assert.equal(mutations[0].resourceId,'iptv-vod:'+id+':'+vodGeneration+':movie:'+movie.id);
  assert(parent.find(e=>e.tagName==='video'&&e.src==='/api/v1/media/sessions/ms_fixture/vod/video'));
  await press('Wiedergabe stoppen');
  assert.equal(mutations[1].operation,'stop');assert.equal(mutations[1].resourceKind,'iptv-vod');
  const movieResource='iptv-vod:'+id+':'+vodGeneration+':movie:'+movie.id;
  const currentVideo=()=>parent.find(e=>e.tagName==='video'&&e.src);
  vodContentType='video/webm';
  await press('Abspielen');
  let movieVideo=currentVideo();movieVideo.duration=200;movieVideo.currentTime=0;
  movieVideo.emit('loadedmetadata');movieVideo.emit('playing');
  const beforeProgress=mutations.length;
  movieVideo.currentTime=15;movieVideo.emit('timeupdate');await flush();
  assert.equal(mutations.length,beforeProgress,'no per-timeupdate write traffic');
  movieVideo.currentTime=45;movieVideo.emit('timeupdate');await flush();
  assert.equal(mutations.at(-1).operation,'progress');assert.equal(mutations.at(-1).expectedRevision,0);
  assert.equal(stateFor(movieResource).positionSeconds,45);
  movieVideo.currentTime=51;movieVideo.emit('pause');await flush();
  assert.equal(stateFor(movieResource).positionSeconds,51);
  movieVideo.currentTime=65;await press('Wiedergabe stoppen');
  assert.equal(mutations.at(-1).operation,'progress-stop');assert.equal(stateFor(movieResource).positionSeconds,65);
  assert(parent.find(e=>e.textContent==='Fortsetzen: '+movie.title+' · 01:05'));
  vodContentType='video/x-matroska';
  await press('Fortsetzen');
  movieVideo=currentVideo();movieVideo.duration=200;movieVideo.currentTime=0;movieVideo.emit('loadedmetadata');
  assert.equal(movieVideo.currentTime,65,'resume seeks on native metadata readiness');
  await press('Von Anfang');
  movieVideo=currentVideo();movieVideo.duration=200;movieVideo.currentTime=0;movieVideo.emit('loadedmetadata');
  assert.equal(movieVideo.currentTime,0,'explicit restart does not seek to saved position');
  movieVideo.emit('playing');movieVideo.currentTime=200;movieVideo.emit('ended');await flush();
  assert(stateFor(movieResource).completed);assert.equal(stateFor(movieResource).positionSeconds,0);
  assert(parent.find(e=>e.textContent==='Gesehen'&&!e.hidden));
  assert(!parent.find(e=>e.textContent==='Fortsetzen: '+movie.title+' · 01:05'));
  await press('Wiedergabe stoppen');assert.equal(mutations.at(-1).operation,'stop');
  // CAS conflict from another player is never blindly re-issued.
  await press('Erneut abspielen');
  movieVideo=currentVideo();movieVideo.duration=200;movieVideo.currentTime=0;movieVideo.emit('loadedmetadata');movieVideo.emit('playing');
  saved.set(movieResource,{positionSeconds:99,completed:false,revision:stateFor(movieResource).revision+1});
  movieVideo.currentTime=45;movieVideo.emit('timeupdate');await flush();
  const afterConflict=mutations.length;
  movieVideo.currentTime=90;movieVideo.emit('pause');await flush();
  assert.equal(mutations.length,afterConflict,'stale actor session must not overwrite progress');
  await press('Wiedergabe stoppen');assert.equal(mutations.at(-1).operation,'stop');
  assert.equal(stateFor(movieResource).positionSeconds,99);
  // An actual progress notification refreshes the mounted rail/detail.
  stream.emit('update',{backendId:'local',changedDomains:['continueWatching']});await flush();
  assert(parent.find(e=>e.textContent==='Fortsetzen: '+movie.title+' · 01:39'));
  await press('Fortsetzen');
  movieVideo=currentVideo();movieVideo.duration=200;movieVideo.currentTime=0;movieVideo.emit('loadedmetadata');movieVideo.emit('playing');
  assert.equal(movieVideo.currentTime,99);
  movieVideo.currentTime=105;
  for(const handler of [...pageHandlers])handler();
  await flush();
  assert.equal(keepaliveRequests.at(-1).keepalive,true);
  assert.equal(keepaliveRequests.at(-1).body.operation,'progress-stop');
  assert.equal(stateFor(movieResource).positionSeconds,105);
  await press('Wiedergabe stoppen');
  await press('Fortsetzen');
  movieVideo=currentVideo();assert(movieVideo);
  movieVideo.emit('error');await flush();
  assert.equal(mutations.at(-1).operation,'stop');
  assert(parent.find(e=>e.textContent.includes('Format oder Codec')));
  assert(!currentVideo(),'unsupported native decoder releases the same session');
  await press('Wiedergabe stoppen');
  // Same actual mounted IPTV owner: decoder failure with saved progress asks
  // before beginning; subsequent explicit retry replaces the direct session.
  const priorFetch=window.fetch, compatGets=[];
  let cancelled=0, emptyCompat=false, controlledRead=false, copyRead=null, copyBuffer=null, copyRange=null,mseDurationOverride;
  window.MediaSource=class {
    static isTypeSupported(){return true;}
    constructor(){this.readyState='open';}
    endOfStream(){
      this.readyState='ended';
      this.duration=mseDurationOverride??(copyBuffer?.buffered.length?copyBuffer.buffered.end(copyBuffer.buffered.length-1):NaN);
    }
    addSourceBuffer(){
      const events={};
      copyBuffer={updating:false,buffered:{length:0},
        addEventListener(k,f){(events[k]||=[]).push(f);},
        removeEventListener(k,f){events[k]=(events[k]||[]).filter(x=>x!==f);},
        appendBuffer(bytes){
          if(String.fromCharCode(...bytes.slice(4,8))!=='moov'&&copyRange){
            const [start,end]=copyRange;
            this.buffered={length:1,start:()=>start,end:()=>end};
          }
          for(const f of [...(events.updateend||[])])f();
        },
        remove(){for(const f of [...(events.updateend||[])])f();}
      };
      return copyBuffer;
    }
  };
  window.ReadableStream=class {};
  window.AbortController=AbortController;
  window.fetch=(path,options)=>{
    if(options.method!=='GET')return priorFetch(path,options);
    compatGets.push(path);
    return Promise.resolve({ok:true,body:{getReader:()=>({
      read:()=>emptyCompat?Promise.resolve({done:true}):new Promise(resolve=>{if(copyResume||controlledRead)copyRead=resolve;}),cancel:()=>{++cancelled;return Promise.resolve();}
    })}});
  };
  await press('Fortsetzen');
  movieVideo=currentVideo();movieVideo.error={code:4};movieVideo.emit('error');await flush();
  assert.equal(mutations.at(-2).operation,'stop');
  assert.equal(mutations.at(-1).resume,true);
  assert(!currentVideo());
  assert.equal(stateFor(movieResource).positionSeconds,105,'saved position preserved until explicit restart');
  await press('Kompatibilitätsmodus · von Anfang');
  assert.equal(mutations.at(-1).presentationProfileId,'progressive-fmp4');
  assert.equal(currentVideo(),movieVideo,'same canonical video owner');
  assert.equal(compatGets.at(-1),'/api/v1/media/sessions/ms_compat/vod/stream.mp4');
  movieVideo.duration=40;movieVideo.currentTime=40;movieVideo.emit('loadedmetadata');movieVideo.emit('playing');
  movieVideo.emit('ended');await flush();
  assert(!stateFor(movieResource).completed,'unconfirmed adapted EOF is not completion');
  await press('Wiedergabe stoppen');
  assert.equal(mutations.at(-1).sessionId,'ms_compat');
  assert.equal(cancelled,1);
  await press('Von Anfang');
  movieVideo=currentVideo();movieVideo.error={code:3};movieVideo.emit('error');await flush();
  assert.equal(mutations.at(-1).presentationProfileId,'progressive-fmp4','explicit restart automatically falls back');
  assert.equal(currentVideo(),movieVideo);
  await press('Wiedergabe stoppen');assert.equal(cancelled,2);
  resumeAvailable=true;
  const checkpoint=stateFor(movieResource).positionSeconds;
  await press('Fortsetzen');
  movieVideo=currentVideo();movieVideo.error={code:4};movieVideo.emit('error');await flush();
  assert.equal(mutations.at(-1).resume,true,'resume requests durable checkpoint, never caller position');
  assert.equal(currentVideo(),movieVideo);
  movieVideo.currentTime=12;movieVideo.emit('loadedmetadata');movieVideo.emit('playing');
  const softwareSwitch=mutations.length;
  await press('+30 s');await flush();
  assert.equal(mutations[softwareSwitch].positionSeconds,checkpoint+12,'save only actual played position before jump');
  assert.equal(mutations[softwareSwitch+1].operation,'stop');
  assert.equal(mutations[softwareSwitch+2].positionSeconds,checkpoint+42);
  assert.equal(currentVideo(),movieVideo);
  movieVideo.currentTime=2;movieVideo.emit('loadedmetadata');movieVideo.emit('playing');
  await press('−30 s');await flush();
  assert.equal(mutations.at(-1).positionSeconds,checkpoint+14,'relative seek uses source rather than local media time');
  movieVideo.currentTime=12;movieVideo.emit('loadedmetadata');movieVideo.emit('playing');
  await press('Wiedergabe stoppen');await flush();
  assert.equal(stateFor(movieResource).positionSeconds,checkpoint+26,'progress is on source timeline');
  assert.equal(cancelled,5);
  // Remux keeps the previous keyframe in the buffer, but it does not play
  // or save progress until the checkpoint itself is actually buffered.
  copyResume=true;
  const copyCheckpoint=stateFor(movieResource).positionSeconds;
  const box=(type,body=[])=>Uint8Array.from([0,0,0,8+body.length,...type.split('').map(c=>c.charCodeAt(0)),...body]);
  const init=box('moov',box('avcC',[1,0x64,0,0x1f]));
  const frag=Uint8Array.from([...box('moof'),...box('mdat',[1])]);
  async function deliver(bytes,range){
    copyRange=range;const read=copyRead;copyRead=null;assert(read);
    read({done:false,value:bytes});await flush();await flush();
  }
  async function startCopy(){
    await press('Fortsetzen');
    movieVideo=currentVideo();let plays=0;
    movieVideo.play=()=>{++plays;return Promise.resolve();};
    movieVideo.error={code:4};movieVideo.emit('error');await flush();
    assert.equal(mutations.at(-1).resume,true);
    await deliver(init,null);assert.equal(copyBuffer.timestampOffset,-60);
    await deliver(frag,[copyCheckpoint-3,copyCheckpoint-1]);
    movieVideo.currentTime=copyCheckpoint-3;movieVideo.emit('loadedmetadata');movieVideo.emit('playing');
    assert.equal(plays,0,'no playback during decoder preroll');
    return ()=>plays;
  }
  await startCopy();
  await press('Wiedergabe stoppen');await flush();
  assert.equal(stateFor(movieResource).positionSeconds,copyCheckpoint,'stopping during preroll preserves checkpoint');
  assert.equal(cancelled,6);
  const plays=await startCopy();
  await deliver(frag,[copyCheckpoint-3,copyCheckpoint+1]);
  assert.equal(movieVideo.currentTime,copyCheckpoint,'absolute source checkpoint is initial MSE position');
  assert.equal(plays(),1);
  movieVideo.emit('playing');movieVideo.currentTime=copyCheckpoint+12;
  const seekInput=parent.find(e=>e.tagName==='input'&&e.placeholder==='HH:MM:SS');
  assert(seekInput);seekInput.value='00:02:30';
  const beforeSeek=mutations.length;
  failStop=true;await press('Springen');
  assert.deepEqual(mutations.slice(beforeSeek).map(m=>m.operation),['progress','stop']);
  assert.equal(stateFor(movieResource).positionSeconds,copyCheckpoint+12,'requested seek does not become progress');
  assert.equal(cancelled,7);
  const retry=mutations.length;
  await press('Springen');await flush();
  assert.equal(mutations[retry].operation,'stop');
  assert.equal(mutations[retry].sessionId,'ms_compat');
  assert.equal(mutations[retry+1].positionSeconds,150);
  assert.equal(mutations[retry+1].resume,undefined);
  assert.equal(currentVideo(),movieVideo,'replacement retains canonical video');
  assert.equal(compatGets.at(-1),'/api/v1/media/sessions/ms_seek_3/vod/stream.mp4');
  await deliver(init,null);assert.equal(copyBuffer.timestampOffset,-60);
  await deliver(frag,[147,149]);
  assert.equal(stateFor(movieResource).positionSeconds,copyCheckpoint+12);
  await deliver(frag,[147,155]);assert.equal(movieVideo.currentTime,150);
  movieVideo.emit('loadedmetadata');movieVideo.emit('playing');movieVideo.currentTime=152;
  await press('Wiedergabe stoppen');await flush();
  assert.equal(stateFor(movieResource).positionSeconds,152,'replacement saves actual source position');
  assert.equal(cancelled,8);
  copyResume=false;
  emptyCompat=true;
  await press('Von Anfang');
  movieVideo=currentVideo();movieVideo.error={code:4};movieVideo.emit('error');await flush();
  assert.equal(mutations.at(-1).operation,'stop','empty adapted stream releases session');
  assert(!currentVideo());
  assert.equal(cancelled,9);
  await press('Wiedergabe stoppen');
  // Real production mount: normal HTTP EOF alone (even with a successful
  // worker) cannot mark completion. Only a complete trailer, actual playing,
  // browser ended and the confirmed worker response permit the second CAS.
  emptyCompat=false;controlledRead=true;
  const trailer=box('mfra',box('mfro',[0,0,0,0,0,0,0,24]));
  async function completeTransport(tail,watchEnd=true){
    await press('Von Anfang');
    movieVideo=currentVideo();movieVideo.error={code:4};movieVideo.emit('error');await flush();
    await deliver(init,null);await deliver(frag,[0,40]);
    movieVideo.currentTime=38;movieVideo.emit('loadedmetadata');movieVideo.emit('playing');movieVideo.emit('timeupdate');await flush();
    if(tail)await deliver(tail,null);
    const read=copyRead;copyRead=null;assert(read);
    read({done:true});await flush();await flush();
    assert(!stateFor(movieResource).completed,'worker/transport EOF cannot mark a film before browser ended');
    if(watchEnd){
      movieVideo.currentTime=40;movieVideo.emit('timeupdate');await flush();
      movieVideo.emit('ended');await flush();await flush();
    }
  }
  workerFinished=true;
  await completeTransport(trailer,false);
  await press('Wiedergabe stoppen');
  assert(!stateFor(movieResource).completed,'closing after delivery but before playing the end is not completion');
  await completeTransport(trailer.slice(0,-2));
  assert.equal(stateFor(movieResource).positionSeconds,40);
  assert(!stateFor(movieResource).completed,'truncated terminal index does not prove complete delivery');
  await press('Wiedergabe stoppen');
  workerFinished=false;
  await completeTransport(trailer);
  assert.equal(stateFor(movieResource).positionSeconds,40);
  assert(!stateFor(movieResource).completed,'valid trailer without worker exit leaves real progress');
  await press('Wiedergabe stoppen');
  workerFinished=true;
  await completeTransport(trailer);
  assert.equal(stateFor(movieResource).positionSeconds,0);
  assert(stateFor(movieResource).completed,'all three facts mark watched');
  assert.equal(mutations.at(-1).completed,true);
  assert.equal(mutations.at(-1).expectedRevision,mutations.at(-2).expectedRevision+1,'completion uses latest CAS revision');
  const confirmed=mutations.length;
  movieVideo.emit('ended');await flush();
  assert.equal(mutations.length,confirmed,'repeated ended is idempotent');
  await press('Wiedergabe stoppen');
  assert(stateFor(movieResource).completed,'STOP must not undo completion');
  workerFinished=false;controlledRead=false;
  const hlsMse=window.MediaSource,hlsReadable=window.ReadableStream,hlsFetch=window.fetch;
  delete window.MediaSource;delete window.ReadableStream;
  window.fetch=priorFetch;
  await press('Details schließen');assert(revoked.includes('blob:fixture-1'));
  const search=parent.find(e=>e.tagName==='input'&&e.placeholder==='Titel suchen');
  search.value='Über';await press('Titel suchen');assert.equal(reads.at(-1).search,'Über');
  await press('Serien');assert(card(show.title));assert.equal(reads.at(-1).vod,'series');assert.equal(metadata.length,1);
  card(show.title).emit('click');await flush();await flush();
  assert.equal(reads.filter(r=>r.loadEpisodes==='1').length,1);
  assert.equal(reads.find(r=>r.loadEpisodes==='1').seriesId,show.id);
  assert.equal(reads.at(-1).vod,'episode');assert.equal(reads.at(-1).season,0);
  const beforeSpecial=metadata.length;await press('Folge 1 · Special');
  assert.equal(metadata.length,beforeSpecial,'season-zero special keeps series artwork and native detail');
  const season=select('1');season.value='1';season.emit('change');await flush();
  assert.equal(reads.at(-1).season,1);
  await press('Folge 1 · Erwachen');
  assert.equal(metadata.at(-1).item.id,ep.id);assert.equal(metadata.at(-1).series.id,show.id);
  let finishCreate;
  delayedCreate=new Promise(r=>{finishCreate=r;});
  await press('Abspielen');
  assert.equal(mutations.at(-1).resourceId,'iptv-vod:'+id+':'+vodGeneration+':episode:'+ep.id);
  const episodeCreate=mutations.at(-1);
  await press('Wiedergabe stoppen');
  finishCreate(sessionFor(episodeCreate));delayedCreate=null;await flush();
  assert.equal(mutations.at(-1).operation,'stop','late create is released');
  assert(!parent.find(e=>e.tagName==='video'&&e.src));
  const before=reads.length,metaBefore=metadata.length;
  stream.emit('update',{backendId:'local',changedDomains:['iptv']});await flush();
  assert.equal(reads.length,before,'same VOD generation must not reopen series or fetch artwork');
  assert.equal(metadata.length,metaBefore);
  const beforeResync=reads.length,oldEpisodeNode=parent.find(e=>e.textContent==='Folge 1 · Erwachen');
  stream.emit('resync',{});await flush();
  assert.equal(reads.length,beforeResync+2);
  assert.equal(reads[beforeResync].vod,'seasons');assert.equal(reads[beforeResync].loadEpisodes,undefined);
  assert.equal(reads.at(-1).vod,'episode');assert.equal(reads.at(-1).season,1);
  assert.equal(metadata.length,metaBefore,'resync does not repeat artwork');
  assert.equal(parent.find(e=>e.textContent==='Folge 1 · Erwachen'),oldEpisodeNode,'unchanged readback preserves the episode button');
  loadFailure=true;await press('Folgen aktualisieren');
  assert(parent.find(e=>e.textContent.includes('Aktualisierung fehlgeschlagen')));
  // Explicit next-episode progression uses the real production player,
  // skips duplicate episode numbers and follows the catalog page/season order.
  nextMode=true;loadFailure=false;await press('Folgen aktualisieren');
  const episodeCreates=()=>mutations.filter(body=>body.resourceKind==='iptv-vod'&&!body.operation);
  const started=episodeCreates().length;
  await press('Folge 1 · Erwachen');
  assert.equal(episodeCreates().length,started,'browsing never starts playback');
  await press('Nächste Folge abspielen');
  assert.equal(episodeCreates().at(-1).resourceId,'iptv-vod:'+id+':'+vodGeneration+':episode:'+numbered(2).id);
  await press('Folge 49 · Test 1-49');
  assert.equal(episodeCreates().length,started+1,'selecting another episode is not autoplay');
  await press('Nächste Folge abspielen');
  assert.equal(reads.at(-1).offset,50);
  assert.equal(episodeCreates().at(-1).resourceId,'iptv-vod:'+id+':'+vodGeneration+':episode:'+numbered(50).id);
  assert.equal(mutations.at(-2).operation,'stop','previous session released before next');
  await press('Nächste Folge abspielen');
  assert.equal(episodeCreates().at(-1).resourceId,'iptv-vod:'+id+':'+vodGeneration+':episode:'+numbered(51).id);
  await press('Nächste Folge abspielen');
  assert.equal(reads.at(-1).season,3,'next known season, not season arithmetic');
  assert.equal(reads.at(-1).offset,0);
  assert.equal(episodeCreates().at(-1).resourceId,'iptv-vod:'+id+':'+vodGeneration+':episode:'+numbered(1,3).id);
  assert(parent.find(e=>e.textContent==='Nächste Folge abspielen').hidden,'end of series offers no successor');
  // A deferred next page loses its authority when the user leaves the series.
  const finalCount=episodeCreates().length;
  season.value='1';season.emit('change');await flush();
  await press('Folge 49 · Test 1-49');
  let finishPage;
  delayEpisodePage=new Promise(r=>{finishPage=r;});
  await press('Nächste Folge abspielen');
  const pendingNext=reads.at(-1);assert.equal(pendingNext.offset,50);
  await press('Filme');
  assert(pendingNext.signal.aborted);
  finishPage({sourceId:id,generation:vodGeneration,items:[numbered(50),numbered(51)],total:52,nextOffset:null});
  await flush();delayEpisodePage=null;
  assert.equal(episodeCreates().length,finalCount,'late successor response cannot start a session');
  assert(revoked.includes('blob:fixture-2')&&revoked.includes('blob:fixture-3'));
  let resolveOld;
  delayed=new Promise(r=>{resolveOld=r;});
  await press('Titel suchen');const old=reads.at(-1);
  const picker=select(id2);picker.value=id2;picker.emit('change');await flush();
  assert(old.signal.aborted);assert(card(other.title));assert.equal(liveDestroyed,1,'live playback was released on VOD start');assert(parent.find(e=>e.textContent.includes('Bisheriger VOD-Katalog')));
  resolveOld({sourceId:id,generation:vodGeneration,items:[movie],total:1,nextOffset:null});await flush();
  assert(!card(movie.title),'late old source page must not render');
  assert(card(other.title));
  let finishMetadata;
  delayedMetadata=new Promise(r=>{finishMetadata=r;});
  card(other.title).emit('click');await flush();
  const oldMetadata=metadata.at(-1),imageCount=images.length;
  await press('Live-TV');assert(oldMetadata.signal.aborted);
  finishMetadata({status:'matched',movie:{providerId:'tmdb',externalId:'4',posterReference:'/old.jpg'}});
  await flush();assert.equal(images.length,imageCount);
  assert(!parent.find(e=>e.className==='iptv-stations').hidden);
  assert.equal(reads.at(-1).sourceId,id2);assert.equal(reads.at(-1).vod,undefined);
  await press('Filme');assert(card(other.title));
  revokedAccess=true;stream.emit('update',{backendId:'local',changedDomains:['iptv']});await flush();
  assert(!card(other.title),'revoked access must clear VOD');
  view.dispose();assert(stream.closed);assert.equal(parent.children.length,0);
  // HLS is discovered by the direct API rejection, not by a provider URL
  // or file extension in the client. No duplicate session or hidden rewind.
  window.MediaSource=hlsMse;window.ReadableStream=hlsReadable;window.fetch=hlsFetch;
  const hlsRequests=[];
  const hlsResource={id:movieResource,title:'HLS fixture',resume:true};
  let hlsCheckpoint=0,hlsRevision=0,hlsSeekEnabled=false,hlsWorkerFinished=false,hlsCompleted=false,hlsWindow,hlsBiasFresh=false;
  window.VdrSuiteClientApi={requestJson:async(path,options)=>{
    const body=JSON.parse(options.body);hlsRequests.push(body);
    if(body.operation==='stop')return {mediaSession:{id:body.sessionId,state:'ended'}};
    if(body.operation==='progress'||body.operation==='progress-stop'){
      assert.equal(body.expectedRevision,hlsRevision);
      hlsCheckpoint=body.positionSeconds;hlsCompleted=body.completed;
      return {progress:{positionSeconds:hlsCheckpoint,completed:hlsCompleted,revision:++hlsRevision},
        ...(hlsWorkerFinished&&!body.completed&&body.operation==='progress'?{presentationCompleted:true}:{})};
    }
    if(!body.presentationProfileId)throw Object.assign(new Error('direct unavailable'),
      {status:422,code:'iptv_vod_direct_mp4_unavailable'});
    if(body.resume&&hlsCheckpoint>0&&!hlsSeekEnabled)throw Object.assign(new Error('resume unavailable'),{status:422});
    const result=sessionFor(body);
    result.mediaSession.playbackContract.seek={supported:hlsSeekEnabled,mode:'replacement-session-restart',window:hlsWindow};
    const target=body.positionSeconds??(body.resume?hlsCheckpoint:0);
    const playback=result.mediaSession.playbackContract.playback;
    playback.presentationBasePositionSeconds=0;
    playback.positionSeconds=body.positionSeconds??(target>0?target:null);
    if(target>0&&hlsSeekEnabled)playback.presentationTimestampOffsetSeconds=-60;
    if(target===0&&hlsBiasFresh){playback.positionSeconds=0;playback.presentationTimestampOffsetSeconds=-60;}
    result.mediaSession.progress={positionSeconds:hlsCheckpoint,completed:hlsCompleted,revision:hlsRevision};
    return result;
  }};
  emptyCompat=false;
  const hlsPanel=realVod(hlsResource,'local');
  await hlsPanel.start();await flush();
  assert.equal(hlsRequests.length,2);
  assert.equal(hlsRequests[1].presentationProfileId,'progressive-fmp4');
  assert.equal(hlsRequests[1].resume,true);
  assert.equal(compatGets.at(-1),'/api/v1/media/sessions/ms_compat/vod/stream.mp4');
  assert(hlsPanel.element.find(e=>e.className==='recordings2-playback-direct-seek').hidden);
  await hlsPanel.destroy();
  assert.equal(hlsRequests.at(-1).operation,'stop');
  hlsCheckpoint=30;
  const hlsResume=realVod(hlsResource,'local');
  await hlsResume.start();await flush();
  const restart=hlsResume.element.find(e=>e.textContent==='Kompatibilitätsmodus · von Anfang');
  assert(restart&&!restart.hidden);
  const retryStart=hlsRequests.length;
  restart.emit('click');await flush();
  assert.equal(hlsRequests.length,retryStart+1);
  assert.equal(hlsRequests.at(-1).resume,undefined);
  await hlsResume.destroy();
  console.log('IPTV HLS direct rejection, canonical fallback, protected checkpoint and explicit restart: PASS');
  hlsSeekEnabled=true;hlsCheckpoint=0;
  const freshHls=realVod(hlsResource,'local');await freshHls.start();await flush();
  assert(!freshHls.element.find(e=>e.className==='recordings2-playback-direct-seek').hidden);
  await freshHls.destroy();
  hlsBiasFresh=true;controlledRead=true;hlsCheckpoint=0;
  const audioStart=realVod(hlsResource,'local');await audioStart.start();await flush();
  const audioVideo=audioStart.element.find(e=>e.tagName==='video');
  let audioPlays=0;audioVideo.play=()=>{++audioPlays;return Promise.resolve();};
  await deliver(init,null);assert.equal(copyBuffer.timestampOffset,-60);
  assert.equal(audioPlays,0);
  await deliver(frag,[0,1]);assert.equal(audioVideo.currentTime,0);assert.equal(audioPlays,1);
  await audioStart.destroy();hlsBiasFresh=false;
  console.log('IPTV HLS AAC encoder priming: biased fresh start uses same MSE source timeline: PASS');
  hlsCheckpoint=5;controlledRead=true;
  const seekHls=realVod(hlsResource,'local');await seekHls.start();await flush();
  const seekVideo=seekHls.element.find(e=>e.tagName==='video');
  let hlsPlayed=0;seekVideo.play=()=>{++hlsPlayed;return Promise.resolve();};
  await deliver(init,null);assert.equal(copyBuffer.timestampOffset,-60);
  await deliver(frag,[4,4.9]);
  seekVideo.currentTime=4;seekVideo.emit('loadedmetadata');seekVideo.emit('playing');
  assert.equal(hlsPlayed,0);assert.equal(hlsCheckpoint,5);
  await deliver(frag,[4,6]);assert.equal(seekVideo.currentTime,5);assert.equal(hlsPlayed,1);
  seekVideo.emit('playing');seekVideo.currentTime=6;
  const beforeHlsSeek=hlsRequests.length;
  seekHls.element.find(e=>e.textContent==='+30 s').emit('click');await flush();
  assert.deepEqual(hlsRequests.slice(beforeHlsSeek).map(r=>r.operation),['progress','stop',undefined]);
  assert.equal(hlsRequests.at(-1).positionSeconds,36);assert.equal(hlsCheckpoint,6);
  await deliver(init,null);await deliver(frag,[34,37]);
  assert.equal(seekVideo.currentTime,36);
  seekVideo.emit('loadedmetadata');seekVideo.emit('playing');seekVideo.currentTime=37;
  const hlsSeekInput=seekHls.element.find(e=>e.tagName==='input'&&e.placeholder==='HH:MM:SS');
  hlsSeekInput.value='00:00:08';
  seekHls.element.find(e=>e.textContent==='Springen').emit('click');await flush();
  assert.equal(hlsRequests.at(-1).positionSeconds,8);assert.equal(hlsCheckpoint,37);
  await deliver(init,null);await deliver(frag,[7,9]);assert.equal(seekVideo.currentTime,8);
  await seekHls.destroy();controlledRead=false;
  console.log('IPTV HLS verified resume, preroll, relative and explicit replacement seek: PASS');
  // The declared playlist target window is useful before any media bytes
  // arrive. It remains distinct from actual duration/completion evidence.
  hlsCheckpoint=0;hlsWindow={startSeconds:0,endSeconds:100};controlledRead=true;
  const early=realVod(hlsResource,'local');await early.start();await flush();
  const earlySlider=early.element.find(e=>e.tagName==='input'&&e.type==='range');
  const earlyClock=early.element.find(e=>e.textContent.includes('(Playlist)'));
  assert(!earlySlider.hidden&&earlySlider.max==='99'&&earlyClock);
  assert(earlyClock.textContent.includes('ca. 00:01:40'));
  earlySlider.value='12';earlySlider.emit('input');
  assert(earlyClock.textContent.startsWith('00:00:12'));
  hlsWindow={startSeconds:0,endSeconds:80};
  const beforeEarly=hlsRequests.length;
  earlySlider.emit('change');await flush();
  assert.deepEqual(hlsRequests.slice(beforeEarly).map(r=>r.operation),['stop',undefined]);
  assert.equal(hlsRequests.at(-1).positionSeconds,12);
  assert(!earlySlider.hidden&&earlySlider.max==='79');
  hlsWindow={startSeconds:1,endSeconds:90};
  earlySlider.value='20';earlySlider.emit('change');await flush();
  assert.equal(hlsRequests.at(-1).positionSeconds,20);
  assert(earlySlider.hidden,'malformed replacement window cannot retain previous evidence');
  await early.destroy();controlledRead=false;hlsWindow=undefined;
  console.log('IPTV HLS declared early target slider, replacement refresh and invalid window fallback: PASS');

  // Measured endpoint is per presentation, not an EXTINF estimate.
  // Terminal index without successful worker evidence must not expose
  // a complete-film slider or mark the resumed source watched.
  async function hlsTerminal(tail,worker,watchEnd=true,expectDuration=true,declared=false){
    hlsCheckpoint=5;hlsCompleted=false;hlsWorkerFinished=worker;controlledRead=true;
    const owner=realVod(hlsResource,'local');await owner.start();await flush();
    const media=owner.element.find(e=>e.tagName==='video');
    const slider=owner.element.find(e=>e.tagName==='input'&&e.type==='range');
    assert.equal(slider.hidden,!declared);
    await deliver(init,null);await deliver(frag,[4,40]);
    media.emit('loadedmetadata');media.emit('playing');
    media.currentTime=30;media.emit('timeupdate');await flush();await flush();
    if(tail)await deliver(tail,null);
    const read=copyRead;copyRead=null;assert(read);read({done:true});await flush();await flush();
    assert.equal(slider.hidden,!declared,'EOF alone must not certify total duration');
    assert(!hlsCompleted);
    media.currentTime=36;media.emit('timeupdate');await flush();await flush();
    assert(!hlsCompleted,'confirmed delivery alone must not mark watched');
    if(worker&&tail===trailer&&expectDuration){
      assert(!slider.hidden);
      const max=Math.min(39,declared?hlsWindow.endSeconds-1:39);
      assert.equal(slider.max,String(max));
      assert.equal(slider.value,String(Math.min(36,max)));
    }else assert.equal(slider.hidden,!declared);
    if(watchEnd){media.currentTime=40;media.emit('ended');await flush();await flush();}
    return {owner,media,slider};
  }
  let terminalHls=await hlsTerminal(trailer.slice(0,-2),true);
  assert(!hlsCompleted&&terminalHls.slider.hidden);await terminalHls.owner.destroy();
  terminalHls=await hlsTerminal(trailer,false);
  assert(!hlsCompleted&&terminalHls.slider.hidden);await terminalHls.owner.destroy();
  mseDurationOverride=90;
  terminalHls=await hlsTerminal(trailer,true,true,false);
  assert(hlsCompleted&&terminalHls.slider.hidden,'inconsistent MSE duration cannot appear as a verified timeline');
  await terminalHls.owner.destroy();mseDurationOverride=undefined;
  terminalHls=await hlsTerminal(trailer,true,false);
  assert(!hlsCompleted&&!terminalHls.slider.hidden);
  await terminalHls.owner.destroy();assert(!hlsCompleted,'close before browser end does not mark watched');
  terminalHls=await hlsTerminal(trailer,true);
  assert(hlsCompleted&&hlsCheckpoint===0);
  assert(!terminalHls.slider.hidden);
  const completedRevision=hlsRevision;
  terminalHls.media.emit('ended');await flush();assert.equal(hlsRevision,completedRevision);
  terminalHls.slider.value='8';terminalHls.slider.emit('input');terminalHls.slider.emit('change');await flush();
  assert.equal(hlsRequests.at(-1).positionSeconds,8);
  assert(terminalHls.slider.hidden,'old endpoint evidence cleared on replacement');
  assert(hlsCompleted,'replacement before playing must retain confirmed completion');
  await terminalHls.owner.destroy();controlledRead=false;
  hlsWindow={startSeconds:0,endSeconds:100};
  terminalHls=await hlsTerminal(trailer,false,true,true,true);
  assert(!hlsCompleted&&terminalHls.slider.max==='99');
  assert(terminalHls.owner.element.find(e=>e.textContent.includes('(Playlist)')));
  await terminalHls.owner.destroy();
  terminalHls=await hlsTerminal(trailer,true,true,true,true);
  assert(hlsCompleted&&terminalHls.slider.max==='39');
  assert(!terminalHls.owner.element.find(e=>e.textContent.includes('(Playlist)')));
  await terminalHls.owner.destroy();
  hlsWindow={startSeconds:0,endSeconds:30};
  terminalHls=await hlsTerminal(trailer,true,true,true,true);
  assert(hlsCompleted&&terminalHls.slider.max==='29');
  assert(terminalHls.owner.element.find(e=>e.textContent.includes('Playlist-Sprungbereich bis 00:00:29')));
  await terminalHls.owner.destroy();hlsWindow=undefined;controlledRead=false;
  console.log('IPTV HLS suffix completion and measured-end slider, negative evidence and replacement reset: PASS');
  delete window.MediaSource;delete window.ReadableStream;
  delete window.Blob;delete window.URL;delete window.fetch;delete window.addEventListener;delete window.removeEventListener;
  console.log('IPTV VOD mount, catalog/SSE, metadata, next episodes, progress/resume, completion and cancellation: PASS');
}

runShell().then(run).then(runVod).catch(e=>{console.error(e);process.exitCode=1;});
