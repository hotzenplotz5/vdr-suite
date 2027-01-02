#include <openssl/evp.h>
#include "DaemonRuntime.h"

#include "DaemonRuntimeRecordingCut.h"
#include "DaemonRuntimeRecordingMarks.h"
#include "BackendAgentRecordingCut.h"
#include "BackendAgentRecordingMarksModify.h"
#include "EpgTimerIntentAdmissionRepository.h"
#include "EpgTimerIntentAtomicAdmissionService.h"
#include "EpgNativeTimerClockAttestation.h"
#include "EpgNativeTimerPreviewAttestation.h"
#include "SuiteBridgeNativeTimerCreateTransport.h"
#include "TimerIntentApplicationService.h"
#include "MediaImport.h"
#include "MediaImportOperationAdmission.h"
#include "MediaImportRecordingEvidence.h"
#include "MediaToolsAgentExecutor.h"
#include "MediaShrinkOperationAdmission.h"
#include "MediaShrinkReviewRepository.h"
#include "DaemonMediaShrinkAdmissionAuthority.h"
#include "BackendAgentMediaShrinkAssignment.h"
#include "BackendAgentMediaImportAssignment.h"
#include "MediaShrinkAuthorityCodec.h"
#include "MediaShrinkAgentExecutor.h"
#include "AddonRootApproval.h"
#include "AddonAdministrationService.h"
#include "AddonActivationHttpPayload.h"
#include "LocalMediaImportSourceAdmin.h"
#include "../../../addons/image-gallery/include/ImageGalleryApi.h"
#include "../../../addons/music/include/MusicMutationApi.h"
#include "../../../addons/weather/include/WeatherApi.h"
#include "../../../addons/iptv/include/IptvBrowseApi.h"
#include "DvbGuideHttpRequest.h"
#include "../../../addons/iptv/include/IptvCatalogLogos.h"
#include "../../../addons/iptv/include/IptvSourceMutation.h"
#include "BackendRuntimeGeneration.h"
#include "MusicMediaSessionRuntime.h"
#include "ContinueWatchingApiRuntime.h"
#include "LiveMediaSessionController.h"
#include "LiveMediaSessionRequestParser.h"
#include "../../../addons/iptv/include/IptvVodSessionApi.h"
#include "../../../addons/iptv/include/IptvVodCompatibilitySession.h"
#include "MediaTranscodeSettingsApiRuntime.h"
#include "MediaSessionWorkspace.h"
#include "MediaPlaybackContractResponse.h"
#include "MediaProcessRunner.h"
#include "MediaAccessCredentialHttp.h"
#include <fstream>
#include <filesystem>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "BackendAgentNativeTimerDeleteFingerprint.h"
#include "NativeTimerDeleteDispatchService.h"
#include "NativeTimerModifyDispatchService.h"
#include "NativeTimerModifyReadbackVerificationService.h"
#include "NativeTimerModifyOperationCompletionService.h"
#include "BackendAgentNativeTimerModifyAssignment.h"
#include "NativeTimerDeleteOperationPreparationService.h"
#include "NativeTimerModifyOperationPreparationService.h"
#include "NativeTimerDeletePublicPreflight.h"
#include "NativeTimerPublicDetailRevision.h"
#include "MutationOperationIdentity.h"
#include "NativeTimerAbsenceReadbackVerificationService.h"
#include "NativeTimerDeleteOperationCompletionService.h"
#include "BackendAgentNativeTimerDeleteAssignment.h"
#include <openssl/rand.h>
#include <array>
#include <ctime>
#include <iomanip>
#include <sstream>

#include "EpgSearchNativeFuzzyStartupRestoreDiagnostics.h"
#include "ManualRecordingMetadataApiRuntime.h"
#include "RecordingArtworkHttpServer.h"
#include "VdrRecordingArtworkIdentity.h"
#include "VdrRecordingMetadataJsonSerializer.h"
#include "ManualRecordingMetadataReadModelJson.h"
#include "PublicResourcePreconditions.h"
#include "PublicRecordingCollectionProjection.h"
#include "PublicRecordingMetadataDetailProjection.h"
#include "PublicRecordingPlaybackTargetResolver.h"
#include "PublicRecordingNativeMatchProof.h"
#include "DaemonMediaRecordingSourceResolution.h"
#include "PublicRecordingActionReadback.h"
#include "RestfulApiRecordingMapper.h"
#include "HttpRequest.h"
#include "PublicRecordingDisplayName.h"
#include "PublicSeriesGroupKey.h"
#include "RestQueryParameters.h"
#include "SeriesArtworkSettingsApiRuntime.h"
#include "PublicSearchProjection.h"
#include "GenreBrowserApiRuntime.h"
#include "GlobalSearchApiRuntime.h"
#include "PublicChannelNeighbor.h"
#include "RecordingSeriesHierarchyApiRuntime.h"
#include "RestfulApiRecordingActionBackendExecutorAdapter.h"
#include "SuiteBridgeSvdrpTransport.h"
#include "SuiteBridgeVideoDirectoryDiscovery.h"
#include "RestfulApiSearchTimerDiscoveryProvider.h"
#include "SearchTimerPreviewService.h"
#include "SearchTimerCreateAdmissionService.h"
#include "SearchTimerCreateDispatchService.h"
#include "EpgsearchStockRule.h"
#include <openssl/sha.h>
#include <mutex>
#include "SearchTimerCreateDeviceAdmissionService.h"
#include "SearchTimerDiscoveryStaticProvider.h"
#include "SimpleHttpListener.h"
#include "TestHttpServer.h"
#include "VdrRecordingCacheRepository.h"
#include "VdrRecordingMetadataCacheCodec.h"
#include "VdrRecordingNativePersonSearchService.h"
#include "NativeTimerPublicDetailRevision.h"
#include "NativeTimerBindingRepository.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <pwd.h>
#include <csignal>
#include <iostream>
#include <iterator>
#include <limits>
#include <set>
#include <utility>
#include <vector>

namespace
{
// Same selected manual poster reference for list/bytes and membership cards.
// This does not open the image or create a new artwork identity.
std::optional<VdrRecordingArtworkRef> publicManualRecordingPoster(
    const ManualRecordingMetadataAssignment& selected)
{
    const std::string prefix = "/var/cache/vdr-suite/recording-metadata/posters/";
    std::error_code error;
    if (selected.posterReference.compare(0, prefix.size(), prefix) != 0 ||
        !std::filesystem::is_regular_file(selected.posterReference, error))
        return std::nullopt;
    VdrRecordingArtworkRef poster;
    poster.kind = VdrRecordingArtworkKind::Poster;
    poster.source = VdrRecordingMetadataSource::RestfulApiScraperBridge;
    poster.reference = selected.posterReference;
    poster.temporary = false;
    return poster;
}

// All public recording cards share the cached genre/native presentation
// and the artwork identity accepted by the existing bytes endpoint.
void projectPublicGenreRecordingCard(const std::string& backendId,
    const VdrRecording& recording, const GenreRecordingItem& summary,
    bool manualSelected, const std::string& manualPoster, int manualRevision,
    PublicGenreRecordingItem& card)
{
    const auto seed = GenreBrowserApiRuntime::projectRecordingCard(summary, card);
    if (!manualSelected && summary.nativeCardMetadataAvailable &&
        summary.nativeCardMediaType == "movie" && !summary.movieCollectionName.empty())
    {
        card.movieCollectionGroupKey = PublicSeriesGroupKey::movieCollection(
            backendId, summary.seriesProvider, summary.movieCollectionId);
        if (!card.movieCollectionGroupKey.empty())
            card.movieCollectionName = summary.movieCollectionName;
    }
    if (!seed.empty())
    {
        card.seriesGroupKey = PublicSeriesGroupKey::fromLegacy(backendId, seed);
        card.seriesAncestorFolderIds = VdrRecordingCacheRepository::publicFolderAncestors(
            backendId, recording);
        const auto addCoverKey = [&](const std::string& legacy) {
            const auto key = PublicSeriesGroupKey::fromLegacy(backendId, legacy);
            if (!key.empty() && std::find(card.seriesCoverGroupKeys.begin(),
                card.seriesCoverGroupKeys.end(), key) == card.seriesCoverGroupKeys.end())
                card.seriesCoverGroupKeys.push_back(key);
        };
        const auto& providerId = recording.metadata.provider.seriesId;
        if (!providerId.empty()) addCoverKey("provider:" + providerId);
        addCoverKey(seed);
        if (!summary.seriesProvider.empty() && summary.seriesProviderId != 0)
            addCoverKey("native:" + summary.seriesProvider + ":" + std::to_string(summary.seriesProviderId));
    }
    card.preferredArtworkId = VdrRecordingFolderController::publicSearchPreferredArtworkId(
        recording, manualPoster, 0, 0, manualSelected, manualRevision);
    if (!manualSelected && !summary.cardArtworkPath.empty())
        card.preferredArtworkId = VdrRecordingFolderController::publicNativeCardArtworkId(
            recording, summary.cardArtworkPath, summary.cardArtworkWidth,
            summary.cardArtworkHeight, summary.seriesArtworkIndex);
}

void projectPublicRecordingCard(const std::string& backendId,
    const VdrRecording& recording, const ManualRecordingMetadataAssignment& manual,
    const GenreRecordingPage& cardPage, PublicRecordingCollectionItem& entry)
{
    const auto summary = std::find_if(cardPage.recordings.begin(), cardPage.recordings.end(),
        [&](const auto& value) { return value.backendNativeId == recording.backendNativeId; });
    if (summary == cardPage.recordings.end())
    {
        entry.preferredArtworkId = VdrRecordingFolderController::publicSearchPreferredArtworkId(
            recording, manual.posterReference, 0, 0,
            manual.found && manual.relationshipLocked, manual.revision);
        return;
    }
    PublicGenreRecordingItem card;
    projectPublicGenreRecordingCard(backendId, recording, *summary,
        manual.found && manual.relationshipLocked, manual.posterReference, manual.revision, card);
    entry.preferredArtworkId = std::move(card.preferredArtworkId);
    entry.seriesCoverGroupKeys = std::move(card.seriesCoverGroupKeys);
    entry.card.cardTitle = std::move(card.cardTitle);
    entry.card.cardMediaType = std::move(card.cardMediaType);
    // The compact summary already contains the authoritative display title.
    // Publish it in the first Home response as well as cardMetadata.
    if (!entry.card.cardTitle.empty()) entry.title = entry.card.cardTitle;
    entry.card.movieCollectionGroupKey = std::move(card.movieCollectionGroupKey);
    entry.card.movieCollectionName = std::move(card.movieCollectionName);
    entry.card.seriesGroupKey = std::move(card.seriesGroupKey);
    entry.card.seriesFolderTitle = std::move(card.seriesFolderTitle);
    entry.card.seriesAncestorFolderIds = std::move(card.seriesAncestorFolderIds);
    entry.card.seriesNativeMetadataAvailable = std::move(card.seriesNativeMetadataAvailable);
    entry.card.episodeName = std::move(card.episodeName);
    entry.card.seasonNumber = std::move(card.seasonNumber);
    entry.card.episodeNumber = std::move(card.episodeNumber);
    entry.card.seriesHierarchyOverrideAvailable = std::move(card.seriesHierarchyOverrideAvailable);
    entry.card.seriesHierarchyGroupType = std::move(card.seriesHierarchyGroupType);
    entry.card.seriesHierarchySeasonNumber = std::move(card.seriesHierarchySeasonNumber);
    entry.card.seriesHierarchyGroupLabel = std::move(card.seriesHierarchyGroupLabel);
    entry.card.seriesHierarchySortOrder = std::move(card.seriesHierarchySortOrder);
    entry.card.seriesHierarchyEpisodeStart = std::move(card.seriesHierarchyEpisodeStart);
    entry.card.seriesHierarchyEpisodeEnd = std::move(card.seriesHierarchyEpisodeEnd);
    entry.card.seriesHierarchyRevision = std::move(card.seriesHierarchyRevision);
}

// Proves the card against the same row it was projected from; no extra read.
template <typename Request, typename Card>
bool addPublicNativeMatchProof(const Request& request,
    const VdrRecording& recording, Card& card)
{
    if (!request.nativeMatch) return true;
    card.nativeMatchProof = publicRecordingNativeMatchProof(
        request.backendId, card.recordingId, recording.backendNativeId);
    return !card.nativeMatchProof.empty();
}

// The existing settings service owns persisted selections and image validation.
using PublicSeriesCovers = std::map<std::string, SeriesArtworkCoverOverride>;

SeriesArtworkBackendSettingsService* publicSeriesCoverService(
    const std::vector<std::unique_ptr<BackendRuntimeContext>>& contexts,
    const std::string& backendId)
{
    for (const auto& context : contexts)
        if (context->backendId == backendId)
            return context->epgSeriesArtworkSettingsService.get();
    return nullptr;
}

PublicSeriesCovers publicSeriesCovers(
    SeriesArtworkBackendSettingsService* service, const std::string& backendId)
{
    PublicSeriesCovers result;
    if (service)
        for (const auto& cover : service->get(backendId).coverOverrides)
            for (const auto& group : PublicSeriesGroupKey::coverKeys(backendId, cover.seriesKey))
                result.insert_or_assign(group, cover);
    return result;
}

PublicSeriesCovers::const_iterator publicSeriesCoverFor(
    const PublicSeriesCovers& covers, const PublicGenreRecordingItem& card)
{
    if (card.seriesGroupKey.empty()) return covers.end();
    auto found = covers.find(card.seriesGroupKey);
    if (found != covers.end()) return found;
    for (const auto& alias : card.seriesCoverGroupKeys)
    {
        found = covers.find(alias);
        if (found != covers.end()) return found;
    }
    return covers.end();
}

std::string publicSeriesCoverArtworkId(const std::string& backendId,
    const SeriesArtworkCoverOverride& cover)
{
    const auto key = PublicSeriesGroupKey::fromLegacy(backendId,
        "series-cover-artwork/1\n" + cover.seriesKey + "\n" +
        std::to_string(cover.revision) + "\n" + cover.posterUrl + "\n" +
        cover.providerId + "\n" + cover.externalNamespace + "\n" +
        cover.externalId + "\n" + cover.posterReference);
    return key.empty() ? std::string{} : "sc1_" + key.substr(4);
}

bool searchCasReplayMatches(
    const std::string& canonical,
    const std::string& action,
    const std::string& backendId,
    const std::string& publicId,
    const std::string& revision,
    const std::string& query)
{
    constexpr const char* prefix = "searchtimer-native-cas-evidence/1|";
    std::size_t pos = std::char_traits<char>::length(prefix);
    if (canonical.compare(0U, pos, prefix) != 0) return false;
    std::array<std::string, 7> fields;
    for (auto& field : fields)
    {
        if (pos >= canonical.size()) return false;
        std::size_t size = 0U;
        const auto start = pos;
        while (pos < canonical.size() && canonical[pos] >= '0' &&
               canonical[pos] <= '9')
        {
            const std::size_t digit =
                static_cast<std::size_t>(canonical[pos++] - '0');
            if (size > (16384U - digit) / 10U) return false;
            size = size * 10U + digit;
        }
        if (pos == start || pos >= canonical.size() ||
            canonical[pos++] != ':' || size >= canonical.size() - pos)
            return false;
        field = canonical.substr(pos, size);
        pos += size;
        if (canonical[pos++] != '|') return false;
    }
    if (pos != canonical.size() || fields[0] != action ||
        fields[1] != backendId || fields[2] != publicId ||
        fields[5] != revision)
        return false;
    if (action != "update") return fields[6].empty() && query.empty();
    const auto first = fields[6].find(':');
    if (first == std::string::npos || fields[6].substr(0U, first) != fields[3])
        return false;
    const auto second = fields[6].find(':', first + 1U);
    return second != std::string::npos &&
        fields[6].substr(first + 1U, second - first - 1U) == query;
}

// Serialize Suite's own SearchTimer management. External epgsearch writers
// are not covered: stock epgsearch has no atomic generation/revision CAS.
std::mutex stockSearchTimerMutex;

std::int64_t stockSearchTimerNow()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string sha256Hex(const std::string& value)
{
    std::array<unsigned char, SHA256_DIGEST_LENGTH> digest{};
    if (!SHA256(reinterpret_cast<const unsigned char*>(value.data()),
                value.size(), digest.data())) return {};
    constexpr char hex[] = "0123456789abcdef";
    std::string out;
    for (const auto byte : digest)
    {
        out += hex[byte >> 4U];
        out += hex[byte & 15U];
    }
    return out;
}

std::string stockSearchTimerRevision(const std::string& publicId,
    const std::string& raw)
{
    const auto hash = sha256Hex(
        "searchtimer-stock-revision-v1|" + publicId + "|" + raw);
    return hash.empty() ? std::string{} : "sr_" + hash.substr(0U, 32U);
}

enum class StockSearchTimerObservationStatus { unavailable, notFound, ok };
struct StockSearchTimerObservation
{
    StockSearchTimerObservationStatus status =
        StockSearchTimerObservationStatus::unavailable;
    std::string nativeId;
    std::optional<vdrsuite::agent::EpgsearchStockRule> rule;
    std::string revision;
};

bool stockSearchTimerMissing(const vdrsuite::agent::SuiteBridgeCommandReply& reply,
    const std::string& nativeId)
{
    return reply.transportSucceeded() && reply.replyCode == 901 &&
        reply.payload == "search id " + nativeId + " not defined";
}

StockSearchTimerObservation observeStockSearchTimer(
    BackendRuntimeContext& runtime, PublicSearchTimerIdentityRepository& identities,
    const std::string& publicId)
{
    StockSearchTimerObservation out;
    if (!runtime.searchTimerAdapter || !runtime.suiteBridgeTransport) return out;
    // Reconcile the complete RESTfulAPI catalogue before resolving any
    // numeric ID. The stock observation then covers all native settings.
    const auto catalogue = runtime.searchTimerAdapter->list(
        SearchTimerQuery::byBackend(runtime.backendId));
    if (!catalogue.available() ||
        catalogue.totalCount() != catalogue.returnedCount()) return out;
    const auto ids = identities.reconcileAuthoritativeSnapshot(
        runtime.backendId, catalogue.items());
    if (!ids || ids->size() != catalogue.items().size()) return out;
    const auto pos = std::find(ids->begin(), ids->end(), publicId);
    if (pos == ids->end())
    {
        out.status = StockSearchTimerObservationStatus::notFound;
        return out;
    }
    const auto& timer = catalogue.items()[static_cast<std::size_t>(
        std::distance(ids->begin(), pos))];
    out.nativeId = timer.backendNativeId();
    const auto reply = runtime.suiteBridgeTransport->readStockSearchTimer(out.nativeId);
    if (stockSearchTimerMissing(reply, out.nativeId))
    {
        out.status = StockSearchTimerObservationStatus::notFound;
        return out;
    }
    if (!reply.transportSucceeded() || reply.replyCode != 900) return out;
    out.rule = vdrsuite::agent::EpgsearchStockRule::parse(out.nativeId, reply.payload);
    if (!out.rule || out.rule->query() != timer.query() ||
        timer.state() == SearchTimerState::Unknown ||
        out.rule->active() != timer.isActive()) return out;
    out.revision = stockSearchTimerRevision(publicId, out.rule->text());
    if (!out.revision.empty()) out.status = StockSearchTimerObservationStatus::ok;
    return out;
}

std::string stockSearchTimerRequestPayload(
    const PublicSearchTimerNativeMutationRequest& request, const std::string& action)
{
    std::string data = "searchtimer-stock-operation/1|";
    for (const auto* value : {&action, &request.backendId,
            &request.publicSearchTimerId, &request.ifMatch, &request.query})
        data += std::to_string(value->size()) + ":" + *value + "|";
    // No suffix for historic query-only requests: preserve their fingerprints.
    for (const auto& [key, value] : request.settings)
        data += std::to_string(key.size()) + ":" + key + "|" +
            std::to_string(value.size()) + ":" + value + "|";
    return data;
}

class SearchTimerCurrentBackendGeneration final :
    public ISearchTimerBackendGenerationAuthority
{
public:
    explicit SearchTimerCurrentBackendGeneration(
        BackendAgentRepository& agents)
        : agents_(agents) {}

    std::optional<std::uint64_t> currentGeneration(
        const std::string& backendId) const override
    {
        // A slow inventory/readback can outlive the lease at HTTP admission.
        // Recheck current wall time at EVERY dispatch generation probe.
        const auto now = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        const auto agent = agents_.findAgentForBackend(backendId);
        if (!agent || agent->revoked || agent->incompatible ||
            agent->backendGeneration == 0U ||
            agent->leaseExpiresAt <= now)
            return std::nullopt;
        return agent->backendGeneration;
    }
private:
    BackendAgentRepository& agents_;
};
} // namespace

std::string DaemonRuntime::trustedMediaToolsHandlerDigest(
    const std::string& backendId, std::int64_t now) const
{
    if (now <= 0 || backendId.empty() || !backendAgentRepository_ ||
        !mediaImportCatalog_)
        return {};
    const auto agent = backendAgentRepository_->findAgentForBackend(backendId);
    if (!agent) return {};
    using namespace vdrsuite::addons;
    const auto approval = readRootMediaToolsApproval("/", backendId);
    if (mediaImportCatalog_->matchesIndependentCoreApproval(
            *agent, backendId, now, approval))
        return approval.sha256;
    if (approval.status != RootApprovalStatus::missing && !approval.approved())
        return {}; // explicit scoped revocation or unsafe record
    // Core independently reads its own distribution-installed package.
    // The authenticated Agent must report the same package version and
    // digest; a different remote build still needs independently supplied
    // scoped evidence. No remote checksum can manufacture local trust.
    const auto package = readRootMediaToolsApproval("/");
    if (package.origin == InstallOrigin::package &&
        mediaImportCatalog_->matchesIndependentCoreApproval(
            *agent, backendId, now, package))
        return package.sha256;
    return {};
}

bool DaemonRuntime::trustedMediaToolsProvider(
    const std::string& backendId, std::int64_t now) const
{
    return !trustedMediaToolsHandlerDigest(backendId, now).empty();
}

bool DaemonRuntime::tryReconcileMediaShrinkStage(
    const BackendAgentCommandAssignment& assignment,
    const BackendAgentCommandResult& result,
    std::int64_t now, std::string* diagnostic)
{
    if (diagnostic) diagnostic->clear();
    const auto fail = [diagnostic](const char* reason) {
        if (diagnostic) *diagnostic = reason;
        return false;
    };
    using namespace vdrsuite::mediatools;
    using State = vdrsuite::operations::MutationOperationState;
    // A durable "starting/outcome_unknown" result can have no review ID
    // even though the worker completed and wrote its private Core marker.
    // Neither case authorizes a second execution: only a full independent
    // recording/candidate readback may advance the original Operation.
    const bool agentReview =
        result.dispatchState == "accepted_by_executor" &&
        result.errorCategory == "none" &&
        validShrinkReviewEvidence(assignment, result.resultEvidence);
    const bool unreportedReview =
        shrinkUnknownStageAllowsPrivateReadback(result);
    if (!mediaShrinkPlanRuntime_ || !mutationOperationRepository_ ||
        !mediaShrinkReviewRepository_ || !backendAgentCommandRepository_ ||
        assignment.commandType != kMediaShrinkStageCommandType ||
        result.commandId != assignment.commandId ||
        result.requestFingerprint != assignment.requestFingerprint ||
        result.resultCategory != "outcome_unknown" ||
        result.verificationState != "outcome_unknown" ||
        result.retryClassification != "reconcile_only" ||
        (!agentReview && !unreportedReview) || now <= 0)
        return fail("agent_result_not_eligible_for_recovery");
    const auto persisted = backendAgentCommandRepository_->resultForCommand(
        assignment.commandId);
    if (!persisted ||
        backendAgentCommandResultIdentity(*persisted) !=
            backendAgentCommandResultIdentity(result))
        return fail("durable_agent_result_identity_missing");
    const auto selected = mutationOperationRepository_->findById(
        assignment.operationId);
    if (!selected.ok()) return fail("original_operation_not_found");
    const auto& op = selected.operation;
    if (op.operationId != assignment.operationId ||
        op.backendId != assignment.backendId ||
        op.backendGeneration != assignment.backendGeneration ||
        op.actionFamily != "media.shrink.stage" ||
        op.resourceType != "Recording" ||
        !shrinkOpaqueId(op.resourceId, "rec_") ||
        (op.state != State::outcomeUnknown &&
         op.state != State::succeeded))
        return fail("original_operation_identity_or_state_mismatch");
    if (op.state == State::outcomeUnknown &&
        op.resultReference !=
            "agent.media.shrink:" + assignment.commandId)
        return fail("original_operation_reference_mismatch");
    if (op.state == State::succeeded &&
        !shrinkOpaqueId(op.resultReference, "shk_"))
        return fail("verified_operation_has_invalid_review");
    // This is readback of the ORIGINAL immutable operation, not admission
    // of a new mutation. A restarted Agent can have a newer generation, or
    // be briefly offline, while the completed candidate still belongs to
    // the old assignment. Never require a current-generation Stage grant to
    // verify existing private bytes: require the recorded Agent result,
    // exact Core-bound marker and independently validated source instead.
    NativeProcessRunner runner(std::chrono::seconds(120));
    const auto verified = agentReview
        ? mediaShrinkPlanRuntime_->verifyStagedCandidate(
            op.actorId, op.backendId, op.resourceId, op.operationId,
            op.expectedResourceFingerprint, op.backendGeneration,
            result.resultEvidence, runner, diagnostic)
        : mediaShrinkPlanRuntime_->recoverStagedCandidate(
            op.actorId, op.backendId, op.resourceId, op.operationId,
            op.expectedResourceFingerprint, op.backendGeneration, runner,
            diagnostic);
    if (!verified) {
        if (diagnostic && diagnostic->empty())
            *diagnostic = "private_stage_verification_failed";
        return false;
    }
    if (op.state == State::succeeded &&
        op.resultReference != verified->reviewId)
        return fail("verified_review_reference_conflict");
    if (op.state != State::succeeded) {
        const auto advanced = mutationOperationRepository_->transition(
            op.operationId, op.operationRevision, op.state,
            State::succeeded, verified->reviewId, now);
        if (!advanced.ok()) return fail("operation_transition_failed");
    }
    const auto review = mediaShrinkReviewRepository_->registerStaged(
        verified->reviewId, op.operationId);
    const bool registered = review.ok() ||
        review.status == vdrsuite::addons::MediaShrinkReviewStatus::replayed;
    // The original actor-owned operation SSE stream is the notification
    // channel. Never require a refresh button or a second operation.
    if (registered && deviceLiveEventHub_)
        deviceLiveEventHub_->publishOperation(op.operationId);
    if (!registered) return fail("review_registration_failed");
    return true;
}

bool DaemonRuntime::initialize()
{
    std::cout << "vdr-suite-daemon runtime initializing" << std::endl;
    std::cout << "database path: " << config_.databasePath() << std::endl;

    if (!database_.open(config_.databasePath())) {
        std::cerr << "failed to open database" << std::endl;
        return false;
    }

    std::cout << "database opened" << std::endl;

    mutationOperationRepository_ =
        std::make_unique<vdrsuite::operations::MutationOperationRepository>(
            database_);
    if (!mutationOperationRepository_->ensureSchema())
    {
        std::cerr
            << "failed to initialize mutation operation schema"
            << std::endl;
        return false;
    }
    mutationOperationReadService_ =
        std::make_unique<vdrsuite::operations::MutationOperationReadService>(
            *mutationOperationRepository_);
    mediaShrinkReviewRepository_ =
        std::make_unique<vdrsuite::addons::MediaShrinkReviewRepository>(
            database_, *mutationOperationRepository_);
    if (!mediaShrinkReviewRepository_->ensureSchema()) {
        std::cerr << "failed to initialize HEVC review binding schema"
                  << std::endl;
        return false;
    }

    std::cout
        << "mutation operation read runtime initialized"
        << std::endl;

    timerIntentRepository_ =
        std::make_unique<vdrsuite::timers::TimerIntentRepository>(
            database_);
    if (!timerIntentRepository_->ensureSchema())
    {
        std::cerr
            << "failed to initialize TimerIntent schema"
            << std::endl;
        return false;
    }

    timerAssignmentRepository_ =
        std::make_unique<vdrsuite::timers::TimerAssignmentRepository>(
            database_);
    if (!timerAssignmentRepository_->ensureSchema())
    {
        std::cerr
            << "failed to initialize TimerAssignment schema"
            << std::endl;
        return false;
    }
    nativeTimerBindingRepository_ =
        std::make_unique<vdrsuite::timers::NativeTimerBindingRepository>(
            database_);
    if (!nativeTimerBindingRepository_->ensureSchema())
    {
        std::cerr
            << "failed to initialize NativeTimerBinding schema"
            << std::endl;
        return false;
    }

    timerAssignmentReadService_ =
        std::make_unique<vdrsuite::timers::TimerAssignmentReadService>(
            *timerAssignmentRepository_);
    timerAssignmentFulfillmentService_ =
        std::make_unique<vdrsuite::timers::TimerAssignmentFulfillmentService>(
            *timerAssignmentRepository_,
            *nativeTimerBindingRepository_);

    nativeTimerCreateOperationPreparationService_ =
        std::make_unique<
            vdrsuite::timers::NativeTimerCreateOperationPreparationService>(
                *timerIntentRepository_,
                *timerAssignmentRepository_,
                *mutationOperationRepository_);
    nativeTimerCreateAdmissionService_ =
        std::make_unique<
            vdrsuite::timers::NativeTimerCreateAdmissionService>(
                database_,
                *timerAssignmentRepository_,
                *mutationOperationRepository_,
                *timerAssignmentFulfillmentService_,
                *nativeTimerCreateOperationPreparationService_);
    nativeTimerCreateDispatchService_ =
        std::make_unique<vdrsuite::timers::NativeTimerCreateDispatchService>(
            *mutationOperationRepository_);
    nativeTimerDeleteDispatchService_ =
        std::make_unique<vdrsuite::timers::NativeTimerDeleteDispatchService>(
            *mutationOperationRepository_, *nativeTimerBindingRepository_);
    nativeTimerModifyDispatchService_ =
        std::make_unique<vdrsuite::timers::NativeTimerModifyDispatchService>(
            *mutationOperationRepository_, *nativeTimerBindingRepository_);
    nativeTimerModifyReadbackVerificationService_ =
        std::make_unique<vdrsuite::timers::NativeTimerModifyReadbackVerificationService>(
            *nativeTimerBindingRepository_);
    nativeTimerModifyOperationCompletionService_ =
        std::make_unique<vdrsuite::timers::NativeTimerModifyOperationCompletionService>(
            *mutationOperationRepository_, *nativeTimerBindingRepository_);
    nativeTimerAbsenceReadbackVerificationService_ =
        std::make_unique<vdrsuite::timers::NativeTimerAbsenceReadbackVerificationService>(
            *nativeTimerBindingRepository_);
    nativeTimerDeleteOperationCompletionService_ =
        std::make_unique<vdrsuite::timers::NativeTimerDeleteOperationCompletionService>(
            *mutationOperationRepository_, *nativeTimerBindingRepository_);
    nativeTimerCreateReadbackVerificationService_ =
        std::make_unique<
            vdrsuite::timers::NativeTimerCreateReadbackVerificationService>(
                *nativeTimerBindingRepository_);
    nativeTimerCreateOperationCompletionService_ =
        std::make_unique<
            vdrsuite::timers::NativeTimerCreateOperationCompletionService>(
                *mutationOperationRepository_,
                *timerAssignmentRepository_,
                *nativeTimerBindingRepository_);

    std::cout
        << "TimerAssignment read, fulfillment, atomic native Timer CREATE admission, preparation and reconciliation runtime initialized"
        << std::endl;

    if (!RecordingSeriesHierarchyApiRuntime::instance().configured() &&
        !RecordingSeriesHierarchyApiRuntime::instance().configure(database_))
    {
        std::cerr
            << "failed to initialize recording Series hierarchy override runtime"
            << std::endl;
        return false;
    }

    std::cout
        << "recording Series hierarchy override runtime initialized"
        << std::endl;


    jobRepository_ = std::make_unique<JobRepository>(database_);
    recordingRepository_ = std::make_unique<RecordingRepository>(database_);
    publicRecordingIdentities_ =
        std::make_unique<PublicRecordingIdentityRepository>(database_);
    if (!publicRecordingIdentities_->ensureSchema())
    {
        std::cerr << "failed to initialize public Recording identities"
                  << std::endl;
        return false;
    }
    publicSearchTimerIdentities_ =
        std::make_unique<PublicSearchTimerIdentityRepository>(database_);
    if (!publicSearchTimerIdentities_->ensureSchema())
    {
        std::cerr << "failed to initialize public SearchTimer identities"
                  << std::endl;
        return false;
    }
    metadataRepository_ = std::make_unique<MetadataRepository>(database_);
    jobDashboardService_ = std::make_unique<JobDashboardService>(*jobRepository_);
    recordingDashboardService_ = std::make_unique<RecordingDashboardService>(*recordingRepository_, *metadataRepository_);
    dashboardFacade_ = std::make_unique<DashboardFacade>(*jobDashboardService_, *recordingDashboardService_);
    dashboardJsonSerializer_ = std::make_unique<DashboardJsonSerializer>();
    dashboardController_ = std::make_unique<DashboardController>(*dashboardFacade_, *dashboardJsonSerializer_);
    jobsController_ = std::make_unique<JobsController>(*jobRepository_);
    recordingsController_ = std::make_unique<RecordingsController>(*recordingRepository_);
    metadataController_ = std::make_unique<MetadataController>(*metadataRepository_);

    std::cout << "REST controller runtime initialized" << std::endl;

    BackendNode defaultBackend;
    defaultBackend.backendId = "default";
    defaultBackend.backendName = "Default VDR";
    defaultBackend.backendType = "restfulapi";
    defaultBackend.connection.enabled = true;
    defaultBackend.connection.mode = config_.vdrMode();
    defaultBackend.connection.host = config_.vdrHost();
    defaultBackend.connection.port = config_.vdrPort();
    defaultBackend.enabled = true;
    defaultBackend.online = true;
    defaultBackend.capabilities = VdrCapabilitySet::snapshotReadOnly();

    backendRegistry_.addBackend(defaultBackend);
    backendRegistryService_ = std::make_unique<BackendRegistryService>(backendRegistry_);
    backendAccessPolicy_ = std::make_unique<BackendAccessPolicy>();
    backendRegistryJsonSerializer_ = std::make_unique<BackendRegistryJsonSerializer>();
    backendRegistryController_ = std::make_unique<BackendRegistryController>(*backendRegistryService_, *backendRegistryJsonSerializer_);

    backendAgentIdentityRepository_ =
        std::make_unique<SecurityIdentityRepository>(database_);
    backendAgentProvisioningRepository_ =
        std::make_unique<SecurityIdentityProvisioningRepository>(database_);
    backendAgentCredentialVerifierRepository_ =
        std::make_unique<CredentialVerifierRepository>(database_);
    backendAgentAccountabilityRepository_ =
        std::make_unique<AccountabilityEventRepository>(database_);
    backendAgentRepository_ =
        std::make_unique<BackendAgentRepository>(database_);
    backendAgentCommandRepository_ =
        std::make_unique<BackendAgentCommandRepository>(database_);
    backendAgentCommandReservationRepository_ =
        std::make_unique<BackendAgentCommandReservationRepository>(database_);

    if (!backendAgentIdentityRepository_->ensureSchema() ||
        !backendAgentCredentialVerifierRepository_->ensureSchema() ||
        !backendAgentAccountabilityRepository_->ensureSchema() ||
        !backendAgentRepository_->ensureSchema() ||
        !backendAgentCommandRepository_->ensureSchema() ||
        !backendAgentCommandReservationRepository_->ensureSchema()) {
        std::cerr << "failed to initialize Backend Agent control-plane schema" << std::endl;
        return false;
    }

    // Poll Command delivery independently from the main busy SQLite handle:
    // the cache/genre worker can occupy that connection for >1 second even
    // while an idle command poll needs only BEGIN/SELECT/COMMIT. The existing
    // per-file transaction lease still serializes all writers.
    if (!backendAgentCommandPollDatabase_.open(config_.databasePath())) {
        std::cerr << "failed to open Backend Agent command poll connection"
                  << std::endl;
        return false;
    }
    backendAgentCommandPollRepository_ =
        std::make_unique<BackendAgentCommandRepository>(
            backendAgentCommandPollDatabase_);

    // Share the existing durable tables but not the busy main sqlite3 handle.
    // These repositories perform SELECTs only; mutations stay on database_.
    if (!backendAgentAuthReadDatabase_.open(config_.databasePath()) ||
        !backendAgentAuthReadDatabase_.execute("PRAGMA query_only=ON;")) {
        std::cerr << "failed to open Backend Agent authentication read connection"
                  << std::endl;
        return false;
    }
    backendAgentAuthReadRepository_ =
        std::make_unique<BackendAgentRepository>(backendAgentAuthReadDatabase_);
    backendAgentAuthReadVerifierRepository_ =
        std::make_unique<CredentialVerifierRepository>(backendAgentAuthReadDatabase_);
    backendAgentAuthReadIdentityRepository_ =
        std::make_unique<SecurityIdentityRepository>(backendAgentAuthReadDatabase_);

    // Heartbeat must not use the main sqlite3 handle occupied by EPG/genre
    // warmup. Keep the same durable rows, writer lease and audit semantics.
    if (!backendAgentHeartbeatDatabase_.open(config_.databasePath())) {
        std::cerr << "failed to open Backend Agent heartbeat connection"
                  << std::endl;
        return false;
    }
    backendAgentHeartbeatRepository_ =
        std::make_unique<BackendAgentRepository>(backendAgentHeartbeatDatabase_);
    backendAgentHeartbeatAccountabilityRepository_ =
        std::make_unique<AccountabilityEventRepository>(
            backendAgentHeartbeatDatabase_);

    humanAccountRepository_ =
        std::make_unique<HumanAccountRepository>(database_);
    if (!humanAccountRepository_->ensureSchema())
    {
        std::cerr
            << "failed to initialize Human Account schema"
            << std::endl;
        return false;
    }
    firstAdminBootstrapRepository_ =
        std::make_unique<FirstAdminBootstrapRepository>(database_);
    if (!firstAdminBootstrapRepository_->ensureSchema())
    {
        std::cerr
            << "failed to initialize first-admin bootstrap schema"
            << std::endl;
        return false;
    }

    humanAccountReadService_ =
        std::make_unique<HumanAccountReadService>(
            *humanAccountRepository_);

    std::cout
        << "Human Account read and first-admin bootstrap persistence "
           "runtime initialized"
        << std::endl;

    backendAgentNativeTimerDeleteAssignmentService_ =
        std::make_unique<vdrsuite::agent::BackendAgentNativeTimerDeleteAssignmentService>(
            *backendAgentCommandRepository_, *backendAgentRepository_);
    backendAgentNativeTimerModifyAssignmentService_ =
        std::make_unique<vdrsuite::agent::BackendAgentNativeTimerModifyAssignmentService>(
            *backendAgentCommandRepository_, *backendAgentRepository_);
    backendAgentNativeTimerCreateReservationService_ =
        std::make_unique<
            vdrsuite::agent::BackendAgentNativeTimerCreateReservationService>(
                *backendAgentCommandRepository_,
                *backendAgentCommandReservationRepository_,
                *backendAgentRepository_);
    backendAgentNativeTimerCreateActivationService_ =
        std::make_unique<
            vdrsuite::agent::BackendAgentNativeTimerCreateActivationService>(
                *mutationOperationRepository_,
                *backendAgentCommandReservationRepository_,
                *backendAgentCommandRepository_);

    backendAgentLifecycleService_ =
        std::make_unique<BackendAgentLifecycleService>(
            database_,
            *backendAgentRepository_,
            *backendRegistryService_,
            *backendAgentProvisioningRepository_,
            *backendAgentIdentityRepository_,
            *backendAgentCredentialVerifierRepository_,
            *backendAgentAccountabilityRepository_,
            backendAgentHeartbeatRepository_.get(),
            backendAgentHeartbeatAccountabilityRepository_.get(),
            BackendAgentLifecycleService::OsdAuthorityReaders{
                *backendAgentAuthReadRepository_, *backendAgentAuthReadIdentityRepository_});
    // Embedded maintenance runs on the listener tick as well. Reuse the
    // existing heartbeat connection, not the cache/genre worker's handle.
    embeddedBackendLifecycleService_ =
        std::make_unique<EmbeddedBackendLifecycleService>(backendAgentHeartbeatDatabase_);
    if (!embeddedBackendLifecycleService_->ensureSchema()) {
        std::cerr << "failed to initialize embedded backend lifecycle schema"
                  << std::endl;
        return false;
    }
    // Command delivery only reads Agent identity/binding state; keep those
    // lookups off the busy primary connection, just like HTTP authentication.
    // Command transactions and accountability writes still use their owners.
    backendAgentCommandDeliveryService_ =
        std::make_unique<BackendAgentCommandDeliveryService>(
            *backendAgentCommandRepository_,
            *backendAgentAuthReadRepository_,
            *backendAgentAccountabilityRepository_,
            backendAgentCommandPollRepository_.get());

    backendAgentCommandDeliveryService_->setRecordingEditingResultPublished(
        [](const BackendAgentCommandAssignment& assignment) {
            if (assignment.commandType == vdrsuite::agent::kBackendAgentRecordingCutCommandType) {
                notifyDaemonRecordingCutChanged(assignment.backendId);
                requestDaemonRecordingCutReconciliation(assignment.backendId);
            } else if (assignment.commandType == vdrsuite::agent::kBackendAgentRecordingMarksModifyCommandType) {
                notifyDaemonRecordingMarksChanged(assignment.backendId);
                requestDaemonRecordingMarksReconciliation(assignment.backendId);
            }
        });

    // A6: bind the real Core operation and effective grant authorities at
    // the Agent receipt boundary. This does not advertise or execute Media
    // Tools: the production Agent still injects no Media Import executor.
    mediaImportGrantRepository_ =
        std::make_unique<SecurityPermissionGrantRepository>(database_);
    if (!mediaImportGrantRepository_->ensureSchema())
        return false;
    mediaImportActivationIntents_ =
        std::make_unique<vdrsuite::addons::AddonActivationIntentRepository>(
            database_);
    if (!mediaImportActivationIntents_->ensureSchema())
        return false;
    mediaImportOperationFence_ =
        std::make_unique<vdrsuite::addons::MediaImportOperationFence>(
            *mutationOperationRepository_, *backendAgentIdentityRepository_,
            *mediaImportGrantRepository_, *backendAgentRepository_,
            *backendAgentCommandRepository_, *backendRegistryService_,
            *backendAccessPolicy_, *mediaImportActivationIntents_,
            [this](const std::string& backendId, std::int64_t now) {
                return trustedMediaToolsHandlerDigest(backendId, now);
            });
    mediaShrinkOperationFence_ =
        std::make_unique<vdrsuite::addons::MediaShrinkOperationFence>(
            *mutationOperationRepository_, *backendAgentIdentityRepository_,
            *mediaImportGrantRepository_, *backendAgentRepository_,
            *backendAgentCommandRepository_, *backendRegistryService_,
            *backendAccessPolicy_, *mediaImportActivationIntents_,
            *mediaShrinkReviewRepository_,
            [this](const std::string& backendId, std::int64_t now) {
                return trustedMediaToolsHandlerDigest(backendId, now);
            });
    backendAgentCommandDeliveryService_->setMediaShrinkReceiptFenceCheck(
        [this](const BackendAgentCommandAssignment& assignment,
               const BackendAgentCommandReceipt& receipt,
               std::string& reason)
        {
            if (!mediaShrinkOperationFence_) {
                reason = "media_shrink_operation_fence_unavailable";
                return false;
            }
            const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            return mediaShrinkOperationFence_->check(
                assignment, receipt, now, reason);
        });
    backendAgentCommandDeliveryService_->setMediaShrinkResultApply(
        [this](const BackendAgentCommandAssignment& assignment,
               const BackendAgentCommandResult& result,
               std::string& reason)
        {
            if (!mediaShrinkOperationFence_) {
                reason = "media_shrink_operation_fence_unavailable";
                return false;
            }
            const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            const bool committed = mediaShrinkOperationFence_->applyResult(
                assignment, result, now, reason);
            if (committed &&
                assignment.commandType ==
                    vdrsuite::mediatools::kMediaShrinkStageCommandType)
                (void)tryReconcileMediaShrinkStage(
                    assignment, result, now);
            if (committed &&
                assignment.commandType ==
                    vdrsuite::mediatools::kMediaShrinkPublishCommandType)
                recordingCacheRefreshQueue_.request(assignment.backendId);
            // Failure or unavailable readback keeps the canonical Operation
            // outcomeUnknown and does not requeue the destructive command.
            return committed;
        });
    // Agent receipts remain unverified until a separate candidate readback
    // or a successfully committed native Recording cache reconciliation.
    // A complete inventory prunes persisted previews during the heartbeat.
    // Avoid waiting on the main connection while holding the catalog mutex.
    mediaImportCatalog_ = std::make_unique<BackendAgentMediaImportCatalog>(
        backendAgentHeartbeatDatabase_);
    mediaImportCatalog_->sourcesObserved = [this](
        const std::string& backend, const std::vector<std::string>& ids,
        std::int64_t observedAt) {
        if (!mediaImportOperationFence_) return;
        const auto closed = mediaImportOperationFence_->reconcileUnremovedSources(
            backend, ids, observedAt);
        if (closed != 0)
            std::cout << "Media Import deletion closed as not performed: backend="
                      << backend << ", operations=" << closed << std::endl;
    };
    mediaImportCatalog_->unpublishedObserved = [this](
        const std::string& backend, std::uint64_t generation,
        const std::vector<std::string>& proven, std::int64_t observedAt) {
        if (!mediaImportOperationFence_) return std::vector<std::string>{};
        const auto closed = mediaImportOperationFence_->reconcileUnpublishedImports(
            backend, generation, proven, observedAt);
        if (closed != 0)
            std::cout << "Media Import closed as not published: backend="
                      << backend << ", operations=" << closed << std::endl;
        auto requests = mediaImportOperationFence_->unpublishedImportCandidates(
            backend, generation);
        if (mediaImportOperationFence_->recordingReadbackDue(backend, observedAt)) {
            // Ask VDR to re-read, and re-read the inventory ourselves: VDR
            // sends no change event if it already knew the recording.
            requests.push_back("refresh-recordings");
            recordingCacheRefreshQueue_.request(backend);
        }
        return requests;
    };
    mediaImportCatalog_->localAccessKey = [](const std::string& backend) -> std::string {
        namespace paths = vdrsuite::mediatools::paths;
        std::string local;
        if (!vdrsuite::mediatools::local_source_admin::localBackend(local) ||
            backend != local) return {};
        const int dir = paths::stateDirectory(paths::State);
        if (dir < 0) return {};
        const auto report = paths::readReport(dir);
        ::close(dir);
        return report.empty() ? std::string{} : paths::revision(report);
    };
    PublicApiRuntime::instance().registerMediaImportSourceLookup(
        [this](const std::string& actorId, const std::string& backendId)
        {
            using API = PublicApiRuntime;
            API::MediaImportSourceResult result;
            if (!mediaImportCatalog_ || !mediaImportOperationFence_ ||
                !backendAgentRepository_) return result;
            const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            std::string reason;
            // Browsing is not an Agent command. Keep actor/backend grants
            // but never turn a transient lease, capability, provider or
            // activation state into an empty media directory.
            if (!mediaImportOperationFence_->mayBrowseSources(
                    actorId, backendId, reason))
            {
                if (reason == "media_import_actor_revoked" ||
                    reason == "media_import_permission_denied" ||
                    reason == "media_import_backend_unavailable")
                    result.status = API::MediaImportSourceStatus::forbidden;
                return result;
            }
            const auto live = backendAgentRepository_->findAgentForBackend(backendId);
            if (live && mediaImportCatalog_->list(
                    *live, backendId, now, result.ids, result.labels,
                    &result.partial, &result.folders, &result.statuses))
            {
                result.status = API::MediaImportSourceStatus::ok;
                return result;
            }
            // An authenticated Agent observation may remain useful for
            // read-only browsing after its lease/generation expires. Never
            // treat this cached presentation as fresh or as import authority.
            if (mediaImportCatalog_->listLastObserved(
                    backendId, result.ids, result.labels,
                    &result.partial, &result.folders, &result.statuses,
                    &result.scanError))
            {
                result.status = API::MediaImportSourceStatus::ok;
                result.stale = true;
            }
            if (!live || live->revoked || live->incompatible || live->leaseExpiresAt < now) {
                result.scanError = "agent_unavailable";
                result.status = API::MediaImportSourceStatus::ok;
                result.stale = true;
            }
            return result;
        });
    PublicApiRuntime::instance().registerMediaImportPreviewLookup(
        [this](const std::string& actorId, const std::string& backendId,
               const std::string& sourceId, bool refresh, bool cachedFirst)
        {
            using API = PublicApiRuntime;
            API::MediaImportPreviewResult out;
            if (!mediaImportCatalog_ || !mediaImportOperationFence_ ||
                !backendAgentRepository_) return out;
            const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            std::string reason;
            // A source preview is READ-ONLY. A quarantined command from an
            // older Agent generation must not hide the already observed
            // sources or prevent an operator from inspecting a VDR target.
            // Command capability, activation and provider approval remain
            // enforced at actual import/cleanup admission and dispatch.
            if (!mediaImportOperationFence_->mayBrowseSources(
                    actorId, backendId, reason)) {
                if (reason == "media_import_actor_revoked" ||
                    reason == "media_import_permission_denied" ||
                    reason == "media_import_backend_unavailable")
                    out.status = API::MediaImportPreviewStatus::forbidden;
                return out;
            }
            const auto live =
                backendAgentRepository_->findAgentForBackend(backendId);
            if (!live) return out;
            BackendAgentMediaImportCatalog::Preview observed;
            const auto state = mediaImportCatalog_->requestPreview(
                *live, backendId, now, sourceId, observed, refresh, cachedFirst);
            if (state ==
                BackendAgentMediaImportCatalog::PreviewState::denied)
                return out;
            if (state ==
                BackendAgentMediaImportCatalog::PreviewState::pending) {
                out.status = API::MediaImportPreviewStatus::pending;
                return out;
            }
            out.status = API::MediaImportPreviewStatus::ready;
            out.sourceId = observed.sourceId;
            out.inspectionStatus = observed.status;
            out.title = observed.title;
            out.targetFolder = observed.targetFolder;
            out.videoCodec = observed.videoCodec;
            out.sourceBytes = observed.sourceBytes;
            out.availableBytes = observed.availableBytes;
            out.requiredBytes = observed.requiredBytes;
            out.videoReencodeRequired = observed.videoReencodeRequired;
            out.failureCode = observed.failureCode;
            out.nfoOutline = observed.nfoOutline;
            out.nfoPlot = observed.nfoPlot;
            out.nfoYear = observed.nfoYear;
            out.nfoGenre = observed.nfoGenre;
            out.durationSeconds = observed.durationSeconds;
            out.posterDataUri = observed.posterDataUri;
            out.fanartDataUri = observed.fanartDataUri;
            return out;
        });
    PublicApiRuntime::instance().registerMediaImportCapabilityLookup(
        [this](const std::string& actorId, const std::string& backendId)
            -> PublicApiRuntime::MediaImportCapabilityObservation
        {
            if (!mediaImportOperationFence_) return {};
            if (mediaImportOperationFence_->explicitlyDisabledForBrowse(actorId, backendId))
                return {false, true};
            const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            std::string reason;
            return mediaImportOperationFence_->effectiveMediaImportCapability(
                actorId, backendId, now, reason);
        });
    PublicApiRuntime::instance().registerMediaImportRecentLookup(
        [this](const std::string& actor, const std::string& backend) {
            PublicMediaImportRecentResult output;
            if (!mutationOperationRepository_) return output;
            const auto found =
                mutationOperationRepository_->listRecentForActorBackendActionFamily(
                    actor, backend, "media.import", 128U);
            if (!found.ok()) return output;
            const auto live = backendAgentRepository_
                ? backendAgentRepository_->findAgentForBackend(backend)
                : std::nullopt;
            for (const auto& op : found.operations) {
                const auto payload =
                    mutationOperationRepository_->findPayloadByOperationId(
                        op.operationId);
                if (!payload.ok()) return output;
                std::string sourceId;
                vdrsuite::mediatools::MediaImportDecision decision;
                if (!vdrsuite::mediatools::parseMediaImportSelection(
                        payload.payload.payload, sourceId, decision) ||
                    sourceId != op.resourceId) return output;
                PublicMediaImportRecentItem item;
                item.operationId = op.operationId;
                item.backendId = op.backendId;
                item.sourceId = sourceId;
                // Read the exact immutable snapshot already stored for this
                // operation; never search TMDb or match a recording by title.
                const std::string frozen =
                    vdrsuite::mediatools::mediaImportSelectionMetadata(
                        payload.payload.payload);
                vdrsuite::mediatools::ImportConfirmedMetadata selected;
                if (!frozen.empty() &&
                    vdrsuite::mediatools::parseFrozenImportMetadata(
                        frozen, selected)) {
                    if (selected.mediaType == "episode") {
                        const auto padded = [](int number) {
                            return (number < 10 ? std::string("0") : std::string{}) +
                                std::to_string(number);
                        };
                        item.title = selected.seriesTitle + " · S" +
                            padded(selected.seasonNumber) + "E" +
                            padded(selected.episodeNumber) + " · " +
                            selected.title;
                    } else {
                        item.title = selected.title;
                    }
                    if (item.title.size() > 240U) item.title.clear();
                }
                item.state =
                    vdrsuite::operations::mutationOperationStateName(op.state);
                item.requestedAt = op.requestedAt;
                item.historicalRetryOf = vdrsuite::mediatools::mediaImportHistoricalReference(
                    payload.payload.payload);
                if (!item.historicalRetryOf.empty())
                    item.historicalRetryOf = item.historicalRetryOf.substr(0, 35);
                if (op.state == vdrsuite::operations::MutationOperationState::outcomeUnknown &&
                    mediaImportOperationFence_) {
                    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                        std::chrono::system_clock::now().time_since_epoch()).count();
                    const auto reference = op.operationId + ":" + op.operationRevision;
                    if (!mediaImportOperationFence_->historicalRetrySelection(
                            actor, backend, sourceId, reference, now).empty())
                        item.historicalRetry = reference;
                }
                // Job history belongs to the backend id and survives a new
                // Agent or host. Say so for unfinished jobs; delete nothing.
                if ((op.state == vdrsuite::operations::MutationOperationState::outcomeUnknown ||
                     op.state == vdrsuite::operations::MutationOperationState::dispatching) &&
                    backendAgentCommandRepository_ && live) {
                    const auto original =
                        backendAgentCommandRepository_->findAssignmentForOperation(
                            backend, op.operationId,
                            vdrsuite::mediatools::kMediaImportCommandType);
                    if (original) {
                        if (original->agentId != live->agentId)
                            item.agentOrigin = "previous_agent";
                        else if (original->agentInstanceId != live->agentInstanceId ||
                                 original->backendGeneration != live->backendGeneration)
                            item.agentOrigin = "previous_session";
                    }
                }
                // Recognize durable batches by exact closed-form operation
                // idempotency keys; no second source of job truth.
                const auto& key = op.idempotencyKey;
                if (key.size() == 40U &&
                    key.compare(0U, 4U, "mb1_") == 0 &&
                    key[36] == '_' &&
                    std::all_of(key.begin() + 4, key.begin() + 36,
                        [](unsigned char ch) {
                            return (ch >= '0' && ch <= '9') ||
                                   (ch >= 'a' && ch <= 'f');
                        }) &&
                    std::all_of(key.begin() + 37, key.end(),
                        [](unsigned char ch) {
                            return ch >= '0' && ch <= '9';
                        })) {
                    item.batchId = key.substr(0U, 36U);
                    item.batchIndex = std::stoi(key.substr(37U, 3U));
                }
                switch (decision) {
                    case vdrsuite::mediatools::MediaImportDecision::import:
                        break;
                    case vdrsuite::mediatools::MediaImportDecision::local:
                        item.videoDecision = "local"; break;
                    case vdrsuite::mediatools::MediaImportDecision::desktop:
                        item.videoDecision = "desktop"; break;
                    case vdrsuite::mediatools::MediaImportDecision::skip:
                        item.videoDecision = "skip"; break;
                    case vdrsuite::mediatools::MediaImportDecision::release:
                        item.videoDecision = "release"; break;
                    case vdrsuite::mediatools::MediaImportDecision::duplicate:
                        item.videoDecision = "duplicate"; break;
                    case vdrsuite::mediatools::MediaImportDecision::deleteDuplicate:
                        item.videoDecision = "delete_duplicate"; break;
                }
                output.items.push_back(std::move(item));
            }
            output.available = true;
            return output;
        });
    PublicApiRuntime::instance().registerMediaImportAdmission(
        [this](const PublicMediaImportAdmissionRequest& request) {
            return admitMediaImport(request);
        });
    backendAgentCommandDeliveryService_->setMediaImportReceiptFenceCheck(
        [this](const BackendAgentCommandAssignment& assignment,
               const BackendAgentCommandReceipt& receipt,
               std::string& reason)
        {
            if (!mediaImportOperationFence_) {
                reason = "media_import_operation_fence_unavailable";
                return false;
            }
            const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            return mediaImportOperationFence_->check(
                assignment, receipt, now, reason);
        });
    backendAgentCommandDeliveryService_->setMediaImportResultApply(
        [this](const BackendAgentCommandAssignment& assignment,
               const BackendAgentCommandResult& result,
               std::string& reason)
        {
            if (!mediaImportOperationFence_) {
                reason = "media_import_operation_fence_unavailable";
                return false;
            }
            const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            const bool applied = mediaImportOperationFence_->applyResult(
                assignment, result, now, reason);
            // Reuse the existing coalesced, read-only Recording refresh
            // queue. Never spawn another job or mutate VDR from this callback.
            if (applied &&
                vdrsuite::mediatools::validMediaImportResultRecordingEvidence(
                    result.resultEvidence) &&
                result.dispatchState == "accepted_by_executor" &&
                reason == "media_import_result_applied") {
                recordingCacheRefreshQueue_.requestImportReadback(
                    assignment.backendId, assignment.operationId);
                // A concurrent inventory may have verified the operation
                // between applyResult and registration. Close that race.
                const auto current = mutationOperationRepository_->findById(assignment.operationId);
                if (current.ok() && current.operation.state ==
                        vdrsuite::operations::MutationOperationState::succeeded)
                    recordingCacheRefreshQueue_.cancelImportReadback(
                        assignment.backendId, assignment.operationId);
            }
            return applied;
        });
    backendAgentCommandDeliveryService_->setMediaImportCleanupPublished(
        [this](const std::string& operationId) {
            if (deviceLiveEventHub_)
                deviceLiveEventHub_->publishOperation(operationId);
        });
    std::cout << "Backend Agent enrollment, lease and command delivery runtime initialized" << std::endl;

    epgSearchNativeFuzzyCapabilityRepository_ =
        std::make_unique<EpgSearchNativeFuzzyCapabilityRepository>(
            database_);
    epgSearchNativeFuzzyCapabilityDetector_ =
        std::make_unique<EpgSearchNativeFuzzyCapabilityDetector>();
    epgSearchNativeFuzzyCapabilityFreshnessPolicy_ =
        std::make_unique<EpgSearchNativeFuzzyCapabilityFreshnessPolicy>();
    epgSearchNativeFuzzyStartupRestoreService_ =
        std::make_unique<EpgSearchNativeFuzzyStartupRestoreService>(
            *epgSearchNativeFuzzyCapabilityRepository_,
            *epgSearchNativeFuzzyCapabilityDetector_,
            *backendRegistryService_,
            *epgSearchNativeFuzzyCapabilityFreshnessPolicy_);

    const auto nativeFuzzyStartupRestoreSummary =
        epgSearchNativeFuzzyStartupRestoreService_->restoreAllBackends();
    const auto nativeFuzzyStartupRestoreDiagnostics =
        EpgSearchNativeFuzzyStartupRestoreDiagnostics::fromSummary(
            nativeFuzzyStartupRestoreSummary);

    runtimeDiagnosticsService_.recordMeasurement(
        nativeFuzzyStartupRestoreDiagnostics.toRuntimeMeasurement());

    if (nativeFuzzyStartupRestoreDiagnostics.schemaReady) {
        std::cout
            << "EPGSearch native fuzzy persisted capability restore: "
            << "status=" << nativeFuzzyStartupRestoreDiagnostics.status()
            << ", reason=\"" << nativeFuzzyStartupRestoreDiagnostics.reason() << "\""
            << ", backends=" << nativeFuzzyStartupRestoreDiagnostics.backendsSeen
            << ", persisted=" << nativeFuzzyStartupRestoreDiagnostics.persistedResultsFound
            << ", updated=" << nativeFuzzyStartupRestoreDiagnostics.backendsUpdated
            << ", nativeAvailable=" << nativeFuzzyStartupRestoreDiagnostics.nativeFuzzyAvailable
            << ", nativeUnavailable=" << nativeFuzzyStartupRestoreDiagnostics.nativeFuzzyUnavailable
            << ", staleIgnored=" << nativeFuzzyStartupRestoreDiagnostics.staleResultsIgnored
            << std::endl;
    }
    else {
        std::cerr
            << "EPGSearch native fuzzy persisted capability restore skipped: "
            << nativeFuzzyStartupRestoreDiagnostics.reason()
            << std::endl;
    }
    const auto runtimeBackends =
        backendRegistry_.listBackends();

    if (runtimeBackends.empty()) {
        std::cout << "no VDR backends configured" << std::endl;
    }

    snapshotCache_ = std::make_unique<SnapshotCache>();
    snapshotCacheService_ = std::make_unique<SnapshotCacheService>(*snapshotCache_);
    snapshotAccessService_ = std::make_unique<SnapshotAccessService>(*snapshotCacheService_);
    vdrSnapshotReadService_ = std::make_unique<VdrSnapshotReadService>(*snapshotAccessService_);
    vdrSnapshotReadJsonSerializer_ = std::make_unique<VdrSnapshotReadJsonSerializer>();

    backendPollingCoordinator_ = std::make_unique<BackendPollingCoordinator>();
    vdrTimerActionExecutorAdapterRegistry_ = std::make_unique<VdrTimerActionExecutorAdapterRegistry>();
    searchTimerPreviewEpgCache_ = std::make_unique<SearchTimerPreviewEpgCache>();
    searchTimerPreviewEpgCacheRefreshServiceRegistry_ =
        std::make_unique<SearchTimerPreviewEpgCacheRefreshServiceRegistry>();
    // Preserve the established schema initialization and startup outcome.
    epgEventRepository_ = std::make_unique<EpgEventRepository>(database_);
    if (!epgEventRepository_->ensureSchema()) {
        std::cerr << "failed to initialize EPG cache repository schema" << std::endl;
        return false;
    }

    // Isolate EPG refresh transactions on the same state file. No change
    // to the existing repository or file lease. In-memory databases and
    // failed connection setup retain the already initialized repository.
    const std::string epgDatabaseFilename = database_.filename();
    if (!epgDatabaseFilename.empty() &&
        epgEventDatabase_.open(epgDatabaseFilename)) {
        epgEventRepository_ =
            std::make_unique<EpgEventRepository>(epgEventDatabase_);
    } else {
        epgEventDatabase_.close();
    }

    epgArtworkRepository_ = std::make_unique<EpgArtworkRepository>(database_);

    if (!epgArtworkRepository_->ensureSchema()) {
        std::cerr << "failed to initialize EPG artwork repository schema" << std::endl;
        return false;
    }

    epgArtworkPublicJsonSerializer_ =
        std::make_unique<EpgArtworkPublicJsonSerializer>();

    vdrRecordingCacheRepository_ = std::make_unique<VdrRecordingCacheRepository>(database_);

    if (!vdrRecordingCacheRepository_->ensureSchema()) {
        std::cerr << "failed to initialize VDR recording cache repository schema" << std::endl;
        return false;
    }

    // Status checks sit on the critical path of detail, history and artwork.
    // Read committed status from the same state file without waiting for
    // unrelated work on the primary SQLite handle. Keep all catalog writes,
    // schema initialization and browse snapshots with the existing owner.
    const std::string recordingCacheFilename = database_.filename();
    if (!recordingCacheFilename.empty() &&
        recordingCacheStatusReadDatabase_.open(recordingCacheFilename) &&
        recordingCacheStatusReadDatabase_.execute("PRAGMA query_only=ON;")) {
        vdrRecordingCacheRepository_ =
            std::make_unique<VdrRecordingCacheRepository>(
                database_, &recordingCacheStatusReadDatabase_);
    } else {
        recordingCacheStatusReadDatabase_.close();
        std::cerr << "Recording cache status read isolation unavailable; using primary connection"
                  << std::endl;
    }

    epgCacheServiceRegistry_ = std::make_unique<EpgCacheServiceRegistry>();

    for (const BackendNode& runtimeBackend : runtimeBackends) {
        auto backendRuntimeContext =
            createBackendRuntimeContext(runtimeBackend);

        if (backendRuntimeContext->searchTimerPreviewEpgCacheRefreshService) {
            searchTimerPreviewEpgCacheRefreshServiceRegistry_->registerService(
                backendRuntimeContext->backendId,
                *backendRuntimeContext->searchTimerPreviewEpgCacheRefreshService);
        }

        if (backendRuntimeContext->epgCacheService) {
            epgCacheServiceRegistry_->registerService(
                backendRuntimeContext->backendId,
                *backendRuntimeContext->epgCacheService);
        }

        backendPollingCoordinator_->addPollingService(
            backendRuntimeContext->backendId,
            *backendRuntimeContext->pollingService);

        backendRuntimeContexts_.push_back(
            std::move(backendRuntimeContext));
    }

    // Genre runtime has established the existing WAL/NORMAL policy by now.
    // Match its connection-local synchronous setting for cache writes.
    if (epgEventDatabase_.isOpen() &&
        GenreBrowserApiRuntime::instance().configured()) {
        epgEventDatabase_.execute("PRAGMA synchronous=NORMAL;");
    }

    snapshotChangeFeed_ = std::make_unique<SnapshotChangeFeed>();
    snapshotChangeFeedService_ = std::make_unique<SnapshotChangeFeedService>();
    snapshotChangeFeedJsonSerializer_ = std::make_unique<SnapshotChangeFeedJsonSerializer>();

    if (!backendRuntimeContexts_.empty()) {
        pollVdrAndUpdateChangeFeed();
    }

    std::cout << "VDR snapshot runtime initialized" << std::endl;

    vdrOverviewService_ = std::make_unique<VdrOverviewService>(*snapshotAccessService_);
    vdrOverviewJsonSerializer_ = std::make_unique<VdrOverviewJsonSerializer>();
    vdrController_ = std::make_unique<VdrController>(
        *vdrOverviewService_,
        *vdrOverviewJsonSerializer_,
        *vdrSnapshotReadService_,
        *vdrSnapshotReadJsonSerializer_,
        backendRuntimeContexts_.empty()
            ? nullptr
            : backendRuntimeContexts_.front()->service.get());

    vdrController_->setLiveReadScheduler([this](std::function<void()> read) {
        if (!providerPollingAsync_ || backendRuntimeContexts_.empty()) return false;
        return backendPollingCoordinator_->requestForegroundRead(
            backendRuntimeContexts_.front()->backendId, std::move(read),
            [this] { recordingCompletionWakeup_.notify(); });
    });

    if (!backendRuntimeContexts_.empty()) {
        vdrRecordingQueryService_ = std::make_unique<VdrRecordingQueryService>(
            *backendRuntimeContexts_.front()->service,
            vdrRecordingCacheRepository_.get(),
            backendRuntimeContexts_.front()->backendId);
    }
    else {
        std::cerr << "failed to initialize VDR recording query controller: no VDR backend configured" << std::endl;
        return false;
    }

    vdrRecordingQueryResultJsonSerializer_ = std::make_unique<VdrRecordingQueryResultJsonSerializer>();
    vdrRecordingQueryController_ = std::make_unique<VdrRecordingQueryController>(
        *vdrRecordingQueryService_,
        *vdrRecordingQueryResultJsonSerializer_,
        [this](const std::string& backendId)
        {
            return metadataController_
                ->findManualRecordingMetadataForBackend(
                    backendId);
        },
        [this](const std::string& backendId, const std::string& nativeId)
        {
            if (!publicRecordingIdentities_) return std::string{};
            return publicRecordingIdentities_->resolveOrCreate(backendId, nativeId)
                .value_or(std::string{});
        });
    vdrRecordingFolderController_ =
        std::make_unique<VdrRecordingFolderController>(
            *vdrRecordingCacheRepository_,
            [this](
                const std::string& backendId,
                const std::string& backendNativeId)
            {
                const std::string normalizedBackendId =
                    backendId.empty()
                        ? "default"
                        : backendId;

                for (const auto& backendRuntimeContext :
                     backendRuntimeContexts_)
                {
                    if (!backendRuntimeContext ||
                        backendRuntimeContext->backendId !=
                            normalizedBackendId ||
                        !backendRuntimeContext
                             ->recordingMetadataRepository)
                    {
                        continue;
                    }

                    return backendRuntimeContext
                        ->recordingMetadataRepository
                        ->findByBackendNativeId(
                            normalizedBackendId,
                            backendNativeId);
                }

                return VdrRecordingNativeMetadataRecord{};
            });
    vdrRecordingFolderController_->setNativeArtworkLookup(
        [this](const std::string& backendId, const std::string& nativeId,
               bool includePeople)
        {
            return readNativeRecordingArtwork(
                backendId.empty() ? "default" : backendId, nativeId, includePeople);
        });
    vdrRecordingFolderController_->setPublicRecordingIdLookup(
        [this](const std::string& backendId, const std::string& nativeId)
        {
            if (!publicRecordingIdentities_) return std::string{};
            const auto id = publicRecordingIdentities_->resolveOrCreate(backendId, nativeId);
            return id.value_or(std::string{});
        });
    vdrRecordingFolderController_->setPublicRecordingNativeLookup(
        [this](const std::string& backendId, const std::string& publicId)
        {
            if (!publicRecordingIdentities_) return std::string{};
            const auto native = publicRecordingIdentities_->findNativeForPublicId(
                backendId, publicId);
            return native.value_or(std::string{});
        });

    capabilityResolver_ =
        std::make_unique<BackendRegistryCapabilityResolver>(
            *backendRegistryService_,
            "default");
    capabilityReportBuilder_ = std::make_unique<CapabilityReportBuilder>();
    capabilityReportService_ = std::make_unique<CapabilityReportService>(
        "default",
        *capabilityResolver_,
        *capabilityReportBuilder_);
    capabilityReportJsonSerializer_ = std::make_unique<CapabilityReportJsonSerializer>();
    capabilityController_ = std::make_unique<CapabilityController>(
        *capabilityReportService_,
        *capabilityReportJsonSerializer_);

    std::cout << "capability controller runtime initialized" << std::endl;

    if (!backendRuntimeContexts_.empty()) {
        epgQueryService_ = std::make_unique<EpgQueryService>(
            *backendRuntimeContexts_.front()->service);
        epgSearchService_ = std::make_unique<EpgSearchService>();
        epgSearchResultJsonSerializer_ = std::make_unique<EpgSearchResultJsonSerializer>();
        epgController_ = std::make_unique<EpgController>(
            *epgQueryService_,
            *epgSearchService_,
            *epgSearchResultJsonSerializer_);

        std::cout << "EPG controller runtime initialized" << std::endl;
    }
    else {
        std::cout << "EPG controller runtime skipped: no VDR backend configured" << std::endl;
    }

    std::cout << "VDR controller runtime initialized" << std::endl;

    searchTimerService_ = std::make_unique<SearchTimerService>();
    searchTimerResultJsonSerializer_ = std::make_unique<SearchTimerResultJsonSerializer>();

    if (!backendRuntimeContexts_.empty()
        && backendRuntimeContexts_.front()->searchTimerAdapter) {
        // The legacy Browser controller has a single RESTfulAPI client:
        // bind CREATE to its real backend rather than accepting another ID.
        searchTimerCreateService_ =
            std::make_unique<SearchTimerCreateService>(
                backendRuntimeContexts_.front()->backendId);
        searchTimerCreateResultJsonSerializer_ =
            std::make_unique<SearchTimerCreateResultJsonSerializer>();
        searchTimerCreateRequestParser_ =
            std::make_unique<SearchTimerCreateRequestParser>();
        searchTimerUpdateService_ =
            std::make_unique<SearchTimerUpdateService>();
        searchTimerUpdateResultJsonSerializer_ =
            std::make_unique<SearchTimerUpdateResultJsonSerializer>();
        searchTimerUpdateRequestParser_ =
            std::make_unique<SearchTimerUpdateRequestParser>();
        searchTimerDeleteService_ =
            std::make_unique<SearchTimerDeleteService>();
        searchTimerDeleteResultJsonSerializer_ =
            std::make_unique<SearchTimerDeleteResultJsonSerializer>();
        searchTimerDeleteRequestParser_ =
            std::make_unique<SearchTimerDeleteRequestParser>();

        searchTimerCommandExecutor_ =
            std::make_unique<RestfulApiSearchTimerCommandExecutor>(
                *backendRuntimeContexts_.front()->httpClient);
        searchTimerRuntimeMutationPolicyExecutor_ =
            std::make_unique<SearchTimerRuntimeMutationPolicyExecutor>(
                *searchTimerCommandExecutor_, false,
                "searchtimer runtime mutation policy gate is closed");

        searchTimerController_ = std::make_unique<SearchTimerController>(
            *searchTimerService_,
            *searchTimerResultJsonSerializer_,
            *backendRuntimeContexts_.front()->searchTimerAdapter,
            *searchTimerCreateService_,
            *searchTimerCreateResultJsonSerializer_,
            *searchTimerCreateRequestParser_,
            searchTimerUpdateService_.get(),
            searchTimerUpdateResultJsonSerializer_.get(),
            searchTimerUpdateRequestParser_.get(),
            searchTimerDeleteService_.get(),
            searchTimerDeleteResultJsonSerializer_.get(),
            searchTimerDeleteRequestParser_.get());

        std::cout << "SearchTimer controller runtime initialized" << std::endl;
        std::cout << "SearchTimer command executor runtime initialized" << std::endl;
        std::cout << "SearchTimer legacy CREATE/UPDATE/DELETE disabled; use Public API v1" << std::endl;
    }
    else {
        std::cout << "SearchTimer controller runtime skipped: no VDR backend configured" << std::endl;
    }

    if (!backendRuntimeContexts_.empty()
        && backendRuntimeContexts_.front()->httpClient) {
        searchTimerDiscoveryProvider_ =
            std::make_unique<RestfulApiSearchTimerDiscoveryProvider>(
                backendRuntimeContexts_.front()->backendId,
                *backendRuntimeContexts_.front()->httpClient,
                "");
        std::cout << "SearchTimer discovery provider runtime initialized: restfulapi" << std::endl;
    }
    else {
        searchTimerDiscoveryProvider_ =
            std::make_unique<SearchTimerDiscoveryStaticProvider>();
        std::cout << "SearchTimer discovery provider runtime initialized: static fallback" << std::endl;
    }

    searchTimerDiscoveryService_ =
        std::make_unique<SearchTimerDiscoveryService>(
            *searchTimerDiscoveryProvider_);
    searchTimerDiscoveryJsonSerializer_ =
        std::make_unique<SearchTimerDiscoveryJsonSerializer>();
    searchTimerDiscoveryController_ =
        std::make_unique<SearchTimerDiscoveryController>(
            *searchTimerDiscoveryService_,
            *searchTimerDiscoveryJsonSerializer_);

    std::cout << "SearchTimer discovery controller runtime initialized" << std::endl;

    searchTimerAutomationReadOnlyService_ =
        std::make_unique<SearchTimerAutomationReadOnlyService>();
    searchTimerAutomationDryRunResultJsonSerializer_ =
        std::make_unique<SearchTimerAutomationDryRunResultJsonSerializer>();
    searchTimerAutomationPreviewController_ =
        std::make_unique<SearchTimerAutomationPreviewController>(
            *searchTimerAutomationReadOnlyService_,
            *searchTimerAutomationDryRunResultJsonSerializer_);

    std::cout << "SearchTimer automation preview controller runtime initialized" << std::endl;

    searchTimerPreviewEpgCacheRefreshController_ =
        std::make_unique<SearchTimerPreviewEpgCacheRefreshController>(
            *searchTimerPreviewEpgCacheRefreshServiceRegistry_);

    std::cout << "SearchTimer preview EPG cache refresh controller runtime initialized" << std::endl;

    epgCacheController_ = std::make_unique<EpgCacheController>(
        *epgCacheServiceRegistry_,
        *epgArtworkRepository_,
        *epgArtworkPublicJsonSerializer_);

    for (const auto& backendRuntimeContext : backendRuntimeContexts_) {
        if (backendRuntimeContext &&
            backendRuntimeContext->epgScraperMetadataResolver) {
            epgCacheController_->registerScraperMetadataResolver(
                backendRuntimeContext->backendId,
                *backendRuntimeContext->epgScraperMetadataResolver);
        }
    }

    std::cout << "EPG cache controller runtime initialized" << std::endl;

    personResolutionJsonSerializer_ = std::make_unique<PersonResolutionJsonSerializer>();
    personSearchService_ = std::make_unique<PersonSearchService>();
    personQueryResultJsonSerializer_ = std::make_unique<PersonQueryResultJsonSerializer>();
    personController_ = std::make_unique<PersonController>(
        *personResolutionJsonSerializer_,
        *personSearchService_,
        *personQueryResultJsonSerializer_);

    std::cout << "person controller runtime initialized" << std::endl;

    recordingPersonSearchService_ =
        std::make_unique<RecordingPersonSearchService>();

    recordingPersonSearchResultJsonSerializer_ =
        std::make_unique<
            RecordingPersonSearchResultJsonSerializer>();

    std::vector<std::pair<
        std::string,
        VdrRecordingNativeMetadataRepository*>>
        recordingPersonMetadataRepositories;

    for (const auto& backendRuntimeContext :
         backendRuntimeContexts_)
    {
        if (!backendRuntimeContext ||
            !backendRuntimeContext
                 ->recordingMetadataRepository)
        {
            continue;
        }

        recordingPersonMetadataRepositories.emplace_back(
            backendRuntimeContext->backendId,
            backendRuntimeContext
                ->recordingMetadataRepository
                .get());
    }

    RecordingPersonSearchController::PersistentSearch
        persistentRecordingPersonSearch;

    if (!recordingPersonMetadataRepositories.empty())
    {
        VdrRecordingCacheRepository*
            recordingCacheRepository =
                vdrRecordingCacheRepository_.get();

        persistentRecordingPersonSearch =
            [
                recordingPersonMetadataRepositories =
                    std::move(
                        recordingPersonMetadataRepositories),
                recordingCacheRepository
            ](
                const std::string& backendId,
                const PersonQuery& query,
                int limit,
                int offset)
            {
                const std::string normalizedBackendId =
                    backendId.empty()
                        ? "default"
                        : backendId;

                for (const auto& repositoryEntry :
                     recordingPersonMetadataRepositories)
                {
                    if (repositoryEntry.first !=
                        normalizedBackendId)
                    {
                        continue;
                    }

                    VdrRecordingNativePersonSearchService
                        nativeSearchService(
                            *repositoryEntry.second,
                            *recordingCacheRepository);
                    return nativeSearchService.search(
                        normalizedBackendId,
                        query,
                        limit,
                        offset);
                }

                return RecordingPersonSearchResult::empty(
                    limit,
                    offset);
            };
    }

    const bool usesPersistentRecordingPersonSearch =
        static_cast<bool>(
            persistentRecordingPersonSearch);

    recordingPersonSearchController_ =
        std::make_unique<
            RecordingPersonSearchController>(
                *recordingPersonSearchService_,
                *recordingPersonSearchResultJsonSerializer_,
                std::move(
                    persistentRecordingPersonSearch),
                [this](const std::string& backendId, const std::string& nativeId)
                {
                    if (!publicRecordingIdentities_) return std::string{};
                    return publicRecordingIdentities_->resolveOrCreate(backendId, nativeId)
                        .value_or(std::string{});
                });

    std::cout
        << "recording person search controller runtime initialized: "
        << "source="
        << (
            usesPersistentRecordingPersonSearch
                ? "native-persistent-index"
                : "snapshot-fallback"
        )
        << std::endl;

    recordingActionValidationService_ = std::make_unique<RecordingActionValidationService>();

    RecordingActionValidationService::RequestGuard
        recordingActionRuntimeGuard =
            [this](const RecordingActionRequest& request) -> std::string {
                if (request.type != RecordingActionType::Delete ||
                    !vdrRecordingCacheRepository_)
                {
                    return std::string();
                }

                return daemonRecordingCutDeleteBlockReason(
                    *vdrRecordingCacheRepository_,
                    backendRuntimeContexts_,
                    request.backendId,
                    request.recordingId);
            };

    recordingActionValidationService_->setRequestGuard(
        recordingActionRuntimeGuard);

    recordingActionValidationResultJsonSerializer_ = std::make_unique<RecordingActionValidationResultJsonSerializer>();
    recordingActionValidationRequestParser_ = std::make_unique<RecordingActionValidationRequestParser>();
    recordingActionValidationController_ = std::make_unique<RecordingActionValidationController>(
        *recordingActionValidationService_,
        *recordingActionValidationResultJsonSerializer_,
        *recordingActionValidationRequestParser_);

    recordingActionExecutionService_ = std::make_unique<RecordingActionExecutionService>();
    recordingActionExecutionService_->setValidationRequestGuard(
        recordingActionRuntimeGuard);
    recordingActionExecutionResultJsonSerializer_ = std::make_unique<RecordingActionExecutionResultJsonSerializer>();
    recordingActionBackendExecutorAdapterRegistry_ = std::make_unique<RecordingActionBackendExecutorAdapterRegistry>();

    for (const auto& backendRuntimeContext : backendRuntimeContexts_) {
        RestfulApiRecordingActionBackendConfig recordingActionConfig;
        recordingActionConfig.backendId = backendRuntimeContext->backendId;
        recordingActionConfig.basePath = "";
        // A configured or VDR-discovered root is preferred. On existing
        // RESTfulAPI backends without VPATH, safe recording actions derive
        // the native video root from the provider's absolute file_name and
        // relative_file_name for the selected recording. No distro path and
        // no additional configuration are required.
        const auto& recordingRoots = config_.recordingVideoRoots();
        const auto rootIt = recordingRoots.find(backendRuntimeContext->backendId);
        const bool explicitlyConfigured = config_.recordingVideoRootsSpecified();
        const bool configuredRootAvailable = rootIt != recordingRoots.end();
        // VDR owns the authoritative root. Query only the local SuiteBridge
        // associated with this backend; never reuse its path for another host.
        // Explicit operator policy always takes precedence and needs no probe.
        vdrsuite::agent::SuiteBridgeVideoDirectoryDiscoveryResult nativeRoot;
        const auto& bridge = config_.suiteBridge();
        if (!explicitlyConfigured && bridge.enabled &&
            backendRuntimeContext->backendId == bridge.backendId)
        {
            vdrsuite::agent::SuiteBridgeSvdrpTransportConfig transportConfig;
            transportConfig.host = bridge.host;
            transportConfig.port = bridge.port;
            transportConfig.connectTimeout =
                std::chrono::milliseconds(bridge.connectTimeoutMs);
            transportConfig.ioTimeout =
                std::chrono::milliseconds(bridge.ioTimeoutMs);
            transportConfig.operationTimeout =
                std::chrono::milliseconds(bridge.operationTimeoutMs);
            vdrsuite::agent::SuiteBridgeSvdrpTransport transport(transportConfig);
            nativeRoot =
                vdrsuite::agent::SuiteBridgeVideoDirectoryDiscovery::discover(transport);
        }

        const bool nativeRootAvailable = !nativeRoot.videoDirectory.empty();
        // A malformed success response is not a signal to fall back to an
        // unrelated disk. An older plugin's unsupported VPATH remains legacy.
        const bool invalidNativeRoot =
            nativeRoot.authoritativeReply && !nativeRootAvailable;
        const bool rootAvailable = configuredRootAvailable || nativeRootAvailable;
        recordingActionConfig.videoDirectory = configuredRootAvailable
            ? rootIt->second
            : (nativeRootAvailable ? nativeRoot.videoDirectory
                                   : std::string());
        recordingActionConfig.videoDirectoryExplicit = rootAvailable;
        recordingActionConfig.apiMode =
            RestfulApiRecordingActionApiMode::SafeMutation;
        recordingActionConfig.allowExecution =
            (!explicitlyConfigured || configuredRootAvailable) &&
            !invalidNativeRoot;
        recordingActionConfig.readOnly = !recordingActionConfig.allowExecution;
        backendRuntimeContext->nativeRecordingInfoRoot =
            recordingActionConfig.readOnly
                ? std::string{} : recordingActionConfig.videoDirectory;
        // Local startup evidence for read-only acceptance: the operator can
        // confirm which root won without invoking any recording mutation.
        const char* rootSource = configuredRootAvailable ? "configured"
            : nativeRootAvailable ? "suitebridge-vpath"
            : invalidNativeRoot ? "invalid-vpath"
            : explicitlyConfigured ? "invalid-config" : "unavailable";
        std::cout << "recording-root backend="
                  << backendRuntimeContext->backendId
                  << " source=" << rootSource
                  << " path=" << (recordingActionConfig.videoDirectory.empty()
                        ? "(none)" : recordingActionConfig.videoDirectory)
                  << " writes=" << (recordingActionConfig.readOnly
                        ? "blocked" : "policy-eligible") << std::endl;

        recordingActionBackendExecutorAdapterRegistry_->registerAdapter(
            std::make_shared<RestfulApiRecordingActionBackendExecutorAdapter>(
                recordingActionConfig,
                *backendRuntimeContext->httpClient));
    }

    recordingActionExecutionController_ = std::make_unique<RecordingActionExecutionController>(
        *recordingActionExecutionService_,
        *recordingActionExecutionResultJsonSerializer_,
        *recordingActionBackendExecutorAdapterRegistry_,
        backendRegistry_,
        *recordingActionValidationRequestParser_,
        *vdrSnapshotReadService_);
    recordingActionExecutionController_->setAfterSuccessfulExecutionCallback(
        [this](const RecordingActionRequest& request) -> bool {
            const std::string backendId =
                request.backendId.empty()
                    ? "default"
                    : request.backendId;

            // This branch applies only to Public-v1 writes. Legacy route
            // behavior remains unchanged. A provider 2xx is not sufficient:
            // verify effect with an independent provider inventory before
            // retiring/rebinding the only persistent rec_ identity authority.
            if (request.parameters.count("publicV1Action") != 0U) {
                if (!publicRecordingIdentities_ ||
                    !vdrRecordingCacheRepository_ ||
                    !snapshotCacheService_)
                    return false;

                const auto native = request.parameters.find("backendNativeId");
                VdrRecording before;
                if (native == request.parameters.end() ||
                    !vdrRecordingCacheRepository_->findByBackendNativeId(
                        backendId, native->second, before))
                    return false;

                for (const auto& context : backendRuntimeContexts_) {
                    if (!context || context->backendId != backendId ||
                        !context->httpClient)
                        continue;
                    HttpRequest read;
                    read.method = "GET";
                    read.url = "/recordings.json";
                    read.headers["Accept"] = "application/json";
                    const HttpResponse upstream =
                        context->httpClient->execute(read);
                    if (upstream.statusCode != 200 ||
                        upstream.body.size() > 8U * 1024U * 1024U)
                        return false;

                    const auto first =
                        upstream.body.find_first_not_of(" \t\r\n");
                    const auto field =
                        upstream.body.find("\"recordings\"");
                    // A malformed/unreachable backend must never make the
                    // final recording look deleted due to an empty vector.
                    if (first == std::string::npos ||
                        !(upstream.body[first] == '[' ||
                          (upstream.body[first] == '{' &&
                           field != std::string::npos &&
                           upstream.body.find('[', field) !=
                               std::string::npos)))
                        return false;

                    std::vector<VdrRecording> fresh =
                        RestfulApiRecordingMapper::parseRecordings(upstream.body);
                    for (VdrRecording& item : fresh) {
                        item.backendId = backendId;
                        if (item.backendNativeId.empty())
                            return false;
                    }

                    if (request.type == RecordingActionType::Delete) {
                        if (!PublicRecordingActionReadback::deletedNativeId(
                                before, fresh) ||
                            !publicRecordingIdentities_->removeAfterVerifiedDeletion(
                                backendId, before.backendNativeId))
                            return false;
                    } else {
                        const auto relocated =
                            PublicRecordingActionReadback::relocatedNativeId(
                                before, fresh);
                        if (!relocated ||
                            !publicRecordingIdentities_->rebindAfterVerifiedMove(
                                backendId, before.backendNativeId, *relocated))
                            return false;
                    }

                    if (!vdrRecordingCacheRepository_->
                            replaceRecordingsForBackend(backendId, fresh))
                        return false;
                    vdrRecordingCacheRepository_->markRefreshFinished(
                        backendId, static_cast<int>(fresh.size()));
                    snapshotCacheService_->updateRecordingsForBackend(
                        backendId, fresh);
                    recordingPresentationChangeQueue_.request(backendId);
                    recordingCacheRefreshQueue_.request(backendId);
                    return true;
                }
                return false;
            }

            // A successful DELETE already has authoritative mutation evidence.
            // Project that one Recording out of the Suite caches immediately,
            // publish one backend-scoped presentation invalidation, and let one
            // asynchronous provider read reconcile the authoritative inventory.
            // Never turn one mutation (or its dry-run preview) into a burst of
            // complete Recording inventory rebuilds.
            if (request.type == RecordingActionType::Delete) {
                const auto nativeId =
                    request.parameters.find("backendNativeId");
                const std::string backendNativeId =
                    nativeId == request.parameters.end()
                        ? std::string()
                        : nativeId->second;

                if (!backendNativeId.empty() &&
                    vdrRecordingCacheRepository_) {
                    vdrRecordingCacheRepository_->removeByBackendNativeId(
                        backendId,
                        backendNativeId);
                }

                if (!backendNativeId.empty() && snapshotCacheService_) {
                    snapshotCacheService_->removeRecordingForBackend(
                        backendId,
                        backendNativeId);
                }

                // Retire the opaque public ID only after a successful real
                // DELETE. A later recording at the same native path must get
                // a fresh public ID instead of inheriting the deleted one.
                if (!backendNativeId.empty() && publicRecordingIdentities_) {
                    publicRecordingIdentities_->removeAfterVerifiedDeletion(
                        backendId,
                        backendNativeId);
                }

                // The mutation is authoritative even if a local cache row was
                // already absent. Home still needs one immediate invalidation.
                recordingPresentationChangeQueue_.request(backendId);
                recordingCacheRefreshQueue_.request(backendId);
                return false;
            }

            VdrRecording previous;
            bool hasPrevious = false;
            const auto oldNative = request.parameters.find("backendNativeId");
            if (oldNative != request.parameters.end() &&
                vdrRecordingCacheRepository_ && publicRecordingIdentities_) {
                hasPrevious = vdrRecordingCacheRepository_->findByBackendNativeId(
                    backendId, oldNative->second, previous);
            }

            // Rename and move change backend-native identity. Keep their
            // single synchronous refresh so an immediate follow-up action resolves
            // the new path rather than a stale pre-mutation snapshot.
            for (const auto& backendRuntimeContext : backendRuntimeContexts_) {
                if (!backendRuntimeContext ||
                    backendRuntimeContext->backendId != backendId ||
                    !backendRuntimeContext->snapshotBuilder) {
                    continue;
                }

                const std::vector<VdrRecording> recordings =
                    backendRuntimeContext->snapshotBuilder->buildRecordings();

                // Preserve existing public identity across a legacy rename
                // or move only when the new provider inventory proves a
                // unique equivalent source and no old native path remains.
                if (hasPrevious && publicRecordingIdentities_ &&
                    (request.type == RecordingActionType::Rename ||
                     request.type == RecordingActionType::Move)) {
                    const auto next =
                        PublicRecordingActionReadback::relocatedNativeId(
                            previous, recordings);
                    if (next)
                        (void) publicRecordingIdentities_->
                            rebindAfterVerifiedMove(backendId,
                                previous.backendNativeId, *next);
                }

                snapshotCacheService_->updateRecordingsForBackend(
                    backendRuntimeContext->backendId,
                    recordings);

                if (vdrRecordingCacheRepository_) {
                    vdrRecordingCacheRepository_->replaceRecordingsForBackend(
                        backendRuntimeContext->backendId,
                        recordings);
                    vdrRecordingCacheRepository_->markRefreshFinished(
                        backendRuntimeContext->backendId,
                        static_cast<int>(recordings.size()));
                }

                recordingPresentationChangeQueue_.request(backendId);
                return true;
            }

            return false;
        });

    recordingActionRequestPreviewService_ =
        std::make_unique<RecordingActionRequestPreviewService>();
    recordingActionRequestPreviewResultJsonSerializer_ =
        std::make_unique<RecordingActionRequestPreviewResultJsonSerializer>();
    recordingActionPreviewController_ =
        std::make_unique<RecordingActionPreviewController>(
            *recordingActionRequestPreviewService_,
            *recordingActionRequestPreviewResultJsonSerializer_,
            *recordingActionValidationRequestParser_);

    vdrTimerActionService_ = std::make_unique<VdrTimerActionService>();
    vdrTimerActionExecutionService_ = std::make_unique<VdrTimerActionExecutionService>();
    vdrTimerActionResultJsonSerializer_ = std::make_unique<VdrTimerActionResultJsonSerializer>();
    vdrTimerActionRequestParser_ = std::make_unique<VdrTimerActionRequestParser>();
    vdrTimerActionController_ = std::make_unique<VdrTimerActionController>(
        *vdrTimerActionExecutionService_,
        *vdrTimerActionResultJsonSerializer_,
        *vdrTimerActionRequestParser_,
        *backendRegistryService_,
        *backendAccessPolicy_);

    vdrChannelMoveExecutionService_ =
        std::make_unique<VdrChannelMoveExecutionService>();
    vdrChannelMoveResultJsonSerializer_ =
        std::make_unique<VdrChannelMoveResultJsonSerializer>();
    vdrChannelMoveRequestParser_ =
        std::make_unique<VdrChannelMoveRequestParser>();
    vdrChannelMoveExecutorAdapterRegistry_ =
        std::make_unique<VdrChannelMoveExecutorAdapterRegistry>();

    for (const auto& backendRuntimeContext : backendRuntimeContexts_) {
        if (backendRuntimeContext &&
            backendRuntimeContext->backendId == "default") {
            vdrChannelMoveExecutorAdapterRegistry_->registerAdapter(
                std::make_shared<VdrChannelMoveExecutorAdapter>(
                    backendRuntimeContext->backendId,
                    std::make_shared<SvdrpChannelMoveExecutor>()));
        }
    }

    vdrChannelMoveController_ =
        std::make_unique<VdrChannelMoveController>(
            *vdrChannelMoveExecutionService_,
            *vdrChannelMoveResultJsonSerializer_,
            *vdrChannelMoveRequestParser_,
            *vdrChannelMoveExecutorAdapterRegistry_,
            *backendRegistryService_,
            *backendAccessPolicy_);

    vdrChannelMoveController_->setAfterSuccessfulMoveCallback(
        [this](const std::string& backendId) {
            for (const auto& backendRuntimeContext : backendRuntimeContexts_) {
                if (backendRuntimeContext &&
                    backendRuntimeContext->backendId == backendId &&
                    backendRuntimeContext->snapshotBuilder) {
                    snapshotCacheService_->updateChannelsForBackend(
                        backendId,
                        backendRuntimeContext->snapshotBuilder->buildChannels());
                    externalVdrChangeHint_.store(true);
                    break;
                }
            }
        });

    std::cout << "recording action controller runtime initialized" << std::endl;
    std::cout << "VDR timer action controller runtime initialized" << std::endl;

    epgSearchNativeFuzzyStaleProbeAdministrationService_ =
        std::make_unique<EpgSearchNativeFuzzyStaleProbeAdministrationService>(
            *epgSearchNativeFuzzyCapabilityRepository_,
            *epgSearchNativeFuzzyCapabilityFreshnessPolicy_);
    epgSearchNativeFuzzyStaleProbeAdministrationController_ =
        std::make_unique<EpgSearchNativeFuzzyStaleProbeAdministrationController>(
            *epgSearchNativeFuzzyStaleProbeAdministrationService_);

    if (searchTimerCommandExecutor_ != nullptr
        && !backendRuntimeContexts_.empty()
        && backendRuntimeContexts_.front()->searchTimerAdapter)
    {
        epgSearchNativeFuzzyOperatorRefreshService_ =
            std::make_unique<EpgSearchNativeFuzzyOperatorRefreshService>(
                *searchTimerCommandExecutor_,
                *backendRuntimeContexts_.front()->searchTimerAdapter,
                *epgSearchNativeFuzzyCapabilityRepository_,
                *epgSearchNativeFuzzyCapabilityDetector_,
                *backendRegistryService_);
        epgSearchNativeFuzzyOperatorRefreshController_ =
            std::make_unique<EpgSearchNativeFuzzyOperatorRefreshController>(
                *epgSearchNativeFuzzyOperatorRefreshService_);
        std::cout << "EPGSearch native fuzzy operator refresh API runtime initialized" << std::endl;
    }
    else
    {
        std::cout << "EPGSearch native fuzzy operator refresh API runtime skipped: SearchTimer backend unavailable" << std::endl;
    }

    runtimeDiagnosticsJsonSerializer_ = std::make_unique<RuntimeDiagnosticsJsonSerializer>();
    runtimeDiagnosticsController_ = std::make_unique<RuntimeDiagnosticsController>(runtimeDiagnosticsService_, *runtimeDiagnosticsJsonSerializer_);
    snapshotChangeFeedController_ = std::make_unique<SnapshotChangeFeedController>(*snapshotChangeFeed_, *snapshotChangeFeedJsonSerializer_);

    deviceLiveEventHub_ = std::make_shared<DeviceLiveEventHub>();
    liveTransport_ = std::make_unique<SseLiveTransport>();
    liveTransport_->setDeviceLiveEventHub(deviceLiveEventHub_);
    liveTransport_->setRecordingPublicIdLookup(
        [this](const std::string& backendId, const std::string& nativeId)
            -> std::optional<std::string>
        {
            // Read existing bindings only. Change notifications must not
            // create identities for deleted or not-yet-admitted recordings.
            return publicRecordingIdentities_
                ? publicRecordingIdentities_->find(backendId, nativeId)
                : std::nullopt;
        });
    liveTransportService_ = std::make_unique<LiveTransportService>(*liveTransport_);
    liveTransportController_ = std::make_unique<LiveTransportController>(*liveTransport_);
    if (mediaImportOperationFence_) {
        mediaImportOperationFence_->setOperationChanged(
            [this](const std::string& backendId,
                   const std::string& operationId) {
                // Initial result notification runs before registration. The
                // later verified transition retires just this operation.
                recordingCacheRefreshQueue_.cancelImportReadback(backendId, operationId);
                if (deviceLiveEventHub_)
                    deviceLiveEventHub_->publishOperation(operationId);
            });
    }

    ManualRecordingMetadataApiRuntime::instance()
        .registerRecordingPresentationChangedCallback(
            [this](const std::string& backendId,
                   const std::string& recordingNativeId)
            {
                recordingPresentationChangeQueue_.request(
                    backendId, recordingNativeId);
            });

    SeriesArtworkSettingsApiRuntime::instance().registerCoverChangedCallback(
        [this](const std::string& backendId) {
            recordingPresentationChangeQueue_.request(backendId);
        });

    // Resolve public recording identities against the same current cache as
    // Public-v1 detail. Metadata editing does not require a playable media ID.
    ManualRecordingMetadataApiRuntime::instance()
        .registerPublicRecordingNativeLookup(
            [this](const std::string& backendId, const std::string& publicId)
            {
                if (!publicRecordingIdentities_ || !vdrRecordingCacheRepository_)
                    return std::string{};
                PublicRecordingPlaybackTargetResolver resolver(
                    *publicRecordingIdentities_, *vdrRecordingCacheRepository_);
                const auto found = resolver.resolveForRead(backendId, publicId);
                return found.status == PublicRecordingPlaybackTargetStatus::ready
                    ? found.recording.backendNativeId : std::string{};
            });
    RecordingSeriesHierarchyApiRuntime::instance().registerPublicRecordingKeyLookup(
        [this](const std::string& backendId, const std::string& publicId) {
            if (!publicRecordingIdentities_ || !vdrRecordingCacheRepository_) return std::string{};
            PublicRecordingPlaybackTargetResolver resolver(
                *publicRecordingIdentities_, *vdrRecordingCacheRepository_);
            const auto found = resolver.resolveForRead(backendId, publicId);
            return found.status == PublicRecordingPlaybackTargetStatus::ready
                ? VdrRecordingCacheRepository::cacheKeyForRecording(found.recording) : std::string{};
        });
    ManualRecordingMetadataApiRuntime::instance()
        .registerPublicRecordingTrailerLookup(
            [this](const std::string& backendId, const std::string& nativeId)
            {
                VdrRecording recording;
                if (!vdrRecordingCacheRepository_ || !metadataRepository_ ||
                    !vdrRecordingFolderController_ ||
                    !vdrRecordingCacheRepository_->findByBackendNativeId(
                        backendId, nativeId, recording) ||
                    recording.backendId != backendId ||
                    recording.backendNativeId != nativeId)
                    return std::pair<std::string, std::string>{};
                const auto manual = metadataRepository_->getManualRecordingMetadataReadOnly(
                    backendId, nativeId);
                const auto native = manual.found && manual.relationshipLocked
                    ? VdrRecordingNativeMetadataRecord{}
                    : vdrRecordingFolderController_->findNativeMetadata(backendId, nativeId);
                return VdrRecordingFolderController::metadataTrailerIdentity(
                    recording, manual, native);
            });

    // After the existing authenticated assignment, resolve its native
    // Recording identity in the existing backend cache. Do not accept a path
    // from the browser, request another TMDb search or submit another import.
    metadataController_->setNativeInfoUpdate(
        [this](const ManualRecordingMetadataSelection& selected,
               const ManualRecordingMetadataAssignment& assigned) {
            if (!vdrRecordingCacheRepository_ || !assigned.found ||
                selected.providerId != "tmdb" ||
                (selected.mediaType != "movie" &&
                 selected.mediaType != "episode") ||
                (selected.mediaType == "episode" &&
                 selected.seriesTitle.empty()))
                return false;
            std::string videoRoot;
            for (const auto& backend : backendRuntimeContexts_) {
                if (backend && backend->backendId == assigned.backendId) {
                    videoRoot = backend->nativeRecordingInfoRoot;
                    break;
                }
            }
            if (videoRoot.empty()) return false;
            const auto recordings =
                vdrRecordingCacheRepository_->findAllForBackend(
                    assigned.backendId);
            const VdrRecording* match = nullptr;
            for (const auto& recording : recordings) {
                if (recording.backendId != assigned.backendId ||
                    recording.backendNativeId != selected.resourceKey ||
                    recording.backendNativeId.empty() ||
                    recording.id.empty()) continue;
                if (match) return false;
                match = &recording;
            }
            if (!match || !metadataRepository_) return false;
            // The assignment repository stores the canonical cache_key,
            // while the browser submitted backendNativeId. Re-resolve via
            // the existing canonical metadata lookup and verify this EXACT
            // committed assignment before touching native bytes.
            const auto bound =
                metadataRepository_->getManualRecordingMetadataReadOnly(
                    assigned.backendId, match->backendNativeId);
            if (!bound.found ||
                bound.metadataAssignmentId != assigned.metadataAssignmentId)
                return false;
            vdrsuite::mediatools::ImportConfirmedMetadata confirmed;
            confirmed.mediaType = assigned.mediaType;
            confirmed.title = assigned.title;
            confirmed.seriesTitle = selected.seriesTitle;
            confirmed.overview = assigned.overview;
            confirmed.seasonNumber = assigned.seasonNumber;
            confirmed.episodeNumber = assigned.episodeNumber;
            try {
                const bool changed =
                    vdrsuite::mediatools::updateConfirmedNativeVdrInfo(
                        videoRoot, match->backendNativeId, confirmed);
                if (changed)
                    recordingCacheRefreshQueue_.request(
                        assigned.backendId, 2);
                return true; // unchanged info is also a verified result
            } catch (const std::exception& error) {
                std::cerr << "Media Import native info correction pending: "
                          << error.what() << std::endl;
                return false;
            }
        });


    std::cout << "runtime diagnostics controller initialized" << std::endl;
    std::cout << "snapshot change feed controller initialized" << std::endl;
    std::cout << "live transport service initialized" << std::endl;
    std::cout << "live transport controller initialized" << std::endl;

    PublicApiRuntime::instance().registerOperationLookup(
        [this](
            const std::string& operationId,
            const std::string& actorRef)
        {
            PublicOperationLookupResult result;
            const auto found =
                mutationOperationReadService_->findForActor(
                    operationId,
                    actorRef);

            switch (found.status)
            {
                case vdrsuite::operations::MutationOperationReadStatus::ok:
                    result.status = PublicOperationLookupStatus::ok;
                    result.operation.operationId =
                        found.operation.operationId;
                    result.operation.state =
                        vdrsuite::operations::mutationOperationStateName(
                            found.operation.state);
                    result.operation.backendId =
                        found.operation.backendId;
                    result.operation.resourceRevision =
                        found.operation.operationRevision;
                    // A failure reason is derived only from the durable result
                    // of this actor's original Media Import operation.
                    // Do not expose arbitrary worker output or guess whether a
                    // host shutdown, power failure or Agent crash occurred.
                    if (found.operation.actionFamily == "media.import" &&
                        backendAgentCommandRepository_ &&
                        (found.operation.state ==
                            vdrsuite::operations::MutationOperationState::outcomeUnknown ||
                         found.operation.state ==
                            vdrsuite::operations::MutationOperationState::failedBeforeDispatch ||
                         found.operation.state ==
                            vdrsuite::operations::MutationOperationState::failedVerified))
                    {
                        const auto original =
                            backendAgentCommandRepository_->findAssignmentForOperation(
                                found.operation.backendId, found.operation.operationId,
                                vdrsuite::mediatools::kMediaImportCommandType);
                        if (original &&
                            original->backendGeneration ==
                                found.operation.backendGeneration) {
                            const auto receipt =
                                backendAgentCommandRepository_->resultForCommand(
                                    original->commandId);
                            if (receipt &&
                                receipt->commandId == original->commandId &&
                                receipt->backendId == original->backendId &&
                                receipt->agentId == original->agentId &&
                                receipt->agentInstanceId ==
                                    original->agentInstanceId &&
                                receipt->backendGeneration ==
                                    original->backendGeneration &&
                                receipt->requestFingerprint ==
                                    original->requestFingerprint)
                            {
                                const auto& message = receipt->boundedDiagnostics;
                                const std::string prefix = "media_import_failure:";
                                if (message == "Media import recovered after start; reconcile recording")
                                    result.operation.failureCode = "execution_interrupted";
                                else if (message == "Media import deadline expired")
                                    result.operation.failureCode = "expired_before_start";
                                else if (message.compare(0, prefix.size(), prefix) == 0)
                                {
                                    const auto code = message.substr(prefix.size());
                                    for (const char* allowed : {
                                        "worker_launch_failed", "worker_signaled",
                                        "worker_failed", "pre_publication_failed",
                                        "worker_interrupted",
                                        "worker_time_limit", "ffmpeg_timeout",
                                        "ffmpeg_failed", "vdr_index_failed",
                                        "vdr_incompatible_video_profile",
                                        "invalid_media_encoding_settings",
                                        "source_removal_uncertain",
                                        "publication_uncertain"})
                                        if (code == allowed)
                                            result.operation.failureCode = code;
                                    if (vdrsuite::mediatools::importWorkerDetailedFailure(code) ||
                                        vdrsuite::mediatools::mediaImportHistoricalRefusalDiagnostic(code))
                                        result.operation.failureCode = code;
                                }
                                if (!result.operation.failureCode.empty())
                                    result.operation.resourceRevision +=
                                        ":media-failure:" + result.operation.failureCode;
                            }
                        }
                    }
                    // Only the authenticated actor's own confirmed import
                    // operation may project read-only Agent cleanup evidence.
                    // The canonical VDR success remains unchanged when cleanup
                    // fails or the Agent is offline.
                    if (found.operation.actionFamily == "media.import" &&
                        found.operation.state ==
                            vdrsuite::operations::MutationOperationState::succeeded &&
                        backendAgentCommandRepository_)
                    {
                        const auto notice =
                            backendAgentCommandRepository_->findAssignmentForOperation(
                                found.operation.backendId, found.operation.operationId,
                                vdrsuite::mediatools::kMediaImportReadbackCommandType);
                        if (notice && notice->backendGeneration ==
                                found.operation.backendGeneration)
                        {
                            std::string sourceId, originalCommand, recordingProof;
                            std::string sourceProof;
                            if (vdrsuite::mediatools::parseMediaImportReadbackPayload(
                                    notice->payload, sourceId, originalCommand,
                                    recordingProof, sourceProof) &&
                                (notice->payloadVersion == (sourceProof.empty() ? 1U : 2U)))
                            {
                                if (sourceProof.empty())
                                    result.operation.sourceCleanup = "not_performed";
                                else
                                {
                                    result.operation.sourceCleanup = "pending";
                                    const auto cleanupResult =
                                        backendAgentCommandRepository_->resultForCommand(
                                            notice->commandId);
                                    if (cleanupResult &&
                                        cleanupResult->commandId == notice->commandId &&
                                        cleanupResult->backendId == notice->backendId &&
                                        cleanupResult->agentId == notice->agentId &&
                                        cleanupResult->agentInstanceId ==
                                            notice->agentInstanceId &&
                                        cleanupResult->backendGeneration ==
                                            notice->backendGeneration &&
                                        cleanupResult->requestFingerprint ==
                                            notice->requestFingerprint)
                                    {
                                        const auto& evidence =
                                            cleanupResult->resultEvidence;
                                        if (cleanupResult->resultCategory == "succeeded" &&
                                            cleanupResult->verificationState == "verified" &&
                                            evidence == "media-tools-cleanup:removed")
                                            result.operation.sourceCleanup = "removed";
                                        else if (cleanupResult->resultCategory == "succeeded" &&
                                                 cleanupResult->verificationState == "verified" &&
                                                 evidence == "media-tools-cleanup:already-absent")
                                            result.operation.sourceCleanup = "already_absent";
                                        else if (cleanupResult->resultCategory == "succeeded" &&
                                                 evidence == "media-tools-cleanup:not-performed")
                                            result.operation.sourceCleanup = "not_performed";
                                        // Historical result-only recovery: the durable
                                        // not_started rejection means no cleanup ran.
                                        else if (cleanupResult->resultCategory == "rejected" &&
                                                 cleanupResult->dispatchState == "not_started" &&
                                                 cleanupResult->verificationState == "outcome_unknown" &&
                                                 cleanupResult->errorCategory == "fenced" &&
                                                 cleanupResult->retryClassification == "none" &&
                                                 evidence.empty())
                                            result.operation.sourceCleanup = "not_performed";
                                        else if (cleanupResult->resultCategory == "rejected" &&
                                                 evidence == "media-tools-cleanup:failed")
                                            result.operation.sourceCleanup = "failed";
                                        else if (cleanupResult->resultCategory == "outcome_unknown" &&
                                                 cleanupResult->verificationState == "outcome_unknown" &&
                                                 cleanupResult->retryClassification == "reconcile_only" &&
                                                 evidence == "media-tools-cleanup:failed")
                                            result.operation.sourceCleanup = "outcome_unknown";
                                    }
                                }
                                // A cleanup ACK can arrive after the Operation
                                // is succeeded: include its state in the ETag.
                                result.operation.resourceRevision +=
                                    ":media-cleanup:" + result.operation.sourceCleanup;
                            }
                        }
                    }
                    return result;

                case vdrsuite::operations::MutationOperationReadStatus::invalid:
                    result.status =
                        PublicOperationLookupStatus::invalid;
                    return result;

                case vdrsuite::operations::MutationOperationReadStatus::notFound:
                    result.status =
                        PublicOperationLookupStatus::notFound;
                    return result;

                case vdrsuite::operations::MutationOperationReadStatus::storageError:
                    result.status =
                        PublicOperationLookupStatus::unavailable;
                    return result;
            }

            return result;
        });

    PublicApiRuntime::instance().registerTimerAssignmentLookup(
        [this](
            const std::string& timerAssignmentId,
            const std::string& backendId)
        {
            PublicTimerAssignmentLookupResult result;
            const auto found =
                timerAssignmentReadService_->findForBackend(
                    timerAssignmentId,
                    backendId);

            switch (found.status)
            {
                case vdrsuite::timers::TimerAssignmentReadStatus::ok:
                    result.status =
                        PublicTimerAssignmentLookupStatus::ok;
                    result.assignment.timerAssignmentId =
                        found.assignment.timerAssignmentId;
                    result.assignment.backendId =
                        found.assignment.backendId;
                    result.assignment.resourceRevision =
                        found.assignment.assignmentRevision;
                    return result;

                case vdrsuite::timers::TimerAssignmentReadStatus::invalid:
                    result.status =
                        PublicTimerAssignmentLookupStatus::invalid;
                    return result;

                case vdrsuite::timers::TimerAssignmentReadStatus::notFound:
                    result.status =
                        PublicTimerAssignmentLookupStatus::notFound;
                    return result;

                case vdrsuite::timers::TimerAssignmentReadStatus::storageError:
                    result.status =
                        PublicTimerAssignmentLookupStatus::unavailable;
                    return result;
            }

            return result;
        });

    PublicApiRuntime::instance().registerTimerAssignmentCollectionLookup(
        [this](
            const PublicTimerAssignmentCollectionRequest& request)
        {
            PublicTimerAssignmentCollectionResult result;
            const auto page =
                timerAssignmentReadService_->listForBackend(
                    request.backendId,
                    request.afterTimerAssignmentId,
                    request.limit);

            switch (page.status)
            {
                case vdrsuite::timers::TimerAssignmentCollectionReadStatus::ok:
                    result.status =
                        PublicTimerAssignmentCollectionStatus::ok;
                    result.hasMore = page.hasMore;
                    for (const auto& assignment : page.assignments)
                    {
                        PublicTimerAssignmentCollectionItem item;
                        item.timerAssignmentId =
                            assignment.timerAssignmentId;
                        item.backendId = assignment.backendId;
                        // Only project the persisted, valid Suite-owned
                        // desired specification; no native timer observation,
                        // provider channel ID, recording path, or binding ID.
                        if (assignment.desiredNativeTimerSpecificationPresent &&
                            vdrsuite::timers::nativeTimerSpecificationValid(
                                assignment.desiredNativeTimerSpecification))
                        {
                            const auto& desired =
                                assignment.desiredNativeTimerSpecification;
                            item.plannedPresent = true;
                            item.plannedTitle = desired.title;
                            item.plannedDay = desired.day;
                            item.plannedWeekdays = desired.weekdays;
                            item.plannedStartTime = desired.startTime;
                            item.plannedEndTime = desired.endTime;
                        }
                        result.assignments.push_back(
                            std::move(item));
                    }
                    return result;

                case vdrsuite::timers::TimerAssignmentCollectionReadStatus::invalid:
                    result.status =
                        PublicTimerAssignmentCollectionStatus::invalid;
                    return result;

                case vdrsuite::timers::TimerAssignmentCollectionReadStatus::storageError:
                    result.status =
                        PublicTimerAssignmentCollectionStatus::unavailable;
                    return result;
            }
            return result;
        });

    PublicApiRuntime::instance().registerSearchTimerNativeVersionLookup(
        [this](const PublicSearchTimerNativeVersionRequest& request)
        {
            PublicSearchTimerNativeVersionResult result;
            std::lock_guard<std::mutex> lock(stockSearchTimerMutex);
            if (!publicSearchTimerIdentities_ || !backendRegistryService_) return result;
            const auto backend = backendRegistryService_->getBackend(request.backendId);
            if (!backend || !backend->enabled || !backend->online) return result;
            for (const auto& runtime : backendRuntimeContexts_)
            {
                if (!runtime || runtime->backendId != request.backendId) continue;
                const auto observed = observeStockSearchTimer(
                    *runtime, *publicSearchTimerIdentities_, request.publicSearchTimerId);
                if (observed.status == StockSearchTimerObservationStatus::notFound)
                    result.status = PublicSearchTimerNativeVersionStatus::notFound;
                else if (observed.status == StockSearchTimerObservationStatus::ok)
                {
                    result.status = PublicSearchTimerNativeVersionStatus::ok;
                    result.revision = observed.revision;
                    result.query = observed.rule->query();
                    result.state = observed.rule->active() ? "active" : "inactive";
                    result.activeMode = observed.rule->activeMode();
                    result.repeatCompareSubtitleMode = observed.rule->repeatCompareSubtitleMode();
                    result.repeatCompareTimeMode = observed.rule->repeatCompareTimeMode();
                    result.repeatCompareCategoriesMask = observed.rule->repeatCompareCategoriesMask();
                }
                break;
            }
            return result;
        });

    PublicApiRuntime::instance().registerSearchTimerNativeMutation(
        [this](const PublicSearchTimerNativeMutationRequest& request)
        {
            using namespace vdrsuite::operations;
            PublicSearchTimerNativeMutationResult result;
            std::lock_guard<std::mutex> lock(stockSearchTimerMutex);
            if (request.actorRef.empty() || request.backendId.empty() ||
                request.publicSearchTimerId.empty() || !request.confirmed ||
                request.ifMatch.size() != 35U ||
                request.ifMatch.compare(0U, 3U, "sr_") != 0 ||
                !mutationOperationRepository_ || !publicSearchTimerIdentities_ ||
                !backendRegistryService_ || !backendAccessPolicy_ ||
                !backendAgentRepository_) return result;

            const auto backend = backendRegistryService_->getBackend(request.backendId);
            const auto access = backendAccessPolicy_->canWriteToBackend(
                *backendRegistryService_, request.backendId);
            if (!access.allowed || !backend || !backend->enabled || !backend->online)
                return result;
            std::string action;
            switch (request.action)
            {
                case PublicSearchTimerNativeAction::update: action = "update"; break;
                case PublicSearchTimerNativeAction::activate: action = "activate"; break;
                case PublicSearchTimerNativeAction::deactivate: action = "deactivate"; break;
                case PublicSearchTimerNativeAction::remove: action = "delete"; break;
            }
            if (action.empty()) return result;
            const std::string family = "searchtimer.stock." + action;
            const auto canonical = stockSearchTimerRequestPayload(request, action);
            const auto digest = sha256Hex(canonical);
            if (digest.empty()) return result;
            const std::string fingerprint = "sha256:" + digest;

            const auto publish = [&result](const MutationOperation& op,
                PublicSearchTimerNativeMutationStatus status)
            {
                result.status = status;
                result.operation.operationId = op.operationId;
                result.operation.backendId = op.backendId;
                result.operation.state = mutationOperationStateName(op.state);
                result.operation.resourceRevision = op.operationRevision;
                return result;
            };

            // Preserve old native-CAS idempotency scopes. A replay after
            // migration must never turn into a fresh stock-provider write.
            for (const auto& scope : {family, "searchtimer.native-cas." + action})
            {
                const auto existing = mutationOperationRepository_->findByIdempotencyScope(
                    request.actorRef, request.backendId, "SearchTimer",
                    request.publicSearchTimerId, scope, request.idempotencyKey);
                if (existing.status == MutationOperationRepositoryStatus::notFound)
                    continue;
                if (!existing.ok()) return result;
                const auto stored = mutationOperationRepository_->findPayloadByOperationId(
                    existing.operation.operationId);
                const bool identical = stored.ok() &&
                    stored.payload.payloadVersion == 1U &&
                    existing.operation.expectedRevision == request.ifMatch &&
                    stored.payload.payloadFingerprint == existing.operation.requestFingerprint &&
                    (scope == family
                        ? stored.payload.payloadType == "searchtimer.stock" &&
                          stored.payload.payload == canonical &&
                          existing.operation.requestFingerprint == fingerprint
                        : request.settings.empty() &&
                          stored.payload.payloadType == "searchtimer.native-cas" &&
                          searchCasReplayMatches(stored.payload.payload, action,
                              request.backendId, request.publicSearchTimerId,
                              request.ifMatch, request.query));
                if (!identical)
                {
                    result.status = PublicSearchTimerNativeMutationStatus::conflict;
                    return result;
                }
                return publish(existing.operation, PublicSearchTimerNativeMutationStatus::replayed);
            }

            SearchTimerCurrentBackendGeneration generations(*backendAgentRepository_);
            const auto generation = generations.currentGeneration(request.backendId);
            if (!generation) return result;
            BackendRuntimeContext* runtime = nullptr;
            for (const auto& candidate : backendRuntimeContexts_)
                if (candidate && candidate->backendId == request.backendId &&
                    candidate->searchTimerAdapter && candidate->suiteBridgeTransport)
                {
                    runtime = candidate.get();
                    break;
                }
            if (!runtime) return result;

            const auto observed = observeStockSearchTimer(
                *runtime, *publicSearchTimerIdentities_, request.publicSearchTimerId);
            if (observed.status == StockSearchTimerObservationStatus::notFound)
            {
                result.status = PublicSearchTimerNativeMutationStatus::notFound;
                return result;
            }
            if (observed.status != StockSearchTimerObservationStatus::ok ||
                !observed.rule) return result;
            if (observed.revision != request.ifMatch)
            {
                result.status = PublicSearchTimerNativeMutationStatus::conflict;
                return result;
            }

            const auto original = observed.rule->text();
            auto desired = observed.rule;
            if (request.action == PublicSearchTimerNativeAction::update)
            {
                // EDIS edits the original native record, not a lossy projection.
                // Preserve the active state and every setting omitted by the caller.
                if (!request.query.empty()) desired = observed.rule->withQuery(request.query);
                if (desired && !request.settings.empty())
                    desired = desired->withSettings(request.settings);
                if (!desired || desired->text().size() > 8192U)
                {
                    result.status = PublicSearchTimerNativeMutationStatus::invalid;
                    return result;
                }
            }
            else if (request.action == PublicSearchTimerNativeAction::activate &&
                !observed.rule->active())
                desired = observed.rule->withActive(true);
            else if (request.action == PublicSearchTimerNativeAction::deactivate)
                desired = observed.rule->withActive(false);

            MutationOperation op;
            op.operationId = generateMutationOperationId();
            op.actorId = request.actorRef;
            op.backendId = request.backendId;
            op.backendGeneration = *generation;
            op.resourceType = "SearchTimer";
            op.resourceId = request.publicSearchTimerId;
            op.expectedRevision = request.ifMatch;
            op.expectedResourceFingerprint = observed.revision;
            op.actionFamily = family;
            op.requestFingerprint = fingerprint;
            op.idempotencyKey = request.idempotencyKey;
            op.requestedAt = op.updatedAt = stockSearchTimerNow();
            op.verificationPolicy = MutationOperationVerificationPolicy::readbackRequired;
            MutationOperationPayload stored;
            stored.operationId = op.operationId;
            stored.payloadType = "searchtimer.stock";
            stored.payloadVersion = 1U;
            stored.payload = canonical;
            stored.payloadFingerprint = fingerprint;
            const auto reserved = mutationOperationRepository_->reserveWithPayload(op, stored);
            if (reserved.status == MutationOperationRepositoryStatus::idempotentReplay)
                return publish(reserved.operation, PublicSearchTimerNativeMutationStatus::replayed);
            if (reserved.status == MutationOperationRepositoryStatus::idempotencyConflict ||
                reserved.status == MutationOperationRepositoryStatus::operationConflict)
            {
                result.status = PublicSearchTimerNativeMutationStatus::conflict;
                return result;
            }
            if (!reserved.ok()) return result;
            op = reserved.operation;

            // Re-read immediately before the one-shot claim/write. This is
            // optimistic concurrency, not epgsearch-native atomic CAS.
            const auto still = runtime->suiteBridgeTransport->readStockSearchTimer(observed.nativeId);
            const auto currentGeneration = generations.currentGeneration(request.backendId);
            if (!currentGeneration || *currentGeneration != *generation ||
                !still.transportSucceeded() || still.replyCode != 900 ||
                still.payload != original)
            {
                const auto stopped = mutationOperationRepository_->transition(
                    op.operationId, op.operationRevision, MutationOperationState::accepted,
                    MutationOperationState::failedBeforeDispatch, "", stockSearchTimerNow());
                return publish(stopped.ok() ? stopped.operation : op,
                    PublicSearchTimerNativeMutationStatus::accepted);
            }
            const auto claim = mutationOperationRepository_->transition(
                op.operationId, op.operationRevision, MutationOperationState::accepted,
                MutationOperationState::dispatching, "", stockSearchTimerNow());
            if (!claim.ok()) return publish(op, PublicSearchTimerNativeMutationStatus::accepted);
            op = claim.operation;
            const auto advance = [this, &op](MutationOperationState next)
            {
                const auto changed = mutationOperationRepository_->transition(
                    op.operationId, op.operationRevision, op.state, next, "",
                    stockSearchTimerNow());
                if (changed.ok()) op = changed.operation;
                return changed.ok();
            };

            const bool deletion = request.action == PublicSearchTimerNativeAction::remove;
            bool verified = false;
            try
            {
                vdrsuite::agent::SuiteBridgeCommandReply reply;
                const bool noChange = !deletion && desired && desired->text() == original;
                if (!noChange)
                {
                    switch (request.action)
                    {
                        case PublicSearchTimerNativeAction::update:
                            reply = runtime->suiteBridgeTransport->editStockSearchTimer(
                                observed.nativeId, desired->text());
                            break;
                        case PublicSearchTimerNativeAction::activate:
                        case PublicSearchTimerNativeAction::deactivate:
                            reply = runtime->suiteBridgeTransport->toggleStockSearchTimer(
                                observed.nativeId, request.action == PublicSearchTimerNativeAction::activate);
                            break;
                        case PublicSearchTimerNativeAction::remove:
                            reply = runtime->suiteBridgeTransport->deleteStockSearchTimer(observed.nativeId);
                            break;
                    }
                }
                // Never repeat after an ambiguous command reply. Only an
                // acknowledged command (or no-op) and exact independent
                // stock readback prove the requested observable state.
                if (noChange || (reply.transportSucceeded() && reply.replyCode == 900))
                {
                    const auto after = runtime->suiteBridgeTransport->readStockSearchTimer(observed.nativeId);
                    const auto afterGeneration = generations.currentGeneration(request.backendId);
                    verified = afterGeneration && *afterGeneration == *generation &&
                        (deletion ? stockSearchTimerMissing(after, observed.nativeId)
                            : after.transportSucceeded() && after.replyCode == 900 &&
                              desired && after.payload == desired->text());
                }
            }
            catch (...) { verified = false; }

            if (verified)
            {
                if (advance(MutationOperationState::executedUnverified))
                    advance(MutationOperationState::succeeded);
            }
            else
                advance(MutationOperationState::outcomeUnknown);
            return publish(op, PublicSearchTimerNativeMutationStatus::accepted);
        });

    PublicApiRuntime::instance().registerSearchTimerCreate(
        [this](const PublicSearchTimerCreateRequest& request)
        {
            PublicSearchTimerCreateResult result;
            std::lock_guard<std::mutex> lock(stockSearchTimerMutex);
            if (!mutationOperationRepository_ || !backendRegistryService_ ||
                !backendAccessPolicy_ || !backendAgentRepository_)
                return result;
            const BackendAccessDecision access =
                backendAccessPolicy_->canWriteToBackend(
                    *backendRegistryService_, request.backendId);
            const auto backend =
                backendRegistryService_->getBackend(request.backendId);
            if (!access.allowed || !backend || !backend->online)
            {
                result.status =
                    PublicSearchTimerCreateStatus::backendUnavailable;
                return result;
            }
            const std::int64_t now =
                std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::system_clock::now().time_since_epoch())
                    .count();
            const auto agent = backendAgentRepository_->findAgentForBackend(
                request.backendId);
            if (!agent || agent->revoked || agent->incompatible ||
                agent->backendGeneration == 0U ||
                agent->leaseExpiresAt <= now)
            {
                result.status =
                    PublicSearchTimerCreateStatus::backendUnavailable;
                return result;
            }
            BackendRuntimeContext* runtime = nullptr;
            for (const auto& candidate : backendRuntimeContexts_)
            {
                if (candidate && candidate->backendId == request.backendId &&
                    candidate->searchTimerAdapter && candidate->httpClient &&
                    candidate->suiteBridgeTransport)
                {
                    runtime = candidate.get();
                    break;
                }
            }
            if (!runtime)
            {
                result.status =
                    PublicSearchTimerCreateStatus::backendUnavailable;
                return result;
            }

            SearchTimerCreateAdmissionService admission(
                *mutationOperationRepository_);
            SearchTimerCreateAdmissionRequest input;
            input.actorId = request.actorRef;
            input.backendId = request.backendId;
            input.backendGeneration = agent->backendGeneration;
            input.idempotencyKey = request.idempotencyKey;
            input.requestedAt = now;
            input.payload.name = request.name;
            input.payload.query = request.query;
            input.payload.active = request.active;
            input.payload.matchMode = request.mode;
            input.payload.matchTolerance = request.tolerance;
            input.payload.compareTitle = request.compareTitle;
            input.payload.compareSubtitle = request.compareSubtitle;
            input.payload.compareSummary = request.compareSummary;
            input.payload.repeatCompareTitle = request.repeatCompareTitle;
            input.payload.repeatCompareSubtitle = request.repeatCompareSubtitle;
            input.payload.repeatCompareSummary = request.repeatCompareSummary;
            input.payload.directory = request.directory;
            input.payload.priority = request.priority;
            input.payload.lifetime = request.lifetime;
            input.payload.useVps = request.useVps;
            input.payload.useChannel = request.useChannel;
            input.payload.channels = request.channels;
            input.payload.channelMin = request.channelMin;
            input.payload.channelMax = request.channelMax;
            input.payload.useTime = request.useTime;
            input.payload.startTime = request.startTime;
            input.payload.stopTime = request.stopTime;
            input.payload.useDuration = request.useDuration;
            input.payload.durationMinMinutes = request.durationMinMinutes;
            input.payload.durationMaxMinutes = request.durationMaxMinutes;
            input.payload.useDayOfWeek = request.useDayOfWeek;
            input.payload.dayOfWeek = request.dayOfWeek;
            input.payload.avoidRepeats = request.avoidRepeats;
            input.payload.allowedRepeats = request.allowedRepeats;
            input.payload.repeatsWithinDays = request.repeatsWithinDays;
            input.payload.compareCategories = request.compareCategories;
            input.payload.compareTime = request.compareTime;
            input.payload.useSeriesRecording = request.useSeriesRecording;
            input.payload.keepRecordings = request.keepRecordings;
            input.payload.deleteMode = request.deleteMode;
            input.payload.searchTimerAction = request.searchTimerAction;
            input.payload.blacklistMode = request.blacklistMode;
            input.payload.blacklistIds = request.blacklistIds;
            input.payload.matchCase = request.matchCase;
            input.payload.summaryMatch = request.summaryMatch;
            input.payload.useExtendedEpgInfo = request.useExtendedEpgInfo;
            input.payload.extendedEpgInfo = request.extendedEpgInfo;
            input.payload.ignoreMissingEpgCategories = request.ignoreMissingEpgCategories;
            input.payload.contentDescriptors = request.contentDescriptors;
            input.payload.useInFavorites = request.useInFavorites;
            input.payload.activeFrom = request.activeFrom;
            input.payload.activeUntil = request.activeUntil;
            input.payload.pauseOnRecordings = request.pauseOnRecordings;
            input.payload.switchMinutesBefore = request.switchMinutesBefore;
            input.payload.unmuteSoundOnSwitch = request.unmuteSoundOnSwitch;
            input.payload.deleteRecordingsAfterDays = request.deleteRecordingsAfterDays;
            input.payload.deleteAfterCountRecordings = request.deleteAfterCountRecordings;
            input.payload.deleteAfterDaysOfFirstRecording = request.deleteAfterDaysOfFirstRecording;
            // epgsearch has independent defaults, so persist the live VDR
            // margins on the inactive rule before it can be activated.
            vdrsuite::agent::SuiteBridgeNativeTimerMarginsProjection margins;
            std::string marginReason;
            if (!backendAgentCommandRepository_)
            {
                result.status = PublicSearchTimerCreateStatus::backendUnavailable;
                return result;
            }
            const auto provider = backendAgentCommandRepository_->selectLocalProvider(
                request.backendId, agent->agentId, agent->agentInstanceId,
                agent->backendGeneration,
                vdrsuite::agent::kBackendAgentNativeTimerCreateAuthorityDomain,
                vdrsuite::agent::kBackendAgentNativeTimerCreateCapability, marginReason);
            if (!provider ||
                !vdrsuite::agent::SuiteBridgeNativeTimerCreateTransport::verifyNativeMarginsReply(
                    runtime->suiteBridgeTransport->inspectNativeTimerMarginsContract(),
                    *provider, margins, marginReason))
            {
                result.status = PublicSearchTimerCreateStatus::backendUnavailable;
                return result;
            }
            input.payload.marginStartMinutes = request.hasMarginStartMinutes
                ? request.marginStartMinutes : margins.startMinutes;
            input.payload.marginStopMinutes = request.hasMarginStopMinutes
                ? request.marginStopMinutes : margins.stopMinutes;
            const auto admitted = admission.admit(input);
            if (admitted.status == SearchTimerCreateAdmissionStatus::invalid)
            {
                result.status = PublicSearchTimerCreateStatus::invalid;
                return result;
            }
            if (admitted.status ==
                    SearchTimerCreateAdmissionStatus::idempotencyConflict ||
                admitted.status ==
                    SearchTimerCreateAdmissionStatus::operationConflict)
            {
                result.status = PublicSearchTimerCreateStatus::conflict;
                return result;
            }
            if (admitted.status != SearchTimerCreateAdmissionStatus::prepared &&
                admitted.status != SearchTimerCreateAdmissionStatus::replayed)
                return result;

            auto operation = admitted.operation;
            // CAS protects the only provider write. A retry of a dispatched
            // or unknown result never calls the executor again.
            if (operation.state ==
                    vdrsuite::operations::MutationOperationState::accepted &&
                operation.backendGeneration == agent->backendGeneration)
            {
                SearchTimerCurrentBackendGeneration generations(
                *backendAgentRepository_);
                SearchTimerCreateDispatchService dispatch(
                    *mutationOperationRepository_, generations);
                SearchTimerCreateDispatchRequest command;
                command.operationId = operation.operationId;
                command.actorId = request.actorRef;
                command.backendId = request.backendId;
                command.backendGeneration = operation.backendGeneration;
                command.now = now;
                command.operatorConfirmed = true;
                command.backendWriteAllowed = access.allowed;
                command.executorOptIn = true;
                RestfulApiSearchTimerCommandExecutor executor(
                    *runtime->httpClient);
                const auto outcome = dispatch.dispatchOnce(
                    command, executor, *runtime->searchTimerAdapter);
                if (!outcome.operation.operationId.empty())
                    operation = outcome.operation;
            }
            result.status = admitted.status ==
                SearchTimerCreateAdmissionStatus::prepared
                ? PublicSearchTimerCreateStatus::accepted
                : PublicSearchTimerCreateStatus::replayed;
            result.operation.operationId = operation.operationId;
            result.operation.state =
                vdrsuite::operations::mutationOperationStateName(
                    operation.state);
            result.operation.backendId = operation.backendId;
            result.operation.resourceRevision = operation.operationRevision;
            return result;
        });

    PublicApiRuntime::instance().registerSearchTimerCollectionLookup(
        [this](const PublicSearchTimerCollectionRequest& request)
        {
            PublicSearchTimerCollectionResult result;
            std::lock_guard<std::mutex> lock(stockSearchTimerMutex);
            if (!backendRegistryService_ || !publicSearchTimerIdentities_ ||
                request.backendId.empty() ||
                request.limit == 0U || request.limit > 30U)
            {
                result.status = PublicSearchTimerCollectionStatus::invalid;
                return result;
            }
            const auto backend = backendRegistryService_->getBackend(
                request.backendId);
            if (!backend.has_value() || !backend->enabled || !backend->online)
                return result;

            // Select exactly one authorized backend. Legacy Web's default
            // backend cannot be used to satisfy an arbitrary Device scope.
            const RestfulApiSearchTimerAdapter* adapter = nullptr;
            for (const auto& context : backendRuntimeContexts_)
            {
                if (context && context->backendId == request.backendId &&
                    context->searchTimerAdapter)
                {
                    adapter = context->searchTimerAdapter.get();
                    break;
                }
            }
            if (!adapter) return result;

            // RESTfulAPI returns the catalogue in one read; no retry or
            // cross-backend fanout. Only bounded safe projections leave v1.
            const SearchTimerResult source = adapter->list(
                SearchTimerQuery::byBackend(request.backendId));
            if (!source.available() ||
                source.totalCount() != source.returnedCount()) return result;
            // The provider catalogue is complete and validated before this
            // atomic identity reconciliation. A real empty snapshot retires
            // stale mappings; an outage or malformed catalogue never does.
            const auto publicIds = publicSearchTimerIdentities_
                ->reconcileAuthoritativeSnapshot(request.backendId,
                    source.items());
            if (!publicIds || publicIds->size() != source.items().size())
                return result;

            std::vector<PublicSearchTimerCollectionItem> candidates;
            std::size_t identityIndex = 0U;
            for (const SearchTimer& timer : source.items())
            {
                if (timer.backendId() != request.backendId ||
                    timer.backendNativeId().empty() ||
                    timer.name().empty() || timer.query().empty() ||
                    timer.name().size() > 1024U ||
                    timer.query().size() > 1024U)
                    return result;
                PublicSearchTimerCollectionItem item;
                item.searchTimerId = (*publicIds)[identityIndex++];
                item.backendId = request.backendId;
                item.name = timer.name();
                item.query = timer.query();
                item.state = timer.state() == SearchTimerState::Active
                    ? "active"
                    : (timer.state() == SearchTimerState::Inactive
                        ? "inactive" : "unknown");
                if (request.includeSettings)
                    item.settingsJson = SearchTimerResultJsonSerializer{}
                        .serializePublicSettings(timer);
                candidates.push_back(std::move(item));
            }
            std::sort(candidates.begin(), candidates.end(),
                [](const PublicSearchTimerCollectionItem& left,
                   const PublicSearchTimerCollectionItem& right)
                {
                    return left.searchTimerId < right.searchTimerId;
                });
            for (std::size_t i = 1U; i < candidates.size(); ++i)
                if (candidates[i - 1U].searchTimerId ==
                    candidates[i].searchTimerId)
                    return result;
            // Reuse this one authoritative, identity-reconciled snapshot
            // for a single saved SearchTimer lookup. A missing ID is not an
            // empty catalogue error, but must never resolve another rule.
            if (!request.searchTimerId.empty())
            {
                if (!request.afterSearchTimerId.empty() ||
                    request.limit != 1U)
                {
                    result.status = PublicSearchTimerCollectionStatus::invalid;
                    return result;
                }
                const auto match = std::lower_bound(
                    candidates.begin(), candidates.end(),
                    request.searchTimerId,
                    [](const PublicSearchTimerCollectionItem& item,
                       const std::string& id)
                    {
                        return item.searchTimerId < id;
                    });
                if (match != candidates.end() &&
                    match->searchTimerId == request.searchTimerId)
                    result.items.push_back(*match);
                result.status = PublicSearchTimerCollectionStatus::ok;
                return result;
            }
            const auto begin = std::upper_bound(
                candidates.begin(), candidates.end(),
                request.afterSearchTimerId,
                [](const std::string& id,
                   const PublicSearchTimerCollectionItem& item)
                {
                    return id < item.searchTimerId;
                });
            const std::size_t remaining =
                static_cast<std::size_t>(candidates.end() - begin);
            result.hasMore = remaining > request.limit;
            const std::size_t count = std::min(remaining, request.limit);
            for (std::size_t index = 0; index < count; ++index)
                result.items.push_back(*(begin + index));
            result.status = PublicSearchTimerCollectionStatus::ok;
            return result;
        });

    PublicApiRuntime::instance().registerSearchTimerPreviewLookup(
        [this](const PublicSearchTimerPreviewRequest& request)
        {
            PublicSearchTimerPreviewResult result;
            if (!backendRegistryService_ || !publicSearchTimerIdentities_ ||
                !searchTimerPreviewEpgCache_ || request.limit == 0U ||
                request.limit > (request.draft ? 40U : 30U))
                return result;
            const auto backend =
                backendRegistryService_->getBackend(request.backendId);
            if (!backend.has_value() || !backend->enabled || !backend->online)
                return result;

            // Same engine and ready backend-scoped EPG cache as the Web
            // preview; do not substitute raw EPG text search.
            const auto events =
                searchTimerPreviewEpgCache_->sharedEventsForBackend(request.backendId);
            if (!events) return result;

            if (request.draft)
            {
                // A non-persisted SearchTimer goes through the exact same
                // domain preview engine as Web/saved rules. The dummy native
                // identity is internal only, never included in public output.
                SearchTimer timer = SearchTimer::create(
                    SearchTimerId::fromBackendNativeId(
                        request.backendId, "draft-preview"),
                    request.query, request.query, SearchTimerState::Active);
                timer.comparisonOptions().setCompareTitle(request.compareTitle);
                timer.comparisonOptions().setCompareSubtitle(request.compareSubtitle);
                timer.comparisonOptions().setCompareSummary(request.compareSummary);
                timer.matchOptions().setMode(request.mode);
                timer.matchOptions().setTolerance(request.tolerance);
                timer.filterOptions().setUseChannel(request.useChannel != 0);
                timer.filterOptions().setChannelMode(request.useChannel);
                timer.channelOptions().setChannels(request.channels);
                timer.channelOptions().setChannelMinId(request.channelMin);
                timer.channelOptions().setChannelMaxId(request.channelMax);
                timer.filterOptions().setUseDuration(request.useDuration);
                timer.filterOptions().setDurationMinMinutes(request.durationMinMinutes);
                timer.filterOptions().setDurationMaxMinutes(request.durationMaxMinutes);
                timer.filterOptions().setUseTime(request.useTime);
                timer.filterOptions().setStartTime(request.startTime);
                timer.filterOptions().setStopTime(request.stopTime);
                timer.filterOptions().setUseDayOfWeek(request.useDayOfWeek);
                timer.filterOptions().setDayOfWeek(request.dayOfWeek);
                const std::vector<VdrChannel> channels =
                    request.useChannel != 0 && vdrSnapshotReadService_
                        ? vdrSnapshotReadService_->getChannelsForBackend(request.backendId)
                        : std::vector<VdrChannel>{};
                SearchTimerPreviewService service;
                const auto preview = service.preview(
                    timer, *events, 0, 0, channels);
                result.warnings = preview.warnings();
                result.backendId = request.backendId;
                result.totalCount = preview.totalCount();
                std::set<std::string> matchedChannels;
                for (const auto& match : preview.searchResult().matches())
                {
                    const auto& event = match.event();
                    if (!event.channelId.empty()) matchedChannels.insert(event.channelId);
                    if (!event.startTime.empty())
                    {
                        if (result.nextStartTime.empty() || event.startTime < result.nextStartTime)
                            result.nextStartTime = event.startTime;
                        if (result.latestStartTime.empty() || event.startTime > result.latestStartTime)
                            result.latestStartTime = event.startTime;
                    }
                    if (result.items.size() >= request.limit) continue;
                    PublicSearchTimerPreviewEvent item;
                    item.title = event.title;
                    item.subtitle = event.subtitle;
                    item.channelId = event.channelId;
                    item.startTime = event.startTime;
                    item.endTime = event.endTime;
                    item.description = event.description;
                    item.durationSeconds = event.durationSeconds;
                    item.contentDescriptors = event.contentDescriptors;
                    item.parentalRating = event.parentalRating;
                    item.matchedFields = match.matchedFields();
                    result.items.push_back(std::move(item));
                }
                result.channelCount = static_cast<int>(matchedChannels.size());
                result.status = PublicSearchTimerPreviewStatus::ok;
                return result;
            }

            const RestfulApiSearchTimerAdapter* adapter = nullptr;
            for (const auto& context : backendRuntimeContexts_)
                if (context && context->backendId == request.backendId &&
                    context->searchTimerAdapter)
                {
                    adapter = context->searchTimerAdapter.get();
                    break;
                }
            if (!adapter) return result;
            const auto catalogue = adapter->list(
                SearchTimerQuery::byBackend(request.backendId));
            if (!catalogue.available() ||
                catalogue.totalCount() != catalogue.returnedCount())
                return result;
            const auto publicIds = publicSearchTimerIdentities_
                ->reconcileAuthoritativeSnapshot(request.backendId,
                    catalogue.items());
            if (!publicIds || publicIds->size() != catalogue.items().size())
                return result;

            std::size_t identityIndex = 0U;
            for (const auto& timer : catalogue.items())
            {
                if (timer.backendId() != request.backendId ||
                    timer.backendNativeId().empty() ||
                    timer.name().empty() || timer.query().empty() ||
                    timer.name().size() > 1024U ||
                    timer.query().size() > 1024U)
                    return result;
                const std::string& publicId = (*publicIds)[identityIndex++];
                if (publicId != request.searchTimerId) continue;

                SearchTimerPreviewService service;
                const std::vector<VdrChannel> channels =
                    vdrSnapshotReadService_
                        ? vdrSnapshotReadService_->getChannelsForBackend(request.backendId)
                        : std::vector<VdrChannel>{};
                const auto preview = service.preview(
                    timer, *events, static_cast<int>(request.limit), 0, channels);
                result.searchTimerId = publicId;
                result.backendId = request.backendId;
                result.totalCount = preview.totalCount();
                for (const auto& match : preview.searchResult().matches())
                {
                    const auto& event = match.event();
                    PublicSearchTimerPreviewEvent item;
                    item.title = event.title;
                    item.subtitle = event.subtitle;
                    item.channelId = event.channelId;
                    item.startTime = event.startTime;
                    item.endTime = event.endTime;
                    result.items.push_back(std::move(item));
                }
                result.status = PublicSearchTimerPreviewStatus::ok;
                return result;
            }
            result.status = PublicSearchTimerPreviewStatus::notFound;
            return result;
        });

    PublicApiRuntime::instance().registerAccountLookup(
        [this](const std::string& accountId)
        {
            PublicAccountLookupResult result;
            if (!humanAccountReadService_)
            {
                result.status =
                    PublicAccountLookupStatus::unavailable;
                return result;
            }

            const HumanAccountLookupResult found =
                humanAccountReadService_->find(accountId);

            switch (found.status)
            {
                case HumanAccountRepositoryStatus::ok:
                    result.account.accountId =
                        found.account.accountId;
                    result.account.actorId =
                        found.account.actorId;
                    result.account.displayName =
                        found.account.displayName;
                    result.account.active =
                        found.account.active;
                    result.account.resourceRevision =
                        "account:" +
                        std::to_string(found.account.revision);
                    result.status =
                        PublicAccountLookupStatus::ok;
                    return result;

                case HumanAccountRepositoryStatus::invalid:
                    result.status =
                        PublicAccountLookupStatus::invalid;
                    return result;

                case HumanAccountRepositoryStatus::notFound:
                    result.status =
                        PublicAccountLookupStatus::notFound;
                    return result;

                case HumanAccountRepositoryStatus::revisionConflict:
                case HumanAccountRepositoryStatus::storageError:
                    result.status =
                        PublicAccountLookupStatus::unavailable;
                    return result;
            }

            result.status =
                PublicAccountLookupStatus::unavailable;
            return result;
        });

    PublicApiRuntime::instance().registerAccountCollectionLookup(
        [this](const PublicAccountCollectionRequest& request)
        {
            PublicAccountCollectionResult result;
            if (!humanAccountReadService_ ||
                request.limit == 0U ||
                request.limit > 100U)
            {
                result.status =
                    PublicAccountCollectionStatus::unavailable;
                return result;
            }

            const HumanAccountListResult listed =
                humanAccountReadService_->list();
            if (listed.status != HumanAccountRepositoryStatus::ok)
            {
                result.status =
                    PublicAccountCollectionStatus::unavailable;
                return result;
            }

            std::vector<PublicAccountCollectionItem> eligible;
            for (const HumanAccountRecord& account : listed.accounts)
            {
                if (!request.afterAccountId.empty() &&
                    account.accountId <= request.afterAccountId)
                {
                    continue;
                }

                PublicAccountCollectionItem item;
                item.accountId = account.accountId;
                item.actorId = account.actorId;
                item.displayName = account.displayName;
                item.active = account.active;
                eligible.push_back(std::move(item));
            }

            result.hasMore = eligible.size() > request.limit;
            if (result.hasMore)
                eligible.resize(request.limit);
            result.accounts = std::move(eligible);
            result.status = PublicAccountCollectionStatus::ok;
            return result;
        });

    PublicApiRuntime::instance().registerBackendCollectionLookup(
        [this](const PublicBackendCollectionRequest& request)
        {
            PublicBackendCollectionResult result;
            if (!backendRegistryService_ ||
                request.limit == 0U ||
                request.limit > 100U)
            {
                result.status =
                    PublicBackendCollectionStatus::unavailable;
                return result;
            }

            std::vector<BackendNode> registered =
                backendRegistryService_->listBackends();
            std::sort(
                registered.begin(),
                registered.end(),
                [](const BackendNode& lhs, const BackendNode& rhs)
                {
                    return lhs.backendId < rhs.backendId;
                });

            const bool wildcard =
                std::find(
                    request.authorizedBackendIds.begin(),
                    request.authorizedBackendIds.end(),
                    std::string("*")) !=
                request.authorizedBackendIds.end();

            std::vector<PublicBackendCollectionItem> eligible;
            for (const BackendNode& backend : registered)
            {
                const bool authorized =
                    wildcard ||
                    std::binary_search(
                        request.authorizedBackendIds.begin(),
                        request.authorizedBackendIds.end(),
                        backend.backendId);
                const bool afterCursor =
                    request.afterBackendId.empty() ||
                    backend.backendId > request.afterBackendId;
                if (!authorized || !afterCursor)
                    continue;

                PublicBackendCollectionItem item;
                item.backendId = backend.backendId;
                item.name = backend.backendName;
                item.enabled = backend.enabled;
                item.online = backend.online;
                eligible.push_back(std::move(item));
            }

            result.hasMore =
                eligible.size() > request.limit;
            if (result.hasMore)
                eligible.resize(request.limit);
            result.backends = std::move(eligible);
            result.status =
                PublicBackendCollectionStatus::ok;
            return result;
        });

    // Public-v1 is an authorized projection of the exact Web search result,
    // not another search or a blanket-fail per-result consistency gate.
    PublicApiRuntime::instance().registerSearchLookup(
        [this](const PublicSearchRequest& request)
        {
            PublicSearchResult unavailable;
            if (!backendRegistryService_ || !publicRecordingIdentities_ ||
                !vdrSnapshotReadService_ || request.backendId.empty() ||
                request.limit == 0U || request.limit > (request.combined ? 50U : 30U))
            {
                std::cerr << "Public-v1 search unavailable: runtime dependency"
                          << std::endl;
                return unavailable;
            }
            const auto backend =
                backendRegistryService_->getBackend(request.backendId);
            if (!backend.has_value() || !backend->enabled || !backend->online)
            {
                std::cerr << "Public-v1 search unavailable: backend offline"
                          << std::endl;
                return unavailable;
            }
            // Recording identities require a current VDR snapshot to prevent
            // obsolete index entries from exposing deleted recordings.
            // EPG search reads the shared search index, not the snapshot.
            if (!request.epg &&
                !vdrSnapshotReadService_->hasSnapshotForBackend(request.backendId))
            {
                std::cerr << "Public-v1 search unavailable: snapshot missing"
                          << std::endl;
                return unavailable;
            }

            const auto searched = GlobalSearchApiRuntime::instance().searchPublic(
                request.backendId, request.query,
                request.epgFrom, request.epgUntil,
                static_cast<int>(request.limit),
                static_cast<int>(request.offset), !request.epg, request.personOnly);
            if (!searched || searched->status != "ready")
            {
                std::cerr << "Public-v1 search unavailable: shared search"
                          << std::endl;
                return unavailable;
            }

            std::vector<VdrRecording> snapshot;
            if (!request.epg)
            {
                // Fast startup deliberately omits recordings from the VDR
                // snapshot. Resolve the bounded search page and matched
                // portrait owners from the same warmed cache as Web/detail.
                if (vdrRecordingCacheRepository_ &&
                    vdrRecordingCacheRepository_->statusForBackend(
                        request.backendId).hasReadableInventory())
                {
                    std::set<std::string> owners, personKeys;
                    for (const auto& hit : searched->recordings)
                    {
                        if (hit.backendId != request.backendId) continue;
                        owners.insert(hit.backendNativeId);
                        if (!hit.personKey.empty()) personKeys.insert(hit.personKey);
                    }
                    if (request.combined)
                        for (const auto& hit : searched->epg)
                            if (hit.backendId == request.backendId &&
                                !hit.personKey.empty())
                                personKeys.insert(hit.personKey);
                    for (const auto& portrait : searched->portraits)
                        if (personKeys.erase(portrait.personKey) != 0U)
                            owners.insert(portrait.backendNativeId);
                    for (const auto& owner : owners)
                    {
                        VdrRecording recording;
                        if (!owner.empty() &&
                            vdrRecordingCacheRepository_->findByBackendNativeId(
                                request.backendId, owner, recording) &&
                            recording.backendId == request.backendId &&
                            recording.backendNativeId == owner)
                            snapshot.push_back(std::move(recording));
                    }
                }
                else
                    snapshot = vdrSnapshotReadService_->getRecordingsForBackend(
                        request.backendId);
            }
            PublicSearchResult response = PublicSearchProjection::project(
                request, *searched, snapshot,
                [this](const std::string& backendId,
                       const std::string& nativeId)
                {
                    return publicRecordingIdentities_->resolveOrCreate(
                        backendId, nativeId);
                },
                [](const VdrRecording& recording,
                   const GlobalSearchPersonPortrait& portrait) {
                    return VdrRecordingFolderController::publicManualPortraitArtworkId(
                        recording, portrait.index, portrait.assignmentRevision,
                        portrait.localPath);
                },
                [](const VdrRecording& recording,
                   const GlobalSearchRecording& hit) {
                    return VdrRecordingFolderController::publicSearchPreferredArtworkId(
                        recording, hit.preferredArtworkPath,
                        hit.preferredArtworkWidth, hit.preferredArtworkHeight,
                        hit.manualArtworkSelected, hit.preferredArtworkManualRevision);
                });

            const std::size_t original = request.epg
                ? searched->epg.size() : searched->recordings.size();
            if (response.status != PublicSearchStatus::ok)
                std::cerr << "Public-v1 search unavailable: projection contract"
                          << std::endl;
            else if (response.items.size() != original)
                std::cerr << "Public-v1 search: filtered "
                          << (original - response.items.size())
                          << " stale or invalid entries" << std::endl;
            return response;
        });

    PublicApiRuntime::instance().registerRecordingCollectionLookup(
        [this](const PublicRecordingCollectionRequest& request)
        {
            PublicRecordingCollectionResult result;
            if (!backendRegistryService_ || !vdrSnapshotReadService_ ||
                !publicRecordingIdentities_ ||
                (request.browseFolders && !vdrRecordingCacheRepository_) ||
                request.backendId.empty() ||
                request.limit == 0U || request.limit > 100U)
            {
                result.status = PublicRecordingCollectionStatus::invalid;
                return result;
            }

            const auto backend =
                backendRegistryService_->getBackend(request.backendId);
            if (!backend.has_value() || !backend->enabled ||
                !backend->online ||
                !vdrSnapshotReadService_->hasSnapshotForBackend(
                    request.backendId))
            {
                std::cerr << "Public-v1 Recording browse unavailable: "
                             "backend/snapshot precondition failed" << std::endl;
                result.status = PublicRecordingCollectionStatus::unavailable;
                return result;
            }

            if (request.browseFolders)
            {
                // One mixed page from the existing Home hierarchy, including
                // its embedded leaves and representative recordings.
                VdrRecordingFolderPage page;
                if (!vdrRecordingCacheRepository_->folderPageForBackendByPublicId(
                        request.backendId, request.folderId,
                        static_cast<int>(request.limit), static_cast<int>(request.offset), page, true))
                {
                    result.status = PublicRecordingCollectionStatus::invalid;
                    return result;
                }

                PublicRecordingFolderContext context;
                context.folderId = request.folderId;
                context.parentFolderId = page.parentPath.empty() ? std::string{} :
                    VdrRecordingCacheRepository::publicFolderId(request.backendId, page.parentPath);
                context.folderCount = page.folderCount - page.singleRecordingLeafCount;
                context.recordingCount = page.recordingCount + page.singleRecordingLeafCount;
                context.catalogTotalCount = page.totalCount;
                context.cacheState = page.cacheState;
                context.cacheReady = page.cacheReady;
                std::string prefix;
                std::size_t start = 0;
                while (start < page.path.size())
                {
                    const auto end = page.path.find('/', start);
                    const auto part = page.path.substr(start,
                        end == std::string::npos ? std::string::npos : end - start);
                    if (!part.empty())
                    {
                        if (!prefix.empty()) prefix += '/';
                        prefix += part;
                        context.breadcrumbs.emplace_back(
                            VdrRecordingCacheRepository::publicFolderId(request.backendId, prefix),
                            PublicRecordingDisplayName::decodeDisplayText(part));
                    }
                    if (end == std::string::npos) break;
                    start = end + 1U;
                }

                std::vector<std::string> nativeIds;
                const auto addNative = [&](const VdrRecording& recording) {
                    if (std::find(nativeIds.begin(), nativeIds.end(), recording.backendNativeId) == nativeIds.end())
                        nativeIds.push_back(recording.backendNativeId);
                };
                for (const auto& child : page.folders)
                {
                    if (child.singleRecordingLeaf) addNative(child.singleRecording);
                    else if (child.hasRepresentativeRecording) addNative(child.representativeRecording);
                }
                for (const auto& recording : page.recordings) addNative(recording);
                GenreRecordingPage cardPage;
                if (!nativeIds.empty() &&
                    !GenreBrowserApiRuntime::instance().recordingCards(request.backendId, nativeIds, cardPage))
                    cardPage = GenreRecordingPage{};
                // Folder membership is a browse snapshot, whereas the image
                // endpoint resolves the current persisted recording. Mint
                // artwork identities from the same current row as that owner.
                std::map<std::string, VdrRecording> artworkInventory;
                for (auto& recording : vdrRecordingCacheRepository_->findForBackendNativeIds(
                         request.backendId, std::set<std::string>(nativeIds.begin(), nativeIds.end())))
                    artworkInventory.try_emplace(recording.backendNativeId, std::move(recording));
                const auto manualAssignments = metadataController_ && !nativeIds.empty()
                    ? metadataController_->findManualRecordingMetadataForBackend(request.backendId)
                    : std::map<std::string, ManualRecordingMetadataAssignment>{};

                PublicRecordingCollectionProjection projector(*publicRecordingIdentities_);
                const auto project = [&](const VdrRecording& recording, PublicRecordingCollectionItem& entry) {
                    const auto visible = projector.project(request.backendId, {recording}, true);
                    if (!visible.valid || visible.items.size() != 1U) return false;
                    const auto& item = visible.items.front();
                    entry.recordingId = item.recordingId;
                    entry.backendId = item.backendId;
                    entry.title = item.title;
                    entry.recordedAt = item.recordedAt;
                    entry.durationSeconds = item.durationSeconds;
                    entry.durationKnown = item.durationKnown;
                    entry.edited = item.edited;
                    entry.description = item.description;
                    entry.sizeMb = item.sizeMb;
                    ManualRecordingMetadataAssignment manual;
                    for (const auto* key : {&recording.backendNativeId, &recording.path, &recording.id})
                    {
                        if (key->empty()) continue;
                        const auto found = manualAssignments.find(*key);
                        if (found != manualAssignments.end()) { manual = found->second; break; }
                    }
                    if (manual.found && manual.relationshipLocked)
                    {
                        if (!manual.title.empty()) entry.title = manual.title;
                        entry.subtitle = vdrsuite::rest::manual_recording_metadata_json::seasonEpisodeLabel(manual);
                        if (!manual.overview.empty())
                        {
                            std::size_t length = std::min<std::size_t>(2048U, manual.overview.size());
                            while (length < manual.overview.size() && length > 0U &&
                                (static_cast<unsigned char>(manual.overview[length]) & 0xc0U) == 0x80U) --length;
                            entry.description = manual.overview.substr(0, length);
                        }
                    }
                    else entry.subtitle = VdrRecordingMetadataJsonSerializer::presentationSubtitle(recording);
                    const auto current = artworkInventory.find(recording.backendNativeId);
                    const auto& artworkRecording = current == artworkInventory.end()
                        ? recording : current->second;
                    projectPublicRecordingCard(request.backendId, artworkRecording, manual, cardPage, entry);
                    // The compact Genre summary is not the authoritative
                    // native artwork repository. Reuse the existing fallback
                    // only for a missing ID, without loading cast or detail.
                    if (entry.preferredArtworkId.empty())
                        entry.preferredArtworkId = resolveContinueWatchingPreferredArtwork(
                            artworkRecording, manual);
                    return true;
                };
                for (const auto& child : page.folders)
                {
                    PublicRecordingFolderItem entry;
                    entry.folderId = VdrRecordingCacheRepository::publicFolderId(request.backendId, child.path);
                    entry.name = PublicRecordingDisplayName::decodeDisplayText(child.name);
                    entry.recordingCount = child.recordingCount;
                    entry.singleRecordingLeaf = child.singleRecordingLeaf;
                    if (child.singleRecordingLeaf)
                    {
                        if (!project(child.singleRecording, entry.singleRecording) ||
                            !addPublicNativeMatchProof(request, child.singleRecording,
                                entry.singleRecording)) return result;
                    }
                    else if (child.hasRepresentativeRecording)
                    {
                        if (!project(child.representativeRecording, entry.representativeRecording)) return result;
                    }
                    result.folders.push_back(std::move(entry));
                }
                for (const auto& recording : page.recordings)
                {
                    PublicRecordingCollectionItem entry;
                    if (!project(recording, entry) ||
                        !addPublicNativeMatchProof(request, recording, entry)) return result;
                    result.recordings.push_back(std::move(entry));
                }
                result.totalEntries = static_cast<std::size_t>(page.folderCount) +
                    static_cast<std::size_t>(page.recordingCount);
                result.hasMore = request.offset + result.folders.size() + result.recordings.size() < result.totalEntries;
                result.folderContext = std::move(context);
                result.status = PublicRecordingCollectionStatus::ok;
                return result;
            }

            // ADR-0035 intentionally skips recordings in the startup snapshot.
            // Use the same warmed backend cache as Web/Home folder browsing.
            if (!vdrRecordingCacheRepository_)
            {
                result.status = PublicRecordingCollectionStatus::unavailable;
                return result;
            }
            const auto cacheStatus =
                vdrRecordingCacheRepository_->statusForBackend(request.backendId);
            if (!cacheStatus.hasReadableInventory())
            {
                result.status = PublicRecordingCollectionStatus::unavailable;
                return result;
            }
            if (request.homeView == "movie-collection")
            {
                // Resolve the clicked public Recording against the current backend.
                // Neither the opaque group key nor a native provider ID authorizes a read.
                PublicRecordingPlaybackTargetResolver resolver(*publicRecordingIdentities_,
                    *vdrRecordingCacheRepository_);
                const auto anchor = resolver.resolveForRead(request.backendId, request.movieCollectionOf);
                if (anchor.status != PublicRecordingPlaybackTargetStatus::ready)
                {
                    result.status = PublicRecordingCollectionStatus::ok;
                    return result;
                }
                auto& genres = GenreBrowserApiRuntime::instance();
                GenreRecordingPage anchorPage;
                if (!genres.recordingCards(request.backendId, {anchor.recording.backendNativeId}, anchorPage))
                    return result;
                if (anchorPage.recordings.size() != 1U)
                {
                    result.status = PublicRecordingCollectionStatus::ok;
                    return result;
                }
                const auto& group = anchorPage.recordings.front();
                if (group.movieCollectionName.empty() ||
                    PublicSeriesGroupKey::movieCollection(request.backendId, group.seriesProvider,
                        group.movieCollectionId) != request.movieCollectionKey)
                {
                    result.status = PublicRecordingCollectionStatus::ok;
                    return result;
                }
                GenreRecordingPage members;
                if (!genres.movieCollectionPage(request.backendId, group.seriesProvider,
                    group.movieCollectionId, static_cast<int>(request.limit),
                    static_cast<int>(request.offset), members)) return result;
                std::set<std::string> nativeIds;
                for (const auto& member : members.recordings) nativeIds.insert(member.backendNativeId);
                const auto recordings = nativeIds.empty() ? std::vector<VdrRecording>{} :
                    vdrRecordingCacheRepository_->findForBackendNativeIds(request.backendId, nativeIds);
                PublicRecordingCollectionProjection projection(*publicRecordingIdentities_);
                for (const auto& member : members.recordings)
                {
                    const auto found = std::find_if(recordings.begin(), recordings.end(),
                        [&](const auto& r) { return r.backendNativeId == member.backendNativeId; });
                    if (found == recordings.end()) return PublicRecordingCollectionResult{};
                    const auto visible = projection.project(request.backendId, {*found});
                    if (!visible.valid || visible.items.size() != 1U) return PublicRecordingCollectionResult{};
                    const auto& item = visible.items.front();
                    PublicRecordingCollectionItem entry;
                    entry.recordingId = item.recordingId;
                    entry.backendId = item.backendId;
                    entry.title = member.seriesTitle.empty() ? item.title : member.seriesTitle;
                    entry.subtitle = VdrRecordingMetadataJsonSerializer::presentationSubtitle(*found);
                    entry.recordedAt = item.recordedAt;
                    entry.durationSeconds = item.durationSeconds;
                    entry.durationKnown = item.durationKnown;
                    entry.edited = item.edited;
                    entry.description = item.description;
                    entry.sizeMb = item.sizeMb;
                    projectPublicRecordingCard(request.backendId, *found, {}, members, entry);
                    if (!addPublicNativeMatchProof(request, *found, entry))
                        return PublicRecordingCollectionResult{};
                    if (entry.preferredArtworkId.empty())
                        entry.preferredArtworkId = resolveContinueWatchingPreferredArtwork(*found, {});
                    result.recordings.push_back(std::move(entry));
                }
                result.totalEntries = static_cast<std::size_t>(members.totalCount);
                result.hasMore = request.offset + result.recordings.size() < result.totalEntries;
                result.status = PublicRecordingCollectionStatus::ok;
                return result;
            }
            if (!request.homeView.empty())
            {
                if (!vdrRecordingQueryController_)
                    return result;
                const auto page = vdrRecordingQueryController_->homePage(
                    request.backendId, request.homeView == "movies",
                    request.movieReleaseYearFrom, request.movieReleaseYearTo,
                    static_cast<int>(request.limit), static_cast<int>(request.offset));
                GenreRecordingPage cardPage;
                // Movies need the same persisted native poster selection as
                // newly recorded cards, not only provider snapshot artwork.
                {
                    std::vector<std::string> nativeIds;
                    for (const auto& row : page.items)
                        nativeIds.push_back(row.recording.backendNativeId);
                    // The authoritative Home page is already selected. Optional
                    // card summaries may lag a cache refresh or be unavailable.
                    // Keep the page and let projectPublicRecordingCard use its
                    // existing manual/cached fallback for each missing summary.
                    if (!nativeIds.empty() &&
                        !GenreBrowserApiRuntime::instance().recordingCards(
                            request.backendId, nativeIds, cardPage))
                        cardPage = GenreRecordingPage{};
                }
                PublicRecordingCollectionProjection projection(*publicRecordingIdentities_);
                for (const auto& row : page.items)
                {
                    const auto visible = projection.project(request.backendId, {row.recording});
                    if (!visible.valid || visible.items.size() != 1U)
                        return PublicRecordingCollectionResult{};
                    const auto& item = visible.items.front();
                    PublicRecordingCollectionItem entry;
                    entry.recordingId = item.recordingId;
                    entry.backendId = item.backendId;
                    entry.title = row.title.empty() ? item.title : row.title;
                    entry.subtitle = row.subtitle;
                    entry.releaseDate = row.releaseDate;
                    // Use the same batch-selected manual assignment as the Web
                    // query. No second metadata lookup or image request.
                    const auto& manual = row.manualAssignment;
                    projectPublicRecordingCard(request.backendId, row.recording, manual, cardPage, entry);
                    // Same native-only artwork fallback as folder/Continue
                    // Watching cards when the compact summary lacks an ID.
                    if (entry.preferredArtworkId.empty())
                        entry.preferredArtworkId = resolveContinueWatchingPreferredArtwork(
                            row.recording, manual);
                    entry.recordedAt = item.recordedAt;
                    entry.durationSeconds = item.durationSeconds;
                    entry.durationKnown = item.durationKnown;
                    entry.edited = item.edited;
                    entry.description = item.description;
                    entry.sizeMb = item.sizeMb;
                    if (!addPublicNativeMatchProof(request, row.recording, entry))
                        return PublicRecordingCollectionResult{};
                    result.recordings.push_back(std::move(entry));
                }
                result.totalEntries = static_cast<std::size_t>(std::max(0, page.totalCount));
                result.hasMore = request.offset + result.recordings.size() < result.totalEntries;
                result.status = PublicRecordingCollectionStatus::ok;
                return result;
            }
            const auto cached =
                vdrRecordingCacheRepository_->findAllForBackend(request.backendId);
            if (cached.empty() && cacheStatus.totalCount > 0)
            {
                result.status = PublicRecordingCollectionStatus::unavailable;
                return result;
            }
            PublicRecordingCollectionProjection projection(
                *publicRecordingIdentities_);
            const auto page = projection.project(request.backendId, cached);
            if (!page.valid)
            {
                result.status = PublicRecordingCollectionStatus::unavailable;
                return result;
            }

            std::vector<PublicRecordingReadItem> records = page.items;
            std::sort(records.begin(), records.end(),
                [](const PublicRecordingReadItem& lhs,
                   const PublicRecordingReadItem& rhs) {
                    return lhs.recordingId < rhs.recordingId;
                });
            for (const auto& item : records)
            {
                if (!request.afterRecordingId.empty() &&
                    item.recordingId <= request.afterRecordingId)
                    continue;

                if (result.recordings.size() >= request.limit)
                {
                    result.hasMore = true;
                    break;
                }

                PublicRecordingCollectionItem view;
                view.recordingId = item.recordingId;
                view.backendId = item.backendId;
                view.title = item.title;
                view.recordedAt = item.recordedAt;
                view.durationSeconds = item.durationSeconds;
                view.durationKnown = item.durationKnown;
                view.edited = item.edited;
                view.description = item.description;
                view.sizeMb = item.sizeMb;
                result.recordings.push_back(std::move(view));
            }
            result.status = PublicRecordingCollectionStatus::ok;
            return result;
        });

    // M1: the same warmed backend cache + persistent rec_ mapping as the
    // Public-v1 Recording collection. Never select by a user-supplied VDR
    // filename or route through a private metadata endpoint.
    PublicApiRuntime::instance().registerRecordingDetailLookup(
        [this](const PublicRecordingDetailRequest& request)
        {
            PublicRecordingDetailResult result;
            if (request.backendId.empty() || request.backendId == "*" ||
                request.recordingId.size() != 36U)
            {
                result.status = PublicRecordingDetailStatus::invalid;
                return result;
            }

            if (!backendRegistryService_ || !vdrSnapshotReadService_ ||
                !vdrRecordingCacheRepository_ || !publicRecordingIdentities_)
                return result;

            const auto backend =
                backendRegistryService_->getBackend(request.backendId);
            if (!backend.has_value() || !backend->enabled ||
                !backend->online ||
                !vdrSnapshotReadService_->hasSnapshotForBackend(
                    request.backendId) ||
                !vdrRecordingCacheRepository_->statusForBackend(
                    request.backendId).hasReadableInventory())
                return result;

            PublicRecordingPlaybackTargetResolver resolver(
                *publicRecordingIdentities_,
                *vdrRecordingCacheRepository_);
            const auto found = resolver.resolveForRead(
                request.backendId, request.recordingId);
            if (found.status == PublicRecordingPlaybackTargetStatus::invalidRequest)
            {
                result.status = PublicRecordingDetailStatus::invalid;
                return result;
            }
            if (found.status != PublicRecordingPlaybackTargetStatus::ready)
            {
                result.status = PublicRecordingDetailStatus::notFound;
                return result;
            }

            // Reuse the existing Recording presentation, including path-
            // derived display name, edited flag and capped synopsis.
            PublicRecordingCollectionProjection projector(
                *publicRecordingIdentities_);
            const auto displayed = projector.project(
                request.backendId, {found.recording});
            if (!displayed.valid || displayed.items.size() != 1U ||
                displayed.items.front().recordingId != request.recordingId)
                return result;

            auto detail = PublicRecordingMetadataDetailProjection::project(
                request.backendId, request.recordingId,
                found.recording, displayed.items.front());
            if (!detail || !metadataRepository_)
                return result;

            // Reuse the Web manual assignment and canonical cache-key
            // resolution. This lookup performs no metadata schema creation,
            // scraper fetch, mutation or portrait materialization.
            const auto manual =
                metadataRepository_->getManualRecordingMetadataReadOnly(
                    request.backendId, found.recording.backendNativeId);
            if (!PublicRecordingMetadataDetailProjection::applyManualAssignment(
                    request.backendId, manual, *detail))
                return result;
            VdrRecordingNativeMetadataRecord nativeDetail;
            if (detail->metadataSource != "manual" && vdrRecordingFolderController_)
            {
                nativeDetail = vdrRecordingFolderController_->findNativeMetadata(
                    request.backendId, found.recording.backendNativeId);
                PublicRecordingMetadataDetailProjection::applyNativeDetails(
                    found.recording, nativeDetail, *detail);
            }
            const auto metadataArtwork = VdrRecordingFolderController::publicMetadataArtwork(
                found.recording, manual, nativeDetail);

            // The Web's canonical, separately assigned Genre belongs to the
            // same backend-native Recording, whether or not manual metadata
            // is selected. Read without creating/reconciling the Genre index.
            const auto manualGenreId =
                metadataRepository_->getManualRecordingGenreReadOnly(
                    request.backendId, found.recording.backendNativeId);
            if (manualGenreId.size() > 128U ||
                std::any_of(manualGenreId.begin(), manualGenreId.end(),
                    [](unsigned char c) {
                        return c < 0x20U || c == 0x7fU;
                    }))
                return result;

            // Identity can be retired/rebound during multiple readonly DB
            // lookups; never expose stale manual metadata across rebinding.
            const auto bound = publicRecordingIdentities_->find(
                request.backendId, found.recording.backendNativeId);
            if (!bound || *bound != request.recordingId)
            {
                result.status = PublicRecordingDetailStatus::notFound;
                return result;
            }

            const auto& source = *detail;
            auto& out = result.item;
            out.recording.recordingId = source.recording.recordingId;
            out.recording.backendId = source.recording.backendId;
            out.recording.title = source.recording.title;
            out.recording.recordedAt = source.recording.recordedAt;
            out.recording.durationSeconds = source.recording.durationSeconds;
            out.recording.durationKnown = source.recording.durationKnown;
            out.recording.edited = source.recording.edited;
            out.recording.description = source.recording.description;
            out.recording.sizeMb = source.recording.sizeMb;
            if (request.nativeMatch) {
                // Opt-in equality proof; never return the native path itself.
                out.nativeMatchProof = publicRecordingNativeMatchProof(
                    request.backendId, request.recordingId,
                    found.recording.backendNativeId);
                if (out.nativeMatchProof.empty())
                    return PublicRecordingDetailResult{};
            }
            out.metadataState = source.metadataState;
            out.metadataSettled = source.metadataSettled;
            out.metadataSource = source.metadataSource;
            out.contentKind = source.contentKind;
            out.epgTitle = source.epgTitle;
            out.subtitle = source.subtitle;
            out.epgDescription = source.epgDescription;
            out.providerTitle = source.providerTitle;
            out.overview = source.overview;
            out.originalTitle = source.originalTitle;
            out.tagline = source.tagline;
            out.seriesTitle = source.seriesTitle;
            out.episodeTitle = source.episodeTitle;
            out.genreText = source.genreText;
            out.manualGenreId = manualGenreId;
            out.releaseDate = source.releaseDate;
            out.seasonNumber = source.seasonNumber;
            out.episodeNumber = source.episodeNumber;
            out.providerRuntimeMinutes = source.providerRuntimeMinutes;
            out.manualAssignmentId = source.manualAssignmentId;
            out.metadataEntityId = source.metadataEntityId;
            out.manualRevision = source.manualRevision;
            out.firstAired = source.firstAired;
            out.statusText = source.statusText;
            out.collectionName = source.collectionName;
            out.imdbId = source.imdbId;
            out.absoluteEpisodeNumber = source.absoluteEpisodeNumber;
            out.voteAverage = source.voteAverage;
            out.voteCount = source.voteCount;
            out.trailerLookupAvailable =
                !VdrRecordingFolderController::metadataTrailerIdentity(
                    found.recording, manual, nativeDetail).first.empty();
            out.genres = source.genres;
            out.productionCountries = source.productionCountries;
            out.networks = source.networks;
            for (const auto& person : source.people)
            {
                PublicRecordingDetailItem::Person projected{
                    person.role, person.name, person.characterName, {}};
                const auto image = std::find_if(metadataArtwork.begin(),
                    metadataArtwork.end(), [&person](const auto& entry) {
                        return entry.kind == "person" &&
                            static_cast<std::size_t>(entry.index) == person.sourceIndex;
                    });
                if (image != metadataArtwork.end())
                    projected.image = {image->artworkId, image->width, image->height};
                out.people.push_back(std::move(projected));
            }
            for (const auto& entry : metadataArtwork)
            {
                if (entry.kind == "preferred")
                    out.preferredArtwork = {entry.artworkId, entry.width, entry.height};
                else if (entry.kind == "gallery")
                    out.images.push_back({entry.orientation,
                        {entry.artworkId, entry.width, entry.height}});
            }
            result.status = PublicRecordingDetailStatus::ok;
            return result;
        });

    // Same Suite Genre index as the Web frontend; Public-v1 only projects
    // authorized, paginated and opaque-ID read models.
    PublicApiRuntime::instance().registerGenreCollectionLookup(
        [this](const PublicGenreCollectionRequest& request)
        {
            PublicGenreCollectionResult result;
            if (!backendRegistryService_ || request.backendId.empty() ||
                request.limit == 0U || request.limit > (request.recordings ? 100U : 30U) ||
                request.offset > 1000000U)
            {
                result.status = PublicGenreCollectionStatus::invalid;
                return result;
            }
            auto& genres = GenreBrowserApiRuntime::instance();
            if (!request.recordings)
                return genres.recordingOverviewPage(request, *backendRegistryService_);

            // Only membership needs the existing native-recording projection.
            if (!vdrSnapshotReadService_ || !publicRecordingIdentities_)
            {
                result.status = PublicGenreCollectionStatus::invalid;
                return result;
            }
            const auto backend =
                backendRegistryService_->getBackend(request.backendId);
            if (!backend.has_value() || !backend->enabled ||
                !backend->online ||
                !vdrSnapshotReadService_->hasSnapshotForBackend(
                    request.backendId))
                return result;

            {
                GenreRecordingPage page;
                if (!genres.recordingPage(request.backendId,
                    request.genreId, static_cast<int>(request.limit),
                    static_cast<int>(request.offset), page) ||
                    page.totalCount < 0 ||
                    page.recordings.size() > request.limit)
                    return result;

                // The canonical Genre membership SELECT already joins the
                // persisted recording cache and returns the selected row.
                // Project that same row instead of rereading a possibly newer
                // cache generation after the page was selected.
                std::set<std::string> nativeIds;
                for (const auto& item : page.recordings)
                {
                    if (item.backendId != request.backendId ||
                        item.backendNativeId.empty() || item.title.empty() ||
                        (item.durationSeconds < 0 && item.recordingDurationKnown))
                        return PublicGenreCollectionResult{};
                    nativeIds.insert(item.backendNativeId);
                }
                const auto publicIds = publicRecordingIdentities_->resolveOrCreatePage(
                    request.backendId, nativeIds);
                if (publicIds.size() != nativeIds.size())
                    return PublicGenreCollectionResult{};
                // One settings snapshot per page, never one query per card.
                const auto covers = request.genreId == "series"
                    ? publicSeriesCovers(publicSeriesCoverService(
                        backendRuntimeContexts_, request.backendId), request.backendId)
                    : PublicSeriesCovers{};
                for (const auto& item : page.recordings)
                {
                    VdrRecording found;
                    found.id = item.id;
                    found.backendId = item.backendId;
                    found.backendNativeId = item.backendNativeId;
                    found.title = item.title;
                    found.path = item.path;
                    found.startTime = item.startTime;
                    found.durationSeconds = item.durationSeconds;
                    found.recordingDurationKnown = item.recordingDurationKnown;
                    found.sizeMb = item.sizeMb;
                    found.metadata = VdrRecordingMetadataCacheCodec::decode(item.metadataPayload);
                    PublicGenreRecordingItem view;
                    view.recordingId = publicIds.at(item.backendNativeId);
                    view.backendId = request.backendId;
                    const auto display = PublicRecordingDisplayName::project(found);
                    view.title = display.title;
                    view.edited = display.edited;
                    view.recordedAt = found.startTime;
                    view.durationSeconds = std::max(0, found.durationSeconds);
                    view.durationKnown = found.recordingDurationKnown && found.durationSeconds > 0;
                    // The selected assignment and native poster are already
                    // present in the same page-scoped Genre summary.
                    projectPublicGenreRecordingCard(request.backendId, found, item,
                        item.seriesManualRevision > 0, item.manualCardPosterReference,
                        item.seriesManualRevision, view);
                    const auto cover = publicSeriesCoverFor(covers, view);
                    if (cover != covers.end())
                    {
                        view.seriesCoverGroupKey = cover->first;
                        view.seriesCoverArtworkId =
                            publicSeriesCoverArtworkId(request.backendId, cover->second);
                    }
                    // A locked manual assignment is exclusive, including an
                    // intentionally missing poster. Otherwise reuse the same
                    // existing native artwork fallback as the Home cards.
                    if (view.preferredArtworkId.empty() && item.seriesManualRevision <= 0)
                        view.preferredArtworkId = resolveContinueWatchingPreferredArtwork(
                            found, {});
                    if (!view.seriesGroupKey.empty() && view.seriesAncestorFolderIds.empty() &&
                        found.backendNativeId.empty()) return PublicGenreCollectionResult{};
                    if (!addPublicNativeMatchProof(request, found, view))
                        return PublicGenreCollectionResult{};
                    result.recordings.push_back(std::move(view));
                }
                result.totalCount = static_cast<std::size_t>(page.totalCount);
            }
            result.status = PublicGenreCollectionStatus::ok;
            return result;
        });

    // Project exactly the established Web EPG Browse genre taxonomy.
    // Default window matches the Web GenreBrowserController (48 hours).
    PublicApiRuntime::instance().registerEpgGenreLookup(
        [this](const PublicEpgGenreRequest& request)
        {
            PublicEpgGenreResult result;
            if (!backendRegistryService_ || request.backendId.empty() ||
                request.limit == 0U || request.limit > (request.events ? 48U : 30U) ||
                request.offset > 1000000U)
            {
                result.status = PublicEpgGenreStatus::invalid;
                return result;
            }
            const auto backend = backendRegistryService_->getBackend(
                request.backendId);
            if (!backend.has_value() || !backend->enabled || !backend->online)
                return result;
            const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            const std::int64_t from = request.fromTime > 0 ? request.fromTime : now;
            const std::int64_t until = request.untilTime > from ?
                request.untilTime : from + 48 * 60 * 60;
            result.fromTime = from;
            result.untilTime = until;
            auto& genres = GenreBrowserApiRuntime::instance();
            if (request.events)
            {
                GenreEpgPage page;
                if (!genres.epgPage(request.backendId, request.contentClass,
                    request.genreId, from, until,
                    static_cast<int>(request.limit),
                    static_cast<int>(request.offset), page) ||
                    page.totalCount < 0 ||
                    page.events.size() > request.limit)
                    return result;
                result.totalCount = static_cast<std::size_t>(page.totalCount);
                for (const auto& event : page.events)
                {
                    if (event.backendId != request.backendId ||
                        event.channelId.empty() || event.eventId.empty() ||
                        event.title.empty() || event.endTime <= event.startTime)
                        return PublicEpgGenreResult{};
                    PublicEpgGenreEvent item;
                    item.backendId = request.backendId;
                    item.channelId = event.channelId;
                    item.eventId = event.eventId;
                    item.title = event.title;
                    item.subtitle = event.subtitle;
                    item.startTime = std::to_string(event.startTime);
                    item.endTime = std::to_string(event.endTime);
                    item.channelName = event.channelName;
                    item.description = event.description;
                    item.contentClass = event.contentClass;
                    item.durationSeconds = event.durationSeconds;
                    item.genreIds = event.genreIds;
                    const auto poster = genres.epgPortraitArtwork(
                        event.backendId, event.channelId, event.eventId);
                    item.artworkAvailable = poster.available || event.artworkAvailable;
                    item.portraitArtwork = poster.available;
                    item.artworkWidth = poster.available ? poster.width : event.artworkWidth;
                    item.artworkHeight = poster.available ? poster.height : event.artworkHeight;
                    result.events.push_back(std::move(item));
                }
            }
            else
            {
                GenreEpgBrowseOverview overview;
                if (!genres.epgOverview(
                    request.backendId, request.locale, from, until, overview))
                    return result;
                if (overview.distinctItemCount < 0 || overview.assignmentCount < 0)
                    return result;
                result.totalItems = static_cast<std::size_t>(overview.distinctItemCount);
                result.assignmentCount = static_cast<std::size_t>(overview.assignmentCount);
                std::vector<PublicEpgGenreItem> flat;
                for (const auto& category : overview.categories)
                {
                    if (category.id.empty() || category.label.empty() ||
                        category.itemCount < 0)
                        return PublicEpgGenreResult{};
                    PublicEpgGenreItem parent;
                    parent.genreId = category.id;
                    parent.contentClass = category.id;
                    parent.label = category.label;
                    parent.labelDe = category.labelDe;
                    parent.labelEn = category.labelEn;
                    parent.count = static_cast<std::size_t>(category.itemCount);
                    flat.push_back(std::move(parent));
                    for (const auto& child : category.children)
                    {
                        if (child.id.empty() || child.label.empty() ||
                            child.itemCount < 0)
                            return PublicEpgGenreResult{};
                        PublicEpgGenreItem item;
                        item.genreId = child.id;
                        item.contentClass = category.id;
                        item.label = category.label + " › " + child.label;
                        item.labelDe = category.labelDe + " › " + child.labelDe;
                        item.labelEn = category.labelEn + " › " + child.labelEn;
                        item.count = static_cast<std::size_t>(child.itemCount);
                        flat.push_back(std::move(item));
                    }
                }
                result.totalCount = flat.size();
                const std::size_t end = std::min(
                    result.totalCount, request.offset + request.limit);
                for (std::size_t index = request.offset; index < end; ++index)
                    result.genres.push_back(std::move(flat[index]));
            }
            result.status = PublicEpgGenreStatus::ok;
            return result;
        });

    PublicApiRuntime::instance().registerEpgNowNextLookup(
        [this](const PublicEpgNowNextRequest& request)
        {
            PublicEpgNowNextResult result;
            if (!backendRegistryService_ || !vdrSnapshotReadService_ ||
                !epgCacheServiceRegistry_ ||
                request.backendId.empty() ||
                request.channelId.empty() ||
                request.limit == 0U || request.limit > 2U)
            {
                result.status = PublicEpgNowNextStatus::invalid;
                return result;
            }
            const auto backend =
                backendRegistryService_->getBackend(request.backendId);
            if (!backend.has_value() || !backend->enabled ||
                !backend->online ||
                !vdrSnapshotReadService_
                    ->hasSnapshotForBackend(request.backendId))
            {
                return result;
            }
            const auto channels =
                vdrSnapshotReadService_
                    ->getChannelsForBackend(request.backendId);
            const auto channel = std::find_if(
                channels.begin(), channels.end(),
                [&request](const VdrChannel& item) {
                    return item.id == request.channelId;
                });
            if (channel == channels.end())
            {
                result.status = PublicEpgNowNextStatus::notFound;
                return result;
            }
            EpgCacheService* service =
                epgCacheServiceRegistry_->findService(request.backendId);
            if (service == nullptr) return result;
            const auto events = service->findNowNextPerChannelForBackend(
                request.backendId,
                request.channelId,
                request.fromTime,
                static_cast<int>(request.limit));
            if (events.size() > request.limit) return result;
            for (const VdrEvent& event : events)
            {
                if (event.channelId != request.channelId ||
                    event.title.empty() ||
                    event.startTime.empty() ||
                    event.endTime.empty() ||
                    event.durationSeconds < 0)
                    return PublicEpgNowNextResult{};
                PublicEpgNowNextItem item;
                item.channelId = event.channelId;
                item.title = event.title;
                item.subtitle = event.subtitle;
                item.startTime = event.startTime;
                item.endTime = event.endTime;
                item.durationSeconds = event.durationSeconds;
                result.events.push_back(std::move(item));
            }
            result.status = PublicEpgNowNextStatus::ok;
            return result;
        });

    PublicApiRuntime::instance().registerNativeTimersLookup(
        [this](const PublicNativeTimersRequest& request)
        {
            PublicNativeTimersResult result;
            if (!backendRegistryService_ || !vdrSnapshotReadService_ ||
                request.backendId.empty() || request.limit == 0U ||
                request.limit > 30U || request.offset > 100000U)
            {
                result.status = PublicNativeTimersStatus::invalid;
                return result;
            }
            const auto backend =
                backendRegistryService_->getBackend(request.backendId);
            if (!backend.has_value() || !backend->enabled ||
                !backend->online ||
                !vdrSnapshotReadService_
                    ->hasSnapshotForBackend(request.backendId))
                return result;

            auto timers = vdrSnapshotReadService_->getTimersForBackend(
                request.backendId);
            std::sort(timers.begin(), timers.end(),
                [](const VdrTimer& first, const VdrTimer& second) {
                    return first.id < second.id;
                });
            const std::size_t count = timers.size();
            const std::size_t begin = std::min(count, request.offset);
            const std::size_t end =
                std::min(count, begin + request.limit);
            result.hasMore = end < count;
            for (std::size_t index = begin; index < end; ++index)
            {
                const auto& timer = timers[index];
                if (timer.id.empty() || timer.id.size() > 512U)
                    return PublicNativeTimersResult{};
                PublicNativeTimerItem item;
                item.id = timer.id;
                item.channelId = timer.channelId;
                item.channelName = timer.channelName;
                item.eventId = timer.eventId;
                item.title = timer.title;
                item.directory = timer.directory;
                item.day = timer.day;
                item.weekdays = timer.weekdays;
                item.startTime = timer.startTime;
                item.endTime = timer.endTime;
                item.flags = timer.flags;
                item.priority = timer.priority;
                item.lifetime = timer.lifetime;
                item.enabled = timer.enabled;
                item.vps = timer.vps;
                item.recording = timer.recording;
                item.pending = timer.pending;
                result.timers.push_back(std::move(item));
            }
            result.status = PublicNativeTimersStatus::ok;
            return result;
        });

    // Public Device DELETE admission only reserves a durable ADR-0042
    // operation. Native side effects remain in the agent/productive runner.
    PublicApiRuntime::instance().registerNativeTimerModifyAdmission(
        [this](const PublicNativeTimerModifyRequest& request)
        {
            using namespace vdrsuite::timers;
            using namespace vdrsuite::operations;
            using S = PublicNativeTimerModifyStatus;
            PublicNativeTimerModifyResult response;
            if (!backendRegistryService_ || !backendAccessPolicy_ ||
                !backendAgentRepository_ || !nativeTimerBindingRepository_ ||
                !timerAssignmentRepository_ || !timerIntentRepository_ ||
                !mutationOperationRepository_ || !vdrSnapshotReadService_ ||
                request.actorRef.empty() || request.backendId.empty() ||
                request.timerId.empty())
                return response;

            const auto access = backendAccessPolicy_->canWriteToBackend(
                *backendRegistryService_, request.backendId);
            if (!access.allowed)
            {
                response.status = S::backendUnavailable;
                return response;
            }
            const auto found = nativeTimerBindingRepository_
                ->findByBackendNativeTimer(request.backendId, request.timerId);
            if (found.status == NativeTimerBindingRepositoryStatus::notFound)
            {
                response.status = S::notFound;
                return response;
            }
            if (!found.ok()) return response;
            const auto& binding = found.binding;

            const std::string expectedRevision =
                "native-timer-binding/1:" + binding.nativeTimerBindingId +
                ":" + std::to_string(binding.backendGeneration) +
                ":" + binding.bindingRevision;
            if (request.expectedResourceRevision != expectedRevision)
            {
                response.status = S::revisionConflict;
                return response;
            }
            if (binding.ownership == NativeTimerBindingOwnership::external)
            {
                response.status = S::adoptionRequired;
                return response;
            }
            if (binding.ownership != NativeTimerBindingOwnership::managed &&
                binding.ownership != NativeTimerBindingOwnership::adopted)
            {
                response.status = S::stateConflict;
                return response;
            }

            const auto assigned = timerAssignmentRepository_
                ->findById(binding.timerAssignmentId);
            if (!assigned.ok() ||
                assigned.assignment.nativeTimerBindingId != binding.nativeTimerBindingId ||
                assigned.assignment.backendId != request.backendId ||
                assigned.assignment.backendGeneration != binding.backendGeneration ||
                assigned.assignment.state != TimerAssignmentState::bound)
            {
                response.status = S::stateConflict;
                return response;
            }
            const auto intent = timerIntentRepository_
                ->findById(assigned.assignment.timerIntentId);
            if (!intent.ok())
            {
                response.status = S::stateConflict;
                return response;
            }

            NativeTimerSpecification specification;
            specification.channelId = request.specification.channelId;
            specification.title = request.specification.title;
            specification.directory = request.specification.directory;
            specification.day = request.specification.day;
            specification.weekdays = request.specification.weekdays;
            specification.startTime = request.specification.startTime;
            specification.endTime = request.specification.endTime;
            specification.priority = request.specification.priority;
            specification.lifetime = request.specification.lifetime;
            specification.enabled = request.specification.enabled;
            specification.vps = request.specification.vps;
            if (request.kind == PublicNativeTimerChangeKind::toggle)
            {
                const auto& current = binding.observedState;
                specification.channelId = current.channelId;
                specification.title = current.title;
                specification.directory = current.directory;
                specification.day = current.day;
                specification.weekdays = current.weekdays;
                specification.startTime = current.startTime;
                specification.endTime = current.endTime;
                specification.priority = current.priority;
                specification.lifetime = current.lifetime;
                specification.vps = current.vps;
            }
            if (!nativeTimerSpecificationValid(specification))
            {
                response.status = S::invalid;
                return response;
            }
            const bool nativeShapeUnchanged =
                nativeTimerObservationMatchesSpecification(
                    specification, binding.observedState);
            if (nativeShapeUnchanged && !request.specification.modifyAux)
            {
                response.status = S::stateConflict;
                return response;
            }
            const std::string specFingerprint =
                nativeTimerSpecificationFingerprint(specification);
            const std::string specDigest =
                vdrsuite::agent::backendAgentNativeTimerDeleteFingerprintToken(
                    specFingerprint);
            if (specFingerprint.empty() || specDigest.empty())
                return response;
            const std::string action = request.kind == PublicNativeTimerChangeKind::toggle
                ? "timer.toggle" : "timer.update";
            const std::string auxDigest = request.specification.modifyAux
                ? vdrsuite::agent::backendAgentNativeTimerDeleteFingerprintToken(
                    std::to_string(request.specification.expectedAux.size()) +
                    ":" + request.specification.expectedAux + "|" +
                    std::to_string(request.specification.aux.size()) + ":" +
                    request.specification.aux)
                : std::string();
            if (request.specification.modifyAux && auxDigest.empty())
            {
                response.status = S::invalid;
                return response;
            }
            const std::string requestFingerprint =
                "native-modify/1:" + binding.nativeTimerBindingId + ":" +
                binding.bindingRevision + ":" + action + ":" + specDigest +
                (auxDigest.empty() ? std::string() : ":aux:" + auxDigest);
            if (requestFingerprint.size() > 512U)
            {
                response.status = S::invalid;
                return response;
            }

            // Replays never generate another native operation. A key can be
            // re-used only with the exact actor/resource/revision/body.
            const auto existing = mutationOperationRepository_
                ->findByIdempotencyScope(
                    request.actorRef, request.backendId,
                    "NativeTimerBinding", binding.nativeTimerBindingId,
                    action, request.idempotencyKey);
            if (existing.ok())
            {
                const auto& operation = existing.operation;
                if (operation.actorId != request.actorRef ||
                    operation.backendId != request.backendId ||
                    operation.backendGeneration != binding.backendGeneration ||
                    operation.expectedRevision != binding.bindingRevision ||
                    operation.expectedResourceFingerprint != binding.observedFingerprint ||
                    operation.requestFingerprint != requestFingerprint)
                {
                    response.status = S::idempotencyConflict;
                    return response;
                }
                response.operation = {
                    operation.operationId,
                    mutationOperationStateName(operation.state),
                    operation.backendId, operation.operationRevision};
                response.status = S::replayed;
                return response;
            }
            if (existing.status != MutationOperationRepositoryStatus::notFound)
                return response;

            const auto agent = backendAgentRepository_
                ->findAgentForBackend(request.backendId);
            const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            if (!agent || agent->revoked || agent->incompatible ||
                agent->backendGeneration != binding.backendGeneration ||
                agent->leaseExpiresAt < now ||
                !vdrSnapshotReadService_->hasSnapshotForBackend(request.backendId))
            {
                response.status = S::backendUnavailable;
                return response;
            }
            const auto timers = vdrSnapshotReadService_
                ->getTimersForBackend(request.backendId);
            const auto same = [&request](const VdrTimer& timer) {
                return timer.id == request.timerId;
            };
            const auto current = std::find_if(timers.begin(), timers.end(), same);
            if (current == timers.end() ||
                std::count_if(timers.begin(), timers.end(), same) != 1)
            {
                response.status = S::stateConflict;
                return response;
            }
            // The native Binding ETag intentionally excludes opaque Aux.
            // A caller that explicitly edits Aux must have observed the
            // exact previous value; the VDR-side NTMOD v2 checks again under
            // its write lock before changing any metadata.
            if (request.specification.modifyAux &&
                current->aux != request.specification.expectedAux)
            {
                response.status = S::revisionConflict;
                return response;
            }
            if (request.specification.modifyAux && nativeShapeUnchanged &&
                current->aux == request.specification.aux)
            {
                response.status = S::stateConflict;
                return response;
            }
            const auto verification = nativeTimerPublicDetailRevision(
                request.backendId, agent->backendGeneration,
                *current, &binding);
            if ((verification.status !=
                    NativeTimerPublicDetailRevisionStatus::verifiedManaged &&
                 verification.status !=
                    NativeTimerPublicDetailRevisionStatus::verifiedAdopted) ||
                verification.resourceRevision != expectedRevision ||
                binding.lastObservedAt < now - 300 ||
                binding.observedState.recording ||
                binding.observedState.pending)
            {
                response.status = S::stateConflict;
                return response;
            }

            NativeTimerModifyOperationPreparationRequest candidate;
            candidate.operationId = generateMutationOperationId();
            candidate.idempotencyKey = request.idempotencyKey;
            candidate.actorId = request.actorRef;
            candidate.requestFingerprint = requestFingerprint;
            candidate.kind =
                request.kind == PublicNativeTimerChangeKind::toggle
                    ? NativeTimerModifyKind::toggle
                    : NativeTimerModifyKind::update;
            candidate.timerAssignmentId = assigned.assignment.timerAssignmentId;
            candidate.expectedAssignmentRevision =
                assigned.assignment.assignmentRevision;
            candidate.expectedIntentRevision = intent.intent.intentRevision;
            candidate.expectedAssignmentEpoch =
                assigned.assignment.assignmentEpoch;
            candidate.nativeTimerBindingId = binding.nativeTimerBindingId;
            candidate.expectedBindingRevision = binding.bindingRevision;
            candidate.expectedBackendId = request.backendId;
            candidate.expectedBackendGeneration = binding.backendGeneration;
            candidate.backendNativeTimerId = binding.backendNativeTimerId;
            candidate.expectedCurrentFingerprint = binding.observedFingerprint;
            candidate.expectedSpecification = specification;
            candidate.modifyAux = request.specification.modifyAux;
            if (candidate.modifyAux)
            {
                candidate.expectedAuxFingerprint =
                    vdrsuite::agent::backendAgentNativeTimerDeleteFingerprintToken(
                        "native-timer-aux/1|" +
                        std::to_string(request.specification.expectedAux.size()) +
                        ":" + request.specification.expectedAux);
                if (candidate.expectedAuxFingerprint.empty())
                {
                    response.status = S::invalid;
                    return response;
                }
                candidate.desiredAux = request.specification.aux;
            }
            candidate.requestedAt = now;
            candidate.deadline = now + 3600;

            NativeTimerModifyOperationPreparationService preparation(
                *timerIntentRepository_, *timerAssignmentRepository_,
                *nativeTimerBindingRepository_, *mutationOperationRepository_);
            const auto stored = preparation.prepare(candidate);
            switch (stored.status)
            {
                case NativeTimerModifyOperationPreparationStatus::prepared:
                case NativeTimerModifyOperationPreparationStatus::alreadyPrepared:
                    response.operation = {
                        stored.operation.operationId,
                        mutationOperationStateName(stored.operation.state),
                        stored.operation.backendId,
                        stored.operation.operationRevision};
                    response.status = S::accepted;
                    return response;
                case NativeTimerModifyOperationPreparationStatus::intentNotFound:
                case NativeTimerModifyOperationPreparationStatus::assignmentNotFound:
                case NativeTimerModifyOperationPreparationStatus::bindingNotFound:
                    response.status = S::notFound; return response;
                case NativeTimerModifyOperationPreparationStatus::bindingRevisionConflict:
                case NativeTimerModifyOperationPreparationStatus::intentRevisionConflict:
                case NativeTimerModifyOperationPreparationStatus::assignmentRevisionConflict:
                    response.status = S::revisionConflict; return response;
                case NativeTimerModifyOperationPreparationStatus::ownershipConflict:
                    response.status = S::adoptionRequired; return response;
                case NativeTimerModifyOperationPreparationStatus::idempotencyConflict:
                    response.status = S::idempotencyConflict; return response;
                case NativeTimerModifyOperationPreparationStatus::invalid:
                    response.status = S::invalid; return response;
                case NativeTimerModifyOperationPreparationStatus::repositoryError:
                    return response;
                default:
                    response.status = S::stateConflict; return response;
            }
        });

    PublicApiRuntime::instance().registerNativeTimerDeleteAdmission(
        [this](const PublicNativeTimerDeleteRequest& request)
        {
            using namespace vdrsuite::timers;
            using namespace vdrsuite::operations;
            using S = PublicNativeTimerDeleteStatus;
            PublicNativeTimerDeleteResult result;
            if (!backendRegistryService_ || !backendAccessPolicy_ ||
                !backendAgentRepository_ || !nativeTimerBindingRepository_ ||
                !timerAssignmentRepository_ || !mutationOperationRepository_ ||
                !vdrSnapshotReadService_ ||
                request.actorRef.empty() || request.backendId.empty() ||
                request.timerId.empty())
                return result;

            const auto access = backendAccessPolicy_->canWriteToBackend(
                *backendRegistryService_, request.backendId);
            if (!access.allowed)
            {
                result.status = S::backendUnavailable;
                return result;
            }

            const auto binding = nativeTimerBindingRepository_
                ->findByBackendNativeTimer(request.backendId, request.timerId);
            if (binding.status == NativeTimerBindingRepositoryStatus::notFound)
            {
                result.status = S::notFound;
                return result;
            }
            if (!binding.ok())
                return result;
            const auto& durable = binding.binding;

            // The resource ETag must come from this durable binding and
            // generation, not from a mutable VDR list index.
            const std::string revision =
                "native-timer-binding/1:" + durable.nativeTimerBindingId +
                ":" + std::to_string(durable.backendGeneration) +
                ":" + durable.bindingRevision;
            if (request.expectedResourceRevision != revision)
            {
                result.status = S::revisionConflict;
                return result;
            }

            // Idempotent replay does not issue another delete even after a
            // verified absence or a process restart. Never reuse a key with
            // mismatched native resource, actor, revision or generation.
            const auto existing = mutationOperationRepository_
                ->findByIdempotencyScope(
                    request.actorRef, request.backendId,
                    "NativeTimerBinding", durable.nativeTimerBindingId,
                    "timer.delete", request.idempotencyKey);
            if (existing.status == MutationOperationRepositoryStatus::ok)
            {
                const auto& op = existing.operation;
                if (op.actorId != request.actorRef ||
                    op.backendId != request.backendId ||
                    op.backendGeneration != durable.backendGeneration ||
                    op.expectedRevision != durable.bindingRevision ||
                    op.resourceId != durable.nativeTimerBindingId ||
                    op.expectedResourceFingerprint != durable.observedFingerprint)
                {
                    result.status = S::idempotencyConflict;
                    return result;
                }
                result.operation = {
                    op.operationId, mutationOperationStateName(op.state),
                    op.backendId, op.operationRevision};
                result.status = S::replayed;
                return result;
            }
            if (existing.status != MutationOperationRepositoryStatus::notFound)
                return result;

            if (durable.ownership == NativeTimerBindingOwnership::external)
            {
                result.status = S::adoptionRequired;
                return result;
            }
            if (durable.ownership != NativeTimerBindingOwnership::managed &&
                durable.ownership != NativeTimerBindingOwnership::adopted)
            {
                result.status = S::stateConflict;
                return result;
            }

            const auto ownership = timerAssignmentRepository_
                ->findById(durable.timerAssignmentId);
            if (!ownership.ok() ||
                ownership.assignment.timerAssignmentId != durable.timerAssignmentId ||
                ownership.assignment.nativeTimerBindingId != durable.nativeTimerBindingId ||
                ownership.assignment.backendId != request.backendId ||
                ownership.assignment.backendGeneration != durable.backendGeneration ||
                ownership.assignment.state != TimerAssignmentState::bound)
            {
                result.status = S::stateConflict;
                return result;
            }
            const auto agent = backendAgentRepository_
                ->findAgentForBackend(request.backendId);
            const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            if (!agent || agent->revoked || agent->incompatible ||
                agent->backendGeneration != durable.backendGeneration ||
                agent->leaseExpiresAt < now ||
                !vdrSnapshotReadService_->hasSnapshotForBackend(request.backendId))
            {
                result.status = S::backendUnavailable;
                return result;
            }

            const auto timers =
                vdrSnapshotReadService_->getTimersForBackend(request.backendId);
            const auto same = [&request](const VdrTimer& timer) {
                return timer.id == request.timerId;
            };
            const auto timer = std::find_if(timers.begin(), timers.end(), same);
            if (timer == timers.end() ||
                std::count_if(timers.begin(), timers.end(), same) != 1)
            {
                result.status = S::stateConflict;
                return result;
            }
            const auto verified = nativeTimerPublicDetailRevision(
                request.backendId, agent->backendGeneration, *timer, &durable);
            if ((verified.status !=
                    NativeTimerPublicDetailRevisionStatus::verifiedManaged &&
                 verified.status !=
                    NativeTimerPublicDetailRevisionStatus::verifiedAdopted) ||
                verified.resourceRevision != request.expectedResourceRevision)
            {
                result.status = S::stateConflict;
                return result;
            }

            PublicNativeTimerDeletePreflightRequest preflight;
            preflight.nativeTimerBindingId = durable.nativeTimerBindingId;
            preflight.backendId = request.backendId;
            preflight.expectedBackendGeneration = durable.backendGeneration;
            preflight.backendNativeTimerId = request.timerId;
            preflight.expectedBindingRevision = durable.bindingRevision;
            preflight.expectedObservedFingerprint = durable.observedFingerprint;
            preflight.observedNotBefore = std::max<std::int64_t>(1, now - 300);
            if (publicNativeTimerDeletePreflight(preflight, durable) !=
                PublicNativeTimerDeletePreflightStatus::eligible)
            {
                result.status = S::stateConflict;
                return result;
            }

            const std::string nativeDigest =
                vdrsuite::agent::backendAgentNativeTimerDeleteFingerprintToken(
                    durable.observedFingerprint);
            if (nativeDigest.empty())
                return result;

            NativeTimerDeleteOperationPreparationRequest candidate;
            candidate.operationId = generateMutationOperationId();
            candidate.idempotencyKey = request.idempotencyKey;
            candidate.actorId = request.actorRef;
            candidate.requestFingerprint =
                "native-delete/1:" + durable.nativeTimerBindingId +
                ":" + durable.bindingRevision + ":" + nativeDigest;
            candidate.nativeTimerBindingId = durable.nativeTimerBindingId;
            candidate.expectedBindingRevision = durable.bindingRevision;
            candidate.expectedBackendGeneration = durable.backendGeneration;
            candidate.requestedAt = now;
            candidate.deadline = now + 3600;

            NativeTimerDeleteOperationPreparationService prepare(
                *mutationOperationRepository_, *nativeTimerBindingRepository_);
            const auto stored = prepare.prepare(candidate);
            switch (stored.status)
            {
                case NativeTimerDeleteOperationPreparationStatus::prepared:
                case NativeTimerDeleteOperationPreparationStatus::alreadyPrepared:
                    result.operation = {
                        stored.operation.operationId,
                        mutationOperationStateName(stored.operation.state),
                        stored.operation.backendId,
                        stored.operation.operationRevision};
                    result.status = S::accepted;
                    return result;
                case NativeTimerDeleteOperationPreparationStatus::idempotencyConflict:
                {
                    const auto raced = mutationOperationRepository_
                        ->findByIdempotencyScope(
                            request.actorRef, request.backendId,
                            "NativeTimerBinding", durable.nativeTimerBindingId,
                            "timer.delete", request.idempotencyKey);
                    if (raced.ok() &&
                        raced.operation.expectedRevision == durable.bindingRevision &&
                        raced.operation.expectedResourceFingerprint == durable.observedFingerprint &&
                        raced.operation.backendGeneration == durable.backendGeneration &&
                        raced.operation.actorId == request.actorRef)
                    {
                        result.operation = {
                            raced.operation.operationId,
                            mutationOperationStateName(raced.operation.state),
                            raced.operation.backendId,
                            raced.operation.operationRevision};
                        result.status = S::replayed;
                    }
                    else
                        result.status = S::idempotencyConflict;
                    return result;
                }
                case NativeTimerDeleteOperationPreparationStatus::bindingNotFound:
                    result.status = S::notFound; return result;
                case NativeTimerDeleteOperationPreparationStatus::bindingRevisionConflict:
                    result.status = S::revisionConflict; return result;
                case NativeTimerDeleteOperationPreparationStatus::ownershipConflict:
                    result.status = S::adoptionRequired; return result;
                case NativeTimerDeleteOperationPreparationStatus::bindingMissing:
                case NativeTimerDeleteOperationPreparationStatus::driftConflict:
                case NativeTimerDeleteOperationPreparationStatus::generationConflict:
                case NativeTimerDeleteOperationPreparationStatus::operationConflict:
                case NativeTimerDeleteOperationPreparationStatus::operationStateConflict:
                    result.status = S::stateConflict; return result;
                case NativeTimerDeleteOperationPreparationStatus::invalid:
                    result.status = S::invalid; return result;
                case NativeTimerDeleteOperationPreparationStatus::operationRepositoryError:
                case NativeTimerDeleteOperationPreparationStatus::bindingRepositoryError:
                    return result;
            }
            return result;
        });

    // Slice 3: reuse the established backend-native VDR action controller.
    // No second writer, implicit adoption or fabricated durable Operation.
    PublicApiRuntime::instance().registerNativeTimerDirectAction(
        [this](const std::string& action, const std::string& actorRef,
            const std::string& backendId, const std::string& timerId,
            const std::string& body)
        {
            ApiResponse response;
            response.statusCode = 503;
            response.contentType = "application/json";
            response.body = R"json({"success":false})json";
            if (actorRef.empty() || backendId.empty()) return response;
            if (action == "list")
            {
                // Reuse the live VDR editor's service and full serializer,
                // preserving provider order, subtitle, raw AUX and status.
                // Unlike the paginated snapshot, no Binding ETag applies.
                for (const auto& context : backendRuntimeContexts_)
                    if (context && context->backendId == backendId &&
                        context->service && vdrSnapshotReadJsonSerializer_)
                    {
                        response.statusCode = 200;
                        response.body = vdrSnapshotReadJsonSerializer_->serializeTimers(
                            context->service->getTimers());
                        return response;
                    }
                return response;
            }
            if (action == "conflicts")
            {
                VdrTimerConflictReport report;
                report.source = "restfulapi-epgsearch";
                report.error = "live VDR service unavailable";
                for (const auto& context : backendRuntimeContexts_)
                    if (context && context->backendId == backendId && context->service)
                    {
                        report = context->service->getTimerConflictReport();
                        break;
                    }
                if (vdrSnapshotReadJsonSerializer_)
                {
                    response.statusCode = 200;
                    response.body = vdrSnapshotReadJsonSerializer_->serializeTimerConflictReport(report);
                }
                return response;
            }
            if (!vdrTimerActionRequestParser_ ||
                !vdrTimerActionController_ ||
                !vdrTimerActionExecutorAdapterRegistry_)
                return response;
            const auto parsed = vdrTimerActionRequestParser_->parse(body);
            if (parsed.backendId != backendId || parsed.timerId != timerId ||
                (action != "create" && timerId.empty()) ||
                (action == "create" && (!timerId.empty() ||
                    parsed.aux.find("<vdr-suite-managed-timer") != std::string::npos)))
            {
                response.statusCode = 400;
                response.body = R"json({"success":false,"error":"timer_identity_mismatch"})json";
                return response;
            }
            if (action == "create")
                return vdrTimerActionController_->createBody(
                    body, *vdrTimerActionExecutorAdapterRegistry_);
            if (action == "update")
                return vdrTimerActionController_->updateBody(
                    body, *vdrTimerActionExecutorAdapterRegistry_);
            if (action == "delete")
                return vdrTimerActionController_->removeBody(
                    body, *vdrTimerActionExecutorAdapterRegistry_);
            response.statusCode = 400;
            response.body = R"json({"success":false,"error":"invalid_action"})json";
            return response;
        });

    PublicApiRuntime::instance().registerNativeTimerDetailLookup(
        [this](const PublicNativeTimerDetailRequest& request)
        {
            using S = PublicNativeTimerDetailStatus;
            using P = vdrsuite::timers::NativeTimerPublicDetailRevisionStatus;
            PublicNativeTimerDetailResult result;
            if (!backendRegistryService_ || !vdrSnapshotReadService_ ||
                !nativeTimerBindingRepository_ || !backendAgentRepository_)
                return result;

            const auto backend =
                backendRegistryService_->getBackend(request.backendId);
            if (!backend || !backend->enabled || !backend->online ||
                !vdrSnapshotReadService_->hasSnapshotForBackend(request.backendId))
                return result;
            const auto agent =
                backendAgentRepository_->findAgentForBackend(request.backendId);
            if (!agent || agent->revoked || agent->incompatible ||
                agent->backendGeneration == 0U)
                return result;

            const auto timers =
                vdrSnapshotReadService_->getTimersForBackend(request.backendId);
            const auto sameId = [&request](const VdrTimer& timer) {
                return timer.id == request.timerId;
            };
            const auto timer = std::find_if(timers.begin(), timers.end(), sameId);
            if (timer == timers.end())
            {
                result.status = S::notFound;
                return result;
            }
            // A duplicated native index is not unique mutation identity.
            if (std::count_if(timers.begin(), timers.end(), sameId) != 1)
                return result;

            const auto binding = nativeTimerBindingRepository_
                ->findByBackendNativeTimer(request.backendId, request.timerId);
            const vdrsuite::timers::NativeTimerBinding* current = nullptr;
            if (binding.status ==
                vdrsuite::timers::NativeTimerBindingRepositoryStatus::ok)
                current = &binding.binding;
            else if (binding.status !=
                vdrsuite::timers::NativeTimerBindingRepositoryStatus::notFound)
                return result;

            const auto revision =
                vdrsuite::timers::nativeTimerPublicDetailRevision(
                    request.backendId, agent->backendGeneration, *timer, current);
            if (revision.status == P::unsafeEvidence)
                return result;

            result.backendId = request.backendId;
            result.timer.id = timer->id;
            result.timer.channelId = timer->channelId;
            result.timer.channelName = timer->channelName;
            result.timer.eventId = timer->eventId;
            result.timer.title = timer->title;
            result.timer.directory = timer->directory;
            result.timer.aux = timer->aux;
            result.timer.day = timer->day;
            result.timer.weekdays = timer->weekdays;
            result.timer.startTime = timer->startTime;
            result.timer.endTime = timer->endTime;
            result.timer.flags = timer->flags;
            result.timer.priority = timer->priority;
            result.timer.lifetime = timer->lifetime;
            result.timer.enabled = timer->enabled;
            result.timer.vps = timer->vps;
            result.timer.recording = timer->recording;
            result.timer.pending = timer->pending;
            result.resourceRevision = revision.resourceRevision;

            switch (revision.status)
            {
                case P::verifiedManaged:
                    result.ownership = "managed";
                    result.bindingState = "verified";
                    break;
                case P::verifiedAdopted:
                    result.ownership = "adopted";
                    result.bindingState = "verified";
                    break;
                case P::adoptionRequired:
                    result.ownership = "external";
                    result.bindingState = "adoption_required";
                    break;
                case P::unboundReadOnly:
                    result.ownership = "unbound";
                    result.bindingState = "binding_required";
                    break;
                case P::unsafeEvidence:
                    return PublicNativeTimerDetailResult{};
            }
            result.status = S::ok;
            return result;
        });

    PublicApiRuntime::instance().registerEpgEventDetailLookup(
        [this](const PublicEpgEventDetailRequest& request)
        {
            PublicEpgEventDetailResult result;
            if (!backendRegistryService_ || !vdrSnapshotReadService_ ||
                !backendAgentRepository_ || !epgCacheServiceRegistry_)
                return result;
            const auto backend =
                backendRegistryService_->getBackend(request.backendId);
            if (!backend || !backend->enabled || !backend->online ||
                !vdrSnapshotReadService_->hasSnapshotForBackend(request.backendId))
                return result;
            const auto agent =
                backendAgentRepository_->findAgentForBackend(request.backendId);
            if (!agent || agent->revoked || agent->incompatible ||
                agent->backendGeneration == 0U)
                return result;
            const auto channels =
                vdrSnapshotReadService_->getChannelsForBackend(request.backendId);
            const auto channel = std::find_if(channels.begin(), channels.end(),
                [&request](const VdrChannel& item) {
                    return item.id == request.channelId;
                });
            if (channel == channels.end())
            {
                result.status = PublicEpgNowNextStatus::notFound;
                return result;
            }
            const EpgCacheService* cache =
                epgCacheServiceRegistry_->findService(request.backendId);
            if (!cache || !cache->getStatusForBackend(request.backendId).ready)
                return result;
            const auto event = cache->findSourceEventForBackend(
                request.backendId, request.channelId, request.eventId);
            if (!event)
            {
                result.status = PublicEpgNowNextStatus::notFound;
                return result;
            }
            if (event->id != request.eventId ||
                event->channelId != request.channelId ||
                event->title.empty() || event->title.size() > 512U ||
                event->subtitle.size() > 512U ||
                event->description.size() > 1536U ||
                event->startTime.empty() || event->endTime.empty() ||
                event->startTime.size() > 20U || event->endTime.size() > 20U ||
                event->durationSeconds < 0)
                return result;
            // SHA-256 digest is opaque. Every changing event field and the
            // backend generation are bound as length-delimited inputs.
            std::string fingerprint;
            const auto append = [&fingerprint](const std::string& item) {
                fingerprint += std::to_string(item.size()) + ":" + item;
            };
            append("public-epg-event/1");
            append(request.backendId);
            append(request.channelId);
            append(request.eventId);
            append(std::to_string(agent->backendGeneration));
            append(event->title);
            append(event->subtitle);
            append(event->description);
            append(event->startTime);
            append(event->endTime);
            append(std::to_string(event->durationSeconds));
            const std::string digest =
                vdrsuite::agent::backendAgentNativeTimerDeleteFingerprintToken(
                    fingerprint);
            if (digest.empty()) return result;
            result.resourceRevision = "epg1:" + digest;
            result.backendId = request.backendId;
            result.channelId = request.channelId;
            result.eventId = request.eventId;
            result.title = event->title;
            result.subtitle = event->subtitle;
            result.description = event->description;
            result.startTime = event->startTime;
            result.endTime = event->endTime;
            result.durationSeconds = event->durationSeconds;
            result.status = PublicEpgNowNextStatus::ok;
            return result;
        });

    // Replay is a read-only actor/backend/idempotency lookup and must remain
    // available after the original EPG airing expires or a Backend goes down.
    // It never invents a new Timer and never bypasses Device authorization.
    vdrsuite::public_epg_timer::EpgTimerIntentAdmissionRepository
        epgTimerAdmissionRepository(database_);
    if (!epgTimerAdmissionRepository.ensureSchema())
    {
        std::cerr << "failed to initialize EPG TimerIntent replay schema"
                  << std::endl;
        return false;
    }
    PublicApiRuntime::instance().registerEpgTimerIntentReplayLookup(
        [this](const PublicEpgTimerIntentAdmissionRequest& request)
        {
            PublicEpgTimerIntentAdmissionResult result;
            if (!mutationOperationReadService_)
                return result;
            vdrsuite::public_epg_timer::EpgTimerIntentAdmissionRepository
                repository(database_);
            const auto record = repository.lookup(
                request.actorRef, request.selection);
            using R = vdrsuite::public_epg_timer::AdmissionReplayStatus;
            if (record.status == R::absent)
            {
                result.status = PublicEpgTimerIntentAdmissionStatus::notFound;
                return result;
            }
            if (record.status == R::conflict)
            {
                result.status =
                    PublicEpgTimerIntentAdmissionStatus::idempotencyConflict;
                return result;
            }
            if (record.status != R::same)
                return result;
            const auto found = mutationOperationReadService_->findForActor(
                record.operationId, request.actorRef);
            if (!found.ok() ||
                found.operation.backendId != request.selection.backendId ||
                found.operation.actionFamily != "timer.create")
                return result;
            result.status = PublicEpgTimerIntentAdmissionStatus::replayed;
            result.operation.operationId = found.operation.operationId;
            result.operation.state =
                vdrsuite::operations::mutationOperationStateName(
                    found.operation.state);
            result.operation.backendId = found.operation.backendId;
            result.operation.resourceRevision =
                found.operation.operationRevision;
            return result;
        });

    // Slice 2a: server-owned current EPG identity resolution. This can
    // prepare a native one-shot TimerIntent, but does not persist or dispatch
    // anything: a separate durable submit callback is intentionally absent
    // until atomic TimerIntent -> Assignment -> Operation admission is ready.
    PublicApiRuntime::instance().registerEpgTimerIntentObservationLookup(
        [this](const PublicEpgTimerIntentAdmissionRequest& request)
        {
            PublicEpgTimerIntentObservationResult result;
            if (!backendRegistryService_ || !backendAgentRepository_ ||
                !backendAccessPolicy_ || !vdrSnapshotReadService_ ||
                !epgCacheServiceRegistry_)
                return result;

            const auto& selection = request.selection;
            // The established public EPG detail owner checks online backend,
            // live agent, source-cache readiness, native channel and event ID.
            const auto detail = PublicApiRuntime::instance().lookupEpgEventDetail(
                {selection.backendId, selection.channelId, selection.eventId});
            if (detail.status == PublicEpgNowNextStatus::notFound)
            {
                result.status = PublicEpgTimerIntentObservationStatus::notFound;
                return result;
            }
            if (detail.status != PublicEpgNowNextStatus::ok ||
                detail.backendId != selection.backendId ||
                detail.channelId != selection.channelId ||
                detail.eventId != selection.eventId ||
                detail.resourceRevision.empty())
                return result;

            const auto agent = backendAgentRepository_->findAgentForBackend(
                selection.backendId);
            if (!agent || agent->revoked || agent->incompatible ||
                agent->backendGeneration == 0U)
                return result;

            // Public read wire times are Unix seconds; conversion must never
            // overflow or fall back to the client's asserted schedule.
            const auto seconds = [](const std::string& raw,
                std::int64_t& value) {
                if (raw.empty() || raw.size() > 12U) return false;
                value = 0;
                for (unsigned char c : raw)
                {
                    if (c < '0' || c > '9') return false;
                    value = value * 10 + (c - '0');
                }
                return value > 0;
            };
            std::int64_t begin = 0, end = 0;
            if (!seconds(detail.startTime, begin) ||
                !seconds(detail.endTime, end) || end <= begin)
                return result;

            const auto& backendId = selection.backendId;
            const auto backend = backendRegistryService_->getBackend(backendId);
            if (!backend || !backend->enabled || !backend->online)
                return result;
            const auto access = backendAccessPolicy_->canWriteToBackend(
                *backendRegistryService_, backendId);

            auto& observation = result.observation;
            observation.backendId = backendId;
            observation.channelId = selection.channelId;
            observation.nativeEventId = selection.eventId;
            // The native EPG cache is scoped by exactly one Backend. Never
            // promote that source-qualified airing to a canonical programme.
            observation.sourceId = backendId;
            observation.resourceEtag = vdrsuite::http::publicStrongEntityTag(
                detail.resourceRevision);
            observation.startTime = begin;
            observation.endTime = end;
            observation.backendGeneration = agent->backendGeneration;
            observation.exactNativeIdentity = true;
            observation.observationCurrent = true;
            result.backendAllowsMutation = access.allowed;
            result.status = PublicEpgTimerIntentObservationStatus::ok;
            return result;
        });


    // Public Device-v1 EPG CREATE reuses the Phase-69 TimerIntent, assignment,
    // native CREATE Operation, Agent dispatcher and authoritative readback.
    // Nothing below performs native CREATE: CLOCK and NTPREVIEW are strictly
    // read-only. If any live backend evidence is absent, admit nothing.
    PublicApiRuntime::instance().registerEpgTimerIntentSubmit(
        [this](const PublicEpgTimerIntentAdmissionRequest& request,
            const vdrsuite::public_epg_timer::AuthoritativeObservation& observed)
        {
            using namespace vdrsuite::public_epg_timer;
            using namespace vdrsuite::timers;
            using namespace vdrsuite::agent;
            PublicEpgTimerIntentAdmissionResult result;
            if (!backendRegistryService_ || !backendAccessPolicy_ ||
                !backendAgentRepository_ || !backendAgentCommandRepository_ ||
                !vdrSnapshotReadService_ || !timerIntentRepository_ ||
                !timerAssignmentRepository_ || !nativeTimerBindingRepository_ ||
                !nativeTimerCreateAdmissionService_ ||
                observed.backendId != request.selection.backendId ||
                observed.channelId != request.selection.channelId ||
                observed.nativeEventId != request.selection.eventId ||
                observed.resourceEtag != request.selection.ifMatch ||
                !observed.exactNativeIdentity || !observed.observationCurrent)
                return result;

            const auto& selection = request.selection;
            const auto backend =
                backendRegistryService_->getBackend(selection.backendId);
            if (!backend || !backend->enabled || !backend->online ||
                !backendAccessPolicy_->canWriteToBackend(
                    *backendRegistryService_, selection.backendId).allowed ||
                !vdrSnapshotReadService_->hasSnapshotForBackend(
                    selection.backendId))
            {
                result.status = PublicEpgTimerIntentAdmissionStatus::backendUnavailable;
                return result;
            }

            BackendRuntimeContext* runtime = nullptr;
            for (const auto& context : backendRuntimeContexts_)
                if (context && context->backendId == selection.backendId &&
                    context->suiteBridgeTransport && context->httpClient &&
                    context->service)
                {
                    runtime = context.get();
                    break;
                }
            // Never fall back to localhost or another Backend's SuiteBridge.
            if (!runtime)
                return result;

            const auto detail = PublicApiRuntime::instance().lookupEpgEventDetail(
                {selection.backendId, selection.channelId, selection.eventId});
            if (detail.status != PublicEpgNowNextStatus::ok ||
                detail.backendId != observed.backendId ||
                detail.channelId != observed.channelId ||
                detail.eventId != observed.nativeEventId ||
                vdrsuite::http::publicStrongEntityTag(detail.resourceRevision)
                    != observed.resourceEtag ||
                detail.title.empty() || detail.title.size() > 512U ||
                detail.startTime != std::to_string(observed.startTime) ||
                detail.endTime != std::to_string(observed.endTime))
            {
                result.status = PublicEpgTimerIntentAdmissionStatus::revisionConflict;
                return result;
            }

            const auto agent = backendAgentRepository_->findAgentForBackend(
                selection.backendId);
            if (!agent || agent->backendGeneration != observed.backendGeneration)
            {
                result.status = PublicEpgTimerIntentAdmissionStatus::generationConflict;
                return result;
            }

            std::string reason;
            const auto provider = backendAgentCommandRepository_->selectLocalProvider(
                selection.backendId, agent->agentId, agent->agentInstanceId,
                agent->backendGeneration,
                kBackendAgentNativeTimerCreateAuthorityDomain,
                kBackendAgentNativeTimerCreateCapability, reason);
            if (!provider)
                return result;

            const auto nowSeconds = []() -> std::int64_t {
                return std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count();
            };

            TimerAssignmentPlanningBackendCandidate candidate;
            candidate.backendId = selection.backendId;
            candidate.currentBackendGeneration = observed.backendGeneration;
            candidate.executionAuthorityFence =
                nativeTimerCreatePlanningAuthorityFence(*provider);
            candidate.executionAuthorityCurrent =
                !candidate.executionAuthorityFence.empty();
            candidate.state = TimerAssignmentPlanningBackendState::online;
            candidate.writeAllowed = true;

            const std::int64_t clockReceivedAt = nowSeconds();
            if (!currentNativeTimerCreateExecutionAuthority(
                    *agent, *provider, candidate, clockReceivedAt) ||
                observed.startTime <= clockReceivedAt ||
                observed.endTime <= observed.startTime ||
                observed.endTime - observed.startTime >= 24 * 3600)
                return result;

            ServerOwnedRecordingDefaults defaults;
            // EPG occurrence timestamps are canonical Unix seconds. The
            // owning VDR supplies *both* actual local date/HHMM projections;
            // never convert on the Daemon host or assume its timezone.
            defaults.timezone = "UTC";
            defaults.channelSourceType = "vdr";
            // Backend-local VDR setup is authoritative, including changes
            // made through VDR's recording setup UI. No fixed distro margins.
            if (!runtime->suiteBridgeTransport) return result;
            SuiteBridgeNativeTimerMarginsProjection margins;
            if (!SuiteBridgeNativeTimerCreateTransport::verifyNativeMarginsReply(
                    runtime->suiteBridgeTransport->inspectNativeTimerMarginsContract(),
                    *provider, margins, reason)) return result;
            defaults.startMarginSeconds = margins.startMinutes * 60;
            defaults.stopMarginSeconds = margins.stopMinutes * 60;
            if (observed.startTime <= defaults.startMarginSeconds ||
                observed.endTime > std::numeric_limits<std::int64_t>::max() -
                    defaults.stopMarginSeconds) return result;
            const auto effectiveStart =
                observed.startTime - defaults.startMarginSeconds;
            const auto effectiveStop =
                observed.endTime + defaults.stopMarginSeconds;

            ServerOwnedNativeClockEvidence nativeClock;
            const auto clockReply =
                runtime->suiteBridgeTransport->inspectNativeTimerClockContract(
                    effectiveStart, effectiveStop);
            const auto clockAttestedAt = nowSeconds();
            if (!attestBackendNativeTimerClockReply(
                    clockReply, *agent, *provider, candidate,
                    effectiveStart, effectiveStop, clockAttestedAt,
                    nativeClock, reason))
                return result;

            NativeTimerSpecification native;
            native.channelId = observed.channelId;
            native.title = detail.title;
            native.priority = defaults.priority;
            native.lifetime = defaults.lifetimeDays;
            native.vps = defaults.vpsPreferred;
            native.enabled = true;
            if (!projectEpgBoundaryToNative(
                    effectiveStart, nativeClock.startUtcOffsetSeconds,
                    false, native.day, native.startTime))
                return result;
            std::string endDay;
            if (!projectEpgBoundaryToNative(
                    effectiveStop, nativeClock.stopUtcOffsetSeconds,
                    true, endDay, native.endTime) ||
                !nativeOneShotMatchesEpg(
                    observed, defaults, nativeClock, native) ||
                !nativeTimerSpecificationValid(native))
                return result;
            candidate.desiredNativeTimerSpecification = native;
            candidate.desiredNativeTimerSpecificationPresent = true;

            // Channel mapping is the exact VDR-native channel observed by
            // the authoritative EPG owner, not a guessed canonical mapping.
            candidate.channel.backendGeneration = observed.backendGeneration;
            candidate.channel.mappingSource = "vdr-native-epg";
            candidate.channel.mappingRevision = detail.resourceRevision;
            candidate.channel.sourceType = defaults.channelSourceType;
            candidate.channel.sourceId = observed.sourceId;
            candidate.channel.sourceChannelId = observed.channelId;
            candidate.channel.backendChannelId = observed.channelId;
            candidate.channel.current = true;

            // Native capability is sourced from the current Agent/provider
            // lease; readback uses the already-configured VDR REST inventory.
            candidate.capability.backendGeneration = observed.backendGeneration;
            candidate.capability.revision =
                "suitebridge:" + std::to_string(provider->capabilityRevision);
            candidate.capability.timerCreate = true;
            candidate.capability.timerReadback = true;
            candidate.capability.current = true;

            // These health facts require BOTH a live Agent lease and an
            // online, writable Backend with a scoped native transport.
            candidate.health.backendGeneration = observed.backendGeneration;
            candidate.health.revision =
                "agent:" + std::to_string(agent->heartbeatSequence);
            candidate.health.state = TimerAssignmentPlanningHealthState::healthy;
            candidate.health.timerWritesAvailable = true;
            candidate.health.current = true;

            BackendAgentNativeTimerCreateSpecification agentSpecification;
            agentSpecification.channelId = native.channelId;
            agentSpecification.title = native.title;
            agentSpecification.directory = native.directory;
            agentSpecification.day = native.day;
            agentSpecification.weekdays = native.weekdays;
            agentSpecification.startTime = native.startTime;
            agentSpecification.endTime = native.endTime;
            agentSpecification.priority = native.priority;
            agentSpecification.lifetime = native.lifetime;
            agentSpecification.enabled = native.enabled;
            agentSpecification.vps = native.vps;

            const auto previewReply =
                runtime->suiteBridgeTransport->inspectNativeTimerPreviewContract(
                    agentSpecification, provider->providerInstanceEpoch,
                    effectiveStart, effectiveStop);
            const std::int64_t previewReceivedAt = nowSeconds();
            SuiteBridgeNativeTimerPreviewProjection verifiedPreview;
            if (!SuiteBridgeNativeTimerCreateTransport::verifyNativePreviewReply(
                    previewReply, agentSpecification,
                    effectiveStart, effectiveStop,
                    *provider, previewReceivedAt, verifiedPreview, reason))
                return result;
            ProspectiveNativeTimerConflictProof conflictProof;
            if (!attestBackendNativeTimerPreview(
                    verifiedPreview, *agent, *provider, candidate,
                    previewReceivedAt, conflictProof))
                return result;

            AtomicAdmissionRequest admission;
            admission.selection = selection;
            admission.observation = observed;
            admission.defaults = defaults;
            admission.authenticatedActorId = request.actorRef;
            admission.authoritativeTitle = detail.title;
            admission.nativeClock = nativeClock;
            admission.conflictProof = conflictProof;
            admission.authoritativeAgent = *agent;
            admission.nativeCreateProvider = *provider;
            admission.candidate = candidate;
            admission.requestedAt = nowSeconds();
            // The Service will independently reject stale CLOCK, preview,
            // provider epochs or a backend generation mismatch.
            admission.revalidateSourceAndNativeSpecification =
                [this, selection, observed, original = detail,
                    agent = *agent, provider = *provider, candidate]() {
                    if (!backendRegistryService_ || !backendAccessPolicy_ ||
                        !backendAgentRepository_ || !backendAgentCommandRepository_ ||
                        !backendAccessPolicy_->canWriteToBackend(
                            *backendRegistryService_, selection.backendId).allowed)
                        return false;
                    const auto backendNow =
                        backendRegistryService_->getBackend(selection.backendId);
                    if (!backendNow || !backendNow->enabled || !backendNow->online)
                        return false;
                    const auto current =
                        PublicApiRuntime::instance().lookupEpgEventDetail(
                            {selection.backendId, selection.channelId,
                             selection.eventId});
                    if (current.status != PublicEpgNowNextStatus::ok ||
                        current.resourceRevision != original.resourceRevision ||
                        current.title != original.title ||
                        current.startTime != original.startTime ||
                        current.endTime != original.endTime ||
                        vdrsuite::http::publicStrongEntityTag(
                            current.resourceRevision) != observed.resourceEtag)
                        return false;
                    const auto liveAgent =
                        backendAgentRepository_->findAgentForBackend(
                            selection.backendId);
                    if (!liveAgent || liveAgent->agentId != agent.agentId ||
                        liveAgent->agentInstanceId != agent.agentInstanceId ||
                        liveAgent->backendGeneration !=
                            observed.backendGeneration)
                        return false;
                    std::string why;
                    const auto liveProvider =
                        backendAgentCommandRepository_->selectLocalProvider(
                            selection.backendId, liveAgent->agentId,
                            liveAgent->agentInstanceId,
                            liveAgent->backendGeneration,
                            kBackendAgentNativeTimerCreateAuthorityDomain,
                            kBackendAgentNativeTimerCreateCapability, why);
                    if (!liveProvider ||
                        !backendAgentLocalProviderSameFence(*liveProvider, provider))
                        return false;
                    // Recheck the CURRENT Agent and provider, not only the
                    // pre-preview copy. A revoke, expired lease, stale
                    // heartbeat or capability loss during CLOCK/preview must
                    // not be admitted as a fresh TimerIntent/Assignment.
                    const auto validatedAt =
                        std::chrono::duration_cast<std::chrono::seconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();
                    return currentNativeTimerCreateExecutionAuthority(
                        *liveAgent, *liveProvider, candidate, validatedAt);
                };

            TimerIntentApplicationService application(
                *timerIntentRepository_, *timerAssignmentRepository_,
                *nativeTimerBindingRepository_);
            EpgTimerIntentAtomicAdmissionService coordinator(
                database_, *timerIntentRepository_, *timerAssignmentRepository_,
                application, *nativeTimerCreateAdmissionService_);
            const auto saved = coordinator.admit(admission);
            switch (saved.status)
            {
            case AtomicAdmissionStatus::prepared:
                result.status = PublicEpgTimerIntentAdmissionStatus::accepted;
                break;
            case AtomicAdmissionStatus::replayed:
                result.status = PublicEpgTimerIntentAdmissionStatus::replayed;
                break;
            case AtomicAdmissionStatus::invalid:
                result.status = PublicEpgTimerIntentAdmissionStatus::invalid;
                return result;
            case AtomicAdmissionStatus::revisionConflict:
                result.status = PublicEpgTimerIntentAdmissionStatus::revisionConflict;
                return result;
            case AtomicAdmissionStatus::generationConflict:
                result.status = PublicEpgTimerIntentAdmissionStatus::generationConflict;
                return result;
            case AtomicAdmissionStatus::duplicateIntent:
            case AtomicAdmissionStatus::stateConflict:
                result.status = PublicEpgTimerIntentAdmissionStatus::stateConflict;
                return result;
            case AtomicAdmissionStatus::idempotencyConflict:
                result.status = PublicEpgTimerIntentAdmissionStatus::idempotencyConflict;
                return result;
            case AtomicAdmissionStatus::backendUnavailable:
                result.status = PublicEpgTimerIntentAdmissionStatus::backendUnavailable;
                return result;
            case AtomicAdmissionStatus::storageError:
                return result;
            }
            result.operation.operationId = saved.operation.operationId;
            result.operation.state =
                vdrsuite::operations::mutationOperationStateName(
                    saved.operation.state);
            result.operation.backendId = saved.operation.backendId;
            result.operation.resourceRevision = saved.operation.operationRevision;
            return result;
        });


    // Public-v1 manual one-shot Timer CREATE composes the SAME provider-fenced
    // native CLOCK/NTPREVIEW, TimerIntent/Assignment and Native CREATE
    // operation/readback owner as the EPG path. No legacy CRUD alias.
    PublicApiRuntime::instance().registerManualTimerIntentReplayLookup(
        [this](const PublicManualTimerIntentAdmissionRequest& request)
        {
            PublicEpgTimerIntentAdmissionResult result;
            if (!nativeTimerCreateAdmissionService_ ||
                !timerIntentRepository_ || !mutationOperationReadService_)
                return result;

            vdrsuite::timers::ManualNativeTimerCreateReplayRequest lookup;
            lookup.actorId = request.actorRef;
            lookup.backendId = request.backendId;
            lookup.idempotencyKey = request.idempotencyKey;
            lookup.channelId = request.channelId;
            lookup.title = request.title;
            lookup.directory = request.directory;
            lookup.weekdays = request.weekdays;
            lookup.aux = request.aux;
            lookup.startAt = request.startAt;
            lookup.stopAt = request.stopAt;
            lookup.priority = request.priority;
            lookup.lifetime = request.lifetime;
            lookup.enabled = request.enabled;
            lookup.vps = request.vps;
            const auto saved = nativeTimerCreateAdmissionService_->replayManualWindow(
                lookup, *timerIntentRepository_);
            using S = vdrsuite::timers::NativeTimerCreateAdmissionStatus;
            if (saved.status == S::assignmentNotFound)
                result.status = PublicEpgTimerIntentAdmissionStatus::notFound;
            else if (saved.status == S::idempotencyConflict)
                result.status =
                    PublicEpgTimerIntentAdmissionStatus::idempotencyConflict;
            else if (saved.status == S::invalid)
                result.status = PublicEpgTimerIntentAdmissionStatus::invalid;
            else if (saved.status == S::replayed)
            {
                const auto current = mutationOperationReadService_->findForActor(
                    saved.operation.operationId, request.actorRef);
                if (!current.ok() ||
                    current.operation.backendId != request.backendId ||
                    current.operation.actionFamily != "timer.create")
                    return result;
                result.status = PublicEpgTimerIntentAdmissionStatus::replayed;
                result.operation.operationId = current.operation.operationId;
                result.operation.state =
                    vdrsuite::operations::mutationOperationStateName(
                        current.operation.state);
                result.operation.backendId = current.operation.backendId;
                result.operation.resourceRevision =
                    current.operation.operationRevision;
            }
            return result;
        });

    PublicApiRuntime::instance().registerManualTimerIntentSubmit(
        [this](const PublicManualTimerIntentAdmissionRequest& request)
        {
            using namespace vdrsuite::public_epg_timer;
            using namespace vdrsuite::timers;
            using namespace vdrsuite::agent;
            PublicEpgTimerIntentAdmissionResult result;
            if (!backendRegistryService_ || !backendAccessPolicy_ ||
                !backendAgentRepository_ || !backendAgentCommandRepository_ ||
                !vdrSnapshotReadService_ || !timerIntentRepository_ ||
                !timerAssignmentRepository_ || !nativeTimerBindingRepository_ ||
                !nativeTimerCreateAdmissionService_ ||
                request.actorRef.empty() || request.backendId.empty() ||
                request.channelId.empty() || request.title.empty())
                return result;

            const auto nowSeconds = []() -> std::int64_t {
                return std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count();
            };
            const auto backend =
                backendRegistryService_->getBackend(request.backendId);
            if (!backend || !backend->enabled || !backend->online ||
                !backendAccessPolicy_->canWriteToBackend(
                    *backendRegistryService_, request.backendId).allowed ||
                !vdrSnapshotReadService_->hasSnapshotForBackend(request.backendId))
            {
                result.status = PublicEpgTimerIntentAdmissionStatus::backendUnavailable;
                return result;
            }
            const auto channels =
                vdrSnapshotReadService_->getChannelsForBackend(request.backendId);
            const bool channelObserved = std::any_of(
                channels.begin(), channels.end(), [&request](const VdrChannel& c) {
                    return c.id == request.channelId;
                });
            if (!channelObserved)
            {
                result.status = PublicEpgTimerIntentAdmissionStatus::notFound;
                return result;
            }

            BackendRuntimeContext* runtime = nullptr;
            for (const auto& context : backendRuntimeContexts_)
                if (context && context->backendId == request.backendId &&
                    context->suiteBridgeTransport && context->httpClient &&
                    context->service)
                {
                    runtime = context.get();
                    break;
                }
            if (!runtime) return result;

            const auto agent =
                backendAgentRepository_->findAgentForBackend(request.backendId);
            if (!agent)
            {
                result.status = PublicEpgTimerIntentAdmissionStatus::backendUnavailable;
                return result;
            }
            std::string reason;
            const auto provider = backendAgentCommandRepository_->selectLocalProvider(
                request.backendId, agent->agentId, agent->agentInstanceId,
                agent->backendGeneration,
                kBackendAgentNativeTimerCreateAuthorityDomain,
                kBackendAgentNativeTimerCreateCapability, reason);
            if (!provider) return result;

            TimerAssignmentPlanningBackendCandidate candidate;
            candidate.backendId = request.backendId;
            candidate.currentBackendGeneration = agent->backendGeneration;
            candidate.executionAuthorityFence =
                nativeTimerCreatePlanningAuthorityFence(*provider);
            candidate.executionAuthorityCurrent =
                !candidate.executionAuthorityFence.empty();
            candidate.state = TimerAssignmentPlanningBackendState::online;
            candidate.writeAllowed = true;
            const auto observedAt = nowSeconds();
            if (!currentNativeTimerCreateExecutionAuthority(
                    *agent, *provider, candidate, observedAt))
                return result;

            // No EPG event and no implicit margins: this is exactly the
            // Human's manually selected absolute window. Backend VDR owns
            // the local time projections, never the daemon host timezone.
            ServerOwnedNativeClockEvidence clock;
            if (!attestBackendNativeTimerClockReply(
                    runtime->suiteBridgeTransport->inspectNativeTimerClockContract(
                        request.startAt, request.stopAt),
                    *agent, *provider, candidate,
                    request.startAt, request.stopAt, nowSeconds(),
                    clock, reason) ||
                clock.startUtcOffsetSeconds != clock.stopUtcOffsetSeconds)
                return result;

            NativeTimerSpecification native;
            native.channelId = request.channelId;
            native.title = request.title;
            native.directory = request.directory;
            native.weekdays = request.weekdays;
            native.priority = request.priority;
            native.lifetime = request.lifetime;
            native.enabled = request.enabled;
            native.vps = request.vps;
            std::string endDay;
            if (!projectEpgBoundaryToNative(
                    request.startAt, clock.startUtcOffsetSeconds,
                    false, native.day, native.startTime) ||
                !projectEpgBoundaryToNative(
                    request.stopAt, clock.stopUtcOffsetSeconds,
                    true, endDay, native.endTime) ||
                !nativeTimerSpecificationValid(native))
            {
                result.status = PublicEpgTimerIntentAdmissionStatus::invalid;
                return result;
            }

            candidate.desiredNativeTimerSpecification = native;
            candidate.desiredNativeTimerSpecificationPresent = true;
            candidate.channel.backendGeneration = agent->backendGeneration;
            candidate.channel.mappingRevision =
                "native:" + std::to_string(agent->backendGeneration);
            candidate.channel.mappingSource = "vdr-native-snapshot";
            candidate.channel.sourceType = "vdr";
            candidate.channel.sourceId = request.backendId;
            candidate.channel.sourceChannelId = request.channelId;
            candidate.channel.backendChannelId = request.channelId;
            candidate.channel.current = true;
            candidate.capability.backendGeneration = agent->backendGeneration;
            candidate.capability.revision =
                "suitebridge:" + std::to_string(provider->capabilityRevision);
            candidate.capability.current = true;
            candidate.capability.timerCreate = true;
            candidate.capability.timerReadback = true;
            candidate.health.backendGeneration = agent->backendGeneration;
            candidate.health.revision =
                "agent:" + std::to_string(agent->heartbeatSequence);
            candidate.health.current = true;
            candidate.health.state = TimerAssignmentPlanningHealthState::healthy;
            candidate.health.timerWritesAvailable = true;

            BackendAgentNativeTimerCreateSpecification nativeCommand;
            nativeCommand.channelId = native.channelId;
            nativeCommand.title = native.title;
            nativeCommand.directory = native.directory;
            nativeCommand.day = native.day;
            nativeCommand.weekdays = native.weekdays;
            nativeCommand.startTime = native.startTime;
            nativeCommand.endTime = native.endTime;
            nativeCommand.priority = native.priority;
            nativeCommand.lifetime = native.lifetime;
            nativeCommand.enabled = native.enabled;
            nativeCommand.vps = native.vps;

            const auto previewReply =
                runtime->suiteBridgeTransport->inspectNativeTimerPreviewContract(
                    nativeCommand, provider->providerInstanceEpoch,
                    request.startAt, request.stopAt);
            const auto previewReceivedAt = nowSeconds();
            SuiteBridgeNativeTimerPreviewProjection nativePreview;
            if (!SuiteBridgeNativeTimerCreateTransport::verifyNativePreviewReply(
                    previewReply, nativeCommand, request.startAt, request.stopAt,
                    *provider, previewReceivedAt, nativePreview, reason))
            {
                // Read-only preview, BEFORE admitManualWindow. This is not
                // a failed or uncertain native mutation. Keep the established
                // native editor available without relaxing managed admission.
                result.status = PublicEpgTimerIntentAdmissionStatus::nativeEditorRequired;
                return result;
            }
            ProspectiveNativeTimerConflictProof proof;
            if (!attestBackendNativeTimerPreview(
                    nativePreview, *agent, *provider, candidate,
                    previewReceivedAt, proof))
            {
                result.status = PublicEpgTimerIntentAdmissionStatus::nativeEditorRequired;
                return result;
            }

            ManualTimerSourceEvidence source;
            source.backendId = request.backendId;
            source.sourceType = "vdr";
            source.sourceId = request.backendId;
            source.backendChannelId = request.channelId;
            // The first interval is an absolute Unix time; weekly repeats
            // follow the owning VDR clock rather than the daemon timezone.
            source.timezone = native.weekdays == "-------"
                ? "UTC" : "VDR-local";
            source.startAt = request.startAt;
            source.stopAt = request.stopAt;
            const auto draft = native.weekdays == "-------"
                ? makeManualWindowTimerIntentDraft(
                    native, source, request.actorRef)
                : makeRecurringTimerIntentDraft(
                    native, source, request.actorRef);
            if (!draft.valid)
            {
                result.status = PublicEpgTimerIntentAdmissionStatus::invalid;
                return result;
            }
            ManualNativeTimerCreateAdmissionRequest admission;
            admission.actorId = request.actorRef;
            admission.backendId = request.backendId;
            admission.idempotencyKey = request.idempotencyKey;
            admission.draft = draft;
            admission.aux = request.aux;
            admission.candidate = candidate;
            admission.nativeClock = clock;
            admission.conflictProof = proof;
            admission.authoritativeAgent = *agent;
            admission.nativeCreateProvider = *provider;
            admission.requestedAt = nowSeconds();
            // Fresh backend authority must remain true during the atomic
            // transaction. This callback never initiates native mutation.
            admission.revalidateSourceAndExecutionAuthority =
                [this, backendId = request.backendId,
                    channelId = request.channelId, agent = *agent,
                    provider = *provider, candidate]() {
                    if (!backendRegistryService_ || !backendAccessPolicy_ ||
                        !backendAgentRepository_ || !backendAgentCommandRepository_ ||
                        !vdrSnapshotReadService_ ||
                        !backendAccessPolicy_->canWriteToBackend(
                            *backendRegistryService_, backendId).allowed)
                        return false;
                    const auto backend =
                        backendRegistryService_->getBackend(backendId);
                    if (!backend || !backend->enabled || !backend->online ||
                        !vdrSnapshotReadService_->hasSnapshotForBackend(backendId))
                        return false;
                    const auto channels =
                        vdrSnapshotReadService_->getChannelsForBackend(backendId);
                    if (!std::any_of(channels.begin(), channels.end(),
                        [&channelId](const VdrChannel& c) {
                            return c.id == channelId;
                        })) return false;
                    const auto liveAgent =
                        backendAgentRepository_->findAgentForBackend(backendId);
                    if (!liveAgent || liveAgent->agentId != agent.agentId ||
                        liveAgent->agentInstanceId != agent.agentInstanceId ||
                        liveAgent->backendGeneration != agent.backendGeneration)
                        return false;
                    std::string why;
                    const auto liveProvider =
                        backendAgentCommandRepository_->selectLocalProvider(
                            backendId, liveAgent->agentId,
                            liveAgent->agentInstanceId,
                            liveAgent->backendGeneration,
                            kBackendAgentNativeTimerCreateAuthorityDomain,
                            kBackendAgentNativeTimerCreateCapability, why);
                    if (!liveProvider ||
                        !backendAgentLocalProviderSameFence(
                            *liveProvider, provider))
                        return false;
                    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                        std::chrono::system_clock::now().time_since_epoch()).count();
                    return currentNativeTimerCreateExecutionAuthority(
                        *liveAgent, *liveProvider, candidate, now);
                };

            TimerIntentApplicationService application(
                *timerIntentRepository_, *timerAssignmentRepository_,
                *nativeTimerBindingRepository_);
            const auto saved = nativeTimerCreateAdmissionService_->admitManualWindow(
                admission, *timerIntentRepository_, application);
            using S = NativeTimerCreateAdmissionStatus;
            switch (saved.status)
            {
            case S::prepared:
                result.status = PublicEpgTimerIntentAdmissionStatus::accepted;
                break;
            case S::replayed:
                result.status = PublicEpgTimerIntentAdmissionStatus::replayed;
                break;
            case S::invalid:
                result.status = PublicEpgTimerIntentAdmissionStatus::invalid;
                return result;
            case S::assignmentNotFound:
                result.status = PublicEpgTimerIntentAdmissionStatus::notFound;
                return result;
            case S::idempotencyConflict:
                result.status = PublicEpgTimerIntentAdmissionStatus::idempotencyConflict;
                return result;
            case S::backendConflict:
            case S::generationConflict:
            case S::specificationUnavailable:
                result.status = PublicEpgTimerIntentAdmissionStatus::backendUnavailable;
                return result;
            case S::assignmentRevisionConflict:
            case S::assignmentStateConflict:
            case S::intentRevisionConflict:
            case S::operationConflict:
                result.status = PublicEpgTimerIntentAdmissionStatus::stateConflict;
                return result;
            case S::identityGenerationFailed:
            case S::repositoryError:
                return result;
            }
            result.operation.operationId = saved.operation.operationId;
            result.operation.state =
                vdrsuite::operations::mutationOperationStateName(
                    saved.operation.state);
            result.operation.backendId = saved.operation.backendId;
            result.operation.resourceRevision =
                saved.operation.operationRevision;
            return result;
        });

    PublicApiRuntime::instance().registerEpgWindowLookup(
        [this](const PublicEpgWindowRequest& request)
        {
            PublicEpgWindowResult result;
            if (!backendRegistryService_ || !vdrSnapshotReadService_ ||
                !epgCacheServiceRegistry_ ||
                request.backendId.empty() || request.channelId.empty() ||
                request.limit == 0U || request.limit > 192U ||
                (request.afterStartTime.empty() !=
                 request.afterCacheEventId.empty()))
            {
                result.status = PublicEpgNowNextStatus::invalid;
                return result;
            }
            const auto backend =
                backendRegistryService_->getBackend(request.backendId);
            if (!backend.has_value() || !backend->enabled ||
                !backend->online ||
                !vdrSnapshotReadService_
                    ->hasSnapshotForBackend(request.backendId))
                return result;
            const auto channels =
                vdrSnapshotReadService_
                    ->getChannelsForBackend(request.backendId);
            const auto channel = std::find_if(
                channels.begin(), channels.end(),
                [&request](const VdrChannel& item) {
                    return item.id == request.channelId;
                });
            if (channel == channels.end())
            {
                result.status = PublicEpgNowNextStatus::notFound;
                return result;
            }
            EpgCacheService* service =
                epgCacheServiceRegistry_->findService(request.backendId);
            if (service == nullptr ||
                !service->getStatusForBackend(request.backendId).ready)
                return result;
            if (!request.afterStartTime.empty() &&
                !service->hasWindowCursorAnchorForBackend(
                    request.backendId, request.channelId,
                    request.fromTime, request.untilTime,
                    request.afterStartTime, request.afterCacheEventId))
            {
                result.status = PublicEpgNowNextStatus::invalid;
                return result;
            }
            const auto events = service->findWindowForBackend(
                request.backendId, request.channelId, request.fromTime,
                request.untilTime, static_cast<int>(request.limit + 1U),
                request.afterStartTime, request.afterCacheEventId);
            result.hasMore = events.size() > request.limit;
            if (result.hasMore)
            {
                result.nextStartTime = events[request.limit - 1U].startTime;
                result.nextCacheEventId = events[request.limit - 1U].id;
            }
            // The same persistent artwork owner as Web, once per bounded
            // page. No per-event artwork lookup or scraper/provider work.
            std::vector<std::pair<std::string, std::string>> artworkKeys;
            for (std::size_t i = 0U; i < events.size() && i < request.limit; ++i)
                if (!events[i].id.empty())
                    artworkKeys.emplace_back(request.channelId, events[i].id);
            std::map<std::string, std::pair<int, int>> artworkSizes;
            if (epgArtworkRepository_ && !artworkKeys.empty())
                for (const auto& artwork : epgArtworkRepository_->findMany(request.backendId, artworkKeys))
                    if (artwork.backendId == request.backendId && artwork.channelId == request.channelId && artwork.valid())
                        artworkSizes.emplace(artwork.eventId, std::make_pair(artwork.width, artwork.height));
            for (std::size_t i = 0U;
                 i < events.size() && i < request.limit; ++i)
            {
                const VdrEvent& event = events[i];
                if (event.channelId != request.channelId ||
                    event.title.empty() || event.startTime.empty() ||
                    event.endTime.empty() || event.durationSeconds < 0)
                    return PublicEpgWindowResult{};
                PublicEpgNowNextItem item;
                item.channelId = event.channelId;
                // Source-ID evidence must survive the EPG cache boundary.
                // Legacy rows and generated title/time cache keys stay
                // usable for the grid but cannot be recorded as native IDs.
                if (!event.id.empty() && event.id.size() <= 160U &&
                    service->hasSourceEventIdForBackend(
                        request.backendId, request.channelId, event.id))
                    item.eventId = event.id;
                item.title = event.title;
                item.subtitle = event.subtitle;
                item.startTime = event.startTime;
                item.endTime = event.endTime;
                item.durationSeconds = event.durationSeconds;
                item.description = event.description;
                item.parentalRating = event.parentalRating;
                // Do not promote a generated cache key to a public native
                // EventID merely because a cached image exists.
                const auto artwork = artworkSizes.find(item.eventId);
                if (artwork != artworkSizes.end()) {
                    item.artworkWidth = artwork->second.first;
                    item.artworkHeight = artwork->second.second;
                }
                result.events.push_back(std::move(item));
            }
            result.status = PublicEpgNowNextStatus::ok;
            return result;
        });

    PublicApiRuntime::instance().registerChannelCollectionLookup(
        [this](const PublicChannelCollectionRequest& request)
        {
            PublicChannelCollectionResult result;
            if (!backendRegistryService_ ||
                !vdrSnapshotReadService_ ||
                request.backendIds.empty() ||
                request.backendIds.size() > 16U ||
                request.limit == 0U ||
                request.limit > 100U ||
                (request.fullCatalog &&
                 (request.backendIds.size() != 1U || !request.nativeChannelOrder ||
                  !request.afterBackendId.empty() || !request.relativeToChannelId.empty())) ||
                (request.afterBackendId.empty() !=
                 request.afterChannelId.empty()) ||
                request.afterChannelNumber < 0 ||
                (request.afterBackendId.empty() &&
                 request.afterChannelNumber != 0) ||
                (request.nativeChannelOrder &&
                 !request.relativeToChannelId.empty()) ||
                (!request.relativeToChannelId.empty() &&
                 (request.backendIds.size() != 1U ||
                  request.limit != 1U ||
                  !request.afterBackendId.empty() ||
                  (request.direction != "up" &&
                   request.direction != "down"))) ||
                (request.relativeToChannelId.empty() &&
                 !request.direction.empty()))
            {
                result.status =
                    PublicChannelCollectionStatus::invalid;
                return result;
            }

            std::size_t successfulSources = 0U;
            for (const std::string& backendId : request.backendIds)
            {
                PublicChannelCollectionSource source;
                source.backendId = backendId;

                const auto backend =
                    backendRegistryService_->getBackend(backendId);
                const bool readable =
                    backend.has_value() &&
                    backend->enabled &&
                    backend->online &&
                    vdrSnapshotReadService_
                        ->hasSnapshotForBackend(backendId);

                if (!readable)
                {
                    source.state = "unavailable";
                    source.code = "backend_unavailable";
                    result.sources.push_back(std::move(source));
                    continue;
                }

                std::vector<PublicChannelCollectionItem> sourceChannels;
                bool sourceValid = true;
                for (const VdrChannel& channel :
                     vdrSnapshotReadService_
                         ->getChannelsForBackend(backendId))
                {
                    if (channel.id.empty() ||
                        channel.id.size() > 256U)
                    {
                        sourceValid = false;
                        break;
                    }

                    PublicChannelCollectionItem item;
                    item.backendId = backendId;
                    item.channelId = channel.id;
                    item.channelNumber = channel.number;
                    item.name = channel.name;
                    item.provider = channel.provider;
                    item.groupName = channel.group;
                    item.radio = channel.radio;
                    item.encrypted = channel.encrypted;
                    item.enabled = channel.enabled;
                    sourceChannels.push_back(std::move(item));
                }

                std::sort(
                    sourceChannels.begin(),
                    sourceChannels.end(),
                    [](const PublicChannelCollectionItem& lhs,
                       const PublicChannelCollectionItem& rhs)
                    {
                        return lhs.channelId < rhs.channelId;
                    });

                for (std::size_t index = 1U;
                     sourceValid && index < sourceChannels.size();
                     ++index)
                {
                    if (sourceChannels[index - 1U].channelId ==
                        sourceChannels[index].channelId)
                    {
                        sourceValid = false;
                    }
                }

                if (!sourceValid)
                {
                    source.state = "unavailable";
                    source.code = "backend_unavailable";
                    result.sources.push_back(std::move(source));
                    continue;
                }

                // Uses the full, authorized VDR snapshot (never the first
                // 30 ID-sorted Public-v1 rows). The same pure projection is
                // directly exercised by the C++ regression test.
                if (!request.relativeToChannelId.empty())
                {
                    const auto neighbor = findPublicVdrChannelNeighbor(
                        sourceChannels,
                        request.relativeToChannelId,
                        request.direction);
                    if (!neighbor)
                    {
                        result.status = PublicChannelCollectionStatus::notFound;
                        return result;
                    }
                    result.channels.push_back(*neighbor);
                    source.state = "ok";
                    result.sources.push_back(std::move(source));
                    result.status = PublicChannelCollectionStatus::ok;
                    result.hasMore = false;
                    return result;
                }

                ++successfulSources;
                source.state = "ok";
                result.sources.push_back(std::move(source));
                result.channels.insert(
                    result.channels.end(),
                    std::make_move_iterator(sourceChannels.begin()),
                    std::make_move_iterator(sourceChannels.end()));
            }

            if (successfulSources == 0U)
            {
                result.status =
                    PublicChannelCollectionStatus::
                        allSourcesUnavailable;
                result.channels.clear();
                return result;
            }

            std::sort(
                result.channels.begin(),
                result.channels.end(),
                [&request](const PublicChannelCollectionItem& lhs,
                           const PublicChannelCollectionItem& rhs)
                {
                    if (request.nativeChannelOrder)
                        return publicVdrChannelNumberLess(lhs, rhs);
                    if (lhs.backendId != rhs.backendId)
                        return lhs.backendId < rhs.backendId;
                    return lhs.channelId < rhs.channelId;
                });

            if (request.fullCatalog)
            {
                // The existing snapshot projection is already complete and
                // sorted; no second traversal, cursor or provider request.
                result.status = PublicChannelCollectionStatus::ok;
                return result;
            }

            std::vector<PublicChannelCollectionItem> eligible;
            eligible.reserve(result.channels.size());
            for (PublicChannelCollectionItem& channel : result.channels)
            {
                const bool afterCursor =
                    request.afterBackendId.empty() ||
                    channel.backendId > request.afterBackendId ||
                    (channel.backendId == request.afterBackendId &&
                     (request.nativeChannelOrder ?
                        (channel.channelNumber > request.afterChannelNumber ||
                         (channel.channelNumber == request.afterChannelNumber &&
                          channel.channelId > request.afterChannelId)) :
                        channel.channelId > request.afterChannelId));
                if (afterCursor)
                    eligible.push_back(std::move(channel));
            }

            result.hasMore = eligible.size() > request.limit;
            if (result.hasMore)
                eligible.resize(request.limit);
            result.channels = std::move(eligible);
            result.status = PublicChannelCollectionStatus::ok;
            return result;
        });

    PublicApiRuntime::instance().registerTimerCreateAdmission(
        [this](
            const PublicTimerCreateAdmissionRequest& request)
        {
            PublicTimerCreateAdmissionResult result;

            if (!backendRegistryService_ ||
                !backendAccessPolicy_ ||
                !nativeTimerCreateAdmissionService_)
            {
                result.status =
                    PublicTimerCreateAdmissionStatus::serviceUnavailable;
                return result;
            }

            const BackendAccessDecision access =
                backendAccessPolicy_->canWriteToBackend(
                    *backendRegistryService_,
                    request.backendId);

            if (!access.allowed)
            {
                result.status = access.readOnly
                    ? PublicTimerCreateAdmissionStatus::readOnlyBackend
                    : PublicTimerCreateAdmissionStatus::backendUnavailable;
                return result;
            }

            const std::int64_t requestedAt =
                std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::system_clock::now()
                        .time_since_epoch()).count();
            if (requestedAt <= 0)
            {
                result.status =
                    PublicTimerCreateAdmissionStatus::serviceUnavailable;
                return result;
            }

            vdrsuite::timers::NativeTimerCreateAdmissionRequest
                admissionRequest;
            admissionRequest.actorId = request.actorRef;
            admissionRequest.idempotencyKey =
                request.idempotencyKey;
            admissionRequest.timerAssignmentId =
                request.timerAssignmentId;
            admissionRequest.expectedAssignmentRevision =
                request.expectedAssignmentRevision;
            admissionRequest.expectedBackendId =
                request.backendId;
            admissionRequest.requestedAt = requestedAt;

            const auto admitted =
                nativeTimerCreateAdmissionService_->admit(
                    admissionRequest);

            switch (admitted.status)
            {
                case vdrsuite::timers::NativeTimerCreateAdmissionStatus::prepared:
                    result.status =
                        PublicTimerCreateAdmissionStatus::accepted;
                    break;

                case vdrsuite::timers::NativeTimerCreateAdmissionStatus::replayed:
                    result.status =
                        PublicTimerCreateAdmissionStatus::replayed;
                    break;

                case vdrsuite::timers::NativeTimerCreateAdmissionStatus::assignmentNotFound:
                    result.status =
                        PublicTimerCreateAdmissionStatus::notFound;
                    return result;

                case vdrsuite::timers::NativeTimerCreateAdmissionStatus::assignmentRevisionConflict:
                    result.status =
                        PublicTimerCreateAdmissionStatus::revisionConflict;
                    return result;

                case vdrsuite::timers::NativeTimerCreateAdmissionStatus::generationConflict:
                    result.status =
                        PublicTimerCreateAdmissionStatus::generationConflict;
                    return result;

                case vdrsuite::timers::NativeTimerCreateAdmissionStatus::idempotencyConflict:
                    result.status =
                        PublicTimerCreateAdmissionStatus::idempotencyConflict;
                    return result;

                case vdrsuite::timers::NativeTimerCreateAdmissionStatus::operationConflict:
                    result.status =
                        PublicTimerCreateAdmissionStatus::operationConflict;
                    return result;

                case vdrsuite::timers::NativeTimerCreateAdmissionStatus::assignmentStateConflict:
                case vdrsuite::timers::NativeTimerCreateAdmissionStatus::backendConflict:
                case vdrsuite::timers::NativeTimerCreateAdmissionStatus::specificationUnavailable:
                case vdrsuite::timers::NativeTimerCreateAdmissionStatus::intentRevisionConflict:
                    result.status =
                        PublicTimerCreateAdmissionStatus::stateConflict;
                    return result;

                case vdrsuite::timers::NativeTimerCreateAdmissionStatus::invalid:
                    result.status =
                        PublicTimerCreateAdmissionStatus::invalid;
                    return result;

                case vdrsuite::timers::NativeTimerCreateAdmissionStatus::identityGenerationFailed:
                case vdrsuite::timers::NativeTimerCreateAdmissionStatus::repositoryError:
                    result.status =
                        PublicTimerCreateAdmissionStatus::serviceUnavailable;
                    return result;
            }

            result.operation.operationId =
                admitted.operation.operationId;
            result.operation.state =
                vdrsuite::operations::mutationOperationStateName(
                    admitted.operation.state);
            result.operation.backendId =
                admitted.operation.backendId;
            result.operation.resourceRevision =
                admitted.operation.operationRevision;
            return result;
        });

 
    apiRouter_ = std::make_unique<ApiRouter>(
        *dashboardController_,
        *jobsController_,
        *recordingsController_,
        *metadataController_,
        *vdrController_,
        *vdrRecordingQueryController_,
        *vdrSnapshotReadService_,
        epgController_.get(),
        personController_.get(),
        recordingPersonSearchController_.get(),
        *backendRegistryController_,
        *capabilityController_,
        *recordingActionValidationController_,
        *recordingActionExecutionController_,
        *recordingActionPreviewController_,
        *vdrTimerActionController_,
        *vdrTimerActionExecutorAdapterRegistry_,
        *runtimeDiagnosticsController_,
        *snapshotChangeFeedController_,
        searchTimerController_.get(),
        *liveTransportController_,
        searchTimerRuntimeMutationPolicyExecutor_.get(),
        epgSearchNativeFuzzyStaleProbeAdministrationController_.get(),
        epgSearchNativeFuzzyOperatorRefreshController_.get(),
        searchTimerDiscoveryController_.get(),
        searchTimerAutomationPreviewController_.get(),
        searchTimerPreviewEpgCacheRefreshController_.get(),
        epgCacheController_.get(),
        vdrChannelMoveController_.get(),
        vdrRecordingFolderController_.get());

    apiRouter_->setSearchTimerPreviewEpgCache(
        searchTimerPreviewEpgCache_.get());
    apiRouter_->setCacheRefreshScheduler([this](const std::string& backendId,
        std::function<void()> read) {
        if (!providerPollingAsync_) return false;
        return backendPollingCoordinator_->requestForegroundRead(
            backendId, std::move(read),
            [this] { recordingCompletionWakeup_.notify(); });
    }, backendRuntimeContexts_.empty() ? std::string{} : backendRuntimeContexts_.front()->backendId);
    // MLD.F2.4: optional install-owned, read-only local Backend status.
    // Never advertise "ready" solely from BackendRegistry::online: the
    // registered Agent and both observations must match the current lease.
    // This is opt-in for the package-managed local Agent topology only;
    // existing Ubuntu/yaVDR installations keep their previous health JSON.
    const char* localSetup = std::getenv("VDR_SUITE_LOCAL_BACKEND_SETUP_ENABLED");
    if (localSetup && std::string(localSetup) == "true")
    {
        apiRouter_->setLocalBackendSetupStatusLookup([this]() -> std::string
        {
            if (!backendAgentRepository_) return "unavailable";
            const auto agent =
                backendAgentRepository_->findAgentForBackend("default");
            if (!agent || agent->revoked || agent->incompatible ||
                agent->backendGeneration == 0U || agent->agentId.empty())
                return "unregistered";
            const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            if (agent->agentInstanceId.empty() ||
                agent->leaseExpiresAt <= now ||
                agent->lastHeartbeatAt < now - 150 ||
                agent->heartbeatSequence == 0U)
                return "agent_offline";
            const auto currentCursor = [&](const char* domain) {
                const auto cursor =
                    backendAgentRepository_->observationCursorForBackend(
                        "default", domain);
                return cursor.present && cursor.agentId == agent->agentId &&
                    cursor.agentInstanceId == agent->agentInstanceId &&
                    cursor.backendGeneration == agent->backendGeneration &&
                    cursor.snapshotGeneration > 0U &&
                    cursor.producerSequence > 0U &&
                    !cursor.resourceRevision.empty() &&
                    cursor.acceptedAt >= now - 150 &&
                    cursor.acceptedAt <= now + 5;
            };
            if (!currentCursor("backend-health")) return "health_pending";
            if (!currentCursor("channels") ||
                backendAgentRepository_->channelFactsForBackend("default").empty())
                return "channels_pending";
            return "ready";
        });
    }

    // Public-v1 MOVE destinations are looked up through the one existing
    // backend-scoped public fld1_ browse index; never accept native paths.
    apiRouter_->setPublicRecordingFolderResolver(
        [this](const std::string& backendId,
               const std::string& publicFolderId,
               std::string& logicalFolder) -> bool {
            if (!vdrRecordingCacheRepository_)
                return false;
            VdrRecordingFolderPage page;
            if (!vdrRecordingCacheRepository_->
                    folderPageForBackendByPublicId(
                        backendId, publicFolderId, 1, 0, page) ||
                !page.cacheReady || page.backendId != backendId)
                return false;
            logicalFolder = page.path;
            return true;
        });

    // Reuse the existing public-ID / cache binding without trusting a
    // backend-native path or service recording ID from the client.
    apiRouter_->setPublicRecordingActionResolver(
        [this](const std::string& backendId,
               const std::string& publicId,
               VdrRecording& recording) -> bool {
            if (!publicRecordingIdentities_ || !vdrRecordingCacheRepository_)
                return false;
            PublicRecordingPlaybackTargetResolver resolver(
                *publicRecordingIdentities_, *vdrRecordingCacheRepository_);
            const auto found = resolver.resolve(backendId, publicId);
            if (found.status != PublicRecordingPlaybackTargetStatus::ready)
                return false;
            recording = found.recording;
            return true;
        });

    apiRouter_->setPublicRecordingEditedResultResolver(
        [this](const std::string& backendId,
               const std::string& backendNativeId) -> std::string {
            if (!publicRecordingIdentities_) return {};
            const auto id = publicRecordingIdentities_->resolveOrCreate(
                backendId, backendNativeId);
            return id.value_or(std::string());
        });

    std::cout << "API router runtime initialized" << std::endl;
    std::cout << "SearchTimer preview EPG cache runtime initialized" << std::endl;

    // One artwork loader shared with the existing Web artwork wrapper.
    recordingArtworkService_ = std::make_shared<VdrRecordingArtworkService>(
        *vdrRecordingCacheRepository_, config_.recordingArtworkRoots());
    PublicApiRuntime::instance().registerRecordingArtworkLookup(
        [this](const PublicRecordingArtworkRequest& request)
        {
            PublicRecordingArtworkResult result;
            if (request.backendId.empty() || request.backendId == "*" ||
                request.recordingId.size() != 36U)
            {
                result.status = PublicRecordingArtworkStatus::invalid;
                return result;
            }
            if (!backendRegistryService_ || !vdrSnapshotReadService_ ||
                !publicRecordingIdentities_ || !vdrRecordingCacheRepository_ ||
                !recordingArtworkService_)
                return result;
            const auto backend =
                backendRegistryService_->getBackend(request.backendId);
            if (!backend.has_value() || !backend->enabled || !backend->online ||
                !vdrSnapshotReadService_->hasSnapshotForBackend(request.backendId))
                return result;
            const auto cacheStatus =
                vdrRecordingCacheRepository_->statusForBackend(request.backendId);
            // Existing image IDs remain readable after a failed refresh.
            // New inventory listings retain the ordinary freshness contract.
            if (request.artworkId.empty() ? !cacheStatus.hasReadableInventory()
                                         : !cacheStatus.hasReadableArtworkInventory())
                return result;
            PublicRecordingPlaybackTargetResolver resolver(
                *publicRecordingIdentities_, *vdrRecordingCacheRepository_);
            const auto found = resolver.resolveForRead(
                request.backendId, request.recordingId);
            if (found.status == PublicRecordingPlaybackTargetStatus::invalidRequest)
            {
                result.status = PublicRecordingArtworkStatus::invalid;
                return result;
            }
            if (found.status != PublicRecordingPlaybackTargetStatus::ready)
            {
                result.status = PublicRecordingArtworkStatus::notFound;
                return result;
            }
            const auto bound = publicRecordingIdentities_->find(
                request.backendId, found.recording.backendNativeId);
            if (!bound || *bound != request.recordingId)
            {
                result.status = PublicRecordingArtworkStatus::notFound;
                return result;
            }

            // Series-cover IDs require an exact current member and assignment.
            // Ordinary episode artwork keeps its existing path.
            if (request.artworkId.rfind("sc1_", 0) == 0)
            {
                result.status = PublicRecordingArtworkStatus::notFound;
                auto* service = publicSeriesCoverService(
                    backendRuntimeContexts_, request.backendId);
                if (!service) return result;
                GenreRecordingPage cardPage;
                if (!GenreBrowserApiRuntime::instance().recordingCards(
                    request.backendId, {found.recording.backendNativeId}, cardPage))
                    return result;
                const auto summary = std::find_if(cardPage.recordings.begin(),
                    cardPage.recordings.end(), [&](const auto& item) {
                        return item.backendNativeId == found.recording.backendNativeId;
                    });
                if (summary == cardPage.recordings.end()) return result;
                PublicGenreRecordingItem card;
                projectPublicGenreRecordingCard(request.backendId, found.recording, *summary,
                    summary->seriesManualRevision > 0, summary->manualCardPosterReference,
                    summary->seriesManualRevision, card);
                const auto covers = publicSeriesCovers(service, request.backendId);
                const auto match = publicSeriesCoverFor(covers, card);
                if (match == covers.end() ||
                    publicSeriesCoverArtworkId(request.backendId, match->second) != request.artworkId)
                    return result;
                const auto& cover = match->second;
                if (cover.providerId == "tmdb")
                {
                    const auto image = service->coverImage(request.backendId, cover.seriesKey);
                    if (!image.success || image.coverRevision != std::to_string(cover.revision))
                        return result;
                    result.contentType = image.contentType;
                    result.content = image.body;
                }
                else
                {
                    // Reuse the internal Web metadata image owner for legacy
                    // persisted selections, never an arbitrary external URL.
                    const auto queryStart = cover.posterUrl.find('?');
                    const auto path = cover.posterUrl.substr(0, queryStart);
                    if (queryStart == std::string::npos ||
                        (path != "/api/vdr/recordings/metadata/image" &&
                         path != "/api/recordings/metadata/image") ||
                        !vdrRecordingFolderController_)
                        return result;
                    const auto query = RestQueryParameters::parse(cover.posterUrl.substr(queryStart + 1));
                    const auto backendId = query.get("backend", "default");
                    if ((backendId.empty() ? "default" : backendId) != request.backendId ||
                        query.get("backendNativeId").empty())
                        return result;
                    const auto image = vdrRecordingFolderController_->getMetadataImage(
                        request.backendId, query.get("backendNativeId"),
                        query.get("kind"), query.getInt("index", 0));
                    if (image.statusCode != 200) return result;
                    result.contentType = image.contentType;
                    result.content = image.body;
                }
                result.status = PublicRecordingArtworkStatus::ok;
                return result;
            }

            // Public-v1 Device/TV clients use the same selected poster as
            // the Web: the existing backend-scoped manual metadata binding
            // and the existing authenticated image delivery owner. Never
            // return the private cache path or replace it with an older
            // TVScraper poster after an explicit metadata assignment.
            const auto selected = metadataRepository_
                ? metadataRepository_->getManualRecordingMetadataReadOnly(
                    request.backendId, found.recording.backendNativeId)
                : ManualRecordingMetadataAssignment{};
            const auto& cachedAssets = found.recording.metadata.artwork;
            const auto cachedArtwork = request.artworkId.empty() ? cachedAssets.end() :
                std::find_if(cachedAssets.begin(), cachedAssets.end(),
                    [&request, &found](const VdrRecordingArtworkRef& artwork) {
                        return artwork.isValid() &&
                            VdrRecordingArtworkIdentity::assetId(
                                found.recording, artwork) == request.artworkId;
                    });
            const bool hasLockedAssignment = selected.found && selected.relationshipLocked;
            // Native detail IDs use a distinct metadata-image-v1 reference.
            // A known compact-cache ID needs neither native gallery nor cast
            // lookup. A locked manual assignment still owns all artwork.
            if (!request.artworkId.empty() && vdrRecordingFolderController_ &&
                (hasLockedAssignment || cachedArtwork == cachedAssets.end()))
            {
                const auto native = hasLockedAssignment
                    ? VdrRecordingNativeMetadataRecord{}
                    : readNativeRecordingArtwork(
                        request.backendId, found.recording.backendNativeId, true);
                const auto image = vdrRecordingFolderController_->loadPublicMetadataArtwork(
                    found.recording, selected, native, request.artworkId);
                if (image)
                {
                    if (image->statusCode != 200)
                    {
                        result.status = PublicRecordingArtworkStatus::notFound;
                        return result;
                    }
                    result.contentType = image->contentType;
                    result.content = image->body;
                    result.status = PublicRecordingArtworkStatus::ok;
                    return result;
                }
            }
            if (selected.found && selected.relationshipLocked &&
                selected.backendId == request.backendId)
            {
                const auto poster = publicManualRecordingPoster(selected);
                if (poster)
                {
                    const std::string id =
                        VdrRecordingArtworkIdentity::assetId(
                            found.recording, *poster);
                    if (!id.empty() &&
                        (request.artworkId.empty() || request.artworkId == id))
                    {
                        PublicRecordingArtworkItem item;
                        item.artworkId = id;
                        item.kind = "poster";
                        result.items.push_back(std::move(item));
                        if (!request.artworkId.empty())
                        {
                            // Reuse the Web's canonical validated cached
                            // image reader. It already enforces allowed
                            // roots, MIME and size and returns actual bytes.
                            const auto image =
                                vdrRecordingFolderController_->getMetadataImage(
                                    request.backendId,
                                    found.recording.backendNativeId,
                                    "poster", 0);
                            if (image.statusCode != 200)
                            {
                                result.items.clear();
                                result.status =
                                    PublicRecordingArtworkStatus::notFound;
                                return result;
                            }
                            result.contentType = image.contentType;
                            result.content = image.body;
                        }
                    }
                }
                result.status = request.artworkId.empty() ||
                    !result.items.empty()
                    ? PublicRecordingArtworkStatus::ok
                    : PublicRecordingArtworkStatus::notFound;
                return result;
            }

            for (const VdrRecordingArtworkRef& artwork :
                 found.recording.metadata.artwork)
            {
                if (!artwork.isValid())
                    continue;
                const auto id = VdrRecordingArtworkIdentity::assetId(
                    found.recording, artwork);
                if (id.empty())
                    continue;
                if (!request.artworkId.empty() && request.artworkId != id)
                    continue;
                PublicRecordingArtworkItem item;
                item.artworkId = id;
                switch (artwork.kind)
                {
                    case VdrRecordingArtworkKind::Poster: item.kind = "poster"; break;
                    case VdrRecordingArtworkKind::Fanart: item.kind = "fanart"; break;
                    case VdrRecordingArtworkKind::Banner: item.kind = "banner"; break;
                    case VdrRecordingArtworkKind::Still: item.kind = "still"; break;
                }
                item.width = artwork.width;
                item.height = artwork.height;
                result.items.push_back(std::move(item));
                if (!request.artworkId.empty())
                    break;
            }
            if (!request.artworkId.empty())
            {
                if (result.items.empty())
                {
                    result.status = PublicRecordingArtworkStatus::notFound;
                    return result;
                }
                if (cachedArtwork == cachedAssets.end())
                {
                    result.status = PublicRecordingArtworkStatus::notFound;
                    return result;
                }
                const auto image = recordingArtworkService_->loadResolvedRecordingArtwork(
                    found.recording, *cachedArtwork);
                if (!image.found())
                {
                    result.status = PublicRecordingArtworkStatus::notFound;
                    return result;
                }
                result.contentType = image.contentType;
                result.content = image.content;
            }
            result.status = PublicRecordingArtworkStatus::ok;
            return result;
        });
    // ADR-0035: the authoritative Public-v1 Recording collection is the
    // current per-backend Recording cache, not the recording-free snapshot.
    // Resolve its opaque identity through the existing playback read model,
    // then map the trusted provider native ID to the configured local root.
    // Media Check and HEVC Shrink use exactly this same resolver.
    const auto resolveMediaRecording =
        [this](const std::string& backend, const std::string& publicId)
            -> std::optional<std::filesystem::path>
        {
            if (!publicRecordingIdentities_ || !vdrRecordingCacheRepository_)
                return std::nullopt;
            const auto root = config_.mediaCheckVideoRoots().find(backend);
            if (root == config_.mediaCheckVideoRoots().end())
                return std::nullopt;
            PublicRecordingPlaybackTargetResolver resolver(
                *publicRecordingIdentities_, *vdrRecordingCacheRepository_);
            const auto found = resolver.resolveForRead(backend, publicId);
            if (found.status != PublicRecordingPlaybackTargetStatus::ready)
                return std::nullopt;
            return vdrsuite::mediatools::resolveConfiguredRecordingPath(
                root->second, found.recording);
        };

    // M2.2: local-only Media Check. Explicit backend root required.
    mediaCheckRuntime_ = std::make_unique<DaemonMediaCheckRuntime>(
        config_.mediaCheckVideoRoots(), resolveMediaRecording,
        [this](const std::string& backend)
        {
            if (!backendRegistryService_ || !vdrSnapshotReadService_)
                return false;
            const auto selected = backendRegistryService_->getBackend(backend);
            return selected && selected->enabled && selected->online &&
                vdrSnapshotReadService_->hasSnapshotForBackend(backend);
        },
        database_, [this] { recordingCompletionWakeup_.notify(); });
    if (!mediaCheckRuntime_->ensurePersistence()) {
        std::cerr << "failed to initialize Media Check report persistence"
                  << std::endl;
        return false;
    }
    MediaCheckApiRuntime::instance().registerHandlers(
        [this](const std::string& actor, const std::string& backend,
               const std::string& recording, const std::string& mode)
        {
            return mediaCheckRuntime_->start(actor, backend, recording, mode);
        },
        [this](const std::string& actor, const std::string& backend,
               const std::string& checkId)
        {
            return mediaCheckRuntime_->status(actor, backend, checkId);
        },
        [this](const std::string& backend)
        {
            return mediaCheckRuntime_->capability(backend);
        });

    // HEVC plan uses the same current cache/identity and configured root.
    // Stage/Publish admission, fencing and source readback remain unchanged.
    mediaShrinkPlanRuntime_ = std::make_unique<DaemonMediaShrinkPlanRuntime>(
        config_.mediaCheckVideoRoots(), resolveMediaRecording,
        [this](const std::string& backend)
        {
            if (!backendRegistryService_ || !vdrSnapshotReadService_)
                return false;
            const auto selected = backendRegistryService_->getBackend(backend);
            return selected && selected->enabled && selected->online &&
                vdrSnapshotReadService_->hasSnapshotForBackend(backend);
        },
        mediaShrinkReviewRepository_.get());
    MediaShrinkPlanApiRuntime::instance().registerHandlers(
        [this](const std::string& actor, const std::string& backend,
               const std::string& recording)
        {
            std::uint64_t generation = 0;
            std::string reason;
            const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            // Do not advertise stage readiness without a publish path
            // on the same live backend generation.
            const bool stageEnabled = mediaShrinkOperationFence_ &&
                mediaShrinkOperationFence_->effectiveCapability(
                    actor, backend,
                    vdrsuite::mediatools::kMediaShrinkStageCommandType,
                    now, generation, reason);
            std::uint64_t publishGeneration = 0;
            const bool enabled = stageEnabled &&
                mediaShrinkOperationFence_->effectiveCapability(
                    actor, backend,
                    vdrsuite::mediatools::kMediaShrinkPublishCommandType,
                    now, publishGeneration, reason) &&
                generation == publishGeneration;
            return mediaShrinkPlanRuntime_->plan(
                actor, backend, recording, enabled);
        },
        [this](const std::string& actor, const std::string& backend)
        {
            std::uint64_t generation = 0;
            std::string reason;
            const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            // Do not advertise stage readiness without a publish path
            // on the same live backend generation.
            const bool stageEnabled = mediaShrinkOperationFence_ &&
                mediaShrinkOperationFence_->effectiveCapability(
                    actor, backend,
                    vdrsuite::mediatools::kMediaShrinkStageCommandType,
                    now, generation, reason);
            std::uint64_t publishGeneration = 0;
            const bool enabled = stageEnabled &&
                mediaShrinkOperationFence_->effectiveCapability(
                    actor, backend,
                    vdrsuite::mediatools::kMediaShrinkPublishCommandType,
                    now, publishGeneration, reason) &&
                generation == publishGeneration;
            return mediaShrinkPlanRuntime_->capability(backend, enabled);
        },
        [this](const std::string& actor, const std::string& backend,
               const std::string& review,
               MediaShrinkPlanApiRuntime::DeferredReviewBody* deferredReview)
        {
            std::uint64_t generation = 0;
            std::string reason;
            const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            const bool enabled = mediaShrinkOperationFence_ &&
                mediaShrinkOperationFence_->effectiveCapability(
                    actor, backend,
                    vdrsuite::mediatools::kMediaShrinkPublishCommandType,
                    now, generation, reason);
            return mediaShrinkPlanRuntime_->reviewStatus(
                actor, backend, review, enabled, deferredReview);
        },
        [this](const std::string& actor, const std::string& backend,
               const std::string& operationId)
        {
            if (!mutationOperationReadService_)
                return MediaShrinkPlanApiRuntime::problem(
                    503, "HEVC operation readback unavailable.");
            auto found = mutationOperationReadService_->findForActor(
                operationId, actor);
            if (found.status ==
                    vdrsuite::operations::MutationOperationReadStatus::invalid ||
                found.status ==
                    vdrsuite::operations::MutationOperationReadStatus::notFound)
                return MediaShrinkPlanApiRuntime::problem(
                    404, "Resource not found.");
            if (!found.ok())
                return MediaShrinkPlanApiRuntime::problem(
                    503, "HEVC operation readback unavailable.");
            // This is an actor-owned, read-only HTTP status GET. Do not
            // synchronously inspect large MPEG-TS files here: ffprobe may
            // take minutes and previously blocked navigation/SSE reconnect.
            // The autonomous Core recovery worker verifies the ORIGINAL
            // private Stage exactly once per attempt, publishes a confirmed
            // transition over SSE, and never repeats FFmpeg encoding.
            if (found.operation.backendId == backend &&
                found.operation.actionFamily == "media.shrink.publish" &&
                found.operation.state ==
                    vdrsuite::operations::MutationOperationState::outcomeUnknown)
                recordingCacheRefreshQueue_.request(backend);
            const auto& op = found.operation;
            // If Core crashed between a verified Publish transition and
            // the Review update, finish that same review without re-publishing.
            if (op.backendId == backend &&
                op.actionFamily == "media.shrink.publish" &&
                op.state ==
                    vdrsuite::operations::MutationOperationState::succeeded &&
                mediaShrinkReviewRepository_) {
                const auto review = mediaShrinkReviewRepository_->find(
                    actor, backend, op.resourceId);
                if (review.ok() && review.review.state == "publishing" &&
                    review.review.revision == 2 &&
                    review.review.publishOperationId == op.operationId)
                    (void)mediaShrinkReviewRepository_->completePublication(
                        actor, backend, op.resourceId, 2);
            }
            const bool stage = op.actionFamily == "media.shrink.stage" &&
                op.resourceType == "Recording" &&
                vdrsuite::mediatools::shrinkOpaqueId(op.resourceId, "rec_");
            const bool publish = op.actionFamily == "media.shrink.publish" &&
                op.resourceType == "MediaShrinkReview" &&
                vdrsuite::mediatools::shrinkOpaqueId(op.resourceId, "shk_");
            if (op.backendId != backend || (!stage && !publish))
                return MediaShrinkPlanApiRuntime::problem(
                    404, "Resource not found.");
            std::string body = "{\"operationId\":\"" + op.operationId +
                "\",\"backendId\":\"" + backend +
                "\",\"action\":\"" + (stage ? "stage" : "publish") +
                "\",\"state\":\"" +
                vdrsuite::operations::mutationOperationStateName(op.state) +
                "\",\"resultReconciled\":" +
                (op.state == vdrsuite::operations::MutationOperationState::succeeded
                    ? "true" : "false");
            if (stage && op.state ==
                    vdrsuite::operations::MutationOperationState::outcomeUnknown &&
                vdrsuite::addons::mediaShrinkRecoveryClosed(op.resultReference))
                body += ",\"recoveryClosed\":true";
            if (op.state == vdrsuite::operations::MutationOperationState::succeeded) {
                const char* prefix = stage ? "shk_" : "rec_";
                if (!vdrsuite::mediatools::shrinkOpaqueId(
                        op.resultReference, prefix))
                    return MediaShrinkPlanApiRuntime::problem(
                        503, "HEVC reconciliation evidence invalid.");
                body += stage ? ",\"reviewId\":\"" : ",\"publishedRecordingId\":\"";
                body += op.resultReference + "\"";
            }
            // The actor may inspect their own durable Agent outcome, but
            // never an arbitrary worker diagnostic, command payload or path.
            // Only the exact operation-bound, fixed-vocabulary code is safe.
            if ((op.state ==
                    vdrsuite::operations::MutationOperationState::failedVerified ||
                 op.state ==
                    vdrsuite::operations::MutationOperationState::outcomeUnknown) &&
                backendAgentCommandRepository_) {
                const auto assignment =
                    backendAgentCommandRepository_->findAssignmentForOperation(
                        backend, op.operationId,
                        stage ? vdrsuite::mediatools::kMediaShrinkStageCommandType
                              : vdrsuite::mediatools::kMediaShrinkPublishCommandType);
                if (assignment &&
                    op.resultReference ==
                        "agent.media.shrink:" + assignment->commandId) {
                    const auto result =
                        backendAgentCommandRepository_->resultForCommand(
                            assignment->commandId);
                    constexpr const char* prefix = "media_shrink_failure:";
                    if (result && result->boundedDiagnostics.rfind(prefix, 0) == 0) {
                        const std::string code = result->boundedDiagnostics.substr(
                            std::char_traits<char>::length(prefix));
                        const bool known =
                            code == "ffmpeg_failed" ||
                            code == "ffmpeg_timeout" ||
                            code == "no_size_savings" ||
                            code == "size_limit" ||
                            code == "codec_verification_failed" ||
                            code == "hevc_profile_invalid" ||
                            code == "duration_mismatch" ||
                            code == "vdr_index_or_external_failed" ||
                            code == "media_probe_failed" ||
                            code == "source_changed" ||
                            code == "staging_io_failed" ||
                            code == "stage_claim_conflict" ||
                            code == "publish_claim_conflict" ||
                            code == "unclassified_failure" ||
                            code == "unexpected_exception";
                        if (known) body += ",\"failureCode\":\"" + code + "\"";
                    }
                }
            }
            return MediaShrinkPlanApiRuntime::json(200, body + "}");
        });

    // A reopened recording must discover its EXISTING candidate in SQLite,
    // even on a different browser where sessionStorage has no operation ID.
    // This is only an actor-owned, backend-scoped read of the existing journal.
    MediaShrinkPlanApiRuntime::instance().registerRecordingStatusHandler(
        [this](const std::string& actor, const std::string& backend,
               const std::string& recordingId) -> ApiResponse
        {
            using namespace vdrsuite::operations;
            if (!mutationOperationRepository_ || !mediaShrinkReviewRepository_)
                return MediaShrinkPlanApiRuntime::problem(
                    503, "HEVC recording readback unavailable.");
            const auto found =
                mutationOperationRepository_->listRecentForActorBackendActionFamily(
                    actor, backend, "media.shrink.stage", 128U);
            if (!found.ok())
                return MediaShrinkPlanApiRuntime::problem(
                    503, "HEVC recording readback unavailable.");
            const MutationOperation* unfinished = nullptr;
            for (const auto& op : found.operations) {
                if (op.resourceType != "Recording" ||
                    op.resourceId != recordingId ||
                    op.backendId != backend || op.actorId != actor)
                    continue;
                // Acknowledged recovery is history, not an active recording job.
                if (op.state == MutationOperationState::outcomeUnknown &&
                    vdrsuite::addons::mediaShrinkRecoveryClosed(op.resultReference))
                    continue;
                if (!unfinished) unfinished = &op;
                if (op.state != MutationOperationState::succeeded ||
                    !vdrsuite::mediatools::shrinkOpaqueId(
                        op.resultReference, "shk_"))
                    continue;
                const auto review = mediaShrinkReviewRepository_->find(
                    actor, backend, op.resultReference);
                if (!review.ok() || review.review.recordingId != recordingId ||
                    review.review.stageOperationId != op.operationId)
                    continue;
                const std::string state =
                    review.review.state == "staged" ? "ready" :
                    review.review.state == "publishing" ? "publishing" :
                    review.review.state == "published" ? "published" : "";
                if (state.empty()) continue;
                const auto stagePayload =
                    mutationOperationRepository_->findPayloadByOperationId(
                        op.operationId);
                vdrsuite::mediatools::MediaShrinkAgentSelection stageSelection;
                const bool automatic = stagePayload.ok() &&
                    stagePayload.payload.payloadType ==
                        vdrsuite::mediatools::kMediaShrinkStageCommandType &&
                    vdrsuite::mediatools::parseMediaShrinkAgentSelection(
                        stagePayload.payload.payloadType,
                        stagePayload.payload.payload, stageSelection) &&
                    stageSelection.autoPublish;
                std::string body = "{\"recordingId\":\"" + recordingId +
                    "\",\"state\":\"" + state +
                    "\",\"operationId\":\"" + op.operationId +
                    "\",\"reviewId\":\"" + op.resultReference + "\"";
                if (automatic) body += ",\"autoPublish\":true";
                if (state == "publishing" &&
                    vdrsuite::mediatools::shrinkOpaqueId(
                        review.review.publishOperationId, "op_"))
                    body += ",\"publishOperationId\":\"" +
                        review.review.publishOperationId + "\"";
                if (state == "published" &&
                    vdrsuite::mediatools::shrinkOpaqueId(
                        review.review.publishedRecordingId, "rec_"))
                    body += ",\"publishedRecordingId\":\"" +
                        review.review.publishedRecordingId + "\"";
                return MediaShrinkPlanApiRuntime::json(200, body + "}");
            }
            if (unfinished)
                return MediaShrinkPlanApiRuntime::json(200,
                    "{\"recordingId\":\"" + recordingId +
                    "\",\"state\":\"processing\",\"operationId\":\"" +
                    unfinished->operationId + "\"}");
            return MediaShrinkPlanApiRuntime::json(200,
                "{\"recordingId\":\"" + recordingId +
                "\",\"state\":\"none\"}");
        });

    // Core-owned HEVC mutation entrypoint. No caller-controlled path,
    // subprocess or direct write is admitted through public API parsing.
    // Absent reviewed grants, activation or Agent capability, this is 403/503
    // and nothing is reserved or dispatched.
    auto submitMediaShrink = [this](
        const std::string& actor, const std::string& backend,
        const std::string& resourceId, const std::string& encoder,
        unsigned maxHeight, bool nightMode, bool autoPublish,
        std::uint64_t revision, const std::string& key,
        bool publish) -> ApiResponse
    {
        using namespace vdrsuite::addons;
        if (!mutationOperationRepository_ || !mediaShrinkReviewRepository_ ||
            !mediaShrinkOperationFence_ || !mediaShrinkPlanRuntime_ ||
            !backendAgentRepository_ || !backendAgentCommandRepository_)
            return MediaShrinkPlanApiRuntime::problem(
                503, "HEVC mutation authority unavailable.");
        const auto now = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        DaemonMediaShrinkAdmissionAuthority authority(
            *mediaShrinkPlanRuntime_, *mediaShrinkOperationFence_,
            *mediaShrinkReviewRepository_);
        MediaShrinkOperationAdmissionService service(
            *mutationOperationRepository_, *mediaShrinkReviewRepository_,
            authority);
        MediaShrinkAdmissionResult outcome;
        if (publish) {
            MediaShrinkPublishAdmission request;
            request.actorId = actor;
            request.backendId = backend;
            request.reviewId = resourceId;
            request.expectedRevision = revision;
            request.idempotencyKey = key;
            request.now = now;
            outcome = service.publish(request);
        } else {
            const auto fingerprint =
                mediaShrinkPlanRuntime_->trustedSourceFingerprint(
                    backend, resourceId);
            if (!fingerprint)
                return MediaShrinkPlanApiRuntime::problem(
                    409, "Recording source is unavailable or changed.");
            MediaShrinkStageAdmission request;
            request.actorId = actor;
            request.backendId = backend;
            request.recordingId = resourceId;
            request.sourceFingerprint = *fingerprint;
            request.idempotencyKey = key;
            request.encoder = encoder;
            request.maxHeight = maxHeight;
            request.nightMode = nightMode;
            request.autoPublish = autoPublish;
            request.now = now;
            outcome = service.stage(request);
        }
        switch (outcome.status) {
        case MediaShrinkAdmissionStatus::invalid:
            return MediaShrinkPlanApiRuntime::problem(
                422, "Invalid HEVC mutation request.");
        case MediaShrinkAdmissionStatus::forbidden:
            return MediaShrinkPlanApiRuntime::problem(
                403, "HEVC mutation permission denied.");
        case MediaShrinkAdmissionStatus::idempotencyConflict:
        case MediaShrinkAdmissionStatus::reviewConflict:
            return MediaShrinkPlanApiRuntime::problem(
                409, "HEVC operation or review revision conflict.");
        case MediaShrinkAdmissionStatus::unavailable:
            return MediaShrinkPlanApiRuntime::problem(
                503, "HEVC operation repository unavailable.");
        case MediaShrinkAdmissionStatus::accepted:
        case MediaShrinkAdmissionStatus::replayed:
            break;
        }
        auto durable = outcome.operation;
        using State = vdrsuite::operations::MutationOperationState;
        if (durable.state == State::accepted ||
            durable.state == State::dispatching)
        {
            RequestSecurityContext system;
            system.authenticationState = AuthenticationState::Authenticated;
            system.actor = {"media_shrink_admission", ActorType::System,
                            "HEVC admission", true};
            vdrsuite::agent::BackendAgentMediaShrinkAssignmentService assigner(
                *mutationOperationRepository_, *backendAgentCommandRepository_,
                *backendAgentRepository_, *mediaShrinkOperationFence_);
            const auto dispatched = assigner.assign(
                system, durable.operationId, now);
            if (!dispatched.accepted)
                return MediaShrinkPlanApiRuntime::problem(
                    503, "HEVC Agent dispatch unavailable.");
            const auto current =
                mutationOperationRepository_->findById(durable.operationId);
            if (!current.ok())
                return MediaShrinkPlanApiRuntime::problem(
                    503, "HEVC operation readback unavailable.");
            durable = current.operation;
        }
        return MediaShrinkPlanApiRuntime::json(202,
            "{\"operationId\":\"" + durable.operationId +
            "\",\"backendId\":\"" + durable.backendId +
            "\",\"state\":\"" +
            vdrsuite::operations::mutationOperationStateName(durable.state) +
            "\",\"replayed\":" +
            (outcome.status == MediaShrinkAdmissionStatus::replayed
                ? "true" : "false") +
            ",\"originalPreserved\":true}");
    };
    MediaShrinkPlanApiRuntime::instance().registerMutationHandlers(
        [submitMediaShrink](
            const std::string& actor, const std::string& backend,
            const std::string& recording, const std::string& encoder,
            unsigned height, bool nightMode, bool autoPublish,
            const std::string& key)
        {
            return submitMediaShrink(actor, backend, recording, encoder,
                                     height, nightMode, autoPublish, 0, key, false);
        },
        [submitMediaShrink](
            const std::string& actor, const std::string& backend,
            const std::string& review, std::uint64_t revision,
            const std::string& key)
        {
            return submitMediaShrink(actor, backend, review, "",
                                     0, false, false, revision, key, true);
        });

    // Grant eligibility uses live Agent capabilities but does not require
    // the actor grant being created. The execution fence checks that grant.
    auto addonGrantEligibility = [this](
        const std::string& permission, const std::string& backendId) -> bool
    {
        if ((permission != "addons.media.import" &&
             permission != "addons.media.shrink") ||
            backendId.empty() || backendId == "*" ||
            !backendRegistryService_ || !backendAccessPolicy_ ||
            !backendAgentRepository_ || !backendAgentCommandRepository_)
            return false;
        const auto access = backendAccessPolicy_->canWriteToBackend(
            *backendRegistryService_, backendId);
        if (!access.backendFound || !access.allowed || access.readOnly)
            return false;
        const auto agent = backendAgentRepository_->findAgentForBackend(backendId);
        const auto now = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        if (!agent || agent->backendId != backendId || agent->revoked ||
            agent->incompatible || agent->agentId.empty() ||
            agent->agentInstanceId.empty() || agent->backendGeneration == 0 ||
            agent->leaseExpiresAt < now)
            return false;
        const auto has = [&](const std::string& type) {
            return backendAgentCommandRepository_->hasCapability(
                backendId, agent->agentId, agent->agentInstanceId,
                agent->backendGeneration, type);
        };
        if (permission == "addons.media.import")
            return has("addon.media.import");
        return has(vdrsuite::mediatools::kMediaShrinkStageCommandType) &&
               has(vdrsuite::mediatools::kMediaShrinkPublishCommandType);
    };
    // The ONLY writable activation path: authenticated browser administrator
    // -> SecurityHttpGate/CSRF -> trusted Core live callback -> audited CAS.
    // No user-supplied RuntimeEvidence and no automatic installation/exec.
    // Descriptive local UI payload observation, not a new permission or Agent gate.
    const auto imagePayloadAvailable = []() {
        std::vector<std::filesystem::path> roots{
            "web/frontend", "/usr/share/vdr-suite/web/frontend",
            "/usr/local/share/vdr-suite/web/frontend"};
        if (const char* root = std::getenv("VDR_SUITE_FRONTEND_ROOT"))
            roots.emplace_back(root);
        for (const auto& root : roots) {
            std::error_code error;
            if (std::filesystem::is_regular_file(root / "modules/image-gallery.js", error))
                return true;
        }
        return false;
    };
    // As with the other local add-ons, metadata scaffolds alone do not
    // install a usable provider. Initialize only when the optional payload
    // is actually available; base installations get no IPTV schema writes.
    const auto iptvPayloadAvailable = []() {
        std::vector<std::filesystem::path> roots{
            "web/frontend", "/usr/share/vdr-suite/web/frontend",
            "/usr/local/share/vdr-suite/web/frontend"};
        if (const char* root = std::getenv("VDR_SUITE_FRONTEND_ROOT"))
            roots.emplace_back(root);
        for (const auto& root : roots) {
            std::error_code error;
            if (std::filesystem::is_regular_file(root / "modules/iptv.js", error))
                return true;
        }
        return false;
    };
    if (iptvPayloadAvailable() && !database_.filename().empty()) {
        const auto secrets = std::filesystem::path(database_.filename()).parent_path() / "secrets";
        // Reuse the pre-existing protected state directory. Create only
        // the optional leaf, with no change to any existing access mode.
        const int parent = ::open(secrets.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        struct stat st{};
        const bool privateParent = parent >= 0 && ::fstat(parent, &st) == 0 &&
            S_ISDIR(st.st_mode) && st.st_uid == ::geteuid() && (st.st_mode & 07777) == 0700;
        const bool prepared = privateParent &&
            (::mkdirat(parent, "iptv", 0700) == 0 || errno == EEXIST) &&
            ::fsync(parent) == 0;
        if (parent >= 0) ::close(parent);
        if (prepared) {
            iptvCatalogRepository_ =
                std::make_unique<vdrsuite::iptv::IptvCatalogRepository>(database_);
            iptvSourceRuntime_ = std::make_unique<vdrsuite::iptv::M3uSourceRuntime>(
                *iptvCatalogRepository_, (secrets / "iptv").string());
            if (!iptvSourceRuntime_->initialize()) {
                iptvSourceRuntime_.reset();
                iptvCatalogRepository_.reset();
            }
        }
        // Optional channel catalog: nothing is requested until the user
        // enables it in the settings.
        if (iptvSourceRuntime_)
        {
            iptvSourceRuntime_->setCatalog(vdrsuite::iptv::makeIptvCatalogSuggestions(
                (secrets / "iptv").string()));
            // Downloaded logos are private state, never a public static root.
            iptvSourceRuntime_->setLogos(vdrsuite::iptv::makeIptvCatalogLogos(
                (secrets / "iptv").string()));
        }
        if (!iptvSourceRuntime_)
            std::cerr << "IPTV private state unavailable" << std::endl;
    }
    auto addonActivationMutation = [this, imagePayloadAvailable, iptvPayloadAvailable](
        const RequestSecurityContext& actor, const std::string& body,
        const std::string& moduleId)
        -> ApiResponse
    {
        const auto problem = [](int status, const char* code) {
            ApiResponse response;
            response.statusCode = status;
            response.contentType = "application/json";
            response.body = std::string("{\"error\":\"") + code + "\"}";
            return response;
        };
        using namespace vdrsuite::addons;
        ActivationHttpMutation parsed;
        if (!parseActivationHttpMutation(body, parsed))
            return problem(422, "invalid_activation_request");
        if (!mediaImportActivationIntents_ ||
            !backendAgentAccountabilityRepository_ ||
            (moduleId == "rectools" && (!backendAgentRepository_ || !backendAgentCommandRepository_)) ||
            !backendRegistryService_ || !backendAccessPolicy_)
            return problem(503, "activation_unavailable");
        // Only an authenticated administrator may save desired state.
        // A transient Agent lease, capability or catalog observation must not
        // block the administrator's enable/disable preference. Executing an
        // actual import still requires independent live-provider validation.
        AddonAdministrationService service(
            *mediaImportActivationIntents_, *backendAgentAccountabilityRepository_,
            [this, iptvPayloadAvailable](const std::string& moduleId, const std::string& backendId)
              -> std::optional<AddonAdministrationService::TrustedActivationSnapshot>
            {
                if (moduleId != "rectools" && moduleId != "image" && moduleId != "music" && moduleId != "weather" && moduleId != "iptv") return std::nullopt;
                const auto access = backendAccessPolicy_->canWriteToBackend(
                    *backendRegistryService_, backendId);
                if (!access.backendFound || !access.allowed || access.readOnly)
                    return std::nullopt;
                RuntimeEvidence evidence;
                if (moduleId == "iptv") {
                    if (backendId != config_.suiteBridge().backendId ||
                        !iptvSourceRuntime_ || !iptvPayloadAvailable()) return std::nullopt;
                    return AddonAdministrationService::TrustedActivationSnapshot{access,evidence};
                }
                if (moduleId == "weather") {
                    for (const auto& context:backendRuntimeContexts_) {
                        if(context&&context->backendId==backendId&&context->weatherRuntime)
                            return AddonAdministrationService::TrustedActivationSnapshot{access,evidence};
                    }
                    return std::nullopt;
                }
                if (moduleId == "music") {
                    for (const auto& context : backendRuntimeContexts_) {
                        if (context && context->backendId == backendId && context->musicRuntime)
                            return AddonAdministrationService::TrustedActivationSnapshot{access, evidence};
                    }
                    return std::nullopt;
                }
                if (moduleId == "image") {
                    if (backendId != config_.suiteBridge().backendId) return std::nullopt;
                    return AddonAdministrationService::TrustedActivationSnapshot{access, evidence};
                }
                const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count();
                const auto agent = backendAgentRepository_->findAgentForBackend(
                    backendId);
                // When proof is actually current, retain the reviewed handler
                // pin. Otherwise save a non-executable administrator intent.
                // Never synthesize installed/healthy facts for an offline Agent.
                if (agent && !agent->revoked && !agent->incompatible &&
                    agent->leaseExpiresAt >= now &&
                    backendAgentCommandRepository_->hasCapability(
                        backendId, agent->agentId, agent->agentInstanceId,
                        agent->backendGeneration, "addon.media.import")) {
                    const std::string trustedSha =
                        trustedMediaToolsHandlerDigest(backendId, now);
                    if (!trustedSha.empty()) {
                        evidence.moduleId = moduleId;
                        evidence.packageName = "vdr-suite-addon-media-tools";
                        evidence.backendId = backendId;
                        evidence.agentId = agent->agentId;
                        evidence.agentInstanceId = agent->agentInstanceId;
                        evidence.backendGeneration = agent->backendGeneration;
                        evidence.approvedHandlerSha256 = trustedSha;
                        evidence.installed = true;
                        evidence.manifestValid = true;
                        evidence.packageTrusted = true;
                        evidence.versionCompatible = true;
                        evidence.handlerRegistered = true;
                        evidence.handlerHealthy = true;
                    }
                }
                return AddonAdministrationService::TrustedActivationSnapshot{
                    access, evidence};
            });
        std::array<unsigned char, 16> entropy{};
        if (RAND_bytes(entropy.data(), static_cast<int>(entropy.size())) != 1)
            return problem(503, "audit_id_unavailable");
        std::ostringstream auditId;
        auditId << "addon-intent-";
        for (const unsigned char b : entropy)
            auditId << std::hex << std::setw(2) << std::setfill('0')
                    << static_cast<unsigned>(b);
        const std::time_t clockNow = std::time(nullptr);
        std::tm utc{};
        if (clockNow <= 0 || !gmtime_r(&clockNow, &utc))
            return problem(503, "audit_clock_unavailable");
        char stamp[32]{};
        if (std::strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%SZ", &utc) != 20)
            return problem(503, "audit_clock_unavailable");
        const auto result = service.setDesiredState(
            actor, {moduleId, parsed.backendId, parsed.enabled,
                    parsed.expectedRevision}, {}, {},
            {auditId.str(), stamp});
        int code = 503;
        switch (result.status) {
            case IntentStatus::ok: code = 200; break;
            case IntentStatus::invalid: code = 422; break;
            case IntentStatus::forbidden: code = 403; break;
            case IntentStatus::ineligible: code = 409; break;
            case IntentStatus::revisionConflict: code = 409; break;
            case IntentStatus::unavailable: code = 503; break;
        }
        if (code == 200 && moduleId == "music")
            recordingCompletionWakeup_.notifyPending(musicEventRefreshHint_);
        if (code == 200 && moduleId == "weather")
            notifyWeatherChanged(parsed.backendId);
        if (code == 200 && moduleId == "iptv") {
            if(!result.intent.desiredEnabled&&mediaByteSessionRuntime_)
                mediaByteSessionRuntime_->revokeBackend(parsed.backendId,"iptv-vod","iptv_disabled");
            recordingCompletionWakeup_.notifyPending(iptvCatalogChangedHint_);
        }
        if (code != 200) return problem(code,
            result.status == IntentStatus::revisionConflict
                ? "revision_conflict" : (result.status == IntentStatus::ineligible
                    ? "provider_not_eligible" : "activation_denied"));
        ApiResponse response;
        response.statusCode = 200;
        response.contentType = "application/json";
        response.body = std::string("{\"moduleId\":\"") + moduleId + "\",\"backendId\":\"" +
            parsed.backendId + "\",\"desiredEnabled\":" +
            (result.intent.desiredEnabled ? "true" : "false") +
            ",\"revision\":" + std::to_string(result.intent.revision) +
            (moduleId == "image" || moduleId == "music" || moduleId == "weather" || moduleId == "iptv" ? std::string(",\"installationState\":\"") +
                ((moduleId == "iptv" ? iptvPayloadAvailable() : moduleId == "weather" ? weatherPayloadAvailable() : moduleId == "music" ? musicPayloadAvailable() : imagePayloadAvailable()) ? "present" : "absent") + "\"" : "") + "}";
        return response;
    };
    auto addonActivationLookup = [this, imagePayloadAvailable, iptvPayloadAvailable](
        const RequestSecurityContext& actor, const std::string& requestPath,
        const std::string& moduleId)
        -> ApiResponse
    {
        ApiResponse response;
        response.contentType = "application/json";
        std::string backendId;
        if (!vdrsuite::addons::parseActivationHttpBackendQuery(
                requestPath, backendId, moduleId))
        {
            response.statusCode = 422;
            response.body = "{\"error\":\"invalid_backend_id\"}";
            return response;
        }
        if (!mediaImportActivationIntents_)
        {
            response.statusCode = 503;
            response.body = "{\"error\":\"activation_unavailable\"}";
            return response;
        }
        const auto current = mediaImportActivationIntents_->read(
            actor, moduleId, backendId);
        if (current.status != vdrsuite::addons::IntentStatus::ok)
        {
            response.statusCode =
                current.status == vdrsuite::addons::IntentStatus::forbidden
                    ? 403 : 503;
            response.body = "{\"error\":\"activation_read_unavailable\"}";
            return response;
        }
        response.statusCode = 200;
        if (moduleId == "image" || moduleId == "music" || moduleId == "weather" || moduleId == "iptv") {
            response.body = std::string("{\"moduleId\":\"") + moduleId + "\",\"backendId\":\"" + backendId +
                "\",\"desiredEnabled\":" + (current.intent.desiredEnabled ? "true" : "false") +
                ",\"revision\":" + std::to_string(current.intent.revision) +
                ",\"installationState\":\"" + ((moduleId == "iptv" ? iptvPayloadAvailable() : moduleId == "weather" ? weatherPayloadAvailable() : moduleId == "music" ? musicPayloadAvailable() : imagePayloadAvailable()) ? "present" : "absent") + "\"}";
            return response;
        }
        // Explicit administrative installation plus independent Core approval
        // and current verified Agent/handler enable revision zero by default.
        // A later explicit disable wins; no local file alone permits use.
        bool installedByAdministrator = false;
        bool providerVerified = false;
        bool agentReady = false;
        std::string agentReadinessReason = "runtime_unavailable";
        bool activationBoundToProvider = false;
        if (backendAgentRepository_ && backendAgentCommandRepository_ &&
            backendAccessPolicy_ && backendRegistryService_)
        {
            const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            // This is verified runtime-provider evidence, NOT dpkg ownership.
            // Absence of that evidence must never be called "not installed".
            const std::string handlerSha =
                trustedMediaToolsHandlerDigest(backendId, now);
            providerVerified = !handlerSha.empty();
            const auto agent = backendAgentRepository_->findAgentForBackend(
                backendId);
            const auto backend = backendAccessPolicy_->canWriteToBackend(
                *backendRegistryService_, backendId);
            // Explain the existing readiness predicates; this does not change
            // any capability, activation, or backend access decision.
            if (!agent) agentReadinessReason = "agent_missing";
            else if (agent->revoked) agentReadinessReason = "agent_revoked";
            else if (agent->incompatible) agentReadinessReason = "agent_incompatible";
            else if (agent->leaseExpiresAt < now) agentReadinessReason = "agent_lease_expired";
            else if (!backend.backendFound) agentReadinessReason = "backend_missing";
            else if (!backend.allowed || backend.readOnly)
                agentReadinessReason = "backend_not_writable";
            else if (!backendAgentCommandRepository_->hasCapability(
                    backendId, agent->agentId, agent->agentInstanceId,
                    agent->backendGeneration, "addon.media.import"))
                agentReadinessReason = "import_capability_missing";
            else agentReadinessReason = "ready";
            agentReady = agentReadinessReason == "ready";
            if (agentReady && providerVerified)
            {
                // Desired-enable can outlive its pinned Agent/handler.
                activationBoundToProvider =
                    vdrsuite::addons::mediaToolsActivationPermits(
                        current.intent, agent->agentId, agent->agentInstanceId,
                        agent->backendGeneration, handlerSha);
                installedByAdministrator = current.intent.revision == 0 &&
                    activationBoundToProvider;
            }
        }
        const bool enabled = current.intent.desiredEnabled ||
            installedByAdministrator;
        // Package payload observation is separate from Agent trust. A lost
        // lease or an unapproved handler must never imply "not installed".
        std::string payloadState =
            vdrsuite::mediatools::local_source_admin::localPayloadState(backendId);
        if (providerVerified && payloadState == "absent")
            payloadState = "unknown";
        response.body = std::string("{\"moduleId\":\"rectools\",\"backendId\":\"") +
            backendId + "\",\"desiredEnabled\":" +
            (enabled ? "true" : "false") +
            ",\"revision\":" + std::to_string(current.intent.revision) +
            ",\"activatedByInstall\":" +
            (installedByAdministrator ? "true" : "false") +
            ",\"providerVerified\":" +
            (providerVerified ? "true" : "false") +
            ",\"installationState\":\"" + payloadState + "\"" +
            ",\"agentReady\":" + (agentReady ? "true" : "false") +
            ",\"agentReadinessReason\":\"" + agentReadinessReason + "\"" +
            ",\"activationBoundToProvider\":" +
            (activationBoundToProvider ? "true" : "false") + "}";
        return response;
    };
    // Local admin source configuration uses the same authenticated
    // Browser-Session role.admin/CSRF gate as addon activation. The existing
    // Agent periodically rereads its root-owned inventory; no restart.
    // Reuse the existing, backend-scoped recording-root authority (explicit
    // config or SuiteBridge VPATH discovery), not a guessed distro path.
    const auto trustedLocalMediaVideoRoot = [this]() -> std::string {
        std::string local;
        if (!vdrsuite::mediatools::local_source_admin::localBackend(local))
            return {};
        for (const auto& context : backendRuntimeContexts_) {
            if (context->backendId == local)
                return context->nativeRecordingInfoRoot;
        }
        return {};
    };
    auto addonSourceMutation = [trustedLocalMediaVideoRoot](
        const RequestSecurityContext&, const std::string& body) -> ApiResponse
    {
        return vdrsuite::mediatools::local_source_admin::save(
            body, trustedLocalMediaVideoRoot());
    };
    auto addonSourceLookup = [trustedLocalMediaVideoRoot](
        const RequestSecurityContext&, const std::string& uri) -> ApiResponse
    {
        return vdrsuite::mediatools::local_source_admin::read(
            uri, trustedLocalMediaVideoRoot());
    };
    auto browserHttpServer = std::make_unique<TestHttpServer>(
        *apiRouter_, deviceLiveEventHub_, std::move(addonGrantEligibility),
        [addonActivationMutation](const RequestSecurityContext& actor, const std::string& body) {
            return addonActivationMutation(actor, body, "rectools");
        },
        [addonActivationLookup](const RequestSecurityContext& actor, const std::string& uri) {
            return addonActivationLookup(actor, uri, "rectools");
        },
        std::move(addonSourceMutation), std::move(addonSourceLookup));
    browserHttpServer->setImageGalleryActivation(
        [addonActivationMutation](const RequestSecurityContext& actor, const std::string& body) {
            return addonActivationMutation(actor, body, "image");
        },
        [addonActivationLookup](const RequestSecurityContext& actor, const std::string& uri) {
            return addonActivationLookup(actor, uri, "image");
        });
    browserHttpServer->setMusicActivation(
        [addonActivationMutation](const RequestSecurityContext& actor, const std::string& body) {
            return addonActivationMutation(actor, body, "music");
        },
        [addonActivationLookup](const RequestSecurityContext& actor, const std::string& uri) {
            return addonActivationLookup(actor, uri, "music");
        });
    // The local picture provider is independent of VDR or Agent availability.
    // Store configuration next to the daemon's existing state database.
    const auto imageBackend = config_.suiteBridge().backendId;
    std::vector<vdrsuite::imagegallery::Source> imageDefaults;
    std::ifstream distro("/etc/os-release");
    std::string distroLine;
    while (std::getline(distro, distroLine)) {
        if (distroLine == "ID=ubuntu" || distroLine == "ID=\"ubuntu\"") {
            imageDefaults.push_back(vdrsuite::imagegallery::yavdrDefaultSource());
            break;
        }
    }
    auto imagePreviews = std::make_shared<ArtworkPreviewCache>("/var/cache/vdr-suite/image-previews");
    auto imageApi = std::make_shared<vdrsuite::imagegallery::ImageGalleryApi>(
        imageBackend, vdrsuite::imagegallery::ImageGallerySourceSettings(
            std::filesystem::path(config_.databasePath()).parent_path() / "image-sources.tsv",
            std::move(imageDefaults)),
        [imagePreviews](const std::string& type, const std::string& bytes) {
            return imagePreviews->gallery(type, bytes);
        },
        [imagePreviews](const std::string& type, const std::string& bytes) {
            return imagePreviews->galleryFullscreen(type, bytes);
        });
    browserHttpServer->setImageGalleryApi(
        [imageApi](const RequestSecurityContext&, const std::string& body) {
            return imageApi->save(body);
        },
        [this, imageApi, imageBackend, imagePayloadAvailable](const RequestSecurityContext&, const std::string& uri) {
            if (!mediaImportActivationIntents_)
                return ApiResponse{503, "application/json", "{\"error\":\"activation_unavailable\"}", {}};
            const auto intent = mediaImportActivationIntents_->readForAdmission("image", imageBackend);
            if (intent.status != vdrsuite::addons::IntentStatus::ok)
                return ApiResponse{503, "application/json", "{\"error\":\"activation_unavailable\"}", {}};
            return imageApi->get(uri, intent.intent.desiredEnabled && imagePayloadAvailable());
        });
    browserHttpServer->setIptvActivation(
        [addonActivationMutation](const RequestSecurityContext& actor,const std::string& body) {
            return addonActivationMutation(actor,body,"iptv");
        },
        [addonActivationLookup](const RequestSecurityContext& actor,const std::string& uri) {
            return addonActivationLookup(actor,uri,"iptv");
        });
    const auto iptvAdmission = [this,iptvPayloadAvailable](
        const vdrsuite::iptv::BrowseRequest& q, bool& enabled,
        std::int64_t& revision, vdrsuite::iptv::IptvCatalogRepository*& repository)
        -> std::optional<ApiResponse> {
        using namespace vdrsuite::iptv;
        if (!backendRegistryService_ || !mediaImportActivationIntents_)
            return browse_detail::error(503,"activation_unavailable");
        const auto backend = backendRegistryService_->getBackend(q.backendId);
        if (!backend || !backend->enabled || q.backendId != config_.suiteBridge().backendId)
            return browse_detail::error(404,"iptv_backend_unavailable");
        const auto intent = mediaImportActivationIntents_->readForAdmission("iptv",q.backendId);
        if (intent.status != vdrsuite::addons::IntentStatus::ok)
            return browse_detail::error(503,"activation_unavailable");
        repository = iptvSourceRuntime_ && iptvPayloadAvailable() ? iptvCatalogRepository_.get() : nullptr;
        revision = intent.intent.revision;
        enabled = repository && intent.intent.desiredEnabled;
        return std::nullopt;
    };
    const auto guideActorAuthorized=[this](const std::string& actorId) {
        if(!backendAgentIdentityRepository_||!mediaImportGrantRepository_)return false;
        const auto identity=backendAgentIdentityRepository_->findActor(actorId);
        if(!identity||!identity->active||identity->revoked||identity->type!=ActorType::User)return false;
        const auto grants=mediaImportGrantRepository_->findActiveGrantsForActor(actorId);
        return grants.available&&std::any_of(grants.grants.begin(),grants.grants.end(),
            [](const PermissionGrant& g){return g.permission=="role.admin"&&g.backendId=="*";});
    };
    const auto authorizeRefresh=[this,guideActorAuthorized](const std::string& backend,const std::string& actorId,
        std::int64_t activationRevision)->std::uint64_t {
                auto lease=database_.acquireTransactionLease();
                if(!mediaImportActivationIntents_||!guideActorAuthorized(actorId))return 0;
                const auto current=mediaImportActivationIntents_->readForAdmission("iptv",backend);
                return current.status==vdrsuite::addons::IntentStatus::ok&&current.intent.desiredEnabled&&
                    current.intent.revision==activationRevision ?
                    BackendRuntimeGenerationRepository(database_).latestGeneration(backend) : 0;
    };
    if (iptvSourceRuntime_ && iptvCatalogRepository_ && mutationOperationRepository_) {
        const auto bridge=config_.suiteBridge();
        if(bridge.enabled&&(bridge.host=="127.0.0.1"||bridge.host=="localhost")) {
            if(const auto* localVdr=::getpwnam("vdr")) {
                iptvNativeRelay_=std::make_unique<vdrsuite::iptv::IptvNativeRelay>(
                    database_,*iptvCatalogRepository_,*iptvSourceRuntime_,bridge.backendId,localVdr->pw_uid,
                    [this,iptvPayloadAvailable,backend=bridge.backendId] {
                        if(!mediaImportActivationIntents_||!iptvPayloadAvailable())return false;
                        const auto intent=mediaImportActivationIntents_->readForAdmission("iptv",backend);
                        return intent.status==vdrsuite::addons::IntentStatus::ok&&intent.intent.desiredEnabled;
                    });
            }
        }
        iptvRefreshOperations_=std::make_unique<vdrsuite::iptv::IptvRefreshOperationRuntime>(
            database_,*mutationOperationRepository_,*iptvCatalogRepository_,*iptvSourceRuntime_,
            [hub=deviceLiveEventHub_](const std::string& operationId) {
                if(hub)hub->publishOperation(operationId);
            },[this] {recordingCompletionWakeup_.notifyPending(iptvCatalogChangedHint_);});
        // A separate execution lane, not a second operation journal or service.
        // Reuse the already protected IPTV state root and private VOD resolver.
        iptvVodAcquisition_=std::make_unique<vdrsuite::iptv::IptvVodAcquisitionRuntime>(
            database_,*mutationOperationRepository_,
            (std::filesystem::path(database_.filename()).parent_path()/"secrets"/"iptv").string(),
            [this](const std::string& backend,const vdrsuite::iptv::VodPlaybackIdentity& item,
                std::int64_t expectedRevision)->std::optional<std::string> {
                auto lease=database_.acquireTransactionLease();
                if(!iptvCatalogRepository_||!iptvSourceRuntime_)return {};
                const auto source=iptvCatalogRepository_->read(backend,item.sourceId);
                if(!source||source->revision!=expectedRevision)return {};
                const auto state=iptvCatalogRepository_->vodState(*source);
                if(!state||state->generation!=item.generation||state->revision!=source->revision||
                    !iptvCatalogRepository_->vodPlayable(*source,*state,item.type,item.id))return {};
                return iptvSourceRuntime_->resolveVod(*source,*state,item.type,item.id);
            },[hub=deviceLiveEventHub_](const std::string& operationId){
                if(hub)hub->publishOperation(operationId);
            });
        iptvRefreshOperations_->schedule(bridge.backendId,
            [authorizeRefresh,iptvPayloadAvailable,backend=bridge.backendId](const vdrsuite::iptv::PlaylistSchedule& p) {
                return iptvPayloadAvailable()?authorizeRefresh(backend,p.actor,p.activation):0;
            });
    }
    browserHttpServer->setIptvPlaybackMutation(
        [this,iptvAdmission](const RequestSecurityContext& actor,const std::string& body,
            const std::string& authorizedBackend,DeferredProviderRead* deferred,
            const std::function<bool()>& stillAuthorized)->ApiResponse {
            using namespace vdrsuite::iptv;
            if(!LiveMediaSessionRequestParser::requestsLiveChannel(body)) {
                const auto request=parseVodSessionRequest(body);
                if(!request)return browse_detail::error(400,"invalid_iptv_vod_request");
                if(request->backend!=authorizedBackend)return browse_detail::error(403,"backend_scope_denied");
                const auto actorId=actor.actor.actorId;
                auto& history=ContinueWatchingApiRuntime::instance();
                if(request->operation=="progress"||request->operation=="progress-stop"||request->operation=="stop"){
                    if(!mediaByteSessionRuntime_)return browse_detail::error(503,"vod_session_unavailable");
                    if(request->operation=="stop")return stopVodSession(*mediaByteSessionRuntime_,actorId,*request);
                    const VodProgressUpdate update=[&history](const std::string& actor,const std::string& backend,
                        const std::string& key,int position,bool completed,const std::string& op,std::int64_t revision){
                        return history.updateVodProgress(actor,backend,key,position,completed,op,revision);
                    };
                    return request->operation=="progress-stop"?
                        finishVodSessionProgress(*mediaByteSessionRuntime_,actorId,*request,update):
                        updateVodSessionProgress(*mediaByteSessionRuntime_,actorId,*request,update);
                }
                const auto catalog=[this,iptvAdmission,request=*request](IptvCatalogRepository*& repository,
                    std::optional<SourceMetadata>& source,std::optional<VodState>& state)->PlaybackLocator {
                    BrowseRequest q;q.backendId=request.backend;q.sourceId=request.sourceId;
                    q.generation=request.generation;q.endpoint=BrowseEndpoint::Channels;
                    bool enabled=false;std::int64_t revision=0;
                    if(auto failure=iptvAdmission(q,enabled,revision,repository))
                        return {failure->statusCode,failure->statusCode==503?"activation_unavailable":"iptv_backend_unavailable",{}};
                    if(!enabled||!repository||!iptvSourceRuntime_)return {409,"iptv_disabled",{}};
                    source=repository->read(request.backend,request.sourceId);
                    if(!source)return {404,"iptv_source_unavailable",{}};
                    state=repository->vodState(*source);
                    if(!state||state->generation!=request.generation||state->revision!=source->revision)
                        return {409,"iptv_catalog_changed",{}};
                    return {200,"",{}};
                };
                if(request->operation=="state"||request->operation=="history"){
                    using namespace browse_detail;
                    IptvCatalogRepository* repository=nullptr;
                    std::optional<SourceMetadata> source;std::optional<VodState> state;
                    const auto scope=catalog(repository,source,state);
                    if(scope.status!=200)return error(scope.status,scope.reason.c_str());
                    if(request->operation=="state"){
                        const auto& id=*request->identity;
                        if(!repository->vodPlayable(*source,*state,id.type,id.id))return error(404,"iptv_entry_unavailable");
                        const auto progress=history.vodProgress(actorId,request->backend,vodHistoryKey(id));
                        if(!progress)return error(503,"vod_progress_unavailable");
                        return json(200,"{\"resourceId\":"+quote(request->resourceId)+",\"progress\":"+vodProgressJson(*progress)+"}");
                    }
                    const auto items=history.vodHistory(actorId,request->backend,vodHistoryPrefix(request->sourceId));
                    if(!items)return error(503,"vod_progress_unavailable");
                    return vodHistoryResponse(*request,*items,[&](const VodPlaybackIdentity& id){
                        return repository->vodPlayable(*source,*state,id.type,id.id);
                    });
                }
                if(!mediaByteSessionRuntime_)return browse_detail::error(503,"vod_session_unavailable");
                const auto resolve=[this,catalog,request=*request]()->PlaybackLocator {
                    const auto& identity=*request.identity;
                    IptvCatalogRepository* repository=nullptr;
                    std::optional<SourceMetadata> source;std::optional<VodState> state;
                    const auto scope=catalog(repository,source,state);
                    if(scope.status!=200)return scope;
                    if(!repository->vodPlayable(*source,*state,identity.type,identity.id))
                        return {404,"iptv_entry_unavailable",{}};
                    auto locator=iptvSourceRuntime_->resolveVod(*source,*state,identity.type,identity.id);
                    if(!locator)return {409,"iptv_stream_unavailable",{}};
                    return {200,"",std::move(*locator)};
                };
                const auto selected=resolve();
                if(selected.status!=200)return browse_detail::error(selected.status,selected.reason.c_str());
                struct AcquiredVod {
                    std::shared_ptr<IptvVodHttpSource> source;
                    std::shared_ptr<CompatibilitySource> hls;
                    MediaPresentationProfile profile;
                    std::optional<std::int64_t> sourceStartTimeMs;
                };
                const auto policy=request->compatibility?
                    MediaTranscodeSettingsApiRuntime::instance().resolvePolicy(request->backend):MediaTranscodePolicy{};
                // Read the durable checkpoint on the owning thread before
                // deferred acquisition. Never resolve a DB-backed checkpoint
                // on the provider worker; recheck it before issuing HLS.
                const auto initialProgress=request->resumeCompatibility?
                    ContinueWatchingApiRuntime::instance().vodProgress(actor.actor.actorId,request->backend,
                        vodHistoryKey(*request->identity)):std::optional<VodProgressState>{};
                const int hlsTarget=request->seekCompatibility?request->positionSeconds:
                    initialProgress&&!initialProgress->completed?initialProgress->positionSeconds:0;
                const auto acquire=[locator=selected.privateUrl,compatibility=request->compatibility,policy,hlsTarget]{
                    AcquiredVod acquired;
                    acquired.source=IptvVodHttpSource::open(locator,MediaByteSource::Clock::now()+
                        std::chrono::seconds(MediaByteSessionRuntime::LifetimeSeconds));
                    if(compatibility){
                        // Same bounded browser progressive capability profile used
                        // by the established browser recording/live transport.
                        ClientMediaCapabilities client;
                        client.protocols={MediaDeliveryProtocol::Progressive};
                        client.containers={MediaContainer::Fmp4};
                        client.videoCodecs={MediaCodec::H264};
                        client.audioCodecs={MediaCodec::Aac};
                        client.maxVideoWidth=1920;client.maxVideoHeight=1080;client.maxAudioChannels=2;
                        if(!acquired.source){
                            acquired.hls=prepareVodHls(locator,client,policy,MediaSessionWorkspace::DefaultRoot,hlsTarget);
                            return acquired;
                        }
                        const auto probe=probeVodEbml(*acquired.source);
                        acquired.profile=selectVodEbmlProfile(probe,client,policy);
                        acquired.sourceStartTimeMs=probe.vodStartTimeMs;
                    }
                    return acquired;
                };
                const auto complete=[this,resolve,selected,request=*request,actorId=actor.actor.actorId,stillAuthorized,initialProgress]
                    (AcquiredVod acquired)->ApiResponse {
                    if(stillAuthorized&&!stillAuthorized())return browse_detail::error(403,"backend_scope_denied");
                    const auto latest=resolve();
                    if(latest.status!=200)return browse_detail::error(latest.status,latest.reason.c_str());
                    if(latest.privateUrl!=selected.privateUrl)return browse_detail::error(409,"iptv_catalog_changed");
                    if(!mediaByteSessionRuntime_)return browse_detail::error(503,"vod_session_unavailable");
                    const auto progress=ContinueWatchingApiRuntime::instance().vodProgress(actorId,request.backend,
                        vodHistoryKey(*request.identity));
                    if(request.compatibility&&acquired.hls){
                        if(request.resumeCompatibility&&initialProgress&&
                            (!progress||initialProgress->revision!=progress->revision||
                             initialProgress->completed!=progress->completed||
                             initialProgress->positionSeconds!=progress->positionSeconds))
                            return browse_detail::error(409,"vod_progress_conflict");
                        if(request.resumeCompatibility&&!initialProgress&&progress)
                            return browse_detail::error(409,"vod_progress_conflict");
                        return createVodHlsSession(*mediaByteSessionRuntime_,actorId,request,std::move(acquired.hls),progress);
                    }
                    if(request.compatibility)
                        return createVodCompatibilitySession(*mediaByteSessionRuntime_,actorId,request,
                            std::move(acquired.source),acquired.profile,progress,
                            MediaSessionWorkspace::DefaultRoot,config_.httpListenPort(),acquired.sourceStartTimeMs);
                    return createVodSession(*mediaByteSessionRuntime_,actorId,request,std::move(acquired.source),progress);
                };
                if(deferred&&providerPollingAsync_&&backendPollingCoordinator_) {
                    const CacheRefreshScheduler schedule=[this](const std::string& backend,std::function<void()> read) {
                        return backendPollingCoordinator_->requestForegroundRead(backend,std::move(read),
                            [this]{recordingCompletionWakeup_.notify();});
                    };
                    if(tryDeferProviderRead<AcquiredVod>(schedule,request->backend,acquire,complete,*deferred))return {};
                    return browse_detail::error(503,"iptv_provider_busy");
                }
                return complete(acquire());
            }
            if (!liveMediaSessionController_)
                return browse_detail::error(503,"iptv_stream_unavailable");
            // STOP does not re-admit a disabled source. The shared controller
            // checks the exact stored actor and backend; CREATE resolves only
            // the selected current generation and its protected locator.
            const auto resolve=[this,iptvAdmission](const std::string& backend,
                const PlaybackIdentity& identity)->PlaybackLocator {
                BrowseRequest q;
                q.backendId=backend; q.sourceId=identity.sourceId;
                q.generation=identity.generation; q.endpoint=BrowseEndpoint::Channels;
                bool enabled=false; std::int64_t revision=0;
                IptvCatalogRepository* repository=nullptr;
                if(auto failure=iptvAdmission(q,enabled,revision,repository))
                    return {failure->statusCode,failure->statusCode==503 ? "activation_unavailable" : "iptv_backend_unavailable",{}};
                if(!enabled || !repository || !iptvSourceRuntime_)
                    return {409,"iptv_disabled",{}};
                const auto source=repository->read(backend,identity.sourceId);
                if(!source) return {404,"iptv_source_unavailable",{}};
                if(source->activeGeneration!=identity.generation ||
                    source->activeRevision!=source->revision)
                    return {409,"iptv_catalog_changed",{}};
                const auto entry=repository->resolveActive(*source,identity.entryId);
                if(!entry) return {404,"iptv_entry_unavailable",{}};
                if(entry->kind!="live" && entry->kind!="unknown")
                    return {422,"iptv_live_input_unsupported",{}};
                auto locator=iptvSourceRuntime_->resolve(*source,identity.entryId);
                if(!locator) return {409,"iptv_stream_unavailable",{}};
                return {200,"",std::move(*locator)};
            };
            return MediaPlaybackContractResponse::augment(
                liveMediaSessionController_->handleIptvRequest(
                    body,actor.actor.actorId,authorizedBackend,resolve),true);
        });
    const auto guideHelper=[] {
        std::string helper;
        std::vector<std::filesystem::path> helperRoots{"/usr/share/vdr-suite","/usr/local/share/vdr-suite"};
        if(const char* root=std::getenv("VDR_SUITE_FRONTEND_ROOT"))
            if(std::filesystem::path(root).is_absolute())
                helperRoots.emplace_back(std::filesystem::path(root).parent_path().parent_path());
        for(const auto& root:helperRoots) {
            std::error_code error;
            const auto path=root/"iptv/extepg.py";
            if(std::filesystem::is_regular_file(path,error)){helper=path.string();break;}
        }
        return helper;
    };
    browserHttpServer->setDvbGuideMutation(
        [this,guideHelper,guideActorAuthorized](const RequestSecurityContext& actor,const std::string& body,
            const std::string& key,bool publish,DeferredProviderRead* deferred)->ApiResponse {
            using namespace vdrsuite::iptv;
            DvbGuideHttpRequest q;
            if(!parseDvbGuideHttpRequest(body,publish,q))
                return browse_detail::error(422,"invalid_dvb_guide_request");
            auto* worker=iptvRefreshOperations_.get();
            if(!worker||!backendRegistryService_||!backendAccessPolicy_)
                return browse_detail::error(503,"dvb_guide_unavailable");
            const auto backend=backendRegistryService_->getBackend(q.inputs.backend);
            if(!backend||!backend->enabled||q.inputs.backend!=config_.suiteBridge().backendId)
                return browse_detail::error(404,"dvb_guide_backend_unavailable");
            const auto access=backendAccessPolicy_->canWriteToBackend(*backendRegistryService_,q.inputs.backend);
            if(!access.backendFound||!access.allowed||access.readOnly)
                return browse_detail::error(403,"dvb_guide_backend_write_denied");
            q.inputs.actor=actor.actor.actorId;
            {
                auto lease=database_.acquireTransactionLease();
                if(!guideActorAuthorized(q.inputs.actor))
                    return browse_detail::error(403,"dvb_guide_denied");
                q.inputs.generation=BackendRuntimeGenerationRepository(database_).latestGeneration(q.inputs.backend);
            }
            if(!q.inputs.generation)return browse_detail::error(503,"dvb_guide_backend_generation_unavailable");
            const auto admission=[this,guideActorAuthorized,backend=q.inputs.backend,actorId=q.inputs.actor,
                generation=q.inputs.generation] {
                auto lease=database_.acquireTransactionLease();
                return guideActorAuthorized(actorId)&&
                    BackendRuntimeGenerationRepository(database_).latestGeneration(backend)==generation;
            };
            const auto helper=guideHelper();
            if(helper.empty()||database_.filename().empty())return browse_detail::error(503,"dvb_guide_unavailable");
            const DvbGuideWorker bridge(helper,std::filesystem::absolute(database_.filename()));
            PublicChannelCollectionRequest catalog;
            catalog.backendIds={q.inputs.backend};catalog.fullCatalog=true;catalog.nativeChannelOrder=true;
            auto inventory=dvbGuideInventory(q.inputs.backend,PublicApiRuntime::instance().lookupChannelCollection(catalog));
            if(!inventory)return browse_detail::error(503,"dvb_guide_native_inventory_unavailable");
            // The serial owner's current full snapshot is immutable once
            // handed to the worker. Reacquire for every preview/publication.
            const DvbGuideWorker::Inventory snapshot=[inventory=std::make_shared<const std::string>(std::move(*inventory))] {
                return std::optional<std::string>(*inventory);
            };
            if(publish) {
                const auto result=bridge.submit(*worker,std::move(q.inputs),snapshot,admission,key,q.approval);
                if(result.errorCode)return browse_detail::error(result.statusCode,result.errorCode);
                return browse_detail::json(202,"{\"operationId\":"+browse_detail::quote(result.operation.operationId)+
                    ",\"state\":"+browse_detail::quote(vdrsuite::operations::mutationOperationStateName(result.operation.state))+"}");
            }
            if(!deferred)return browse_detail::error(503,"dvb_guide_preview_unavailable");
            const auto scope=q.inputs.backend;
            const CacheRefreshScheduler schedule=[this,worker](const std::string&,std::function<void()> read) {
                return worker->startRead([this,read=std::move(read)] {
                    read();recordingCompletionWakeup_.notify();
                });
            };
            if(tryDeferProviderRead<ApiResponse>(schedule,scope,
                [bridge,inputs=std::move(q.inputs),snapshot,admission,worker] {
                    const auto preview=bridge.preview(inputs,snapshot,admission,worker->stopRequested());
                    return preview?dvbGuidePreviewResponse(inputs,*preview):
                        browse_detail::error(503,"dvb_guide_preview_failed");
                },[admission](ApiResponse result) {
                    if(!admission())return browse_detail::error(409,"dvb_guide_preview_changed");
                    return result;
                },*deferred))return {};
            return browse_detail::error(409,"dvb_guide_preview_busy");
        });
    const auto sourceOperation=[this,iptvAdmission,authorizeRefresh,guideHelper](bool native,bool guide=false) {
        return [this,iptvAdmission,native,guide,authorizeRefresh,guideHelper](const RequestSecurityContext& actor,const std::string& body,
            const std::string& idempotencyKey)->ApiResponse {
            using namespace vdrsuite::iptv;
            NativeImportRequest q;
            GuidePublicationRequest publication;
            if(guide) {
                if(!parseGuidePublication(body,publication))return browse_detail::error(422,"invalid_iptv_guide_publication");
                static_cast<RefreshRequest&>(q)=publication;
            } else if(native) {
                if(!parseNativeImport(body,q))return browse_detail::error(422,"invalid_iptv_import");
                if(!iptvNativeRelay_)return browse_detail::error(503,"iptv_local_vdr_unavailable");
            } else if(!parseRefreshRequest(body,q))return browse_detail::error(422,"invalid_iptv_refresh_request");
            BrowseRequest inventory;inventory.endpoint=BrowseEndpoint::Sources;inventory.backendId=q.backendId;
            bool enabled=false;std::int64_t activationRevision=0;
            IptvCatalogRepository* repository=nullptr;
            if(auto failure=iptvAdmission(inventory,enabled,activationRevision,repository))return *failure;
            if(!enabled)return browse_detail::error(409,"iptv_disabled");
            if(!iptvRefreshOperations_||!backendAccessPolicy_||!backendRegistryService_)
                return browse_detail::error(503,"iptv_refresh_unavailable");
            const auto access=backendAccessPolicy_->canWriteToBackend(*backendRegistryService_,q.backendId);
            if(!access.backendFound||!access.allowed||access.readOnly)
                return browse_detail::error(403,"iptv_backend_write_denied");
            std::uint64_t generation=0;
            {
                auto lease=database_.acquireTransactionLease();
                generation=BackendRuntimeGenerationRepository(database_).latestGeneration(q.backendId);
            }
            if(!generation)return browse_detail::error(503,"iptv_backend_generation_unavailable");
            // Durable actor grants and activation are re-read before dispatch
            // and under the same DB lease as catalog publication. Do not read
            // the mutable in-memory backend registry on the worker thread.
            const auto admission=[authorizeRefresh,backend=q.backendId,actorId=actor.actor.actorId,
                activationRevision,generation] {
                return authorizeRefresh(backend,actorId,activationRevision)==generation;
            };
            IptvRefreshOperationRuntime::Import work;
            IptvRefreshOperationRuntime::Guide guideWork;
            std::string fingerprint;
            if(guide) {
                const auto helper=guideHelper();
                if(helper.empty()||!iptvSourceRuntime_)return browse_detail::error(503,"iptv_guide_unavailable");
                auto* runtime=iptvSourceRuntime_.get();
                auto* worker=iptvRefreshOperations_.get();
                const auto db=std::filesystem::absolute(database_.filename());
                const auto actorId=actor.actor.actorId;
                fingerprint="iptv.guide.v1:"+publication.generation+":"+std::to_string(publication.guideVersion)+
                    ":"+publication.providerVersion+":"+publication.digest+":"+(publication.switchBackend?"switch":"same");
                guideWork=[publication,repository,runtime,worker,helper,db,actorId,generation,activationRevision](
                    const SourceMetadata& source,const IptvRefreshOperationRuntime::Admission& allowed) {
                    using Result=IptvRefreshOperationRuntime::GuideResult;
                    const auto settings=repository->selection(source);
                    if(!allowed()||source.activeGeneration!=publication.generation||source.activeRevision!=source.revision||
                        !settings||settings->guideVersion!=publication.guideVersion||
                        runtime->guideProviderVersion(source)!=publication.providerVersion)return Result::notDispatched;
                    std::vector<std::string> argv{"/usr/bin/python3","-I","-B",helper,db.string(),
                        publication.backendId,publication.sourceId,"--provider","--web","--web-actor="+actorId,
                        "--web-generation",std::to_string(generation),"--web-activation",std::to_string(activationRevision),
                        "--expected-revision",std::to_string(publication.expectedRevision),
                        "--expected-generation",publication.generation,"--expected-guide-version",std::to_string(publication.guideVersion),
                        "--expected-provider-version",publication.providerVersion,"--publish",publication.digest};
                    if(publication.switchBackend)argv.emplace_back("--switch-backend");
                    const auto result=MediaProcessRunner().runAndCapture(argv,db.parent_path().string(),
                        std::chrono::minutes(3),2048,{},&worker->stopRequested());
                    if(!result.started)return Result::notDispatched;
                    if(!result.success)return Result::unknown;
                    vdrsuite::agent::osd_json::Cursor c(result.output);
                    std::string status;
                    if(!c.consume('{')||!c.key("status")||!c.string(status,16)||!c.consume('}')||!c.finished())
                        return Result::unknown;
                    if(status=="sent")return Result::sent;
                    if(status=="pending")return Result::pending;
                    return Result::unknown;
                };
            } else if(native) {
                fingerprint="iptv.import.v1:"+q.generation+":"+q.entryId+":"+std::to_string(q.selectionVersion);
                work=[this,q,repository,port=config_.suiteBridge().port](const SourceMetadata& source,
                    const IptvRefreshOperationRuntime::Admission& allowed)->NativeImportResult {
                    if(source.activeGeneration!=q.generation)return {NativeImportState::stale};
                    IptvNativeImport importer(database_,*repository,port);
                    return importer.append({source,q.entryId,q.selectionVersion},allowed,
                        [this](const SourceMetadata& src,const CatalogRow& row){return iptvNativeRelay_->prepare(src,row);});
                };
            }
            const auto result=iptvRefreshOperations_->start(q.backendId,actor.actor.actorId,q.sourceId,
                q.expectedRevision,generation,idempotencyKey,admission,std::move(work),fingerprint,std::move(guideWork));
            if(result.errorCode)return browse_detail::error(result.statusCode,result.errorCode);
            return browse_detail::json(202,"{\"operationId\":"+browse_detail::quote(result.operation.operationId)+
                ",\"state\":"+browse_detail::quote(vdrsuite::operations::mutationOperationStateName(result.operation.state))+"}");
        };
    };
    browserHttpServer->setIptvRefreshMutation(sourceOperation(false));
    browserHttpServer->setIptvImportMutation(sourceOperation(true));
    browserHttpServer->setIptvGuideMutation(sourceOperation(false,true));
    browserHttpServer->setIptvSourceMutation(
        [this,iptvAdmission](const RequestSecurityContext& actor,const std::string& body)->ApiResponse {
            using namespace vdrsuite::iptv;
            SourceMutationRequest q;
            if (!parseSourceMutation(body,q))
                return browse_detail::error(422,"invalid_iptv_source_request");
            BrowseRequest inventory;
            inventory.endpoint=BrowseEndpoint::Sources;
            inventory.backendId=q.backendId;
            bool enabled=false; std::int64_t activationRevision=0;
            IptvCatalogRepository* repository=nullptr;
            if (auto failure=iptvAdmission(inventory,enabled,activationRevision,repository)) return *failure;
            if (!repository || !iptvSourceRuntime_ || !backendAccessPolicy_ || !backendRegistryService_)
                return browse_detail::error(503,"iptv_runtime_unavailable");
            const auto access=backendAccessPolicy_->canWriteToBackend(*backendRegistryService_,q.backendId);
            if (!access.backendFound || !access.allowed || access.readOnly)
                return browse_detail::error(403,"iptv_backend_write_denied");
            const auto requestCatalog=[this]{
                if (iptvRefreshOperations_) iptvRefreshOperations_->requestCatalog();
            };
            if (q.kind=="catalog") {
                const auto colon=q.input.find(':');
                if (!enabled || !repository->saveCatalogConfig(q.backendId,q.version,q.input!="off",
                        colon==std::string::npos?std::string{}:q.input.substr(colon+1),
                        q.input.substr(0,colon)=="on+logos"))
                    return browse_detail::error(409,"iptv_catalog_conflict");
                const auto status=iptvSourceRuntime_->catalogStatus(q.backendId);
                requestCatalog();
                recordingCompletionWakeup_.notifyPending(iptvCatalogChangedHint_);
                return browse_detail::json(200,"{\"backendId\":"+browse_detail::quote(q.backendId)+
                    ",\"catalog\":"+status+"}");
            }
            // Only persist the private definition. Acquisition is a distinct
            // worker operation, never implicit in an administrative save.
            std::optional<SourceMetadata> saved;
            std::string savedGuideProviderVersion;
            if (q.sourceId.empty()) {
                saved=iptvSourceRuntime_->create(q.backendId,q.name,q.kind,q.input);
            } else {
                const auto existing=repository->read(q.backendId,q.sourceId);
                if (!existing) return browse_detail::error(404,"iptv_source_unavailable");
                if (existing->revision!=q.expectedRevision)
                    return browse_detail::error(409,"iptv_source_revision_conflict");
                if(q.kind=="mapping") {
                    if(!enabled||existing->activeGeneration!=q.generation)
                        return browse_detail::error(409,"iptv_mapping_conflict");
                    using Result=M3uSourceRuntime::MappingResult;
                    const auto result=iptvSourceRuntime_->saveMapping(*existing,q.entryId,q.input);
                    if(result==Result::unknownEntry)return browse_detail::error(404,"iptv_entry_unavailable");
                    if(result==Result::unknownChannel){
                        requestCatalog();
                        return browse_detail::error(422,"iptv_catalog_channel_unknown");
                    }
                    if(result!=Result::saved)return browse_detail::error(409,"iptv_mapping_conflict");
                    saved=existing;
                } else if(q.kind=="schedule") {
                    PlaylistSchedule plan;
                    plan.activation=activationRevision;
                    plan.actor=actor.actor.actorId;
                    plan.hours=std::stoi(q.input);
                    plan.version=q.version;
                    if(!enabled||existing->activeGeneration!=q.generation||!repository->saveSchedule(*existing,plan))
                        return browse_detail::error(409,"iptv_schedule_conflict");
                    saved=existing;
                } else if(q.kind=="guide-provider") {
                    if(!enabled||existing->activeGeneration!=q.generation)
                        return browse_detail::error(409,"iptv_guide_provider_conflict");
                    using R=M3uSourceRuntime::GuideProviderResult;
                    const auto result=iptvSourceRuntime_->saveGuideProvider(*existing,q.providerVersion,q.input,&savedGuideProviderVersion);
                    if(result==R::invalid)return browse_detail::error(422,"invalid_iptv_guide_provider");
                    if(result==R::unavailable)return browse_detail::error(503,"iptv_guide_provider_unavailable");
                    if(result!=R::saved)return browse_detail::error(409,"iptv_guide_provider_conflict");
                    saved=existing;
                } else if(q.kind=="guide") {
                    if(!enabled||existing->activeGeneration!=q.generation||
                        !repository->saveGuide(*existing,q.version,q.input))
                        return browse_detail::error(409,"iptv_guide_conflict");
                    saved=existing;
                } else if(q.kind=="selection") {
                    if(existing->activeGeneration!=q.generation ||
                        !repository->saveSelection(*existing,q.version,q.input,q.corrections))
                        return browse_detail::error(409,"iptv_selection_conflict");
                    saved=existing;
                } else if (iptvSourceRuntime_->update(*existing,q.name,q.kind,q.input))
                    saved=repository->read(q.backendId,q.sourceId);
            }
            if (!saved) return browse_detail::error(422,"iptv_source_not_saved");
            recordingCompletionWakeup_.notifyPending(iptvCatalogChangedHint_);
            using browse_detail::quote;
            return browse_detail::json(q.sourceId.empty()?201:200,
                "{\"backendId\":"+quote(saved->backendId)+",\"sourceId\":"+quote(saved->sourceId)+
                ",\"revision\":"+std::to_string(saved->revision)+",\"name\":"+quote(saved->name)+
                ",\"kind\":"+quote(saved->kind)+",\"generation\":"+quote(saved->activeGeneration)+
                ",\"catalogCurrent\":"+(!saved->activeGeneration.empty()&&saved->revision==saved->activeRevision?"true":"false")+
                (q.kind=="guide-provider"?",\"guideProviderVersion\":"+quote(savedGuideProviderVersion):"")+"}");
        });
    browserHttpServer->setIptvBrowseApi(
        [this,iptvAdmission,authorizeRefresh,guideHelper](const RequestSecurityContext& actor,const std::string& uri,
            const std::string& authorizedBackend,DeferredProviderRead* deferred)->ApiResponse {
            using namespace vdrsuite::iptv;
            BrowseRequest q;
            if (!parseBrowseRequest(uri,q)) return browse_detail::error(400,"invalid_iptv_query");
            const bool inventory = q.endpoint == BrowseEndpoint::Sources;
            if (authorizedBackend != (inventory ? "*" : q.backendId))
                return browse_detail::error(403,"iptv_backend_scope_denied");
            bool enabled=false; std::int64_t revision=0; IptvCatalogRepository* repository=nullptr;
            if (auto failure=iptvAdmission(q,enabled,revision,repository)) return *failure;
            if(q.guidePreview||q.guideDiscovery||q.publicationPreview) {
                // Explicit administrator read, never a provider fetch during
                // ordinary inventory browsing or on the HTTP owner.
                auto* worker=iptvRefreshOperations_.get();
                auto* runtime=iptvSourceRuntime_.get();
                if(!enabled||!repository||!worker||!runtime||!deferred)
                    return browse_detail::error(503,"iptv_guide_preview_unavailable");
                const auto actorId=actor.actor.actorId;
                const auto backendGeneration=authorizeRefresh(q.backendId,actorId,revision);
                if(!backendGeneration)return browse_detail::error(403,"iptv_guide_preview_denied");
                const auto currentScope=[q,iptvAdmission,authorizeRefresh,actorId,revision,backendGeneration,repository,runtime] {
                    bool currentEnabled=false;std::int64_t currentRevision=0;
                    IptvCatalogRepository* current=nullptr;
                    if(iptvAdmission(q,currentEnabled,currentRevision,current)||!currentEnabled||
                        current!=repository||currentRevision!=revision||
                        authorizeRefresh(q.backendId,actorId,revision)!=backendGeneration)return false;
                    const auto source=current->read(q.backendId,q.sourceId);
                    if(!source||source->revision!=q.previewRevision||source->activeRevision!=source->revision||
                        source->activeGeneration!=q.generation)return false;
                    if(q.guideDiscovery)return true;
                    if(runtime->guideProviderVersion(*source)!=q.providerVersion)return false;
                    const auto settings=current->selection(*source);
                    return settings&&settings->guideVersion==q.guideVersion;
                };
                if(!currentScope())return browse_detail::error(409,"iptv_guide_preview_changed");
                const auto acquirePreview=[this,q,currentScope,worker,guideHelper,actorId,revision,backendGeneration]()->ApiResponse {
                    if(worker->stopRequested()||!currentScope())
                        return browse_detail::error(409,"iptv_guide_preview_changed");
                    // Only the installed optional owner helper; never a
                    // browser-supplied path, URL, shell or command argument.
                    const auto helper=guideHelper();
                    if(helper.empty())return browse_detail::error(503,"iptv_guide_preview_unavailable");
                    const auto db=std::filesystem::absolute(database_.filename());
                    if(q.guideDiscovery) {
                        const auto result=MediaProcessRunner().runAndCapture(
                            {"/usr/bin/python3","-I","-B",helper,"--discover-backends","--database",db.string(),"--source",q.sourceId},db.parent_path().string(),
                            std::chrono::seconds(10),2048,{},&worker->stopRequested());
                        if(!currentScope())return browse_detail::error(409,"iptv_guide_preview_changed");
                        if(!result.success||!validGuideDiscoveryResult(result.output))
                            return browse_detail::error(503,"iptv_guide_discovery_failed");
                        return browse_detail::json(200,result.output);
                    }
                    if(q.publicationPreview) {
                        const auto result=MediaProcessRunner().runAndCapture(
                            {"/usr/bin/python3","-I","-B",helper,db.string(),q.backendId,q.sourceId,"--provider",
                             "--web","--publication-preview","--web-actor="+actorId,"--web-generation",std::to_string(backendGeneration),
                             "--web-activation",std::to_string(revision),"--expected-revision",std::to_string(q.previewRevision),
                             "--expected-generation",q.generation,"--expected-guide-version",std::to_string(q.guideVersion),
                             "--expected-provider-version",q.providerVersion},db.parent_path().string(),
                             std::chrono::seconds(90),2048,{},&worker->stopRequested());
                        if(!currentScope())return browse_detail::error(409,"iptv_guide_preview_changed");
                        if(!result.success||!validPublicationPreviewResult(q,result.output))
                            return browse_detail::error(503,"iptv_guide_publication_preview_failed");
                        return browse_detail::json(200,result.output);
                    }
                    std::vector<std::string> argv{"/usr/bin/python3","-I","-B",helper,db.string(),
                        q.backendId,q.sourceId,"--provider","--mapping-preview","--expected-revision",std::to_string(q.previewRevision),
                        "--expected-generation",q.generation,"--expected-guide-version",std::to_string(q.guideVersion)};
                    for(const auto& id:q.nativeIds){argv.emplace_back("--preview-native-id");argv.push_back(id);}
                    const auto result=MediaProcessRunner().runAndCapture(argv,db.parent_path().string(),
                        std::chrono::seconds(45),65536,{},&worker->stopRequested());
                    if(!currentScope())return browse_detail::error(409,"iptv_guide_preview_changed");
                    if(!result.success||!validGuidePreviewResult(q,result.output))
                        return browse_detail::error(503,"iptv_guide_preview_failed");
                    return browse_detail::json(200,result.output);
                };
                const CacheRefreshScheduler schedule=[this,worker](const std::string&,std::function<void()> read) {
                    return worker->startRead([this,read=std::move(read)] {
                        read();recordingCompletionWakeup_.notify();
                    });
                };
                if(tryDeferProviderRead<ApiResponse>(schedule,q.backendId,acquirePreview,
                    [currentScope](ApiResponse result){
                        if(!currentScope())return browse_detail::error(409,"iptv_guide_preview_changed");
                        return result;
                    },*deferred))return {};
                return browse_detail::error(409,"iptv_guide_preview_busy");
            }
            // Explicit series expansion uses the same admitted channel read and
            // optional IPTV worker. Ordinary VOD browsing stays strictly local.
            if(q.loadVodEpisodes&&enabled&&repository) {
                const auto source=repository->read(q.backendId,q.sourceId);
                const auto state=source?repository->vodState(*source):std::nullopt;
                if(!source||!state||state->generation!=q.generation)
                    return browse_detail::error(409,"iptv_catalog_changed");
                if(source->kind=="xtream"||source->kind=="xtream-live") {
                    if(state->revision!=source->revision||!repository->vodSeries(*source,*state,q.vodSeries))
                        return browse_detail::error(409,"iptv_catalog_changed");
                    auto* worker=iptvRefreshOperations_.get();
                    auto* runtime=iptvSourceRuntime_.get();
                    if(!worker||!runtime||!deferred)
                        return browse_detail::error(503,"iptv_provider_busy");
                    const auto currentScope=[q,iptvAdmission,repository,revision,source,state] {
                        bool currentEnabled=false;std::int64_t currentRevision=0;
                        IptvCatalogRepository* current=nullptr;
                        if(iptvAdmission(q,currentEnabled,currentRevision,current)||!currentEnabled||
                            current!=repository||currentRevision!=revision)return false;
                        const auto updated=current->read(q.backendId,q.sourceId);
                        const auto vod=updated?current->vodState(*updated):std::nullopt;
                        return updated&&vod&&updated->revision==source->revision&&
                            vod->revision==state->revision&&vod->generation==state->generation;
                    };
                    const auto acquireEpisodes=[this,q,source,state,repository,runtime,worker,currentScope] {
                        if(worker->stopRequested()||!currentScope())
                            return browse_detail::error(409,"iptv_catalog_changed");
                        const bool saved=runtime->refreshVodEpisodes(*source,*state,q.vodSeries,
                            [worker]{return worker->stopRequested().load();},currentScope);
                        if(!currentScope())return browse_detail::error(409,"iptv_catalog_changed");
                        if(saved)recordingCompletionWakeup_.notifyPending(iptvCatalogChangedHint_);
                        auto result=browseApi(q,true,repository);
                        if(!saved&&result.statusCode==200&&!result.body.empty()&&result.body.back()=='}') {
                            result.body.pop_back();
                            result.body+=",\"episodeRefreshFailed\":true}";
                        }
                        return result;
                    };
                    const CacheRefreshScheduler schedule=[this,worker](const std::string&,std::function<void()> read) {
                        return worker->startRead([this,read=std::move(read)] {
                            read();recordingCompletionWakeup_.notify();
                        });
                    };
                    if(tryDeferProviderRead<ApiResponse>(schedule,q.backendId,acquireEpisodes,
                        [currentScope](ApiResponse result){
                            if(!currentScope())return browse_detail::error(409,"iptv_catalog_changed");
                            return result;
                        },*deferred))return {};
                    return browse_detail::error(503,"iptv_provider_busy");
                }
            }
            if (!repository || (!enabled && !inventory)) return browseApi(q,enabled,repository);
            // Bounded local read, no provider work and no public static path.
            if (q.endpoint==BrowseEndpoint::Logo)
                return catalogLogoApi(enabled,iptvSourceRuntime_->catalogLogo(q.backendId,q.logoName));
            const auto* accounts=inventory && enabled && iptvSourceRuntime_ ? &iptvSourceRuntime_->accounts() : nullptr;
            const auto acquire=[q,enabled,repository,accounts,runtime=iptvSourceRuntime_.get(),
                    worker=iptvRefreshOperations_.get()]{
                CatalogSuggest suggest;
                if (runtime && runtime->catalog())
                    suggest=[runtime,worker](const SourceMetadata& source,const std::vector<CatalogRow>& rows,
                            const std::string& query,bool details){
                        auto view=runtime->suggest(source,rows,query,details);
                        if (worker && (runtime->catalog()->refreshDue() ||
                            (view.state!="ready" && view.state!="disabled") || view.pending))
                            worker->requestCatalog();
                        return view;
                    };
                CatalogStatus status;
                if (runtime && runtime->catalog() && enabled)
                    status=[runtime](const std::string& backend){return runtime->catalogStatus(backend);};
                CatalogBrowse browse;
                if (runtime && runtime->catalog())
                    browse=[runtime,worker](const std::string& backend,const CatalogBrowseQuery& query){
                        auto view=runtime->browseCatalog(backend,query);
                        if (worker && (runtime->catalog()->refreshDue() ||
                            (view.state!="ready" && view.state!="disabled")))
                            worker->requestCatalog();
                        return view;
                    };
                return browseApi(q,enabled,repository,accounts,[runtime](const std::string& id,std::int64_t rev){
                    return runtime?runtime->guideStatus(id,rev):std::string{};
                },suggest,status,browse,[runtime](const SourceMetadata& source){
                    return runtime?runtime->guideProviderVersion(source):std::string{};
                });
            };
            // Reuse the existing foreground backend read lane for potentially
            // large group/search queries, rather than doing provider work on HTTP.
            if (deferred && providerPollingAsync_ && backendPollingCoordinator_) {
                const CacheRefreshScheduler schedule=[this](const std::string& backendId,std::function<void()> read) {
                    return backendPollingCoordinator_->requestForegroundRead(
                        backendId,std::move(read),[this]{recordingCompletionWakeup_.notify();});
                };
                if (tryDeferProviderRead<ApiResponse>(schedule,q.backendId,acquire,
                    [iptvAdmission,q,repository,revision,enabled,inventory](ApiResponse result) {
                        bool currentEnabled=false; std::int64_t currentRevision=0;
                        IptvCatalogRepository* current=nullptr;
                        if (auto failure=iptvAdmission(q,currentEnabled,currentRevision,current)) return *failure;
                        if (!currentEnabled && !inventory) return browseApi(q,false,nullptr);
                        if (!current || current!=repository || currentRevision!=revision || currentEnabled!=enabled)
                            return browse_detail::error(409,"iptv_activation_changed");
                        return result;
                    },*deferred)) return {};
                return browse_detail::error(503,"iptv_provider_busy");
            }
            return acquire();
        });
    browserHttpServer->setWeatherActivation(
        [addonActivationMutation](const RequestSecurityContext& actor,const std::string& body) {
            return addonActivationMutation(actor,body,"weather");
        },
        [addonActivationLookup](const RequestSecurityContext& actor,const std::string& uri) {
            return addonActivationLookup(actor,uri,"weather");
        });
    auto weatherAdmission=[this](const std::string& backendId,
        vdrsuite::weatheraddon::WeatherRuntime*& runtime,bool& enabled)->std::optional<ApiResponse> {
        using namespace vdrsuite::weatheraddon;
        if(!backendRegistryService_||!mediaImportActivationIntents_)
            return api_detail::error(503,"activation_unavailable");
        const auto backend=backendRegistryService_->getBackend(backendId);
        if(!backend||!backend->enabled) return api_detail::error(404,"weather_backend_unavailable");
        const auto intent=mediaImportActivationIntents_->readForAdmission("weather",backendId);
        if(intent.status!=vdrsuite::addons::IntentStatus::ok)
            return api_detail::error(503,"activation_unavailable");
        runtime=nullptr;
        for(const auto& context:backendRuntimeContexts_)
            if(context&&context->backendId==backendId) {runtime=context->weatherRuntime.get();break;}
        enabled=intent.intent.desiredEnabled&&weatherPayloadAvailable()&&runtime;
        return std::nullopt;
    };
    browserHttpServer->setWeatherApi(
        [this,weatherAdmission](const RequestSecurityContext&,const std::string& uri,
                                  DeferredProviderRead* deferred)->ApiResponse {
            using namespace vdrsuite::weatheraddon;
            Request q;
            if(!parseRequest(uri,q))return api_detail::error(400,"invalid_weather_query");
            WeatherRuntime* runtime=nullptr;bool enabled=false;
            if(auto failure=weatherAdmission(q.backendId,runtime,enabled))return *failure;
            if(!enabled)return readApi(q,false,{});
            const auto acquire=[q,runtime]{return readApi(q,true,[runtime]{return runtime->snapshot();});};
            if(deferred&&providerPollingAsync_) {
                const CacheRefreshScheduler schedule=[this](const std::string& backendId,std::function<void()> read) {
                    return backendPollingCoordinator_->requestForegroundRead(
                        backendId,std::move(read),[this]{recordingCompletionWakeup_.notify();});
                };
                if(tryDeferProviderRead<ApiResponse>(schedule,q.backendId,acquire,
                    [weatherAdmission,q,runtime](ApiResponse result) {
                        WeatherRuntime* current=nullptr;bool stillEnabled=false;
                        if(auto failure=weatherAdmission(q.backendId,current,stillEnabled))return *failure;
                        if(!stillEnabled)return readApi(q,false,{});
                        if(current!=runtime)return api_detail::error(503,"weather_provider_unavailable");
                        return result;
                    },*deferred))return {};
                return api_detail::error(503,"weather_provider_busy");
            }
            return acquire();
        },
        [this,weatherAdmission](const RequestSecurityContext&,const std::string& uri,
                                  const std::string& body,const std::string&)->ApiResponse {
            using namespace vdrsuite::weatheraddon;
            Request q;native::ConfigUpdate update;
            if(!parseRequest(uri,q)||q.endpoint!=Endpoint::Settings||!parseUpdate(body,update))
                return api_detail::error(422,"invalid_weather_settings");
            if(!backendAccessPolicy_||!backendRegistryService_)
                return api_detail::error(503,"weather_backend_unavailable");
            const auto access=backendAccessPolicy_->canWriteToBackend(*backendRegistryService_,q.backendId);
            if(!access.backendFound||!access.allowed||access.readOnly)
                return api_detail::error(403,"weather_backend_read_only");
            WeatherRuntime* runtime=nullptr;bool enabled=false;
            if(auto failure=weatherAdmission(q.backendId,runtime,enabled))return *failure;
            bool dispatched=false;
            auto response=updateApi(q,enabled,update,[runtime,&dispatched](const native::ConfigUpdate& value) {
                dispatched=true;
                return runtime->update(value);
            });
            // A timeout may already have applied. Invalidate and reread; do
            // not automatically repeat the mutation or claim success.
            if(dispatched) notifyWeatherChanged(q.backendId);
            return response;
        });
    auto musicAdmission=[this](const std::string& backendId,
        vdrsuite::musicaddon::MusicRuntime*& runtime,bool& enabled) -> std::optional<ApiResponse> {
            using namespace vdrsuite::musicaddon;
            if (!backendRegistryService_ || !mediaImportActivationIntents_)
                return read_detail::error(503,"activation_unavailable");
            const auto backend=backendRegistryService_->getBackend(backendId);
            if (!backend || !backend->enabled)
                return read_detail::error(404,"music_backend_unavailable");
            const auto intent=mediaImportActivationIntents_->readForAdmission(
                "music",backendId);
            if (intent.status!=vdrsuite::addons::IntentStatus::ok)
                return read_detail::error(503,"activation_unavailable");
            runtime=nullptr;
            bool eventsStarted=false;
            for (const auto& context:backendRuntimeContexts_) {
                if (context && context->backendId==backendId) {
                    runtime=context->musicRuntime.get();
                    eventsStarted=context->musicEventsStarted;
                    break;
                }
            }
            // The existing subscription already wakes the serial owner.
            enabled=intent.intent.desiredEnabled && musicPayloadAvailable() && runtime;
            if (enabled && !eventsStarted)
                recordingCompletionWakeup_.notifyPending(musicEventRefreshHint_);
            return std::nullopt;
        };
    browserHttpServer->setMusicReadApi(
        [this,musicAdmission](const RequestSecurityContext& context,const std::string& uri,
                              DeferredProviderRead* deferred) -> ApiResponse {
            using namespace vdrsuite::musicaddon;
            ReadRequest request;
            if (!parseReadRequest(uri,request)) return read_detail::error(400,"invalid_music_query");
            MusicRuntime *runtime=nullptr; bool enabled=false;
            if (auto failure=musicAdmission(request.backendId,runtime,enabled)) return *failure;
            if (!enabled) return readMusicApi(request,false,{});
            // Core repository/session reads remain on the serial owner.
            // Only already-admitted native provider reads cross the existing
            // backend foreground worker boundary. No HTTP or DB re-entry.
            std::optional<std::vector<std::string>> historyIds;
            if(request.endpoint==ReadEndpoint::History && musicMediaSessionRuntime_)
                historyIds=musicMediaSessionRuntime_->recentTracks(
                    context.actor.actorId,request.backendId,request.query.limit);
            const auto acquire=[runtime,request,historyIds=std::move(historyIds)] {
                return readMusicApi(request,true,[runtime,request] {
                        return request.endpoint==ReadEndpoint::Playback
                            ? runtime->snapshot() : runtime->metadataSnapshot();
                    },[runtime](const native::Query& q,native::Page& page) {
                        return runtime->catalog(q,page);
                    },[runtime](std::int64_t id,native::ArtworkResult& image) {
                        return runtime->artwork(id,image);
                    },[&historyIds](unsigned) { return historyIds; });
            };
            if (deferred && providerPollingAsync_) {
                const CacheRefreshScheduler schedule=[this](const std::string& backendId,
                    std::function<void()> read) {
                    return backendPollingCoordinator_->requestForegroundRead(
                        backendId,std::move(read),
                        [this] { recordingCompletionWakeup_.notify(); });
                };
                if (tryDeferProviderRead<ApiResponse>(schedule,request.backendId,acquire,
                    [this,musicAdmission,request,runtime](ApiResponse result) {
                        MusicRuntime* current=nullptr; bool stillEnabled=false;
                        if(auto failure=musicAdmission(request.backendId,current,stillEnabled))
                            return *failure;
                        if(!stillEnabled) return readMusicApi(request,false,{});
                        if(current!=runtime) return read_detail::error(503,"music_provider_unavailable");
                        return result;
                    },*deferred)) return {};
                // Existing worker saturation must never send a slow native
                // cover read back to the synchronous HTTP listener.
                return read_detail::error(503,"music_provider_busy");
            }
            return acquire();
        });
    browserHttpServer->setMusicMutationApi(
        [this,musicAdmission](const RequestSecurityContext& context,const std::string& uri,
                         const std::string& body,const std::string& admittedBackend) -> ApiResponse {
            using namespace vdrsuite::musicaddon;
            MutationRequest request;
            if (!parseMutationRequest(uri,body,request)||request.backendId!=admittedBackend)
                return read_detail::error(400,"invalid_music_mutation");
            using Endpoint=MutationEndpoint;
            // Stop stays available after disabling the add-on; exact actor,
            // backend and music-session identity are checked by the owner.
            if(request.endpoint==Endpoint::SessionStop) {
                if(!musicMediaSessionRuntime_) return read_detail::error(503,"music_session_unavailable");
                const auto stopped=musicMediaSessionRuntime_->stop(
                    context.actor.actorId,request.backendId,request.sessionId);
                if(stopped==MusicMediaSessionRuntime::Stop::NotFound)
                    return read_detail::error(404,"music_session_not_found");
                if(stopped==MusicMediaSessionRuntime::Stop::Failed)
                    return read_detail::error(503,"music_session_stop_failed");
                auto response=read_detail::json(200,"{\"mediaSession\":{\"id\":"+
                    read_detail::quote(request.sessionId)+",\"state\":\"ended\"}}");
                response.headers["Set-Cookie"]=MediaAccessCredentialHttp::expiredPublicV1SessionCookie(request.sessionId,"");
                return response;
            }
            MusicRuntime *runtime=nullptr; bool enabled=false;
            if (auto failure=musicAdmission(request.backendId,runtime,enabled)) return *failure;
            if(request.endpoint==Endpoint::SessionHeard) {
                if(!enabled)return read_detail::error(404,"music_disabled");
                if(!musicMediaSessionRuntime_)return read_detail::error(503,"music_history_unavailable");
                using Activity=MediaSessionRepository::MusicActivity;
                const auto outcome=musicMediaSessionRuntime_->recordHeard(
                    context.actor.actorId,request.backendId,request.sessionId);
                if(outcome==Activity::NotFound)return read_detail::error(404,"music_session_not_found");
                if(outcome==Activity::Failed)return read_detail::error(503,"music_history_unavailable");
                return read_detail::json(200,R"({"status":"recorded","playbackMode":"local"})");
            }
            if(request.endpoint==Endpoint::SessionCreate) {
                if(!enabled) return read_detail::error(404,"music_disabled");
                if(!runtime || !musicMediaSessionRuntime_)
                    return read_detail::error(503,"music_session_unavailable");
                native::Page page;
                const auto snapshot=runtime->snapshot();
                const bool gainMetadata=snapshot.snapshot && snapshot.snapshot->supports(TrackAudioQuery);
                const auto reply=runtime->resolveTrackSource(request.sessionTrackId,page,gainMetadata);
                if(!reply.transportSucceeded() || reply.replyCode!=900 || page.status)
                    return read_detail::error(503,"music_source_lookup_failed");
                if(page.rows.empty()) return read_detail::error(404,"music_track_not_found");
                if(page.rows.size()!=1 || page.rows[0].id!=request.sessionTrackId ||
                    !(page.rows[0].flags&native::LocalSource))
                    return read_detail::error(409,"music_source_unavailable");
                const auto& row=page.rows[0];
                auto created=musicMediaSessionRuntime_->create(context.actor.actorId,request.backendId,
                    request.sessionTrackId,row.source,row.relativePath);
                if(created.status!=201) return read_detail::error(created.status,created.reason.c_str());
                auto& issued=created.issuance.session;
                const auto cookie=MediaAccessCredentialHttp::publicV1SessionCookie(issued.sessionId,
                    issued.accessCredential,MusicMediaSessionRuntime::LifetimeSeconds,"");
                issued.clearSecret();
                if(cookie.empty()) {
                    musicMediaSessionRuntime_->stop(context.actor.actorId,request.backendId,issued.sessionId);
                    return read_detail::error(503,"music_session_cookie_failed");
                }
                // Public values are fixed-point numbers, never native row
                // fields or file paths. Missing tags are explicit nulls.
                const auto gain=[&](std::uint32_t flag,std::int64_t value) {
                    return gainMetadata&&(row.flags&flag)?std::to_string(value):std::string("null");
                };
                const auto replayGain=std::string("{\"trackGainMilliDb\":")+gain(native::TrackGain,row.disc)+
                    ",\"trackPeakMillionths\":"+gain(native::TrackPeak,row.durationMs)+
                    ",\"albumGainMilliDb\":"+gain(native::AlbumGain,row.number)+
                    ",\"albumPeakMillionths\":"+gain(native::AlbumPeak,row.count)+"}";
                auto response=read_detail::json(201,"{\"mediaSession\":{\"id\":"+read_detail::quote(issued.sessionId)+
                    ",\"backendId\":"+read_detail::quote(request.backendId)+
                    ",\"trackId\":"+read_detail::quote(std::to_string(request.sessionTrackId))+
                    ",\"state\":\"ready\",\"presentationProfileId\":\"music-audio-direct\",\"streamUrl\":"+
                    read_detail::quote("/api/v1/media/sessions/"+issued.sessionId+"/music/audio")+
                    ",\"contentType\":"+read_detail::quote(created.contentType)+
                    ",\"byteLength\":"+read_detail::quote(std::to_string(created.byteLength))+
                    ",\"replayGain\":"+replayGain+
                    ",\"expiresAt\":"+read_detail::quote(issued.expiresAt)+"}}");
                response.headers["Set-Cookie"]=cookie;
                return response;
            }
            return mutateMusicApi(request,enabled,runtime);
        });
    auto clientHttpServer = std::make_unique<RecordingArtworkHttpServer>(
        std::move(browserHttpServer), recordingArtworkService_);
    auto agentHttpServer = std::make_unique<BackendAgentHttpServer>(
        std::move(clientHttpServer),
        *backendAgentLifecycleService_,
        *backendAgentCommandDeliveryService_,
        *backendAgentAuthReadRepository_,
        *backendAgentAuthReadVerifierRepository_,
        *backendAgentAuthReadIdentityRepository_,
        mediaImportCatalog_.get());
    agentHttpServer->setMediaShrinkAuthorityLookup(
        [this](const RequestSecurityContext& context,
               const BackendAgentCommandReceipt& receipt) -> std::string
        {
            using namespace vdrsuite::mediatools;
            using State = vdrsuite::operations::MutationOperationState;
            if (context.actor.type != ActorType::Agent ||
                !backendAgentCommandRepository_ ||
                !backendAgentRepository_ || !mutationOperationRepository_ ||
                !mediaShrinkOperationFence_ ||
                !mediaShrinkReviewRepository_ || !mediaShrinkPlanRuntime_)
                return {};
            const auto assignment =
                backendAgentCommandRepository_->findAssignment(
                    receipt.commandId);
            if (!assignment ||
                (assignment->commandType != kMediaShrinkStageCommandType &&
                 assignment->commandType != kMediaShrinkPublishCommandType) ||
                receipt.backendId != assignment->backendId ||
                receipt.agentId != assignment->agentId ||
                receipt.agentInstanceId != assignment->agentInstanceId ||
                receipt.backendGeneration != assignment->backendGeneration)
                return {};
            const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            const auto agent = backendAgentRepository_->findAgentForBackend(
                assignment->backendId);
            if (!agent || agent->revoked || agent->incompatible ||
                agent->actorId != context.actor.actorId ||
                agent->agentId != assignment->agentId ||
                agent->agentInstanceId != assignment->agentInstanceId ||
                agent->backendGeneration != assignment->backendGeneration ||
                agent->leaseExpiresAt < now)
                return {};
            std::string reason;
            if (!mediaShrinkOperationFence_->check(
                    *assignment, receipt, now, reason))
                return {};
            const auto selected = mutationOperationRepository_->findById(
                assignment->operationId);
            if (!selected.ok() ||
                selected.operation.state != State::dispatching ||
                selected.operation.backendId != assignment->backendId ||
                selected.operation.backendGeneration !=
                    assignment->backendGeneration)
                return {};
            const auto& op = selected.operation;
            const bool stage = assignment->commandType ==
                kMediaShrinkStageCommandType;
            std::string recordingId = op.resourceId;
            if (!stage) {
                const auto review = mediaShrinkReviewRepository_->find(
                    op.actorId, op.backendId, op.resourceId);
                if (!review.ok() ||
                    review.review.state != "publishing" ||
                    review.review.publishOperationId != op.operationId ||
                    review.review.backendGeneration >
                        op.backendGeneration ||
                    review.review.sourceFingerprint !=
                        op.expectedResourceFingerprint)
                    return {};
                recordingId = review.review.recordingId;
            }
            const auto paths = mediaShrinkPlanRuntime_->trustedSourcePaths(
                op.backendId, recordingId,
                op.expectedResourceFingerprint);
            if (!paths) return {};
            LocalMediaShrinkAuthority authority;
            authority.actorId = op.actorId;
            authority.backendId = op.backendId;
            authority.operationId = op.operationId;
            authority.recordingId = recordingId;
            authority.sourceFingerprint = op.expectedResourceFingerprint;
            authority.backendGeneration = op.backendGeneration;
            authority.videoRoot = paths->videoRoot;
            authority.relativeRecording = paths->relativeRecording;
            return authoritywire::serialize(authority);
        });
    httpServer_ = std::move(agentHttpServer);

    auto lastVdrPoll = std::chrono::steady_clock::now();

    httpListener_ = std::make_unique<SimpleHttpListener>(
        config_.httpListenHost(),
        config_.httpListenPort(),
        *httpServer_,
        []() {
            return shutdownRequested_.load();
        },
        [this, lastVdrPoll]() mutable {
            const auto now = std::chrono::steady_clock::now();
            const bool externalHint = externalVdrChangeHint_.exchange(false);

            if (!externalHint &&
                std::chrono::duration_cast<std::chrono::seconds>(now - lastVdrPoll).count() < 5) {
                return;
            }

            lastVdrPoll = now;
            pollVdrAndUpdateChangeFeed();
        });

    const char* localOsdUser=std::getenv("VDR_SUITE_LOCAL_OSD_USER");
    const char* localOsdAccount=std::getenv("VDR_SUITE_LOCAL_OSD_ACCOUNT_ID");
    if (localOsdUser && *localOsdUser && localOsdAccount && *localOsdAccount) {
        const auto* user=::getpwnam(localOsdUser);
        if (user) {
            const char* localOsdSocket=std::getenv("VDR_SUITE_LOCAL_OSD_SOCKET");
            httpListener_->configureLocalOsdSocket(
                localOsdSocket && *localOsdSocket ? localOsdSocket : "/run/vdr-suite/osd.sock",
                user->pw_uid);
        } else {
            std::cerr << "Local OSD Unix service user not found" << std::endl;
        }
    }

    for (const auto& backendRuntimeContext : backendRuntimeContexts_) {
        if (!backendRuntimeContext) {
            continue;
        }

        if (backendRuntimeContext->suiteBridgeAgentRuntime) {
            backendRuntimeContext->suiteBridgeAgentRuntime->start();
            const std::int64_t lifecycleNow =
                std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count();
            if (!embeddedBackendLifecycleService_ ||
                !embeddedBackendLifecycleService_->startBackend(
                    backendRuntimeContext->backendId,
                    lifecycleNow)) {
                std::cerr
                    << "embedded backend lifecycle unavailable: backend="
                    << backendRuntimeContext->backendId
                    << std::endl;
            }
            std::cout
                << "Suite Bridge embedded Agent runtime started: backend="
                << backendRuntimeContext->backendId
                << std::endl;
        }

        if (backendRuntimeContext->eventStreamClient) {
            backendRuntimeContext->eventStreamClient->start();
        }

        if (backendRuntimeContext->hbbtvLocalControlTransport) {
            hbbtvPresentationChangedBackendId_ =
                backendRuntimeContext->backendId;
            backendRuntimeContext->hbbtvLocalControlTransport
                ->startHbbtvPresentationEvents(
                    [this](const std::string&, std::uint64_t) {
                        recordingCompletionWakeup_.notifyPending(
                            hbbtvPresentationChangedHint_);
                    });
        }
    }

    startEpgCacheWarmupWorker();
    startRecordingCacheWarmupWorker();

    std::cout << "HTTP listener runtime initialized" << std::endl;
    std::cout << "dashboard runtime initialized" << std::endl;

    std::signal(SIGINT, DaemonRuntime::handleSignal);
    std::signal(SIGTERM, DaemonRuntime::handleSignal);

    shutdownRequested_ = false;
    initialized_ = true;

    return true;
}

PublicMediaImportAdmissionResult DaemonRuntime::admitMediaImport(
    const PublicMediaImportAdmissionRequest& request)
{
            PublicMediaImportAdmissionResult result;
            if (!mediaImportOperationFence_ ||
                !mutationOperationRepository_ ||
                !backendAgentCommandRepository_ ||
                !backendAgentRepository_) return result;
            const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            vdrsuite::addons::MediaImportOperationAdmissionService service(
                *mutationOperationRepository_, *backendAgentRepository_,
                *mediaImportOperationFence_);
            vdrsuite::addons::MediaImportOperationAdmissionRequest input;
            input.actorId = request.actorRef;
            input.backendId = request.backendId;
            input.sourceId = request.sourceId;
            input.idempotencyKey = request.idempotencyKey;
            input.approveVideoReencode = request.approveVideoReencode;
            input.videoDecision = request.videoDecision;
            input.metadata = request.metadata;
            input.historicalRetry = request.historicalRetry;
            input.now = now;
            if (!request.batchSources.empty()) {
                vdrsuite::addons::MediaImportBatchAdmissionRequest batch;
                batch.actorId = request.actorRef;
                batch.backendId = request.backendId;
                batch.batchId = request.idempotencyKey;
                batch.now = now;
                for (const auto& source : request.batchSources)
                    batch.sources.push_back({source.sourceId, source.metadata});
                const auto admitted = service.admitBatch(batch);
                using S = vdrsuite::addons::MediaImportOperationAdmissionStatus;
                switch (admitted.status) {
                    case S::accepted: case S::replayed: break;
                    case S::invalid:
                        result.status = PublicMediaImportAdmissionStatus::invalid;
                        return result;
                    case S::forbidden:
                        result.status = PublicMediaImportAdmissionStatus::forbidden;
                        return result;
                    case S::idempotencyConflict:
                        result.status =
                            PublicMediaImportAdmissionStatus::idempotencyConflict;
                        return result;
                    case S::conflict:
                        result.status = PublicMediaImportAdmissionStatus::conflict;
                        return result;
                    case S::unavailable: return result;
                }
                // Commit of ALL source operations precedes any assignment.
                // If this daemon is interrupted here, the existing runtime
                // tick dispatches the earliest accepted operation after restart.
                progressDurableMediaImportBatches();
                result.batchId = batch.batchId;
                for (std::size_t index = 0;
                     index < admitted.operations.size(); ++index) {
                    const auto& original = admitted.operations[index];
                    const auto observed = mutationOperationRepository_->findById(
                        original.operationId);
                    if (!observed.ok()) return {};
                    PublicOperationResource resource;
                    resource.operationId = observed.operation.operationId;
                    resource.backendId = observed.operation.backendId;
                    resource.state =
                        vdrsuite::operations::mutationOperationStateName(
                            observed.operation.state);
                    resource.resourceRevision =
                        observed.operation.operationRevision;
                    result.batchOperations.push_back(resource);
                    result.batchSourceIds.push_back(batch.sources[index].sourceId);
                }
                result.operation = result.batchOperations.front();
                result.status = admitted.status == S::accepted
                    ? PublicMediaImportAdmissionStatus::accepted
                    : PublicMediaImportAdmissionStatus::replayed;
                return result;
            }
            const auto accepted = service.admit(input);
            using Status = vdrsuite::addons::MediaImportOperationAdmissionStatus;
            switch (accepted.status)
            {
                case Status::accepted:
                case Status::replayed: break;
                case Status::invalid:
                    result.status = PublicMediaImportAdmissionStatus::invalid;
                    return result;
                case Status::forbidden:
                    result.status = PublicMediaImportAdmissionStatus::forbidden;
                    return result;
                case Status::idempotencyConflict:
                    result.status = PublicMediaImportAdmissionStatus::idempotencyConflict;
                    return result;
                case Status::conflict:
                    result.status = PublicMediaImportAdmissionStatus::conflict;
                    return result;
                case Status::unavailable: return result;
            }
            auto durable = accepted.operation;
            using State = vdrsuite::operations::MutationOperationState;
            // The first caller and a replay both drive the SAME operation
            // through the existing Agent command table. A prior terminal
            // result must never be submitted again.
            if (durable.state == State::accepted ||
                durable.state == State::dispatching)
            {
                RequestSecurityContext system;
                system.authenticationState = AuthenticationState::Authenticated;
                system.actor = {"media_import_admission", ActorType::System,
                                "Media Import admission", true};
                vdrsuite::agent::BackendAgentMediaImportAssignmentService assigner(
                    *mutationOperationRepository_, *backendAgentCommandRepository_,
                    *backendAgentRepository_, *mediaImportOperationFence_);
                const auto assigned = assigner.assign(
                    system, durable.operationId, now);
                if (!assigned.accepted) return result;
                const auto current =
                    mutationOperationRepository_->findById(durable.operationId);
                if (!current.ok()) return result;
                durable = current.operation;
            }
            result.status = accepted.status == Status::accepted
                ? PublicMediaImportAdmissionStatus::accepted
                : PublicMediaImportAdmissionStatus::replayed;
            result.operation.operationId = durable.operationId;
            result.operation.backendId = durable.backendId;
            result.operation.state =
                vdrsuite::operations::mutationOperationStateName(durable.state);
            result.operation.resourceRevision = durable.operationRevision;
            return result;
}
