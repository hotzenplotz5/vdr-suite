'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),vm=require('node:vm');
class El {
  constructor(doc,tag){this.ownerDocument=doc;this.tagName=tag;this.children=[];this.handlers={};this.textContent='';this.value='';}
  appendChild(e){this.children.push(e);return e;}
  replaceChildren(...e){this.children=e;}
  setAttribute(k,v){this[k]=v;}
  addEventListener(k,f){(this.handlers[k]||=[]).push(f);}
  emit(k,event={}){for(const f of this.handlers[k]||[])f(event);}
  find(fn){if(fn(this))return this;for(const e of this.children){const found=e.find(fn);if(found)return found;}return null;}
}
const doc={createElement(tag){return new El(this,tag);}};
const window={crypto:{randomUUID:()=> 'fixture-key'}};
vm.runInNewContext(fs.readFileSync(process.argv[2]||'web/frontend/modules/iptv.js','utf8'),{window,AbortController});
const flush=()=>new Promise(r=>setImmediate(r));
function events(){return {handlers:{},addEventListener(k,f){this.handlers[k]=f;},close(){this.closed=true;},emit(k,data){this.handlers[k]({data:JSON.stringify(data)});}};}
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
  window.VdrSuiteLivePlayback={createLivePanel(channel,backend,opts){const play={channel,backend,opts,started:0,destroyed:0};plays.push(play);return {element:doc.createElement('video'),start(){++play.started;},destroy(){++play.destroyed;return Promise.resolve();}};}};
  const source={sourceId,generation,name:'Test',revision:1,catalogCurrent:true};
  const api={getIptvLibrary:async()=>{++libraryReads;return {backendId:'local',enabled:true,sources:[source]};},
    getIptvGroups:async()=>({sourceId,generation,items:[{name:'News',count:2},{name:'',count:1}],nextAfter:null}),
    getIptvChannels:async(o)=>{reads.push(o.query);return {sourceId,generation,items:[{name:'<News>',entryId:'iptv_'+'d'.repeat(32),kind:'unknown'}],nextAfter:0};},
    getIptvSources:async()=>({backendId:'local',sources:[source]}),
    saveIptvSource:async(o,b)=>{writes.push({o,b});return {sourceId};},
    refreshIptvSource:async(o,b)=>{writes.push({o,b});return {operationId};},
    getOperation:async()=>({data:{operationId,backendId:'local',state}})};
  const view=window.VdrSuiteIptv.mount(parent,{api,backendId:'local',createSource:()=>stream});await flush();
  assert(parent.find(e=>e.textContent==='<News>'));assert.equal(reads[0].limit,50);
  parent.find(e=>e.textContent==='<News>').emit('click');await flush();
  assert.equal(plays[0].started,1);assert.equal(plays[0].backend,'local');assert.equal(plays[0].opts.iptv,true);
  assert.equal(plays[0].channel.channelId,'iptv:'+sourceId+':'+generation+':iptv_'+'d'.repeat(32));
  parent.find(e=>e.textContent==='Wiedergabe stoppen').emit('click');await flush();
  assert.equal(plays[0].destroyed,1);
  parent.find(e=>e.textContent==='<News>').emit('click');await flush();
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
  const card=doc.createElement('article');const owner=window.VdrSuiteIptv.renderSettings(card,{api,backendId:'local',activation:{desiredEnabled:true,revision:1},mutationHeaders:()=>({'X-CSRF-Token':'fixture'}),createOperationSource:()=>opStream});await flush();
  const picker=card.find(e=>e.tagName==='select');picker.value=sourceId;picker.emit('change');
  const url=card.find(e=>e.type==='password');assert.equal(url.value,'');url.value='https://example.test/playlist?token=fixture';
  card.find(e=>e.textContent==='Quelle speichern').emit('click');await flush();assert.equal(writes[0].b.expectedRevision,1);assert.equal(url.value,'');
  assert.equal(writes[0].o.headers['X-CSRF-Token'],'fixture');
  card.find(e=>e.textContent==='Playlist aktualisieren').emit('click');await flush();assert.equal(writes[1].o.idempotencyKey,'fixture-key');assert.equal(writes[1].b.sourceId,sourceId);
  state='succeeded';opStream.emit('operation',{operationId});await flush();assert(card.find(e=>e.textContent==='Playlist aktualisiert.'));assert(opStream.closed);
  owner.dispose();console.log('IPTV mount and settings: PASS');
}
run().catch(e=>{console.error(e);process.exitCode=1;});
