#pragma once
#include "BackendAgentMediaImportAuthorization.h"
#include "LocalMediaImportInventory.h"
#include "MediaToolsAgentExecutor.h"
#include "MediaImport.h"
#include "PinnedMediaImportAgentExecutor.h"
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <filesystem>
#include <system_error>
#include <exception>

class IBackendAgentControlPlaneTransport;

namespace vdrsuite::agent {

// BAS.3: classify the exception already raised by the existing source
// inspector. This is a diagnostic only, never an admission decision. The
// caller still returns the same bounded, path-free preview failureCode.
inline const char* mediaImportSourceInspectionFailure(const std::exception& error)
{
    const auto* filesystem =
        dynamic_cast<const std::filesystem::filesystem_error*>(&error);
    if (filesystem) {
        if (filesystem->code() == std::errc::no_such_file_or_directory)
            return "source_missing";
        if (filesystem->code() == std::errc::permission_denied)
            return "source_unreadable";
    }
    const std::string_view message(error.what());
    if (message == "unsupported source extension")
        return "format_unsupported";
    if (message == "source changed or is not a nonempty regular file")
        return "source_changed";
    return "source_invalid";
}

// The fixed runtime discovers installation on demand. Only the regular
// service constructs it; its existing checks govern effective capabilities.
inline bool shouldRegisterMediaToolsAutomatically(
    bool regularService, bool readOnlyConfiguration, bool probeNoop)
{
    return regularService && !readOnlyConfiguration && !probeNoop;
}

// The Agent composition's *only* local Media Import executor.
// Not installed by COMMAND_TYPES or untrusted manifest presence.
class BackendAgentMediaImportRuntime final
    : public vdrsuite::mediatools::IMediaImportAgentExecutor {
public:
    using CurrentContext = std::function<BackendAgentCommandClientContext()>;
    using KeepAlive = std::function<void()>;
    using EncodingProvider = std::function<vdrsuite::mediatools::MediaEncodingSettings()>;
    BackendAgentMediaImportRuntime(
        std::string trustedRoot, std::string backendId, std::string statePath,
        IBackendAgentControlPlaneTransport& transport,
        CurrentContext currentContext, KeepAlive keepAlive = {},
        vdrsuite::mediatools::MediaToolExecutables executables = {},
        EncodingProvider encodingProvider = {});
    bool available() override;
    bool verifiedInstallation(
        vdrsuite::mediatools::MediaToolsInstallationEvidence& out) override;
    bool listTrustedSourceIds(std::vector<std::string>& out) override;
    bool listTrustedSourceLabels(
        std::vector<vdrsuite::mediatools::MediaImportSourceLabel>& out) override;
    bool listTrustedSourceSnapshot(
        std::vector<std::string>& ids,
        std::vector<vdrsuite::mediatools::MediaImportSourceLabel>& labels,
        bool& partial) override;
    bool inspectTrustedSource(
        const std::string& sourceId,
        vdrsuite::mediatools::MediaImportSourcePreview& out) override;
    bool listTrustedSourceObservation(
        std::vector<std::string>& ids,
        std::vector<vdrsuite::mediatools::MediaImportSourceLabel>& labels,
        bool& partial, const std::string& selectedSourceId,
        vdrsuite::mediatools::MediaImportSourcePreview& preview) override;
    bool listTrustedSourceObservationCached(
        std::vector<std::string>& ids,
        std::vector<vdrsuite::mediatools::MediaImportSourceLabel>& labels,
        bool& partial, const std::string& selectedSourceId,
        const std::string& codecHint, std::uint64_t durationHint,
        vdrsuite::mediatools::MediaImportSourcePreview& preview) override;
    bool listTrustedSourceObservationWithEvidence(
        std::vector<std::string>& ids,
        std::vector<vdrsuite::mediatools::MediaImportSourceLabel>& labels,
        bool& partial, const std::string& selectedSourceId,
        const std::string& codecHint, std::uint64_t durationHint,
        vdrsuite::mediatools::MediaImportSourcePreview& preview,
        vdrsuite::mediatools::MediaToolsInstallationEvidence& installed) override;
    bool authorize(const BackendAgentCommandAssignment& assignment,
                   const std::string& backendId,
                   std::uint64_t generation) override;
    vdrsuite::mediatools::MediaImportAgentOutcome execute(
        const BackendAgentCommandAssignment& assignment) override;
    std::string takeRecordingEvidence() override;
    std::string takeMarkerEvidence() override;
    std::string takeFailureCode() override;
    // Installed once by the Agent with its existing local VDR connection.
    void setRecordingsRefresh(std::function<void()> refresh)
    { recordingsRefresh_ = std::move(refresh); }
    void refreshRecordings() override
    { if (recordingsRefresh_) recordingsRefresh_(); }
    std::vector<std::string> unpublishedArchiveTokens(
        const std::vector<std::string>& tokens) override;
    std::string takeFailureArchiveEvidence() override;
private:
    std::function<void()> recordingsRefresh_;
    bool inspectResolvedSource(
        const std::string& sourceId,
        const vdrsuite::mediatools::LocalMediaImportSource& local,
        vdrsuite::mediatools::MediaImportSourcePreview& out,
        const std::string& codecHint = {},
        std::uint64_t durationHint = 0);
    std::string trustedRoot_;
    std::string backendId_;
    CurrentContext currentContext_;
    KeepAlive keepAlive_;
    vdrsuite::mediatools::MediaToolExecutables executables_;
    EncodingProvider encodingProvider_;
    vdrsuite::mediatools::RootOwnedMediaImportInventory inventory_;
    ReceiptRevalidatingMediaImportAuthorization authorization_;
    std::unique_ptr<vdrsuite::mediatools::PinnedMediaImportAgentExecutor>
        currentExecution_;
    bool executionConsumed_ = false;
};
} // namespace vdrsuite::agent
