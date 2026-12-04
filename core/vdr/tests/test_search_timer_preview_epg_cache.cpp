#include "SearchTimerPreviewEpgCache.h"

#include <cassert>
#include <iostream>
#include <utility>
#include <vector>

static VdrEvent make_event(
    const std::string& id,
    const std::string& title)
{
    VdrEvent event;

    event.id = id;
    event.title = title;
    event.durationSeconds = 0;
    event.parentalRating = 0;

    return event;
}

static void test_missing_backend_is_unknown_not_empty_ready_cache()
{
    SearchTimerPreviewEpgCache cache;

    assert(cache.statusForBackend("default") ==
        SearchTimerPreviewEpgCacheStatus::Unknown);
    assert(!cache.isReadyForBackend("default"));
    assert(cache.eventsForBackend("default") == nullptr);
    assert(cache.readyEventCountForBackend("default") == 0);
}

static void test_ready_empty_cache_is_distinct_from_unknown()
{
    SearchTimerPreviewEpgCache cache;

    cache.updateReady("default", std::vector<VdrEvent>{});

    assert(cache.statusForBackend("default") ==
        SearchTimerPreviewEpgCacheStatus::Ready);
    assert(cache.isReadyForBackend("default"));
    assert(cache.eventsForBackend("default") != nullptr);
    assert(cache.eventsForBackend("default")->empty());
    assert(cache.readyEventCountForBackend("default") == 0);
}

static void test_backend_scoped_ready_events()
{
    SearchTimerPreviewEpgCache cache;

    cache.updateReady(
        "default",
        std::vector<VdrEvent>{
            make_event("1", "Amerika")});

    cache.updateReady(
        "ferienhaus",
        std::vector<VdrEvent>{
            make_event("2", "Tagesschau"),
            make_event("3", "Tatort")});

    const std::vector<VdrEvent>* defaultEvents =
        cache.eventsForBackend("");
    const std::vector<VdrEvent>* ferienhausEvents =
        cache.eventsForBackend("ferienhaus");

    assert(defaultEvents != nullptr);
    assert(ferienhausEvents != nullptr);

    assert(defaultEvents->size() == 1);
    assert(defaultEvents->at(0).title == "Amerika");

    assert(ferienhausEvents->size() == 2);
    assert(ferienhausEvents->at(1).title == "Tatort");

    assert(cache.backendIds().size() == 2);
}

static void test_non_ready_statuses_do_not_expose_events_as_ready()
{
    SearchTimerPreviewEpgCache cache;

    cache.updateReady(
        "default",
        std::vector<VdrEvent>{
            make_event("1", "Amerika")});

    cache.markStale("default");

    assert(cache.statusForBackend("default") ==
        SearchTimerPreviewEpgCacheStatus::Stale);
    assert(!cache.isReadyForBackend("default"));
    assert(cache.eventsForBackend("default") == nullptr);

    cache.markWarming("default");

    assert(cache.statusForBackend("default") ==
        SearchTimerPreviewEpgCacheStatus::Warming);
    assert(!cache.isReadyForBackend("default"));
    assert(cache.eventsForBackend("default") == nullptr);

    cache.markUnavailable("default");

    assert(cache.statusForBackend("default") ==
        SearchTimerPreviewEpgCacheStatus::Unavailable);
    assert(!cache.isReadyForBackend("default"));
    assert(cache.eventsForBackend("default") == nullptr);
}

static void test_clear_backend_returns_to_unknown()
{
    SearchTimerPreviewEpgCache cache;

    cache.updateReady(
        "default",
        std::vector<VdrEvent>{
            make_event("1", "Amerika")});

    cache.clearBackend("default");

    assert(cache.statusForBackend("default") ==
        SearchTimerPreviewEpgCacheStatus::Unknown);
    assert(cache.eventsForBackend("default") == nullptr);

    cache.updateReady(
        "default",
        std::vector<VdrEvent>{
            make_event("2", "Tagesschau")});

    cache.clear();

    assert(cache.statusForBackend("default") ==
        SearchTimerPreviewEpgCacheStatus::Unknown);
    assert(cache.backendIds().empty());
}

static void test_immutable_runtime_snapshot_survives_invalidation_and_update()
{
    SearchTimerPreviewEpgCache cache;
    cache.updateReady("default", {make_event("1", "Amerika")});
    auto first = cache.sharedEventsForBackend("default");
    assert(first && first->size() == 1);

    cache.markStale("default");
    assert(!cache.sharedEventsForBackend("default"));
    assert(first->at(0).title == "Amerika");

    cache.updateReady("default", {make_event("2", "Tatort")});
    auto second = cache.sharedEventsForBackend("default");
    assert(second && second->at(0).title == "Tatort");
    cache.clearBackend("default");
    assert(!cache.sharedEventsForBackend("default"));
    assert(first->at(0).title == "Amerika");
    assert(second->at(0).title == "Tatort");
}

static void test_atomic_read_pairs_status_with_the_same_immutable_generation()
{
    SearchTimerPreviewEpgCache cache;
    const auto missing = cache.readForBackend("home");
    assert(missing.status == SearchTimerPreviewEpgCacheStatus::Unknown);
    assert(!missing.events);

    cache.updateReady("home", {make_event("17", "Tatort")});
    const auto beforeChange = cache.readForBackend("home");
    assert(beforeChange.status == SearchTimerPreviewEpgCacheStatus::Ready);
    assert(beforeChange.events && beforeChange.events->size() == 1);
    assert(beforeChange.events->at(0).title == "Tatort");
    assert(!cache.readForBackend("other").events);

    cache.markStale("home");
    const auto stale = cache.readForBackend("home");
    assert(stale.status == SearchTimerPreviewEpgCacheStatus::Stale);
    assert(!stale.events);
    // The prior request still owns exactly the old ready event generation.
    assert(beforeChange.status == SearchTimerPreviewEpgCacheStatus::Ready);
    assert(beforeChange.events->at(0).title == "Tatort");

    cache.markWarming("home");
    const auto warming = cache.readForBackend("home");
    assert(warming.status == SearchTimerPreviewEpgCacheStatus::Warming);
    assert(!warming.events);

    cache.updateReady("home", {make_event("18", "Tagesschau")});
    const auto afterChange = cache.readForBackend("home");
    assert(afterChange.status == SearchTimerPreviewEpgCacheStatus::Ready);
    assert(afterChange.events && afterChange.events->at(0).title == "Tagesschau");
    assert(beforeChange.events->at(0).title == "Tatort");

    cache.markUnavailable("home");
    const auto unavailable = cache.readForBackend("home");
    assert(unavailable.status == SearchTimerPreviewEpgCacheStatus::Unavailable);
    assert(!unavailable.events);
    assert(afterChange.events->at(0).title == "Tagesschau");
}

static void test_owned_publication_transfers_exact_vector_generation()
{
    SearchTimerPreviewEpgCache cache;
    std::vector<VdrEvent> input = {make_event("1", "Amerika"),
                                   make_event("2", "Tatort")};
    input.front().description = std::string(4096, 'a');
    const auto* originalStorage = input.data();
    const auto* originalDescription = input.front().description.data();
    auto published = cache.updateReadyOwned("home", std::move(input));
    assert(published && published->size() == 2);
    assert(published->data() == originalStorage);
    assert(published->front().description.data() == originalDescription);
    assert(cache.sharedEventsForBackend("home") == published);

    cache.markStale("home");
    assert(!cache.sharedEventsForBackend("home"));
    auto replacement = cache.updateReadyOwned("home", {make_event("3", "Neu")});
    assert(replacement != published);
    assert(published->front().id == "1");
    assert(published->front().description.size() == 4096);
    cache.clearBackend("home");
    assert(replacement->front().id == "3");

    // Existing borrowed-vector API must still keep an independent copy.
    std::vector<VdrEvent> borrowed = {make_event("4", "Original")};
    cache.updateReady("remote", borrowed);
    borrowed.front().title = "Changed";
    assert(cache.sharedEventsForBackend("remote")->front().title == "Original");
    assert(!cache.sharedEventsForBackend("home"));
    std::cout << "SEARCHTIMER_PREVIEW_OWNED_GENERATION=PASS\n";
}

static void test_retired_generations_release_without_losing_other_backends()
{
    SearchTimerPreviewEpgCache cache;
    auto build = [&] {
        std::vector<VdrEvent> events(4096, make_event("17", "Test"));
        events.front().description = std::string(4096, 'z');
        return events;
    };
    cache.updateReady("other", {make_event("other", "Other")});
    auto other = cache.sharedEventsForBackend("other");
    for (int action = 0; action < 4; ++action) {
        auto held = cache.updateReadyOwned("home", build());
        std::weak_ptr<const std::vector<VdrEvent>> weak = held;
        switch (action) {
        case 0: cache.markWarming("home"); break;
        case 1: cache.markUnavailable("home"); break;
        case 2: cache.clearBackend("home"); break;
        case 3: cache.clear(); break;
        }
        const auto expected = action == 0 ? SearchTimerPreviewEpgCacheStatus::Warming :
            action == 1 ? SearchTimerPreviewEpgCacheStatus::Unavailable :
                          SearchTimerPreviewEpgCacheStatus::Unknown;
        assert(cache.statusForBackend("home") == expected);
        assert(!cache.sharedEventsForBackend("home"));
        assert(held->size() == 4096 && held->front().description.size() == 4096);
        held.reset();
        assert(weak.expired());
        if (action < 3) assert(cache.sharedEventsForBackend("other") == other);
        else assert(cache.backendIds().empty() && other->front().id == "other");
    }
    std::cout << "SEARCHTIMER_PREVIEW_RETIRE_GENERATIONS=PASS\n";
}

int main()
{
    test_retired_generations_release_without_losing_other_backends();
    test_owned_publication_transfers_exact_vector_generation();
    test_atomic_read_pairs_status_with_the_same_immutable_generation();
    test_immutable_runtime_snapshot_survives_invalidation_and_update();

    test_missing_backend_is_unknown_not_empty_ready_cache();
    test_ready_empty_cache_is_distinct_from_unknown();
    test_backend_scoped_ready_events();
    test_non_ready_statuses_do_not_expose_events_as_ready();
    test_clear_backend_returns_to_unknown();

    return 0;
}
