'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const registered = {};
const window = {
  VdrSuitePlatform: {
    hasModule(name) {
      return Object.prototype.hasOwnProperty.call(registered, name);
    },
    registerModule(name, api) {
      registered[name] = api;
      return api;
    }
  }
};

const sourcePath = path.resolve(__dirname, '..', 'modules', 'timers.js');
const source = fs.readFileSync(sourcePath, 'utf8');

vm.runInNewContext(source, {
  Array,
  Boolean,
  Date,
  Map,
  Math,
  Number,
  Object,
  Promise,
  Set,
  String,
  window
}, {filename: sourcePath});

const api = window.VdrSuiteTimerBrowser;
assert.ok(api);
assert.strictEqual(registered.timers, api);

api.configureContext({
  getSelectedBackendId() {
    return 'living-room';
  }
});

const timer = api.normalizeTimer({
  id: '42',
  channelId: 'C-1-2-3',
  channelName: 'Das Erste HD',
  title: 'Tagesschau',
  directory: 'News',
  day: '2026-07-19',
  weekdays: '-------',
  startTime: '2015',
  endTime: '2030',
  flags: 5,
  priority: 50,
  lifetime: 99,
  enabled: true,
  vps: true,
  recording: false,
  pending: true,
  aux: '<epgsearch></epgsearch>'
}, 0);

assert.strictEqual(timer.timerId, '42');
assert.strictEqual(timer.directory, 'News');
assert.strictEqual(timer.start, 2015);
assert.strictEqual(timer.stop, 2030);
assert.strictEqual(timer.active, true);
assert.strictEqual(timer.vps, true);
assert.strictEqual(timer.pending, true);
assert.strictEqual(api.timeToInput(2015), '20:15');
assert.strictEqual(api.inputTimeToHhmm('20:30'), 2030);
assert.strictEqual(api.inputTimeToHhmm('25:00'), 0);
assert.strictEqual(api.weekdaysFromValues([0, 2, 4]), 'M-W-F--');
assert.strictEqual(api.normalizeWeekdays('MTWTF--'), 'MTWTF--');

const payload = api.timerActionPayload(timer, {active: false});
assert.strictEqual(payload.backendId, 'living-room');
assert.strictEqual(payload.timerId, '42');
assert.strictEqual(payload.channelId, 'C-1-2-3');
assert.strictEqual(payload.title, 'Tagesschau');
assert.strictEqual(payload.day, '2026-07-19');
assert.strictEqual(payload.weekdays, '-------');
assert.strictEqual(payload.start, 2015);
assert.strictEqual(payload.stop, 2030);
assert.strictEqual(payload.active, false);
assert.strictEqual(payload.vps, true);
assert.deepStrictEqual(Array.from(api.validateTimerPayload(payload, true)), []);

const oneShot = api.manualOneShotSpecification(api.timerActionPayload(timer, {
  aux: '', day: '2026-11-24', weekdays: '-------', start: 2015, stop: 2030
}));
assert.ok(oneShot);
assert.deepStrictEqual(Object.keys(oneShot), [
  'backendId', 'channelId', 'title', 'directory', 'startAt', 'stopAt',
  'priority', 'lifetime', 'enabled', 'vps'
]);
assert.strictEqual(oneShot.backendId, 'living-room');
assert.strictEqual(oneShot.startAt, new Date(2026, 10, 24, 20, 15).getTime() / 1000);
assert.strictEqual(oneShot.stopAt, new Date(2026, 10, 24, 20, 30).getTime() / 1000);
assert.strictEqual(oneShot.enabled, true);
assert.strictEqual(oneShot.vps, true);
// An end after midnight is an absolute next-day window, not a negative one.
const overnight = api.manualOneShotSpecification(api.timerActionPayload(timer, {
  aux: '', day: '2026-11-24', start: 2330, stop: 130
}));
assert.strictEqual(overnight.stopAt, new Date(2026, 10, 25, 1, 30).getTime() / 1000);
assert.strictEqual(api.manualOneShotSpecification(api.timerActionPayload(timer, {
  weekdays: 'M------', aux: ''
})), null, 'repeating native timers retain the established full editor');
const withAux = api.manualOneShotSpecification(api.timerActionPayload(timer, {
  weekdays: '-------', aux: '<epgsearch/>'
}));
assert.strictEqual(withAux.aux, '<epgsearch/>', 'opaque metadata travels with Public-v1 CREATE');
assert.strictEqual(api.manualOneShotSpecification(api.timerActionPayload(timer, {
  day: '2026-02-30', weekdays: '-------', aux: ''
})), null, 'invalid civil dates cannot be normalized into another date');


// F5.5 parity: zero is a valid value in both Public v1 and the legacy
// browser editor. Do not replace it with the default when opening the form.
const zeroTimer = api.normalizeTimer({
  id: '78', channelId: 'C-1-2-3', title: 'Nullwerte',
  day: '2026-11-24', startTime: '2015', endTime: '2030',
  priority: 0, lifetime: 0
}, 0);
assert.strictEqual(zeroTimer.priority, 0);
assert.strictEqual(zeroTimer.lifetime, 0);
const zeroPayload = api.timerActionPayload(zeroTimer, {});
assert.strictEqual(zeroPayload.priority, 0);
assert.strictEqual(zeroPayload.lifetime, 0);
assert.deepStrictEqual(Array.from(api.validateTimerPayload(zeroPayload, true)), []);
assert.ok(source.includes("textInput('priority', timer.priority, 'number')"));
assert.ok(source.includes("textInput('lifetime', timer.lifetime, 'number')"));

const recordingTimer = api.normalizeTimer({
  id: '77',
  channelId: 'C-1-2-3',
  title: 'Laufende Sofortaufnahme',
  flags: 9,
  recording: true
}, 0);
assert.strictEqual(recordingTimer.recording, true);
assert.strictEqual(api.timerDeleteLabel(recordingTimer), 'Aufnahme stoppen');
assert.ok(api.timerDeletePrompt(recordingTimer).includes('wirklich stoppen'));
assert.ok(api.timerDeletePrompt(recordingTimer).includes('Timer löschen'));
assert.strictEqual(api.timerDeleteLabel(timer), 'Timer löschen');

const invalid = api.timerActionPayload(timer, {
  timerId: '',
  channelId: '',
  title: '',
  day: '',
  weekdays: '-------',
  start: 0,
  stop: 0
});
assert.ok(api.validateTimerPayload(invalid, true).length >= 4);

const channels = [
  api.normalizeChannel({id: 'S19.2E-1-1019-10301', number: 1, name: 'Das Erste HD', group: 'Öffentlich-rechtlich'}, 0),
  api.normalizeChannel({id: 'S19.2E-1-1011-11110', number: 2, name: 'ZDF HD', group: 'Öffentlich-rechtlich'}, 1),
  api.normalizeChannel({id: 'S19.2E-1-1089-12003', number: 3, name: 'RTL Television', group: 'Privat'}, 2),
  api.normalizeChannel({id: 'S19.2E-1-1101-28106', number: 4, name: 'Radio Test', group: '', radio: true}, 3)
];

assert.deepStrictEqual(
  Array.from(api.channelGroups(channels)),
  ['Öffentlich-rechtlich', 'Privat', '__ungrouped__']
);
assert.deepStrictEqual(
  Array.from(api.channelsForGroup(channels, 'Öffentlich-rechtlich')).map(channel => channel.id),
  ['S19.2E-1-1019-10301', 'S19.2E-1-1011-11110']
);
assert.strictEqual(api.channelOptionLabel(channels[0]), '1 · Das Erste HD');
assert.deepStrictEqual(
  Array.from(api.channelGroups([
    api.normalizeChannel({id: 'A', number: 1, name: 'A', group: ''}, 0),
    api.normalizeChannel({id: 'B', number: 2, name: 'B', group: ''}, 1)
  ])),
  []
);

assert.strictEqual(api.normalizeTimerDirectory('/Movies/Action/'), 'Movies~Action');
assert.strictEqual(api.recordingFolderPathToTimerDirectory('/Series'), 'Series');
assert.strictEqual(api.directoryOptionLabel('Movies~Action'), 'Movies › Action');
assert.strictEqual(api.directoryOptionLabel(''), 'Stammverzeichnis');
assert.deepStrictEqual(
  Array.from(api.directoryOptions(
    {
      folders: [
        {name: 'Movies', path: 'Movies'},
        {name: 'Series', path: '/Series'}
      ]
    },
    {
      timers: [
        {directory: 'News'},
        {directory: 'Movies~Action'}
      ]
    },
    'Archive~Old'
  )),
  ['', 'Archive~Old', 'Movies', 'Movies~Action', 'News', 'Series']
);
assert.strictEqual(
  api.timerActionPayload(timer, {directory: '/Movies/Action/'}).directory,
  'Movies~Action'
);

assert.ok(!source.includes('fetch('));
assert.ok(source.includes('function renderList(data, conflictReport)'));
assert.ok(source.includes('function renderConflicts(report, timers, error)'));
assert.ok(source.includes("createField('Kanalgruppe', groupSelect, true)"));
assert.ok(source.includes("createField('Kanal auswählen', channelSelect, true)"));
assert.ok(source.includes('Expertenoption: Kanal-ID manuell eingeben'));
assert.ok(source.includes('fetchClientChannels'));
assert.ok(source.includes("createField('Aufnahmeverzeichnis auswählen', directorySelect, true)"));
assert.ok(source.includes('Expertenoption: Verzeichnis manuell eingeben'));
assert.ok(source.includes('fetchClientRecordingFolder'));
assert.ok(source.includes('Stammverzeichnis'));

assert.ok(source.includes("timer.recording ? 'Aufnahme stoppen' : 'Timer löschen'"));
assert.ok(source.includes('Laufende Aufnahme beenden und den zugehörigen Timer löschen.'));
assert.ok(!source.includes('remove.disabled = timer.recording'));
assert.ok(!source.includes('Laufende Aufnahmen werden nicht über diese Oberfläche gelöscht.'));


// The app retains a visible Timer list on an unchanged SSE refresh, and
// serializes bursts while a canonical read is in flight.
async function testTimerLiveRefresh() {
  const appSource = fs.readFileSync(path.resolve(__dirname, '..', 'app.js'), 'utf8');
  const begin = appSource.indexOf('function loadTimers()');
  const end = appSource.indexOf('function configureSearchTimerBrowserContextBoundary()', begin);
  const conflictBegin = appSource.indexOf('function loadTimerConflictPanel(timers)');
  const conflictEnd = appSource.indexOf('let timerBrowserContext', conflictBegin);
  assert(begin >= 0 && end > begin && conflictBegin >= 0 && conflictEnd > conflictBegin);
  const reads=[], reports=[], renders=[], conflicts=[];
  let backend='default', visible=false, loading=0, errors=0;
  const list={querySelector(){return null;}, appendChild() {}};
  const mount={querySelector(){return visible ? list : null;}};
  const client={fetchClientTimers(){return new Promise((resolve,reject)=>reads.push({resolve,reject}));},
    fetchClientTimerConflicts(){return new Promise(resolve=>reports.push(resolve));}};
  const ctx=vm.createContext({Promise, JSON, browserSessionFrontendActive:true,
    selectedModule:'timers', selectedEpgBackendId:()=>backend,
    frontendPlatformMountTarget:()=>mount, detailDataElement:mount,
    frontendPlatformClientApi:()=>client, listFromResponse:data=>data.timers,
    renderModuleLoading(){loading++;visible=false;}, renderModuleError(){errors++;},
    renderTimersThroughModule(data){renders.push(data);visible=true;},
    appendTimerConflictPanel(report){conflicts.push(report);}});
  vm.runInContext("let currentTimers=null,currentTimersBackendId='',timerLoadSequence=0,timerReadInFlight=null,timerReadPending=false;"+
    appSource.slice(conflictBegin,conflictEnd)+appSource.slice(begin,end),ctx);
  const run=code=>vm.runInContext(code,ctx);
  const flush=async()=>{for(let i=0;i<12;i++)await Promise.resolve();};
  const first={timers:[{id:'1'}]};
  run('loadTimers()'); await flush(); assert.strictEqual(reads.length,1);
  reads[0].resolve(first); await flush(); assert.strictEqual(renders.length,1);
  reports[0]({count:0}); await flush();
  run('refreshTimersFromLive()'); run('refreshTimersFromLive()'); await flush();
  assert.strictEqual(reads.length,2);
  reads[1].resolve({timers:[{id:'1'}]}); await flush();
  assert.strictEqual(renders.length,1); assert.strictEqual(loading,1);
  reports[1]({count:0}); await flush(); assert.strictEqual(reads.length,3);
  backend='other'; run('loadTimers()'); await flush(); assert.strictEqual(reads.length,4);
  reads[2].resolve({timers:[{id:'stale'}]}); await flush();
  assert.strictEqual(renders.length,1);
  reads[3].resolve({timers:[{id:'2'}]}); await flush();
  assert.strictEqual(renders.length,2);
  ctx.selectedModule='overview'; reports[2]({count:1}); await flush();
  assert.strictEqual(conflicts.length,2,'stale conflict response cannot repaint another module');
  assert.strictEqual(errors,0);
}

// The actual conflict renderer replaces only its panel and badges, never
// the surrounding cards/forms or a previously entered value.
function testConflictProjection() {
  const start=source.indexOf('  function renderConflicts(report, timers, error)');
  const end=source.indexOf('  const timerBrowserApi',start);
  assert(start>=0 && end>start);
  let previous=null, badgeNode=null, marked=false, panelCount=0;
  const card={open:true, inputValue:'unsubmitted title',
    classList:{toggle(name,value){assert.strictEqual(name,'conflict');marked=value;}},
    querySelector(){return badges;}};
  const badges={querySelector(){return badgeNode;},appendChild(node){badgeNode=node;}};
  const list={querySelector(selector){return selector.includes('conflict-panel')?previous:null;},
    querySelectorAll(){return [card];},insertBefore(panel){assert.strictEqual(panel,previous);}};
  const mount={querySelector(){return list;}};
  const ctx=vm.createContext({JSON, timerBrowserContext:{detailDataElement:mount}, lastTimerData:{timers:[{}]},
    lastConflictReport:null, normalizeTimer:t=>t,
    renderList(){throw new Error('conflict update rebuilt timer list');},
    conflictTimerIndices:report=>new Set(report.count?[1]:[]),
    badge(){return {remove(){badgeNode=null;}};},
    appendConflictPanel(target,report,timers,error){panelCount++;previous={dataset:{timerConflictError:error?'true':'false'},remove(){previous=null;}};return previous;}});
  vm.runInContext(source.slice(start,end),ctx);
  ctx.renderConflicts({count:1},[{}],null);assert(marked&&badgeNode);
  ctx.renderConflicts({count:1},[{}],null);assert.strictEqual(panelCount,1);
  ctx.renderConflicts(null,[{}],new Error('offline'));assert(marked&&badgeNode);
  ctx.renderConflicts({count:0},[{}],null);assert(!marked&&!badgeNode);
  assert.strictEqual(card.open,true);assert.strictEqual(card.inputValue,'unsubmitted title');
}

testConflictProjection();
testTimerLiveRefresh().then(()=>console.log('test_timer_workflows_runtime passed'))
  .catch(error=>{console.error(error);process.exitCode=1;});
