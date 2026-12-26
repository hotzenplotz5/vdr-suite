// Real files, real UID switch, real socket activation. Run as root.
#include "MediaImportDecisionMarker.h"

#include <fcntl.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>

namespace fs = std::filesystem;
using namespace vdrsuite::mediatools;
using Outcome = MediaImportCleanupOutcome;

constexpr uid_t kAgent = 61234;
const char* kSocket = "/run/vdr-suite-fileop-test.sock";

static void as(uid_t uid, const std::function<bool()>& action)
{
    const pid_t child = ::fork();
    if (child == 0) {
        if (::setgid(uid) != 0 || ::setuid(uid) != 0) ::_exit(2);
        ::_exit(action() ? 0 : 1);
    }
    int status = 0;
    assert(::waitpid(child, &status, 0) == child);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

static LocalMediaImportSource film(const fs::path& root, const fs::path& video,
                                   const fs::path& file)
{
    std::ofstream(file) << "film";
    assert(::chmod(file.c_str(), 0644) == 0);
    struct stat st{};
    assert(::stat(file.c_str(), &st) == 0);
    LocalMediaImportSource s;
    s.sourceRoot = root;
    s.videoRoot = video;
    s.sourceFile = file;
    s.sourceDevice = st.st_dev;
    s.sourceInode = st.st_ino;
    s.sourceBytes = static_cast<std::uintmax_t>(st.st_size);
    s.sourceMtimeSeconds = st.st_mtim.tv_sec;
    s.sourceMtimeNanoseconds = st.st_mtim.tv_nsec;
    return s;
}

static Outcome remove(const LocalMediaImportSource& s,
                      MediaImportCleanupDiagnostic* detail)
{
    return cleanupMediaImportSource(s, mediaImportSourceEvidence(
        s.sourceFile, s.sourceDevice, s.sourceInode, s.sourceBytes,
        s.sourceMtimeSeconds, s.sourceMtimeNanoseconds), detail);
}

static void refused(const LocalMediaImportSource& s, uid_t uid = kAgent)
{
    as(uid, [&] {
        MediaImportCleanupDiagnostic detail;
        return remove(s, &detail) == Outcome::failed &&
            mediaImportCleanupProvablyWithoutEffect(detail);
    });
    assert(fs::exists(s.sourceFile));
}

int main(int argc, char** argv)
{
    assert(argc >= 2 && ::geteuid() == 0);
    ::umask(022);
    std::string pattern = std::string(argc > 2 ? argv[2] : "/srv") + "/fileop-XXXXXX";
    assert(::mkdtemp(pattern.data()));
    const fs::path base = pattern;
    assert(::chmod(base.c_str(), 0755) == 0);
    const fs::path source = base / "video" / "Filme", video = base / "tv",
        other = base / "privat", state = base / "state", ledger = base / "sources.tsv";
    for (const auto& dir : {source, source / "Serie", video, other, state})
        fs::create_directories(dir);
    assert(::chown(state.c_str(), kAgent, kAgent) == 0);
    std::ofstream(ledger) << "default\tlocal-media-import\t" << source.string()
                          << '\t' << video.string() << "\t*\tFilme\n";
    assert(::chmod(ledger.c_str(), 0644) == 0);

    const auto a = film(source, video, source / "a.mkv");
    refused(a);

    ::unlink(kSocket);
    const pid_t server = ::fork();
    if (server == 0) {
        ::prctl(PR_SET_PDEATHSIG, SIGTERM);
        const std::string listen = std::string("--listen=") + kSocket;
        ::execlp("systemd-socket-activate", "systemd-socket-activate", "--accept",
                 "--inetd", listen.c_str(), argv[1], ledger.c_str(),
                 state.c_str(), static_cast<char*>(nullptr));
        ::_exit(127);
    }
    for (int i = 0; i < 200 && !fs::exists(kSocket); ++i) ::usleep(10000);
    ::usleep(100000);
    assert(fs::exists(kSocket) && ::chown(kSocket, 0, kAgent) == 0 && ::chmod(kSocket, 0660) == 0);

    // Foreign UID must not succeed.
    as(kAgent + 1, [&] {
        MediaImportCleanupDiagnostic detail;
        return remove(a, &detail) == Outcome::failed;
    });
    assert(fs::exists(a.sourceFile));

    // Genuine extra hardlink must be rejected (not treated as cached fallback).
    const auto h = film(source, video, source / "hardlink.mkv");
    assert(::link(h.sourceFile.c_str(), (source / "hardlink-alias.mkv").c_str()) == 0);
    as(kAgent, [&] {
        return markMediaImportSource(h, MediaImportMarkerDecision::skip) ==
            MediaImportMarkerOutcome::rejected;
    });
    assert(fs::exists(h.sourceFile));

    as(kAgent, [&] {
        MediaImportCleanupDiagnostic detail;
        return remove(a, &detail) == Outcome::removed && detail.unlinked;
    });
    assert(!fs::exists(a.sourceFile));
    std::cout << "PASS delete in root-owned 0755 directory\n";

    ::kill(server, SIGTERM);
    ::waitpid(server, nullptr, 0);
    ::unlink(kSocket);
    fs::remove_all(base);
    std::cout << "ALL PASS\n";
}
