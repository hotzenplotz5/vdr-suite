#include "MediaImport.h"
#include "MediaImportScheduleWindow.h"

#include <csignal>
#include <cassert>
#include <cerrno>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include <cstdlib>
#include <ctime>
#include <sys/stat.h>
#include <sys/file.h>
#include <grp.h>
#include <sys/xattr.h>
#include <linux/posix_acl_xattr.h>
#include <linux/posix_acl.h>
#include <endian.h>
#include <fcntl.h>
#include <unistd.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>

using namespace vdrsuite::mediatools;
namespace fs = std::filesystem;

struct Fixture {
    fs::path base;
    fs::path input;
    fs::path video;
    fs::path source;

    Fixture() {
        std::string templ = (fs::temp_directory_path() / "suite-cpp-import-XXXXXX").string();
        std::vector<char> buffer(templ.begin(), templ.end());
        buffer.push_back('\0');
        char* created = ::mkdtemp(buffer.data());
        if (!created) throw std::runtime_error("mkdtemp failed");
        base = created;
        input = base / "input";
        video = base / "video";
        fs::create_directory(input);
        fs::create_directory(video);
        source = input / "Sample.mp4";
        std::ofstream(source) << "synthetic-source-unchanged";
    }
    ~Fixture() { std::error_code ec; fs::remove_all(base, ec); }
    ImportRequest request() const { return {input, video, source}; }
};

struct FakeProcess : ProcessRunner {
    std::string codec{"h264\n"};
    std::string audioCodec{"aac\n"};
    std::string outputDuration{"60.0\n"};
    bool failRemux = false;
    bool failIndex = false;
    bool omitIndex = false;
    bool incompatibleProfile = false;
    std::string outputAudioCodec = "aac";
    std::string outputContainer = "mpegts";
    fs::path probedSource;
    MediaToolExecutables tools;
    MediaEncodingSettings encodingSettings() const override {
        return tools.encoding;
    }
    std::vector<std::string> lastVideoEncode;
    std::vector<std::string> lastBitmapEncode;
    std::string bitmapSourceReport, bitmapReadbackReport;
    bool failBitmapCopy = false;
    int bitmapCopies = 0;
    std::string executable(MediaTool tool) const override {
        return tools.forTool(tool);
    }
    int probes = 0;
    int remuxes = 0;
    int transcodes = 0;
    int aacAudio = 0;
    int indices = 0;
    ProcessResult run(const std::vector<std::string>& argv, bool output) override {
        assert(!argv.empty());
        if (argv[0] == tools.ffprobe) {
            assert(output);
            ++probes;
            const fs::path target = argv.back();
            if (std::find(argv.begin(), argv.end(), "s") != argv.end()) {
                return {0, target.filename() == "subtitles.bitmap.mks"
                    ? bitmapReadbackReport : bitmapSourceReport};
            }
            const bool duration = std::find(argv.begin(), argv.end(),
                "format=duration") != argv.end();
            if (std::find(argv.begin(), argv.end(),
                          "stream=profile,pix_fmt") != argv.end())
                return {0, incompatibleProfile ?
                    "profile=Main 10\npix_fmt=yuv420p10le\n" :
                    "profile=Main\npix_fmt=yuv420p\n"};
            if (std::find(argv.begin(), argv.end(),
                          "stream=codec_name:format=format_name") != argv.end()) {
                assert(target.filename() == "00001.ts");
                return {0, "codec_name=" + outputAudioCodec +
                    "\nformat_name=" + outputContainer + "\n"};
            }
            if (std::find(argv.begin(), argv.end(), "a") != argv.end())
                return {0, audioCodec};
            if (target.filename() == "00001.ts") {
                assert(fs::exists(target));
                if (duration) return {0, outputDuration};
                return {0, transcodes ? "h264\nh264\n" : codec + codec};
            }
            probedSource = target;
            assert(probedSource.filename() == "input.mp4" || probedSource.filename() == "input.mkv");
            assert(fs::exists(probedSource));
            std::ifstream in(probedSource, std::ios::binary);
            const std::string data((std::istreambuf_iterator<char>(in)),
                                   std::istreambuf_iterator<char>());
            assert(data == "synthetic-source-unchanged");
            return {0, duration ? "60.0\n" : codec};
        }
        assert(!output);
        if (argv[0] == tools.ffmpeg) {
            const auto input = std::find(argv.begin(), argv.end(), "-i");
            assert(input != argv.end() && (input + 1) != argv.end());
            assert(fs::path(*(input + 1)) == probedSource);
            assert(std::find(argv.begin(), argv.end(), "-fs") != argv.end());
            if (fs::path(argv.back()).filename() == "subtitles.bitmap.mks") {
                ++bitmapCopies;
                lastBitmapEncode = argv;
                if (failBitmapCopy) return {1, ""};
                std::ofstream(argv.back()) << "synthetic bitmap sidecar";
                return {0, ""};
            }
            const bool encodeVideo =
                std::find(argv.begin(), argv.end(), "libx264") != argv.end();
            const bool encodeAudio =
                std::find(argv.begin(), argv.end(), "aac") != argv.end();
            if (encodeVideo) {
                lastVideoEncode = argv;
                assert(std::find(argv.begin(), argv.end(), "main") != argv.end());
                ++transcodes;
                assert(std::find(argv.begin(), argv.end(), "yuv420p") != argv.end());
                assert(std::find(argv.begin(), argv.end(), "-g") != argv.end());
                assert(std::find(argv.begin(), argv.end(), "50") != argv.end());
            } else {
                ++remuxes;
                assert(std::find(argv.begin(), argv.end(), "copy") != argv.end());
            }
            // Track selection is independent: a VP9/AAC input needs only
            // video encoding; H.264/Opus needs only AAC conversion.
            if (encodeAudio) ++aacAudio;
            else assert(std::find(argv.begin(), argv.end(), "copy") != argv.end());
            if (failRemux) return {1, ""};
            std::ofstream(argv.back()) << "synthetic ts bytes";
            return {0, ""};
        }
        if (argv[0] == tools.vdr) {
            ++indices;
            if (failIndex) return {1, ""};
            const std::string param = argv[1];
            assert(param.rfind("--genindex=", 0) == 0);
            const auto recording = fs::path(param.substr(11));
            assert(recording.extension() == ".rec");
            // Even with a shared destination, the expensive work stays private.
            struct stat stageStat{};
            assert(::stat(recording.parent_path().c_str(), &stageStat) == 0);
            assert((stageStat.st_mode & 0077) == 0);
            assert(fs::exists(recording / "00001.ts") &&
                   fs::exists(recording / "info"));
            if (!omitIndex) std::ofstream(recording / "index") << "synthetic index";
            return {0, ""};
        }
        throw std::runtime_error("unexpected native process");
    }
};

template<class F>
void mustFail(F&& f) {
    bool threw = false;
    try { f(); } catch (const std::exception&) { threw = true; }
    assert(threw);
}

mode_t modeOf(const fs::path& path) {
    struct stat st{};
    assert(::stat(path.c_str(), &st) == 0);
    return st.st_mode & 0777;
}

void assertPublishedPermissions(const fs::path& result, mode_t directoryMode,
                                mode_t fileMode) {
    assert(modeOf(result.parent_path()) == directoryMode);
    assert(modeOf(result) == directoryMode);
    for (const auto& name : {"00001.ts", "index", "info"})
        assert(modeOf(result / name) == fileMode);
}

void exercisePublicationPermissions(mode_t parentMode) {
    Fixture f;
    assert(::chmod(f.video.c_str(), parentMode) == 0);
    const mode_t old = ::umask(0077);
    FakeProcess runner;
    const auto plan = inspectImport(f.request());
    const auto result = executeRemuxImport(plan, runner, [](const ImportPlan&) {});
    assertPublishedPermissions(result, parentMode & 0775, parentMode & 0664);
    assert(modeOf(f.video) == parentMode);
    ::umask(old);
}

// Use the kernel's own POSIX ACL xattr format, without a new libacl
// dependency. The destination ACL deliberately differs from the video root.
void exercisePublicationDefaultAcl() {
    Fixture f;
    const auto title = f.video / "Sample";
    fs::create_directory(title);
    assert(::chmod(title.c_str(), 0755) == 0);
    struct DefaultAcl {
        posix_acl_xattr_header header;
        posix_acl_xattr_entry entry[3];
    } acl{};
    acl.header.a_version = htole32(POSIX_ACL_XATTR_VERSION);
    acl.entry[0] = {htole16(ACL_USER_OBJ), htole16(7), htole32(static_cast<uint32_t>(ACL_UNDEFINED_ID))};
    acl.entry[1] = {htole16(ACL_GROUP_OBJ), htole16(5), htole32(static_cast<uint32_t>(ACL_UNDEFINED_ID))};
    acl.entry[2] = {htole16(ACL_OTHER), htole16(0), htole32(static_cast<uint32_t>(ACL_UNDEFINED_ID))};
    if (::setxattr(title.c_str(), "system.posix_acl_default", &acl, sizeof(acl), 0) != 0) {
        assert(errno == ENOTSUP || errno == EOPNOTSUPP);
        std::cout << "default ACL test skipped: filesystem does not support POSIX ACLs\n";
        return;
    }
    const mode_t old = ::umask(0077);
    FakeProcess runner;
    const auto result = executeRemuxImport(inspectImport(f.request()), runner,
                                           [](const ImportPlan&) {});
    assert(modeOf(title) == 0755); // Existing folders are never adjusted.
    assert(modeOf(result) == 0750);
    for (const auto& name : {"00001.ts", "index", "info"})
        assert(modeOf(result / name) == 0640);
    assert(::getxattr(result.c_str(), "system.posix_acl_default", nullptr, 0) > 0);
    ::umask(old);
}

// Test the real production import path on a disposable directory with only
// renameat2 forced to fail. All other syscalls, including mkdir and rename,
// run normally. No production config knob or second publication path.
void exercisePromotionFallback(int nativeError) {
    Fixture f;
    const pid_t child = ::fork();
    assert(child >= 0);
    if (child == 0) {
        struct sock_filter filter[] = {
            BPF_STMT(BPF_LD | BPF_W | BPF_ABS, 0), // seccomp_data.nr
            BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_renameat2, 0, 1),
            BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO |
                static_cast<unsigned int>(nativeError)),
            BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)
        };
        struct sock_fprog program = {
            static_cast<unsigned short>(sizeof(filter) / sizeof(filter[0])), filter};
        assert(::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == 0);
        assert(::prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program) == 0);
        assert(::chmod(f.video.c_str(), 0750) == 0);
        ::umask(0077);
        FakeProcess runner;
        const auto plan = inspectImport(f.request());
        const auto result = executeRemuxImport(plan, runner,
                                              [](const ImportPlan&) {});
        assert(fs::is_regular_file(result / "00001.ts"));
        assert(fs::is_regular_file(result / "index"));
        assert(fs::is_regular_file(result / "info"));
        assertPublishedPermissions(result, 0750, 0640);
        assert(fs::exists(f.source));
        mustFail([&]() { (void)inspectImport(f.request()); });
        assert(fs::is_regular_file(result / "00001.ts"));
        ::_exit(0);
    }
    int status = 0;
    assert(::waitpid(child, &status, 0) == child);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    assert(fs::exists(f.source));
    for (const auto& entry : fs::directory_iterator(f.video))
        assert(entry.path().filename().string().find(".vdr-suite-import-") != 0);
}

// Emma53: writable native roots, ACL unsupported, marker not writable.
// Use real DAC for the marker; on a root runner also use a different worker
// UID/GID. On an unprivileged runner a 0444 marker models the same denied
// open, without claiming that the root-owned 0644 case was executed.
void exerciseMldPublicationAndLock() {
    Fixture f;
    const auto marker = f.video / ".update";
    const auto lock = f.video / ".vdr-suite-media-import.lock";
    std::ofstream(marker) << "native marker";
    std::ofstream(lock) << "";
    const bool root = ::geteuid() == 0;
    assert(::chmod(f.base.c_str(), 0755) == 0);
    assert(::chmod(f.input.c_str(), 0777) == 0);
    assert(::chmod(f.video.c_str(), 0777) == 0);
    assert(::chmod(f.source.c_str(), 0644) == 0);
    assert(::chmod(marker.c_str(), root ? 0644 : 0444) == 0);
    assert(::chmod(lock.c_str(), root ? 0600 : 0000) == 0);
    const auto markerTime = fs::last_write_time(marker);

    auto childTest = [&](bool deniedLock, bool readOnlyLock = false, bool missingLock = false) {
        const pid_t child = ::fork();
        assert(child >= 0);
        if (child == 0) {
            if (root && (::setgroups(0, nullptr) != 0 ||
                         ::setgid(65534) != 0 || ::setuid(65534) != 0))
                ::_exit(77);
            assert((::access(f.video.c_str(), W_OK | X_OK) == 0) == !missingLock);
            assert(::access(marker.c_str(), W_OK) != 0);
            assert(::geteuid() != 0);
            // Force real production ACL and rename fallback paths; all
            // other filesystem operations run on the disposable fixture.
            struct sock_filter filter[] = {
                BPF_STMT(BPF_LD | BPF_W | BPF_ABS, 0),
                BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_fgetxattr, 3, 0),
                BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_fremovexattr, 2, 0),
                BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_renameat2, 1, 0),
                BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
                BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EOPNOTSUPP)
            };
            struct sock_fprog prog = {
                static_cast<unsigned short>(sizeof(filter) / sizeof(filter[0])), filter};
            assert(::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == 0);
            assert(::prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &prog) == 0);
            ::umask(0077);
            FakeProcess runner;
            const auto plan = inspectImport(f.request());
            assert(inspectImportCapacity(plan).writable == !missingLock);
            if (deniedLock) {
                bool diagnosed = false;
                FILE* journal = std::tmpfile();
                assert(journal);
                const int saved = ::dup(STDERR_FILENO);
                assert(saved >= 0 && ::dup2(::fileno(journal), STDERR_FILENO) >= 0);
                try {
                    (void)executeRemuxImport(plan, runner, [](const ImportPlan&) {});
                } catch (const std::runtime_error& error) {
                    const int code = importWorkerDiagnosticExitCode(error.what());
                    diagnosed = code == 138 && std::string(importWorkerDiagnosticReason(code)) ==
                        "import_lock_permission_denied";
                }
                assert(::dup2(saved, STDERR_FILENO) >= 0);
                ::close(saved);
                std::rewind(journal);
                char bytes[256]{};
                const auto count = std::fread(bytes, 1, sizeof bytes, journal);
                std::fclose(journal);
                assert(std::string(bytes, count).find(missingLock
                    ? "MEDIA_IMPORT_LOCK_DETAIL=lock_missing_create_denied\n"
                    : "MEDIA_IMPORT_LOCK_DETAIL=lock_present_denied\n") != std::string::npos);
                assert(diagnosed && runner.remuxes == 0 && runner.indices == 0);
            } else {
                if (readOnlyLock) {
                    assert(::access(lock.c_str(), R_OK) == 0);
                    assert(::access(lock.c_str(), W_OK) != 0);
                }
                const int lockFlags = readOnlyLock ? O_RDONLY | O_CLOEXEC
                    : O_CREAT | O_RDWR | O_CLOEXEC;
                // A killed holder leaves only the file, never the lock.
                int ready[2];
                assert(::pipe(ready) == 0);
                const pid_t holder = ::fork();
                assert(holder >= 0);
                if (holder == 0) {
                    const int held = ::open(lock.c_str(), lockFlags, 0600);
                    const char ok = held >= 0 && ::flock(held, LOCK_EX | LOCK_NB) == 0;
                    if (::write(ready[1], &ok, 1) != 1) ::_exit(1);
                    for (;;) ::pause();
                }
                char ok = 0;
                assert(::read(ready[0], &ok, 1) == 1 && ok);
                assert(::kill(holder, SIGKILL) == 0);
                assert(::waitpid(holder, nullptr, 0) == holder);
                ::close(ready[0]);
                ::close(ready[1]);
                // Actually hold a competing lock with the worker's own UID.
                const int fd = ::open(lock.c_str(), lockFlags, 0600);
                assert(fd >= 0 && ::flock(fd, LOCK_EX | LOCK_NB) == 0);
                bool busy = false;
                try {
                    (void)executeRemuxImport(plan, runner, [](const ImportPlan&) {});
                } catch (const std::runtime_error& error) {
                    busy = importWorkerDiagnosticExitCode(error.what()) == 114;
                }
                assert(busy && runner.remuxes == 0);
                assert(::close(fd) == 0);
                const auto result = executeRemuxImport(plan, runner, [](const ImportPlan&) {});
                assertPublishedPermissions(result, 0775, 0664);
                assert(runner.remuxes == 1 && runner.indices == 1);
                mustFail([&] { (void)inspectImport(f.request()); });
            }
            ::_exit(0);
        }
        int status = 0;
        assert(::waitpid(child, &status, 0) == child && WIFEXITED(status));
        return WEXITSTATUS(status);
    };

    const int first = childTest(true);
    if (first == 77) {
        std::cout << "MLD_ROOT_DAC_FIXTURE=SKIPPED_UID_SWITCH_UNAVAILABLE\n";
        return;
    }
    assert(first == 0);
    assert(!fs::exists(f.video / "Sample"));
    assert(modeOf(lock) == (root ? 0600 : 0000));
    // Readable, non-writable lock: keep the exact inode and mode. Both a
    // competing holder and a free lock must use the existing coordination.
    assert(::chmod(lock.c_str(), root ? 0644 : 0400) == 0);
    struct stat before{}, after{};
    assert(::stat(lock.c_str(), &before) == 0);
    assert(childTest(false, true) == 0);
    assert(::stat(lock.c_str(), &after) == 0);
    assert(before.st_ino == after.st_ino && before.st_dev == after.st_dev &&
           before.st_uid == after.st_uid && before.st_mode == after.st_mode &&
           before.st_size == after.st_size);
    // A separate fresh target still exercises normal lock creation.
    assert(fs::remove_all(f.video / "Sample") > 0);
    // Fixture-only removal; never advise removal of the host's actual lock.
    assert(fs::remove(lock));
    // Distinguish an inaccessible existing lock from a denied creation.
    assert(::chmod(f.video.c_str(), 0555) == 0);
    assert(childTest(true, false, true) == 0);
    assert(!fs::exists(lock));
    assert(::chmod(f.video.c_str(), 0777) == 0);
    assert(childTest(false) == 0);
    assert(modeOf(marker) == (root ? 0644 : 0444));
    assert(fs::last_write_time(marker) == markerTime);
    std::string markerBytes;
    std::ifstream(marker) >> markerBytes;
    assert(markerBytes == "native");
    assert(fs::is_regular_file(f.source));
    assert(modeOf(f.video) == 0777);
    for (const auto& entry : fs::directory_iterator(f.video))
        assert(entry.path().filename().string().find(".vdr-suite-import-") != 0);
    std::cout << "MLD_NO_ACL_MARKER_DENIED_AND_LOCK_DIAGNOSTICS=PASS "
              << (root ? "ROOT_OWNED_MARKER" : "DENIED_OPEN_SURROGATE") << "\n";
}

int main() {
    int checks = 0;
    exerciseMldPublicationAndLock();
    ++checks;
    for (const mode_t mode : {0700, 0750, 0755, 0770, 0777}) {
        exercisePublicationPermissions(mode);
        ++checks;
    }
    exercisePublicationDefaultAcl();
    ++checks;
    exercisePromotionFallback(ENOSYS);
    exercisePromotionFallback(EINVAL);
    exercisePromotionFallback(EOPNOTSUPP);
    checks += 3;
    {
        // PERM.2: classify only the evidence from the existing access check.
        assert(std::string(importTargetAccessFailure(false, 0)).empty());
        assert(std::string(importTargetAccessFailure(true, 0)) == "target_read_only");
        assert(std::string(importTargetAccessFailure(false, EROFS)) == "target_read_only");
        assert(std::string(importTargetAccessFailure(false, EACCES)) == "target_access_denied");
        assert(std::string(importTargetAccessFailure(false, EPERM)) == "target_access_denied");
        assert(std::string(importTargetAccessFailure(false, EIO)) == "target_not_writable");
        Fixture f;
        // The archive root cannot be / or relative: both would violate the
        // existing disjoint/absolute root contract before any write.
        mustFail([&] { (void)inspectImport({f.input, "/", f.source}); });
        mustFail([&] { (void)inspectImport({f.input, "video", f.source}); });
        const auto plan = inspectImport(f.request());
        const auto ready = inspectImportCapacity(plan);
        assert(ready.writable && ready.failureCode.empty());
        // Root may bypass DAC; do not pretend its access check represents vdr.
        if (::getuid() != 0) {
            assert(::chmod(f.video.c_str(), 0555) == 0);
            const auto denied = inspectImportCapacity(plan);
            assert(::chmod(f.video.c_str(), 0755) == 0);
            assert(!denied.writable && denied.failureCode == "target_access_denied");
        }
        assert(!fs::exists(f.video / "Sample"));
        ++checks;
    }
    {
        const std::string sourceInventory =
            "codec_name=subrip|nb_read_packets=N/A|disposition:default=0|disposition:forced=0\n"
            "codec_name=hdmv_pgs_subtitle|nb_read_packets=N/A|disposition:default=0|disposition:forced=1|tag:language=deu\n"
            "codec_name=dvd_subtitle|nb_read_packets=N/A|disposition:default=1|disposition:forced=0|tag:language=eng\n";
        const std::string copiedInventory =
            "codec_name=hdmv_pgs_subtitle|nb_read_packets=2|disposition:default=0|disposition:forced=1|tag:language=deu\n"
            "codec_name=dvd_subtitle|nb_read_packets=1|disposition:default=1|disposition:forced=0|tag:language=eng\n";
        for (int scenario = 0; scenario < 4; ++scenario) {
            Fixture f;
            const auto mkv = f.input / "Sample.mkv";
            fs::rename(f.source, mkv);
            f.source = mkv;
            FakeProcess runner;
            runner.bitmapSourceReport = scenario == 3 ? "" : sourceInventory;
            runner.bitmapReadbackReport = scenario == 2 ? "" : copiedInventory;
            runner.failBitmapCopy = scenario == 1;
            const auto plan = inspectImport(f.request());
            if (scenario == 1 || scenario == 2) {
                mustFail([&] { (void)executeRemuxImport(plan, runner, [](const ImportPlan&) {}); });
                assert(runner.indices == 0 && !fs::exists(plan.titleDirectory));
            } else {
                const auto result = executeRemuxImport(plan, runner, [](const ImportPlan&) {});
                assert(fs::exists(result / "00001.ts") && fs::exists(result / "index"));
                assert(fs::exists(result / "subtitles.bitmap.mks") == (scenario == 0));
                if (scenario == 0) {
                    const auto& args = runner.lastBitmapEncode;
                    assert(runner.bitmapCopies == 1 && runner.remuxes == 1);
                    assert(std::find(args.begin(), args.end(), "0:s:0") == args.end());
                    assert(std::find(args.begin(), args.end(), "0:s:1") != args.end());
                    assert(std::find(args.begin(), args.end(), "0:s:2") != args.end());
                    assert(std::find(args.begin(), args.end(), "-c:s") != args.end());
                    assert(std::find(args.begin(), args.end(), "copy") != args.end());
                } else assert(runner.bitmapCopies == 0);
            }
            assert(fs::is_regular_file(f.source));
            for (const auto& entry : fs::directory_iterator(f.video))
                assert(entry.path().filename().string().rfind(".vdr-suite-import-", 0) != 0);
            ++checks;
        }
    }
    {
        // MT.I3.2: configurable backend paths, unchanged production defaults.
        MediaToolExecutables defaults;
        assert(defaults.valid());
        assert(defaults.encoding.importH264Crf == 23 &&
               defaults.encoding.importH264Preset == "medium" &&
               defaults.encoding.shrinkH265Crf == 27 &&
               defaults.encoding.shrinkH265Preset == "medium" &&
               defaults.encoding.vaapiRenderDevice.empty());
        auto badEncoding = defaults;
        badEncoding.encoding.importH264Crf = 52;
        assert(!badEncoding.valid());
        badEncoding = defaults;
        badEncoding.encoding.importH264Preset = "-inject";
        assert(!badEncoding.valid());
        badEncoding = defaults;
        badEncoding.encoding.vaapiRenderDevice = "renderD128";
        assert(!badEncoding.valid());
        assert(vdrMpegTsAudioReadback(
            "codec_name=aac\ncodec_name=ac3\nformat_name=mpegts\n"));
        assert(vdrMpegTsAudioReadback("format_name=mpegts\n"));
        assert(!vdrMpegTsAudioReadback("codec_name=opus\nformat_name=mpegts\n"));
        assert(!vdrMpegTsAudioReadback("codec_name=aac\nformat_name=matroska\n"));
        assert(!vdrMpegTsAudioReadback("codec_name=aac\n"));
        assert(vdrEightBitMainProfile("profile=Main\npix_fmt=yuv420p\n"));
        assert(!vdrEightBitMainProfile("profile=Main 10\npix_fmt=yuv420p\n"));
        assert(!vdrEightBitMainProfile("profile=Main\npix_fmt=yuv420p10le\n"));
        assert(defaults.forTool(MediaTool::ffmpeg) == "/usr/bin/ffmpeg");
        assert(defaults.forTool(MediaTool::ffprobe) == "/usr/bin/ffprobe");
        assert(defaults.forTool(MediaTool::vdr) == "/usr/bin/vdr");
        auto invalid = defaults;
        invalid.ffmpeg = "ffmpeg";
        assert(!invalid.valid());
        invalid.ffmpeg = "/opt/tools/../ffmpeg";
        assert(!invalid.valid());
        invalid = defaults;
        invalid.ffprobe = "/opt/tools/ffprobe\nmalformed";
        assert(!invalid.valid());
        invalid = defaults;
        invalid.vdr.clear();
        assert(!invalid.valid());
        Fixture f;
        FakeProcess runner;
        runner.tools = {"/opt/media-tools/ffmpeg",
                        "/opt/media-tools/ffprobe",
                        "/opt/local-vdr/bin/vdr"};
        assert(runner.tools.valid());
        assert(runner.executable(MediaTool::ffmpeg) == runner.tools.ffmpeg);
        const auto result = executeRemuxImport(
            inspectImport(f.request()), runner, [](const ImportPlan&) {});
        assert(fs::exists(result / "00001.ts") &&
               fs::exists(result / "index") &&
               runner.remuxes == 1 && runner.indices == 1);
        ++checks;
    }
    {
        // A legacy filename suffix may select a media file for inspection,
        // but never invokes PHP. Real FFprobe will still check the content
        // when an import is actually executed.
        Fixture f;
        const auto renamed = f.input / "Sample.php";
        fs::rename(f.source, renamed);
        const auto plan = inspectImport({f.input, f.video, renamed});
        assert(plan.sourceFile == renamed);
        assert(plan.title == "Sample");
        assert(plan.titleDirectory == f.video / "Sample");
        ++checks;
    }
    {
        // A relocated executable still produces the original fixed agent
        // error category; do not classify failures by an absolute path.
        Fixture f;
        FakeProcess runner;
        runner.tools = {"/opt/media-tools/ffmpeg",
                        "/opt/media-tools/ffprobe",
                        "/opt/local-vdr/bin/vdr"};
        runner.failRemux = true;
        bool correct = false;
        try {
            (void)executeRemuxImport(
                inspectImport(f.request()), runner,
                [](const ImportPlan&) {});
        } catch (const std::runtime_error& error) {
            correct = std::string(error.what()) == "ffmpeg_failed";
        }
        assert(correct && fs::exists(f.source));
        ++checks;
    }
    {
        Fixture f;
        FakeProcess runner;
        runner.tools = {"/opt/media-tools/ffmpeg",
                        "/opt/media-tools/ffprobe",
                        "/opt/local-vdr/bin/vdr"};
        runner.failIndex = true;
        bool correct = false;
        try {
            (void)executeRemuxImport(
                inspectImport(f.request()), runner,
                [](const ImportPlan&) {});
        } catch (const std::runtime_error& error) {
            correct = std::string(error.what()) == "vdr_index_failed";
        }
        assert(correct && fs::exists(f.source));
        ++checks;
    }
    {
        // The real VDR may exit successfully without creating a usable index.
        // Preserve the source and never publish an incomplete recording.
        Fixture f;
        FakeProcess runner;
        runner.omitIndex = true;
        bool correct = false;
        try {
            (void)executeRemuxImport(inspectImport(f.request()), runner,
                                     [](const ImportPlan&) {});
        } catch (const std::runtime_error& error) {
            const int status = importWorkerDiagnosticExitCode(error.what());
            correct = status == 76 &&
                std::string(importWorkerDiagnosticReason(status)) == "index_missing_or_empty";
        }
        assert(correct && fs::exists(f.source));
        // The existing per-root lock file may remain after the failed import.
        for (const auto& entry : fs::directory_iterator(f.video))
            assert(!entry.is_directory());
        for (const auto& entry : kImportWorkerDiagnostics) {
            assert(importWorkerDiagnosticExitCode(entry.message) == entry.status);
            assert(std::string(importWorkerDiagnosticReason(entry.status)) == entry.reason);
        }
        assert(importWorkerDiagnosticExitCode("/private/path") == 1);
        assert(importWorkerDiagnosticReason(1) == nullptr);
        assert(importWorkerFilesystemExitCode(
            std::make_error_code(std::errc::permission_denied)) == 87);
        assert(importWorkerFilesystemExitCode(
            std::make_error_code(std::errc::read_only_file_system)) == 88);
        ++checks;
    }
    {
        // Native FFmpeg/VDR children must retain the exact borrowed
        // maintenance lock FD after execv, even though it starts CLOEXEC.
        // No shell, media mutation or privileged fixture is needed.
        const int protectedFd = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
        assert(protectedFd >= 3);
        NativeProcessRunner runner(std::chrono::seconds(3));
        const std::string fdPath =
            "/proc/self/fd/" + std::to_string(protectedFd);
        const auto probe = std::vector<std::string>{
            "/usr/bin/test", "-e", fdPath};
        assert(runner.run(probe, false).exitCode != 0);
        runner.bindMaintenanceLockFd(protectedFd);
        assert(runner.run(probe, false).exitCode == 0);
        runner.bindMaintenanceLockFd(1000000);
        assert(runner.run(probe, false).exitCode == 127);
        runner.bindMaintenanceLockFd(-1);
        assert(runner.run(probe, false).exitCode != 0);
        assert(::close(protectedFd) == 0);
        ++checks;
    }
    {
        assert(!importVideoNeedsReencode("h264"));
        assert(!importVideoNeedsReencode("hevc"));
        assert(!importVideoNeedsReencode("mpeg2video"));
        assert(importVideoNeedsReencode("vp9"));
        assert(importVideoNeedsReencode("av1"));
        assert(importVideoNeedsReencode("mpeg4"));
        assert(importVideoNeedsReencode("unknown"));
        ++checks;
    }
    {
        assert(parseProbedVideoCodec("h264\nh264\n") == "h264");
        // Exact FFprobe output observed from published VDR MPEG-TS recordings.
        assert(parseProbedVideoCodec("hevc\nhevc\n") == "hevc");
        assert(parseProbedVideoCodec("hevc\r\n\r\nhevc\n") == "hevc");
        mustFail([] { parseProbedVideoCodec("h264\nhevc\n"); });
        mustFail([] { parseProbedVideoCodec(""); });
        mustFail([] { parseProbedVideoCodec("h264\n../bad\n"); });
        ++checks;
    }
    {
        using vdrsuite::mediatools::MediaImportScheduleWindow;
        const auto night = MediaImportScheduleWindow::parse("23:00-04:00");
        assert(night && night->contains(23 * 60) &&
               night->contains(3 * 60 + 59) &&
               !night->contains(4 * 60) &&
               !night->contains(22 * 60 + 59));
        const auto day = MediaImportScheduleWindow::parse("01:00-05:00");
        assert(day && day->contains(60) && day->contains(299) &&
               !day->contains(300) && !day->contains(0));
        for (const auto& malformed : {"24:00-05:00", "02:60-04:00",
                 "01:00-01:00", "1:00-05:00", "01:00/05:00",
                 "01:00-xx:00", ""}) {
            assert(!MediaImportScheduleWindow::parse(malformed));
        }
        ++checks;
    }
    {
        // The real process runner returns only the fixed diagnostic, never
        // raw stderr (including paths or arbitrary text).
        MediaToolExecutables tools;
        tools.ffmpeg = "/bin/sh";
        NativeProcessRunner runner(std::chrono::seconds(3), tools);
        auto result = runner.run({"/bin/sh", "-c",
            "printf 'Permission denied: /private/test-file\\n' >&2; exit 1"}, false);
        assert(result.exitCode == 1 && result.output == "ffmpeg_permission_denied");
        result = runner.run({"/bin/sh", "-c",
            "printf 'private arbitrary text' >&2; exit 1"}, false);
        assert(result.exitCode == 1 && result.output.empty());
        result = runner.run({"/bin/sh", "-c",
            "printf 'No space left' >&2; exit 0"}, false);
        assert(result.exitCode == 0 && result.output.empty());
        ++checks;
    }
    {
        // An unresponsive external tool must not hang the import indefinitely.
        NativeProcessRunner runner(std::chrono::seconds(1));
        const auto result = runner.run({"/bin/sleep", "5"}, false);
        assert(result.exitCode != 0 && result.timedOut);
        ++checks;
    }
    {
        // HEVC uses the existing Agent heartbeat during long-running child
        // processes. A temporary renewal failure must not kill the child,
        // poll a second command or turn an encoder success into failure.
        int renewals = 0;
        NativeProcessRunner leaseRunner(
            std::chrono::seconds(2), {},
            [&] {
                ++renewals;
                throw std::runtime_error("synthetic transient heartbeat loss");
            },
            std::chrono::milliseconds(20));
        assert(leaseRunner.run({"/bin/sleep", "0.15"}, false).exitCode == 0);
        assert(renewals >= 1);
        ++checks;
    }
    {
        // MT.ENC1: long encode runner is constructible without starting a
        // real encoder or changing media; short jobs keep their own limit.
        NativeProcessRunner longRunner(std::chrono::seconds(24 * 3600));
        assert(longRunner.run({"/bin/true"}, false).exitCode == 0);
        ++checks;
    }
    {
        Fixture f;
        const auto plan = inspectImport(f.request());
        assert(plan.title == "Sample" && plan.sourceBytes > 0);
        assert(!fs::exists(f.video / "Sample"));
        const auto capacity = inspectImportCapacity(plan);
        assert(capacity.requiredBytes == plan.sourceBytes * 3U +
            64U * 1024U * 1024U);
        assert(capacity.availableBytes > 0U);
        assert(capacity.reserveBytes == 0U && capacity.sufficient);
        // A local import is not refused because of a disk-free-space threshold.
        requireProductionCapacity(plan);
        assert(!fs::exists(f.video / "Sample"));
        // An untrusted source selected from an authorized inventory may be
        // inspected for codec decision without creating recording artifacts.
        struct Preview final : ProcessRunner {
            ProcessResult run(const std::vector<std::string>& args, bool output) override {
                assert(output && args.size() >= 2 && args[0] == "/usr/bin/ffprobe");
                return {0, "vp9\n"};
            }
        } preview;
        assert(readImportLocalMetadata(plan).description.empty());
        const auto poster = f.input / "Sample.poster.jpg";
        const auto fanart = f.input / "Sample.fanart.png";
        {
            std::ofstream out(poster, std::ios::binary);
            const unsigned char jpg[] = {0xff, 0xd8, 0xff, 0xd9};
            out.write(reinterpret_cast<const char*>(jpg), sizeof(jpg));
        }
        assert(readImportLocalArtwork(plan).posterDataUri ==
            "data:image/jpeg;base64,/9j/2Q==");
        assert(readImportLocalArtwork(plan).fanartDataUri.empty());
        { std::ofstream out(fanart); out << "not a PNG"; }
        assert(readImportLocalArtwork(plan).fanartDataUri.empty());
        // Real magic bytes in the right adjacent file produce separate fanart.
        {
            std::ofstream out(fanart, std::ios::binary | std::ios::trunc);
            const unsigned char png[] =
                {0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a};
            out.write(reinterpret_cast<const char*>(png), sizeof(png));
        }
        assert(readImportLocalArtwork(plan).fanartDataUri ==
               "data:image/png;base64,iVBORw0KGgo=");
        fs::remove(poster);
        fs::remove(fanart);
        assert(readImportLocalArtwork(plan).posterDataUri.empty());
        assert(readImportLocalArtwork(plan).fanartDataUri.empty());
        // Generic cover applies to a single film directory only.
        const auto generic = f.input / "poster.jpg";
        {
            std::ofstream out(generic, std::ios::binary);
            const unsigned char jpg[] = {0xff, 0xd8, 0xff, 0xd9};
            out.write(reinterpret_cast<const char*>(jpg), sizeof(jpg));
        }
        assert(readImportLocalArtwork(plan).posterDataUri ==
               "data:image/jpeg;base64,/9j/2Q==");
        {
            std::ofstream other(f.input / "Other.mkv");
            other << "second independent video";
        }
        assert(readImportLocalArtwork(plan).posterDataUri.empty());
        fs::remove(f.input / "Other.mkv");
        fs::remove(generic);
        fs::create_symlink(f.source, poster);
        assert(readImportLocalArtwork(plan).posterDataUri.empty());
        fs::remove(poster);
        assert(probeImportVideoCodec(plan, preview) == "vp9");
        assert(importVideoNeedsReencode(probeImportVideoCodec(plan, preview)));
        const auto details = inspectImportPreview(f.request(), preview);
        assert(details.plan.titleDirectory == f.video / "Sample" &&
               details.plan.sourceBytes == plan.sourceBytes &&
               details.videoCodec == "vp9" &&
               details.videoReencodeRequired && !details.duplicate);
        assert(!fs::exists(f.video / "Sample"));
        assert(fs::exists(f.source));
        assert(!fs::exists(f.video / "Sample"));
        // MT.META2: Optional FFprobe duration is read-only and never required
        // to decide whether a source can be imported.
        struct DurationProbe final : ProcessRunner {
            ProcessResult run(const std::vector<std::string>& args,
                              bool capture) override {
                assert(capture && args[0] == "/usr/bin/ffprobe");
                assert(std::find(args.begin(), args.end(), "format=duration") != args.end());
                assert(args.back() == source);
                return {0, "3120.25"};
            }
            std::string source;
        } duration;
        duration.source = f.source.string();
        assert(probeImportDurationSeconds(plan, duration) == 3120.25);
        assert(!fs::exists(f.video / "Sample") && fs::exists(f.source));
        ++checks;
    }
    {
        // UX4.2: read-only preview is the exact productive plan, including
        // source size, real target hierarchy, duplicate and capacity status.
        Fixture f;
        auto request = f.request();
        const auto base = inspectImportPreview(request);
        assert(base.titleDirectory == f.video / "Sample");
        assert(base.sourceBytes == fs::file_size(f.source));
        assert(!base.duplicateTarget);
        const auto capacity = inspectImportCapacity(base);
        assert(capacity.requiredBytes >= base.sourceBytes);
        assert(!fs::exists(f.video / "Sample"));
        fs::create_directories(f.video / "Sample" /
                               "2026-01-01.00.00.1-0.rec");
        const auto duplicate = inspectImportPreview(request);
        assert(duplicate.duplicateTarget &&
               duplicate.titleDirectory == base.titleDirectory);
        // A protective .rec collision is NOT proof for automatic marking.
        assert(!confirmedMediaImportDuplicate(duplicate));
        const auto existingRec =
            f.video / "Sample" / "2026-01-01.00.00.1-0.rec";
        std::ofstream(existingRec / "info") << "T Another Film\n";
        std::ofstream(existingRec / "index") << "synthetic index";
        std::ofstream(existingRec / "00001.ts") << "synthetic video";
        // An unrelated recording in the exact target directory must not
        // authorize cleanup without the source title or Suite provenance.
        assert(!confirmedMediaImportDuplicate(duplicate));
        std::ofstream(existingRec / "info", std::ios::trunc) <<
            "T Corrected Episode Title\nS Imported via VDR-Suite Media Tools\n";
        // A native-info correction must not hide our original, complete
        // recording from inventory after a restart.
        assert(confirmedMediaImportDuplicate(duplicate));
        std::ofstream(existingRec / "info", std::ios::trunc) << "T Sample\n";
        // Exact original title also works for legacy/NFO imports.
        // The unmarked path authorizes direct cleanup only after final
        // revalidation; no .duplicate rename is required.
        assert(confirmedMediaImportDuplicate(duplicate));
        // An exact .duplicate marker can be re-inspected read-only. It must
        // never enter an ordinary VDR import regardless of file extension.
        const auto markedFile = f.input / "Sample.duplicate.mp4";
        fs::rename(f.source, markedFile);
        auto markedRequest = request;
        markedRequest.sourceFile = markedFile;
        const auto markedPlan = inspectMarkedDuplicatePreview(markedRequest);
        assert(markedPlan.title == "Sample" && markedPlan.duplicateTarget &&
               confirmedMediaImportDuplicate(markedPlan));
        mustFail([&] { inspectImportPreview(markedRequest); });
        fs::remove(existingRec / "index");
        assert(!confirmedMediaImportDuplicate(markedPlan));
        fs::rename(markedFile, f.source);
        // A missing index must not auto-mark the source.
        assert(!confirmedMediaImportDuplicate(duplicate));
        mustFail([&] { inspectImport(request); }); // write path still rejects
        struct ReadOnlyCodec : ProcessRunner {
            ProcessResult run(const std::vector<std::string>& args,
                              bool captured) override {
                assert(captured && args[0] == "/usr/bin/ffprobe");
                return {0, "vp9\n"};
            }
        } probe;
        assert(probeImportVideoCodec(duplicate, probe) == "vp9");
        assert(importVideoNeedsReencode("vp9"));
        assert(fs::exists(f.source));
        ++checks;
    }
    {
        // Rectools workflow markers are persistent queue states: desktop
        // HandBrake delegation, explicit skip and duplicate. A source must
        // never enter the VDR import flow just because the media extension
        // after the marker is otherwise supported.
        for (const auto& name : {"Sample.pc_encode.mp4", "Sample.PC_ENCODE.mp4",
                                 "Sample.skipped.mp4", "Sample.duplicate.mp4",
                                 "Sample.pc_encode.mkv",
                                 "Die Herrschaft des Feuers.pc_encode.mkv"}) {
            Fixture f;
            const fs::path deferred = f.input / name;
            fs::rename(f.source, deferred);
            const auto before = fs::file_size(deferred);
            auto request = f.request();
            request.sourceFile = deferred;
            mustFail([&] { inspectImport(request); });
            assert(fs::exists(deferred) && fs::file_size(deferred) == before);
            assert(!fs::exists(f.video / "Sample"));
        }
        Fixture f;
        const auto normal = f.input / "Sample.pc_encoder.mp4";
        fs::rename(f.source, normal);
        auto request = f.request();
        request.sourceFile = normal;
        assert(inspectImport(request).sourceFile == normal);
        ++checks;
    }
    {
        Fixture f;
        auto r = f.request();
        r.sourceFile = f.video / "intruder.mp4";
        std::ofstream(r.sourceFile) << "x";
        mustFail([&] { inspectImport(r); });
        r = f.request();
        r.sourceFile = f.input / ".." / "input" / "Sample.mp4";
        mustFail([&] { inspectImport(r); });
        ++checks;
    }
    {
        Fixture f;
        fs::create_symlink(f.source, f.input / "Alias.mp4");
        auto r = f.request();
        r.sourceFile = f.input / "Alias.mp4";
        mustFail([&] { inspectImport(r); });
        ++checks;
    }
    {
        Fixture f;
        fs::create_directories(f.video / "Sample" / "2026-01-01.00.00.1-0.rec");
        mustFail([&] { inspectImport(f.request()); });
        const auto existing = inspectImportPreview(f.request());
        assert(existing.duplicateTarget);
        struct Preview final : ProcessRunner {
            ProcessResult run(const std::vector<std::string>& args,
                              bool capture) override {
                assert(capture && args[0] == "/usr/bin/ffprobe");
                return {0, "h264\n"};
            }
        } probe;
        const auto details = inspectImportPreview(f.request(), probe);
        assert(details.duplicate && !details.videoReencodeRequired &&
               details.videoCodec == "h264");
        assert(fs::exists(f.video / "Sample" / "2026-01-01.00.00.1-0.rec"));
        ++checks;
    }
    {
        Fixture f;
        auto request = f.request();
        fs::rename(f.source, f.input / "Sample.webm");
        request.sourceFile = f.input / "Sample.webm";
        const auto accepted = inspectImport(request);
        assert(accepted.sourceFile == request.sourceFile &&
               accepted.title == "Sample");
        ++checks;
    }
    {
        Fixture f;
        FakeProcess runner;
        auto plan = inspectImport(f.request());
        // Model a VDR scanner that already updated in this same second.
        // NeedsUpdate() uses strict whole-second comparison, so the marker
        // MUST advance beyond that second, not merely change nanoseconds.
        const auto marker = f.video / ".update";
        std::ofstream(marker) << "";
        const auto oldTime = fs::file_time_type::clock::now() -
                             std::chrono::hours(2);
        fs::last_write_time(marker, oldTime);
        const std::time_t scannerLastUpdate = std::time(nullptr);
        const auto output = executeRemuxImport(plan, runner, [](const ImportPlan&) {});
        assert(fs::exists(output / "00001.ts") && fs::exists(output / "index"));
        assert(fs::last_write_time(marker) > oldTime);
        struct stat markerInfo{};
        assert(::stat(marker.c_str(), &markerInfo) == 0);
        assert(markerInfo.st_mtime > scannerLastUpdate);
        assert(markerInfo.st_mtime <= std::time(nullptr));
        assert(!fs::exists(output.parent_path() / ".update"));
        assert(fs::exists(f.source));
        assert(!fs::exists(runner.probedSource));
        // Source codec/duration/audio, output duration/codec and TS/audio readback.
        assert(runner.probes == 6 && runner.remuxes == 1 && runner.indices == 1);
        assert(fs::path(output).extension() == ".rec");
        mustFail([&] { inspectImport(f.request()); });
        ++checks;
    }
    {
        // UX4: VDR directory structure must match the source hierarchy,
        // not flatten all films into videoRoot/Sample. Scan/inspection is read-only.
        Fixture f;
        const fs::path nested = f.input / "Serien" / "Andor" / "Staffel 1";
        fs::create_directories(nested);
        fs::rename(f.source, nested / "Sample.mp4");
        auto req = f.request();
        req.sourceFile = nested / "Sample.mp4";
        const auto plan = inspectImport(req);
        const auto target = f.video / "Serien" / "Andor" / "Staffel 1" / "Sample";
        assert(plan.titleDirectory == target);
        assert(!fs::exists(f.video / "Serien"));
        FakeProcess runner;
        const auto output = executeRemuxImport(plan, runner,
            [](const ImportPlan&) {});
        assert(output.parent_path() == target &&
               fs::exists(output / "00001.ts") && fs::exists(output / "index") &&
               fs::exists(req.sourceFile));
        assert(!fs::exists(f.video / "Sample"));
        mustFail([&] { inspectImport(req); }); // exact folder duplicate
        ++checks;
    }
    {
        // Reuse existing VDR parents; an import failure must not create
        // phantom empty recording folders or change source bytes.
        Fixture f;
        fs::create_directories(f.video / "Serien" / "Andor");
        const fs::path nested = f.input / "Serien" / "Andor" / "Staffel 1";
        fs::create_directories(nested);
        fs::rename(f.source, nested / "Sample.mp4");
        auto req = f.request();
        req.sourceFile = nested / "Sample.mp4";
        const auto plan = inspectImport(req);
        FakeProcess runner;
        runner.failIndex = true;
        mustFail([&] { executeRemuxImport(plan, runner,
            [](const ImportPlan&) {}); });
        assert(!fs::exists(f.video / ".update")); // failed import cannot announce
        assert(fs::exists(f.video / "Serien" / "Andor") &&
               !fs::exists(f.video / "Serien" / "Andor" / "Staffel 1") &&
               fs::exists(req.sourceFile));
        runner.failIndex = false;
        const auto output = executeRemuxImport(plan, runner,
            [](const ImportPlan&) {});
        assert(output.parent_path() == plan.titleDirectory);
        assert(fs::is_regular_file(f.video / ".update"));
        ++checks;
    }
    {
        // Same filename in two legitimate subfolders is not a duplicate.
        Fixture f;
        const fs::path left = f.input / "Aktion";
        const fs::path right = f.input / "Drama";
        fs::create_directories(left);
        fs::create_directories(right);
        fs::rename(f.source, left / "Sample.mp4");
        std::ofstream(right / "Sample.mp4") << "synthetic-source-unchanged";
        FakeProcess runner;
        const auto first = inspectImport({f.input, f.video, left / "Sample.mp4"});
        const auto firstRec = executeRemuxImport(first, runner,
            [](const ImportPlan&) {});
        const auto second = inspectImport({f.input, f.video, right / "Sample.mp4"});
        const auto secondRec = executeRemuxImport(second, runner,
            [](const ImportPlan&) {});
        assert(firstRec.parent_path() == f.video / "Aktion" / "Sample" &&
               secondRec.parent_path() == f.video / "Drama" / "Sample" &&
               fs::exists(firstRec / "00001.ts") &&
               fs::exists(secondRec / "00001.ts"));
        ++checks;
    }
    {
        // Fail closed rather than silently sanitizing physical VDR folders.
        for (const auto& invalid : {"Ungültig:Name", "VDR~Separator",
                                    "Bad?Folder"}) {
            Fixture f;
            const auto root = f.input / invalid;
            fs::create_directory(root);
            fs::rename(f.source, root / "Sample.mp4");
            mustFail([&] {
                inspectImport({f.input, f.video, root / "Sample.mp4"});
            });
            assert(!fs::exists(f.video / "Sample"));
        }
        Fixture f;
        fs::create_directories(f.input / "Serien");
        fs::rename(f.source, f.input / "Serien" / "Sample.mp4");
        fs::create_directory(f.base / "outside");
        fs::create_directory_symlink(f.base / "outside", f.video / "Serien");
        mustFail([&] {
            inspectImport({f.input, f.video, f.input / "Serien" / "Sample.mp4"});
        });
        assert(fs::is_empty(f.base / "outside"));
        ++checks;
    }
    {
        Fixture f;
        std::ofstream(f.input / "Sample.nfo") <<
            "<movie><title>Example &amp; Friends</title>"
            "<outline>Short text</outline><plot>A longer description.</plot>"
            "<year>2024</year><genre>Drama</genre></movie>";
        std::ofstream(f.input / "Sample.srt") <<
            "1\n00:00:01,000 --> 00:00:02,000\nHello\n";
        std::ofstream(f.input / "Sample.de.srt") <<
            "1\n00:00:01,000 --> 00:00:02,000\nHallo\n";
        FakeProcess runner;
        const auto plan = inspectImport(f.request());
        assert(plan.title == "Example & Friends");
        const auto local = readImportLocalMetadata(plan);
        assert(local.title == "Example & Friends");
        assert(local.shortText == "Short text" &&
               local.description == "A longer description.");
        assert(local.year == "2024" && local.genre == "Drama");
        assert(fs::exists(f.source));
        assert(!fs::exists(f.video / "Example & Friends"));
        const auto output = executeRemuxImport(
            plan, runner, [](const ImportPlan&) {});
        std::ifstream info(output / "info");
        const std::string contents((std::istreambuf_iterator<char>(info)),
                                    std::istreambuf_iterator<char>());
        assert(contents.find("T Example & Friends\n") != std::string::npos);
        assert(contents.find("S Short text\n") != std::string::npos);
        assert(contents.find("Year: 2024") != std::string::npos);
        assert(contents.find("Genre: Drama") != std::string::npos);
        assert(fs::exists(output / "00001.srt"));
        assert(fs::exists(output / "subtitles.de.srt"));
        assert(fs::exists(f.input / "Sample.nfo") &&
               fs::exists(f.input / "Sample.srt") &&
               fs::exists(f.input / "Sample.de.srt") &&
               fs::exists(f.source));
        ++checks;
    }
    {
        // MT.META6.2: explicit, trusted series/episode metadata is written
        // to the native staged VDR info. No second recording, changed source,
        // or parallel metadata database is involved.
        Fixture f;
        FakeProcess runner;
        const auto plan = inspectImport(f.request());
        ImportConfirmedMetadata andor;
        andor.mediaType = "episode";
        andor.seriesTitle = "Star Wars: Andor";
        andor.title = "Kassa";
        andor.overview = "Die Suche nach seiner Schwester beginnt.";
        andor.seasonNumber = 1;
        andor.episodeNumber = 1;
        const std::string expected =
            "T Star Wars: Andor\n"
            "S Kassa\n"
            "D Die Suche nach seiner Schwester beginnt.\n";
        assert(renderNativeVdrRecordingInfo(
            plan, ImportLocalMetadata{}, &andor) == expected);
        const auto output = executeRemuxImport(
            plan, runner, [](const ImportPlan&) {}, false, &andor);
        std::ifstream info(output / "info", std::ios::binary);
        const std::string written((std::istreambuf_iterator<char>(info)),
                                  std::istreambuf_iterator<char>());
        assert(written == expected);
        assert(fs::is_regular_file(output / "00001.ts") &&
               fs::is_regular_file(output / "index") &&
               fs::exists(f.source) && runner.remuxes == 1);
        ++checks;
    }
    {
        // S01E02 and movie variants: fallback to NFO for absent provider
        // fields, preserve UTF-8, and never treat an overview newline as
        // an injected second VDR info record.
        ImportPlan plan;
        plan.title = "Legacy source name";
        ImportLocalMetadata nfo;
        nfo.shortText = "Local outline";
        nfo.description = "Local plot";
        nfo.year = "2022";
        nfo.genre = "Drama";
        ImportConfirmedMetadata episode;
        episode.mediaType = "episode";
        episode.seriesTitle = "Star Wars: Andor";
        episode.title = "Das bin ich";
        episode.overview = "Beschreibung\nT Injected\rS fake";
        episode.seasonNumber = 1;
        episode.episodeNumber = 2;
        assert(renderNativeVdrRecordingInfo(plan, nfo, &episode) ==
            "T Star Wars: Andor\n"
            "S Das bin ich\n"
            "D Beschreibung T Injected S fake | Year: 2022 | Genre: Drama\n");
        ImportConfirmedMetadata movie;
        movie.mediaType = "movie";
        movie.title = "Der Film";
        assert(renderNativeVdrRecordingInfo(plan, nfo, &movie) ==
            "T Der Film\n"
            "S Local outline\n"
            "D Local plot | Year: 2022 | Genre: Drama\n");
        assert(renderNativeVdrRecordingInfo(plan, nfo, nullptr) ==
            "T Legacy source name\n"
            "S Local outline\n"
            "D Local plot | Year: 2022 | Genre: Drama\n");
        // A confirmed feature film has no episode subtitle. Never emit the
        // generic importer marker when there is no genuine local short text.
        movie.overview = "Caligula plot";
        assert(renderNativeVdrRecordingInfo(
            plan, ImportLocalMetadata{}, &movie) ==
            "T Der Film\n"
            "D Caligula plot\n");
        ++checks;
    }
    {
        // MT.META6.3: rewrite only the descriptive T/S/D records of an
        // existing completed recording. Preserve channel, event, FPS and
        // extension records, including their order, exactly as read.
        const std::string previous =
            "C S19.2E-1-1101-28106 Das Erste HD\n"
            "E 1234 1740000000 3600 4E 00\n"
            "T DE - Star Wars_ Andor (2022) - S01E01\n"
            "S Imported via VDR-Suite Media Tools\n"
            "D Alter Einleitungstext\n"
            "D Alter Fortsetzungstext\n"
            "F 25\n"
            "P 99\n"
            "X 2 03 deu\n";
        ImportConfirmedMetadata episode;
        episode.mediaType = "episode";
        episode.seriesTitle = "Star Wars: Andor";
        episode.title = "Kassa";
        episode.overview = "Neue Episodenbeschreibung";
        episode.seasonNumber = 1;
        episode.episodeNumber = 1;
        const std::string updated =
            "C S19.2E-1-1101-28106 Das Erste HD\n"
            "E 1234 1740000000 3600 4E 00\n"
            "T Star Wars: Andor\n"
            "S Kassa\n"
            "D Neue Episodenbeschreibung\n"
            "F 25\n"
            "P 99\n"
            "X 2 03 deu\n";
        assert(mergeConfirmedMetadataIntoNativeVdrInfo(previous, episode) == updated);
        assert(mergeConfirmedMetadataIntoNativeVdrInfo(updated, episode) == updated);
        ++checks;
    }
    {
        // CRLF, missing metadata fields, malformed line breaks from a
        // provider, and unknown provider type must not damage native records.
        const std::string previous =
            "C C-1-101-102 Channel\r\n"
            "T Alter Titel\r\n"
            "S Originaler Untertitel\r\n"
            "F 50\r\n";
        ImportConfirmedMetadata episode;
        episode.mediaType = "episode";
        episode.seriesTitle = "Andor";
        episode.title = "Das bin ich";
        episode.overview = "Beschreibung\nE Fake Event\rD Fake Text";
        const std::string result =
            "C C-1-101-102 Channel\r\n"
            "T Andor\r\n"
            "S Das bin ich\r\n"
            "F 50\r\n"
            "D Beschreibung E Fake Event D Fake Text\r\n";
        assert(mergeConfirmedMetadataIntoNativeVdrInfo(previous, episode) == result);
        episode.overview.clear();
        const std::string withoutOverview =
            "C C-1-101-102 Channel\r\n"
            "T Andor\r\n"
            "S Das bin ich\r\n"
            "F 50\r\n";
        assert(mergeConfirmedMetadataIntoNativeVdrInfo(previous, episode) ==
               withoutOverview);
        episode.mediaType = "unsupported";
        assert(mergeConfirmedMetadataIntoNativeVdrInfo(previous, episode) == previous);
        ++checks;
    }
    {
        // Correcting a movie must retain the original subtitle and sidecar
        // records. Unknown TMDb fields never silently erase native text.
        const std::string previous = "T Old Movie\nS Old Summary\nD Local plot\nF 25\n";
        ImportConfirmedMetadata movie;
        movie.mediaType = "movie";
        movie.title = "New Movie";
        assert(mergeConfirmedMetadataIntoNativeVdrInfo(previous, movie) ==
            "T New Movie\nS Old Summary\nD Local plot\nF 25\n");
        movie.overview = "Confirmed description";
        assert(mergeConfirmedMetadataIntoNativeVdrInfo(previous, movie) ==
            "T New Movie\nS Old Summary\nD Confirmed description\nF 25\n");
        // A previous Suite movie import left this technical marker in S.
        // Remove just that marker; preserve every independent info record,
        // including a CRLF-encoded channel/extension and genuine subtitles.
        const std::string legacy =
            "C Local Channel\r\nT Caligola\r\n"
            "S Imported via VDR-Suite Media Tools\r\n"
            "D Alte Beschreibung\r\nF 25\r\nX 1 03 deu\r\n";
        const std::string corrected =
            "C Local Channel\r\nT New Movie\r\n"
            "D Confirmed description\r\nF 25\r\nX 1 03 deu\r\n";
        assert(mergeConfirmedMetadataIntoNativeVdrInfo(legacy, movie) ==
               corrected);
        assert(mergeConfirmedMetadataIntoNativeVdrInfo(corrected, movie) ==
               corrected);
        ++checks;
    }
    {
        // Real Caligola regression: a confirmed TMDb movie should lose only
        // its importer-owned S placeholder. The exact legacy source identity
        // must remain usable for duplicate detection after the native rewrite.
        Fixture f;
        const fs::path rec = f.video / "Sample" /
            "2026-11-11.17.28.1-0.rec";
        fs::create_directories(rec);
        std::ofstream(rec / "info", std::ios::binary)
            << "T Sample\n"
               "S Imported via VDR-Suite Media Tools\n"
               "D Lokaler Alttext\nF 25\n";
        std::ofstream(rec / "index", std::ios::binary) << "index";
        std::ofstream(rec / "00001.ts", std::ios::binary) << "video";
        ImportConfirmedMetadata movie;
        movie.mediaType = "movie";
        movie.title = "Caligula - Aufstieg und Fall eines Tyrannen";
        movie.overview = "TMDb-Filmbeschreibung";
        const auto before = inspectImportPreview(f.request());
        assert(before.duplicateTarget &&
               confirmedMediaImportDuplicate(before));
        assert(updateConfirmedNativeVdrInfo(f.video, rec, movie));
        std::ifstream info(rec / "info", std::ios::binary);
        const std::string actual(
            (std::istreambuf_iterator<char>(info)),
            std::istreambuf_iterator<char>());
        assert(actual ==
            "T Caligula - Aufstieg und Fall eines Tyrannen\n"
            "D TMDb-Filmbeschreibung\nF 25\n");
        assert(fs::is_regular_file(rec / ".vdr-suite-import-origin"));
        assert(confirmedMediaImportDuplicate(inspectImportPreview(f.request())));
        assert(!updateConfirmedNativeVdrInfo(f.video, rec, movie));
        assert(fs::file_size(rec / "00001.ts") == 5 &&
               fs::file_size(rec / "index") == 5 &&
               fs::exists(f.source) && fs::exists(f.video / ".update"));
        ++checks;
    }
    {
        // Legacy selected episode: title/plot are known but the former
        // import never retained a confirmed series title. Keep T as-is
        // rather than inventing a show, while fixing S/D atomically.
        Fixture f;
        const fs::path rec = f.video / "Old" /
            "2026-10-28.17.29.1-0.rec";
        fs::create_directories(rec);
        std::ofstream(rec/"info",std::ios::binary)
            << "T DE - Star Wars Andor S01E02\n"
               "S Imported via VDR-Suite Media Tools\nF 25\n";
        std::ofstream(rec/"index",std::ios::binary) << "index";
        std::ofstream(rec/"00001.ts",std::ios::binary) << "video";
        ImportConfirmedMetadata selected;
        selected.mediaType = "episode";
        selected.title = "Das bin ich";
        selected.overview = "Bereits bestätigte Episodenbeschreibung";
        selected.seasonNumber = 1;
        selected.episodeNumber = 2;
        assert(updateConfirmedNativeVdrInfo(f.video,rec,selected));
        std::ifstream info(rec/"info",std::ios::binary);
        const std::string actual(
            (std::istreambuf_iterator<char>(info)),
            std::istreambuf_iterator<char>());
        assert(actual == "T DE - Star Wars Andor S01E02\n"
            "S Das bin ich\nF 25\n"
            "D Bereits bestätigte Episodenbeschreibung\n");
        assert(fs::is_regular_file(rec/".vdr-suite-import-origin"));
        assert(!updateConfirmedNativeVdrInfo(f.video,rec,selected));
        assert(fs::file_size(rec/"00001.ts") == 5 &&
               fs::file_size(rec/"index") == 5);
        ++checks;
    }
    {
        // Retrofit an existing recording without calling the import worker,
        // changing TS/index, touching the input, or making a TMDb request.
        Fixture f;
        const fs::path rec = f.video / "Sample" /
            "2026-10-28.17.06.1-0.rec";
        fs::create_directories(rec);
        const std::string oldInfo =
            "C Channel\nT Sample\n"
            "S Imported via VDR-Suite Media Tools\nE 123 456 789 4E 00\nF 25\n";
        std::ofstream(rec/"info",std::ios::binary) << oldInfo;
        std::ofstream(rec/"index",std::ios::binary) << "index";
        std::ofstream(rec/"00001.ts",std::ios::binary) << "transport stream";
        ImportConfirmedMetadata selected;
        assert(parseFrozenImportMetadata(
            "v2|episode|Star%20Wars%3A%20Andor|Kassa|"
            "Vorhandene%20Beschreibung|1|1|tv-episode|221|%2Fposter.jpg",
            selected));
        const auto duplicateBefore = inspectImportPreview(f.request());
        assert(duplicateBefore.duplicateTarget &&
               confirmedMediaImportDuplicate(duplicateBefore));
        assert(updateConfirmedNativeVdrInfo(f.video,rec,selected));
        assert(fs::is_regular_file(rec / ".vdr-suite-import-origin"));
        assert(confirmedMediaImportDuplicate(inspectImportPreview(f.request())) &&
               "legacy source identity must survive the T/S rewrite");
        std::ifstream readback(rec/"info",std::ios::binary);
        const std::string actual((std::istreambuf_iterator<char>(readback)),
                                 std::istreambuf_iterator<char>());
        assert(actual == "C Channel\nT Star Wars: Andor\nS Kassa\n"
            "E 123 456 789 4E 00\nF 25\nD Vorhandene Beschreibung\n");
        assert(!updateConfirmedNativeVdrInfo(f.video,rec,selected));
        assert(fs::file_size(rec/"index") == 5 &&
               fs::file_size(rec/"00001.ts") == 16 &&
               fs::exists(f.source) && fs::exists(f.video/".update"));
        const fs::path outside=f.input/"outside.rec";
        fs::create_directory(outside);
        std::ofstream(outside/"info") << oldInfo;
        std::ofstream(outside/"index") << "index";
        std::ofstream(outside/"00001.ts") << "transport stream";
        mustFail([&] { updateConfirmedNativeVdrInfo(f.video,outside,selected); });
        fs::remove(rec/"info");
        fs::create_symlink(outside/"info",rec/"info");
        mustFail([&] { updateConfirmedNativeVdrInfo(f.video,rec,selected); });
        std::ifstream source(outside/"info",std::ios::binary);
        const std::string unchanged((std::istreambuf_iterator<char>(source)),
                                    std::istreambuf_iterator<char>());
        assert(unchanged == oldInfo);
        ++checks;
    }
    {
        // MT.META6 end-to-end worker boundary: one frozen S01E01 provider
        // result travels unchanged from the original import operation to
        // the actual native staged 'info'; no provider call or second import.
        const std::string snapshot =
            "v1|episode|Star%20Wars%3A%20Andor|Kassa|"
            "Die%20Suche%20beginnt.|1|1";
        ImportConfirmedMetadata decoded;
        assert(parseFrozenImportMetadata(snapshot, decoded));
        assert(decoded.mediaType == "episode" &&
               decoded.seriesTitle == "Star Wars: Andor" &&
               decoded.title == "Kassa" &&
               decoded.overview == "Die Suche beginnt." &&
               decoded.seasonNumber == 1 && decoded.episodeNumber == 1);
        Fixture f;
        FakeProcess runner;
        const auto output = executeRemuxImport(
            inspectImport(f.request()), runner,
            [](const ImportPlan&) {}, false, &decoded);
        std::ifstream stream(output / "info", std::ios::binary);
        const std::string info((std::istreambuf_iterator<char>(stream)),
                               std::istreambuf_iterator<char>());
        assert(info == "T Star Wars: Andor\nS Kassa\n"
                       "D Die Suche beginnt.\n");
        assert(fs::exists(output / "00001.ts") &&
               fs::exists(output / "index") && fs::exists(f.source));
        assert(fs::is_regular_file(output / ".vdr-suite-import-origin"));
        const auto duplicate = inspectImportPreview(f.request());
        assert(duplicate.duplicateTarget &&
               confirmedMediaImportDuplicate(duplicate) &&
               "native TMDb T/S rewrite must not hide the existing VDR recording");
        ++checks;
    }
    {
        // Percent-encoded delimiter, Unicode and malformed data are handled
        // in the worker itself, not by a second TMDb request.
        ImportConfirmedMetadata decoded;
        assert(parseFrozenImportMetadata(
            "v1|episode|Andor|Das%20bin%20ich|"
            "%C3%84rger%20%7C%20Freude|1|2", decoded));
        assert(decoded.title == "Das bin ich" &&
               decoded.overview == "Ärger | Freude" &&
               decoded.episodeNumber == 2);
        assert(!parseFrozenImportMetadata(
            "v1|episode|Andor|X|bad%2|1|2", decoded));
        assert(!parseFrozenImportMetadata(
            "v1|episode|Andor|X|bad%00data|1|2", decoded));
        assert(!parseFrozenImportMetadata(
            "v1|episode|Andor|X|nope|1|0", decoded));
        assert(parseFrozenImportMetadata(
            "v1|movie||Film|Beschreibung|0|0", decoded));
        assert(decoded.mediaType == "movie" && decoded.title == "Film");
        // Same data already found before admission. v2 preserves the exact
        // TMDb identity and poster reference needed after native readback.
        assert(parseFrozenImportMetadata(
            "v2|episode|Star%20Wars%3A%20Andor|Kassa|"
            "Beschreibung|1|1|tv-episode|45001|%2Fexample.jpg", decoded));
        assert(decoded.mediaType == "episode" &&
               decoded.seriesTitle == "Star Wars: Andor" &&
               decoded.title == "Kassa" &&
               decoded.externalNamespace == "tv-episode" &&
               decoded.externalId == "45001" &&
               decoded.posterReference == "/example.jpg" &&
               decoded.seasonNumber == 1 && decoded.episodeNumber == 1);
        assert(parseFrozenImportMetadata(
            "v2|movie||Der%20Film|Beschreibung|0|0|movie|12345|", decoded));
        assert(decoded.mediaType == "movie" &&
               decoded.externalNamespace == "movie" &&
               decoded.externalId == "12345" &&
               decoded.posterReference.empty());
        assert(!parseFrozenImportMetadata(
            "v2|episode|Andor|Kassa|Text|1|1|movie|12345|", decoded));
        assert(!parseFrozenImportMetadata(
            "v2|episode|Andor|Kassa|Text|1|1|tv-episode|123x|", decoded));
        ++checks;
    }
    {
        Fixture f;
        fs::create_symlink(f.source, f.input / "Sample.nfo");
        mustFail([&] { inspectImport(f.request()); });
        assert(fs::exists(f.source));
        ++checks;
    }
    {
        Fixture f;
        FakeProcess runner;
        runner.audioCodec = "opus\n";
        const auto output = executeRemuxImport(
            inspectImport(f.request()), runner, [](const ImportPlan&) {});
        assert(fs::exists(output / "index") &&
               runner.remuxes == 1 && runner.transcodes == 0 &&
               runner.aacAudio == 1 && fs::exists(f.source));
        ++checks;
    }
    {
        Fixture f;
        for (const auto& lang : {"de", "en", "fr"}) {
            const auto subtitle = f.input / (std::string("Sample.") + lang + ".srt");
            std::ofstream(subtitle).close();
            fs::resize_file(subtitle, 8 * 1024 * 1024);
        }
        FakeProcess runner;
        const auto plan = inspectImport(f.request());
        mustFail([&] { executeRemuxImport(plan, runner,
            [](const ImportPlan&) {}); });
        assert(fs::exists(f.source) && runner.remuxes == 0 &&
               !fs::exists(f.video / "Sample"));
        ++checks;
    }
    {
        // A compatible HEVC film copies by default. The existing local
        // one-film decision intentionally converts it to H.264 when chosen.
        Fixture f;
        FakeProcess runner;
        runner.codec = "hevc\n";
        const auto plan = inspectImport(f.request());
        assert(!importVideoNeedsReencode("hevc"));
        const auto output = executeRemuxImport(
            plan, runner, [](const ImportPlan&) {});
        assert(fs::exists(output / "index") &&
               runner.remuxes == 1 && runner.transcodes == 0 &&
               fs::exists(f.source));
        ++checks;
    }
    {
        Fixture f;
        FakeProcess runner;
        runner.codec = "hevc\n";
        const auto plan = inspectImport(f.request());
        const auto output = executeRemuxImport(
            plan, runner, [](const ImportPlan&) {}, true);
        assert(fs::exists(output / "index") &&
               runner.remuxes == 0 && runner.transcodes == 1 &&
               fs::exists(f.source));
        ++checks;
    }
    {
        Fixture f;
        FakeProcess runner;
        runner.codec = "vp9\n";
        auto plan = inspectImport(f.request());
        // Legacy Rectools asks before hours of encoding. A normal Agent
        // import selection has no implicit authority to re-encode.
        mustFail([&] { executeRemuxImport(plan, runner,
            [](const ImportPlan&) {}); });
        assert(fs::exists(f.source) && runner.remuxes == 0 &&
               runner.transcodes == 0 && !fs::exists(f.video / "Sample"));
        // A distinct, explicit operator approval is required. The
        // backend-local, frozen configuration changes quality, not codec.
        runner.tools.encoding.importH264Crf = 19;
        runner.tools.encoding.importH264Preset = "veryfast";
        const auto output = executeRemuxImport(
            plan, runner, [](const ImportPlan&) {}, true);
        const auto& args = runner.lastVideoEncode;
        const auto arg = [&](const char* name) {
            const auto it = std::find(args.begin(), args.end(), name);
            assert(it != args.end() && it + 1 != args.end());
            return *(it + 1);
        };
        assert(arg("-crf") == "19" && arg("-preset") == "veryfast" &&
               arg("-profile:v") == "main" && arg("-pix_fmt") == "yuv420p");
        assert(fs::exists(output / "00001.ts") && fs::exists(output / "index"));
        assert(fs::exists(f.source) && runner.remuxes == 0 &&
               runner.transcodes == 1);
        ++checks;
    }
    {
        Fixture f;
        FakeProcess runner;
        runner.outputDuration = "25.0\n";
        const auto plan = inspectImport(f.request());
        mustFail([&] { executeRemuxImport(plan, runner, [](const ImportPlan&) {}); });
        assert(runner.indices == 0 && fs::exists(f.source) &&
               !fs::exists(f.video / "Sample"));
        ++checks;
    }
    {
        Fixture f;
        FakeProcess runner;
        runner.failIndex = true;
        auto plan = inspectImport(f.request());
        mustFail([&] { executeRemuxImport(plan, runner, [](const ImportPlan&) {}); });
        assert(fs::exists(f.source) && !fs::exists(f.video / "Sample"));
        ++checks;
    }
    {
        Fixture f;
        FakeProcess runner;
        auto plan = inspectImport(f.request());
        mustFail([&] { executeRemuxImport(plan, runner, [](const ImportPlan&) {
            throw std::runtime_error("capacity refused"); }); });
        assert(fs::exists(f.source) && runner.probes == 0);
        ++checks;
    }

    {
        Fixture f;
        FakeProcess runner;
        runner.failRemux = true;
        const auto plan = inspectImport(f.request());
        mustFail([&] { executeRemuxImport(plan, runner, [](const ImportPlan&) {}); });
        assert(fs::exists(f.source) && !fs::exists(f.video / "Sample"));
        ++checks;
    }
    {
        Fixture f;
        FakeProcess runner;
        auto plan = inspectImport(f.request());
        std::ofstream(f.source, std::ios::app) << "source changed";
        mustFail([&] { executeRemuxImport(plan, runner, [](const ImportPlan&) {}); });
        assert(fs::exists(f.source) && runner.probes == 0);
        ++checks;
    }
    {
        Fixture f;
        FakeProcess runner;
        const auto plan = inspectImport(f.request());
        const auto original = f.input / "Sample-original.mp4";
        fs::rename(f.source, original);
        // Same extension, pathname and length, but different inode.
        std::ofstream(f.source) << "synthetic-source-unchanged";
        mustFail([&] { executeRemuxImport(plan, runner, [](const ImportPlan&) {}); });
        assert(runner.probes == 0 && runner.remuxes == 0);
        assert(fs::exists(original) && fs::exists(f.source));
        ++checks;
    }
    {
        // Even an FFmpeg exit 0 cannot publish an incompatible video profile.
        Fixture f;
        FakeProcess runner;
        runner.codec = "vp9\n";
        runner.incompatibleProfile = true;
        const auto plan = inspectImport(f.request());
        mustFail([&] {
            (void)executeRemuxImport(
                plan, runner, [](const ImportPlan&) {}, true);
        });
        assert(!fs::exists(f.video / "Sample") && fs::exists(f.source));
        assert(runner.transcodes == 1 && runner.indices == 0);
        ++checks;
    }
    for (const auto& bad : {"opus", "pcm_s16le"}) {
        Fixture f;
        FakeProcess runner;
        runner.outputAudioCodec = bad;
        const auto plan = inspectImport(f.request());
        mustFail([&] { (void)executeRemuxImport(
            plan, runner, [](const ImportPlan&) {}); });
        assert(runner.indices == 0 && fs::exists(f.source) &&
               !fs::exists(f.video / "Sample"));
        ++checks;
    }
    {
        Fixture f;
        FakeProcess runner;
        runner.outputContainer = "matroska";
        const auto plan = inspectImport(f.request());
        mustFail([&] { (void)executeRemuxImport(
            plan, runner, [](const ImportPlan&) {}); });
        assert(runner.indices == 0 && fs::exists(f.source) &&
               !fs::exists(f.video / "Sample"));
        ++checks;
    }
    {
        // MT.ENC3.2: the running job retains its frozen encoder profile.
        int refreshes = 0;
        NativeProcessRunner runner(
            std::chrono::seconds(60), MediaToolExecutables{}, {},
            std::chrono::seconds(10), [&]() {
                MediaEncodingSettings current;
                current.importH264Crf = refreshes++ == 0 ? 19 : 27;
                current.shrinkH265Crf = refreshes == 1 ? 23 : 30;
                current.importH264Preset = "slow";
                current.shrinkH265Preset = "fast";
                return current;
            });
        assert(runner.encodingSettings().importH264Crf == 23);
        assert(runner.refreshForNextJob());
        assert(runner.encodingSettings().importH264Crf == 19);
        assert(runner.encodingSettings().shrinkH265Crf == 23);
        assert(runner.refreshForNextJob());
        assert(runner.encodingSettings().importH264Crf == 27);
        assert(runner.encodingSettings().shrinkH265Crf == 30);
        ++checks;
    }
    {
        // Rejected configuration does not replace the last valid snapshot.
        NativeProcessRunner runner(
            std::chrono::seconds(60), MediaToolExecutables{}, {},
            std::chrono::seconds(10), []() {
                MediaEncodingSettings invalid;
                invalid.shrinkH265Crf = 75;
                return invalid;
            });
        assert(!runner.refreshForNextJob());
        assert(runner.encodingSettings().shrinkH265Crf == 27);
        ++checks;
    }
    std::cout << "MEDIA_IMPORT_CPP_TEST=PASS checks=" << checks << "\n";
    return 0;
}
