#pragma once

#include "NativeTimerObservation.h"
#include "NativeTimerSpecification.h"
#include "VdrTimer.h"

#include <cstdint>
#include <string>
#include <vector>

class IHttpClient;

namespace vdrsuite::vdr
{
// One direct RESTfulAPI MODIFY readback. Unlike cached VdrSnapshots, a
// current HTTP 200 is required. An independent strict inventory and the
// field mapper must agree on EVERY native Timer ID, or verification fails.
enum class NativeTimerModifyReadStatus {
    observed, invalidRequest, unavailable, inconsistent, notFound
};
struct NativeTimerModifyReadRequest {
    std::string backendId;
    std::uint64_t backendGeneration = 0;
    std::string backendNativeTimerId;
    std::int64_t observedAt = 0;
    std::int64_t notBefore = 0;
    // Only a dispatched UPDATE may discover a changed RESTfulAPI tuple ID.
    bool allowIdentityChange = false;
    vdrsuite::timers::NativeTimerSpecification expectedSpecification;
};
struct NativeTimerModifyReadResult {
    NativeTimerModifyReadStatus status = NativeTimerModifyReadStatus::unavailable;
    vdrsuite::timers::NativeTimerObservation observation;
    bool ok() const { return status == NativeTimerModifyReadStatus::observed; }
};
class RestfulApiNativeTimerModifyReadbackReader {
public:
    explicit RestfulApiNativeTimerModifyReadbackReader(IHttpClient& httpClient);
    NativeTimerModifyReadResult read(const NativeTimerModifyReadRequest& request) const;

    // One passive lifecycle pass only. This is never mutation readback
    // evidence and must not survive the caller's current refresh cycle.
    class PassiveInventory {
    public:
        PassiveInventory() = default;
    private:
        friend class RestfulApiNativeTimerModifyReadbackReader;
        std::string backendId;
        std::uint64_t generation = 0;
        std::int64_t observedAt = 0;
        std::vector<VdrTimer> timers;
    };
    NativeTimerModifyReadResult readPassive(
        const NativeTimerModifyReadRequest& request, PassiveInventory& inventory) const;
private:
    NativeTimerModifyReadResult readImpl(
        const NativeTimerModifyReadRequest& request, PassiveInventory* passive) const;
    IHttpClient& httpClient_;
};
}
