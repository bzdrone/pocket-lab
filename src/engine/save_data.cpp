#include "engine/save_data.h"

#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <system_error>

namespace pocket {
namespace {

bool is_save_name(std::string_view name) {
    return !name.empty() && name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") ==
                                std::string_view::npos;
}

}  // namespace

std::string FileSaveData::read_text(std::string_view name, size_t max_bytes) const {
    if (!is_save_name(name)) return {};
    std::ifstream in(std::filesystem::path(directory_) / name, std::ios::binary);
    std::string text;
    char chunk[4096];
    while (in) {
        in.read(chunk, sizeof chunk);
        const auto count = static_cast<size_t>(in.gcount());
        if (count > max_bytes - text.size()) return {};
        text.append(chunk, count);
    }
    return !in.bad() && in.eof() ? text : std::string{};
}

bool FileSaveData::write_text(std::string_view name, std::string_view text) {
    if (!is_save_name(name)) return false;
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path directory(directory_);
    fs::create_directories(directory, ec);
    if (ec) return false;
    const fs::path target = directory / name;
    fs::path temp = target;
    temp += ".tmp";
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.close();
    if (out) {
        // Commit in one rename; never unlink the previous good save first.
        fs::rename(temp, target, ec);
        if (!ec) return true;
    }
    fs::remove(temp, ec);
    return false;
}

std::string FileSaveData::get_local_date() const {
    const std::time_t now = std::time(nullptr);
    if (now == static_cast<std::time_t>(-1)) return {};
    std::tm date{};
#ifdef _WIN32
    if (localtime_s(&date, &now) != 0) return {};
#else
    if (!localtime_r(&now, &date)) return {};
#endif
    char text[16];
    return std::strftime(text, sizeof text, "%Y-%m-%d", &date) ? text : std::string{};
}

}  // namespace pocket
