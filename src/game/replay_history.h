#pragma once

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "platform/sdl3/replay_sdl3.h"

namespace pocket {

// Only files with both our generated name and automatic recording header
// belong to the history. A manual replay or trace may live beside them.
inline void trim_replay_history(const std::filesystem::path& folder,
                                size_t count_limit = 20, uintmax_t byte_limit = Sdl3Replay::history_bytes) {
    namespace fs = std::filesystem;
    struct Entry { fs::path path; fs::file_time_type date; uintmax_t bytes; };
    std::vector<Entry> entries;
    std::error_code ec;
    if (fs::is_symlink(folder, ec) || ec) return;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        const auto path = it->path();
        const std::string name = path.filename().string();
        const std::string_view prefix = name.starts_with("session-") ? "session-" : "wheels-up-";
        if (!name.starts_with(prefix) || !fs::is_regular_file(it->symlink_status(ec))) continue;
        const auto dot = name.find_first_not_of("0123456789", prefix.size());
        if (dot == prefix.size() || dot == std::string::npos) continue;
        const auto suffix = name.substr(dot);
        if (suffix != ".replay" && suffix != ".part") continue;
        if (!Sdl3Replay::managed_file(path.string())) continue;
        const auto date = it->last_write_time(ec);
        if (ec) return;
        if (suffix == ".part") {
            if (fs::file_time_type::clock::now() - date > std::chrono::hours(24))
                fs::remove(path, ec);
            continue;
        }
        const auto bytes = it->file_size(ec);
        if (ec) return;
        entries.push_back({path, date, bytes});
    }
    if (ec) return;
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        return a.date == b.date ? a.path > b.path : a.date > b.date;
    });
    for (const auto& entry : entries) {
        if (count_limit && entry.bytes <= byte_limit) {
            --count_limit;
            byte_limit -= entry.bytes;
        } else {
            count_limit = 0;
            if (!fs::remove(entry.path, ec) && ec)
                std::fprintf(stderr, "replay cleanup failed: %s\n", ec.message().c_str());
        }
    }
}

}  // namespace pocket
