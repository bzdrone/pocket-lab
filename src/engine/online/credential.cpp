#include "engine/online/credential.h"

#include <cstdio>
#include <filesystem>
#include <string_view>
#include <system_error>

#include "engine/online/game_services.h"

namespace pocket {

namespace {

constexpr std::string_view kHeader = "pocket-lab-credential 1";

bool is_token_text(std::string_view text) {
    if (text.empty() || text.size() > 512) return false;
    for (const char c : text) {
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                        c == '_' || c == '-' || c == '.';
        if (!ok) return false;
    }
    return true;
}

bool is_display_text(std::string_view text) {
    if (text.empty() || text.size() > 64) return false;
    for (const char c : text) {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F) return false;
    }
    return true;
}

bool is_url_text(std::string_view text) {
    if (!is_allowed_service_url(text) || text.size() > 256) return false;
    for (const char c : text) {
        if (static_cast<unsigned char>(c) <= 0x20 || c == 0x7F) return false;
    }
    return text.back() != '/';
}

bool is_valid(const Credential& c) {
    return is_url_text(c.service_url) && is_token_text(c.player_id) &&
           is_display_text(c.display_name) && is_token_text(c.refresh_token);
}

}  // namespace

bool read_credential(const std::string& path, Credential* out) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (!file) return false;
    std::string text;
    char chunk[512];
    size_t got = 0;
    while ((got = std::fread(chunk, 1, sizeof(chunk), file)) > 0) {
        text.append(chunk, got);
        if (text.size() > 4096) break;
    }
    std::fclose(file);
    return decode_credential(text, out);
}

bool decode_credential(std::string_view text, Credential* out) {
    if (text.size() > 4096) return false;
    Credential c;
    bool header = false;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string_view::npos) end = text.size();
        std::string_view line(text.data() + start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.empty() || line.front() == ';') continue;
        if (!header) {
            if (line != kHeader) return false;
            header = true;
            continue;
        }
        const size_t eq = line.find(" = ");
        if (eq == std::string_view::npos) return false;
        const std::string_view key = line.substr(0, eq);
        const std::string value(line.substr(eq + 3));
        if (key == "service") c.service_url = value;
        else if (key == "player_id") c.player_id = value;
        else if (key == "display_name") c.display_name = value;
        else if (key == "refresh_token") c.refresh_token = value;
        else return false;
    }
    if (!header || !is_valid(c)) return false;
    *out = c;
    return true;
}

std::string encode_credential(const Credential& credential) {
    if (!is_valid(credential)) return {};
    return std::string(kHeader) +
           "\n; Pocket Lab guest sign-in. Anyone holding this file can play as this "
           "player: keep it private.\n"
           "service = " + credential.service_url + "\n"
           "player_id = " + credential.player_id + "\n"
           "display_name = " + credential.display_name + "\n"
           "refresh_token = " + credential.refresh_token + "\n";
}

bool write_credential(const std::string& path, const Credential& credential) {
    const std::string text = encode_credential(credential);
    if (text.empty()) return false;
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path target(path);
    if (target.has_parent_path()) fs::create_directories(target.parent_path(), ec);

    const std::string temp = path + ".tmp";
    std::FILE* file = std::fopen(temp.c_str(), "wb");
    if (!file) return false;
    const bool written = std::fwrite(text.data(), 1, text.size(), file) == text.size();
    const bool flushed = std::fflush(file) == 0;
    const bool closed = std::fclose(file) == 0;
    if (!written || !flushed || !closed) {
        fs::remove(temp, ec);
        return false;
    }
    fs::permissions(temp, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace, ec);
    ec.clear();
    fs::rename(temp, target, ec);
    if (ec) {
        fs::remove(temp, ec);
        return false;
    }
    return true;
}

bool delete_credential(const std::string& path) {
    std::error_code ec;
    std::filesystem::remove(path, ec);
    return !std::filesystem::exists(path, ec);
}

}  // namespace pocket
