#include "LocalMediaImportInventory.h"

#include "MediaImport.h"
#include "MediaPathObservation.h"

#include <array>
#include <algorithm>
#include <cerrno>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <iomanip>
#include <fcntl.h>
#include <set>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace vdrsuite::mediatools {
namespace {
class FileDescriptor {
public:
    explicit FileDescriptor(int fd = -1) : fd_(fd) {}
    ~FileDescriptor() { if (fd_ >= 0) ::close(fd_); }
    FileDescriptor(const FileDescriptor&) = delete;
    FileDescriptor& operator=(const FileDescriptor&) = delete;
    int get() const { return fd_; }
private:
    int fd_;
};

bool rootControlled(int fd, bool directory)
{
    struct stat status{};
    return fd >= 0 && ::fstat(fd, &status) == 0 &&
        status.st_uid == 0 && (status.st_mode & 0022) == 0 &&
        (directory ? S_ISDIR(status.st_mode) : S_ISREG(status.st_mode));
}

bool inventoryIdentifier(const std::string& value, std::size_t minimum)
{
    if (value.size() < minimum || value.size() > 64) return false;
    for (unsigned char character : value)
        if (!(std::isalnum(character) || character == '_' || character == '-'))
            return false;
    return true;
}

bool readInventory(const std::filesystem::path& root, std::string& content)
{
    content.clear();
    if (!root.is_absolute() || root.lexically_normal() != root) return false;
    FileDescriptor base(::open(root.c_str(), O_RDONLY | O_DIRECTORY |
                                   O_NOFOLLOW | O_CLOEXEC));
    if (!rootControlled(base.get(), true)) return false;
    int parent = base.get();
    std::vector<int> opened;
    const auto cleanup = [&]() {
        for (auto it = opened.rbegin(); it != opened.rend(); ++it)
            ::close(*it);
    };
    for (const char* component : {"etc", "vdr-suite", "addon-sources"})
    {
        const int next = ::openat(parent, component,
            O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (!rootControlled(next, true))
        {
            if (next >= 0) ::close(next);
            cleanup();
            return false;
        }
        opened.push_back(next);
        parent = next;
    }
    FileDescriptor file(::openat(parent, "media-import.tsv",
                                O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
    cleanup();
    if (!rootControlled(file.get(), false)) return false;
    std::array<char, 4096> bytes{};
    while (true)
    {
        const ssize_t amount = ::read(file.get(), bytes.data(), bytes.size());
        if (amount < 0 && errno == EINTR) continue;
        if (amount < 0) return false;
        if (amount == 0) break;
        if (content.size() + static_cast<std::size_t>(amount) > 16384)
            return false;
        content.append(bytes.data(), static_cast<std::size_t>(amount));
    }
    return !content.empty() && content.back() == '\n' &&
           content.find('\0') == std::string::npos;
}

// The optional sixth column is a ROOT-ADMIN display alias, never a
// filesystem path or actor-controlled permission. Legacy five-column
// inventories retain exactly their previous semantics.
bool fields(const std::string& line, std::array<std::string, 6>& columns)
{
    std::size_t offset = 0;
    for (std::size_t i = 0; i < 5U; ++i)
    {
        const auto end = line.find('\t', offset);
        if (i < 4U && end == std::string::npos) return false;
        columns[i] = line.substr(offset,
            end == std::string::npos ? std::string::npos : end - offset);
        if (columns[i].empty()) return false;
        if (i == 4U) {
            if (end != std::string::npos) {
                columns[5] = line.substr(end + 1);
                // Only the local host reconciler consumes the optional
                // cleanup request. It cannot change source identity or label.
                const auto flag = columns[5].find('\t');
                if (columns[4] == "*" && flag != std::string::npos &&
                    columns[5].substr(flag) == "\tcleanup")
                    columns[5].resize(flag);
                if (columns[5].empty() ||
                    columns[5].size() > 64U ||
                    columns[5].find('\t') != std::string::npos ||
                    std::any_of(columns[5].begin(), columns[5].end(),
                        [](unsigned char ch) {
                            return ch < 0x20U || ch == 0x7fU ||
                                   ch == '/' || ch == '\\';
                        })) return false;
            }
        } else offset = end + 1;
    }
    return true;
}

struct IndexedSource {
    std::string id;
    LocalMediaImportSource source;
    std::string displayPrefix;
    std::string rootId;
    bool recordingPresent = false;
};

// Presentation-only prefix from the root-owned source inventory. The
// first row for each backend is the default. Source authority and opaque
// IDs continue to be revalidated by the existing Agent executor.
std::string displayPrefix(const std::string& alias, bool isDefault)
{
    if (alias.empty()) return {};
    return isDefault ? "Standard: " + alias : alias;
}

std::string displayLabel(const IndexedSource& source)
{
    const std::string stem = source.source.sourceFile.stem().string();
    if (source.displayPrefix.empty()) return stem;
    const std::string prefixed = source.displayPrefix + " · " + stem;
    return prefixed.size() <= 160U ? prefixed : stem;
}

// An actual Agent-derived root-relative directory, NOT a title heuristic.
// The existing scanner refuses symlinks; this metadata is never used for
// importing, and clients can only submit the immutable opaque source ID.
bool relativeSourceFolder(const IndexedSource& source, std::string& folder)
{
    namespace fs = std::filesystem;
    folder.clear();
    const fs::path root = source.source.sourceRoot;
    const fs::path parent = source.source.sourceFile.parent_path();
    const fs::path relative = parent.lexically_relative(root);
    if (relative.empty()) return false;
    if (relative == fs::path(".")) return true;
    for (const auto& part : relative) {
        if (part.empty() || part == "." || part == "..") return false;
    }
    folder = relative.generic_string();
    return folder.size() <= 240U && folder.front() != '/' &&
        folder.find('\\') == std::string::npos &&
        std::none_of(folder.begin(), folder.end(), [](unsigned char ch) {
            return ch < 0x20U || ch == 0x7fU;
        });
}

// Multiple approved roots can contain identically named subdirectories.
// Put a virtual source-name level above their root-relative folders. The
// virtual prefix is not a filesystem path and never grants access.
bool presentationFolder(const IndexedSource& source,
                        const std::vector<IndexedSource>& sources,
                        std::string& folder)
{
    if (!relativeSourceFolder(source, folder)) return false;
    std::set<std::string> roots;
    for (const auto& item : sources) roots.insert(item.rootId);
    if (roots.size() <= 1U) return true;
    std::string name = source.displayPrefix.empty()
        ? source.rootId : source.displayPrefix;
    if (name == "." || name == "..") name = source.rootId;
    // A duplicate alias must not collapse distinct approved roots.
    for (const auto& item : sources) {
        if (item.rootId != source.rootId &&
            (item.displayPrefix.empty() ? item.rootId : item.displayPrefix) == name) {
            name += " (" + source.rootId + ")";
            break;
        }
    }
    folder = folder.empty() ? name : name + "/" + folder;
    return folder.size() <= 240U;
}

LocalMediaImportSource toSource(const ImportPlan& plan) {
    LocalMediaImportSource source;
    source.sourceRoot = plan.sourceRoot;
    source.videoRoot = plan.videoRoot;
    source.sourceFile = plan.sourceFile;
    source.sourceDevice = plan.sourceDevice;
    source.sourceInode = plan.sourceInode;
    source.sourceBytes = plan.sourceBytes;
    source.sourceMtimeSeconds = plan.sourceMtimeSeconds;
    source.sourceMtimeNanoseconds = plan.sourceMtimeNanoseconds;
    return source;
}

// Deterministic opaque observation ID, not an authorization token. Core still
// checks the actor's grant, approved provider and the exact source snapshot.
std::string scannedId(const std::string& prefix, const LocalMediaImportSource& source) {
    std::ostringstream identity;
    identity << prefix << '\n' << source.sourceFile.generic_string() << '\n'
        << source.sourceDevice << ':' << source.sourceInode << ':'
        << source.sourceBytes << ':' << source.sourceMtimeSeconds << ':'
        << source.sourceMtimeNanoseconds;
    const std::string input = identity.str();
    auto fnv = [](const std::string& value, std::uint64_t seed) {
        std::uint64_t hash = seed;
        for (unsigned char ch : value) {
            hash ^= ch;
            hash *= UINT64_C(1099511628211);
        }
        return hash;
    };
    std::string inverse(input.rbegin(), input.rend());
    std::ostringstream result;
    result << "scan_" << std::hex << std::setfill('0') << std::setw(16)
        << fnv(input, UINT64_C(14695981039346656037)) << std::setw(16)
        << fnv(inverse, UINT64_C(7809847782465536322));
    return result.str();
}

bool validConfiguredRoot(const std::filesystem::path& root,
                         std::error_code* failure = nullptr) {
    namespace fs = std::filesystem;
    if (failure) failure->clear();
    if (!root.is_absolute() || root.lexically_normal() != root) return false;
    fs::path part;
    for (const auto& item : root) {
        part /= item;
        std::error_code error;
        if (fs::is_symlink(fs::symlink_status(part, error)) || error) {
            if (failure) *failure = error;
            return false;
        }
    }
    std::error_code error;
    const bool directory = fs::is_directory(root, error);
    if (failure) *failure = error;
    return directory;
}

// Describe failures already encountered by the scanner. No new access gate
// or privileged probe; paths and Linux account details stay backend-local.
const char* rootAccessFailure(const std::error_code& error, bool target) {
    if (error == std::errc::permission_denied ||
            error == std::errc::operation_not_permitted)
        return target ? "target_access_denied" : "source_access_denied";
    if (error == std::errc::no_such_file_or_directory ||
            error == std::errc::not_a_directory)
        return target ? "target_root_missing" : "source_root_missing";
    return "";
}

// Match the existing import policy before scanning a directory. Otherwise
// every candidate can be rejected individually and an invalid configuration
// looks like a successful empty scan.
bool disjointConfiguredRoots(const std::filesystem::path& sourceRoot,
                             const std::filesystem::path& videoRoot) {
    const auto inside = [](const auto& root, const auto& child) {
        const auto relative = child.lexically_relative(root);
        if (relative.empty() || relative.is_absolute()) return false;
        for (const auto& part : relative) if (part == "..") return false;
        return true;
    };
    return sourceRoot != videoRoot && !inside(sourceRoot, videoRoot) &&
        !inside(videoRoot, sourceRoot);
}

// Marked names are exposed ONLY as observations. Ordinary imports still
// require inspectImport(), which categorically rejects them.
bool inspectMarkedSource(const std::filesystem::path& sourceRoot,
                         const std::filesystem::path& videoRoot,
                         const std::filesystem::path& path,
                         LocalMediaImportSource& out)
{
    namespace fs = std::filesystem;
    out = {};
    if (!validConfiguredRoot(sourceRoot) ||
        !validConfiguredRoot(videoRoot) || !path.is_absolute() ||
        path.lexically_normal() != path || path == sourceRoot ||
        sourceRoot == videoRoot) return false;
    const auto relative = path.lexically_relative(sourceRoot);
    if (relative.empty() || relative.is_absolute()) return false;
    for (const auto& component : relative)
        if (component == ".." || component == ".") return false;
    if (!disjointConfiguredRoots(sourceRoot, videoRoot)) return false;
    const std::string name = path.filename().string();
    if (name.empty() || name.front() == '.' ||
        name.size() > 255 || name.find_first_of("\r\n\t") != std::string::npos)
        return false;
    std::string ext = path.extension().string();
    std::string stem = path.stem().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::transform(stem.begin(), stem.end(), stem.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (ext != ".mkv" && ext != ".mp4" && ext != ".ts" &&
        ext != ".mov" && ext != ".avi" && ext != ".webm" &&
        ext != ".m4v" && ext != ".php") return false;
    bool marked = false;
    for (const char* value : {".pc_encode", ".skipped", ".duplicate"}) {
        const std::string suffix(value);
        if (stem.size() > suffix.size() &&
            stem.compare(stem.size() - suffix.size(), suffix.size(), suffix) == 0)
            marked = true;
    }
    if (!marked) return false;
    fs::path parent = path.parent_path();
    while (parent != sourceRoot) {
        const auto status = fs::symlink_status(parent);
        if (!fs::is_directory(status) || fs::is_symlink(status) ||
            parent == parent.parent_path()) return false;
        parent = parent.parent_path();
    }
    struct stat st{};
    if (::lstat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode) ||
        st.st_nlink != 1 || st.st_size <= 0 || st.st_dev == 0 || st.st_ino == 0)
        return false;
    out.sourceRoot = sourceRoot;
    out.videoRoot = videoRoot;
    out.sourceFile = path;
    out.sourceDevice = static_cast<std::uint64_t>(st.st_dev);
    out.sourceInode = static_cast<std::uint64_t>(st.st_ino);
    out.sourceBytes = static_cast<std::uintmax_t>(st.st_size);
    out.sourceMtimeSeconds = st.st_mtim.tv_sec;
    out.sourceMtimeNanoseconds = st.st_mtim.tv_nsec;
    return true;
}

bool scanDirectory(const std::array<std::string, 6>& entry,
                   std::vector<IndexedSource>& found, bool& partial,
                   bool isDefault, std::string* diagnostic)
{
    namespace fs = std::filesystem;
    const fs::path sourceRoot(entry[2]), videoRoot(entry[3]);
    std::error_code error;
    if (!validConfiguredRoot(sourceRoot, &error)) {
        if (diagnostic) *diagnostic = rootAccessFailure(error, false);
        return false;
    }
    if (!validConfiguredRoot(videoRoot, &error)) {
        if (diagnostic) *diagnostic = rootAccessFailure(error, true);
        return false;
    }
    if (!disjointConfiguredRoots(sourceRoot, videoRoot))
        return false;
    // Walk every nested directory, not just the first two levels. An
    // iterative queue avoids unbounded recursive call stacks; never follow
    // symlinks and retain the existing global 4096-entry fail-closed cap.
    // An oversized scan exposes only verified candidates and MUST be
    // reported partial, not silently treated as empty or complete.
    const std::string prefix = displayPrefix(entry[5], isDefault);
    // The importer and marker worker already accept only these media
    // extensions. Exclude sidecars before sorting, canonicalization, and NFO
    // inspection, while still counting all directory entries for scan status.
    const auto isVideo = [](const fs::path& path) {
        std::string ext = path.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
            [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        return ext == ".mkv" || ext == ".mp4" || ext == ".ts" ||
               ext == ".mov" || ext == ".avi" || ext == ".webm" ||
               ext == ".m4v" || ext == ".php";
    };
    std::vector<fs::path> paths;
    std::vector<fs::path> directories{sourceRoot};
    bool walkTruncated = false;
    std::size_t entries = 0;
    for (std::size_t cursor = 0; cursor < directories.size(); ++cursor) {
        for (const auto& item : fs::directory_iterator(directories[cursor])) {
            if (++entries > 4096U) { walkTruncated = true; break; }
            const auto status = item.symlink_status();
            if (fs::is_symlink(status)) continue;
            if (fs::is_regular_file(status)) {
                if (isVideo(item.path())) paths.push_back(item.path());
            }
            else if (fs::is_directory(status)) directories.push_back(item.path());
        }
        if (walkTruncated) break;
    }
    std::sort(paths.begin(), paths.end());
    const auto now = fs::file_time_type::clock::now();
    for (const auto& path : paths) {
        // Do not hand a partially uploaded source to an unattended importer.
        // Every selection is re-inspected at dispatch and actual execution.
        if (now - fs::last_write_time(path) < std::chrono::minutes(2))
            continue;
        try {
            const auto plan = inspectImportPreview({sourceRoot, videoRoot, path});
            const auto local = toSource(plan);
            if (found.size() == 100U) { partial = true; break; }
            found.push_back({scannedId(entry[1], local), local, prefix,
                entry[1], plan.duplicateTarget && confirmedMediaImportDuplicate(plan)});
        } catch (...) {
            LocalMediaImportSource marked;
            if (inspectMarkedSource(sourceRoot, videoRoot, path, marked)) {
                if (found.size() == 100U) { partial = true; break; }
                found.push_back({scannedId(entry[1], marked), marked, prefix, entry[1]});
            }
        }
    }
    partial = partial || walkTruncated;
    return true;
}

// Observe the configured directories even for empty/failed source scans.
// Only the existing Agent snapshot path publishes, never a capability probe.
void observeRoots(const std::string& content, const std::string& backend)
{
    std::istringstream input(content);
    std::string line;
    std::vector<std::string> roots;
    while (std::getline(input, line)) {
        std::array<std::string, 6> entry{};
        if (!fields(line, entry) || entry[0] != backend || entry[4] != "*" ||
            roots.size() >= 18) return;
        if (roots.empty()) roots.push_back(entry[3]);
        if (roots.front() != entry[3]) return;
        roots.push_back(entry[2]);
    }
    if (!roots.empty())
        paths::publish(paths::encode(paths::revision(content), backend, roots));
}

bool inventorySources(const std::filesystem::path& root, const std::string& backendId,
                      std::vector<IndexedSource>& sources, bool* partial = nullptr,
                      std::string* diagnostic = nullptr, bool observe = false)
{
    sources.clear();
    bool truncated = false;
    if (partial) *partial = false;
    if (diagnostic) diagnostic->clear();
    std::string content;
    if (!readInventory(root, content)) return false;
    if (observe && root == "/" && ::geteuid() != 0) {
        try { observeRoots(content, backendId); }
        catch (const std::exception&) { /* Optional, never block an import. */ }
    }
    std::istringstream input(content);
    std::set<std::pair<std::string, std::string>> seenRows;
    std::string line;
    std::size_t rows = 0;
    bool firstBackendRoot = true;
    try {
        while (std::getline(input, line)) {
            if (++rows > 128 || line.empty() || line.back() == '\r')
                return false;
            std::array<std::string, 6> entry{};
            if (!fields(line, entry) ||
                !inventoryIdentifier(entry[0], 1) ||
                !inventoryIdentifier(entry[1], 16) ||
                !seenRows.emplace(entry[0], entry[1]).second)
                return false;
            if (entry[0] != backendId) continue;
            const bool isDefault = firstBackendRoot;
            firstBackendRoot = false;
            if (entry[4] == "*") {
                const std::filesystem::path sourceRoot(entry[2]), videoRoot(entry[3]);
                if (!disjointConfiguredRoots(sourceRoot, videoRoot) &&
                    validConfiguredRoot(sourceRoot) && validConfiguredRoot(videoRoot)) {
                    if (diagnostic) *diagnostic = "overlapping_roots";
                    return false;
                }
                try {
                    if (!scanDirectory(entry, sources, truncated, isDefault, diagnostic))
                        return false;
                } catch (const std::filesystem::filesystem_error& error) {
                    // Directory iteration and source mtime lookup may fail
                    // even when the configured root itself can be stat'ed.
                    if (diagnostic) *diagnostic = rootAccessFailure(error.code(), false);
                    return false;
                }
            } else {
                try {
                    const auto plan = inspectImportPreview({
                        entry[2], entry[3], entry[4]});
                    sources.push_back({entry[1], toSource(plan),
                        displayPrefix(entry[5], isDefault), entry[1],
                        plan.duplicateTarget && confirmedMediaImportDuplicate(plan)});
                } catch (...) {
                    // A marked source is selectable only by an explicit release.
                    LocalMediaImportSource marked;
                    if (inspectMarkedSource(entry[2], entry[3], entry[4], marked))
                        sources.push_back({entry[1], marked,
                            displayPrefix(entry[5], isDefault), entry[1]});
                }
            }
        }
    } catch (...) { return false; }
    std::sort(sources.begin(), sources.end(), [](const IndexedSource& a,
                                                  const IndexedSource& b) {
        return a.id < b.id;
    });
    for (std::size_t index = 1; index < sources.size(); ++index)
        if (sources[index].id == sources[index - 1].id) return false;
    // Maximum 100 visible films per scan/import session. Keep the verified
    // selection; report overflow so the UI can explain the 100-film limit.
    if (sources.size() > 100U) {
        sources.resize(100U);
        truncated = true;
    }
    if (partial) *partial = truncated;
    return true;
}
} // namespace

RootOwnedMediaImportInventory::RootOwnedMediaImportInventory(
    std::filesystem::path installRoot)
    : installRoot_(std::move(installRoot))
{
}


bool RootOwnedMediaImportInventory::resolve(
    const std::string& backendId, const std::string& sourceId,
    LocalMediaImportSource& output)
{
    output = {};
    if (!inventoryIdentifier(backendId, 1) ||
        !inventoryIdentifier(sourceId, 16))
        return false;
    std::vector<IndexedSource> sources;
    if (!inventorySources(installRoot_, backendId, sources)) return false;
    const auto selected = std::find_if(sources.begin(), sources.end(),
        [&](const IndexedSource& source) { return source.id == sourceId; });
    if (selected == sources.end()) return false;
    output = selected->source;
    return true;
}

bool RootOwnedMediaImportInventory::hasTrustedSource(
    const std::string& backendId)
{
    if (!inventoryIdentifier(backendId, 1)) return false;
    std::vector<IndexedSource> sources;
    return inventorySources(installRoot_, backendId, sources) &&
           !sources.empty();
}

bool RootOwnedMediaImportInventory::listTrustedSourceIds(
    const std::string& backendId, std::vector<std::string>& sourceIds)
{
    sourceIds.clear();
    if (!inventoryIdentifier(backendId, 1)) return false;
    std::vector<IndexedSource> sources;
    if (!inventorySources(installRoot_, backendId, sources)) return false;
    for (const auto& source : sources)
        sourceIds.push_back(source.id);
    return true;
}
bool RootOwnedMediaImportInventory::listTrustedSourceSnapshot(
    const std::string& backendId, std::vector<MediaImportSourceLabel>& out,
    bool& partial, const std::string& selectedSourceId,
    LocalMediaImportSource* selectedSource, std::string* diagnostic)
{
    if (diagnostic) diagnostic->clear();
    out.clear();
    partial = true;
    if (selectedSource) *selectedSource = {};
    if (!inventoryIdentifier(backendId, 1)) return false;
    std::vector<IndexedSource> sources;
    if (!inventorySources(installRoot_, backendId, sources, &partial, diagnostic, true)) {
        partial = true;
        return false;
    }
    for (const auto& source : sources) {
        const std::string label = displayLabel(source);
        if (label.empty() || label.size() > 160 ||
            std::any_of(label.begin(), label.end(), [](unsigned char ch) {
                return ch < 0x20 || ch == 0x7f ||
                       ch == '/' || ch == '\\';
            })) {
            out.clear();
            partial = true;
            return false;
        }
        std::string folder;
        if (!presentationFolder(source, sources, folder)) {
            out.clear();
            return false;
        }
        out.push_back({source.id, label, folder, source.recordingPresent});
    }
    // Keep the one selected source from this very scan. Do not rescan the
    // complete tree merely to resolve its already verified opaque ID.
    if (selectedSource && !selectedSourceId.empty()) {
        const auto selected = std::find_if(sources.begin(), sources.end(),
            [&](const IndexedSource& item) { return item.id == selectedSourceId; });
        if (selected != sources.end()) *selectedSource = selected->source;
    }
    return true;
}

bool RootOwnedMediaImportInventory::listTrustedSourceLabels(
    const std::string& backendId, std::vector<MediaImportSourceLabel>& out)
{
    out.clear();
    if (!inventoryIdentifier(backendId, 1)) return false;
    std::vector<IndexedSource> sources;
    if (!inventorySources(installRoot_, backendId, sources)) return false;
    for (const auto& source : sources) {
        const std::string label = displayLabel(source);
        if (label.empty() || label.size() > 160 ||
            std::any_of(label.begin(), label.end(), [](unsigned char ch) {
                return ch < 0x20 || ch == 0x7f || ch == '/' || ch == '\\';
            })) {
            out.clear();
            return false;
        }
        std::string folder;
        if (!presentationFolder(source, sources, folder)) {
            out.clear();
            return false;
        }
        out.push_back({source.id, label, folder, source.recordingPresent});
    }
    return true;
}
} // namespace vdrsuite::mediatools
