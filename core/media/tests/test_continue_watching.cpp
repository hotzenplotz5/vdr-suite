#include "ContinueWatching.h"
#include "Database.h"

#include <cassert>
#include <chrono>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>

namespace
{

ContinueWatchingRecordingTruth recording(
    const std::string& backendId,
    const std::string& recordingId,
    int durationSeconds,
    bool durationKnown = true)
{
    ContinueWatchingRecordingTruth value;
    value.backendId = backendId;
    value.recordingId = recordingId;
    value.backendNativeId = "/recordings/" + recordingId + ".rec";
    value.title = "Recording " + recordingId;
    value.subtitle = "Episode";
    value.durationSeconds = durationSeconds;
    value.durationKnown = durationKnown;
    return value;
}

} // namespace

int main()
{
    Database database;
    assert(database.open(":memory:"));

    // Existing installation predates the VOD columns. Preserve old Recording data.
    assert(database.execute("CREATE TABLE continue_watching_state (actor_id TEXT NOT NULL,backend_id TEXT NOT NULL,"
        "recording_id TEXT NOT NULL,backend_native_id TEXT NOT NULL DEFAULT '',position_seconds INTEGER NOT NULL,"
        "last_activity_at TEXT NOT NULL,last_operation_id TEXT NOT NULL,revision INTEGER NOT NULL DEFAULT 1,"
        "PRIMARY KEY(actor_id,backend_id,recording_id));"));
    assert(database.execute("INSERT INTO continue_watching_state VALUES('legacy','default','rec_old','/old.rec',"
        "42,'2026-01-01','old-op',7);"));
    ContinueWatchingRepository repository(database);
    assert(repository.ensureSchema()&&repository.ensureSchema());
    const auto legacy=repository.findForActorBackend("legacy","default");
    assert(legacy.size()==1&&legacy[0].positionSeconds==42&&legacy[0].revision==7);
    const std::string source="iptv-vod:"+std::string(32,'a')+":";
    const std::string vod=source+"movie:vod_"+std::string(32,'a')+"_m_p9";
    const auto empty=repository.readVod("actor-a","default",vod);
    assert(empty&&empty->revision==0&&empty->positionSeconds==0&&!empty->completed);
    using Status=ContinueWatchingMutationStatus;
    auto change=repository.updateVod("actor-a","default",vod,37,false,"vod-1",0);
    assert(change.status==Status::applied&&change.revision==1);
    assert(repository.updateVod("actor-a","default",vod,37,false,"vod-1",0).status==Status::replayed);
    assert(repository.updateVod("actor-a","default",vod,39,false,"vod-1",0).status==Status::conflict);
    assert(repository.updateVod("actor-a","default",vod,40,false,"vod-2",0).status==Status::conflict);
    assert(repository.findForActorBackend("actor-a","default").empty());
    assert(repository.listVod("actor-b","default",source)->empty());
    assert(repository.listVod("actor-a","other",source)->empty());
    assert(repository.listVod("actor-a","default","iptv-vod:"+std::string(32,'b')+":")->empty());
    assert(repository.listVod("actor-a","default",source)->size()==1);
    assert(repository.clear("actor-a","default",vod)); // Recording cleanup never deletes VOD state.
    assert(repository.readVod("actor-a","default",vod)->positionSeconds==37);
    change=repository.updateVod("actor-a","default",vod,0,true,"vod-finished",1);
    assert(change.status==Status::applied&&change.revision==2);
    assert(repository.readVod("actor-a","default",vod)->completed);
    assert(repository.listVod("actor-a","default",source)->empty());
    assert(repository.updateVod("actor-a","default",vod,0,false,"vod-finished",1).status==Status::conflict);
    assert(repository.updateVod("actor-a","default",vod,15,false,"vod-rewatch",2).status==Status::applied);
    assert(!repository.readVod("actor-a","default",vod)->completed);
    assert(repository.readVod("actor-a","default",vod)->positionSeconds==15);

    std::unordered_map<std::string, ContinueWatchingRecordingTruth> recordings;
    auto put = [&](const ContinueWatchingRecordingTruth& value) {
        recordings[value.backendId + ":" + value.recordingId] = value;
    };
    auto resolve = [&](const std::string& backendId, const std::string& recordingId)
        -> std::optional<ContinueWatchingRecordingTruth> {
        const auto it = recordings.find(backendId + ":" + recordingId);
        if (it == recordings.end()) return std::nullopt;
        return it->second;
    };

    put(recording("default", "r1", 1800));
    put(recording("default", "r2", 0, false));
    put(recording("other", "r1", 1800));

    auto resolveNative = [&](const std::string& backendId, const std::string& backendNativeId)
        -> std::optional<ContinueWatchingRecordingTruth> {
        for (const auto& entry : recordings) {
            if (entry.second.backendId == backendId &&
                entry.second.backendNativeId == backendNativeId)
                return entry.second;
        }
        return std::nullopt;
    };

    ContinueWatchingService service(repository, resolve, resolveNative);

    // Position zero and playback without canonical resume support never become Continue Watching truth.
    assert(service.recordProgress("actor-a", "default", "r1", 0, true, "op-zero"));
    assert(service.list("actor-a", "default").empty());
    assert(service.recordProgress("actor-a", "default", "r1", 120, false, "op-no-resume"));
    assert(service.list("actor-a", "default").empty());

    // A real unfinished canonical absolute position is persisted and projected.
    assert(service.recordProgress("actor-a", "default", "r1", 120, true, "op-1"));
    auto items = service.list("actor-a", "default");
    assert(items.size() == 1);
    assert(items[0].recording.recordingId == "r1");
    assert(items[0].resumePositionSeconds == 120);
    assert(items[0].recording.durationKnown);
    assert(items[0].recording.durationSeconds == 1800);

    // Actor and backend scopes are isolated.
    assert(service.list("actor-b", "default").empty());
    assert(service.list("actor-a", "other").empty());
    assert(service.recordProgress("actor-a", "other", "r1", 77, true, "op-other"));
    assert(service.list("actor-a", "other").size() == 1);
    assert(service.list("actor-a", "default")[0].resumePositionSeconds == 120);

    // Unknown duration is allowed as truthful resumable state; callers must not invent a percentage.
    assert(service.recordProgress("actor-a", "default", "r2", 33, true, "op-unknown"));
    items = service.list("actor-a", "default");
    bool sawUnknownDuration = false;
    for (const auto& item : items) {
        if (item.recording.recordingId == "r2") {
            sawUnknownDuration = true;
            assert(!item.recording.durationKnown);
            assert(item.recording.durationSeconds == 0);
            assert(item.resumePositionSeconds == 33);
        }
    }
    assert(sawUnknownDuration);

    // Completion is exact: known position >= known duration removes the item; no invented near-end threshold.
    assert(service.recordProgress("actor-a", "default", "r1", 1799, true, "op-near-end"));
    items = service.list("actor-a", "default");
    bool sawNearEnd = false;
    for (const auto& item : items) {
        if (item.recording.recordingId == "r1") {
            sawNearEnd = true;
            assert(item.resumePositionSeconds == 1799);
        }
    }
    assert(sawNearEnd);
    assert(service.recordProgress("actor-a", "default", "r1", 1800, true, "op-complete"));
    items = service.list("actor-a", "default");
    for (const auto& item : items) assert(item.recording.recordingId != "r1");

    // Duplicate operation replay is idempotent and never creates a history row.
    assert(service.recordProgress("actor-a", "default", "r2", 40, true, "op-idempotent"));
    assert(service.recordProgress("actor-a", "default", "r2", 90, true, "op-idempotent"));
    items = service.list("actor-a", "default");
    assert(items.size() == 1);
    assert(items[0].recording.recordingId == "r2");
    assert(items[0].resumePositionSeconds == 40);

    // A later accepted operation may move backwards after a legitimate user seek.
    assert(service.recordProgress("actor-a", "default", "r2", 20, true, "op-backward"));
    items = service.list("actor-a", "default");
    assert(items.size() == 1);
    assert(items[0].resumePositionSeconds == 20);

    // Actual playback activity orders the rail, not title/recording creation time.
    put(recording("default", "r3", 900));
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    assert(service.recordProgress("actor-a", "default", "r3", 15, true, "op-newer"));
    items = service.list("actor-a", "default");
    assert(items.size() == 2);
    assert(items[0].recording.recordingId == "r3");

    // A changed backend list number must still resolve the same Recording
    // through its persisted native identity.
    auto renumbered = recording("default", "r3-new", 900);
    renumbered.backendNativeId = "/recordings/r3.rec";
    recordings.erase("default:r3");
    put(renumbered);
    items = service.list("actor-a", "default");
    assert(items.size() == 2);
    assert(items[0].recording.recordingId == "r3-new");
    assert(items[0].resumePositionSeconds == 15);

    // Deleted/stale native identity fails closed and is cleaned.
    recordings.erase("default:r3-new");
    items = service.list("actor-a", "default");
    assert(items.size() == 1);
    assert(items[0].recording.recordingId == "r2");
    assert(repository.findForActorBackend("actor-a", "default").size() == 1);

    // Explicit clear removes only the scoped current state.
    assert(service.clear("actor-a", "default", "r2", "op-clear"));
    assert(service.list("actor-a", "default").empty());
    assert(service.list("actor-a", "other").size() == 1);

    // Existing pre-migration rows have no native identity evidence. They must
    // be discarded instead of binding a reused numeric ID to today's Recording.
    Database legacyDatabase;
    assert(legacyDatabase.open(":memory:"));
    assert(legacyDatabase.execute(
        "CREATE TABLE continue_watching_state("
        "actor_id TEXT NOT NULL, backend_id TEXT NOT NULL, recording_id TEXT NOT NULL, "
        "position_seconds INTEGER NOT NULL, last_activity_at TEXT NOT NULL, "
        "last_operation_id TEXT NOT NULL, PRIMARY KEY(actor_id, backend_id, recording_id));"));
    assert(legacyDatabase.execute(
        "INSERT INTO continue_watching_state VALUES("
        "'legacy','default','r2',33,'2026-09-04T21:45:02.580Z','legacy-op');"));
    ContinueWatchingRepository legacyRepository(legacyDatabase);
    assert(legacyRepository.ensureSchema());
    ContinueWatchingService legacyService(legacyRepository, resolve, resolveNative);
    assert(legacyService.list("legacy", "default").empty());
    assert(legacyRepository.findForActorBackend("legacy", "default").empty());

    // The bundled Browser and an explicitly linked Device now share this
    // same underlying Human Actor key, CAS fence and persistent revision.
    // No second resume store or implicit Device->Human identity translation.
    const auto browserCommit=service.recordProgressConditional(
        "account-owner", "default", "r2", 125, true,
        "browser-confirmed", 0);
    assert(browserCommit.status==ContinueWatchingMutationStatus::applied);
    assert(browserCommit.revision==1);
    const auto deviceRead=repository.findForActorBackend(
        "account-owner", "default");
    assert(deviceRead.size()==1 && deviceRead[0].positionSeconds==125);
    assert(deviceRead[0].revision==1);
    const auto tvCommit=repository.updateConditional(
        "account-owner", "default", "r2", "/recordings/r2.rec",
        500, "device-confirmed", 1);
    assert(tvCommit.status==ContinueWatchingMutationStatus::applied);
    assert(tvCommit.revision==2);
    assert(service.recordProgressConditional(
        "account-owner", "default", "r2", 160, true,
        "browser-delayed", 1).status==
        ContinueWatchingMutationStatus::conflict);
    auto combined=service.list("account-owner","default");
    assert(combined.size()==1);
    assert(combined[0].resumePositionSeconds==500);
    assert(combined[0].revision==2);
    const auto cleared=service.clearConditional(
        "account-owner","default","r2","browser-restart",2);
    assert(cleared.status==ContinueWatchingMutationStatus::applied);
    assert(cleared.revision==3);
    assert(service.list("account-owner","default").empty());
    assert(repository.updateConditional(
        "account-owner","default","r2","/recordings/r2.rec",
        520,"late-tv",2).status==ContinueWatchingMutationStatus::conflict);

    // Public-v1 optimistic updates: delayed concurrent sessions may not
    // overwrite newer acknowledged progress or resurrect a reset position.
    const auto first = repository.updateConditional(
        "device-1", "default", "r2", "/recordings/r2.rec", 120, "cas-a", 0);
    assert(first.status == ContinueWatchingMutationStatus::applied);
    assert(first.revision == 1);
    const auto duplicate = repository.updateConditional(
        "device-1", "default", "r2", "/recordings/r2.rec", 120, "cas-a", 0);
    assert(duplicate.status == ContinueWatchingMutationStatus::replayed);
    assert(duplicate.revision == 1);
    const auto changedReplay = repository.updateConditional(
        "device-1", "default", "r2", "/recordings/r2.rec", 333, "cas-a", 0);
    assert(changedReplay.status == ContinueWatchingMutationStatus::conflict);
    const auto next = repository.updateConditional(
        "device-1", "default", "r2", "/recordings/r2.rec", 220, "cas-b", 1);
    assert(next.status == ContinueWatchingMutationStatus::applied);
    assert(next.revision == 2);
    const auto delayed = repository.updateConditional(
        "device-1", "default", "r2", "/recordings/r2.rec", 130, "cas-delayed", 1);
    assert(delayed.status == ContinueWatchingMutationStatus::conflict);
    auto deviceItems = service.list("device-1", "default");
    assert(deviceItems.size() == 1 && deviceItems[0].resumePositionSeconds == 220);
    const auto reset = repository.updateConditional(
        "device-1", "default", "r2", "/recordings/r2.rec", 0, "cas-clear", 2);
    assert(reset.status == ContinueWatchingMutationStatus::applied);
    assert(reset.revision == 3);
    assert(service.list("device-1", "default").empty());
    assert(repository.updateConditional(
        "device-1", "default", "r2", "/recordings/r2.rec", 160, "cas-stale", 2
    ).status == ContinueWatchingMutationStatus::conflict);
    // An actual user-initiated seek backwards is permitted with a fresh revision.
    assert(repository.updateConditional(
        "device-1", "default", "r2", "/recordings/r2.rec", 40, "cas-seek", 3
    ).status == ContinueWatchingMutationStatus::applied);
    assert(service.list("device-1", "default")[0].resumePositionSeconds == 40);
    // Same Recording is isolated by actor and backend.
    assert(service.list("actor-a", "other").size() == 1);
    assert(service.list("device-2", "default").empty());
    // Re-opening the repository against the same durable DB retains the revision.
    ContinueWatchingRepository afterRestart(database);
    assert(afterRestart.ensureSchema());
    const auto statesAfterRestart = afterRestart.findForActorBackend("device-1", "default");
    assert(statesAfterRestart.size() == 1);
    assert(statesAfterRestart[0].positionSeconds == 40);
    assert(statesAfterRestart[0].revision == 4);

    // A safe public Recording index renumber reuses its resolved native
    // recording identity and retains the *same* revision fence.
    const auto rebound = afterRestart.updateConditional(
        "device-1", "default", "r2-renumbered", "/recordings/r2.rec",
        55, "cas-renumber", 4);
    assert(rebound.status == ContinueWatchingMutationStatus::applied);
    assert(rebound.revision == 5);
    const auto reboundStates = afterRestart.findForActorBackend("device-1", "default");
    assert(reboundStates.size() == 1);
    assert(reboundStates[0].recordingId == "r2-renumbered");
    assert(reboundStates[0].positionSeconds == 55);
    assert(reboundStates[0].revision == 5);
    assert(afterRestart.updateConditional(
        "device-1", "default", "r2-renumbered", "/recordings/r2.rec",
        500, "cas-stale-before-renumber", 4
    ).status == ContinueWatchingMutationStatus::conflict);
    // The same internal identifier must not silently rebind to a different
    // native Recording, even with the expected revision.
    assert(afterRestart.updateConditional(
        "device-1", "default", "r2-renumbered", "/other/recording.rec",
        300, "cas-wrong-native", 5
    ).status == ContinueWatchingMutationStatus::conflict);

    // Exact reads must preserve the native rebind, actor/backend isolation,
    // revision ordering and zero-position CAS tombstones.
    assert(afterRestart.updateConditional("device-1", "default",
        "unrelated", "/recordings/unrelated.rec", 77, "unrelated", 0
    ).status == ContinueWatchingMutationStatus::applied);
    assert(afterRestart.updateConditional("other-device", "default",
        "r2", "/recordings/r2.rec", 100, "other-actor", 0
    ).status == ContinueWatchingMutationStatus::applied);
    assert(afterRestart.updateConditional("device-1", "other",
        "r2", "/recordings/r2.rec", 101, "other-backend", 0
    ).status == ContinueWatchingMutationStatus::applied);
    const auto exact = afterRestart.findForActorBackendNative(
        "device-1", "default", "/recordings/r2.rec");
    assert(exact.size() == 1 && exact[0].recordingId == "r2-renumbered");
    assert(exact[0].revision == 5 && exact[0].positionSeconds == 55);
    assert(afterRestart.findForActorBackend("device-1", "default").size() == 2);
    assert(afterRestart.findForActorBackendNative(
        "device-1", "default", "").empty());
    assert(afterRestart.findForActorBackendNative(
        "missing", "default", "/recordings/r2.rec").empty());
    assert(afterRestart.findForActorBackendNative(
        "device-1", "missing", "/recordings/r2.rec").empty());
    assert(afterRestart.updateConditional("device-1", "default",
        "r2-renumbered", "/recordings/r2.rec", 0, "exact-reset", 5
    ).status == ContinueWatchingMutationStatus::applied);
    const auto tombstone = afterRestart.findForActorBackendNative(
        "device-1", "default", "/recordings/r2.rec");
    assert(tombstone.size() == 1 && tombstone[0].positionSeconds == 0);
    assert(tombstone[0].revision == 6);

    return 0;
}
