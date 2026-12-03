#pragma once

#include "AddonProviderAdmission.h"

#include <string>

namespace vdrsuite::addons {

// Root-owned on-disk approval, never a manifest or HTTP parameter.
// Result is non-executing installation evidence only, not a grant.
enum class RootApprovalStatus {
    approved, revoked, missing, invalidRoot, unsafeDirectory,
    unsafeRecord, invalidRecord, changedDuringRead, ioError
};

struct RootApprovalResult {
    RootApprovalStatus status = RootApprovalStatus::missing;
    InstallOrigin origin = InstallOrigin::absent;
    std::string version;
    std::string sha256;
    bool approved() const { return status == RootApprovalStatus::approved; }
};

// Local reads prefer the checksum shipped in the protected package manifest
// over an old positive manual record. Explicit revocation or unsafe legacy
// records still win. Scoped reads continue to use only the fixed scope.
// Accepts the existing JSON fields independently of whitespace/key order,
// with independently verified root ownership, safe modes and file identity.
// An optional backendId is accepted only in the matching scoped record.
// Core may independently compare a distribution package's expected digest
// with an authenticated observation for that backend. A local legacy record
// is never a Core fallback.
RootApprovalResult readRootMediaToolsApproval(
    const std::string& root, const std::string& backendId = {});

} // namespace vdrsuite::addons
