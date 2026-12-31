#pragma once
#include "IptvCatalogRepository.h"
#include "M3uHttpSource.h"
#include "M3uPrivateLocators.h"

namespace vdrsuite::iptv {
enum class PersistentRefreshState { published, stale, acquisitionFailed, privateStorageFailed, repositoryFailed };
struct PersistentRefreshResult {
    PersistentRefreshState state;
    M3uRefreshResult acquisition = M3uRefreshResult::stale;
    long httpStatus = 0;
    std::string publishedGeneration{};
    bool vodPublished=false;
};

// Internal composition of the existing acquisition and durable catalog owners.
// Call only on an authorized backend worker, with a pre-resolved source input.
// This does not implement API admission, scheduling or MediaSession itself.
class M3uPersistentCatalog final {
public:
    M3uPersistentCatalog(IptvCatalogRepository& repository, const M3uPrivateLocators& locators)
      : repository_(repository),locators_(locators) {}
    PersistentRefreshResult publishLive(const SourceMetadata& source,const M3uCatalog& catalog,
        const M3uCancellationCheck& cancellation,const std::function<bool()>& mayPublish);
    PersistentRefreshResult refreshStream(const SourceMetadata& source, std::istream& input,
                                          const M3uLimits& limits = {}, const M3uCancellationCheck& cancellation = {},
                                        const std::function<bool()>& mayPublish = {});
    PersistentRefreshResult refreshHttp(const SourceMetadata& source, const std::string& url,
                                        const M3uLimits& limits = {}, const M3uCancellationCheck& cancellation = {},
                                        const std::function<bool()>& mayPublish = {});
    // Backend-only. Recheck at actual session admission too; this is not a
    // grant. Non-HTTP(S) and relative locators are not playable in this slice.
    std::optional<std::string> resolve(const SourceMetadata& source, const std::string& entryId);
    std::optional<std::string> resolveVod(const SourceMetadata&,const VodState&,
        const std::string& type,const std::string& id);
private:
    PersistentRefreshState persist(const SourceMetadata& source, const std::string& generation,
                                   const M3uCatalog& catalog, const M3uCancellationCheck& cancellation,
                                   const std::function<bool()>& mayPublish);
    IptvCatalogRepository& repository_;
    const M3uPrivateLocators& locators_;
};
}
