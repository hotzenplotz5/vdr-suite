'use strict';
const assert=require('assert'), fs=require('fs'), path=require('path'), zlib=require('zlib');
const source=fs.readFileSync(path.join(__dirname,'../app.js'),'utf8');
class Element {
  constructor(tag,attributes={},children=[],string=''){
    this.tagName=tag;this.namespaceURI=null;this.attributes=attributes;this.children=children;
    this.childNodes=string?[{nodeType:3,nodeValue:string}]:children.map(()=>({nodeType:1}));
    this.textContent=string;this.value='';this.listeners={};this.files=[];
  }
  getAttribute(k){return this.attributes[k]??null;}
  setAttribute(k,v){this.attributes[k]=v;}
  appendChild(child){this.children.push(child);return child;}
  replaceChildren(...children){this.children=children;}
  addEventListener(name,fn){this.listeners[name]=fn;}
  emit(name){return this.listeners[name]();}
  click(){if(this.tagName==='a')downloads.push({url:this.href,name:this.download});}
  find(fn){return fn(this)?this:this.children.map(c=>c.find(fn)).find(Boolean);}
}
const el=(tag,attrs,children,string)=>new Element(tag,attrs,children,string);
const channel=(id,name='WDR')=>el('channel',{id},[el('display-name',{},[],name)]);
const event=(id,start='20261025024500 +0200',stop='20261025021500 +0100',title='News')=>
  el('programme',{channel:id,start,stop},[el('title',{},[],title)]);
const root=el('tv',{},[channel('WDR.de@Koln'),channel('WDR.de@Bonn'),channel('Duplicate'),channel('Duplicate'),
  channel('Incomplete'),channel('Invalid'),channel('invalid@x@y'),event('WDR.de@Koln'),
  event('WDR.de@Bonn'),event('Duplicate'),event('Invalid','20260230020000 +0100')]);
let parsedText='',parserError=false;
class Parser {
  parseFromString(text,type){assert.equal(type,'application/xml');parsedText=text;
    return {documentElement:root,getElementsByTagNameNS:()=>parserError?[{}]:[]};}
}
const document={createElement:tag=>el(tag)};
const downloads=[], blobs=new Map();
const URLs={createObjectURL(blob){const url='blob:'+blobs.size;blobs.set(url,blob);return url;},revokeObjectURL(){}};
const crypto={getRandomValues(items){items.fill(7);return items;}};

const h=new Function('document','addText','frontendTranslate','DOMParser','crypto','URL',
  source.slice(source.indexOf('const nativeDvbGuideId ='),source.indexOf('function appendNativeGuideSettings('))+
  '\nreturn {nativeDvbGuideId,dvbXmltvKey,dvbGuideStamp,readDvbGuideFile,dvbGuideIndex,dvbGuideEvidence,dvbGuideEvidenceForKeys,dvbGuideManifest,dvbGuideCurrentInventory,appendDvbGuideSettings};'
)(document,(e,s)=>(e.textContent=s,e),(k,s)=>s,Parser,crypto,URLs);
const native='S19.2E-1-1019-10301', iptv='I-1-10001-1';
const snapshot=(id=native)=>({items:[{backendId:'home',channelId:id}],page:{limit:1,hasMore:false,nextCursor:null},
  meta:{partial:false,sources:[{backendId:'home',state:'ok'}]},
  links:{self:'/api/v1/channels?backendId=home&view=catalog',next:null}});
const xml='<tv><channel id="WDR.de@Koln"/></tv>';
const plain=new Blob([xml]), gzip=new Blob([zlib.gzipSync(xml)]);
const tick=()=>new Promise(r=>setImmediate(r));
(async()=>{
  const idx=h.dvbGuideIndex(root);
  assert.equal(h.dvbGuideEvidence(root,idx,'WDR.de@Koln'),'valid');
  assert.equal(h.dvbGuideEvidence(root,idx,'WDR.de'),'missing');
  assert.equal(h.dvbGuideEvidence(root,idx,'WDR.de@koln'),'missing');
  assert.equal(h.dvbGuideEvidence(root,idx,'Duplicate'),'ambiguous');
  assert.equal(h.dvbGuideEvidence(root,idx,'Incomplete'),'incomplete');
  assert.equal(h.dvbGuideEvidence(root,idx,'Invalid'),'invalid-programme');
  assert.equal(h.dvbGuideEvidence(root,idx,'invalid@x@y'),'unsupported-id');
  assert(!h.dvbXmltvKey('WDR.de@Koln\n'));assert(!h.nativeDvbGuideId(native+'\n'));
  assert.equal(h.dvbGuideStamp('20261025021500 +0100')-h.dvbGuideStamp('20261025024500 +0200'),1800000);
  for(const time of ['20260230000000 +0100','20261025024500 +2460','20261025024500 +0200\n','20261025246000 +0100'])
    assert(Number.isNaN(h.dvbGuideStamp(time)),time);
  const a=new AbortController();
  assert.equal(await h.readDvbGuideFile(plain,a.signal),root);assert.equal(parsedText,xml);
  assert.equal(await h.readDvbGuideFile(gzip,a.signal),root);assert.equal(parsedText,xml);
  await assert.rejects(h.readDvbGuideFile(new Blob([zlib.gzipSync('x'.repeat(1024))]),a.signal,100));
  await assert.rejects(h.readDvbGuideFile(new Blob(['<!DOCTYPE tv><tv/>']),a.signal));
  await assert.rejects(h.readDvbGuideFile(new Blob([new Uint8Array([0xff])]),a.signal));
  parserError=true;await assert.rejects(h.readDvbGuideFile(plain,a.signal));parserError=false;
  a.abort();await assert.rejects(h.readDvbGuideFile(plain,a.signal));
  assert(h.dvbGuideCurrentInventory(snapshot(),'home',native));
  assert(!h.dvbGuideCurrentInventory(snapshot(iptv),'home',native));
  for (const modify of [r=>r.meta.partial=true,r=>r.items.push(r.items[0]),r=>r.items[0].backendId='foreign',
    r=>r.links.self='/api/v1/channels?backendId=home&limit=1',r=>r.page.hasMore=true])
    {const r=snapshot();modify(r);assert(!h.dvbGuideCurrentInventory(r,'home',native));}
  let mode='ok', selected={channelId:native}, current=true, calls=0, deferred;
  const parent=el('section'), api={getChannels({query,signal}){
    calls++;assert.deepEqual(query,{backendIds:['home'],view:'catalog'});assert(!signal.aborted);
    if(mode==='pending')return new Promise(resolve=>{deferred=resolve;});
    return Promise.resolve(snapshot(mode==='foreign'?iptv:native));
  }};
  const owner=h.appendDvbGuideSettings(parent,'home',api,()=>current,()=>selected);
  const file=parent.find(e=>e.type==='file'), search=parent.find(e=>e.type==='search'),
    choices=parent.find(e=>e.tagName==='select'), button=parent.find(e=>e.tagName==='button');
  const result=()=>parent.children[0].children.at(-2).textContent;
  assert.equal(calls,0);file.files=[gzip];await file.emit('change');assert.equal(calls,0);
  assert.equal(choices.children.length,6);search.value='Bonn';search.emit('input');
  assert.equal(choices.children.length,2);choices.value='WDR.de@Bonn';await button.emit('click');
  assert(result().includes('Nicht gespeichert'));assert(result().includes(native));
  selected={channelId:iptv};await button.emit('click');assert(result().includes('DVB-Sender'));assert.equal(calls,1);
  selected={channelId:native};mode='foreign';await button.emit('click');assert(result().includes('nicht bestätigt'));
  mode='pending';button.emit('click');owner.invalidateNative();deferred(snapshot());await tick();assert.equal(result(),'');
  button.emit('click');file.files=[];await file.emit('change');deferred(snapshot());await tick();assert.equal(result(),'');
  file.files=[plain];await file.emit('change');choices.value='WDR.de@Koln';button.emit('click');
  owner.dispose();deferred(snapshot());await tick();assert.equal(result(),'');
  current=false;await button.emit('click');assert.equal(file.value,'');
  // Browser export round-trip, exact source identity, multiple native targets
  // and explicit per-owner priorities. No server writes.
  const second='C-1-2-3-4';
  const full=()=>{const r=snapshot();r.items.push({backendId:'home',channelId:second});r.page.limit=2;return r;};
  let catalog=full(), pending=false, resolveCatalog;
  const parent2=el('section');
  const owner2=h.appendDvbGuideSettings(parent2,'home',{getChannels({query,signal}){
    assert.deepEqual(query,{backendIds:['home'],view:'catalog'});assert(!signal.aborted);
    if(pending)return new Promise(resolve=>{resolveCatalog=resolve;});
    return Promise.resolve(catalog);
  }},()=>true,()=>selected);
  const scope=parent2.children[0], draft=scope.children.at(-1);
  const [add,targetLabel,minutesLabel,list,loadLabel,save,saveCatalog,clear,draftStatus]=draft.children.slice(2);
  const target=targetLabel.children[0], minutes=minutesLabel.children[0], load=loadLabel.children[0];
  const xmlFile=scope.find(e=>e.type==='file'), select=scope.find(e=>e.tagName==='select');
  const priority=i=>list.children[i].children[0].children[0];
  xmlFile.files=[plain];await xmlFile.emit('change');
  selected={channelId:native};select.value='WDR.de@Koln';await add.emit('click');
  selected={channelId:second};select.value='WDR.de@Bonn';await add.emit('click');
  assert.equal(list.children.length,2);
  target.value='epgd';target.emit('change');
  priority(0).value='2';priority(0).emit('change');priority(1).value='3';priority(1).emit('change');
  minutes.value='60';minutes.emit('input');
  await save.emit('click');assert.equal(downloads.length,1);
  const data=await blobs.get(downloads[0].url).text(), cfg=JSON.parse(data);
  assert.deepEqual(cfg,{version:1,backend:'home',source:'07'.repeat(16),target:'epgd',
    mapping:{[native]:'WDR.de@Koln',[second]:'WDR.de@Bonn'},minutes:60,priorities:{[native]:2,[second]:3}});
  assert.equal(downloads[0].name,'vdr-suite-dvb-'+cfg.source+'.json');
  assert.deepEqual(h.dvbGuideManifest(data,'home'),cfg);
  for(const bad of [data.replace('"version": 1','"version": 1, "version": 1'),
    data.replace('"WDR.de@Koln"', '"WDR.de@Koln", "'+native+'": "WDR.de@Bonn"'),
    JSON.stringify({...cfg,backend:'other'}),JSON.stringify({...cfg,priorities:{[native]:2,[second]:true}}),
    JSON.stringify({...cfg,mapping:{[iptv]:'WDR.de@Koln'},priorities:{[iptv]:1}})])
    assert.throws(()=>h.dvbGuideManifest(bad,'home'));
  clear.emit('click');assert.equal(list.children.length,0);
  load.files=[new Blob([data])];await load.emit('change');assert.equal(list.children.length,2);
  assert.equal(priority(0).value,'2');assert.equal(minutes.value,'60');
  load.files=[new Blob([JSON.stringify({...cfg,backend:'other'})])];await load.emit('change');
  assert(draftStatus.textContent.includes('bisherige Liste'));assert.equal(list.children.length,2);
  // Missing native target or missing regional feed must not create export.
  catalog=snapshot();await save.emit('click');assert.equal(downloads.length,1);
  catalog=full();pending=true;const inflight=save.emit('click');
  minutes.value='30';minutes.emit('input');resolveCatalog(full());await inflight;
  assert.equal(downloads.length,1);assert.equal(draftStatus.textContent,'');
  pending=false;
  target.value='extepg';target.emit('change');assert.equal(priority(0).value,'');
  await save.emit('click');assert.equal(downloads.length,1);
  priority(0).value='2';priority(0).emit('change');priority(1).value='1';priority(1).emit('change');
  await save.emit('click');assert.equal(downloads.length,2);
  const secondCfg=JSON.parse(await blobs.get(downloads[1].url).text());
  assert.equal(secondCfg.source,cfg.source);assert.equal(secondCfg.target,'extepg');assert.equal(secondCfg.minutes,30);
  load.files=[new Blob([JSON.stringify({...cfg,mapping:{[native]:'WDR.de@Unknown',[second]:'WDR.de@Bonn'}})])];
  await load.emit('change');await save.emit('click');assert.equal(downloads.length,2);
  assert(draftStatus.textContent.includes('WDR.de@Unknown'));
  pending=true;const closing=save.emit('click');owner2.dispose();resolveCatalog(full());await closing;
  assert.equal(downloads.length,2);assert.equal(list.children.length,0);
  // The handoff export uses the exact current complete backend inventory
  // with only the fields already accepted by the Python helper.
  const parent3=el('section'); let answer=full(), wait=false, resolveRead;
  const owner3=h.appendDvbGuideSettings(parent3,'home',{getChannels({query,signal}){
    assert.deepEqual(query,{backendIds:['home'],view:'catalog'});assert(!signal.aborted);
    if(wait)return new Promise(resolve=>{resolveRead=resolve;});
    return Promise.resolve(answer);
  }},()=>true,()=>selected);
  const scope3=parent3.children[0], draft3=scope3.children.at(-1);
  const [,,minutes3,,load3,save3,catalog3,,status3]=draft3.children.slice(2);
  const file3=scope3.find(e=>e.type==='file');
  file3.files=[plain];await file3.emit('change');
  load3.children[0].files=[new Blob([data])];await load3.children[0].emit('change');
  answer.items.push({backendId:'home',channelId:iptv,name:'Private name',streamUrl:'https://private.invalid/'});
  answer.items[0].name='Station';answer.page.limit=3;
  await catalog3.emit('click');assert.equal(downloads.length,3);
  assert.equal(downloads[2].name,'vdr-suite-dvb-'+cfg.source+'-catalog.json');
  const inventory=JSON.parse(await blobs.get(downloads[2].url).text());
  const expected=full();expected.items.push({backendId:'home',channelId:iptv});expected.page.limit=3;
  assert.deepEqual(inventory,expected);assert(status3.textContent.includes('ursprüngliche XMLTV-Datei'));
  await save3.emit('click');assert.equal(downloads.length,4);
  assert.deepEqual(JSON.parse(await blobs.get(downloads[3].url).text()),cfg);
  answer=snapshot();await catalog3.emit('click');assert.equal(downloads.length,4);
  answer=full();answer.meta.partial=true;await catalog3.emit('click');assert.equal(downloads.length,4);
  wait=true;const staleCatalog=catalog3.emit('click');minutes3.children[0].value='30';
  minutes3.children[0].emit('input');resolveRead(full());await staleCatalog;assert.equal(downloads.length,4);
  const closingCatalog=catalog3.emit('click');owner3.dispose();resolveRead(full());await closingCatalog;
  assert.equal(downloads.length,4);
  const boundary=el('tv',{},[channel('A'),event('A','99991231230000 +0000','99991231235900 +0000')]);
  assert.equal(h.dvbGuideEvidenceForKeys(boundary,h.dvbGuideIndex(boundary),['A'],60).get('A'),'invalid-programme');

  console.log('DVB local mapping preview: PASS');
})().catch(error=>{console.error(error);process.exitCode=1;});
