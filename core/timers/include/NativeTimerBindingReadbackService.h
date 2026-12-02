#pragma once

#include "NativeTimerBinding.h"
#include "NativeTimerObservation.h"

namespace vdrsuite::timers
{

class NativeTimerBindingRepository;

enum class NativeTimerBindingReadbackStatus
{
    refreshed,
    alreadyCurrent,
    unboundObservation,
    staleGeneration,
    staleObservation,
    reconciliationRequired,
    repositoryConflict,
    repositoryError,
    invalid,
};

struct NativeTimerBindingReadbackResult
{
    NativeTimerBindingReadbackStatus status =
        NativeTimerBindingReadbackStatus::repositoryError;
    NativeTimerBinding binding;

    bool ok() const
    {
        return status == NativeTimerBindingReadbackStatus::refreshed
            || status == NativeTimerBindingReadbackStatus::alreadyCurrent;
    }
};

class NativeTimerBindingReadbackService
{
public:
    explicit NativeTimerBindingReadbackService(
        NativeTimerBindingRepository& repository);

    // Applies only semantically unchanged present observations. Changed or
    // previously-missing state is returned for reconciliation instead of being
    // overwritten. There is no implicit discovery/adoption and no hidden retry
    // after an optimistic-concurrency conflict. A delayed acquisition may
    // also carry the selected binding identity/revision; check that exact
    // revision in the same read used for the repository CAS below.
    NativeTimerBindingReadbackResult applyPresentObservation(
        const NativeTimerObservation& observation,
        bool passiveFreshnessRefresh = false,
        const std::string& expectedBindingId = {},
        const std::string& expectedBindingRevision = {});

private:
    NativeTimerBindingRepository& repository_;
};

}
