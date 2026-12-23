#pragma once

#include <string>
#include <string_view>
#include <utility>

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

// The credential as text, or "" if it holds a value that could not have come
// from the service; and back, false if the text is malformed.
std::string encode_credential(const Credential& credential);
bool decode_credential(std::string_view text, Credential* out);

// Where an installation keeps its sign-in.
class CredentialStore {
public:
    virtual ~CredentialStore() = default;
    virtual bool read(Credential* out) = 0;
    virtual bool write(const Credential& credential) = 0;
    virtual bool erase() = 0;  // true if it is gone afterwards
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

class FileCredentialStore final : public CredentialStore {
public:
    explicit FileCredentialStore(std::string path) : path_(std::move(path)) {}
    bool read(Credential* out) override { return read_credential(path_, out); }
    bool write(const Credential& credential) override { return write_credential(path_, credential); }
    bool erase() override { return delete_credential(path_); }

private:
    std::string path_;
};

}  // namespace pocket
