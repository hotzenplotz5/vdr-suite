'use strict';
const assert=require('assert'), fs=require('fs'), path=require('path');
const app=fs.readFileSync(path.join(__dirname,'../app.js'),'utf8');
class Element {
  constructor(tag){this.tagName=tag;this.children=[];this.textContent='';this.value='';this.isConnected=true;this.listeners={};}
  appendChild(child){this.children.push(child);return child;}
  replaceChildren(...children){this.children=children;}
  setAttribute(){}
  addEventListener(name,fn){this.listeners[name]=fn;}
  emit(name){return this.listeners[name]();}
  find(fn){return fn(this)?this:this.children.map(c=>c.find(fn)).find(Boolean);}
}
const document={createElement:tag=>new Element(tag),documentElement:{lang:'de'}};
const render=new Function('document','addText','frontendTranslate',
  app.slice(app.indexOf('function appendNativeGuideSettings('),app.indexOf("let settingsCategory = 'general';"))+
  '\nreturn appendNativeGuideSettings;')(document,(e,s)=>(e.textContent=s,e),(k,s)=>s);
const parent=new Element('section');
const ids=['S19.2E-1-1019-10301','I-1-10001-1'];
const channels=ids.map((channelId,i)=>({channelId,backendId:'home',name:'Same name',channelNumber:i+1}));
const page=(items,nextCursor=null)=>({items,page:{hasMore:!!nextCursor,nextCursor},meta:{partial:false,sources:[{backendId:'home',state:'ok'}]}});
let mode='ok', resolveRead, query, active=true, opened=0, reads=0;
const api={
  async getChannels({query:q}){assert.deepEqual(q.backendIds,['home']);assert.equal(q.limit,50);
    if(mode==='error')throw Error('offline');
    return q.cursor?page([channels[1]]):page([channels[0]],'opaque');},
  getEpgNowNext({query:q,signal}){reads++;query=q;assert(!signal.aborted);
    if(mode==='pending')return new Promise(resolve=>{resolveRead=resolve;});
    if(mode==='error')return Promise.reject(Error('offline'));
    return Promise.resolve({backendId:'home',channelId:q.channelId,meta:{partial:mode==='partial'},page:{hasMore:false},items:mode==='empty'?[]:[
      {channelId:mode==='foreign'?'foreign':q.channelId,title:'Programme',startTime:String(q.fromTime),endTime:String(q.fromTime+3600)}
    ]});}
};
const owner=render(parent,'home',api,()=>active,()=>opened++);
const click=s=>parent.find(e=>e.tagName==='button'&&e.textContent===s).emit('click');
const select=parent.find(e=>e.tagName==='select'), list=parent.find(e=>e.tagName==='ul');
const status=()=>parent.find(e=>e.tagName==='p'&&e!==parent.children[0].children[1]).textContent;
const tick=()=>new Promise(r=>setImmediate(r));
(async()=>{
  assert.equal(reads,0);
  await click('Senderliste laden / Anfang'); assert.equal(select.value,ids[0]);
  assert(select.children[0].textContent.includes('(DVB)'));
  await click('Programm prüfen'); assert.equal(query.channelId,ids[0]);assert.equal(list.children.length,1);
  await click('Nächste Sender');assert.equal(select.value,ids[1]);assert(select.children[0].textContent.includes('(IPTV)'));
  await click('Programm prüfen');assert.equal(query.channelId,ids[1]);
  mode='empty';await click('Programm prüfen');assert.equal(list.children.length,0);assert(status().includes('Ursache'));
  mode='foreign';await click('Programm prüfen');assert(status().includes('nicht verfügbar'));
  mode='partial';await click('Programm prüfen');assert(status().includes('nicht verfügbar'));
  mode='error';await click('Senderliste laden / Anfang');assert.equal(select.value,ids[1]);assert(status().includes('nicht verfügbar'));
  mode='pending';click('Programm prüfen');const selectedQuery=query; select.emit('change');
  resolveRead({backendId:'home',channelId:ids[1],items:[{channelId:ids[1],title:'Stale',startTime:selectedQuery.fromTime,endTime:selectedQuery.fromTime+60}]});
  await tick();assert.equal(list.children.length,0);assert.equal(status(),'');
  click('IPTV-EPG einrichten');assert.equal(opened,1);
  click('Programm prüfen');owner.dispose();resolveRead({backendId:'home',channelId:ids[1],items:[]});await tick();assert.equal(status(),'');
  active=false;click('IPTV-EPG einrichten');assert.equal(opened,1);
  console.log('Common native EPG settings: PASS');
})().catch(e=>{console.error(e);process.exitCode=1;});
