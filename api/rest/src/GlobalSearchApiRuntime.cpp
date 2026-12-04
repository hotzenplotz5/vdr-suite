#include "GlobalSearchApiRuntime.h"

#include "BackendRegistryService.h"
#include "Database.h"
#include "GlobalSearchController.h"
#include "GlobalSearchPersonPortraitRepository.h"
#include "GlobalSearchRepository.h"
#include "GlobalSearchService.h"
#include "RestQueryParameters.h"

#include <cstdint>
#include <memory>
#include <string>
#include <utility>

namespace
{
std::string requestPath(const std::string& requestTarget)
{
    const std::size_t query = requestTarget.find('?');
    return requestTarget.substr(0, query);
}

std::string requestQuery(const std::string& requestTarget)
{
    const std::size_t query = requestTarget.find('?');
    return query == std::string::npos ? std::string() : requestTarget.substr(query + 1);
}

std::int64_t parseInt64(const std::string& value, std::int64_t fallback)
{
    if (value.empty()) return fallback;
    try
    {
        std::size_t parsed = 0;
        const long long result = std::stoll(value, &parsed);
        return parsed == value.size() ? static_cast<std::int64_t>(result) : fallback;
    }
    catch (...) { return fallback; }
}

ApiResponse unavailableResponse()
{
    ApiResponse response;
    response.statusCode = 503;
    response.contentType = "application/json";
    response.body = "{\"error\":\"global search runtime is not configured\"}";
    return response;
}
}

GlobalSearchApiRuntime& GlobalSearchApiRuntime::instance()
{
    static GlobalSearchApiRuntime runtime;
    return runtime;
}

bool GlobalSearchApiRuntime::configure(
    Database& database,
    BackendRegistryService& backendRegistryService,
    GlobalSearchController::PublicRecordingIdLookup publicRecordingIdLookup)
{
    auto writerRepository = std::make_unique<GlobalSearchRepository>(database);
    if (!writerRepository->ensureSchema()) return false;

    std::unique_ptr<Database> readDatabase;
    std::unique_ptr<GlobalSearchRepository> readRepository;
    GlobalSearchRepository* controllerRepository = writerRepository.get();

    const std::string filename = database.filename();
    if (!filename.empty())
    {
        auto candidateDatabase = std::make_unique<Database>();
        if (candidateDatabase->open(filename))
        {
            candidateDatabase->execute("PRAGMA busy_timeout=5000;");
            candidateDatabase->execute("PRAGMA query_only=ON;");
            auto candidateRepository = std::make_unique<GlobalSearchRepository>(*candidateDatabase);
            if (candidateRepository->ready())
            {
                controllerRepository = candidateRepository.get();
                readRepository = std::move(candidateRepository);
                readDatabase = std::move(candidateDatabase);
            }
        }
    }

    Database* portraitDatabase = readDatabase
        ? readDatabase.get()
        : &database;
    auto portraitRepository =
        std::make_unique<GlobalSearchPersonPortraitRepository>(
            *portraitDatabase);

    GlobalSearchController::PersonPortraitLookup personPortraitLookup;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        personPortraitLookup = personPortraitLookup_;
    }
    if (!personPortraitLookup)
    {
        GlobalSearchPersonPortraitRepository* repository =
            portraitRepository.get();
        personPortraitLookup = [repository](const std::string& backendId)
        {
            return repository->findForBackend(backendId);
        };
    }

    auto service = std::make_unique<GlobalSearchService>(*controllerRepository);
    auto controller = std::make_unique<GlobalSearchController>(
        *service,
        backendRegistryService,
        std::move(personPortraitLookup),
        std::move(publicRecordingIdLookup));

    std::lock_guard<std::mutex> lock(mutex_);
    controller_.reset();
    service_.reset();
    portraitRepository_.reset();
    readRepository_.reset();
    readDatabase_.reset();
    writerRepository_.reset();
    writerRepository_ = std::move(writerRepository);
    readDatabase_ = std::move(readDatabase);
    readRepository_ = std::move(readRepository);
    portraitRepository_ = std::move(portraitRepository);
    service_ = std::move(service);
    controller_ = std::move(controller);
    return true;
}

void GlobalSearchApiRuntime::setPersonPortraitLookup(
    GlobalSearchController::PersonPortraitLookup personPortraitLookup)
{
    std::lock_guard<std::mutex> lock(mutex_);
    personPortraitLookup_ = std::move(personPortraitLookup);
    if (controller_)
        controller_->setPersonPortraitLookup(personPortraitLookup_);
}

bool GlobalSearchApiRuntime::tryHandleGet(
    const std::string& requestTarget,
    ApiResponse& response) const
{
    const std::string path = requestPath(requestTarget);
    if (path != "/api/search" && path != "/api/vdr/search") return false;

    GlobalSearchController* controller = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        controller = controller_.get();
    }
    if (controller == nullptr)
    {
        response = unavailableResponse();
        return true;
    }

    const RestQueryParameters query = RestQueryParameters::parse(requestQuery(requestTarget));
    response = controller->search(
        query.get("backend", query.get("backendId", "default")),
        query.get("query", query.get("text")),
        parseInt64(query.get("from"), -1),
        parseInt64(query.get("until"), -1),
        query.getInt("limit", 20),
        query.getInt("offset", 0));
    return true;
}

std::optional<GlobalSearchResult> GlobalSearchApiRuntime::searchPublic(
    const std::string& backendId, const std::string& query,
    std::int64_t from, std::int64_t until,
    int limit, int offset, bool includeRecordingPortraits, bool personOnly) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!service_ || limit < 1 || limit > 50 ||
        offset < 0 || offset > 1000000) return std::nullopt;
    GlobalSearchService::normalizeWindow(from, until);
    auto result = service_->search(backendId, query, from, until, limit, offset, personOnly);
    // Recording and combined search callers use the existing bulk portrait
    // owner. EPG-only authorization never requests recording image references.
    if (includeRecordingPortraits && result.status == "ready" &&
        !result.people.empty())
    {
        if (personPortraitLookup_) result.portraits = personPortraitLookup_(backendId);
        else if (portraitRepository_) result.portraits = portraitRepository_->findForBackend(backendId);
    }
    return result;
}

bool GlobalSearchApiRuntime::configured() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return writerRepository_ != nullptr &&
        portraitRepository_ != nullptr &&
        service_ != nullptr &&
        controller_ != nullptr;
}

void GlobalSearchApiRuntime::reset()
{
    std::lock_guard<std::mutex> lock(mutex_);
    controller_.reset();
    service_.reset();
    portraitRepository_.reset();
    readRepository_.reset();
    readDatabase_.reset();
    writerRepository_.reset();
    personPortraitLookup_ = {};
}