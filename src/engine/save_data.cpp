#include "engine/save_data.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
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

bool get_local_time(std::time_t now, std::tm& date) {
    if (now == static_cast<std::time_t>(-1)) return false;
#ifdef _WIN32
    return localtime_s(&date, &now) == 0;
#else
    return localtime_r(&now, &date) != nullptr;
#endif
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
    std::tm date{};
    if (!get_local_time(std::time(nullptr), date)) return {};
    char text[16];
    return std::strftime(text, sizeof text, "%Y-%m-%d", &date) ? text : std::string{};
}

std::string FileSaveData::get_local_timestamp() const {
    const std::time_t now = std::time(nullptr);
    std::tm date{};
    if (!get_local_time(now, date) || date.tm_year < 120 || date.tm_year > 8099) return {};

    using namespace std::chrono;
    const sys_days day = year(date.tm_year + 1900) / (date.tm_mon + 1) / date.tm_mday;
    const auto local_as_utc = day + hours(date.tm_hour) + minutes(date.tm_min) + seconds(date.tm_sec);
    const auto offset = duration_cast<minutes>(local_as_utc - sys_seconds(seconds(now))).count();
    if (offset < -1439 || offset > 1439) return {};
    char time[24];
    if (!std::strftime(time, sizeof time, "%Y-%m-%dT%H:%M:%S", &date)) return {};
    char zone[8];
    const int magnitude = std::abs(static_cast<int>(offset));
    std::snprintf(zone, sizeof zone, "%c%02d:%02d", offset < 0 ? '-' : '+',
                  magnitude / 60, magnitude % 60);
    return std::string(time) + zone;
}

}  // namespace pocket
