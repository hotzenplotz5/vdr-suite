#!/bin/bash
# MPERM: Patch, Tests, Build, Commit/Push (keine Installation)
(
set +e
set +u
set +o pipefail

cd /home/yavdr/vdr-suite-mperm-worktree || exit 1
fail() { echo "ABBRUCH: $*"; exit 1; }
G() { git -c safe.directory="$PWD" "$@"; }
BRANCH=work/media-permissions-simplification
BIN=/usr/sbin/vdr-suite-daemon
JS=/usr/share/vdr-suite/web/frontend/modules/media-import.js

[ "$(id -u)" = 0 ] || fail "bitte in der Root-Shell ausfuehren"
G fetch origin "$BRANCH" || fail "Fetch"
[ "$(G rev-parse HEAD)" = "$(G rev-parse FETCH_HEAD)" ] || fail "HEAD entspricht nicht dem Entwicklungsbranch"
[ -z "$(G status --porcelain)" ] || fail "Worktree nicht sauber"
[ -f "$BIN" ] && [ -f "$JS" ] || fail "installierte Dateien nicht gefunden"

PATCH=$(mktemp) || fail "mktemp"
cat > "$PATCH" <<'MPERM_PATCH_END'
diff --git a/core/addons/media-tools/include/MediaImportOperationFence.h b/core/addons/media-tools/include/MediaImportOperationFence.h
index f9c556128..a9b5ff411 100644
--- a/core/addons/media-tools/include/MediaImportOperationFence.h
+++ b/core/addons/media-tools/include/MediaImportOperationFence.h
@@ -5,6 +5,7 @@
 #include "VdrRecordingCacheRepository.h"
 
 #include <vector>
+#include <optional>
 #include <atomic>
 #include <mutex>
 #include <map>
@@ -64,6 +65,13 @@ public:
         const std::string& sourceId, const std::string& reference,
         std::int64_t now, const std::string& retryOperationId = {}) const;
 
+    // True only for an uncertain import whose worker demonstrably ended and
+    // whose source was later imported and confirmed. Admission uses it for
+    // duplicate deletion only; the old operation is never changed.
+    bool endedImportSuperseded(
+        const vdrsuite::operations::MutationOperation& pending,
+        const std::vector<vdrsuite::operations::MutationOperation>& history) const;
+
     bool effectiveMediaImportCapability(const std::string& actorId,
                                         const std::string& backendId,
                                         std::int64_t now,
@@ -132,6 +140,9 @@ public:
         std::int64_t now) const;
 
 private:
+    // Durable result bound to this uncertain import or local encode.
+    std::optional<BackendAgentCommandResult> boundImportResult(
+        const vdrsuite::operations::MutationOperation& operation) const;
     bool uncertainImport(
         const vdrsuite::operations::MutationOperation& operation) const;
     // Empty when the operation is not eligible for an unpublished proof.
diff --git a/core/addons/media-tools/src/MediaImportOperationAdmission.cpp b/core/addons/media-tools/src/MediaImportOperationAdmission.cpp
index 0ccfb1c31..a34c34e64 100644
--- a/core/addons/media-tools/src/MediaImportOperationAdmission.cpp
+++ b/core/addons/media-tools/src/MediaImportOperationAdmission.cpp
@@ -237,36 +237,9 @@ MediaImportOperationAdmissionService::admitInternal(
         const auto history = operations_.listMediaImportSourceOperations(req.backendId, req.sourceId);
         if (!history.ok()) return output(Status::unavailable);
         for (const auto& pending : history.operations) {
-            if (pending.state != MutationOperationState::outcomeUnknown)
-                continue;
-
-            bool superseded = false;
-            if (choice == vdrsuite::mediatools::MediaImportDecision::deleteDuplicate) {
-                const auto isImport = [&](const MutationOperation& op) {
-                    const auto payload = operations_.findPayloadByOperationId(op.operationId);
-                    std::string source;
-                    vdrsuite::mediatools::MediaImportDecision decision;
-                    return payload.ok() &&
-                        payload.payload.payloadType == "addon.media.import" &&
-                        vdrsuite::mediatools::parseMediaImportSelection(
-                            payload.payload.payload, source, decision) &&
-                        source == req.sourceId &&
-                        (decision == vdrsuite::mediatools::MediaImportDecision::import ||
-                         decision == vdrsuite::mediatools::MediaImportDecision::local);
-                };
-
-                if (isImport(pending)) {
-                    superseded = std::any_of(
-                        history.operations.begin(), history.operations.end(),
-                        [&](const MutationOperation& newer) {
-                            return newer.state == MutationOperationState::succeeded &&
-                                newer.requestedAt > pending.updatedAt &&
-                                isImport(newer);
-                        });
-                }
-            }
-
-            if (!superseded)
+            if (pending.state == MutationOperationState::outcomeUnknown &&
+                !(choice == Decision::deleteDuplicate &&
+                  fence_.endedImportSuperseded(pending, history.operations)))
                 return output(Status::conflict);
         }
     }
diff --git a/core/addons/media-tools/src/MediaImportOperationFence.cpp b/core/addons/media-tools/src/MediaImportOperationFence.cpp
index 01fc05d93..7d609eef2 100644
--- a/core/addons/media-tools/src/MediaImportOperationFence.cpp
+++ b/core/addons/media-tools/src/MediaImportOperationFence.cpp
@@ -627,16 +627,17 @@ std::size_t MediaImportOperationFence::reconcileUnremovedSources(
     return closed;
 }
 
-bool MediaImportOperationFence::uncertainImport(
+std::optional<BackendAgentCommandResult>
+MediaImportOperationFence::boundImportResult(
     const vdrsuite::operations::MutationOperation& op) const
 {
     static const std::string prefix = "agent.media.import:";
     if (op.resourceType != "MediaImportSource" ||
         op.resourceId.compare(0, 5, "scan_") != 0 ||
         op.resultReference.compare(0, prefix.size(), prefix) != 0)
-        return false;
+        return std::nullopt;
     const auto commandId = op.resultReference.substr(prefix.size());
-    if (!backendAgentCommandSafeIdentifier(commandId)) return false;
+    if (!backendAgentCommandSafeIdentifier(commandId)) return std::nullopt;
     const auto assignment = commands_.findAssignment(commandId);
     const auto result = commands_.resultForCommand(commandId);
     // "accepted_by_executor" means the worker published; only the recording
@@ -660,23 +661,72 @@ bool MediaImportOperationFence::uncertainImport(
         result->retryClassification != "reconcile_only" ||
         result->dispatchState != "starting" ||
         result->errorCategory != "executor_unknown" ||
-        !vdrsuite::mediatools::validMediaImportFailureEvidence(result->resultEvidence) ||
-        !vdrsuite::mediatools::mediaImportPrePublicationDiagnostic(
-            result->boundedDiagnostics))
-        return false;
+        result->completedAt > op.updatedAt)
+        return std::nullopt;
     const auto payload = operations_.findPayloadByOperationId(op.operationId);
     std::string sourceId;
     vdrsuite::mediatools::MediaImportDecision choice;
-    return payload.ok() &&
-        payload.payload.payloadType == "addon.media.import" &&
-        payload.payload.payload == assignment->payload &&
-        payload.payload.payloadVersion == assignment->payloadVersion &&
-        result->completedAt <= op.updatedAt &&
-        vdrsuite::mediatools::parseMediaImportSelection(
-            assignment->payload, sourceId, choice) &&
-        (choice == vdrsuite::mediatools::MediaImportDecision::import ||
-         choice == vdrsuite::mediatools::MediaImportDecision::local) &&
-        sourceId == op.resourceId;
+    if (!payload.ok() ||
+        payload.payload.payloadType != "addon.media.import" ||
+        payload.payload.payload != assignment->payload ||
+        payload.payload.payloadVersion != assignment->payloadVersion ||
+        !vdrsuite::mediatools::parseMediaImportSelection(
+            assignment->payload, sourceId, choice) ||
+        (choice != vdrsuite::mediatools::MediaImportDecision::import &&
+         choice != vdrsuite::mediatools::MediaImportDecision::local) ||
+        sourceId != op.resourceId)
+        return std::nullopt;
+    return result;
+}
+
+bool MediaImportOperationFence::uncertainImport(
+    const vdrsuite::operations::MutationOperation& op) const
+{
+    const auto result = boundImportResult(op);
+    return result &&
+        vdrsuite::mediatools::validMediaImportFailureEvidence(result->resultEvidence) &&
+        vdrsuite::mediatools::mediaImportPrePublicationDiagnostic(
+            result->boundedDiagnostics);
+}
+
+bool MediaImportOperationFence::endedImportSuperseded(
+    const vdrsuite::operations::MutationOperation& pending,
+    const std::vector<vdrsuite::operations::MutationOperation>& history) const
+{
+    using State = vdrsuite::operations::MutationOperationState;
+    if (pending.state != State::outcomeUnknown) return false;
+    const auto result = boundImportResult(pending);
+    // Only results the Agent records after it has reaped (or never started)
+    // the worker. "worker_interrupted" (waitpid failed) and a result
+    // synthesized after an Agent restart do not prove that it ended.
+    if (!result ||
+        (result->boundedDiagnostics != "media_import_failure:worker_failed" &&
+         result->boundedDiagnostics != "media_import_failure:worker_signaled" &&
+         result->boundedDiagnostics != "media_import_failure:worker_time_limit" &&
+         result->boundedDiagnostics != "media_import_failure:publication_uncertain" &&
+         !vdrsuite::mediatools::mediaImportPrePublicationDiagnostic(
+             result->boundedDiagnostics)))
+        return false;
+    // A later import of the same source that Core confirmed by VDR readback.
+    for (const auto& newer : history) {
+        if (newer.state != State::succeeded ||
+            newer.requestedAt <= pending.updatedAt ||
+            newer.backendId != pending.backendId ||
+            newer.resourceId != pending.resourceId)
+            continue;
+        const auto payload = operations_.findPayloadByOperationId(newer.operationId);
+        std::string sourceId;
+        vdrsuite::mediatools::MediaImportDecision choice;
+        if (payload.ok() &&
+            payload.payload.payloadType == "addon.media.import" &&
+            vdrsuite::mediatools::parseMediaImportSelection(
+                payload.payload.payload, sourceId, choice) &&
+            sourceId == pending.resourceId &&
+            (choice == vdrsuite::mediatools::MediaImportDecision::import ||
+             choice == vdrsuite::mediatools::MediaImportDecision::local))
+            return true;
+    }
+    return false;
 }
 
 std::string MediaImportOperationFence::historicalRetrySelection(
diff --git a/core/agent/tests/test_backend_agent_command_delivery.cpp b/core/agent/tests/test_backend_agent_command_delivery.cpp
index 9f62894ac..6a86510d2 100644
--- a/core/agent/tests/test_backend_agent_command_delivery.cpp
+++ b/core/agent/tests/test_backend_agent_command_delivery.cpp
@@ -1659,8 +1659,44 @@ int main()
                     retry.sourceId, ref, 211).empty());
                 std::filesystem::remove_all(rootTemplate);
             }
+
+            // MPERM duplicate cleanup: a later confirmed import releases the
+            // deletion only if the old worker demonstrably ended.
+            const auto step = [&](const std::string& operationId, State to,
+                                  std::int64_t at) {
+                const auto now = operations.findById(operationId).operation;
+                assert(operations.transition(operationId, now.operationRevision,
+                    now.state, to, now.resultReference, at).ok());
+            };
+            auto deletion = apiInput;
+            deletion.now = 220;
+            deletion.videoDecision = "delete_duplicate";
+            deletion.idempotencyKey = std::string("cleanup_") + failure;
+            if (std::string(failure) != "worker_failed") {
+                assert(admission.admit(deletion).status == Admission::conflict);
+                step(recovery.operation.operationId, State::executedUnverified, 211);
+                step(recovery.operation.operationId, State::succeeded, 212);
+            }
+            if (std::string(failure) == "worker_interrupted") {
+                assert(admission.admit(deletion).status == Admission::conflict);
+                continue;
+            }
+            auto importAgain = deletion;
+            importAgain.videoDecision.clear();
+            assert(admission.admit(importAgain).status == Admission::conflict);
+            const auto cleanup = admission.admit(deletion);
+            assert(cleanup.status == Admission::accepted);
+            assert(operations.findById(prior.operationId).operation.state ==
+                State::outcomeUnknown);
+            // An uncertain deletion keeps the source locked.
+            step(cleanup.operation.operationId, State::dispatching, 221);
+            step(cleanup.operation.operationId, State::outcomeUnknown, 222);
+            deletion.now = 223;
+            deletion.idempotencyKey += "_again";
+            assert(admission.admit(deletion).status == Admission::conflict);
         }
         std::cout << "HISTORICAL_IMPORT_RETRY_LEDGER_AND_CLEANUP=PASS\n";
+        std::cout << "MPERM_DUPLICATE_DELETE_ADMISSION=PASS\n";
     }
 
     // Poll isolation: a long SQLite statement on the main daemon handle
diff --git a/docs/planning/media-path-permissions.md b/docs/planning/media-path-permissions.md
index fa87c6f97..290545769 100644
--- a/docs/planning/media-path-permissions.md
+++ b/docs/planning/media-path-permissions.md
@@ -375,3 +375,4 @@ nachweisbar bleibt. Keine neue Benutzerfreigabe. Die Grenzen und
 Abnahme stehen in [MT.MLD9.1](../../addons/media-tools/ROADMAP.md#mtmld91--autorisierte-identitätsgebundene-und-rücknehmbare-mld-acls).
 
 - MPERM: Dynamische Agent-Gruppe über systemd-Drop-in (`10-agent-group.conf`), keine fest codierten Medienpfade, Diagnose ohne `findmnt`-Pflicht.
+- MPERM Dublettenlöschung: Ein ungeklärter älterer Importauftrag sperrt das Löschen der Quelle nicht mehr, wenn (1) sein dauerhaftes Agent-Ergebnis belegt, dass der Worker beendet ist oder nie startete (`worker_failed`, `worker_signaled`, `worker_time_limit`, `publication_uncertain` oder ein Vor-Veröffentlichungs-Fehler), und (2) ein späterer Import derselben `scan_`-Quelle per VDR-Readback bestätigt ist. `worker_interrupted`, Wiederaufnahme nach Agent-Neustart und jede ungeklärte Lösch- oder Markeraktion (auch `source_removal_uncertain`) sperren weiter. Die alte Operation bleibt unverändert; der Executor prüft Quellidentität und Aufnahme erneut. Regressionen: `test-phase63-command-delivery-runtime`, `test_media_import_delete_lock.js`. Offen: reale Abnahme mit Mickey 17 auf dem yaVDR.
diff --git a/mk/mu9-account-admin-ui.mk b/mk/mu9-account-admin-ui.mk
index b5e83fa44..08721bba3 100644
--- a/mk/mu9-account-admin-ui.mk
+++ b/mk/mu9-account-admin-ui.mk
@@ -43,5 +43,6 @@ test-addon-media-import-ui:
 	node web/frontend/tests/test_media_import_source_identity.js
 	node web/frontend/tests/test_media_import_movie_resolver.js
 	node web/frontend/tests/test_media_import_composition.js
+	node web/frontend/tests/test_media_import_delete_lock.js
 	node web/frontend/tests/test_media_tools_admin_settings.js
 	node web/frontend/tests/test_media_tools_home_shortcut.js
diff --git a/web/frontend/modules/media-import.js b/web/frontend/modules/media-import.js
index 3f7b7e848..46046995b 100644
--- a/web/frontend/modules/media-import.js
+++ b/web/frontend/modules/media-import.js
@@ -477,7 +477,11 @@
           return item.state === 'outcome_unknown';
         }).forEach(function (item) {
           const key = unresolvedKey(view, item.sourceId);
-          if (unresolvedAttempts[key]) return;
+          // An uncertain deletion (or marker) must not be hidden behind an
+          // uncertain import of the same source: it keeps delete locked.
+          const known = unresolvedAttempts[key];
+          if (known && !(isRecordingImport(known) && !isRecordingImport(item)))
+            return;
           unresolvedAttempts[key] = {
             sourceId: item.sourceId,
             sourceLabel: readableImportLabel(item.title) ||
@@ -782,9 +786,7 @@
         view.attempt.state === 'outcome_unknown' ? view.attempt : null
     ].filter(Boolean);
 
-    const confirmedDuplicate = view.allOrdinary.some(function (item) {
-      return item.sourceId === sourceId && item.recordingPresent;
-    });
+    const confirmedDuplicate = visibleDuplicateIds(view).includes(sourceId);
 
     return !confirmedDuplicate || !pending.length ||
       pending.some(function (item) {
@@ -846,7 +848,9 @@
     if (!isCurrent(view) || deleteBlockReason(view, sourceId)) return false;
     const attempt = view.attempt;
     if (attempt && attempt.state === 'outcome_unknown')
-      pinUnknownOnSourceChange(view, sourceId);
+      // Pin it even for the same source: deleteBlockReason() already allowed
+      // this deletion, and the old import stays recorded as unresolved.
+      pinUnknownOnSourceChange(view, '');
     else if (attempt && terminalState(attempt.state) &&
              (attempt.sourceId !== sourceId ||
               deleteFailedWithoutEffect(attempt) ||
@@ -5134,7 +5138,8 @@
       Boolean(deleteBlockReason(view, view.select.value));
     if (unmarkedDuplicate) actions.appendChild(view.deleteDuplicateButton);
     if (unmarkedDuplicate && view.attempt &&
-        view.attempt.state === 'outcome_unknown') {
+        view.attempt.state === 'outcome_unknown' &&
+        deleteBlockReason(view, view.select.value)) {
       actions.appendChild(element('p', 'media-import-delete-blocked',
         'Löschen derzeit gesperrt: Der vorherige Importauftrag ist noch ' +
         '„Ergebnis ungewiss“. Bitte zuerst den bestehenden Vorgang ' +
@@ -6338,6 +6343,7 @@
     startButton.addEventListener('click', function () { return startImport(view); });
     skipButton.addEventListener('click', function () { return startImport(view, false, 'skip'); });
     deleteDuplicateButton.addEventListener('click', function () {
+      if (!prepareIndependentDelete(view, view.select.value)) return;
       return startImport(view, false, 'delete_duplicate');
     });
     markedSelect.addEventListener('change', function () {
diff --git a/web/frontend/tests/test_media_import_delete_lock.js b/web/frontend/tests/test_media_import_delete_lock.js
new file mode 100644
index 000000000..599b2eb9e
--- /dev/null
+++ b/web/frontend/tests/test_media_import_delete_lock.js
@@ -0,0 +1,59 @@
+'use strict';
+
+// MPERM: an uncertain older import must not lock cleanup of a confirmed
+// duplicate; every other uncertain action keeps its source locked.
+const assert = require('assert');
+const fs = require('fs');
+const path = require('path');
+const vm = require('vm');
+
+const production = fs.readFileSync(path.join(__dirname, '..', 'modules',
+  'media-import.js'), 'utf8');
+const hook = production.replace(/\}\)\(window\);\s*$/,
+  'global.__lock = {unresolvedAttempts, deleteBlockReason, unresolvedKey,' +
+  ' duplicateDeleteUnresolved, sourceSelectionBlocked, sourceUnresolved};' +
+  '})(window);');
+assert.notStrictEqual(hook, production, 'test must use the real module');
+const window = {};
+window.window = window;
+vm.runInNewContext(hook, {window}, {filename: 'media-import.js'});
+const lock = window.__lock;
+
+const SOURCE = 'scan_' + 'a'.repeat(32);
+function view(extra) {
+  return Object.assign({backendId: 'default', attempt: null, batch: null,
+    allOrdinary: [{sourceId: SOURCE, recordingPresent: true}], allMarked: [],
+    sources: [SOURCE], markedSources: []}, extra);
+}
+function pin(videoDecision) {
+  lock.unresolvedAttempts[lock.unresolvedKey(view(), SOURCE)] =
+    {sourceId: SOURCE, videoDecision, state: 'outcome_unknown'};
+}
+
+for (const decision of ['', 'local']) {
+  pin(decision);
+  assert.strictEqual(lock.deleteBlockReason(view(), SOURCE), '');
+  assert.strictEqual(lock.sourceSelectionBlocked(view(), SOURCE), false);
+  assert.strictEqual(lock.sourceUnresolved(view(), SOURCE), true,
+    'import of the same source stays locked');
+  assert.strictEqual(lock.duplicateDeleteUnresolved(view({
+    allOrdinary: [{sourceId: SOURCE, recordingPresent: false}]}), SOURCE), true,
+    'no recording, no deletion');
+  // Current attempt and pinned history: an unknown deletion wins.
+  assert.strictEqual(lock.duplicateDeleteUnresolved(view({attempt: {
+    sourceId: SOURCE, videoDecision: 'delete_duplicate',
+    state: 'outcome_unknown'}}), SOURCE), true);
+}
+for (const decision of ['delete_duplicate', 'duplicate', 'skip', 'desktop',
+  'release']) {
+  pin(decision);
+  assert.notStrictEqual(lock.deleteBlockReason(view(), SOURCE), '', decision);
+}
+// A marked .duplicate source is a confirmed duplicate as well.
+pin('');
+assert.strictEqual(lock.duplicateDeleteUnresolved(view({allOrdinary: [],
+  sources: [], markedSources: [SOURCE],
+  allMarked: [{sourceId: SOURCE, label: 'Film.mkv.duplicate'
+    }]}), SOURCE), false);
+
+console.log('MPERM_DUPLICATE_DELETE_LOCK=PASS');
MPERM_PATCH_END

if G apply --reverse --check "$PATCH" 2>/dev/null; then
  echo "Patch ist bereits angewendet."
else
  G merge-base --is-ancestor c0a1690c1 HEAD || fail "Commit c0a1690c1 fehlt"
  G apply --check "$PATCH" || fail "Patch passt nicht zum Arbeitsstand"
  G apply "$PATCH" || fail "Patch"
fi
rm -f "$PATCH"

FILES="core/addons/media-tools/include/MediaImportOperationFence.h
core/addons/media-tools/src/MediaImportOperationAdmission.cpp
core/addons/media-tools/src/MediaImportOperationFence.cpp
core/agent/tests/test_backend_agent_command_delivery.cpp
web/frontend/modules/media-import.js
web/frontend/tests/test_media_import_delete_lock.js
mk/mu9-account-admin-ui.mk
docs/planning/media-path-permissions.md"

# Tests und inkrementeller Build (vorhandener Objekt-Cache)
for t in web/frontend/tests/test_media_import_*.js; do node "$t" || fail "$t"; done
make -j2 test-phase63-command-delivery-runtime || fail "Core-Test"
make -j2 daemon || fail "Build"
G diff --check || fail "diff --check"

G add $FILES || fail "git add"
if ! G diff --cached --quiet; then
  G -c user.name="$(G log -1 --format=%an)" -c user.email="$(G log -1 --format=%ae)" \
    commit -m "MPERM: allow duplicate cleanup after proven-ended superseded import" || fail "Commit"
fi
G push origin "HEAD:refs/heads/$BRANCH" || fail "Push"

echo "PATCH_BUILD_PUSH=PASS"
echo "INSTALLATION=NEIN"
echo "VDR_NEUSTART=NEIN"
G log -1 --oneline
)
