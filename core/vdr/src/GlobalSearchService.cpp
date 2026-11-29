#include "GlobalSearchService.h"

#include "GlobalSearchRepository.h"

#include <chrono>

void GlobalSearchService::normalizeWindow(std::int64_t& from, std::int64_t& until)
{
    constexpr std::int64_t history = 6 * 60 * 60;
    constexpr std::int64_t future = 14 * 24 * 60 * 60;
    constexpr std::int64_t maximum = 31 * 24 * 60 * 60;
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    if (from <= 0) from = now - history;
    if (until <= from) until = now + future;
    if (until > from && until - from > maximum) until = from + maximum;
}

GlobalSearchService::GlobalSearchService(GlobalSearchRepository& repository)
    : repository_(repository)
{
}

GlobalSearchResult GlobalSearchService::search(
    const std::string& backendId,
    const std::string& query,
    std::int64_t epgFrom,
    std::int64_t epgUntil,
    int limit,
    int offset, bool personOnly) const
{
    return repository_.search(
        backendId,
        query,
        epgFrom,
        epgUntil,
        limit,
        offset, personOnly);
}
