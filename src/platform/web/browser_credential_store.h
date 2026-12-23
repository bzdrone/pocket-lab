#pragma once

#include "engine/online/credential.h"

namespace pocket {

// Keeps the sign-in in the browser's local storage. Every page at the same
// address can read it, so the game must have its address to itself.
class BrowserCredentialStore final : public CredentialStore {
public:
    bool read(Credential* out) override;
    bool write(const Credential& credential) override;
    bool erase() override;
};

}  // namespace pocket
