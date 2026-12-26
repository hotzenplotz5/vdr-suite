'use strict';

// MPERM: an uncertain older import must not lock cleanup of a confirmed
// duplicate; every other uncertain action keeps its source locked.
const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const production = fs.readFileSync(path.join(__dirname, '..', 'modules',
  'media-import.js'), 'utf8');
const hook = production.replace(/\}\)\(window\);\s*$/,
  'global.__lock = {unresolvedAttempts, deleteBlockReason, unresolvedKey,' +
  ' duplicateDeleteUnresolved, sourceSelectionBlocked, sourceUnresolved};' +
  '})(window);');
assert.notStrictEqual(hook, production, 'test must use the real module');
const window = {};
window.window = window;
vm.runInNewContext(hook, {window}, {filename: 'media-import.js'});
const lock = window.__lock;

const SOURCE = 'scan_' + 'a'.repeat(32);
function view(extra) {
  return Object.assign({backendId: 'default', attempt: null, batch: null,
    allOrdinary: [{sourceId: SOURCE, recordingPresent: true}], allMarked: [],
    sources: [SOURCE], markedSources: []}, extra);
}
function pin(videoDecision) {
  lock.unresolvedAttempts[lock.unresolvedKey(view(), SOURCE)] =
    {sourceId: SOURCE, videoDecision, state: 'outcome_unknown'};
}

for (const decision of ['', 'local']) {
  pin(decision);
  assert.strictEqual(lock.deleteBlockReason(view(), SOURCE), '');
  assert.strictEqual(lock.sourceSelectionBlocked(view(), SOURCE), false);
  assert.strictEqual(lock.sourceUnresolved(view(), SOURCE), true,
    'import of the same source stays locked');
  assert.strictEqual(lock.duplicateDeleteUnresolved(view({
    allOrdinary: [{sourceId: SOURCE, recordingPresent: false}]}), SOURCE), true,
    'no recording, no deletion');
  // Current attempt and pinned history: an unknown deletion wins.
  assert.strictEqual(lock.duplicateDeleteUnresolved(view({attempt: {
    sourceId: SOURCE, videoDecision: 'delete_duplicate',
    state: 'outcome_unknown'}}), SOURCE), true);
}
for (const decision of ['delete_duplicate', 'duplicate', 'skip', 'desktop',
  'release']) {
  pin(decision);
  assert.notStrictEqual(lock.deleteBlockReason(view(), SOURCE), '', decision);
}
// A marked .duplicate source is a confirmed duplicate as well.
pin('');
assert.strictEqual(lock.duplicateDeleteUnresolved(view({allOrdinary: [],
  sources: [], markedSources: [SOURCE],
  allMarked: [{sourceId: SOURCE, label: 'Film.mkv.duplicate'
    }]}), SOURCE), false);

console.log('MPERM_DUPLICATE_DELETE_LOCK=PASS');
