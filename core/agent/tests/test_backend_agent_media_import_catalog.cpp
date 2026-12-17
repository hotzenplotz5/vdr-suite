#include "BackendAgentMediaImportCatalog.h"
#include "Database.h"
#include <unistd.h>
#include <cstdlib>
#include <cassert>
#include <string>
#include <vector>
int main()
{
    BackendAgentMediaImportCatalog catalog;
    std::string observedAccess;
    catalog.localAccessKey = [&](const std::string& backend) {
        return backend == "backend" ? observedAccess : std::string{};
    };
    catalog.observeLocalAccess("remote");
    assert(catalog.takeChangedSourceBackends().empty());
    observedAccess = "read-only";
    catalog.observeLocalAccess("backend");
    assert(catalog.takeChangedSourceBackends() == std::vector<std::string>{"backend"});
    catalog.observeLocalAccess("backend");
    assert(catalog.takeChangedSourceBackends().empty());
    observedAccess = "writable";
    catalog.observeLocalAccess("backend");
    assert(catalog.takeChangedSourceBackends() == std::vector<std::string>{"backend"});
    observedAccess.clear();
    catalog.observeLocalAccess("backend");
    assert(catalog.takeChangedSourceBackends() == std::vector<std::string>{"backend"});
    RequestSecurityContext actor;
    actor.authenticationState = AuthenticationState::Authenticated;
    actor.actor = {"actor-agent", ActorType::Agent, "Agent", true};
    BackendAgentRecord live;
    live.backendId = "backend";
    live.agentId = "agent";
    live.actorId = "actor-agent";
    live.agentInstanceId = "instance";
    live.backendGeneration = 7;
    live.leaseExpiresAt = 300;
    std::vector<std::string> items;
    assert(!catalog.list(live, "backend", 100, items));
    const std::string approvedSha(64, 'a');
    assert(catalog.publish(actor, live, "backend", "instance", 7,
        {"source_00000000002", "source_00000000001"}, 100,
        "manual", "0.1.0", approvedSha));
    assert(catalog.list(live, "backend", 100, items));
    assert(items == (std::vector<std::string>{"source_00000000001",
                                             "source_00000000002"}));
    // Initial observation -> one invalidation. Unchanged Agent heartbeat
    // -> none. Adding/removing a source -> exactly one backend hint.
    assert(catalog.takeChangedSourceBackends() ==
        (std::vector<std::string>{"backend"}));
    assert(catalog.takeChangedSourceBackends().empty());
    assert(catalog.publish(actor, live, "backend", "instance", 7,
        {"source_00000000001", "source_00000000002"}, 101,
        "manual", "0.1.0", approvedSha));
    assert(catalog.takeChangedSourceBackends().empty());
    assert(catalog.publish(actor, live, "backend", "instance", 7,
        {"source_00000000001", "source_00000000002",
         "source_00000000003"}, 102, "manual", "0.1.0", approvedSha));
    assert(catalog.publish(actor, live, "backend", "instance", 7,
        {"source_00000000001", "source_00000000002"}, 103,
        "manual", "0.1.0", approvedSha));
    assert(catalog.takeChangedSourceBackends() ==
        (std::vector<std::string>{"backend"}));
    assert(catalog.takeChangedSourceBackends().empty());
    // Advisory names follow their IDs even when Agent order is reversed.
    // An invalid label must not poison the previous good observation.
    std::vector<std::string> labels;
    assert(!catalog.publish(actor, live, "backend", "instance", 7,
        {"source_00000000002", "source_00000000001"}, 100,
        "manual", "0.1.0", approvedSha, {"wrong/count"}));
    assert(!catalog.publish(actor, live, "backend", "instance", 7,
        {"source_00000000002", "source_00000000001"}, 100,
        "manual", "0.1.0", approvedSha, {"Only one"}));
    assert(catalog.publish(actor, live, "backend", "instance", 7,
        {"source_00000000002", "source_00000000001"}, 100,
        "manual", "0.1.0", approvedSha, {"Zweiter Film", "Erster Film"}));
    assert(catalog.list(live, "backend", 100, items, labels));
    assert(items == (std::vector<std::string>{"source_00000000001",
                                             "source_00000000002"}));
    assert(labels == (std::vector<std::string>{"Erster Film", "Zweiter Film"}));
    // UX3: advisory root-relative folders follow sorted source IDs, never
    // act as source authority, and invalid paths keep the old observation.
    std::vector<std::string> folders;
    assert(catalog.publish(actor, live, "backend", "instance", 7,
        {"source_00000000002", "source_00000000001"}, 100,
        "manual", "0.1.0", approvedSha,
        {"Zweiter Film", "Erster Film"}, false,
        {"Serien/Andor", ""}));
    assert(catalog.list(live, "backend", 100, items, labels,
                        nullptr, &folders));
    assert(folders == (std::vector<std::string>{"", "Serien/Andor"}));
    assert(!catalog.publish(actor, live, "backend", "instance", 7,
        {"source_00000000002", "source_00000000001"}, 100,
        "manual", "0.1.0", approvedSha,
        {"Zweiter Film", "Erster Film"}, false,
        {"../outside", ""}));
    assert(!catalog.publish(actor, live, "backend", "instance", 7,
        {"source_00000000002", "source_00000000001"}, 100,
        "manual", "0.1.0", approvedSha,
        {"Zweiter Film", "Erster Film"}, false,
        {"/etc", ""}));
    assert(catalog.list(live, "backend", 100, items, labels,
                        nullptr, &folders));
    assert(folders == (std::vector<std::string>{"", "Serien/Andor"}));
    // Backend-scoped Agent observation can carry more than the old 32
    // sources while retaining the 100-film maximum.
    std::vector<std::string> bulkIds, bulkLabels;
    for (int i = 0; i < 70; ++i) {
        bulkIds.push_back("source_" + std::to_string(10000000000ULL + i));
        bulkLabels.push_back("Bulk Film " + std::to_string(i));
    }
    assert(catalog.publish(actor, live, "backend", "instance", 7,
        bulkIds, 100, "manual", "0.1.0", approvedSha, bulkLabels));
    assert(catalog.list(live, "backend", 100, items, labels));
    assert(items.size() == 70 && labels.size() == 70);
    assert(items.back() == bulkIds.back());
    bool partial = false;
    assert(catalog.list(live, "backend", 100, items, labels, &partial));
    assert(partial); // conservative default for older Agent observations
    assert(catalog.publish(actor, live, "backend", "instance", 7,
        std::vector<std::string>(bulkIds.begin(), bulkIds.end()), 100,
        "manual", "0.1.0", approvedSha, bulkLabels, false));
    assert(catalog.list(live, "backend", 100, items, labels, &partial));
    assert(!partial && items.size() == 70);
    std::vector<std::string> exact100 = bulkIds;
    for (int i = 70; i < 100; ++i)
        exact100.push_back("source_" + std::to_string(10000000000ULL + i));
    assert(catalog.publish(actor, live, "backend", "instance", 7,
        exact100, 100, "manual", "0.1.0", approvedSha));
    assert(catalog.list(live, "backend", 100, items) && items.size() == 100);
    bulkIds.resize(101, "source_oversized_0000000001");
    assert(!catalog.publish(actor, live, "backend", "instance", 7,
        bulkIds, 100, "manual", "0.1.0", approvedSha));
    assert(catalog.list(live, "backend", 100, items) && items.size() == 100);
    // A successful scanned source survives destruction/recreation of the
    // backend Catalog: it is stored in the existing SQLite database.
    {
        char databaseFile[] = "/tmp/vdr-suite-media-preview-XXXXXX";
        const int temporary = ::mkstemp(databaseFile);
        assert(temporary >= 0);
        ::close(temporary);
        Database database;
        assert(database.open(databaseFile));
        BackendAgentRecord persistentLive = live;
        persistentLive.leaseExpiresAt = 6000;
        const std::string key = "scan_0123456789abcdef0123456789abcdef";
        const std::string changed = "scan_0123456789abcdef0123456789abcdee";
        const auto publish = [&](BackendAgentMediaImportCatalog& owner,
                                 const std::string& source, std::int64_t now) {
            return owner.publish(actor, persistentLive, "backend", "instance", 7,
                {source}, now, "manual", "0.1.0", approvedSha,
                {"Film"}, false);
        };
        {
            BackendAgentMediaImportCatalog first(database);
            assert(publish(first, key, 100));
            assert(first.nextPreviewRequest(persistentLive, "backend", 100) == key);
            BackendAgentMediaImportCatalog::Preview verified{
                key, "ready", "Film", "Fantasy/Film", "hevc",
                2500000000ULL, 9000000000ULL, 5000000000ULL, false, {}, {}, {}, {}, {}, 0, {}, {}
            };
            verified.nfoPlot = "Film mit vollstaendigem VDR-Import";
            verified.durationSeconds = 6060;
            assert(first.acceptPreview(persistentLive, "backend", 100, verified));
        }
        // Simulate a full daemon shutdown and reopening the on-disk database.
        database.close();
        assert(database.open(databaseFile));
        {
            BackendAgentMediaImportCatalog reopened(database);
            assert(publish(reopened, key, 4000));
            assert(reopened.nextPreviewRequest(persistentLive, "backend", 4000).empty());
            BackendAgentMediaImportCatalog::Preview recovered;
            assert(reopened.requestPreview(persistentLive, "backend", 4000,
                key, recovered) == BackendAgentMediaImportCatalog::PreviewState::ready);
            assert(recovered.sourceId == key && recovered.videoCodec == "hevc" &&
                recovered.nfoPlot == "Film mit vollstaendigem VDR-Import" &&
                recovered.durationSeconds == 6060);
            // The next selection refreshes capacity/metadata through the
            // Agent but must reuse the known codec/duration for this ID.
            BackendAgentMediaImportCatalog::Preview updated = recovered;
            updated.availableBytes = 4000000000ULL;
            updated.nfoPlot = "NFO aktualisiert";
            assert(reopened.requestPreview(persistentLive, "backend", 4000,
                key, recovered, true) ==
                BackendAgentMediaImportCatalog::PreviewState::pending);
            // A new browser tab may read the previously completed inspection
            // even while the Agent is refreshing NFO/capacity for that source.
            // Ordinary polling still waits for the new Agent observation.
            assert(reopened.requestPreview(persistentLive, "backend", 4000,
                key, recovered, false, true) ==
                BackendAgentMediaImportCatalog::PreviewState::ready);
            assert(recovered.videoCodec == "hevc" &&
                   recovered.availableBytes == 9000000000ULL);
            assert(reopened.nextPreviewRequest(persistentLive, "backend", 4000)
                == key);
            std::string codecHint;
            std::uint64_t durationHint = 0;
            assert(reopened.cachedTechnical("backend", key, codecHint,
                durationHint));
            assert(codecHint == "hevc" && durationHint == 6060);
            assert(reopened.requestPreview(persistentLive, "backend", 4000,
                key, recovered) ==
                BackendAgentMediaImportCatalog::PreviewState::pending);
            assert(reopened.acceptPreview(persistentLive, "backend", 4000,
                updated));
            assert(reopened.requestPreview(persistentLive, "backend", 4000,
                key, recovered) ==
                BackendAgentMediaImportCatalog::PreviewState::ready);
            assert(recovered.availableBytes == 4000000000ULL &&
                recovered.nfoPlot == "NFO aktualisiert" &&
                recovered.videoCodec == "hevc" &&
                recovered.durationSeconds == 6060);
            assert(publish(reopened, changed, 4001));
            assert(reopened.requestPreview(persistentLive, "backend", 4001,
                key, recovered) == BackendAgentMediaImportCatalog::PreviewState::denied);
            assert(reopened.nextPreviewRequest(persistentLive, "backend", 4001) ==
                changed);
        }
        // A confirmed VDR recording retires its technical preview. When the
        // source is later presented again, it must be inspected afresh.
        {
            BackendAgentMediaImportCatalog first(database);
            assert(publish(first, key, 4100));
            assert(first.nextPreviewRequest(persistentLive, "backend", 4100) == key);
            BackendAgentMediaImportCatalog::Preview verified{
                key, "ready", "Film", "Fantasy/Film", "hevc",
                2500000000ULL, 9000000000ULL, 5000000000ULL, false,
                {}, {}, {}, {}, {}, 0, {}, {}
            };
            assert(first.acceptPreview(persistentLive, "backend", 4100, verified));
            assert(first.publish(actor, persistentLive, "backend", "instance", 7,
                {key}, 4101, "manual", "0.1.0", approvedSha,
                {"Film"}, false, {}, {"recording_present"}));
            assert(first.nextPreviewRequest(persistentLive, "backend", 4101).empty());
        }
        {
            BackendAgentMediaImportCatalog afterImport(database);
            assert(publish(afterImport, key, 4102));
            assert(afterImport.nextPreviewRequest(persistentLive, "backend", 4102)
                == key);
            BackendAgentMediaImportCatalog::Preview verified{
                key, "ready", "Film", "Fantasy/Film", "h264",
                1000, 9000, 2000, false, {}, {}, {}, {}, {}, 0, {}, {}
            };
            assert(afterImport.acceptPreview(persistentLive, "backend", 4102,
                verified));
            // Partial scans must not erase a checked film that was merely
            // omitted by the 100-source inventory limit.
            assert(afterImport.publish(actor, persistentLive,
                "backend", "instance", 7, {changed}, 4103,
                "manual", "0.1.0", approvedSha, {"Other"}, true));
        }
        {
            BackendAgentMediaImportCatalog partial(database);
            assert(publish(partial, key, 4104));
            assert(partial.nextPreviewRequest(persistentLive, "backend", 4104).empty());
            // A full successful scan that no longer contains the file removes
            // its stored record, even if the source was never imported.
            assert(partial.publish(actor, persistentLive, "backend", "instance", 7,
                {}, 4105, "manual", "0.1.0", approvedSha, {}, false));
        }
        {
            BackendAgentMediaImportCatalog absent(database);
            assert(publish(absent, key, 4106));
            assert(absent.nextPreviewRequest(persistentLive, "backend", 4106) == key);
        }
        // Do not persist arbitrary, manually configured IDs whose tokens
        // cannot prove the original file's size/mtime/inode identity.
        {
            const std::string manualId = "source_0123456789abcdef";
            BackendAgentMediaImportCatalog first(database);
            assert(publish(first, manualId, 4002));
            assert(first.nextPreviewRequest(persistentLive, "backend", 4002) ==
                manualId);
            BackendAgentMediaImportCatalog::Preview verified{
                manualId, "ready", "Film", "Fantasy/Film", "h264",
                1000, 9000, 2000, false, {}, {}, {}, {}, {}, 0, {}, {}
            };
            assert(first.acceptPreview(persistentLive, "backend", 4002, verified));
            BackendAgentMediaImportCatalog reopened(database);
            assert(publish(reopened, manualId, 4003));
            assert(reopened.nextPreviewRequest(persistentLive, "backend", 4003) ==
                manualId);
        }
        database.close();
        assert(::unlink(databaseFile) == 0);
    }
    // MT.SCAN2: verify the actual server-side queue on a fresh catalog.
    // Published Agent sources are inspected one by one even if no
    // interactive Public-v1 preview request has ever been made.
    {
        BackendAgentMediaImportCatalog idle;
        assert(idle.publish(actor, live, "backend", "instance", 7,
            {"source_00000000011", "source_00000000012",
             "source_00000000013", "source_00000000014"}, 100,
            "manual", "0.1.0", approvedSha,
            {"Film 11", "Film 12", "Film.pc_encode", "Film 14"},
            false, {"", "", "", ""},
            {"unverified", "unverified", "unverified",
             "recording_present"}));
        const auto first = idle.nextPreviewRequest(live, "backend", 100);
        assert(first == "source_00000000011");
        BackendAgentMediaImportCatalog::Preview firstReport{
            first, "ready", "Film 11", "Film 11", "h264",
            1000, 8000000000ULL, 5000000000ULL, false, {}, {}, {}, {}, {}, 0, {}, {}};
        assert(idle.takeChangedPreviewBackends().empty());
        assert(idle.takeChangedSourceBackends() == std::vector<std::string>{"backend"});
        assert(idle.acceptPreview(live, "backend", 100, firstReport));
        assert(idle.takeChangedPreviewBackends() == std::vector<std::string>{"backend"});
        assert(idle.takeChangedPreviewBackends().empty());
        assert(idle.takeChangedSourceBackends().empty());
        assert(idle.nextPreviewRequest(live, "backend", 100) ==
            "source_00000000012");
        BackendAgentMediaImportCatalog::Preview staleReport = firstReport;
        assert(!idle.acceptPreview(live, "backend", 100, staleReport));
        assert(idle.takeChangedPreviewBackends().empty());
        BackendAgentMediaImportCatalog::Preview secondReport = firstReport;
        secondReport.sourceId = "source_00000000012";
        secondReport.title = "Film 12";
        assert(idle.acceptPreview(live, "backend", 100, secondReport));
        assert(!idle.acceptPreview(live, "backend", 100, secondReport));
        assert(idle.takeChangedPreviewBackends() == std::vector<std::string>{"backend"});
        assert(idle.takeChangedPreviewBackends().empty());
        assert(idle.nextPreviewRequest(live, "backend", 100).empty());
        BackendAgentMediaImportCatalog::Preview cached;
        assert(idle.requestPreview(live, "backend", 140, first, cached) ==
            BackendAgentMediaImportCatalog::PreviewState::ready);
        assert(cached.title == "Film 11");
        // The same unchanged source remains verified after several hours;
        // new Agent inventory observations must not launch another FFprobe.
        BackendAgentMediaImportCatalog longLived;
        BackendAgentRecord extendedLease = live;
        extendedLease.leaseExpiresAt = 5000;
        assert(longLived.publish(actor, extendedLease, "backend", "instance", 7,
            {first}, 100, "manual", "0.1.0", approvedSha, {"Film 11"}));
        assert(longLived.nextPreviewRequest(extendedLease, "backend", 100) == first);
        assert(longLived.acceptPreview(extendedLease, "backend", 100, firstReport));
        assert(longLived.publish(actor, extendedLease, "backend", "instance", 7,
            {first}, 4000, "manual", "0.1.0", approvedSha, {"Film 11"}));
        assert(longLived.requestPreview(extendedLease, "backend", 4000,
            first, cached) == BackendAgentMediaImportCatalog::PreviewState::ready);
        assert(cached.videoCodec == "h264");
        assert(longLived.nextPreviewRequest(extendedLease, "backend", 4000).empty());
        // A transient failure remains visible briefly, then is
        // deliberately rechecked rather than cached forever.
        BackendAgentMediaImportCatalog retry;
        assert(retry.publish(actor, live, "backend", "instance", 7,
            {"source_00000000031"}, 100, "manual", "0.1.0",
            approvedSha, {"Retry Film"}));
        const auto retryId = retry.nextPreviewRequest(live, "backend", 100);
        assert(retryId == "source_00000000031");
        auto unavailable = firstReport;
        unavailable.sourceId = retryId;
        unavailable.status = "unavailable";
        unavailable.videoCodec.clear();
        assert(retry.acceptPreview(live, "backend", 100, unavailable));
        assert(retry.requestPreview(live, "backend", 140, retryId, cached) ==
            BackendAgentMediaImportCatalog::PreviewState::ready);
        assert(retry.publish(actor, live, "backend", "instance", 7,
            {"source_00000000031"}, 162, "manual", "0.1.0",
            approvedSha, {"Retry Film"}));
        assert(retry.requestPreview(live, "backend", 162, retryId, cached) ==
            BackendAgentMediaImportCatalog::PreviewState::pending);
        assert(retry.nextPreviewRequest(live, "backend", 162) == retryId);
        // Once the source identity changes, old results never survive.
        assert(idle.publish(actor, live, "backend", "instance", 7,
            {"source_00000000015"}, 141, "manual", "0.1.0", approvedSha,
            {"Replacement"}));
        assert(idle.nextPreviewRequest(live, "backend", 141) ==
            "source_00000000015");
        assert(idle.requestPreview(live, "backend", 141, first, cached) ==
            BackendAgentMediaImportCatalog::PreviewState::denied);
    }
    // UX4.2: only a selected, verified opaque source is requested.
    // The same Agent lease must deliver the result. No paths or operations.
    BackendAgentMediaImportCatalog::Preview observed;
    const std::string selected = exact100.front();
    assert(catalog.requestPreview(live, "backend", 100, selected, observed) ==
        BackendAgentMediaImportCatalog::PreviewState::pending);
    assert(catalog.nextPreviewRequest(live, "backend", 100) == selected);
    assert(catalog.nextPreviewRequest(live, "other-backend", 100).empty());
    // Filmwechsel while an earlier Agent FFprobe is in flight.
    const auto newer = exact100[1];
    assert(catalog.requestPreview(live, "backend", 100, newer, observed) ==
        BackendAgentMediaImportCatalog::PreviewState::pending);
    assert(catalog.nextPreviewRequest(live, "backend", 100) == newer);
    BackendAgentMediaImportCatalog::Preview stale{
        selected, "ready", "Alter Film", "Alt/Film", "h264", 1000,
        8000000000ULL, 5000000000ULL, false, {}, {}, {}, {}, {}, 0, {}, {}};
    assert(!catalog.acceptPreview(live, "backend", 100, stale));
    assert(catalog.nextPreviewRequest(live, "backend", 100) == newer);
    assert(catalog.requestPreview(live, "backend", 100, selected, observed) ==
        BackendAgentMediaImportCatalog::PreviewState::pending);
    BackendAgentMediaImportCatalog::Preview report;
    report.sourceId = selected;
    report.status = "ready";
    report.title = "Film";
    report.targetFolder = "Serien/Andor/Film";
    report.videoCodec = "h264";
    report.sourceBytes = 1000;
    report.nfoOutline = "Eine kurze NFO";
    report.nfoPlot = "Handlung & Details";
    report.nfoYear = "2024";
    report.nfoGenre = "Drama";
    report.durationSeconds = 3120;
    report.posterDataUri = "data:image/jpeg;base64,/9j/2Q==";
    report.fanartDataUri = "data:image/png;base64,iVBORw0KGgo=";
    report.availableBytes = 8000000000ULL;
    report.requiredBytes = 5000000000ULL;
    assert(!catalog.acceptPreview(live, "backend", 100,
        BackendAgentMediaImportCatalog::Preview{
          selected, "ready", "Film", "../outside", "h264", 1000, 8000000000ULL,
          5000000000ULL, false, {}, {}, {}, {}, {}, 0, {}, {}}));
    assert(!catalog.acceptPreview(live, "backend", 100,
        BackendAgentMediaImportCatalog::Preview{
          "source_00000000002", "ready", "Film", "Film", "h264",
          1000, 8000000000ULL, 5000000000ULL, false, {}, {}, {}, {}, {}, 0, {}, {}}));
    auto invalidArtwork = report;
    invalidArtwork.posterDataUri = "data:text/html;base64,PHNjcmlwdD4=";
    assert(!catalog.acceptPreview(live, "backend", 100, invalidArtwork));
    invalidArtwork = report;
    invalidArtwork.fanartDataUri = "data:image/png;base64,%%%";
    assert(!catalog.acceptPreview(live, "backend", 100, invalidArtwork));
    assert(catalog.acceptPreview(live, "backend", 100, report));
    // Completion immediately advances the idle heartbeat to the next
    // uninspected source without an open browser or an import request.
    const auto nextIdle = catalog.nextPreviewRequest(live, "backend", 100);
    assert(!nextIdle.empty() && nextIdle != selected);
    assert(catalog.requestPreview(live, "backend", 100, selected, observed) ==
        BackendAgentMediaImportCatalog::PreviewState::ready);
    assert(observed.targetFolder == "Serien/Andor/Film" &&
           observed.videoCodec == "h264" && observed.sourceBytes == 1000);
    assert(observed.posterDataUri == "data:image/jpeg;base64,/9j/2Q==" &&
           observed.fanartDataUri == "data:image/png;base64,iVBORw0KGgo=");
    assert(observed.nfoPlot == "Handlung & Details" &&
           observed.nfoYear == "2024" && observed.nfoGenre == "Drama" &&
           observed.durationSeconds == 3120);
    auto invalidYear = report;
    invalidYear.nfoYear = "20xx";
    assert(!catalog.acceptPreview(live, "backend", 100, invalidYear));
    assert(catalog.requestPreview(
        live, "backend", 100, "source_no_such_123456", observed) ==
        BackendAgentMediaImportCatalog::PreviewState::denied);
    // A user coming back later receives the same inspected source without
    // kicking off another FFprobe. Actual mutations still recheck identity.
    assert(catalog.requestPreview(live, "backend", 135, selected, observed) ==
        BackendAgentMediaImportCatalog::PreviewState::ready);
    assert(observed.videoCodec == "h264");
    // The same pending request cannot outlive the authenticated Agent lease.
    live.leaseExpiresAt = 135;
    assert(catalog.requestPreview(live, "backend", 136, selected, observed) ==
        BackendAgentMediaImportCatalog::PreviewState::denied);
    assert(catalog.nextPreviewRequest(live, "backend", 136).empty());
    assert(!catalog.acceptPreview(live, "backend", 136, report));
    live.leaseExpiresAt = 300;
    // A manual choice displaces the background candidate immediately.
    const auto prioritySource = exact100[3];
    assert(catalog.requestPreview(live, "backend", 137, prioritySource, observed) ==
        BackendAgentMediaImportCatalog::PreviewState::pending);
    assert(catalog.nextPreviewRequest(live, "backend", 137) == prioritySource);
    report.sourceId = prioritySource;
    report.status = "insufficient";
    report.videoCodec = "vp9";
    report.videoReencodeRequired = true;
    assert(catalog.acceptPreview(live, "backend", 138, report));
    assert(catalog.requestPreview(live, "backend", 138, prioritySource, observed) ==
        BackendAgentMediaImportCatalog::PreviewState::ready);
    assert(observed.status == "insufficient" && observed.videoCodec == "vp9" &&
           observed.videoReencodeRequired);
    // A confirmed VDR recording can be classified without probing the
    // original codec. Core/Agent still validates the marker before execution.
    assert(catalog.requestPreview(live, "backend", 139, newer, observed) ==
        BackendAgentMediaImportCatalog::PreviewState::pending);
    const BackendAgentMediaImportCatalog::Preview duplicate{
        newer, "duplicate", "Film", "Serien/Andor/Film", "",
        1000, 0, 0, false, {}, {}, {}, {}, {}, 0, {}, {}};
    assert(catalog.acceptPreview(live, "backend", 139, duplicate));
    assert(catalog.requestPreview(live, "backend", 139, newer, observed) ==
        BackendAgentMediaImportCatalog::PreviewState::ready);
    assert(observed.status == "duplicate" && observed.videoCodec.empty());
    const auto diagnosticSource = exact100[2];
    assert(catalog.requestPreview(live, "backend", 140, diagnosticSource, observed) ==
        BackendAgentMediaImportCatalog::PreviewState::pending);
    auto unavailable = report;
    unavailable.sourceId = diagnosticSource;
    unavailable.status = "unavailable";
    unavailable.videoCodec.clear();
    unavailable.failureCode = "ffprobe_failed";
    assert(catalog.takeChangedPreviewBackends() == std::vector<std::string>{"backend"});
    assert(catalog.acceptPreview(live, "backend", 140, unavailable));
    assert(catalog.takeChangedPreviewBackends() == std::vector<std::string>{"backend"});
    assert(catalog.takeChangedPreviewBackends().empty());
    assert(catalog.requestPreview(live, "backend", 140, diagnosticSource, observed) ==
        BackendAgentMediaImportCatalog::PreviewState::ready);
    assert(observed.status == "unavailable" &&
           observed.failureCode == "ffprobe_failed");
    std::string origin, version, sha256;
    assert(catalog.observedInstallation(
        live, "backend", 100, origin, version, sha256));
    assert(origin == "manual" && version == "0.1.0" && sha256 == approvedSha);
    using namespace vdrsuite::addons;
    RootApprovalResult coreApproval{
        RootApprovalStatus::approved, InstallOrigin::manual, "0.1.0", approvedSha};
    assert(catalog.matchesIndependentCoreApproval(
        live, "backend", 100, coreApproval));
    coreApproval.status = RootApprovalStatus::revoked;
    assert(!catalog.matchesIndependentCoreApproval(
        live, "backend", 100, coreApproval));
    coreApproval.status = RootApprovalStatus::approved;
    coreApproval.sha256 = std::string(64, 'b');
    assert(!catalog.matchesIndependentCoreApproval(
        live, "backend", 100, coreApproval));
    coreApproval.sha256 = approvedSha;
    coreApproval.origin = InstallOrigin::debian;
    assert(!catalog.matchesIndependentCoreApproval(
        live, "backend", 100, coreApproval));
    {
        BackendAgentMediaImportCatalog packageCatalog;
        assert(packageCatalog.publish(actor, live, "backend", "instance", 7,
            {exact100.front()}, 100, "package", "0.1.0", approvedSha));
        RootApprovalResult packageApproval{
            RootApprovalStatus::approved, InstallOrigin::package, "0.1.0", approvedSha};
        assert(packageCatalog.matchesIndependentCoreApproval(live, "backend", 100, packageApproval));
        packageApproval.sha256 = std::string(64, 'b');
        assert(!packageCatalog.matchesIndependentCoreApproval(live, "backend", 100, packageApproval));
    }
    coreApproval.origin = InstallOrigin::manual;
    coreApproval.version = "0.2.0";
    assert(!catalog.matchesIndependentCoreApproval(
        live, "backend", 100, coreApproval));
    coreApproval.version = "0.1.0";
    assert(!catalog.matchesIndependentCoreApproval(
        live, "other-backend", 100, coreApproval));
    assert(!catalog.matchesIndependentCoreApproval(
        live, "backend", 191, coreApproval));
    assert(!catalog.observedInstallation(
        live, "backend", 191, origin, version, sha256));
    assert(!catalog.publish(actor, live, "backend", "instance", 7,
        {}, 120, "manual", "0.1.0", "invalid-sha256"));
    assert(!catalog.publish(actor, live, "backend", "instance", 7,
        {}, 120, "other", "0.1.0", approvedSha));
    assert(!catalog.list(live, "backend", 191, items));
    assert(items.empty());
    // Failure is not a successful empty scan: retain display-only data and
    // withdraw installation and preview evidence until recovery.
    {
        BackendAgentMediaImportCatalog failed;
        assert(failed.publish(actor, live, "backend", "instance", 7,
            {exact100.front()}, 100, "manual", "0.1.0", approvedSha, {"Film"}, false));
        assert(failed.publish(actor, live, "backend", "instance", 7,
            {}, 101, {}, {}, {}, {}, true, {}, {}, "handler_unavailable"));
        assert(!failed.list(live, "backend", 101, items));
        std::string scanError;
        assert(failed.listLastObserved("backend", items, labels, nullptr,
            nullptr, nullptr, &scanError));
        assert(items.size() == 1 && scanError == "handler_unavailable");
        assert(!failed.observedInstallation(live, "backend", 101, origin, version, sha256));
        assert(failed.publish(actor, live, "backend", "instance", 7,
            {}, 101, {}, {}, {}, {}, true, {}, {}, "import_lock_unavailable"));
        assert(failed.listLastObserved("backend", items, labels, nullptr,
            nullptr, nullptr, &scanError));
        assert(scanError == "import_lock_unavailable");
        assert(!failed.observedInstallation(live, "backend", 101, origin, version, sha256));
        assert(failed.publish(actor, live, "backend", "instance", 7,
            {}, 101, "manual", "0.1.0", approvedSha, {}, true, {}, {}, "source_unavailable"));
        assert(failed.observedInstallation(live, "backend", 101, origin, version, sha256));
        assert(!failed.list(live, "backend", 101, items));
        assert(failed.publish(actor, live, "backend", "instance", 7,
            {}, 101, "manual", "0.1.0", approvedSha, {}, true, {}, {}, "overlapping_roots"));
        assert(failed.listLastObserved("backend", items, labels, nullptr,
            nullptr, nullptr, &scanError));
        assert(scanError == "overlapping_roots");
        for (const char* reason : {"source_access_denied", "source_root_missing",
                                   "target_access_denied", "target_root_missing"}) {
            assert(failed.publish(actor, live, "backend", "instance", 7,
                {}, 101, "manual", "0.1.0", approvedSha, {}, true, {}, {}, reason));
            assert(failed.listLastObserved("backend", items, labels, nullptr,
                nullptr, nullptr, &scanError));
            assert(scanError == reason && items.size() == 1);
            assert(failed.observedInstallation(live, "backend", 101, origin, version, sha256));
        }
        assert(!failed.list(live, "backend", 101, items));
        assert(failed.requestPreview(live, "backend", 101, exact100.front(), observed)
            == BackendAgentMediaImportCatalog::PreviewState::denied);
        assert(failed.publish(actor, live, "backend", "instance", 7,
            {}, 102, "manual", "0.1.0", approvedSha, {}, false));
        assert(failed.list(live, "backend", 102, items) && items.empty());
    }
    // An expired observation still supplies the browser's last known
    // directory, while new previews/imports remain lease-bound.
    assert(catalog.listLastObserved("backend", items, labels));
    assert(items.size() == 100);
    assert(catalog.requestPreview(live, "backend", 191,
        exact100.front(), observed) == BackendAgentMediaImportCatalog::PreviewState::denied);
    assert(!catalog.listLastObserved("unknown-backend", items, labels));
    assert(!catalog.publish(actor, live, "backend", "instance", 7,
        {"source_00000000001", "source_00000000001"}, 120));
    assert(!catalog.publish(actor, live, "backend", "instance", 7,
        {"/etc/passwd"}, 120));
    actor.actor.actorId = "spoofed";
    assert(!catalog.publish(actor, live, "backend", "instance", 7,
        {"source_00000000001"}, 120));
    actor.actor.actorId = "actor-agent";
    live.agentInstanceId = "restarted";
    assert(!catalog.list(live, "backend", 140, items));
    assert(!catalog.matchesIndependentCoreApproval(
        live, "backend", 140, coreApproval));
    assert(catalog.publish(actor, live, "backend", "restarted", 7,
        {"source_00000000003"}, 140));
    live.backendGeneration = 8;
    assert(!catalog.list(live, "backend", 145, items));
    assert(!catalog.matchesIndependentCoreApproval(
        live, "backend", 145, coreApproval));
    assert(!catalog.publish(actor, live, "backend", "restarted", 7,
        {"source_00000000003"}, 145));
    assert(catalog.publish(actor, live, "backend", "restarted", 8,
        {}, 145));
    assert(catalog.list(live, "backend", 145, items) && items.empty());
    live.revoked = true;
    assert(!catalog.list(live, "backend", 147, items));
    live.revoked = false;
    live.leaseExpiresAt = 146;
    assert(!catalog.list(live, "backend", 147, items));
    return 0;
}
