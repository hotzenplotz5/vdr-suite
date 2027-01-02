#include "PinnedMediaImportAgentExecutor.h"
#include "MediaImportRecordingEvidence.h"
#include "MediaToolsImportRunLock.h"
#include "MediaImport.h"

#include <ctime>
#include <openssl/evp.h>

#include <cassert>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <grp.h>
#include <pwd.h>
#include <sys/wait.h>
#include <thread>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;
using namespace vdrsuite::mediatools;

// Linked with --wrap=unlinkat to inject a kernel refusal into the real cleanup.
static int unlinkError = 0;
extern "C" int __real_unlinkat(int, const char*, int);
static int syncError = 0;
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd)
{
    if (!syncError) return __real_fsync(fd);
    errno = syncError;
    return -1;
}
extern "C" int __wrap_unlinkat(int fd, const char* name, int flags)
{
    if (!unlinkError) return __real_unlinkat(fd, name, flags);
    errno = unlinkError;
    return -1;
}

namespace {
std::int64_t nowSeconds()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string sha256(const fs::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    if (!stream) throw std::runtime_error("fixture binary read");
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    if (!ctx || EVP_DigestInit_ex(ctx, EVP_sha256(), nullptr) != 1)
        throw std::runtime_error("sha init");
    char block[8192];
    while (stream)
    {
        stream.read(block, sizeof block);
        if (stream.gcount() > 0 &&
            EVP_DigestUpdate(ctx, block,
                static_cast<std::size_t>(stream.gcount())) != 1)
            throw std::runtime_error("sha update");
    }
    unsigned char bytes[EVP_MAX_MD_SIZE];
    unsigned count = 0;
    if (EVP_DigestFinal_ex(ctx, bytes, &count) != 1 || count != 32)
        throw std::runtime_error("sha final");
    EVP_MD_CTX_free(ctx);
    std::string hex;
    const char* digits = "0123456789abcdef";
    for (unsigned index = 0; index < count; ++index) {
        hex.push_back(digits[bytes[index] >> 4]);
        hex.push_back(digits[bytes[index] & 15]);
    }
    return hex;
}

struct Fixture {
    fs::path root, binary, approval, manifest, runLock;
    explicit Fixture(const char* fixtureBinary = "/bin/true")
    {
        if (::geteuid() != 0 || !std::getenv("TMPDIR") ||
            std::string(std::getenv("TMPDIR")) != "/root")
            throw std::runtime_error("CI root fixture only");
        struct stat parent{};
        if (::stat("/run", &parent) != 0 || !S_ISDIR(parent.st_mode) ||
            parent.st_uid != 0 || (parent.st_mode & 0022) != 0)
            throw std::runtime_error("unsafe test fixture parent");
        std::string pattern = "/run/vdr-a6-pinned-XXXXXX";
        std::vector<char> name(pattern.begin(), pattern.end());
        name.push_back('\0');
        if (!::mkdtemp(name.data())) throw std::runtime_error("mkdtemp");
        root = name.data();
        binary = root / "usr/libexec/vdr-suite/addons/rectools/vdr-suite-media-import";
        approval = root / "etc/vdr-suite/addon-approvals/rectools.json";
        // The Agent reads the pinned, root-owned companion beside the handler,
        // not the separately descriptive /usr/share add-on inventory.
        manifest = root / "usr/libexec/vdr-suite/addons/rectools/addon.json";
        runLock = approval.parent_path() / kMediaImportRunLockName;
        fs::create_directories(binary.parent_path());
        fs::create_directories(approval.parent_path());
        fs::create_directories(manifest.parent_path());
        // The real composed Stage also includes the descriptive share tree.
        fs::create_directories(root / "usr/share/vdr-suite/addons/rectools");
        for (const char* dir : {"", "usr", "usr/libexec",
            "usr/libexec/vdr-suite", "usr/libexec/vdr-suite/addons",
            "usr/libexec/vdr-suite/addons/rectools", "etc",
            "etc/vdr-suite", "etc/vdr-suite/addon-approvals",
            "usr/share", "usr/share/vdr-suite", "usr/share/vdr-suite/addons",
            "usr/share/vdr-suite/addons/rectools"})
            if (::chmod((root / dir).c_str(), 0755) != 0)
                throw std::runtime_error("chmod directory");
        // Real executable bytes, deliberately NOT a Media Import binary.
        // A successful isolated fd-exec can therefore mutate no recordings.
        fs::copy_file(fixtureBinary, binary);
        if (::chmod(binary.c_str(), 0755) != 0)
            throw std::runtime_error("chmod binary");
        writeManifest();
        writeApproval(false);
        writeRunLock();
    }
    void writeRunLock()
    {
        std::ofstream file(runLock, std::ios::trunc | std::ios::binary);
        file.close();
        if (::chmod(runLock.c_str(), 0644) != 0)
            throw std::runtime_error("chmod run lock");
    }
    void writeManifest()
    {
        std::ofstream out(manifest, std::ios::trunc);
        out << "{\"schemaVersion\":1,\"id\":\"rectools\",\"version\":\"0.1.0\","
               "\"package\":\"vdr-suite-addon-media-tools\",\"state\":\"scaffold\","
               "\"displayName\":\"Media Tools\",\"description\":\"Inactive\","
               "\"entrypoints\":[],\"capabilities\":[],\"permissions\":[],"
               "\"dependencies\":[]}\n";
        out.close();
        if (::chmod(manifest.c_str(), 0644) != 0)
            throw std::runtime_error("chmod manifest");
    }
    void writeApproval(bool revoked)
    {
        std::ofstream out(approval, std::ios::trunc);
        out << "{\"id\":\"rectools\",\"origin\":\"manual\","
               "\"package\":\"vdr-suite-addon-media-tools\","
               "\"schemaVersion\":1,\"sha256\":\""
            << sha256(binary) << "\",\"state\":\""
            << (revoked ? "revoked" : "approved")
            << "\",\"version\":\"0.1.0\"}\n";
        out.close();
        if (::chmod(approval.c_str(), 0644) != 0)
            throw std::runtime_error("chmod approval");
    }
    ~Fixture()
    {
        std::error_code error;
        fs::remove_all(root, error);
    }
};

struct Inventory final : ILocalMediaImportInventory {
    bool valid = true;
    bool swapped = false;
    bool swappedTarget = false;
    bool swappedIdentity = false;
    bool sourceProofUnavailable = false;
    int resolutions = 0;
    bool resolve(const std::string& backend, const std::string& sourceId,
                 LocalMediaImportSource& out) override
    {
        ++resolutions;
        if (backend != "backend" || sourceId != "inventory_17_opaque") return false;
        out = {"/ci-only/media-in",
               swappedTarget ? "/ci-only/other-destination" : "/ci-only/media-out",
               !valid ? "/ci-only/media-in/../private" :
               swapped ? "/ci-only/media-in/another.ts" :
               "/ci-only/media-in/recording.ts"};
        out.sourceDevice = sourceProofUnavailable ? 0 : 10;
        out.sourceInode = swappedIdentity ? 99 : 11;
        out.sourceBytes = 1024;
        out.sourceMtimeNanoseconds = 42;
        return true;
    }
};
struct Grants final : ILocalMediaImportAuthorization {
    bool allowed = true;
    int checks = 0;
    bool granted(const BackendAgentCommandAssignment& assignment) override
    {
        ++checks;
        return allowed && assignment.operationId == "op_a6" &&
            assignment.claimEpoch == 5 && assignment.backendGeneration == 19;
    }
};
// Real files under TMPDIR: a source plus its confirmed complete recording.
struct DeleteInventory final : ILocalMediaImportInventory {
    fs::path base;
    LocalMediaImportSource source;
    DeleteInventory()
    {
        std::string pattern = "/root/vdr-a6-delete-XXXXXX";
        std::vector<char> name(pattern.begin(), pattern.end());
        name.push_back('\0');
        if (!::mkdtemp(name.data())) throw std::runtime_error("mkdtemp");
        base = name.data();
        fs::create_directories(base / "in");
        fs::create_directories(base / "video");
        const auto file = base / "in" / "Sample.ts";
        std::ofstream(file) << "source bytes";
        const auto plan = inspectImportPreview(
            {base / "in", base / "video", file});
        const auto rec = plan.titleDirectory / "2026-10-21.18.00.00-0.rec";
        fs::create_directories(rec);
        std::ofstream(rec / "info") << "S Imported via VDR-Suite Media Tools\n";
        std::ofstream(rec / "index") << "index";
        std::ofstream(rec / "00001.ts") << "recording";
        source = {base / "in", base / "video", file};
        source.sourceDevice = plan.sourceDevice;
        source.sourceInode = plan.sourceInode;
        source.sourceBytes = plan.sourceBytes;
        source.sourceMtimeSeconds = plan.sourceMtimeSeconds;
        source.sourceMtimeNanoseconds = plan.sourceMtimeNanoseconds;
    }
    ~DeleteInventory()
    {
        std::error_code error;
        fs::remove_all(base, error);
    }
    bool resolve(const std::string&, const std::string&,
                 LocalMediaImportSource& out) override
    {
        out = source;
        return true;
    }
};

BackendAgentCommandAssignment command()
{
    BackendAgentCommandAssignment a;
    a.present = true;
    a.requestId = "req_a6";
    a.correlationId = "corr_a6";
    a.operationId = "op_a6";
    a.jobId = "job_a6";
    a.attemptId = "att_a6";
    a.claimEpoch = 5;
    a.commandId = "cmd_a6";
    a.backendId = "backend";
    a.agentId = "agent";
    a.agentInstanceId = "instance";
    a.backendGeneration = 19;
    a.commandType = kMediaImportCommandType;
    a.payloadVersion = 1;
    a.payload = "{\"sourceId\":\"inventory_17_opaque\"}";
    a.verificationPolicy = "reconciliation_required";
    a.assignedAt = nowSeconds() - 1;
    a.deadline = nowSeconds() + 40;
    a.requestFingerprint = backendAgentCommandFingerprint(a);
    assert(backendAgentCommandValidAssignment(a));
    return a;
}
}

int main()
{
    // MT.META6 uses the SAME command and source identity. Existing v1/v2
    // payloads replay unchanged; v8/v9 bind the one-time TMDb snapshot.
    const std::string id = "sourceopaque0123456789";
    const std::string snapshot =
        "v1|episode|Andor|Kassa|Description%20here|1|1";
    std::string selected;
    MediaImportDecision choice;
    const auto standard = mediaImportSelectionJson(id, MediaImportDecision::import);
    const auto originalLocal = mediaImportSelectionJson(id, MediaImportDecision::local);
    const auto automatic = mediaImportSelectionJson(
        id, MediaImportDecision::import, snapshot);
    const auto automaticLocal = mediaImportSelectionJson(
        id, MediaImportDecision::local, snapshot);
    assert(parseMediaImportSelection(standard, selected, choice) &&
           selected == id && choice == MediaImportDecision::import &&
           mediaImportSelectionVersion(choice, standard) == 1);
    assert(parseMediaImportSelection(originalLocal, selected, choice) &&
           choice == MediaImportDecision::local &&
           mediaImportSelectionVersion(choice, originalLocal) == 2);
    assert(parseMediaImportSelection(automatic, selected, choice) &&
           selected == id && choice == MediaImportDecision::import &&
           mediaImportSelectionVersion(choice, automatic) == 8 &&
           mediaImportSelectionMetadata(automatic) == snapshot);
    assert(parseMediaImportSelection(automaticLocal, selected, choice) &&
           choice == MediaImportDecision::local &&
           mediaImportSelectionVersion(choice, automaticLocal) == 9 &&
           mediaImportSelectionMetadata(automaticLocal) == snapshot);
    assert(!parseMediaImportSelection(
        mediaImportSelectionJson(id, MediaImportDecision::duplicate, snapshot)
          + "extra", selected, choice));
    const auto malformed = mediaImportSelectionJson(
        id, MediaImportDecision::import,
        "v1|episode|Andor|X|bad%2|1|1");
    assert(!parseMediaImportSelection(malformed, selected, choice));

    Fixture fixture;
    Inventory inventory;
    Grants grants;
    PinnedMediaImportAgentExecutor executor(
        fixture.root.string(), "backend", 19, inventory, grants);
    auto a = command();
    assert(executor.available());
    assert(executor.authorize(a, "backend", 19));
    assert(executor.execute(a) == MediaImportAgentOutcome::submitted);
    assert(executor.execute(a) == MediaImportAgentOutcome::rejected);
    assert(grants.checks >= 2);

    // MT.EVENT1: direct import has the same six-hour-capable Core deadline.
    // Synthetic approved handler exits immediately; no actual long encode.
    {
        Fixture longDirectFixture;
        Inventory longDirectInventory;
        Grants longDirectGrants;
        PinnedMediaImportAgentExecutor longDirect(
            longDirectFixture.root.string(), "backend", 19,
            longDirectInventory, longDirectGrants);
        auto direct = command();
        direct.deadline = nowSeconds() + 6 * 3600;
        direct.requestFingerprint = backendAgentCommandFingerprint(direct);
        assert(backendAgentCommandValidAssignment(direct));
        assert(longDirect.authorize(direct, "backend", 19));
        assert(longDirect.execute(direct) == MediaImportAgentOutcome::submitted);
        assert(longDirect.takeFailureCode().empty());
    }

    // MT.EVENT1: a locally authorized encode has that same Core deadline.
    // Both fixture binaries exit immediately; no media is modified.
    {
        Fixture slowFixture;
        Inventory slowInventory;
        Grants slowGrants;
        PinnedMediaImportAgentExecutor slow(
            slowFixture.root.string(), "backend", 19,
            slowInventory, slowGrants);
        auto local = command();
        local.payload = mediaImportSelectionJson(
            "inventory_17_opaque", MediaImportDecision::local);
        local.payloadVersion = 2;
        local.deadline = nowSeconds() + 6 * 3600;
        local.requestFingerprint = backendAgentCommandFingerprint(local);
        assert(backendAgentCommandValidAssignment(local));
        assert(slow.authorize(local, "backend", 19));
        assert(slow.execute(local) == MediaImportAgentOutcome::submitted);
        assert(slow.takeFailureCode().empty());
    }
    {
        Fixture failingFixture("/bin/false");
        Inventory failingInventory;
        Grants failingGrants;
        PinnedMediaImportAgentExecutor failing(
            failingFixture.root.string(), "backend", 19,
            failingInventory, failingGrants);
        auto local = command();
        local.payload = mediaImportSelectionJson(
            "inventory_17_opaque", MediaImportDecision::local);
        local.payloadVersion = 2;
        local.deadline = nowSeconds() + 6 * 3600;
        local.requestFingerprint = backendAgentCommandFingerprint(local);
        assert(failing.authorize(local, "backend", 19));
        assert(failing.execute(local) == MediaImportAgentOutcome::unknown);
        assert(failing.takeFailureCode() == "worker_failed");
        assert(failing.takeFailureCode().empty());
    }

    // The installed executable may be altered IN PLACE after its descriptor
    // was pinned. The initial SHA-256 cannot authorize these new bytes.
    assert(executor.authorize(a, "backend", 19));
    {
        std::fstream file(fixture.binary,
            std::ios::in | std::ios::out | std::ios::binary);
        assert(static_cast<bool>(file));
        char initial = 0;
        file.get(initial);
        assert(static_cast<bool>(file));
        file.seekp(0);
        file.put(static_cast<char>(initial ^ 0x01));
        file.flush();
        assert(static_cast<bool>(file));
        assert(executor.execute(a) == MediaImportAgentOutcome::rejected);
        file.seekp(0);
        file.put(initial);
        file.flush();
        assert(static_cast<bool>(file));
    }
    assert(executor.available());
    assert(executor.authorize(a, "backend", 19));
    assert(executor.execute(a) == MediaImportAgentOutcome::submitted);

    fs::remove(fixture.runLock);
    assert(!executor.available());
    assert(executor.authorize(a, "backend", 19));
    assert(executor.execute(a) == MediaImportAgentOutcome::rejected);
    fixture.writeRunLock();
    assert(::chmod(fixture.runLock.c_str(), 0666) == 0);
    assert(!executor.available());
    assert(::chmod(fixture.runLock.c_str(), 0644) == 0);
    auto exclusive = MediaToolsImportRunLock::tryAcquire(
        fixture.root.string(),
        MediaToolsImportRunLock::Mode::exclusiveMaintenance);
    assert(exclusive.has_value());
    assert(!executor.available());
    assert(executor.authorize(a, "backend", 19));
    assert(executor.execute(a) == MediaImportAgentOutcome::rejected);
    exclusive.reset();
    assert(executor.available());

    fs::remove(fixture.manifest);
    assert(!executor.available());
    assert(!executor.authorize(a, "backend", 19));
    fixture.writeManifest();
    assert(executor.available());
    assert(executor.authorize(a, "backend", 19));
    fs::remove(fixture.manifest);
    assert(executor.execute(a) == MediaImportAgentOutcome::rejected);
    fixture.writeManifest();
    assert(executor.available());

    assert(executor.authorize(a, "backend", 19));
    fixture.writeApproval(true);
    assert(executor.execute(a) == MediaImportAgentOutcome::rejected);
    fixture.writeApproval(false);

    // delete_duplicate: a refused unlink is a rejection without effect, an
    // I/O error stays uncertain, and success returns the marker evidence.
    {
        DeleteInventory deleteInventory;
        Grants deleteGrants;
        PinnedMediaImportAgentExecutor deleter(
            fixture.root.string(), "backend", 19,
            deleteInventory, deleteGrants);
        auto request = command();
        request.payload = mediaImportSelectionJson(
            "inventory_17_opaque", MediaImportDecision::deleteDuplicate);
        request.payloadVersion = mediaImportSelectionVersion(
            MediaImportDecision::deleteDuplicate, request.payload);
        request.requestFingerprint = backendAgentCommandFingerprint(request);
        const auto run = [&](int error) {
            unlinkError = error;
            assert(deleter.authorize(request, "backend", 19));
            const auto outcome = deleter.execute(request);
            unlinkError = 0;
            return outcome;
        };
        for (int error : {EROFS, EACCES, EPERM, EBUSY}) {
            assert(run(error) == MediaImportAgentOutcome::rejected);
            assert(fs::exists(deleteInventory.source.sourceFile));
            assert(deleter.takeMarkerEvidence().empty());
            assert(deleter.takeFailureCode().empty());
        }
        for (int error : {EIO, ENOENT}) {
            assert(run(error) == MediaImportAgentOutcome::unknown);
            assert(deleter.takeFailureCode() == "source_removal_uncertain");
        }
        assert(fs::exists(deleteInventory.source.sourceFile));
        syncError = EIO;
        assert(run(0) == MediaImportAgentOutcome::unknown);
        syncError = 0;
        assert(!fs::exists(deleteInventory.source.sourceFile));
        assert(deleter.takeFailureCode() == "source_removal_uncertain");
        assert(deleter.takeMarkerEvidence().empty());
        DeleteInventory success;
        PinnedMediaImportAgentExecutor remover(
            fixture.root.string(), "backend", 19, success, deleteGrants);
        assert(remover.authorize(request, "backend", 19));
        assert(remover.execute(request) == MediaImportAgentOutcome::marked);
        assert(!fs::exists(success.source.sourceFile));
        assert(!remover.takeMarkerEvidence().empty());
    }

    // A previously authorized opaque inventory token must not be remapped
    // to different source bytes or a different output directory before exec.
    assert(executor.authorize(a, "backend", 19));
    inventory.swapped = true;
    assert(executor.execute(a) == MediaImportAgentOutcome::rejected);
    inventory.swapped = false;
    assert(executor.authorize(a, "backend", 19));
    inventory.swappedTarget = true;
    assert(executor.execute(a) == MediaImportAgentOutcome::rejected);
    inventory.swappedTarget = false;
    assert(executor.authorize(a, "backend", 19));
    inventory.swappedIdentity = true;
    assert(executor.execute(a) == MediaImportAgentOutcome::rejected);
    inventory.swappedIdentity = false;

    grants.allowed = false;
    assert(!executor.authorize(a, "backend", 19));
    assert(executor.execute(a) == MediaImportAgentOutcome::rejected);
    grants.allowed = true;

    inventory.valid = false;
    assert(!executor.authorize(a, "backend", 19));
    inventory.valid = true;
    assert(!executor.authorize(a, "backend", 20));

    a.payload = "{\"sourceId\":\"../../etc/passwd\"}";
    a.requestFingerprint = backendAgentCommandFingerprint(a);
    assert(!executor.authorize(a, "backend", 19));
    assert(executor.execute(a) == MediaImportAgentOutcome::rejected);

    // A worker that survives its Agent parent must retain the kernel lock
    // through exec. This separate synthetic /bin/sleep process never opens
    // or mutates any media or VDR recording.
    int ready[2] = {-1, -1};
    assert(::pipe(ready) == 0);
    const pid_t detached = ::fork();
    assert(detached >= 0);
    if (detached == 0) {
        ::close(ready[0]);
        auto inherited = MediaToolsImportRunLock::tryAcquire(
            fixture.root.string(),
            MediaToolsImportRunLock::Mode::sharedExecution);
        if (!inherited || !inherited->inheritInExecChild())
            ::_exit(8);
        const char marker = 'R';
        if (::write(ready[1], &marker, 1) != 1)
            ::_exit(9);
        ::close(ready[1]);
        ::execl("/bin/sleep", "sleep", "1", static_cast<char*>(nullptr));
        ::_exit(10);
    }
    ::close(ready[1]);
    char marker = '\0';
    assert(::read(ready[0], &marker, 1) == 1 && marker == 'R');
    ::close(ready[0]);
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    assert(!MediaToolsImportRunLock::tryAcquire(
        fixture.root.string(),
        MediaToolsImportRunLock::Mode::exclusiveMaintenance).has_value());
    int detachedStatus = 0;
    assert(::waitpid(detached, &detachedStatus, 0) == detached);
    assert(WIFEXITED(detachedStatus) && WEXITSTATUS(detachedStatus) == 0);
    assert(MediaToolsImportRunLock::tryAcquire(
        fixture.root.string(),
        MediaToolsImportRunLock::Mode::exclusiveMaintenance).has_value());

    // The normal Agent process runs unprivileged. Prove that the same
    // root-owned approval and pinned executable work after dropping every
    // supplemental group and uid/gid in this disposable CI fixture.
    const passwd* nobody = ::getpwnam("nobody");
    assert(nobody != nullptr && nobody->pw_uid != 0);
    const pid_t child = ::fork();
    assert(child >= 0);
    if (child == 0)
    {
        if (::setgroups(0, nullptr) != 0 ||
            ::setgid(nobody->pw_gid) != 0 ||
            ::setuid(nobody->pw_uid) != 0 ||
            ::geteuid() == 0)
            ::_exit(2);
        Inventory unprivilegedInventory;
        Grants unprivilegedGrants;
        PinnedMediaImportAgentExecutor unprivileged(
            fixture.root.string(), "backend", 19,
            unprivilegedInventory, unprivilegedGrants);
        const auto operation = command();
        if (!unprivileged.available() ||
            !unprivileged.authorize(operation, "backend", 19) ||
            unprivileged.execute(operation) != MediaImportAgentOutcome::submitted)
            ::_exit(3);
        ::_exit(0);
    }
    int status = 0;
    assert(::waitpid(child, &status, 0) == child);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);

    // Worker failures: bounded stderr, fixed categories, no deadlock.
    {
        struct Scenario final : ILocalMediaImportInventory {
            Inventory base;
            std::string name;
            bool resolve(const std::string& backend, const std::string& id,
                         LocalMediaImportSource& out) override
            {
                if (!base.resolve(backend, id, out)) return false;
                out.sourceFile = "/ci-only/media-in/scenario-" + name + ".ts";
                return true;
            }
        } scenario;
        Fixture failing(std::getenv("MEDIA_IMPORT_TEST_RECEIPT_BINARY"));
        Grants failingGrants;
        PinnedMediaImportAgentExecutor runner(
            failing.root.string(), "backend", 19, scenario, failingGrants);
        const auto run = [&](const char* name, int seconds) {
            scenario.name = name;
            auto request = command();
            if (seconds) {
                request.deadline = std::time(nullptr) + seconds;
                request.requestFingerprint =
                    backendAgentCommandFingerprint(request);
            }
            assert(runner.authorize(request, "backend", 19));
            assert(runner.execute(request) == MediaImportAgentOutcome::unknown);
            return runner.takeFailureCode();
        };
        assert(run("silent", 0) == "worker_failed");      // old Worker
        assert(run("publishing", 0) == "worker_failed");  // may have published
        assert(run("noisy", 0) == "worker_failed");
        // The pinned Worker emits exit 107: diagnostic only, never publication proof.
        assert(run("subtitle", 0) == "subtitle_inventory_failed");
        FILE* journal = std::tmpfile();
        assert(journal);
        const int saved = ::dup(STDERR_FILENO);
        assert(saved >= 0 && ::dup2(::fileno(journal), STDERR_FILENO) >= 0);
        assert(run("lock", 0) == "import_lock_permission_denied");
        std::fflush(stderr);
        assert(::dup2(saved, STDERR_FILENO) >= 0);
        ::close(saved);
        std::rewind(journal);
        char bytes[2048]{};
        const auto count = std::fread(bytes, 1, sizeof bytes, journal);
        std::fclose(journal);
        const std::string text(bytes, count);
        assert(text.find("exit=138 reason=import_lock_permission_denied stage=start "
                         "detail=lock_present_denied diagnostic_exit=138") != std::string::npos);
        assert(text.find("/secret/path") == std::string::npos);
        assert(run("hang", 3) == "worker_time_limit");
    }

    // This separate reviewed synthetic ELF outputs a committed .rec receipt
    // but writes no files. It proves the actual pinned fd/pipe parser.
    const char* receiptBinary = std::getenv(
        "MEDIA_IMPORT_TEST_RECEIPT_BINARY");
    assert(receiptBinary != nullptr && *receiptBinary != '\0');
    Fixture receiptFixture(receiptBinary);
    Inventory receiptInventory;
    Grants receiptGrants;
    PinnedMediaImportAgentExecutor receiptExecutor(
        receiptFixture.root.string(), "backend", 19,
        receiptInventory, receiptGrants);
    const auto receiptAssignment = command();
    assert(receiptExecutor.authorize(receiptAssignment, "backend", 19));
    assert(receiptExecutor.execute(receiptAssignment) ==
        MediaImportAgentOutcome::submitted);
    const std::string proof = receiptExecutor.takeRecordingEvidence();
    std::string committedRecording, committedSource;
    assert(parseMediaImportResultEvidence(
        proof, committedRecording, committedSource));
    assert(committedRecording == recordingPathEvidence(
        "/ci-only/media-out/Media/2026-10-21.18.00.00-0.rec"));
    assert(committedSource == mediaImportSourceEvidence(
        "/ci-only/media-in/recording.ts", 10, 11, 1024, 0, 42));
    // The production cache refresh must accept current source-bound proofs
    // and legacy recording-only journals, but not malformed composites.
    assert(validMediaImportResultRecordingEvidence(proof));
    assert(validMediaImportResultRecordingEvidence(committedRecording));
    assert(!validMediaImportResultRecordingEvidence(proof + "|extra"));
    assert(!validMediaImportResultRecordingEvidence(""));
    assert(receiptExecutor.takeRecordingEvidence().empty());

    // A worker can publish an independently verifiable recording even
    // when the source snapshot cannot authorize cleanup. Do not lose the
    // recording proof or invent a source proof in this case.
    receiptInventory.sourceProofUnavailable = true;
    assert(receiptExecutor.authorize(receiptAssignment, "backend", 19));
    assert(receiptExecutor.execute(receiptAssignment) ==
        MediaImportAgentOutcome::submitted);
    const auto recordingOnly = receiptExecutor.takeRecordingEvidence();
    std::string recordingOnlyPath, absentSourceProof;
    assert(parseMediaImportResultEvidence(
        recordingOnly, recordingOnlyPath, absentSourceProof));
    assert(recordingOnlyPath == committedRecording);
    assert(absentSourceProof.empty());
    assert(validMediaImportResultRecordingEvidence(recordingOnly));
    assert(receiptExecutor.takeRecordingEvidence().empty());

    // Exercise the real pinned fd-exec and journal path: diagnostic code
    // survives, raw worker stderr is suppressed, no false commit or retry.
    Fixture diagnosticFixture(receiptBinary);
    Inventory diagnosticInventory;
    Grants diagnosticGrants;
    PinnedMediaImportAgentExecutor diagnosticExecutor(
        diagnosticFixture.root.string(), "backend", 19,
        diagnosticInventory, diagnosticGrants);
    auto diagnosticAssignment = command();
    diagnosticAssignment.payload = mediaImportSelectionJson(
        "inventory_17_opaque", MediaImportDecision::local);
    diagnosticAssignment.payloadVersion = 2;
    diagnosticAssignment.requestFingerprint =
        backendAgentCommandFingerprint(diagnosticAssignment);
    assert(diagnosticExecutor.authorize(diagnosticAssignment, "backend", 19));
    FILE* journal = std::tmpfile();
    assert(journal);
    const int savedStderr = ::dup(STDERR_FILENO);
    assert(savedStderr >= 0);
    std::fflush(stderr);
    assert(::dup2(::fileno(journal), STDERR_FILENO) >= 0);
    const auto outcome = diagnosticExecutor.execute(diagnosticAssignment);
    std::fflush(stderr);
    assert(::dup2(savedStderr, STDERR_FILENO) >= 0);
    ::close(savedStderr);
    std::rewind(journal);
    char journalBytes[4096];
    const std::size_t count = std::fread(journalBytes, 1, sizeof journalBytes, journal);
    std::fclose(journal);
    const std::string journalText(journalBytes, count);
    assert(outcome == MediaImportAgentOutcome::unknown);
    assert(diagnosticExecutor.takeFailureCode() == "index_missing_or_empty");
    assert(diagnosticExecutor.takeFailureArchiveEvidence().empty());
    assert(diagnosticExecutor.takeRecordingEvidence().empty());
    assert(journalText.find("MEDIA_IMPORT_WORKER_DIAG operation=" +
        diagnosticAssignment.operationId + " backend=backend exit=76 reason=index_missing_or_empty")
        != std::string::npos);
    assert(journalText.find("/private/fixture-source.mp4") == std::string::npos);
}
