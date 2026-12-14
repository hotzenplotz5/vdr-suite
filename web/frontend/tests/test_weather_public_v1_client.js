'use strict';
const assert=require('node:assert/strict');
const client=require('../api/public-v1-client.js');
assert.strictEqual(client,require('../../../clients/reference-js/public-v1-client.js'));
async function run(){
  const calls=[];
  const api=client.createClient({baseUrl:'https://suite.invalid/vdr-suite',credentials:'same-origin',fetch:async(url,init)=>{
    calls.push({url,init});
    return {ok:true,status:200,headers:{get:()=>null},text:async()=>JSON.stringify({backendId:'local',applied:true})};
  }});
  const options={backendId:'local',cache:'no-store'};
  await api.getWeatherForecast(options);
  assert.equal(calls.at(-1).url,'https://suite.invalid/vdr-suite/api/v1/addons/weather/forecast?backendId=local');
  await api.getWeatherSettings(options);
  assert.equal(calls.at(-1).url,'https://suite.invalid/vdr-suite/api/v1/addons/weather/settings?backendId=local');
  const body={location:null,updateInterval:null,apiKey:'fixtureKey123'};
  const result=await api.saveWeatherSettings({...options,headers:{'X-CSRF-Token':'fixture'}},body);
  const post=calls.at(-1);
  assert.equal(post.init.method,'POST');
  assert.equal(post.init.cache,'no-store');
  assert.equal(post.init.headers['X-CSRF-Token'],'fixture');
  assert.deepEqual(JSON.parse(post.init.body),body);
  assert(!post.url.includes(body.apiKey));
  assert.equal(result.applied,true);
  assert.throws(()=>api.getWeatherForecast({backendId:'../wrong'}));
  assert.throws(()=>api.getWeatherSettings({backendId:'..'}));
  console.log('weather public v1 client PASS');
}
run().catch(e=>{console.error(e);process.exitCode=1;});
