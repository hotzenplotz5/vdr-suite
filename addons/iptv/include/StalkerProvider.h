// SPDX-License-Identifier: GPL-3.0-or-later
// Stalker/Ministra live catalog parsing. Protocol behavior follows IPTVnator
// 7e80089e (MIT); no code copied. No network, session, persistence or links.
#pragma once
#include "M3uCatalog.h"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vdrsuite::iptv {

// PortalError: the portal answered with js.error, for example because it has no
// get_all_channels. Authentication failures are the session's concern.
enum class StalkerParseStatus { Ok, PortalError, Malformed, LimitExceeded, Cancelled };

struct StalkerGenre {
    std::string id, title;
    bool censored = false;
};
struct StalkerGenres {
    StalkerParseStatus status = StalkerParseStatus::Malformed;
    std::vector<StalkerGenre> genres;
};
struct StalkerChannels {
    StalkerParseStatus status = StalkerParseStatus::Malformed;
    // Backend-only. M3uEntry::url holds the raw provider command, NOT a media
    // URL: it must not reach M3uPersistentCatalog::resolve or a player as is.
    // Attributes: media=false, stalker-id (private source-scoped identity),
    // and when supplied tvg-id (XMLTV ID), tvg-chno, tvg-logo (absolute
    // HTTP(S) only), stalker-tmp-link and stalker-load-balancing ("0"/"1";
    // absent means unknown and must not be treated as a static link).
    M3uCatalog catalog;
    // Paging metadata of get_ordered_list, when the portal supplies it.
    std::optional<std::uint64_t> totalItems, pageSize;
};

// itv/get_genres. The "*" (all channels) pseudo genre is omitted.
StalkerGenres parseStalkerGenres(const std::string& body,
    const M3uLimits& limits = {}, const M3uCancellationCheck& cancellation = {});

// itv/get_all_channels or one itv/get_ordered_list page. Rows without usable
// id, name or cmd are counted in catalog.incomplete. Duplicate IDs reject the
// reply. Any status other than Ok returns no entries. An empty Ok result does
// not authorize replacing a last-good catalog. Limits apply per reply; a paging
// caller also has to bound the accumulated pages.
StalkerChannels parseStalkerChannels(const std::string& body,
    const std::vector<StalkerGenre>& genres, const M3uLimits& limits = {},
    const M3uCancellationCheck& cancellation = {});
}
