#include "LocalMediaImportSourceAdmin.h"
#include <cassert>
#include <iostream>
#include <string>
#include <vector>

// Read-only contract fixture. No /etc, Agent, VDR or recording mutations.
int main() {
    using namespace vdrsuite::mediatools::local_source_admin;
    assert(revision("") == "cbf29ce484222325");
    assert(rootSyntax("/data/tv"));
    assert(!rootSyntax("/data/tv/../other"));
    assert(!rootSyntax("/root/secrets"));

    namespace paths = vdrsuite::mediatools::paths;
    if (::geteuid() != 0) {
        char tmp[] = "/tmp/vdr-suite-paths-XXXXXX";
        assert(::mkdtemp(tmp));
        const std::string root(tmp);
        std::filesystem::create_directory_symlink(root, root + "/alias");
        const auto report = paths::encode("rev", "default", {root, root + "/alias"});
        assert(report.find(root) == std::string::npos);
        paths::publish(report, tmp);
        const auto seen = paths::read("default", "rev", 2, tmp);
        assert(seen.uid == ::geteuid() && seen.roots.size() == 2);
        assert(seen.roots[0].write && seen.roots[0].read && seen.roots[0].traverse);
        assert(!seen.roots[1].available);
        assert(paths::read("remote", "rev", 2, tmp).roots.empty());
        assert(paths::read("default", "old", 2, tmp).roots.empty());
        assert(paths::read("default", "rev", 1, tmp).roots.empty());
        paths::publish(report + "junk", tmp);
        assert(paths::read("default", "rev", 2, tmp).roots.empty());
        paths::publish(report, tmp);
        const timespec expired[2] = {{1, 0}, {1, 0}};
        assert(::utimensat(AT_FDCWD, (root + "/" + paths::Report).c_str(), expired, 0) == 0);
        assert(paths::read("default", "rev", 2, tmp).roots.empty());
        std::filesystem::remove_all(root);
    }

    Snapshot first;
    first.backend = "default";
    first.videoRoot = "/data/tv";
    first.revision = revision("");
    auto pending = render(first, true);
    assert(pending.statusCode == 200);
    assert(pending.body.find("\"sources\":[]") != std::string::npos);
    assert(pending.body.find("\"videoRoot\":\"/data/tv\"") != std::string::npos);
    assert(pending.body.find("\"initialSetup\":true") != std::string::npos);

    Snapshot existing = first;
    existing.sources.push_back({"/data/import", "Import"});
    const auto saved = render(existing);
    assert(saved.body.find("\"initialSetup\":false") != std::string::npos);
    assert(saved.body.find("\"path\":\"/data/import\"") != std::string::npos);

    std::string backend, expected;
    std::vector<Source> sources;
    const std::string body =
        R"({"backendId":"default","revision":"cbf29ce484222325","entries":"%2Ftmp%09Test"})";
    assert(parseBody(body, backend, expected, sources));
    assert(backend == "default");
    assert(expected == revision(""));
    assert(sources.size() == 1 && sources[0].name == "Test");
    assert(!sources[0].cleanupRequested);
    assert(parseBody(
        R"({"backendId":"default","revision":"cbf29ce484222325","entries":"%2Ftmp%09Test%09cleanup"})",
        backend, expected, sources));
    assert(sources[0].cleanupRequested && sources[0].name == "Test");
    existing.sources = sources;
    assert(render(existing).body.find("\"cleanupRequested\":true") != std::string::npos);
    assert(!parseBody(
        R"({"backendId":"default","revision":"cbf29ce484222325","entries":"%2Ftmp%09Test%09unknown"})",
        backend, expected, sources));
    assert(!parseBody(
        R"({"backendId":"default","revision":"cbf29ce484222325","entries":"%2Froot%09No"})",
        backend, expected, sources));

    // First setup without SuiteBridge VPATH: the administrator can declare
    // the real local recording target once; normal source edits cannot.
    std::string requestedRoot;
    const std::string manual =
        R"({"backendId":"default","revision":"cbf29ce484222325","entries":"%2Ftmp%09Filme","videoRoot":"%2Fdata%2Ftv"})";
    assert(parseBody(manual, backend, expected, sources, &requestedRoot));
    assert(requestedRoot == "/data/tv");
    assert(sources.size() == 1 && sources.front().path == "/tmp");
    assert(!parseBody(manual, backend, expected, sources,
                      nullptr));
    const std::string escape =
        R"({"backendId":"default","revision":"cbf29ce484222325","entries":"%2Fdata%2Fvideo%09Import","videoRoot":"%2Fdata%2F..%2Fetc"})";
    assert(!parseBody(escape, backend, expected, sources, &requestedRoot));
    assert(localPayloadState("not-a-local-backend") == std::string("unknown"));

    std::cout << "MEDIA_IMPORT_SOURCE_BOOTSTRAP=PASS\n";
}
