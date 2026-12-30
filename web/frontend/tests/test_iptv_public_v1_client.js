'use strict';
const assert=require('node:assert/strict');
const client=require('../api/public-v1-client.js');
assert.strictEqual(client,require('../../../clients/reference-js/public-v1-client.js'));
async function run(){
  const calls=[];
  let status=200;
  const api=client.createClient({baseUrl:'https://suite.invalid/vdr-suite',credentials:'same-origin',fetch:async(url,init)=>{
    calls.push({url,init});
    return {ok:status<400,status,headers:{get:()=>null},text:async()=>JSON.stringify({backendId:'local'})};
  }});
  const options={backendId:'local',cache:'no-store'}, sourceId='a'.repeat(32),generation='b'.repeat(32);
  await api.getIptvLibrary(options);
  assert.equal(calls.at(-1).url,'https://suite.invalid/vdr-suite/api/v1/addons/iptv/library?backendId=local');
  await api.getIptvSources(options);
  assert.equal(calls.at(-1).url,'https://suite.invalid/vdr-suite/api/v1/addons/iptv/sources?backendId=local');
  const seriesId='vod_'+sourceId+'_s_p9';
  for(const query of [
    {sourceId,generation,vod:'movie',offset:5,limit:10,search:'Über',group:'Kino'},
    {sourceId,generation,vod:'series',limit:20},
    {sourceId,generation,vod:'seasons',seriesId,loadEpisodes:'1'},
    {sourceId,generation,vod:'episode',seriesId,season:0,offset:0}
  ]){
    await api.getIptvChannels({...options,query});
    for(const [key,value] of Object.entries(query))
      assert.equal(new URL(calls.at(-1).url).searchParams.get(key),String(value));
  }
  for(const query of [{sourceId,generation,vod:'bogus'},{sourceId,generation,vod:'movie',loadEpisodes:'1'},
    {sourceId,generation,vod:'episode',seriesId,season:-1},
    {sourceId,generation,vod:'seasons',seriesId:'vod_'+generation+'_s_p9'},
    {sourceId,generation,vod:'series',after:0},{sourceId,generation,vod:'movie',offset:500001},
    {sourceId,generation,vod:'episode',seriesId,season:1,url:'https://private'}])
    assert.throws(()=>api.getIptvChannels({...options,query}));
  await api.getIptvGroups({...options,query:{sourceId,generation,after:'',search:'A&B + ä',limit:100}});
  let url=new URL(calls.at(-1).url);
  assert.equal(url.searchParams.get('after'),'');
  assert.equal(url.searchParams.get('search'),'A&B + ä');
  assert.equal(url.searchParams.get('generation'),generation);
  await api.getIptvChannels({...options,query:{sourceId,generation,group:'',after:0,limit:50}});
  url=new URL(calls.at(-1).url);
  assert.equal(url.searchParams.get('group'),'');
  assert.equal(url.searchParams.get('after'),'0');
  await api.getIptvChannels({...options,query:{sourceId,generation,nativeOnly:'1',matches:'1',limit:50}});
  assert.equal(new URL(calls.at(-1).url).searchParams.get('nativeOnly'),'1');
  assert.throws(()=>api.getIptvChannels({...options,query:{sourceId,generation,nativeOnly:'0'}}));
  assert.throws(()=>api.getIptvChannels({...options,query:{sourceId,generation,nativeOnly:'1',catalogBrowse:'1'}}));
  assert.throws(()=>api.getIptvGroups({...options,query:{sourceId,generation,nativeOnly:'1'}}));
  const entries=sourceId+','+generation;
  await api.getIptvChannels({...options,query:{sourceId,generation,entries}});
  assert.equal(new URL(calls.at(-1).url).searchParams.get('entries'),entries);
  assert.throws(()=>api.getIptvChannels({...options,query:{sourceId,generation,entries:'bad'}}));
  assert.equal(calls.at(-1).init.method,'GET');
  const body={sourceId:'',expectedRevision:0,name:'My IPTV',kind:'m3u-url',input:'https://example.test/p?token=fixture'};
  status=201;
  await api.saveIptvSource({...options,headers:{'X-CSRF-Token':'fixture'}},body);
  const post=calls.at(-1);
  await api.getIptvSources({...options,query:{sourceId,generation}});
  assert.equal(new URL(calls.at(-1).url).searchParams.get('generation'),generation);
  const preview={sourceId,generation,guidePreview:'1',expectedRevision:1,guideVersion:3,
    providerVersion:'configured:1:2:3',nativeIds:'I-1-10001-1,I-1-10002-1'};
  await api.getIptvSources({...options,query:preview});
  const previewUrl=new URL(calls.at(-1).url);
  for(const [key,value] of Object.entries(preview))assert.equal(previewUrl.searchParams.get(key),String(value));
  for(const invalid of [{...preview,nativeIds:'I-1-10001-1,I-1-10001-1'},{...preview,nativeIds:'I-1-65536-1'},
      {...preview,providerVersion:'none'},{...preview,guideVersion:-1},{...preview,guidePreview:'0'},
      {...preview,expectedRevision:0},{...preview,url:'https://private'}])
    assert.throws(()=>api.getIptvSources({...options,query:invalid}));

  const discovery={sourceId,generation,guideDiscovery:'1',expectedRevision:1};
  await api.getIptvSources({...options,query:discovery});
  for(const [key,value] of Object.entries(discovery))
    assert.equal(new URL(calls.at(-1).url).searchParams.get(key),String(value));
  for(const bad of [{...discovery,guideDiscovery:'0'},{...discovery,expectedRevision:0},
      {...discovery,port:8080},{...discovery,guidePreview:'1'}])
    assert.throws(()=>api.getIptvSources({...options,query:bad}));
  const publicationPreview={sourceId,generation,publicationPreview:'1',expectedRevision:1,guideVersion:3,providerVersion:'configured:1:2:3'};
  await api.getIptvSources({...options,query:publicationPreview});
  for(const [key,value] of Object.entries(publicationPreview))
    assert.equal(new URL(calls.at(-1).url).searchParams.get(key),String(value));
  assert.throws(()=>api.getIptvSources({...options,query:{...publicationPreview,port:8080}}));
  const publication={sourceId,generation,expectedRevision:1,guideVersion:3,providerVersion:'configured:1:2:3',
    digest:'d'.repeat(64),switchBackend:true};
  const pubOpts={...options,idempotencyKey:'publication-fixture',headers:{'X-CSRF-Token':'fixture'}};
  await api.publishIptvGuide(pubOpts,publication);
  assert.equal(calls.at(-1).url,'https://suite.invalid/vdr-suite/api/v1/addons/iptv/guide-publish');
  assert.deepEqual(JSON.parse(calls.at(-1).init.body),{backendId:'local',...publication});
  assert.equal(calls.at(-1).init.headers['Idempotency-Key'],'publication-fixture');
  for(const bad of [{...publication,digest:'bad'},{...publication,providerVersion:'none'},
    {...publication,path:'/etc/epgd'},{...publication,switchBackend:'yes'}])
    assert.throws(()=>api.publishIptvGuide(pubOpts,bad));
  const schedule={sourceId,expectedRevision:1,name:'Test',kind:'schedule',input:'12',generation,version:0};
  await api.saveIptvSource({...options,headers:{'X-CSRF-Token':'fixture'}},schedule);
  assert.deepEqual(JSON.parse(calls.at(-1).init.body),{backendId:'local',...schedule});
  assert.throws(()=>api.saveIptvSource(options,{...schedule,input:'1'}));
  const guide={sourceId,expectedRevision:1,name:'Test',kind:'guide',input:'6|0|',generation,version:0};
  await api.saveIptvSource({...options,headers:{'X-CSRF-Token':'fixture'}},guide);
  assert.deepEqual(JSON.parse(calls.at(-1).init.body),{backendId:'local',...guide});
  assert.throws(()=>api.saveIptvSource(options,{...guide,input:'http://private'}));
  await api.saveIptvSource(options,{...guide,input:'6|0|I-1-10001-1=WDR.de@Koln'});
  for(const key of ['@Koln','WDR.de@','a@b@c','a@-b','a@.b','a@'+'b'.repeat(127)])
    assert.throws(()=>api.saveIptvSource(options,{...guide,input:'6|0|I-1-10001-1='+key}));
  for(const backend of ['server','extepg','epgd']){
    await api.saveIptvSource(options,{...guide,input:'6|0||'+backend});
    assert.equal(JSON.parse(calls.at(-1).init.body).input,'6|0||'+backend);
  }
  assert.throws(()=>api.saveIptvSource(options,{...guide,input:'6|0||unknown'}));
  assert.throws(()=>api.saveIptvSource(options,{...guide,input:'6|0||epgd|extepg'}));
  const provider={sourceId,expectedRevision:1,name:'Test',kind:'guide-provider',
    input:'https://guide.example/xml.gz?key=private',generation,providerVersion:'none'};
  await api.saveIptvSource({...options,headers:{'X-CSRF-Token':'fixture'}},provider);
  assert.deepEqual(JSON.parse(calls.at(-1).init.body),{backendId:'local',...provider});
  assert(!calls.at(-1).url.includes('private'));
  await api.saveIptvSource(options,{...provider,input:'off',providerVersion:'configured:1:2:3'});
  for(const input of ['http://guide.example','https://user@guide.example/a','https://guide.example:444/a',
      'https://guide.example//a','https://guide.example/a#fragment','https://guide.example/a b'])
    assert.throws(()=>api.saveIptvSource(options,{...provider,input}));
  assert.throws(()=>api.saveIptvSource(options,{...provider,providerVersion:''}));
  assert.throws(()=>api.saveIptvSource(options,{...provider,providerVersion:'https://private'}));

  const selection={sourceId,expectedRevision:1,name:'Test',kind:'selection',input:'de|*|*',generation,version:0,corrections:[['Sport','de']]};
  await api.saveIptvSource({...options,headers:{'X-CSRF-Token':'fixture'}},selection);
  assert.deepEqual(JSON.parse(calls.at(-1).init.body),{backendId:'local',...selection});
  assert.equal(post.url,'https://suite.invalid/vdr-suite/api/v1/addons/iptv/sources');
  assert.equal(post.init.method,'POST');
  assert.equal(post.init.cache,'no-store');
  assert.equal(post.init.headers['X-CSRF-Token'],'fixture');
  assert.deepEqual(JSON.parse(post.init.body),{backendId:'local',...body});
  assert.equal(post.url.includes(body.input),false);
  await api.saveIptvSource({...options,headers:{'X-CSRF-Token':'fixture'}},{...body,kind:'xtream'});
  assert.equal(JSON.parse(calls.at(-1).init.body).kind,'xtream');
  await api.saveIptvSource({...options,headers:{'X-CSRF-Token':'fixture'}},{...body,kind:'xtream-live'});
  assert.equal(JSON.parse(calls.at(-1).init.body).kind,'xtream-live');
  assert.throws(()=>api.getIptvLibrary({backendId:'../wrong'}));
  assert.throws(()=>api.getIptvChannels({...options,query:{sourceId,generation,limit:101}}));
  assert.throws(()=>api.getIptvGroups({...options,query:{sourceId,generation,group:'x'}}));
  assert.throws(()=>api.getIptvChannels({...options,query:{sourceId,generation,after:'0'}}));
  assert.throws(()=>api.saveIptvSource(options,{...body,backendId:'foreign'}));
  assert.throws(()=>api.saveIptvSource(options,{...body,expectedRevision:1}));
  status=202;
  const refreshOptions={...options,idempotencyKey:'fixture-refresh',headers:{'X-CSRF-Token':'fixture'}};
  await api.refreshIptvSource(refreshOptions,{sourceId,expectedRevision:1});
  assert.equal(calls.at(-1).url,'https://suite.invalid/vdr-suite/api/v1/addons/iptv/refresh');
  assert.equal(calls.at(-1).init.headers['Idempotency-Key'],'fixture-refresh');
  assert.equal(calls.at(-1).init.headers['X-CSRF-Token'],'fixture');
  assert.deepEqual(JSON.parse(calls.at(-1).init.body),{backendId:'local',sourceId,expectedRevision:1});
  assert.throws(()=>api.refreshIptvSource(options,{sourceId,expectedRevision:1}));
  assert.throws(()=>api.refreshIptvSource(refreshOptions,{sourceId,expectedRevision:0}));
  const native={sourceId,expectedRevision:1,generation,entryId:'iptv_'+'f'.repeat(32),selectionVersion:0};
  await api.importIptvChannel(refreshOptions,native);
  assert.equal(calls.at(-1).url,'https://suite.invalid/vdr-suite/api/v1/addons/iptv/import');
  assert.deepEqual(JSON.parse(calls.at(-1).init.body),{backendId:'local',...native});
  assert.equal(calls.at(-1).init.headers['Idempotency-Key'],'fixture-refresh');
  assert.throws(()=>api.importIptvChannel(refreshOptions,{...native,url:'http://example.test/'}));
  status=409;
  const count=calls.length;
  await assert.rejects(api.saveIptvSource(options,{...body,sourceId,expectedRevision:1}),e=>e.status===409);
  assert.equal(calls.length,count+1);
  status=200;
  const entryId='iptv_'+'d'.repeat(32);
  const mapping={sourceId,expectedRevision:1,name:'mapping',kind:'mapping',input:'ZDF.de@HD',generation,entryId};
  await api.saveIptvSource({...options,headers:{'X-CSRF-Token':'fixture'}},mapping);
  assert.throws(()=>api.saveIptvSource(options,{...mapping,input:'a b'}));
  assert.throws(()=>api.saveIptvSource(options,{...mapping,entryId:'x'}));
  const catalog={sourceId:'',expectedRevision:0,name:'catalog',kind:'catalog',input:'on:DE,AT',version:0};
  await api.saveIptvSource({...options,headers:{'X-CSRF-Token':'fixture'}},catalog);
  await api.saveIptvSource({...options,headers:{'X-CSRF-Token':'fixture'}},{...catalog,input:'on+logos:DE'});
  assert.throws(()=>api.saveIptvSource(options,{...catalog,input:'https://x.invalid'}));
  assert.throws(()=>api.saveIptvSource(options,{...catalog,input:'off+logos'}));
  await api.getIptvChannels({...options,query:{sourceId,generation,matches:'1',catalogQuery:'WDR Köln'}});
  await api.getIptvChannels({...options,query:{sourceId,generation,catalogBrowse:'1',
    catalogCountry:'DE',catalogLanguage:'deu',catalogCategory:'news',catalogOffset:20,catalogQuery:'Köln'}});
  url=new URL(calls.at(-1).url);
  for(const [key,value] of Object.entries({catalogBrowse:'1',catalogCountry:'DE',catalogLanguage:'deu',
    catalogCategory:'news',catalogOffset:'20',catalogQuery:'Köln'}))assert.equal(url.searchParams.get(key),value);
  assert.throws(()=>api.getIptvChannels({...options,query:{sourceId,generation,catalogBrowse:'1',catalogOffset:-1}}));
  assert.throws(()=>api.getIptvChannels({...options,query:{sourceId,generation,catalogBrowse:'1',catalogCountry:'../'}}));
  // Raw binary framing, UTF-8 byte lengths and the explicit approval boundary.
  const xmltv=new Blob([Uint8Array.of(31,139,0,10,255)]);
  const ownerExport=new Blob(['owner\n']);
  const upload={sourceId,target:'extepg',profileId:'',approval:'',mapping:'{"name":"Köln"}',xmltv,ownerExport};
  const uploadOpts={...options,headers:{'X-CSRF-Token':'fixture','content-type':'text/plain','content-length':'1','idempotency-key':'wrong'}};
  await api.previewDvbGuide(uploadOpts,upload);
  const request=calls.at(-1), bytes=Buffer.from(await request.init.body.arrayBuffer()), lf=bytes.indexOf(10);
  const meta=JSON.parse(bytes.subarray(0,lf).toString());
  const mappingBytes=Buffer.from(upload.mapping);
  assert.deepEqual(meta,{backendId:'local',sourceId,target:'extepg',profileId:'',approval:'',
    mappingBytes:mappingBytes.length,xmltvBytes:xmltv.size,ownerBytes:ownerExport.size});
  assert.deepEqual(bytes.subarray(lf+1),Buffer.concat([mappingBytes,Buffer.from(await xmltv.arrayBuffer()),Buffer.from(await ownerExport.arrayBuffer())]));
  assert.equal(request.url,'https://suite.invalid/vdr-suite/api/v1/addons/iptv/dvb-guide-preview');
  assert.equal(request.init.credentials,'same-origin');
  assert.equal(request.init.headers['Content-Type'],'application/octet-stream');
  assert.equal(request.init.headers['X-CSRF-Token'],'fixture');
  assert(!Object.keys(request.init.headers).some(k=>['content-length','idempotency-key'].includes(k.toLowerCase())));
  const approved={...upload,target:'epgd',ownerExport:null,approval:'c'.repeat(64),profileId:sourceId};
  await api.publishDvbGuide({...uploadOpts,idempotencyKey:'dvb-guide-fixture'},approved);
  const sent=calls.at(-1), sentBytes=Buffer.from(await sent.init.body.arrayBuffer());
  assert.equal(sent.url,'https://suite.invalid/vdr-suite/api/v1/addons/iptv/dvb-guide-publish');
  assert.equal(sent.init.headers['Idempotency-Key'],'dvb-guide-fixture');
  assert.equal(JSON.parse(sentBytes.subarray(0,sentBytes.indexOf(10))).approval,approved.approval);
  const before=calls.length;
  for(const bad of [{...upload,approval:'c'.repeat(64)},{...upload,ownerExport:null},
    {...upload,inventory:[]},{...upload,profileId:'../wrong'},{...upload,target:'epgd'},
    {...upload,xmltv:new Blob([])},{...upload,mapping:''}])
    assert.throws(()=>api.previewDvbGuide(uploadOpts,bad));
  assert.throws(()=>api.publishDvbGuide(uploadOpts,approved));
  assert.throws(()=>api.publishDvbGuide({...uploadOpts,idempotencyKey:'valid'},upload));
  assert.equal(calls.length,before);
  console.log('IPTV public v1 client: PASS');
}
run().catch(e=>{console.error(e);process.exitCode=1;});
