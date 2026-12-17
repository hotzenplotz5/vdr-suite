#pragma once

#include <filesystem>
#include <set>
#include <string>

// Positive local filesystem evidence only. The caller must establish that
// the provider is on this host. Compare exact, previously committed native
// recording paths; never interpret a smaller count as deletion or scan proof.
inline bool recordingInventoryMissingExistingLocalPath(
    const std::set<std::string>& previous,
    const std::set<std::string>& current,
    const std::filesystem::path& videoRoot)
{
    namespace fs = std::filesystem;
    for (const auto& id : previous) {
        if (current.count(id)) continue;
        const fs::path path(id);
        if (!path.is_absolute() || path.extension() != ".rec" ||
            path != path.lexically_normal())
            continue;
        if (!videoRoot.empty()) {
            if (!videoRoot.is_absolute()) continue;
            const auto relative = path.lexically_relative(videoRoot.lexically_normal());
            if (relative.empty() || relative == "." || relative.is_absolute() ||
                *relative.begin() == "..")
                continue;
        }
        // Only a positively existing directory contradicts the native list.
        // Deleted or renamed .rec directories do not defer the refresh.
        std::error_code error;
        if (fs::is_directory(path, error) && !error) return true;
    }
    return false;
}
