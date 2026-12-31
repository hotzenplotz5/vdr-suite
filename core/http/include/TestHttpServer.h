#ifndef TEST_HTTP_SERVER_H
#define TEST_HTTP_SERVER_H

#include "AccountabilityEventRepository.h"
#include "ApiRouter.h"
#include "BrowserSessionAuthenticator.h"
#include "BrowserSessionCredentialRepository.h"
#include "BrowserSessionHttpGate.h"
#include "BrowserSessionHttpService.h"
#include "BrowserSessionIssuanceService.h"
#include "BrowserSessionLifecycleService.h"
#include "BrowserSessionRetentionService.h"
#include "CredentialVerifierRepository.h"
#include "DevicePairingRequestRepository.h"
#include "DeviceCredentialVerifierRepository.h"
#include "DeviceCredentialAuthenticator.h"
#include "DeviceGrantAdministrationService.h"
#include "DevicePlaybackAccountBindingService.h"
#include "DeviceLifecycleAdministrationService.h"
#include "DeviceCredentialRotationService.h"
#include "DevicePairingRequestService.h"
#include "FirstAdminBootstrapRepository.h"
#include "FirstAdminClaimHttpService.h"
#include "FirstAdminClaimService.h"
#include "HumanAccountAdministrationRepository.h"
#include "HumanAccountAdministrationService.h"
#include "HumanAccountCreationRepository.h"
#include "HumanAccountCreationService.h"
#include "HumanAccountCredentialAdministrationService.h"
#include "HumanAccountCredentialSessionReadRepository.h"
#include "HumanAccountCredentialSessionReadService.h"
#include "HumanAccountGrantAdministrationService.h"
#include "HumanAccountSessionAdministrationService.h"
#include "HumanAccountRepository.h"
#include "HumanPasswordBrowserAuthenticator.h"
#include "Database.h"
#include "IEpgArtworkHttpProvider.h"
#include "IHttpServer.h"
#include "ManagedBasicAuthenticator.h"
#include "PersistentIdentityResolver.h"
#include "SecurityHttpGate.h"
#include "SecurityIdentityProvisioningRepository.h"
#include "SecurityIdentityRepository.h"
#include "SecurityPermissionGrantRepository.h"

#include <map>
#include <vector>
#include <memory>
#include <functional>
#include <utility>

class DeviceLiveEventHub;

class TestHttpServer : public IHttpServer, public IEpgArtworkHttpProvider
{
public:
    using AddonActivationMutation = std::function<ApiResponse(
        const RequestSecurityContext&, const std::string&)>;
    using AddonActivationLookup = std::function<ApiResponse(
        const RequestSecurityContext&, const std::string&)>;
    using AddonSourceMutation = std::function<ApiResponse(
        const RequestSecurityContext&, const std::string&)>;
    using AddonSourceLookup = std::function<ApiResponse(
        const RequestSecurityContext&, const std::string&)>;

    explicit TestHttpServer(
        ApiRouter& apiRouter,
        std::shared_ptr<DeviceLiveEventHub> eventHub = nullptr,
        HumanAccountGrantAdministrationService::AddonGrantEligibility
            addonGrantEligibility = {},
        AddonActivationMutation addonActivationMutation = {},
        AddonActivationLookup addonActivationLookup = {},
        AddonSourceMutation addonSourceMutation = {},
        AddonSourceLookup addonSourceLookup = {});
    TestHttpServer(
        ApiRouter& apiRouter,
        HumanAccountGrantAdministrationService::AddonGrantEligibility
            addonGrantEligibility,
        AddonActivationMutation addonActivationMutation,
        AddonActivationLookup addonActivationLookup,
        AddonSourceMutation addonSourceMutation = {},
        AddonSourceLookup addonSourceLookup = {});
    ~TestHttpServer() override;
    void setImageGalleryActivation(AddonActivationMutation mutation,
                                   AddonActivationLookup lookup)
    {
        imageActivationMutation_ = std::move(mutation);
        imageActivationLookup_ = std::move(lookup);
    }

    void setMusicActivation(AddonActivationMutation mutation, AddonActivationLookup lookup)
    {
        musicActivationMutation_ = std::move(mutation);
        musicActivationLookup_ = std::move(lookup);
    }

    void setImageGalleryApi(AddonSourceMutation mutation, AddonSourceLookup lookup)
    {
        imageSourcesMutation_ = std::move(mutation);
        imageGalleryLookup_ = std::move(lookup);
    }

    using MusicReadLookup = std::function<ApiResponse(const RequestSecurityContext&,
        const std::string&, DeferredProviderRead*)>;
    void setMusicReadApi(AddonSourceLookup lookup)
    {
        musicReadLookup_ = [lookup=std::move(lookup)](const RequestSecurityContext& context,
            const std::string& path, DeferredProviderRead*) { return lookup(context,path); };
    }
    void setMusicReadApi(MusicReadLookup lookup)
    {
        musicReadLookup_ = std::move(lookup);
    }

    using MusicMutationLookup = std::function<ApiResponse(const RequestSecurityContext&,
        const std::string&,const std::string&,const std::string&)>;
    void setMusicMutationApi(MusicMutationLookup lookup) { musicMutationLookup_=std::move(lookup); }

    void setWeatherActivation(AddonActivationMutation mutation,AddonActivationLookup lookup) {
        weatherActivationMutation_=std::move(mutation);
        weatherActivationLookup_=std::move(lookup);
    }
    void setWeatherApi(MusicReadLookup lookup, MusicMutationLookup mutation) {
        weatherReadLookup_=std::move(lookup); weatherMutationLookup_=std::move(mutation);
    }

    using IptvBrowseLookup = std::function<ApiResponse(const RequestSecurityContext&,
        const std::string&, const std::string&, DeferredProviderRead*)>;
    void setIptvActivation(AddonActivationMutation mutation,AddonActivationLookup lookup) {
        iptvActivationMutation_=std::move(mutation);
        iptvActivationLookup_=std::move(lookup);
    }
    void setIptvBrowseApi(IptvBrowseLookup lookup) { iptvBrowseLookup_=std::move(lookup); }
    void setIptvSourceMutation(AddonSourceMutation mutation) { iptvSourceMutation_=std::move(mutation); }
    using IptvRefreshMutation=std::function<ApiResponse(const RequestSecurityContext&,
        const std::string&,const std::string&)>;
    using DvbGuideMutation=std::function<ApiResponse(const RequestSecurityContext&,
        const std::string&,const std::string&,bool,DeferredProviderRead*)>;
    void setDvbGuideMutation(DvbGuideMutation mutation) {dvbGuideMutation_=std::move(mutation);}
    void setIptvGuideMutation(IptvRefreshMutation mutation) {iptvGuideMutation_=std::move(mutation);}
    void setIptvImportMutation(IptvRefreshMutation mutation) {iptvImportMutation_=std::move(mutation);}
    void setIptvRefreshMutation(IptvRefreshMutation mutation) {iptvRefreshMutation_=std::move(mutation);}
    using IptvPlaybackMutation = std::function<ApiResponse(const RequestSecurityContext&,
        const std::string& body,const std::string& admittedBackend,DeferredProviderRead*,const std::function<bool()>&)>;
    void setIptvPlaybackMutation(IptvPlaybackMutation mutation) {iptvPlaybackMutation_=std::move(mutation);}

    HttpServerResponse handleRequest(
        const HttpServerRequest& request) const override;

    HttpServerResponse getEpgArtwork(
        const std::string& backendId,
        const std::string& channelId,
        const std::string& eventId) const override
    {
        const ApiResponse response = apiRouter_.getEpgArtwork(
            backendId,
            channelId,
            eventId);

        return mapApiResponse(
            response.statusCode,
            response.contentType,
            response.body,
            response.headers);
    }

    bool securityReady() const
    {
        return securityReady_;
    }

private:
    ApiRouter& apiRouter_;
    std::shared_ptr<DeviceLiveEventHub> deviceEventHub_;
    AddonActivationMutation addonActivationMutation_;
    AddonActivationLookup addonActivationLookup_;
    AddonSourceMutation addonSourceMutation_;
    AddonSourceLookup addonSourceLookup_;
    AddonActivationMutation imageActivationMutation_;
    AddonActivationLookup imageActivationLookup_;
    AddonSourceMutation imageSourcesMutation_;
    AddonSourceLookup imageGalleryLookup_;
    AddonActivationMutation musicActivationMutation_;
    AddonActivationLookup musicActivationLookup_;
    MusicReadLookup musicReadLookup_;
    MusicMutationLookup musicMutationLookup_;
    AddonActivationMutation weatherActivationMutation_;
    AddonActivationLookup weatherActivationLookup_;
    MusicReadLookup weatherReadLookup_;
    MusicMutationLookup weatherMutationLookup_;
    AddonActivationMutation iptvActivationMutation_;
    AddonActivationLookup iptvActivationLookup_;
    IptvBrowseLookup iptvBrowseLookup_;
    AddonSourceMutation iptvSourceMutation_;
    IptvRefreshMutation iptvRefreshMutation_,iptvImportMutation_,iptvGuideMutation_;
    DvbGuideMutation dvbGuideMutation_;
    IptvPlaybackMutation iptvPlaybackMutation_;
    std::unique_ptr<Database> securityDatabase_;
    std::unique_ptr<AccountabilityEventRepository>
        accountabilityEventRepository_;
    std::unique_ptr<SecurityIdentityRepository>
        securityIdentityRepository_;
    std::unique_ptr<SecurityIdentityProvisioningRepository>
        securityIdentityProvisioningRepository_;
    std::unique_ptr<CredentialVerifierRepository>
        credentialVerifierRepository_;
    std::unique_ptr<DevicePairingRequestRepository>
        devicePairingRequestRepository_;
    std::unique_ptr<DeviceCredentialVerifierRepository>
        deviceCredentialVerifierRepository_;
    std::unique_ptr<DeviceCredentialAuthenticator>
        deviceCredentialAuthenticator_;
    std::unique_ptr<DevicePairingRequestService>
        devicePairingRequestService_;
    std::unique_ptr<HumanAccountRepository>
        humanAccountRepository_;
    std::unique_ptr<HumanAccountAdministrationRepository>
        humanAccountAdministrationRepository_;
    std::unique_ptr<HumanAccountAdministrationService>
        humanAccountAdministrationService_;
    std::unique_ptr<HumanAccountCreationRepository>
        humanAccountCreationRepository_;
    std::unique_ptr<HumanAccountCreationService>
        humanAccountCreationService_;
    std::unique_ptr<HumanAccountGrantAdministrationService>
        humanAccountGrantAdministrationService_;
    std::unique_ptr<DeviceGrantAdministrationService>
        deviceGrantAdministrationService_;
    std::unique_ptr<DevicePlaybackAccountBindingService>
        devicePlaybackAccountBindingService_;
    std::unique_ptr<DeviceLifecycleAdministrationService>
        deviceLifecycleAdministrationService_;
    std::unique_ptr<DeviceCredentialRotationService>
        deviceCredentialRotationService_;
    std::unique_ptr<HumanAccountCredentialSessionReadRepository>
        humanAccountCredentialSessionReadRepository_;
    std::unique_ptr<HumanAccountCredentialSessionReadService>
        humanAccountCredentialSessionReadService_;
    std::unique_ptr<HumanAccountCredentialAdministrationService>
        humanAccountCredentialAdministrationService_;
    std::unique_ptr<HumanAccountSessionAdministrationService>
        humanAccountSessionAdministrationService_;
    std::unique_ptr<FirstAdminBootstrapRepository>
        firstAdminBootstrapRepository_;
    std::unique_ptr<FirstAdminClaimService>
        firstAdminClaimService_;
    std::unique_ptr<FirstAdminClaimHttpService>
        firstAdminClaimHttpService_;
    std::unique_ptr<BrowserSessionCredentialRepository>
        browserSessionCredentialRepository_;
    std::unique_ptr<SecurityPermissionGrantRepository>
        securityPermissionGrantRepository_;
    std::unique_ptr<BrowserSessionAuthenticator>
        browserSessionAuthenticator_;
    std::unique_ptr<ManagedBasicAuthenticator>
        managedBasicAuthenticator_;
    std::unique_ptr<HumanPasswordBrowserAuthenticator>
        humanPasswordBrowserAuthenticator_;
    std::unique_ptr<PersistentIdentityResolver>
        persistentIdentityResolver_;
    std::unique_ptr<BrowserSessionIssuanceService>
        browserSessionIssuanceService_;
    std::unique_ptr<BrowserSessionLifecycleService>
        browserSessionLifecycleService_;
    std::unique_ptr<BrowserSessionRetentionService>
        browserSessionRetentionService_;
    std::unique_ptr<BrowserSessionHttpService>
        browserSessionHttpService_;
    std::unique_ptr<BrowserSessionHttpGate>
        browserSessionHttpGate_;
    std::unique_ptr<SecurityHttpGate> securityHttpGate_;
    bool securityReady_ = false;

    HttpServerResponse mapApiResponse(
        int statusCode,
        const std::string& contentType,
        const std::string& body,
        const std::map<std::string, std::string>& headers) const;

    HttpServerResponse finalizeResponse(
        const RequestSecurityContext& context,
        HttpServerResponse response) const;
};

#endif
