#include "MediaImportDecisionMarker.h"

#include <fcntl.h>
#include <cstdarg>
#include <cassert>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;
using namespace vdrsuite::mediatools;

// Linker wrappers are confined to this fixture executable. Simulate both
// rejection before unlink and loss of durability after a real fixture unlink.
static int unlinkError = 0;
static int syncError = 0;
extern "C" int __real_unlinkat(int, const char*, int);
extern "C" int __real_fsync(int);
// Fail only the named source, not the directory walk.
static std::string openFail, statFail;
static int lookupError = 0;
extern "C" int __real_openat(int, const char*, int, ...);
extern "C" int __wrap_openat(int fd, const char* name, int flags, ...)
{
    if (openFail == name) { errno = lookupError; return -1; }
    int mode = 0;
    if (flags & O_CREAT) {
        va_list args;
        va_start(args, flags);
        mode = va_arg(args, int);
        va_end(args);
    }
    return __real_openat(fd, name, flags, mode);
}
extern "C" int __real_fstatat(int, const char*, struct stat*, int);
extern "C" int __wrap_fstatat(int fd, const char* name, struct stat* st, int flags)
{
    if (statFail == name) { errno = lookupError; return -1; }
    return __real_fstatat(fd, name, st, flags);
}
extern "C" int __wrap_unlinkat(int fd, const char* name, int flags)
{
    if (!unlinkError) return __real_unlinkat(fd, name, flags);
    errno = unlinkError;
    return -1;
}
extern "C" int __wrap_fsync(int fd)
{
    if (!syncError) return __real_fsync(fd);
    errno = syncError;
    return -1;
}

struct Temp {
    fs::path path;
    Temp() {
        const char* dir = std::getenv("TMPDIR");
        if (!dir || !*dir) throw std::runtime_error("isolated TMPDIR required");
        std::string name = (fs::path(dir) / "media-tools-mark-XXXXXX").string();
        std::vector<char> bytes(name.begin(), name.end());
        bytes.push_back('\0');
        char* created = ::mkdtemp(bytes.data());
        if (!created) throw std::runtime_error("mkdtemp failed");
        path = created;
    }
    ~Temp() {
        std::error_code error;
        fs::remove_all(path, error);
    }
};
void write(const fs::path& p, const std::string& content = "unchanged media bytes") {
    std::ofstream file(p, std::ios::binary | std::ios::trunc);
    file << content;
    file.close();
    assert(fs::file_size(p) == content.size());
}
LocalMediaImportSource source(const fs::path& root, const fs::path& video,
                              const fs::path& file) {
    struct stat st{};
    assert(::lstat(file.c_str(), &st) == 0);
    LocalMediaImportSource result;
    result.sourceRoot = root;
    result.videoRoot = video;
    result.sourceFile = file;
    result.sourceDevice = st.st_dev;
    result.sourceInode = st.st_ino;
    result.sourceBytes = st.st_size;
    result.sourceMtimeSeconds = st.st_mtim.tv_sec;
    result.sourceMtimeNanoseconds = st.st_mtim.tv_nsec;
    return result;
}
std::string contents(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

int main() {
    Temp t;
    const auto root = t.path / "sources", video = t.path / "video";
    fs::create_directories(root / "folder");
    fs::create_directories(video);
    const auto original = root / "folder" / "Die Herrschaft des Feuers.mkv";
    const auto deferred = root / "folder" / "Die Herrschaft des Feuers.pc_encode.mkv";
    const auto skipped = root / "folder" / "Die Herrschaft des Feuers.skipped.mkv";
    write(original);
    const auto identity = source(root, video, original);
    assert(markMediaImportSource(identity, MediaImportMarkerDecision::desktop) ==
           MediaImportMarkerOutcome::marked);
    assert(!fs::exists(original));
    assert(contents(deferred) == "unchanged media bytes");
    const auto held = source(root, video, deferred);
    assert(markMediaImportSource(identity, MediaImportMarkerDecision::release) ==
           MediaImportMarkerOutcome::rejected);
    assert(markMediaImportSource(held, MediaImportMarkerDecision::release) ==
           MediaImportMarkerOutcome::marked);
    assert(contents(original) == "unchanged media bytes");
    assert(markMediaImportSource(source(root, video, original),
           MediaImportMarkerDecision::desktop) == MediaImportMarkerOutcome::marked);
    assert(markMediaImportSource(identity, MediaImportMarkerDecision::skip) ==
           MediaImportMarkerOutcome::rejected);  // old opaque inventory ID is stale.
    assert(contents(deferred) == "unchanged media bytes");

    const auto second = root / "folder" / "Another Movie.mp4";
    const auto secondSkipped = root / "folder" / "Another Movie.skipped.mp4";
    write(second);
    const auto secondIdentity = source(root, video, second);
    write(secondSkipped, "do not overwrite");
    assert(markMediaImportSource(secondIdentity, MediaImportMarkerDecision::skip) ==
           MediaImportMarkerOutcome::rejected);
    assert(contents(second) == "unchanged media bytes");
    assert(contents(secondSkipped) == "do not overwrite");
    fs::remove(secondSkipped);
    assert(markMediaImportSource(secondIdentity, MediaImportMarkerDecision::skip) ==
           MediaImportMarkerOutcome::marked);
    assert(!fs::exists(second));
    assert(contents(secondSkipped) == "unchanged media bytes");
    write(second, "existing target");
    assert(markMediaImportSource(source(root, video, secondSkipped),
           MediaImportMarkerDecision::release) == MediaImportMarkerOutcome::rejected);
    assert(contents(second) == "existing target");
    assert(contents(secondSkipped) == "unchanged media bytes");
    fs::remove(second);
    assert(markMediaImportSource(source(root, video, secondSkipped),
           MediaImportMarkerDecision::release) == MediaImportMarkerOutcome::marked);
    assert(contents(second) == "unchanged media bytes");
    assert(!fs::exists(secondSkipped));
    assert(markMediaImportSource(source(root, video, second),
           MediaImportMarkerDecision::skip) == MediaImportMarkerOutcome::marked);

    // Rectools duplicate is a first-class marker: same naming and safe release.
    const auto dupOriginal = root / "folder" / "Already Recorded.mkv";
    const auto dupMarked = root / "folder" / "Already Recorded.duplicate.mkv";
    write(dupOriginal);
    assert(markMediaImportSource(source(root, video, dupOriginal),
           MediaImportMarkerDecision::duplicate) == MediaImportMarkerOutcome::marked);
    assert(!fs::exists(dupOriginal));
    assert(contents(dupMarked) == "unchanged media bytes");
    assert(markMediaImportSource(source(root, video, dupMarked),
           MediaImportMarkerDecision::release) == MediaImportMarkerOutcome::marked);
    assert(!fs::exists(dupMarked));
    assert(contents(dupOriginal) == "unchanged media bytes");

    // No action on already marked or duplicated media.
    assert(markMediaImportSource(source(root, video, secondSkipped),
           MediaImportMarkerDecision::desktop) ==
           MediaImportMarkerOutcome::rejected);
    const auto duplicate = root / "folder" / "Old.duplicate.mkv";
    write(duplicate);
    assert(markMediaImportSource(source(root, video, duplicate),
           MediaImportMarkerDecision::skip) ==
           MediaImportMarkerOutcome::rejected);
    assert(markMediaImportSource(source(root, video, duplicate),
           MediaImportMarkerDecision::release) ==
           MediaImportMarkerOutcome::marked);
    assert(!fs::exists(duplicate));
    assert(contents(root / "folder/Old.mkv") == "unchanged media bytes");

    // .php is a legacy media FILE suffix, not a script execution request.
    // Preserve the exact bytes, case and suffix through Rectools markers.
    const auto disguised = root / "folder" / "Legacy Film.PHP";
    const auto disguisedHeld = root / "folder" / "Legacy Film.pc_encode.PHP";
    write(disguised, "actual video byte fixture");
    assert(markMediaImportSource(source(root, video, disguised),
           MediaImportMarkerDecision::desktop) == MediaImportMarkerOutcome::marked);
    assert(!fs::exists(disguised));
    assert(contents(disguisedHeld) == "actual video byte fixture");
    assert(markMediaImportSource(source(root, video, disguisedHeld),
           MediaImportMarkerDecision::release) == MediaImportMarkerOutcome::marked);
    assert(!fs::exists(disguisedHeld));
    assert(contents(disguised) == "actual video byte fixture");

    // Stale source identity can never rename a newly replaced file.
    const auto changed = root / "folder" / "Stale.ts";
    write(changed);
    const auto stale = source(root, video, changed);
    write(changed, "changed contents and size");
    assert(markMediaImportSource(stale, MediaImportMarkerDecision::skip) ==
           MediaImportMarkerOutcome::rejected);
    assert(fs::exists(changed));

    // Symlinks in both the source itself and all ancestors are rejected.
    const auto target = root / "folder" / "Safe.mkv";
    write(target);
    const auto symlinkFile = root / "folder" / "Unsafe.mkv";
    fs::create_symlink(target, symlinkFile);
    auto forged = source(root, video, target);
    forged.sourceFile = symlinkFile;
    assert(markMediaImportSource(forged, MediaImportMarkerDecision::desktop) ==
           MediaImportMarkerOutcome::rejected);
    fs::create_directory_symlink(root / "folder", root / "alias");
    forged.sourceFile = root / "alias" / "Safe.mkv";
    assert(markMediaImportSource(forged, MediaImportMarkerDecision::desktop) ==
           MediaImportMarkerOutcome::rejected);
    assert(fs::exists(target));

    // A file outside the approved root cannot be marked.
    forged = source(root, video, target);
    forged.sourceRoot = video;
    assert(markMediaImportSource(forged, MediaImportMarkerDecision::skip) ==
           MediaImportMarkerOutcome::rejected);
    assert(fs::exists(target));

    // An explicit .duplicate deletion affects only the exact marked source,
    // not an unrelated VDR recording under the separate video root.
    write(dupMarked, "verified marker payload");
    const auto dupSource = source(root, video, dupMarked);
    const auto dupProof = mediaImportSourceEvidence(
        dupSource.sourceFile, dupSource.sourceDevice, dupSource.sourceInode,
        dupSource.sourceBytes, dupSource.sourceMtimeSeconds,
        dupSource.sourceMtimeNanoseconds);
    const auto existingVdr = video / "Existing.rec";
    write(existingVdr, "the already imported VDR data");
    assert(cleanupMediaImportSource(dupSource, dupProof) ==
           MediaImportCleanupOutcome::notPerformed);
    assert(cleanupConfirmedDuplicateSource(dupSource, "bad proof") ==
           MediaImportCleanupOutcome::notPerformed);
    assert(fs::exists(dupMarked));
    MediaImportCleanupDiagnostic detail;
    for (int error : {EACCES, EPERM, EROFS}) {
        unlinkError = error;
        assert(cleanupConfirmedDuplicateSource(dupSource, dupProof, &detail) ==
               MediaImportCleanupOutcome::failed);
        unlinkError = 0;
        assert(std::string(detail.step) == "unlinkat" && detail.error == error);
        assert(!detail.unlinked && fs::exists(dupMarked));
        assert(mediaImportCleanupProvablyWithoutEffect(detail));
    }
    for (std::string* target : {&openFail, &statFail}) {
        *target = dupSource.sourceFile.filename().string();
        for (int error : {EACCES, EIO}) {
            lookupError = error;
            unlinkError = 0;
            assert(cleanupConfirmedDuplicateSource(dupSource, dupProof, &detail) ==
                   MediaImportCleanupOutcome::failed);
            assert(std::string(detail.step) ==
                   (target == &openFail ? "open_source" : "fstatat"));
            assert(!detail.unlinked && fs::exists(dupMarked));
            assert(mediaImportCleanupProvablyWithoutEffect(detail));
        }
        target->clear();
    }
    assert(!mediaImportCleanupProvablyWithoutEffect({nullptr, EACCES, false}));
    unlinkError = EBUSY;
    assert(cleanupConfirmedDuplicateSource(dupSource, dupProof, &detail) ==
           MediaImportCleanupOutcome::failed);
    assert(mediaImportCleanupProvablyWithoutEffect(detail));
    unlinkError = EIO;
    assert(cleanupConfirmedDuplicateSource(dupSource, dupProof, &detail) ==
           MediaImportCleanupOutcome::failed);
    assert(!mediaImportCleanupProvablyWithoutEffect(detail));
    unlinkError = 0;
    assert(!mediaImportCleanupProvablyWithoutEffect(
        {"directory_fsync", EIO, true}));
    assert(fs::exists(dupMarked));
    assert(cleanupConfirmedDuplicateSource(dupSource, dupProof, &detail) ==
           MediaImportCleanupOutcome::removed);
    assert(detail.error == 0 && detail.unlinked);
    assert(!fs::exists(dupMarked));
    assert(contents(existingVdr) == "the already imported VDR data");
    assert(cleanupConfirmedDuplicateSource(dupSource, dupProof) ==
           MediaImportCleanupOutcome::alreadyAbsent);

    // Source cleanup is explicitly bound to the actual imported snapshot.
    const auto returned = root / "folder" / "Film.mp4";
    const auto parked = root / "folder" / "Film.pc_encode.mkv";
    write(returned, "new PC encode payload");
    write(parked, "parked source bytes");
    const auto imported = source(root, video, returned);
    const auto proof = mediaImportSourceEvidence(
        imported.sourceFile, imported.sourceDevice, imported.sourceInode,
        imported.sourceBytes, imported.sourceMtimeSeconds,
        imported.sourceMtimeNanoseconds);
    assert(validMediaImportSourceEvidence(proof));
    assert(cleanupMediaImportSource(imported, "bad-identity") ==
           MediaImportCleanupOutcome::notPerformed);
    assert(fs::exists(returned));
    assert(cleanupMediaImportSource(imported, proof) ==
           MediaImportCleanupOutcome::removed);
    assert(!fs::exists(returned));
    assert(contents(parked) == "parked source bytes");
    assert(cleanupMediaImportSource(imported, proof) ==
           MediaImportCleanupOutcome::alreadyAbsent);

    write(returned, "sync failure fixture");
    const auto syncSource = source(root, video, returned);
    const auto syncProof = mediaImportSourceEvidence(
        syncSource.sourceFile, syncSource.sourceDevice, syncSource.sourceInode,
        syncSource.sourceBytes, syncSource.sourceMtimeSeconds,
        syncSource.sourceMtimeNanoseconds);
    syncError = EIO;
    assert(cleanupMediaImportSource(syncSource, syncProof, &detail) ==
           MediaImportCleanupOutcome::failed);
    syncError = 0;
    assert(std::string(detail.step) == "directory_fsync" && detail.error == EIO);
    assert(detail.unlinked && !fs::exists(returned));
    assert(contents(existingVdr) == "the already imported VDR data");

    // A replacement at the same pathname retains its bytes.
    write(returned, "old bytes");
    const auto beforeReplacement = source(root, video, returned);
    const auto previousProof = mediaImportSourceEvidence(
        beforeReplacement.sourceFile, beforeReplacement.sourceDevice,
        beforeReplacement.sourceInode, beforeReplacement.sourceBytes,
        beforeReplacement.sourceMtimeSeconds,
        beforeReplacement.sourceMtimeNanoseconds);
    fs::rename(returned, root / "folder" / "old-file.ts");
    write(returned, "replacement different bytes");
    assert(cleanupMediaImportSource(beforeReplacement, previousProof) ==
           MediaImportCleanupOutcome::notPerformed);
    assert(contents(returned) == "replacement different bytes");

    // Even when the inode stays unchanged, in-place growth invalidates the
    // import-time snapshot. This is not a deletion permit.
    const auto modifiedInPlace = root / "folder" / "Growing.ts";
    write(modifiedInPlace, "original");
    const auto oldInPlace = source(root, video, modifiedInPlace);
    const auto oldInPlaceProof = mediaImportSourceEvidence(
        oldInPlace.sourceFile, oldInPlace.sourceDevice, oldInPlace.sourceInode,
        oldInPlace.sourceBytes, oldInPlace.sourceMtimeSeconds,
        oldInPlace.sourceMtimeNanoseconds);
    write(modifiedInPlace, "original plus new media bytes");
    assert(cleanupMediaImportSource(oldInPlace, oldInPlaceProof) ==
           MediaImportCleanupOutcome::notPerformed);
    assert(contents(modifiedInPlace) == "original plus new media bytes");

    fs::create_directories(root / "other");
    const auto other = root / "other" / "Film.mp4";
    write(other, "other location");
    assert(cleanupMediaImportSource(source(root, video, other), previousProof) ==
           MediaImportCleanupOutcome::notPerformed);
    assert(contents(other) == "other location");

    const auto parkedIdentity = source(root, video, parked);
    const auto parkedProof = mediaImportSourceEvidence(
        parkedIdentity.sourceFile, parkedIdentity.sourceDevice,
        parkedIdentity.sourceInode, parkedIdentity.sourceBytes,
        parkedIdentity.sourceMtimeSeconds,
        parkedIdentity.sourceMtimeNanoseconds);
    assert(cleanupMediaImportSource(parkedIdentity, parkedProof) ==
           MediaImportCleanupOutcome::notPerformed);
    const auto linked = root / "folder" / "Film-linked.mp4";
    fs::create_symlink(returned, linked);
    auto linkedIdentity = imported;
    linkedIdentity.sourceFile = linked;
    assert(cleanupMediaImportSource(linkedIdentity, proof) ==
           MediaImportCleanupOutcome::notPerformed);
    assert(contents(returned) == "replacement different bytes");

    std::cout << "MEDIA_TOOLS_DECISION_MARKERS=PASS\n";
}
