'use strict';
const assert = require('node:assert/strict');
const webClient = require('../api/public-v1-client.js');
const referenceClient = require('../../../clients/reference-js/public-v1-client.js');
assert.strictEqual(webClient, referenceClient, 'web and reference clients must share the same module');
const {createClient, isClientError} = webClient;
async function run() {
  const calls = [];
  let status = 200, payload = {backendId:'local'};
  const api = createClient({baseUrl:'https://suite.invalid/', credentials:'same-origin',
    fetch: async (url, init) => {
      calls.push({url, init});
      return {ok:status < 400,status,text:async()=>JSON.stringify(payload)};
    }});
  const options = {backendId:'local',cache:'no-store'};
  await api.getMusicCapabilities(options);
  assert.equal(calls.at(-1).url,'https://suite.invalid/api/v1/addons/music/capabilities?backendId=local');
  await api.getMusicPlayback(options);
  assert.equal(calls.at(-1).init.method,'GET');
  for (const resource of ['artists','albums','tracks','genres','playlists','queue']) {
    await api.getMusicCatalog(resource,{...options,query:{offset:12,limit:12}});
    assert.equal(calls.at(-1).url,'https://suite.invalid/api/v1/addons/music/'+resource+'?backendId=local&offset=12&limit=12');
  }
  const trackId = '9223372036854775807';
  await api.getMusicCatalog('albums',{...options,query:{sample:true,limit:9}});
  assert.equal(calls.at(-1).url,'https://suite.invalid/api/v1/addons/music/albums?backendId=local&sample=1&limit=9');
  assert.throws(()=>api.getMusicCatalog('albums',{...options,query:{sample:true,offset:1}}));
  assert.throws(()=>api.getMusicCatalog('tracks',{...options,query:{sample:true}}));
  await api.getMusicCatalog('lyrics',{...options,query:{trackId,limit:12}});
  assert.equal(new URL(calls.at(-1).url).searchParams.get('trackId'),trackId);
  await api.getMusicCatalog('tracks',{...options,query:{search:'A&B + ä',favorites:true}});
  const search = new URL(calls.at(-1).url);
  assert.equal(search.searchParams.get('search'),'A&B + ä');
  assert.equal(search.searchParams.get('favorites'),'1');
  assert.equal(api.musicArtworkUrl({...options,query:{trackId}}),
    'https://suite.invalid/api/v1/addons/music/artwork?backendId=local&trackId='+trackId);
  const albumId='a1.opaque';
  await api.getMusicCatalog('tracks',{...options,query:{albumId}});
  assert.equal(new URL(calls.at(-1).url).searchParams.get('albumId'),albumId);
  const before = calls.length;
  assert.throws(()=>api.getMusicCatalog('tracks',{...options,query:{source:'/music'}}));
  assert.throws(()=>api.getMusicCatalog('lyrics',{...options,query:{trackId:123}}));
  assert.throws(()=>api.getMusicCatalog('queue',{...options,query:{limit:13}}));
  assert.throws(()=>api.getMusicCapabilities({backendId:'../other'}));
  assert.throws(()=>api.getMusicCatalog('control',options));
  assert.equal(calls.length,before);
  const mutation = {...options,headers:{'X-CSRF-Token':'test','X-Correlation-ID':'fixture'}};
  payload={backendId:'local',status:'queued'}; status=202;
  assert.equal((await api.playMusic(mutation,{kind:'album',albumId,enqueue:false})).status,'queued');
  assert.equal(calls.at(-1).init.method,'POST');
  assert.equal(calls.at(-1).init.credentials,'same-origin');
  assert.equal(calls.at(-1).init.headers['X-CSRF-Token'],'test');
  assert.equal(calls.at(-1).init.headers['X-Correlation-ID'],'fixture');
  assert.deepEqual(JSON.parse(calls.at(-1).init.body),{kind:'album',albumId,enqueue:false});
  await api.controlMusic(mutation,{action:'pause'});
  await api.editMusic(mutation,{action:'setFavorite',trackId,favorite:true});
  await api.scanMusic(mutation,{action:'incremental'});
  const sessionId='ms_'+'a'.repeat(32);
  const session={id:sessionId,streamUrl:'/api/v1/media/sessions/'+sessionId+'/music/audio'};
  status=201;payload={mediaSession:session};
  assert.deepEqual((await api.createMusicSession(mutation,trackId)).mediaSession,session);
  assert.equal(calls.at(-1).url,'https://suite.invalid/api/v1/addons/music/session?backendId=local');
  assert.deepEqual(JSON.parse(calls.at(-1).init.body),{action:'create',trackId});
  assert.equal(api.musicAudioUrl(session),'https://suite.invalid'+session.streamUrl);
  const prefixed=createClient({baseUrl:'https://suite.invalid/vdr-suite',fetch:async()=>{}});
  assert.equal(prefixed.musicAudioUrl(session),'https://suite.invalid/vdr-suite'+session.streamUrl);
  assert.throws(()=>api.musicAudioUrl({...session,streamUrl:'https://other.invalid/file'}));
  assert.throws(()=>api.createMusicSession(mutation,123));
  status=200;payload={mediaSession:{id:sessionId,state:'ended'}};
  await api.stopMusicSession({...mutation,keepalive:true},sessionId);
  assert.deepEqual(JSON.parse(calls.at(-1).init.body),{action:'stop',sessionId});
  assert.equal(calls.at(-1).init.keepalive,true);
  await api.markMusicHeard(mutation,sessionId);
  assert.deepEqual(JSON.parse(calls.at(-1).init.body),{action:'heard',sessionId});
  assert.throws(()=>api.markMusicHeard(mutation,'invalid'));
  await api.getMusicHistory({...options,query:{limit:9}});
  assert.equal(calls.at(-1).url,'https://suite.invalid/api/v1/addons/music/history?backendId=local&limit=9');
  assert.throws(()=>api.getMusicHistory({...options,query:{actorId:'other'}}));
  status=503;payload={error:{code:'music_outcome_unknown'},outcome:'unknown'};
  const count = calls.length;
  await assert.rejects(api.controlMusic(mutation,{action:'next'}),
    e=>isClientError(e)&&e.status===503&&e.payload.outcome==='unknown');
  assert.equal(calls.length,count+1,'never replay an ambiguous native command');
  console.log('test_music_public_v1_client passed');
}
run().catch(error=>{console.error(error);process.exitCode=1;});
