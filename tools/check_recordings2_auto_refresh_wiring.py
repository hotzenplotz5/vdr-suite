#!/usr/bin/env python3
"""Protect the canonical Recordings 2 automatic refresh composition."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

def source(path):
    return (ROOT / path).read_text(encoding='utf-8')

def require(condition, message):
    if not condition:
        raise SystemExit(message)

owner = source('web/frontend/recordings2.js')
refresh = source('web/frontend/recordings2-folder-refresh.js')
page = source('web/frontend/recordings2-folder-page.js')
make = source('mk/recordings2.mk')
server = source('core/http/src/TestHttpServerPaths.inc')

require(len(owner.splitlines()) <= 330, 'Recordings 2 owner exceeds its modularity budget')
require(len(refresh.splitlines()) <= 240, 'Recording folder refresh module is too large')
for token in (
    'global.VdrSuiteRecordings2FolderRefresh = Object.freeze({create})',
    'if (delay === 0) pending = true;',
    'if (blocked(value)) return;',
    'if (!pending) return;',
    'return busy || value.loading || value.loadingMore || value.selectedRecording ||',
    'if (busy !== request) return;',
    "source.addEventListener('resync'",
    'timer = global.setTimeout(function () { timer = null; refresh(); }, 0);',
    'global.VdrSuiteRecordings2FolderPage.create(options',
    'requestSequence',
    "source.addEventListener('update'",
    'client.createClientLiveUpdateSource()',
    "data.changedDomains.includes('recordings')",
    'source.close()',
    'serverSignature',
    'resolveLeaves(data, current)',
    'state().selectedRecording',
    'global.document.hidden',
    'global.clearTimeout(timer)',
):
    require(token in refresh, f'missing recording refresh contract: {token}')
for forbidden in ('INTERVAL_MS', 'setInterval(', 'fetch(', 'XMLHttpRequest', 'EventSource', 'WebSocket',
                  'localStorage', 'sessionStorage', "method: 'POST'", 'NCUT EXEC'):
    require(forbidden not in refresh and forbidden not in page, f'refresh/page module violates read-only Client API boundary: {forbidden}')
for token in ('options.fetchClientRecordingFolder({', 'options.fetchPublicRecordingFolder({',
              "cache: 'no-store'", "credentials: 'same-origin'", 'requestSequence',
              'signature(data)', 'updatePresentedFolderState()', 'recording.recordingId'):
    require(token in page, f'missing recording folder page contract: {token}')
require('fetchClientRecordingForPublicId' not in page, 'private folder detail bridge must remain retired')
for token in (
    'global.VdrSuiteRecordings2FolderRefresh',
    'fetchClientRecordingFolder: function (options)',
    'applyFolderData, forgetRecording} = folderRefresh;',
    'stopFolderRefresh();',
    'scheduleFolderRefresh(0);',
    'resolveSingleRecordingLeaves',
    'folderRefresh.selectRecording(recording)',
):
    require(token in owner, f'missing recording owner refresh wiring: {token}')

bundle = make.index('\tcat \\')
helper = make.index('\t\tweb/frontend/recordings2-folder-refresh.js \\', bundle)
view = make.index('\t\tweb/frontend/recordings2-browser-view.js \\', bundle)
page_helper = make.index('\t\tweb/frontend/recordings2-folder-page.js \\', bundle)
require(page_helper < helper < view, 'page and refresh dependencies must load before the browser view bundle')
require('global.VdrSuiteRecordings2FolderRefresh = Object.freeze' in make,
        'install staging must verify the bundled refresh runtime')
require('node --check web/frontend/recordings2-folder-refresh.js' in make,
        'refresh module syntax check missing')
require('node web/frontend/tests/test_recordings2_auto_refresh.js' in make,
        'automatic refresh regression is not in the frontend test graph')
require('python3 tools/check_recordings2_auto_refresh_wiring.py' in make,
        'automatic refresh architecture guard is not in the frontend test graph')
require('"/frontend/recordings2-browser-view.js"' in server,
        'existing production browser-view bundle route is missing')
for path in (
    'web/frontend/tests/test_recordings2_runtime.js',
    'web/frontend/tests/test_recordings2_auto_refresh.js',
    'web/frontend/tests/test_recordings2_detail_addon_playback_persistence.js',
):
    test = source(path)
    require("'web/frontend/recordings2-folder-page.js'" in test and
            test.index("'web/frontend/recordings2-folder-page.js'") <
            test.index("'web/frontend/recordings2-folder-refresh.js'"),
            f'production folder page dependency order is wrong in {path}')
    require("'web/frontend/recordings2-folder-refresh.js'" in test,
            f'production refresh dependency is missing from {path}')
    require(test.index("'web/frontend/recordings2-folder-refresh.js'") <
            test.index("'web/frontend/recordings2.js'"),
            f'refresh dependency order is wrong in {path}')

print('recordings2 automatic refresh production wiring and modularity ok')
