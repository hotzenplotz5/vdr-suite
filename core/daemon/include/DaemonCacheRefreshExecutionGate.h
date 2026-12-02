#pragma once

#include <mutex>
#include <utility>

class DaemonCacheRefreshExecutionGate
{
public:
    using Lease = std::unique_lock<std::mutex>;

    static Lease acquire()
    {
        return Lease(mutex());
    }

    // External readback must not hold the shared cache-write coordination
    // lease. The caller retains its worker ownership and revalidates the
    // result after this restores the lease, including on exceptions.
    template <typename Read>
    static auto runOutsideLease(Lease& lease, Read&& read)
    {
        lease.unlock();
        try {
            auto result = std::forward<Read>(read)();
            lease.lock();
            return result;
        } catch (...) {
            if (!lease.owns_lock()) lease.lock();
            throw;
        }
    }

private:
    static std::mutex& mutex()
    {
        static std::mutex instance;
        return instance;
    }
};
