// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "IptvCatalogRepository.h"
#include <functional>
#include <optional>

class Database;
namespace vdrsuite::iptv {
struct NativeTsRoute {
    // Trusted backend data only. The relay must own the fixed loopback path
    // /iptv/<sourceId>/<entryId>. No provider URLs, commands or PID strings.
    unsigned port, videoPid, videoType, audioPid, audioType;
};
struct NativeImportTarget {
    SourceMetadata source;
    std::string entryId;
    std::int64_t selectionVersion;
};
enum class NativeImportState {
    notAdmitted, stale, unavailable, conflict, outcomeUnknown, verified, alreadyVerified
};
struct NativeImportResult {
    NativeImportState state;
    std::string channelId{};
    int number=0;
};

// Blocking backend worker only. The owner supplies a live, probed local TS
// route and rechecks authorization. A retry of a reserved item only reads VDR.
class IptvNativeImport final {
public:
    using Admission=std::function<bool()>;
    using Route=std::function<std::optional<NativeTsRoute>(const SourceMetadata&,const CatalogRow&)>;
    IptvNativeImport(Database& db,IptvCatalogRepository& catalog,unsigned svdrpPort=6419)
        : db_(db),catalog_(catalog),port_(svdrpPort) {}
    NativeImportResult append(const NativeImportTarget&,const Admission&,const Route&);
private:
    Database& db_;
    IptvCatalogRepository& catalog_;
    unsigned port_;
};
}
