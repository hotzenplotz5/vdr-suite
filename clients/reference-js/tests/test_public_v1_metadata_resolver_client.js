'use strict';
const assert = require('assert');
const {createClient} = require('../public-v1-client.js');

(async () => {
  const calls = [];
  const client = createClient({
    fetch(url, opts) {
      calls.push({url, opts});
      return Promise.resolve({
        ok: true, status: 200,
        headers: {get() { return null; }},
        text() {
          return Promise.resolve(JSON.stringify({
            status: 'matched', mediaType: 'episode',
            series: {kind: 'series', providerId: 'tmdb',
              externalId: '1399', title: 'Star Wars: Andor'},
            episode: {kind: 'episode', providerId: 'tmdb',
              externalId: '911', seasonNumber: 2, episodeNumber: 4}
          }));
        }
      });
    }
  });
  const result = await client.resolveMetadata({
    backendId: 'backend-a', kind: 'series',
    title: 'Star Wars-Andor', seasonNumber: 2, episodeNumber: 4,
    episodeTitle: 'Waren Sie schon einmal in Ghorman', year: 2022
  });
  assert.strictEqual(result.status, 'matched');
  assert.strictEqual(result.series.title, 'Star Wars: Andor');
  assert.strictEqual(calls.length, 1);
  assert.strictEqual(calls[0].url,
    '/api/v1/backends/backend-a/metadata/resolve');
  assert.strictEqual(calls[0].opts.method, 'POST');
  assert.deepStrictEqual(JSON.parse(calls[0].opts.body), {
    kind: 'series', title: 'Star Wars-Andor',
    seasonNumber: 2, episodeNumber: 4,
    episodeTitle: 'Waren Sie schon einmal in Ghorman', year: 2022
  });
  assert.throws(() => client.resolveMetadata({
    backendId: 'backend-a', kind: 'series', title: 'Andor',
    seasonNumber: 0, episodeNumber: 4
  }), /season and episode/);
  assert.throws(() => client.resolveMetadata({
    backendId: 'backend-a', kind: 'series', title: 'Foundation',
    seasonNumber: 1, episodeNumber: 5, year: 1800
  }), /release year/);
  assert.throws(() => client.resolveMetadata({
    backendId: '../bad', kind: 'movie', title: 'Andor'
  }), /canonical backendId/);
  assert.strictEqual(calls.length, 1,
    'invalid inputs must never hit the network');

  const movie = await client.resolveMetadata({
    backendId: 'backend-a', kind: 'movie', title: 'Forrest Gump', year: 1994
  });
  assert.strictEqual(movie.status, 'matched');
  assert.deepStrictEqual(JSON.parse(calls[1].opts.body), {
    kind: 'movie', title: 'Forrest Gump', year: 1994
  });
  // The actual shared client maps selected persisted VOD rows onto the one
  // Metadata Core resolver, then fetches the returned poster via Suite.
  const sourceId='a'.repeat(32), generation='b'.repeat(32);
  const series={id:'vod_'+sourceId+'_s_p9',title:'Foundation',year:2021};
  const episode={id:'vod_'+sourceId+'_e_p11',seriesId:series.id,title:'Erwachen',season:1,episode:5};
  const candidate={providerId:'tmdb',externalNamespace:'tv',externalId:'777',posterReference:'/series.jpg'};
  const vodCalls=[];
  const vodClient=createClient({baseUrl:'https://suite.invalid/vdr-suite',credentials:'same-origin',
    fetch(url,opts){
      vodCalls.push({url,opts});
      if(url.includes('/metadata/artwork?'))return Promise.resolve({ok:true,status:200,
        headers:{get:name=>name.toLowerCase()==='content-type'?'image/jpeg':null},
        arrayBuffer:async()=>new Uint8Array([255,216,255]).buffer});
      const result=url.includes('/addons/iptv/channels?')?{items:[series],generation}:
        {status:'matched',mediaType:'series',series:candidate};
      return Promise.resolve({ok:true,status:200,headers:{get:()=>null},text:async()=>JSON.stringify(result)});
    }});
  const scope={backendId:'backend-a',headers:{'X-CSRF-Token':'fixture'}};
  const page=await vodClient.getIptvChannels({...scope,query:{sourceId,generation,vod:'series'}});
  assert.strictEqual(vodCalls.length,1,'ordinary browse must not start a provider request');
  const resolved=await vodClient.resolveIptvVodMetadata({...scope,item:page.items[0]});
  assert.deepStrictEqual(JSON.parse(vodCalls[1].opts.body),{title:'Foundation',kind:'series',seriesOnly:1,year:2021});
  assert.strictEqual(vodCalls[1].url,'https://suite.invalid/vdr-suite/api/v1/backends/backend-a/metadata/resolve');
  assert.strictEqual(vodCalls[1].opts.headers['X-CSRF-Token'],'fixture');
  const image=await vodClient.getMetadataArtworkImage({...scope,candidate:resolved.series});
  assert.equal(image.contentType,'image/jpeg');
  assert.equal(vodCalls[2].url,'https://suite.invalid/vdr-suite/api/v1/backends/backend-a/metadata/artwork?externalNamespace=tv&externalId=777&posterReference=%2Fseries.jpg');
  assert.equal(vodCalls[2].opts.credentials,'same-origin');
  await vodClient.resolveIptvVodMetadata({...scope,item:episode,series});
  assert.deepStrictEqual(JSON.parse(vodCalls[3].opts.body),{kind:'series',title:'Foundation',seasonNumber:1,episodeNumber:5,episodeTitle:'Erwachen',year:2021});
  await vodClient.resolveIptvVodMetadata({...scope,item:{id:'vod_'+sourceId+'_m_p4',title:'Film',year:0}});
  assert.deepStrictEqual(JSON.parse(vodCalls[4].opts.body),{kind:'movie',title:'Film'});
  assert.throws(()=>vodClient.resolveIptvVodMetadata({...scope,item:episode,series:{...series,id:'vod_'+generation+'_s_p9'}}));
  assert.throws(()=>vodClient.resolveIptvVodMetadata({...scope,item:{...episode,season:0},series}));
  assert.throws(()=>vodClient.getMetadataArtworkImage({...scope,candidate:{...candidate,posterReference:'https://private/image.jpg'}}));
  assert.throws(()=>vodClient.getMetadataArtworkImage({...scope,candidate:{...candidate,posterReference:'/../secret.jpg'}}));
  assert.throws(()=>vodClient.getMetadataArtworkImage({...scope,candidate:{...candidate,providerId:'xtream'}}));
  assert.strictEqual(vodCalls.length,5,'invalid artwork or foreign parent cannot hit the network');
  console.log('Public-v1 centralized metadata resolver client: PASS');
})().catch(error => { console.error(error); process.exitCode = 1; });
