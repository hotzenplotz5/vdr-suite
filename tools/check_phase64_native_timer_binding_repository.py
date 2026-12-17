#!/usr/bin/env python3
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

header_path = "core/timers/include/NativeTimerBindingRepository.h"
source_paths = [
    "core/timers/src/NativeTimerBindingRepository.cpp",
    "core/timers/src/NativeTimerBindingRepositoryStorage.h",
    "core/timers/src/NativeTimerBindingReadRepository.cpp",
    "core/timers/src/NativeTimerBindingWriteRepository.cpp",
]
test_path = "core/timers/tests/test_native_timer_binding_repository.cpp"
doc_path = "docs/development/phase-64-native-timer-binding-repository.md"
make_path = "mk/phase64-timer-intent-tests.mk"
required_files = [
    "core/timers/include/NativeTimerBinding.h",
    "core/timers/src/NativeTimerBinding.cpp",
    header_path,
    *source_paths,
    test_path,
    doc_path,
    make_path,
]
for relative in required_files:
    if not (ROOT / relative).is_file():
        raise SystemExit(f"missing Phase-64 NativeTimerBinding repository file: {relative}")

header = (ROOT / header_path).read_text(encoding="utf-8")
source = "\n".join((ROOT / p).read_text(encoding="utf-8") for p in source_paths)
test = (ROOT / test_path).read_text(encoding="utf-8")
doc = (ROOT / doc_path).read_text(encoding="utf-8")
make_fragment = (ROOT / make_path).read_text(encoding="utf-8")

for token in [
    "NativeTimerBindingRepositoryStatus",
    "NativeTimerBindingRepositoryResult",
    "NativeTimerBindingRepositoryListResult",
    "class NativeTimerBindingRepository",
    "nativeIdentityConflict",
    "assignmentBindingConflict",
    "immutableConflict",
    "generationConflict",
    "observationConflict",
    "findByBackendNativeTimer",
    "listForAssignment",
    "expectedRevision",
]:
    if token not in header:
        raise SystemExit(f"missing NativeTimerBinding repository header marker: {token}")

for token in [
    "CREATE TABLE IF NOT EXISTS native_timer_bindings (",
    "idx_native_timer_bindings_native_identity",
    "idx_native_timer_bindings_managed_assignment",
    "BEGIN IMMEDIATE TRANSACTION;",
    "nativeTimerBindingRevisionMatches(",
    "next.backendNativeTimerId",
    "next.timerAssignmentId",
    "next.ownership != current.ownership",
    "next.backendGeneration < current.backendGeneration",
    "next.lastObservedAt < current.lastObservedAt",
    "WHERE native_timer_binding_id=? AND binding_revision=?;",
]:
    if token not in source:
        raise SystemExit(f"missing NativeTimerBinding repository source marker: {token}")

for token in [
    'database.open(":memory:")',
    'created.binding.bindingRevision == "1"',
    "NativeTimerBindingRepositoryStatus::alreadyExists",
    "NativeTimerBindingRepositoryStatus::nativeIdentityConflict",
    "NativeTimerBindingRepositoryStatus::assignmentBindingConflict",
    "NativeTimerBindingRepositoryStatus::immutableConflict",
    "NativeTimerBindingRepositoryStatus::generationConflict",
    "NativeTimerBindingRepositoryStatus::observationConflict",
    "listForAssignment",
    "databaseA.open(sharedPath)",
    "databaseB.open(sharedPath)",
    'writerBConflict.binding.bindingRevision == "2"',
]:
    if token not in test:
        raise SystemExit(f"missing NativeTimerBinding repository regression marker: {token}")

for token in [
    "NativeTimerBinding Persistence Repository",
    "sole issuer",
    "backendId + backendNativeTimerId",
    "at most one ownership in {managed, adopted}",
    "No implicit adoption",
    "BEGIN IMMEDIATE TRANSACTION",
    "two independent `Database` connections",
    "no installed runtime path",
    "native-observation mapping/readback boundary",
]:
    if token not in doc:
        raise SystemExit(f"missing Phase-64 Slice-10 repository statement: {token}")

for token in [
    "test-phase64-native-timer-binding-repository-architecture",
    "test-phase64-native-timer-binding-repository:",
    "core/timers/src/NativeTimerBindingRepository.cpp",
    "core/timers/src/NativeTimerBindingReadRepository.cpp",
    "core/timers/src/NativeTimerBindingWriteRepository.cpp",
    "core/timers/tests/test_native_timer_binding_repository.cpp",
    "test-fast:",
    "test-architecture:",
]:
    if token not in make_fragment:
        raise SystemExit(f"missing NativeTimerBinding repository test-graph marker: {token}")

# The repository started as a persistence-only primitive. Phase 69.C may now
# compose exactly one owner in the Control-Plane daemon, but only behind the
# dedicated successor guard that proves fulfillment remains dormant and no
# public/API or Agent authority is created.
allowed_phase69_daemon_paths = {
    Path("core/daemon/include/DaemonRuntime.h"),
    Path("core/daemon/src/DaemonRuntimeInitialization.cpp"),
}
allowed_phase69_readback_paths = {
    Path("core/daemon/tests/test_native_timer_create_readback_reconciliation.cpp"),
}
successor_guard = ROOT / "tools/check_phase69_native_timer_create_fulfillment_runtime.py"
successor_valid = False
if successor_guard.is_file():
    successor = successor_guard.read_text(encoding="utf-8")
    successor_valid = all(marker in successor for marker in [
        "NativeTimerBindingRepository.cpp",
        "NativeTimerBindingReadRepository.cpp",
        "NativeTimerBindingWriteRepository.cpp",
        "TimerAssignmentFulfillmentService",
        "CREATE fulfillment runtime must remain dormant in this slice",
    ])

readback_successor_guard = (
    ROOT / "tools/check_phase69_native_timer_create_readback_reconciliation.py"
)
readback_successor_valid = False
if readback_successor_guard.is_file():
    readback_successor = readback_successor_guard.read_text(encoding="utf-8")
    readback_successor_valid = all(marker in readback_successor for marker in [
        "core/daemon/tests/test_native_timer_create_readback_reconciliation.cpp",
        "verified.binding.bindingRevision",
        "must remain productively",
    ])

productive_successor_guard = (
    ROOT / "tools/check_phase69_native_timer_create_productive_runtime.py"
)
productive_successor_valid = False
if productive_successor_guard.is_file():
    productive_successor = productive_successor_guard.read_text(encoding="utf-8")
    productive_successor_valid = all(marker in productive_successor for marker in [
        "core/daemon/tests/test_native_timer_create_productive_runtime.cpp",
        "NativeTimerBindingOwnership::managed",
        "MutationOperationState::succeeded",
    ])
# The later DELETE successor may consume the same repository only behind
# exact, independently verified operation and native-absence fences.
delete_successor = ROOT / "core/daemon/src/NativeTimerDeleteProductiveRuntime.cpp"
delete_application = ROOT / "core/daemon/src/NativeTimerDeleteResultOutcomeApplication.cpp"
delete_runtime_valid = (
    delete_successor.is_file() and delete_application.is_file()
    and all(token in delete_successor.read_text(encoding="utf-8")
        for token in [
            "NativeTimerBindingRepository& bindings",
            "publicNativeTimerDeletePreflight(",
            "applyDurableNativeTimerDeleteResult(",
            "verification.verify(", "completion.complete(",
        ])
    and all(token in delete_application.read_text(encoding="utf-8")
        for token in [
            "NativeTimerBindingRepository& bindingRepository",
            "backendAgentNativeTimerDeleteParseResultEvidence(",
            "dispatchService.applyOutcome(",
        ])
)
delete_repository_paths = {
    Path("core/daemon/include/NativeTimerDeleteProductiveRuntime.h"),
    Path("core/daemon/src/NativeTimerDeleteProductiveRuntime.cpp"),
    Path("core/daemon/include/NativeTimerDeleteResultOutcomeApplication.h"),
    Path("core/daemon/src/NativeTimerDeleteResultOutcomeApplication.cpp"),
}
# Public-v1 MODIFY consumes binding persistence through the same
# revision/provider-fenced Agent and verified-readback sequence.
modify_repo_paths = {
    Path("core/daemon/include/NativeTimerModifyProductiveRuntime.h"),
    Path("core/daemon/src/NativeTimerModifyProductiveRuntime.cpp"),
    Path("core/daemon/include/NativeTimerModifyResultOutcomeApplication.h"),
    Path("core/daemon/src/NativeTimerModifyResultOutcomeApplication.cpp"),
}
modify_runtime = ROOT / "core/daemon/src/NativeTimerModifyProductiveRuntime.cpp"
modify_result = ROOT / "core/daemon/src/NativeTimerModifyResultOutcomeApplication.cpp"
modify_repo_valid = (
    modify_runtime.is_file() and modify_result.is_file()
    and all(token in modify_runtime.read_text(encoding="utf-8") for token in (
        "NativeTimerBindingRepository& bindings",
        "b.bindingRevision != payload.expectedBindingRevision",
        "b.observedFingerprint != payload.expectedCurrentFingerprint",
        "assigner.assign(",
        "applyDurableNativeTimerModifyResult(",
        "verifier.verify(",
        "completion.complete(",
    ))
    and all(token in modify_result.read_text(encoding="utf-8") for token in (
        "NativeTimerBindingRepository& bindings",
        "backendAgentNativeTimerModifyParseResultEvidence(",
        "dispatcher.applyOutcome(",
    ))
)
productive_repository_paths = {
    Path("core/daemon/tests/test_native_timer_create_productive_runtime.cpp"),
}

for scan_root in [
    ROOT / "apps", ROOT / "api", ROOT / "core" / "agent",
    ROOT / "core" / "daemon", ROOT / "core" / "http",
    ROOT / "core" / "runtime", ROOT / "core" / "vdr",
    ROOT / "vdr-plugin-suite-bridge",
]:
    if not scan_root.exists():
        continue
    for path in scan_root.rglob("*"):
        if not path.is_file() or path.suffix not in {
            ".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".inc",
            ".mk", ".conf", ".service",
        }:
            continue
        text = path.read_text(encoding="utf-8", errors="ignore")
        if "NativeTimerBindingRepository" not in text:
            continue
        relative = path.relative_to(ROOT)
        # The existing passive freshness owner now names the bounded list
        # result explicitly for its non-waiting selection. This is not a new
        # repository owner: permit only that type use, with the original
        # provider and revision-fenced readback still present.
        if relative == Path("core/daemon/src/DaemonRuntimePolling.cpp"):
            type_use = "vdrsuite::timers::NativeTimerBindingRepositoryListResult candidates;"
            if text.count(type_use) != 1 or (
                "NativeTimerBindingRepository" in text.replace(type_use, "", 1)
            ) or not all(marker in text for marker in (
                "nativeTimerBindingRepository_->tryListManagedForFreshness(",
                "nativeTimerBindingRepository_->listManagedForFreshness(",
                "if (available && candidates.ok())",
                "reader.readPassive(request, inventory)",
                "stillAgent->backendGeneration != request.backendGeneration",
                "service.applyPresentObservation(",
                "item.bindingId, item.bindingRevision",
            )):
                raise SystemExit(
                    "NativeTimerBinding passive freshness must retain its "
                    "bounded selection and existing readback/revision fences")
            continue
        if relative in allowed_phase69_daemon_paths:
            if not successor_valid:
                raise SystemExit(
                    "Phase-69.C NativeTimerBinding repository daemon wiring "
                    "requires the exact dormant fulfillment successor guard")
            continue
        if relative in allowed_phase69_readback_paths:
            if not readback_successor_valid:
                raise SystemExit(
                    "Phase-69.C NativeTimerBinding repository regression "
                    "requires the exact dormant readback-reconciliation guard")
            continue
        if relative in delete_repository_paths:
            if not delete_runtime_valid:
                raise SystemExit(
                    "NativeTimerBinding DELETE repository use requires "
                    "typed Agent result and complete absence readback")
            continue
        if relative in modify_repo_paths:
            if not modify_repo_valid:
                raise SystemExit("native MODIFY repository use needs typed Agent result and readback")
            continue
        if relative in productive_repository_paths:
            if not productive_successor_valid:
                raise SystemExit(
                    "Phase-69.C NativeTimerBinding repository productive "
                    "consumer requires the exact native-effect successor guard")
            continue
        raise SystemExit(
            "premature NativeTimerBinding repository runtime wiring: "
            + str(relative))

contract_text = header + source + test
for forbidden in [
    "TimerAssignmentSchedulingService", "TimerAssignmentPlanner",
    "BackendAgentCommand", "SuiteBridge", "SVDRP", "mutations=enabled",
]:
    if forbidden in contract_text:
        raise SystemExit(
            f"premature NativeTimerBinding repository boundary crossing: {forbidden}")

for relative in [header_path, *source_paths, test_path, make_path]:
    if "mutations=enabled" in (ROOT / relative).read_text(encoding="utf-8"):
        raise SystemExit(
            f"NativeTimerBinding repository slice must not enable mutations: {relative}")

print("Phase-64 NativeTimerBinding repository check passed")
print(
    "Slice-10 boundary: binding persistence/revision only; "
    "observation mapping/reconciliation/native mutation deferred")
