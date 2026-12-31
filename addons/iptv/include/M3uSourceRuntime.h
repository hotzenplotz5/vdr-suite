#pragma once
#include <mutex>
#include "IptvCatalogSuggestions.h"
#include "M3uPersistentCatalog.h"
#include "XtreamStatus.h"
#include <string_view>

namespace vdrsuite::iptv {
// Single daemon-owned source configuration and refresh entry point. The
// authorized caller supplies a backend and actual URL/file bytes, never a
// client-selected host filesystem path. The directory is provisioned privately
// by the existing state owner, and no activation or grant is inferred here.
class M3uSourceRuntime final {
public:
    M3uSourceRuntime(IptvCatalogRepository& repository, std::string privateDirectory)
      : repository_(repository), directory_(std::move(privateDirectory)),
        locators_(directory_), catalog_(repository_,locators_) {}
    M3uSourceRuntime(const M3uSourceRuntime&) = delete;
    M3uSourceRuntime& operator=(const M3uSourceRuntime&) = delete;
    bool initialize();
    std::string guideStatus(const std::string& source, std::int64_t revision) const;
    // Opaque file-version indicator only; never returns the provider URL.
    std::string guideProviderVersion(const SourceMetadata&) const;
    enum class GuideProviderResult { saved, invalid, conflict, unavailable };
    GuideProviderResult saveGuideProvider(const SourceMetadata&,const std::string& expectedVersion,
        std::string_view input,std::string* savedVersion=nullptr);
    const XtreamStatus& accounts() const { return accounts_; }
    std::optional<SourceMetadata> create(const std::string& backend, const std::string& name,
        const std::string& kind, std::string_view input);
    bool update(const SourceMetadata& expected, const std::string& name,
        const std::string& kind, std::string_view input);
    PersistentRefreshResult refresh(const SourceMetadata& expected, const M3uLimits& limits = {},
        const M3uCancellationCheck& cancellation = {}, const std::function<bool()>& mayPublish = {});
    // Explicit, backend-only on-demand expansion; call from the existing worker.
    // The generation and source revision are checked again after provider I/O.
    bool refreshVodEpisodes(const SourceMetadata&,const VodState&,const std::string& seriesId,
        const M3uCancellationCheck& cancellation={},const std::function<bool()>& mayPublish={});
    std::optional<std::string> resolve(const SourceMetadata& expected, const std::string& entryId);
    // Private Xtream VOD locator, after caller authorization. No network I/O,
    // playback grant, or fallback to live identity. Recheck on session admission.
    std::optional<std::string> resolveXtreamVod(const SourceMetadata&,const VodState&,
        const std::string& type,const std::string& id);
    // Optional catalog, set once before workers start.
    void setCatalog(std::shared_ptr<ICatalogSuggestions> catalog) { suggestions_=std::move(catalog); }
    ICatalogSuggestions* catalog() const { return suggestions_.get(); }
    void setLogos(std::shared_ptr<ICatalogLogos> logos) { logos_=std::move(logos); }
    ICatalogLogos* logos() const { return logos_.get(); }
    // Applies the stored configuration of the backend to the catalog.
    void syncCatalog(const std::string& backend);
    std::optional<std::string> catalogLogo(const std::string& backend,const std::string& name);
    CatalogBrowseView browseCatalog(const std::string& backend,const CatalogBrowseQuery& query);
    // Stored mappings first, then suggestions. Hints and manual keys stay here.
    CatalogView suggest(const SourceMetadata& source,const std::vector<CatalogRow>& rows,
        const std::string& query={},bool details=true);
    // target: "Channel.cc[@Feed]", or "-" to remove the user's mapping.
    enum class MappingResult { saved, unknownEntry, unknownChannel, conflict };
    MappingResult saveMapping(const SourceMetadata& source,const std::string& entryId,const std::string& target);
    // JSON object for the settings view.
    std::string catalogStatus(const std::string& backend);
private:
    std::shared_ptr<ICatalogSuggestions> suggestions_;
    std::shared_ptr<ICatalogLogos> logos_;
    std::mutex catalogConfigMutex_;  // a stale read must not re-enable
    IptvCatalogRepository& repository_;
    std::string directory_;
    XtreamStatus accounts_;
    M3uPrivateLocators locators_;
    M3uPersistentCatalog catalog_;
};
}
