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
const h=new Function('document','addText','frontendTranslate','DOMParser',
  source.slice(source.indexOf('const nativeDvbGuideId ='),source.indexOf('function appendNativeGuideSettings('))+
  '\nreturn {nativeDvbGuideId,dvbXmltvKey,dvbGuideStamp,readDvbGuideFile,dvbGuideIndex,dvbGuideEvidence,dvbGuideCurrentInventory,appendDvbGuideSettings};'
)(document,(e,s)=>(e.textContent=s,e),(k,s)=>s,Parser);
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
  const result=()=>parent.children[0].children.at(-1).textContent;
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
  console.log('DVB local mapping preview: PASS');
})().catch(error=>{console.error(error);process.exitCode=1;});
