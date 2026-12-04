'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const clientPath = path.resolve(__dirname, '..', 'api', 'client-api.js');
const source = fs.readFileSync(clientPath, 'utf8');
const requests = [];

function response(status, payload) {
  return {
    ok: status >= 200 && status < 300,
    status,
    text() {
      return Promise.resolve(JSON.stringify(payload));
    }
  };
}

const context = {
  window: null,
  Headers,
  URLSearchParams,
  Promise,
  Object,
  Array,
  String,
  JSON,
  Error,
  Number,
  Boolean,
  fetch(url, options) {
    requests.push({url: String(url), options});
    return Promise.resolve(response(503, {
      error: {
        code: 'backend_unavailable',
        message: 'Backend unavailable',
        requestId: 'req-phase69f-read-alias'
      }
    }));
  }
};
context.window = context;

vm.createContext(context);
vm.runInContext(source, context, {filename: clientPath});

const api = context.VdrSuiteClientApi;
assert.ok(api);

async function captureFailure(call) {
  try {
    await call();
  } catch (error) {
    return error;
  }
  assert.fail('request unexpectedly succeeded');
}

async function verifyOneShot(functionName, expectedPath, options) {
  const before = requests.length;
  const failure = await captureFailure(function () {
    return api[functionName](options);
  });
  const emitted = requests.slice(before);

  assert.strictEqual(api.isClientError(failure), true);
  assert.strictEqual(failure.status, 503);
  assert.strictEqual(failure.code, 'backend_unavailable');
  assert.strictEqual(failure.requestId, 'req-phase69f-read-alias');
  assert.strictEqual(emitted.length, 1);

  const parsed = new URL(emitted[0].url, 'https://vdr-suite.test/');
  assert.strictEqual(parsed.pathname, expectedPath);
  assert.strictEqual(emitted[0].options.method, 'GET');

  return parsed;
}

async function run() {
  assert.strictEqual(
    (source.match(/return requestJsonWithFallback\(/g) || []).length,
    0
  );

  // Retired unused runtime wrappers: no replacement endpoint or alias probe.
  assert.strictEqual(api.fetchClientVdrOverview, undefined);
  assert.strictEqual(api.fetchClientVdrStatus, undefined);
  assert.strictEqual(requests.length, 0);
  assert.ok(!source.includes("'/api/vdr/overview'"));
  assert.ok(!source.includes("'/api/vdr/status'"));

  assert.strictEqual(api.fetchClientPersons, undefined);
  assert.ok(!source.includes("'/api/vdr/persons'"));

  const recordingPersonsUrl = await verifyOneShot(
    'fetchClientRecordingPersons',
    '/api/v1/search/recordings',
    {
      backendId: 'living-room',
      query: {
        query: 'Ada',
        limit: 12
      }
    }
  );
  assert.strictEqual(recordingPersonsUrl.searchParams.get('backendId'), 'living-room');
  assert.strictEqual(recordingPersonsUrl.searchParams.get('match'), 'person');
  assert.strictEqual(recordingPersonsUrl.searchParams.get('query'), 'Ada');
  assert.strictEqual(recordingPersonsUrl.searchParams.get('limit'), '12');

  assert.ok(!source.includes(
    "requestJsonWithFallback('/api/vdr/overview', '/api/vdr'"
  ));
  assert.ok(!source.includes(
    "'/api/persons'"
  ));
  assert.ok(!source.includes(
    "'/api/recordings/persons/search'"
  ));

  const publicId = 'rec_' + 'c'.repeat(32);
  context.fetch = (url, options) => {
    requests.push({url:String(url), options});
    return Promise.resolve(response(200, {items:[{kind:'recording', recordingId:publicId,
      backendId:'living-room', title:'Film', startTime:'1780000000',
      matchedPerson:'Ada', matchedRole:'actor', matchReason:'person',
      description:'Synopsis', preferredArtworkId:'d'.repeat(32)}],
      page:{offset:0,limit:20,totalCount:1,hasMore:false}}));
  };
  const found = await api.fetchClientRecordingPersons({backendId:'living-room', query:{name:'Ada'}});
  assert.strictEqual(found.matches.length,1);
  assert.strictEqual(found.matches[0].recording.recordingId,publicId);
  assert.strictEqual(found.matches[0].recording.recordedAt,'1780000000');
  assert.strictEqual(found.matches[0].recording.backendNativeId,undefined);
  assert.strictEqual(found.matches[0].recording.path,undefined);
  assert.strictEqual(found.matches[0].recording.description,'Synopsis');
  assert.strictEqual(found.matches[0].recording.preferredArtworkId,'d'.repeat(32));
  assert.strictEqual(found.matches[0].person.originalName,'Ada');
  const catalogItems = Array.from({length:151}, (_, i) => ({backendId:'living-room',
    channelId:'channel-'+i,channelNumber:i+1,name:'Sender '+i,provider:'P',groupName:'Gruppe',
    radio:false,encrypted:false,enabled:true}));
  const fullQuery = {query:{backend:'living-room'},fullCatalog:true,cache:'no-store'};
  let catalogCalls = 0;
  let catalogError;
  context.VdrSuitePublicV1Client = {createClient(){return {async getChannels(input){
    ++catalogCalls;
    assert.strictEqual(input.query.backendIds[0],'living-room');
    assert.strictEqual(input.query.view,'catalog');
    if(catalogError) throw catalogError;
    return {items:catalogItems,page:{limit:151,hasMore:false,nextCursor:null},
      meta:{partial:false,sources:[{backendId:'living-room',state:'ok'}]}};
  }};}};
  const beforeCatalog = requests.length;
  const catalog = await api.fetchClientChannels(fullQuery);
  assert.strictEqual(catalogCalls,1);
  assert.strictEqual(requests.length,beforeCatalog);
  assert.strictEqual(catalog.channels.length,151);
  assert.strictEqual(catalog.channels[150].id,'channel-150');
  assert.strictEqual(catalog.channels[150].number,151);
  assert.strictEqual(catalog.channels[150].group,'Gruppe');
  for (const flag of ['compactCatalog','editorCatalog']) {
    const before = catalogCalls;
    const result = await api.fetchClientChannels({query:{backend:'living-room'},[flag]:true});
    assert.strictEqual(catalogCalls,before+1);
    assert.strictEqual(result.channels.length,151);
    assert.strictEqual(result.channels[150].channelId,'channel-150');
    assert.strictEqual(result.channels[150].id,undefined);
    assert.strictEqual(requests.length,beforeCatalog);
  }
  context.fetch = (url,options) => {requests.push({url:String(url),options});
    return Promise.resolve(response(200,{channels:[{id:'legacy',number:1}]}));};
  catalogError = {status:403,code:'forbidden'};
  assert.strictEqual((await api.fetchClientChannels(fullQuery)).channels[0].id,'legacy');
  assert.strictEqual(requests.length,beforeCatalog+1);
  assert.ok(requests[beforeCatalog].url.startsWith('/api/vdr/channels?'));
  catalogError = {status:401,code:'unauthorized'};
  assert.strictEqual(await captureFailure(()=>api.fetchClientChannels(fullQuery)),catalogError);
  assert.strictEqual(requests.length,beforeCatalog+1);
  context.fetch = (url, options) => {
    requests.push({url: String(url), options});
    return Promise.resolve(response(503, {
      error: {code: 'backend_unavailable', message: 'Backend unavailable', requestId: 'req-phase69f-read-alias'}
    }));
  };
  for (const [name, route] of [
    ['fetchClientEpgCacheNowNext', '/api/v1/browser/epg/now-next'],
    ['fetchClientEpgCacheNowNextArtwork', '/api/v1/browser/epg/now-next-artwork']
  ]) {
    const parsed = await verifyOneShot(name, route, {query: {
      backend:'living-room', channelIds:'C-1,C-2', fromTime:'1791565200', perChannelLimit:'2'
    }});
    assert.strictEqual(parsed.searchParams.get('backend'), 'living-room');
    assert.strictEqual(parsed.searchParams.get('channelIds'), 'C-1,C-2');
    assert.strictEqual(parsed.searchParams.get('fromTime'), '1791565200');
    assert.strictEqual(parsed.searchParams.get('perChannelLimit'), '2');
  }
  console.log('test_phase69f_read_alias_fallback_removal passed');
}

run().catch(function (error) {
  console.error(error);
  process.exitCode = 1;
});
