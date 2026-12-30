#pragma once

#include "RecordingMetadataCandidateProvider.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <map>
#include <mutex>
#include <string>
#include <tuple>

// Internal provider-result reuse only. Public resolver authorization and
// no-store HTTP responses remain the responsibility of the existing API.
class MovieMetadataMatchCache
{
public:
    using Clock = std::chrono::steady_clock;
    // Backend, provider language, credential digest, exact title, release year, media kind.
    using Key = std::tuple<std::string, std::string,
        std::array<unsigned char, 32>, std::string, int, RecordingMetadataCandidateKind>;
    static constexpr std::size_t MaximumEntries = 128;
    static constexpr std::size_t MaximumTextBytes = 16U * 1024U;
    static constexpr auto Lifetime = std::chrono::seconds(300);

    bool get(const Key& key, RecordingMetadataCandidate& candidate,
             Clock::time_point now = Clock::now())
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = entries_.find(key);
        if (it == entries_.end()) return false;
        if (now >= it->second.expires)
        {
            entries_.erase(it);
            return false;
        }
        it->second.lastUse = ++serial_;
        candidate = it->second.candidate;
        return true;
    }

    void put(const Key& key, const RecordingMetadataCandidate& candidate,
             Clock::time_point now = Clock::now())
    {
        auto bytes = candidate.collectionId.size() + candidate.collectionName.size();
        for (const auto& genre : candidate.genres) bytes += genre.size();
        bytes += candidate.providerId.size() +
            candidate.externalNamespace.size() + candidate.externalId.size() +
            candidate.parentExternalId.size() + candidate.title.size() +
            candidate.originalTitle.size() + candidate.overview.size() +
            candidate.releaseDate.size() + candidate.posterReference.size() +
            candidate.backdropReference.size() + std::get<0>(key).size() +
            std::get<1>(key).size() + std::get<3>(key).size();
        if (bytes > MaximumTextBytes) return;
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto it = entries_.begin(); it != entries_.end();)
        {
            if (now >= it->second.expires) it = entries_.erase(it);
            else ++it;
        }
        // Keep the first completed result's fixed expiry, even if another
        // concurrent resolver finished the same search after it.
        const auto existing = entries_.find(key);
        if (existing != entries_.end())
        {
            // Enrich the same confirmed identity without extending its expiry.
            auto& current = existing->second.candidate;
            if (candidate.facetsAvailable && !current.facetsAvailable &&
                current.externalId == candidate.externalId &&
                current.externalNamespace == candidate.externalNamespace)
            {
                current.facetsAvailable = true;
                current.genres = candidate.genres;
                current.collectionId = candidate.collectionId;
                current.collectionName = candidate.collectionName;
            }
            return;
        }
        if (entries_.size() >= MaximumEntries)
        {
            const auto oldest = std::min_element(entries_.begin(), entries_.end(),
                [](const auto& a, const auto& b) {
                    return a.second.lastUse < b.second.lastUse;
                });
            entries_.erase(oldest);
        }
        entries_.emplace(key, Entry{candidate, now + Lifetime, ++serial_});
    }

private:
    struct Entry
    {
        RecordingMetadataCandidate candidate;
        Clock::time_point expires;
        unsigned long long lastUse;
    };
    std::mutex mutex_;
    std::map<Key, Entry> entries_;
    unsigned long long serial_ = 0;
};
