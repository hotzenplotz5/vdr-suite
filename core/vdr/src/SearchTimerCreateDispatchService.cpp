#include "SearchTimerCreateDispatchService.h"

#include "ISearchTimerCommandExecutor.h"
#include "ISearchTimerDataSource.h"
#include "MutationOperationRepository.h"
#include "SearchTimerCreateOperationPayload.h"
#include "SearchTimerCreateRequest.h"
#include "SearchTimerCreateDeviceAdmissionService.h"
#include "SearchTimerCreateResult.h"
#include "SearchTimerQuery.h"
#include "SearchTimerResult.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <utility>

namespace
{
using vdrsuite::operations::MutationOperation;
using vdrsuite::operations::MutationOperationRepositoryStatus;
using vdrsuite::operations::MutationOperationState;

SearchTimerCreateDispatchResult result(
    SearchTimerCreateDispatchStatus status,
    const MutationOperation& operation = {})
{
    SearchTimerCreateDispatchResult answer;
    answer.status = status;
    answer.operation = operation;
    return answer;
}

bool completeInventory(const SearchTimerResult& inventory)
{
    return inventory.available() && inventory.totalCount() >= 0 &&
        static_cast<std::size_t>(inventory.totalCount()) ==
            inventory.items().size();
}

std::string normalizedList(const std::string& text)
{
    std::string output, part;
    const auto flush = [&output, &part]() {
        const auto first = part.find_first_not_of(" \t\n\r");
        if (first != std::string::npos)
        {
            const auto last = part.find_last_not_of(" \t\n\r");
            if (!output.empty()) output += ',';
            output += part.substr(first, last - first + 1U);
        }
        part.clear();
    };
    for (char c : text)
    {
        if (c == ',' || c == ';') flush();
        else part += c;
    }
    flush();
    return output;
}

// Native readback represents zero as an absent bound, and numeric strings
// can lose leading zeroes when RESTfulAPI converts them to time_t.
std::string normalizedValidity(const std::string& value)
{
    if (value.empty() || value.find_first_not_of("0123456789") != std::string::npos)
        return value;
    const auto first = value.find_first_not_of('0');
    return first == std::string::npos ? std::string{} : value.substr(first);
}

bool matchesRequested(
    const SearchTimer& timer, const SearchTimerCreateRequest& request)
{
    return timer.backendId() == request.backendId &&
        !timer.backendNativeId().empty() &&
        timer.name() == request.name &&
        timer.query() == request.query &&
        timer.state() == (request.active
            ? SearchTimerState::Active : SearchTimerState::Inactive) &&
        (timer.matchOptions().mode() == request.matchMode) &&
        (request.matchMode != 5 ||
            timer.matchOptions().tolerance() == request.matchTolerance) &&
        (timer.matchOptions().matchCase() == request.matchCase) &&
        (timer.matchOptions().summaryMatch() == request.summaryMatch) &&
        (timer.comparisonOptions().compareTitle() == request.compareTitle) &&
        (timer.comparisonOptions().compareSubtitle() == request.compareSubtitle) &&
        (timer.comparisonOptions().compareSummary() == request.compareSummary) &&
        (!request.repeatCompareTitle.has_value() ||
            timer.comparisonOptions().repeatCompareTitle() == request.repeatCompareTitle) &&
        (!request.repeatCompareSubtitle.has_value() ||
            timer.comparisonOptions().repeatCompareSubtitle() == request.repeatCompareSubtitle) &&
        (!request.repeatCompareSummary.has_value() ||
            timer.comparisonOptions().repeatCompareSummary() == request.repeatCompareSummary) &&
        (timer.comparisonOptions().compareCategories() == request.compareCategories) &&
        (timer.comparisonOptions().compareTime() == request.compareTime) &&
        (timer.scheduleOptions().marginStartMinutes() == request.marginStartMinutes) &&
        (timer.scheduleOptions().marginStopMinutes() == request.marginStopMinutes) &&
        (timer.scheduleOptions().useVps() == request.useVps) &&
        (timer.recordingOptions().directory() == request.directory) &&
        (timer.recordingOptions().priority() == request.priority) &&
        (timer.recordingOptions().lifetime() == request.lifetime) &&
        (timer.filterOptions().channelMode() == request.useChannel) &&
        (timer.filterOptions().useTime() == request.useTime) &&
        (!(request.useTime) || (timer.filterOptions().startTime() == request.startTime)) &&
        (!(request.useTime) || (timer.filterOptions().stopTime() == request.stopTime)) &&
        (timer.filterOptions().useDuration() == request.useDuration) &&
        (!(request.useDuration) || (timer.filterOptions().durationMinMinutes() == request.durationMinMinutes)) &&
        (!(request.useDuration) || (timer.filterOptions().durationMaxMinutes() == request.durationMaxMinutes)) &&
        (timer.filterOptions().useDayOfWeek() == request.useDayOfWeek) &&
        (!(request.useDayOfWeek) || (timer.filterOptions().dayOfWeek() == request.dayOfWeek)) &&
        (!(request.useChannel == 2) || (timer.channelOptions().channels() == request.channels)) &&
        (!(request.useChannel == 1) || (timer.channelOptions().channelMinId() == request.channelMin)) &&
        // RESTfulAPI serializes an interval with equal endpoints as a single
        // channel ID. The native readback then has no valid upper endpoint.
        (!(request.useChannel == 1) || (timer.channelOptions().channelMaxId() == request.channelMax) ||
            (request.channelMin == request.channelMax &&
             (timer.channelOptions().channelMaxId().empty() ||
              timer.channelOptions().channelMaxId() == "-0-0-0"))) &&
        (timer.repeatOptions().avoidRepeats() == request.avoidRepeats) &&
        // RESTfulAPI only persists allowed_repeats while avoidance is enabled.
        (!request.avoidRepeats || timer.repeatOptions().allowedRepeats() == request.allowedRepeats) &&
        (timer.repeatOptions().repeatsWithinDays() == request.repeatsWithinDays) &&
        (timer.seriesOptions().useSeriesRecording() == request.useSeriesRecording) &&
        (timer.seriesOptions().keepRecordings() == request.keepRecordings) &&
        (timer.seriesOptions().deleteMode() == request.deleteMode) &&
        (timer.seriesOptions().searchTimerAction() == request.searchTimerAction) &&
        (timer.blacklistOptions().blacklistMode() == request.blacklistMode) &&
        // Native search settings serialize IDs only for explicit selection.
        (request.blacklistMode != 1 ||
            normalizedList(timer.blacklistOptions().blacklistIds()) == normalizedList(request.blacklistIds)) &&
        (timer.extendedEpgOptions().useExtendedEpgInfo() == request.useExtendedEpgInfo) &&
        // Disabled extended EPG lists are omitted by the native serializer.
        (!request.useExtendedEpgInfo ||
            normalizedList(timer.extendedEpgOptions().extendedEpgInfo()) == normalizedList(request.extendedEpgInfo)) &&
        (timer.extendedEpgOptions().ignoreMissingEpgCategories() == request.ignoreMissingEpgCategories) &&
        (timer.extendedEpgOptions().contentDescriptors() == request.contentDescriptors) &&
        (timer.validityOptions().useInFavorites() == request.useInFavorites) &&
        (normalizedValidity(timer.validityOptions().activeFrom()) == normalizedValidity(request.activeFrom)) &&
        (normalizedValidity(timer.validityOptions().activeUntil()) == normalizedValidity(request.activeUntil)) &&
        (timer.actionOptions().pauseOnRecordings() == request.pauseOnRecordings) &&
        (timer.actionOptions().switchMinutesBefore() == request.switchMinutesBefore) &&
        (timer.actionOptions().unmuteSoundOnSwitch() == request.unmuteSoundOnSwitch) &&
        (timer.actionOptions().deleteRecordingsAfterDays() == request.deleteRecordingsAfterDays) &&
        (timer.actionOptions().deleteAfterCountRecordings() == request.deleteAfterCountRecordings) &&
        (timer.actionOptions().deleteAfterDaysOfFirstRecording() == request.deleteAfterDaysOfFirstRecording) &&
        true;
}

SearchTimerCreateRequest commandFor(
    const MutationOperation& operation,
    const SearchTimerCreateOperationPayload& payload)
{
    SearchTimerCreateRequest command =
        static_cast<const SearchTimerCreateRequest&>(payload);
    command.backendId = operation.backendId;
    return command;
}

bool correctOperation(
    const MutationOperation& operation,
    const SearchTimerCreateDispatchRequest& request)
{
    return operation.operationId == request.operationId &&
        operation.actorId == request.actorId &&
        operation.backendId == request.backendId &&
        operation.backendGeneration == request.backendGeneration &&
        operation.resourceType == "SearchTimer" &&
        operation.resourceId == "new" &&
        operation.expectedRevision == "new" &&
        operation.actionFamily == "searchtimer.create" &&
        operation.verificationPolicy ==
            vdrsuite::operations::MutationOperationVerificationPolicy::
                readbackRequired;
}
}

SearchTimerCreateDispatchService::SearchTimerCreateDispatchService(
    vdrsuite::operations::MutationOperationRepository& operations,
    const ISearchTimerBackendGenerationAuthority& generations)
    : operations_(operations), generations_(generations)
{
}

SearchTimerCreateDispatchResult SearchTimerCreateDispatchService::dispatchOnce(
    const SearchTimerCreateDispatchRequest& request,
    ISearchTimerCommandExecutor& executor,
    ISearchTimerDataSource& readback)
{
    using namespace vdrsuite::operations;

    if (request.operationId.empty() || request.actorId.empty() ||
        request.backendId.empty() || request.backendGeneration == 0U ||
        request.now <= 0 || !request.operatorConfirmed ||
        !request.backendWriteAllowed || !request.executorOptIn)
        return result(SearchTimerCreateDispatchStatus::denied);

    const auto found = operations_.findById(request.operationId);
    if (found.status != MutationOperationRepositoryStatus::ok)
        return result(SearchTimerCreateDispatchStatus::unavailable);
    const MutationOperation& operation = found.operation;
    if (!correctOperation(operation, request))
        return result(SearchTimerCreateDispatchStatus::denied, operation);
    if (operation.state != MutationOperationState::accepted)
        return result(SearchTimerCreateDispatchStatus::conflict, operation);
    if (request.now < operation.updatedAt)
        return result(SearchTimerCreateDispatchStatus::stale, operation);

    const auto stored = operations_.findPayloadByOperationId(
        operation.operationId);
    SearchTimerCreateOperationPayload payload;
    if (!stored.ok() || stored.payload.payloadType != "searchtimer.create" ||
        !parseSearchTimerCreateOperationPayload(
            stored.payload.payload, payload) ||
        stored.payload.payloadVersion != searchTimerCreateOperationPayloadVersion(payload) ||
        stored.payload.payloadFingerprint !=
            searchTimerCreateOperationPayloadFingerprint(payload) ||
        stored.payload.payloadFingerprint != operation.requestFingerprint ||
        stored.payload.payloadFingerprint !=
            operation.expectedResourceFingerprint)
        return result(SearchTimerCreateDispatchStatus::unavailable, operation);

    // A retained accepted operation is not authority to send a POST to a
    // restarted backend. Validate live generation before the inventory read.
    try
    {
        const auto live = generations_.currentGeneration(operation.backendId);
        if (!live || *live != operation.backendGeneration)
            return result(SearchTimerCreateDispatchStatus::unavailable, operation);
    }
    catch (...)
    {
        return result(SearchTimerCreateDispatchStatus::unavailable, operation);
    }

    const SearchTimerCreateRequest command = commandFor(operation, payload);
    std::unordered_set<std::string> existingIds;
    // Before dispatch, get an authoritative, unpaged backend snapshot.
    // Without one an unlabelled provider response could be misattributed.
    try
    {
        const SearchTimerResult baseline =
            readback.list(SearchTimerQuery::byBackend(operation.backendId));
        if (!completeInventory(baseline))
            return result(SearchTimerCreateDispatchStatus::notReady, operation);
        for (const auto& timer : baseline.items())
        {
            if (timer.backendId() != operation.backendId ||
                timer.backendNativeId().empty() ||
                !existingIds.insert(timer.backendNativeId()).second)
                return result(SearchTimerCreateDispatchStatus::notReady,
                    operation);
        }
    }
    catch (...)
    {
        return result(SearchTimerCreateDispatchStatus::notReady, operation);
    }

    // The inventory fetch itself can span an Agent restart. Re-check the
    // server-owned generation immediately before consuming the one-shot CAS;
    // otherwise an accepted pre-restart operation could create on a successor.
    try
    {
        const auto live = generations_.currentGeneration(operation.backendId);
        if (!live || *live != operation.backendGeneration)
            return result(SearchTimerCreateDispatchStatus::unavailable, operation);
    }
    catch (...)
    {
        return result(SearchTimerCreateDispatchStatus::unavailable, operation);
    }

    // ONLY an exact successful CAS can cause the single backend CREATE.
    // Repository "idempotentReplay" MUST NOT lead to executor invocation.
    const auto locked = operations_.transition(
        operation.operationId, operation.operationRevision,
        MutationOperationState::accepted, MutationOperationState::dispatching,
        "", request.now);
    if (locked.status != MutationOperationRepositoryStatus::ok)
        return result(SearchTimerCreateDispatchStatus::conflict,
            locked.operation);

    const auto unknown = [this, &request](
        const MutationOperation& current) {
        const auto transitioned = operations_.transition(
            current.operationId, current.operationRevision,
            current.state, MutationOperationState::outcomeUnknown,
            "", request.now);
        return result(SearchTimerCreateDispatchStatus::outcomeUnknown,
            transitioned.status == MutationOperationRepositoryStatus::ok
                ? transitioned.operation : current);
    };

    SearchTimerCreateResult created;
    try { created = executor.create(command); }
    catch (...) { return unknown(locked.operation); }

    // An unsuccessful HTTP write or a returned ID that existed before
    // the POST is ambiguous and cannot be verified as our new rule.
    // HTTP 200 without an ID is only a provisional provider reply:
    // the one authoritative post-write inventory must supply one new,
    // uniquely matched native identity. No second query-only GET/POST.
    const std::string returnedId = created.searchTimer.backendNativeId();
    if (!created.success ||
        (!returnedId.empty() && existingIds.count(returnedId) != 0U) ||
        created.searchTimer.backendId() != operation.backendId ||
        created.searchTimer.name() != payload.name ||
        created.searchTimer.query() != payload.query ||
        created.searchTimer.state() != (payload.active
            ? SearchTimerState::Active : SearchTimerState::Inactive))
        return unknown(locked.operation);

    const auto unverified = operations_.transition(
        operation.operationId, locked.operation.operationRevision,
        MutationOperationState::dispatching,
        MutationOperationState::executedUnverified,
        "", request.now);
    if (unverified.status != MutationOperationRepositoryStatus::ok)
        return result(SearchTimerCreateDispatchStatus::outcomeUnknown,
            locked.operation);

    bool verified = false;
    std::string verifiedNativeId;
    try
    {
        const SearchTimerResult after =
            readback.list(SearchTimerQuery::byBackend(operation.backendId));
        if (completeInventory(after))
        {
            std::unordered_set<std::string> allIds;
            bool uniqueInventory = true;
            int newNativeIds = 0;
            int matchedNewIds = 0;
            for (const auto& timer : after.items())
            {
                const std::string& nativeId = timer.backendNativeId();
                if (timer.backendId() != operation.backendId ||
                    nativeId.empty() || !allIds.insert(nativeId).second)
                {
                    uniqueInventory = false;
                    break;
                }
                if (existingIds.count(nativeId) != 0U) continue;
                ++newNativeIds;
                if (matchesRequested(timer, command))
                {
                    ++matchedNewIds;
                    verifiedNativeId = nativeId;
                }
            }
            // Both an explicit returned ID and an ID-less HTTP 200 require
            // exactly one *new* provider rule. Any competing new rule,
            // duplicate native ID, or options mismatch remains UNKNOWN.
            verified = uniqueInventory && newNativeIds == 1 &&
                matchedNewIds == 1 &&
                (returnedId.empty() || returnedId == verifiedNativeId);
        }
    }
    catch (...)
    {
        verified = false;
    }
    if (!verified) return unknown(unverified.operation);

    // A matching post-POST inventory is not proof from the original backend
    // when its Agent generation changed during the request/readback. Preserve
    // uncertainty; never certify success on a successor backend.
    try
    {
        const auto live = generations_.currentGeneration(operation.backendId);
        if (!live || *live != operation.backendGeneration)
            return unknown(unverified.operation);
    }
    catch (...)
    {
        return unknown(unverified.operation);
    }

    const auto completed = operations_.transition(
        operation.operationId, unverified.operation.operationRevision,
        MutationOperationState::executedUnverified,
        MutationOperationState::succeeded,
        "searchtimer-create-verified:" + verifiedNativeId, request.now);
    if (completed.status != MutationOperationRepositoryStatus::ok)
        return result(SearchTimerCreateDispatchStatus::outcomeUnknown,
            unverified.operation);
    return result(SearchTimerCreateDispatchStatus::verified,
        completed.operation);
}
