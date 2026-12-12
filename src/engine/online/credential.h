#pragma once

#include <string>

namespace pocket {

// A saved guest sign-in. The refresh token is the whole guest identity:
// anyone holding the file can act as the player, so it is never shown,
// logged, or packaged with a build (docs/ONLINE.md, ON4).
struct Credential {
    std::string service_url;  // the service that issued it (ON7)
    std::string player_id;
    std::string display_name;
    std::string refresh_token;
};

// Reads a credential file. Returns false if it is missing, malformed, or
// holds a value that could not have come from the service.
bool read_credential(const std::string& path, Credential* out);

// Writes the file atomically (a temporary sibling, then a rename), creating
// its folder if needed, readable by the owner only where the system
// supports it.
bool write_credential(const std::string& path, const Credential& credential);

// Deletes the file. True if it is gone afterwards.
bool delete_credential(const std::string& path);

}  // namespace pocket
