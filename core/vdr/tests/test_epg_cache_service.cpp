#include "Database.h"
#include "EpgArtworkEnrichmentService.h"
#include "EpgCacheService.h"
#include "EpgMetadataMaterializationQueue.h"
#include "SearchTimerPreviewEpgCache.h"
#include "IVdrAdapter.h"
#include "VdrService.h"

#include <cassert>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <string>
#include <stdexcept>
#include <vector>

class MockEventAdapter : public IVdrAdapter
{
public:
    mutable int unboundedEventCalls = 0;
    mutable int boundedEventCalls = 0;
    mutable VdrEventQuery lastQuery;

    std::vector<VdrEvent> events;
    bool failRefresh = false;

    VdrStatus getStatus() const override
    {
        return VdrStatus{};
    }

    std::vector<VdrEvent> getEvents() const override
    {
        ++unboundedEventCalls;
        return events;
    }

    std::vector<VdrEvent> getEvents(
        const VdrEventQuery& query) const override
    {
        ++boundedEventCalls;
        lastQuery = query;
        return events;
    }

    std::vector<VdrEvent> getEventsForRefresh(const VdrEventQuery& query) const override
    {
        if (failRefresh) throw std::runtime_error("fixture provider unavailable");
        return getEvents(query);
    }

    std::vector<VdrChannel> getChannels() const override
    {
        return {};
    }

    std::vector<VdrTimer> getTimers() const override
    {
        return {};
    }

    std::vector<VdrRecording> getRecordings() const override
    {
        return {};
    }

    VdrChangeState getChangeState() const override
    {
        assert(false && "EPG cache service test must not read change state");
        __builtin_unreachable();
    }
};

static VdrEvent make_event(
    const std::string& id,
    const std::string& channelId,
    const std::string& title,
    const std::string& startTime,
    const std::string& endTime)
{
    VdrEvent event;

    event.id = id;
    event.channelId = channelId;
    event.title = title;
    event.subtitle = "subtitle-" + title;
    event.description = "description-" + title;
    event.startTime = startTime;
    event.endTime = endTime;
    event.durationSeconds = 1800;
    event.parentalRating = 0;
    event.contentDescriptors = {"cache", "test"};

    return event;
}

static void test_unbounded_refresh_is_rejected_without_fetching_events()
{
    std::remove("/tmp/vdr-suite-epg-cache-service-unbounded-test.db");

    Database database;
    assert(database.open("/tmp/vdr-suite-epg-cache-service-unbounded-test.db"));

    EpgEventRepository repository(database);
    MockEventAdapter adapter;
    adapter.events = {
        make_event("event-1", "channel-1", "Should Not Store", "0900", "1000")};

    VdrService vdrService(adapter);
    EpgCacheService service(repository, vdrService);

    VdrEventQuery query;

    const EpgCacheRefreshResult result =
        service.refreshBackendWindow("home-vdr", query);

    assert(!result.accepted);
    assert(!result.fetched);
    assert(!result.stored);
    assert(result.eventCount == 0);
    assert(adapter.unboundedEventCalls == 0);
    assert(adapter.boundedEventCalls == 0);
    assert(service.countForBackend("home-vdr") == 0);
}

static void test_bounded_refresh_fetches_and_stores_backend_scoped_events()
{
    std::remove("/tmp/vdr-suite-epg-cache-service-refresh-test.db");

    Database database;
    assert(database.open("/tmp/vdr-suite-epg-cache-service-refresh-test.db"));

    EpgEventRepository repository(database);
    MockEventAdapter adapter;
    VdrService vdrService(adapter);
    EpgCacheService service(repository, vdrService);

    VdrEventQuery query;
    query.channelId = "channel-1";
    query.from = 0;
    query.channelEventLimit = 2;

    adapter.events = {
        make_event("event-1", "channel-1", "Home Current", "0900", "1100"),
        make_event("event-2", "channel-1", "Home Next", "1200", "1300")};

    const EpgCacheRefreshResult homeResult =
        service.refreshBackendWindow("home-vdr", query);

    assert(homeResult.accepted);
    assert(homeResult.fetched);
    assert(homeResult.stored);
    assert(homeResult.eventCount == 2);
    assert(adapter.unboundedEventCalls == 0);
    assert(adapter.boundedEventCalls == 1);
    assert(adapter.lastQuery.channelId == "channel-1");
    assert(adapter.lastQuery.channelEventLimit == 2);

    adapter.events = {
        make_event("event-1", "channel-1", "Remote Current", "0900", "1100")};

    const EpgCacheRefreshResult remoteResult =
        service.refreshBackendWindow("parents-vdr", query);

    assert(remoteResult.accepted);
    assert(remoteResult.fetched);
    assert(remoteResult.stored);
    assert(remoteResult.eventCount == 1);
    assert(adapter.unboundedEventCalls == 0);
    assert(adapter.boundedEventCalls == 2);

    assert(service.countForBackend("home-vdr") == 2);
    assert(service.countForBackend("parents-vdr") == 1);

    const std::vector<VdrEvent> homeEvents =
        service.findNowNextForBackend("home-vdr", "channel-1", "1000", 5);
    const std::vector<VdrEvent> remoteEvents =
        service.findNowNextForBackend("parents-vdr", "channel-1", "1000", 5);

    assert(homeEvents.size() == 2);
    assert(homeEvents.at(0).title == "Home Current");
    assert(homeEvents.at(1).title == "Home Next");

    assert(remoteEvents.size() == 1);
    assert(remoteEvents.at(0).title == "Remote Current");
}

static void test_cache_reads_do_not_fetch_adapter_events()
{
    std::remove("/tmp/vdr-suite-epg-cache-service-read-test.db");

    Database database;
    assert(database.open("/tmp/vdr-suite-epg-cache-service-read-test.db"));

    EpgEventRepository repository(database);
    MockEventAdapter adapter;
    VdrService vdrService(adapter);
    EpgCacheService service(repository, vdrService);

    VdrEventQuery query;
    query.limit = 1;

    adapter.events = {
        make_event("event-1", "channel-1", "Cached Event", "0900", "1100")};

    const EpgCacheRefreshResult result =
        service.refreshBackendWindow("home-vdr", query);

    assert(result.accepted);
    assert(adapter.boundedEventCalls == 1);

    const std::vector<VdrEvent> cached =
        service.findWindowForBackend("home-vdr", "channel-1", "1000", "1200", 5);

    assert(cached.size() == 1);
    assert(cached.at(0).title == "Cached Event");
    assert(adapter.unboundedEventCalls == 0);
    assert(adapter.boundedEventCalls == 1);
}

static void test_dedicated_read_repository_is_used_for_cache_reads()
{
    const char* writerPath =
        "/tmp/vdr-suite-epg-cache-service-writer-test.db";
    const char* readerPath =
        "/tmp/vdr-suite-epg-cache-service-reader-test.db";

    std::remove(writerPath);
    std::remove(readerPath);

    Database writerDatabase;
    Database readerDatabase;

    assert(writerDatabase.open(writerPath));
    assert(readerDatabase.open(readerPath));

    EpgEventRepository writerRepository(writerDatabase);
    EpgEventRepository readerRepository(readerDatabase);

    assert(writerRepository.ensureSchema());
    assert(readerRepository.ensureSchema());

    assert(writerRepository.upsertEventsForBackend(
        "default",
        {make_event(
            "writer-event",
            "channel-1",
            "Writer Event",
            "0900",
            "1100")}));

    assert(readerRepository.upsertEventsForBackend(
        "default",
        {make_event(
            "reader-event",
            "channel-1",
            "Reader Event",
            "0900",
            "1100")}));

    MockEventAdapter adapter;
    VdrService vdrService(adapter);

    EpgCacheService service(
        writerRepository,
        vdrService,
        nullptr,
        &readerRepository);

    assert(service.countForBackend("default") == 1);

    const std::vector<VdrEvent> events =
        service.findNowNextForBackend(
            "default",
            "channel-1",
            "1000",
            2);

    assert(events.size() == 1);
    assert(events.at(0).id == "reader-event");
    assert(events.at(0).title == "Reader Event");

    assert(service.containsEventForBackend(
        "default",
        "channel-1",
        "reader-event"));

    assert(!service.containsEventForBackend(
        "default",
        "channel-1",
        "writer-event"));

    adapter.events = {
        make_event(
            "new-writer-event",
            "channel-2",
            "New Writer Event",
            "1000",
            "1200")};

    VdrEventQuery query;
    query.limit = 1;

    const EpgCacheRefreshResult refresh =
        service.refreshBackendWindow(
            "default",
            query);

    assert(refresh.accepted);
    assert(refresh.stored);

    assert(writerRepository.containsEventForBackend(
        "default",
        "channel-2",
        "new-writer-event"));

    assert(!readerRepository.containsEventForBackend(
        "default",
        "channel-2",
        "new-writer-event"));
}


static void test_only_count_refresh_is_rejected()
{
    VdrEventQuery query;
    query.onlyCount = true;
    query.limit = 10;

    assert(!EpgCacheService::isBoundedRefreshQuery(query));
}


static void test_authoritative_refresh_reconciles_replaced_native_ids()
{
    std::remove("/tmp/vdr-suite-epg-cache-service-authoritative-test.db");

    Database database;
    assert(database.open(
        "/tmp/vdr-suite-epg-cache-service-authoritative-test.db"));

    EpgEventRepository repository(database);
    assert(repository.ensureSchema());
    assert(repository.upsertEventsForBackend(
        "default",
        {make_event("old-id", "channel-1", "Old", "1000", "2000")}));

    VdrEvent current = make_event(
        "current-id", "channel-1", "Current", "1000", "2000");
    MockEventAdapter adapter;
    adapter.events = {current};
    VdrService vdrService(adapter);
    EpgCacheService service(repository, vdrService);

    VdrEventQuery query;
    query.from = 900;
    query.timespan = 1200;
    query.channelEventLimit = 10;

    const EpgCacheRefreshResult result =
        service.refreshBackendWindow("default", query);

    assert(result.accepted);
    assert(result.authoritative);
    assert(result.stored);
    assert(result.removedEventCount == 1);
    assert(!service.containsEventForBackend(
        "default", "channel-1", "old-id"));
    assert(service.containsEventForBackend(
        "default", "channel-1", "current-id"));
}

static void test_truncated_channel_is_not_reconciled()
{
    std::remove("/tmp/vdr-suite-epg-cache-service-truncated-test.db");

    Database database;
    assert(database.open(
        "/tmp/vdr-suite-epg-cache-service-truncated-test.db"));

    EpgEventRepository repository(database);
    assert(repository.ensureSchema());
    assert(repository.upsertEventsForBackend(
        "default",
        {make_event("old-id", "channel-1", "Old", "1000", "2000")}));

    VdrEvent current = make_event(
        "current-id", "channel-1", "Current", "1000", "2000");
    MockEventAdapter adapter;
    adapter.events = {current};
    VdrService vdrService(adapter);
    EpgCacheService service(repository, vdrService);

    VdrEventQuery query;
    query.from = 900;
    query.timespan = 1200;
    query.channelEventLimit = 1;

    const EpgCacheRefreshResult result =
        service.refreshBackendWindow("default", query);

    assert(result.accepted);
    assert(result.authoritative);
    assert(result.stored);
    assert(result.removedEventCount == 0);
    assert(service.containsEventForBackend(
        "default", "channel-1", "old-id"));
    assert(service.containsEventForBackend(
        "default", "channel-1", "current-id"));
}

static void test_warmup_reuses_authoritative_events_for_searchtimer_preview()
{
    const char* dbPath =
        "/tmp/vdr-suite-epg-cache-search-preview-integration-test.db";
    std::remove(dbPath);
    Database database;
    assert(database.open(dbPath));
    EpgEventRepository repository(database);
    MockEventAdapter adapter;
    VdrService vdrService(adapter);
    SearchTimerPreviewEpgCache preview;
    EpgCacheService service(repository, vdrService, nullptr, nullptr, &preview);

    VdrEventQuery query;
    query.from = 900;
    query.timespan = 7200;
    query.channelEventLimit = 10;

    adapter.events = {
        make_event("native-1", "channel-1", "Amerika", "1000", "2000"),
        make_event("native-2", "channel-2", "Tatort", "1100", "2100")};

    // A normal EPG refresh is not allowed to replace the SearchTimer input.
    assert(service.refreshBackendWindow("home-vdr", query).stored);
    assert(!preview.sharedEventsForBackend("home-vdr"));
    assert(adapter.boundedEventCalls == 1);

    // Startup warmup publishes the already fetched, backend-scoped payload.
    assert(service.refreshBackendWindow("home-vdr", query, true).stored);
    auto events = preview.sharedEventsForBackend("home-vdr");
    assert(events && events->size() == 2);
    assert(events->at(0).title == "Amerika");
    assert(events->at(1).channelId == "channel-2");
    assert(adapter.boundedEventCalls == 2);
    assert(adapter.unboundedEventCalls == 0);
    assert(!preview.sharedEventsForBackend("remote-vdr"));

    // Manual partial-channel refresh must not destroy a full preview.
    VdrEventQuery partial = query;
    partial.channelId = "channel-1";
    adapter.events = {
        make_event("native-3", "channel-1", "Only One", "1200", "2200")};
    assert(service.refreshBackendWindow("home-vdr", partial, true).stored);
    auto retained = preview.sharedEventsForBackend("home-vdr");
    assert(retained && retained->size() == 2);
    assert(retained->at(0).title == "Amerika");

    // The real change hint marks the preview stale until a new warmup.
    preview.markStale("home-vdr");
    assert(!preview.sharedEventsForBackend("home-vdr"));
    adapter.events = {
        make_event("native-4", "channel-1", "Fresh", "1300", "2300")};
    assert(service.refreshBackendWindow("home-vdr", query, true).stored);
    auto refreshed = preview.sharedEventsForBackend("home-vdr");
    assert(refreshed && refreshed->size() == 1);
    assert(refreshed->at(0).title == "Fresh");
    assert(events->at(0).title == "Amerika");
}

static void test_mixed_authoritative_channel_coverage()
{
    Database database;
    assert(database.open(":memory:"));
    EpgEventRepository repository(database);
    assert(repository.ensureSchema());
    assert(repository.upsertEventsForBackend("home", {
        make_event("old", "complete", "Old", "1000", "2000"),
        make_event("old", "truncated", "Old", "1000", "2000"),
        make_event("old", "empty", "Old", "1000", "2000"),
        make_event("old", "outside", "Old", "1000", "2000")}));
    assert(repository.upsertEventsForBackend("remote", {
        make_event("old", "complete", "Remote", "1000", "2000")}));

    MockEventAdapter adapter;
    adapter.events = {
        make_event("shared", "complete", "Complete", "1000", "2000"),
        make_event("shared", "truncated", "Truncated 1", "1000", "2000"),
        make_event("second", "truncated", "Truncated 2", "1000", "2000")};
    VdrService vdrService(adapter);
    EpgCacheService service(repository, vdrService);
    VdrEventQuery query;
    query.from = 900;
    query.timespan = 1200;
    query.channelEventLimit = 2;
    query.channelId = "complete,truncated,,empty,complete";
    const auto result = service.refreshBackendWindow("home", query);
    assert(result.stored && result.authoritative);
    assert(result.removedEventCount == 2);
    assert(!repository.containsEventForBackend("home", "complete", "old"));
    assert(!repository.containsEventForBackend("home", "empty", "old"));
    assert(repository.containsEventForBackend("home", "truncated", "old"));
    assert(repository.containsEventForBackend("home", "outside", "old"));
    assert(repository.containsEventForBackend("remote", "complete", "old"));
    assert(repository.containsEventForBackend("home", "complete", "shared"));
    assert(repository.containsEventForBackend("home", "truncated", "shared"));
    assert(repository.containsEventForBackend("home", "truncated", "second"));
    std::cout << "EPG_MIXED_AUTHORITATIVE_COVERAGE=PASS\n";
}

class PreviewArtworkResolver final : public IEpgArtworkResolver
{
public:
    std::vector<VdrEvent> seen;
    std::vector<std::string> backends;
    EpgArtworkResolution resolve(
        const std::string& backendId, const VdrEvent& event) override
    {
        backends.push_back(backendId);
        seen.push_back(event);
        return {};
    }
};

static void test_owned_preview_still_enqueues_artwork()
{
    Database database;
    assert(database.open(":memory:"));
    EpgEventRepository repository(database);
    EpgArtworkRepository artworkRepository(database);
    assert(repository.ensureSchema());
    assert(artworkRepository.ensureSchema());
    MockEventAdapter adapter;
    VdrService vdrService(adapter);
    SearchTimerPreviewEpgCache preview;
    PreviewArtworkResolver resolver;
    EpgArtworkEnrichmentService enrichment(artworkRepository, resolver);
    EpgCacheService service(repository, vdrService, &enrichment, nullptr, &preview);
    VdrEventQuery query;
    query.from = 900;
    query.timespan = 1200;
    query.channelEventLimit = 10;
    adapter.events = {
        make_event("first", "ch", "First", "1000", "2000"),
        make_event("second", "ch", "Second", "1100", "2000")};
    const auto full = service.refreshBackendWindow("home", query, true);
    assert(full.stored && full.artworkQueueAvailable && full.artworkQueued == 2);
    auto published = preview.sharedEventsForBackend("home");
    assert(published && published->size() == 2);
    assert(enrichment.waitUntilIdle(std::chrono::seconds(5)));
    assert(resolver.seen.size() == 2 && resolver.backends.size() == 2);
    for (std::size_t i = 0; i < resolver.seen.size(); ++i)
    {
        assert(resolver.backends[i] == "home");
        assert(resolver.seen[i].id == published->at(i).id);
        assert(resolver.seen[i].description == published->at(i).description);
    }
    query.channelId = "ch";
    adapter.events = {make_event("third", "ch", "Third", "1200", "2000")};
    const auto partial = service.refreshBackendWindow("home", query, true);
    assert(partial.stored && partial.artworkQueued == 1);
    assert(preview.sharedEventsForBackend("home") == published);
    assert(enrichment.waitUntilIdle(std::chrono::seconds(5)));
    assert(resolver.seen.size() == 3 && resolver.seen.back().id == "third");
    std::cout << "EPG_OWNED_PREVIEW_ARTWORK=PASS\n";
}

static void test_owned_epg_acquisition_has_no_cache_side_effects()
{
    Database database;
    assert(database.open(":memory:"));
    EpgEventRepository repository(database);
    assert(repository.ensureSchema());
    MockEventAdapter adapter;
    VdrService vdr(adapter);
    EpgCacheService service(repository, vdr);
    VdrEventQuery query;
    query.channelId = "channel-1";
    query.from = 100;
    query.timespan = 7200;
    query.channelEventLimit = 5;

    adapter.events = {make_event("owned", "channel-1", "Owned", "120", "180")};
    auto acquired = service.acquireBackendWindow(query);
    assert(adapter.boundedEventCalls == 1);
    assert(service.countForBackend("home") == 0);
    assert(!service.getStatusForBackend("home").lastRefreshKnown);
    const auto expectedCount = acquired.events.size();
    const auto result = service.completeBackendWindow("home", query, std::move(acquired));
    assert(result.accepted && result.fetched && result.stored);
    assert(expectedCount == 1 && result.eventCount == expectedCount);
    assert(service.countForBackend("home") == 1);
    assert(service.getStatusForBackend("home").lastRefreshStored);
    assert(adapter.boundedEventCalls == 1);

    VdrEventQuery invalid;
    auto rejected = service.acquireBackendWindow(invalid);
    assert(adapter.boundedEventCalls == 1);
    assert(!service.completeBackendWindow("home", invalid, std::move(rejected)).accepted);
    std::cout << "EPG_ACQUISITION_NO_CACHE_SIDE_EFFECTS=PASS\n";
}

static void test_failed_provider_refresh_preserves_authoritative_window()
{
    Database db;
    assert(db.open(":memory:"));
    EpgEventRepository repository(db);
    assert(repository.ensureSchema());
    MockEventAdapter adapter;
    VdrService vdr(adapter);
    SearchTimerPreviewEpgCache preview;
    EpgCacheService service(repository, vdr, nullptr, nullptr, &preview);
    VdrEventQuery query;
    query.from = 100;
    query.timespan = 7200;
    query.channelEventLimit = 5;
    auto& queue = EpgMetadataMaterializationQueue::instance();
    queue.reset();
    adapter.events = {make_event("old", "channel-1", "Retained", "120", "180")};
    assert(service.refreshBackendWindow("home", query, true).stored);
    assert(queue.takeStoredBackends() == std::set<std::string>{"home"});
    const auto ready = preview.sharedEventsForBackend("home");
    assert(ready && ready->size() == 1);

    query.channelId = "channel-1";
    adapter.failRefresh = true;
    const auto acquired = service.acquireBackendWindow(query);
    assert(!acquired.fetched);
    assert(service.getStatusForBackend("home").lastRefreshStored);
    const auto failed = service.completeBackendWindow("home", query, acquired, true);
    assert(failed.accepted && !failed.fetched && !failed.stored);
    assert(queue.takeStoredBackends().empty());
    assert(service.countForBackend("home") == 1);
    assert(preview.sharedEventsForBackend("home") == ready);
    const auto status = service.getStatusForBackend("home");
    assert(status.lastRefreshKnown && !status.lastRefreshFetched &&
        !status.lastRefreshStored && status.lastError == "provider-fetch-failed");
    adapter.failRefresh = false;
    adapter.events.clear();
    const auto empty = service.refreshBackendWindow("home", query);
    assert(empty.accepted && empty.fetched && empty.stored);
    assert(queue.takeStoredBackends() == std::set<std::string>{"home"});
    assert(service.countForBackend("home") == 0);
    std::cout << "EPG_FAILED_PROVIDER_RETAINS_AUTHORITATIVE_WINDOW=PASS\n";
}

int main()
{
    test_failed_provider_refresh_preserves_authoritative_window();
    test_owned_epg_acquisition_has_no_cache_side_effects();
    test_mixed_authoritative_channel_coverage();
    test_owned_preview_still_enqueues_artwork();
    test_warmup_reuses_authoritative_events_for_searchtimer_preview();

    test_unbounded_refresh_is_rejected_without_fetching_events();
    test_bounded_refresh_fetches_and_stores_backend_scoped_events();
    test_cache_reads_do_not_fetch_adapter_events();
    test_dedicated_read_repository_is_used_for_cache_reads();
    test_authoritative_refresh_reconciles_replaced_native_ids();
    test_truncated_channel_is_not_reconciled();
    test_only_count_refresh_is_rejected();

    return 0;
}
