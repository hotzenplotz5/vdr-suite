#pragma once

#include "VdrRecording.h"

#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

class Database;

struct VdrRecordingCacheStatus
{
    std::string backendId;
    std::string state = "empty";
    int totalCount = 0;
    std::string startedAt;
    std::string finishedAt;
    std::string lastError;

    // During an ordinary refresh the previous committed inventory remains
    // readable until the replacement transaction commits. This does not
    // authorize playback, mutation, or reads of an unavailable backend.
    bool hasReadableInventory() const
    {
        return state == "ready" || (state == "warming" && totalCount > 0);
    }

    // Only for already identified artwork bytes. A failed refresh does not
    // erase the committed images; inventory freshness and mutation rules
    // remain unchanged. The caller still validates backend and asset identity.
    bool hasReadableArtworkInventory() const
    {
        return hasReadableInventory() || (state == "stale" && totalCount > 0);
    }
};

struct VdrRecordingFolderEntry
{
    std::string name;
    std::string path;
    int recordingCount = 0;
    bool singleRecordingLeaf = false;
    VdrRecording singleRecording;
    // Home-only representative, never a navigable recording leaf.
    bool hasRepresentativeRecording = false;
    VdrRecording representativeRecording;
};

struct VdrRecordingFolderPage
{
    std::string backendId;
    std::string path;
    std::string parentPath;
    std::string cacheState = "empty";
    bool cacheReady = false;
    int totalCount = 0;
    int folderCount = 0;
    int recordingCount = 0;
    int limit = 50;
    int offset = 0;
    std::vector<VdrRecordingFolderEntry> folders;
    std::vector<VdrRecording> recordings;
    int singleRecordingLeafCount = 0;
};

class VdrRecordingCacheRepository
{
public:
    // Optional same-file, SELECT-only connection for committed status reads.
    // The owner retains both connections for the repository lifetime.
    explicit VdrRecordingCacheRepository(
        Database& database,
        Database* statusReadDatabase = nullptr);

    bool ensureSchema();

    bool upsertRecordingsForBackend(
        const std::string& backendId,
        const std::vector<VdrRecording>& recordings);

    bool replaceRecordingsForBackend(
        const std::string& backendId,
        const std::vector<VdrRecording>& recordings);

    bool removeByBackendNativeId(
        const std::string& backendId,
        const std::string& backendNativeId);

    std::vector<VdrRecording> findAllForBackend(
        const std::string& backendId) const;
    // Lightweight exact native identities; no metadata payload decoding.
    std::set<std::string> findNativeIdsForBackend(
        const std::string& backendId) const;
    // The same sorted catalog projection, restricted to requested legacy IDs.
    std::vector<VdrRecording> findForBackendRecordingIds(
        const std::string& backendId,
        const std::set<std::string>& recordingIds) const;

    // Same indexed catalog read, restricted to native IDs for a public page.
    std::vector<VdrRecording> findForBackendNativeIds(
        const std::string& backendId,
        const std::set<std::string>& nativeIds) const;

    // Legacy recording IDs can repeat; preserve the first catalog-sorted match.
    bool findByRecordingId(
        const std::string& backendId,
        const std::string& recordingId,
        VdrRecording& recording) const;

    bool findByBackendNativeId(
        const std::string& backendId,
        const std::string& backendNativeId,
        VdrRecording& recording) const;

    int countForBackend(
        const std::string& backendId) const;

    bool markRefreshStarted(
        const std::string& backendId);

    bool markRefreshFinished(
        const std::string& backendId,
        int totalCount);

    bool markRefreshFailed(
        const std::string& backendId,
        const std::string& errorMessage);

    VdrRecordingCacheStatus statusForBackend(
        const std::string& backendId) const;

    bool warmBrowseSnapshotForBackend(
        const std::string& backendId) const;

    // Home cards page across child folders (including embedded leaves)
    // followed by direct recordings. Existing callers keep legacy semantics.
    VdrRecordingFolderPage folderPageForBackend(
        const std::string& backendId,
        const std::string& folderPath,
        int limit,
        int offset,
        bool homeCards = false,
        bool seriesCovers = false) const;
    // Opaque, non-secret presentation IDs. Authorization is enforced by the
    // Public API SecurityHttpGate, not by knowing an ID.
    static std::string publicFolderId(
        const std::string& backendId, const std::string& folderPath);
    // Same ancestor membership as the existing folder browse hierarchy.
    static std::vector<std::string> publicFolderAncestors(
        const std::string& backendId, const VdrRecording& recording);
    bool folderPageForBackendByPublicId(
        const std::string& backendId, const std::string& folderId,
        int limit, int offset, VdrRecordingFolderPage& page,
        bool homeCards = false) const;

    // Existing canonical storage identity, resolved server-side only.
    static std::string cacheKeyForRecording(const VdrRecording& recording);

private:
    struct BrowseFolderSnapshot
    {
        std::vector<VdrRecordingFolderEntry> folders;
        std::vector<VdrRecording> recordings;
        // Path of the first direct recording in this subtree, computed once.
        std::string representativeFolderPath;
        bool hasRepresentative = false;
        int singleRecordingLeafCount = 0;
    };

    struct BrowseBackendSnapshot
    {
        int totalCount = 0;
        std::map<std::string, BrowseFolderSnapshot> folders;
    };

    std::vector<VdrRecording> findForBackend(
        const std::string& backendId,
        const std::set<std::string>* recordingIds,
        bool nativeIds = false) const;

    Database& database_;
    Database& statusReadDatabase_;
    static int countOn(Database& database, const std::string& backendId);
    mutable std::recursive_mutex mutex_;
    mutable std::map<std::string, BrowseBackendSnapshot> browseSnapshots_;

    static std::string normalizeBackendId(
        const std::string& backendId);

    static std::string normalizeFolderPath(
        const std::string& folderPath);

    static std::string parentFolderPath(
        const std::string& folderPath);

    static std::string folderPathForRecording(
        const VdrRecording& recording);

    bool upsertRecordingsForBackendLocked(
        const std::string& normalizedBackendId,
        const std::vector<VdrRecording>& recordings);

    void storeBrowseSnapshotLocked(
        const std::string& normalizedBackendId,
        const std::vector<VdrRecording>& recordings) const;

    bool rebuildBrowseSnapshotFromPersistentCacheLocked(
        const std::string& normalizedBackendId) const;
};
