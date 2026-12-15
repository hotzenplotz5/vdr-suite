'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),vm=require('node:vm');
class El{
  constructor(doc,tag){this.ownerDocument=doc;this.tagName=tag;this.children=[];this.handlers={};this.textContent='';this.value='';}
  appendChild(e){this.children.push(e);return e;}
  replaceChildren(...els){this.children=els;}
  setAttribute(k,v){this[k]=v;}
  addEventListener(k,f){(this.handlers[k]||=[]).push(f);}
  emit(k,event={}){for(const f of this.handlers[k]||[])f(event);}
  find(fn){if(fn(this))return this;for(const e of this.children){const found=e.find(fn);if(found)return found;}return null;}
  all(fn){return (fn(this)?[this]:[]).concat(...this.children.map(e=>e.all(fn)));}
}
const doc={createElement(tag){return new El(this,tag);},getElementById(id){return this.head.find(e=>e.id===id);}};
doc.head=doc.createElement('head');const events=[],window={CustomEvent:class{constructor(type,init){this.type=type;this.detail=init.detail;}},dispatchEvent:e=>events.push(e),VdrSuiteBrowserSession:{csrfHeaders:()=>({'X-CSRF-Token':'fixture'})}};
vm.runInNewContext(fs.readFileSync('web/frontend/modules/weather.js','utf8'),{window});
const flush=()=>new Promise(r=>setImmediate(r));
async function run(){
  const weather=window.VdrSuiteWeather,header=doc.createElement('div'),rail=doc.createElement('div'),detail=doc.createElement('main');
  const point={timeStamp:1797242400,temperature:7,apparentTemperature:4,minTemperature:3,maxTemperature:8,icon:'partly-cloudy-day',summary:'Wolkig',windSpeed:18,visibility:10,humidity:.78,pressure:1024,precipitationProbability:.1};
  let data={backendId:'local',enabled:true,providerAvailable:true,city:'Hamburg',current:point,hourly:[point],daily:Array(7).fill(point)},reads=0,opens=0,fail=0;
  const handlers={},source={addEventListener(k,f){handlers[k]=f;},close(){this.closed=true;}};
  const api={getWeatherForecast:async()=>{++reads;if(fail){const e=Error('offline');e.status=fail;throw e;}return data;}};
  const owner=weather.mount({api,backendId:'local',initial:data,header,rail,locale:'de',createSource:()=>source,open:()=>++opens,onEnabled:()=>{}});
  owner.setView(true,null);
  assert(!header.hidden&&!rail.hidden&&reads===0);
  assert.equal(rail.all(e=>e.className==='suite-weather-card').length,5);
  header.find(e=>e.tagName==='button').emit('click');assert.equal(opens,1);
  owner.setView(false,detail);
  assert(rail.hidden&&!header.hidden);
  assert(detail.find(e=>e.textContent==='18 km/h'));
  assert(detail.find(e=>e.textContent==='10 km'));
  assert.equal(reads,0);
  handlers.update({data:JSON.stringify({backendId:'other',changedDomains:['weather']})});
  handlers.update({data:JSON.stringify({backendId:'local',changedDomains:['recordings']})});
  await flush();assert.equal(reads,0);
  data={...data,current:{...point,temperature:9}};
  handlers.update({data:JSON.stringify({backendId:'local',changedDomains:['weather']})});
  await flush();assert.equal(reads,1);assert(header.find(e=>e.textContent==='9°'));
  fail=503;await owner.refresh();assert(!header.hidden&&header.find(e=>e.textContent==='9°'));
  fail=403;await owner.refresh();assert(header.hidden&&rail.hidden);
  owner.dispose();assert(source.closed&&header.children.length===0);
  const card=doc.createElement('article');
  const config={city:'Hamburg',latitude:53.5,longitude:10,updateInterval:30,apiKeyConfigured:true,refreshPending:false};
  const writes=[];
  weather.renderSettings(card,{backendId:'local',locale:'de',activation:{desiredEnabled:true,installationState:'present',revision:1},
    api:{getWeatherSettings:async()=>({backendId:'local',configurationAvailable:true,config}),saveWeatherSettings:async(o,b)=>{writes.push({o,b:JSON.parse(JSON.stringify(b))});return {backendId:'local',applied:true,config};}}});
  await flush();
  const key=card.find(e=>e.type==='password'),save=card.find(e=>e.tagName==='button'&&e.textContent==='Speichern');
  assert.equal(key.value,'');assert(!save.disabled);
  save.emit('click');await flush();assert.equal(writes[0].b.apiKey,null);
  key.value='fixtureKey123';save.emit('click');await flush();
  assert.equal(writes[1].b.apiKey,'fixtureKey123');assert.equal(key.value,'');
  assert.equal(writes[1].o.headers['X-CSRF-Token'],'fixture');
  assert(events.every(e=>JSON.stringify(e).indexOf('fixtureKey123')<0));
  console.log('weather mount PASS');
}
run().catch(e=>{console.error(e);process.exitCode=1;});
