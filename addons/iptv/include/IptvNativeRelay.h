// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "IptvNativeImport.h"
#include "M3uSourceRuntime.h"
#include <atomic>
#include <mutex>
#include <thread>

namespace vdrsuite::iptv {
// Linux VDR-local transport. Only the configured VDR uid can open bound rows.
class IptvNativeRelay final {
public:
    using Enabled=std::function<bool()>;
    IptvNativeRelay(Database&,IptvCatalogRepository&,M3uSourceRuntime&,std::string backend,
                    unsigned uid,Enabled enabled,unsigned port=18992);
    ~IptvNativeRelay();
    std::optional<NativeTsRoute> prepare(const SourceMetadata&,const CatalogRow&);
private:
    bool listenLocal();
    void acceptLocal();
    void stream(int fd);
    std::optional<std::string> resolve(const std::string&,const std::string&);
    Database& db_;
    IptvCatalogRepository& catalog_;
    M3uSourceRuntime& runtime_;
    std::string backend_;
    unsigned uid_,port_;
    Enabled enabled_;
    int listener_=-1;
    std::mutex mutex_;
    std::atomic<bool> stop_{false};
    std::thread listenerThread_;
    struct Slot {std::thread thread;std::atomic<bool> busy{false};};
    Slot slots_[4];
};
}
