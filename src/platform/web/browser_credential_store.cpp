#include "platform/web/browser_credential_store.h"

#include <cstdlib>
#include <string>

#include <emscripten.h>

EM_JS_DEPS(pocket_storage, "$UTF8ToString,$stringToNewUTF8");

// Null if there is none, or the browser keeps no storage for this page.
EM_JS(char*, read_storage, (const char* key), {
    try {
        const text = localStorage.getItem(UTF8ToString(key));
        return text === null ? 0 : stringToNewUTF8(text);
    } catch { return 0; }
})

EM_JS(bool, write_storage, (const char* key, const char* text), {
    try {
        localStorage.setItem(UTF8ToString(key), UTF8ToString(text));
        return true;
    } catch { return false; }
})

EM_JS(bool, erase_storage, (const char* key), {
    try {
        localStorage.removeItem(UTF8ToString(key));
        return true;
    } catch { return false; }
})

namespace pocket {
namespace {

constexpr char kKey[] = "pocket-lab-credential";

}  // namespace

bool BrowserCredentialStore::read(Credential* out) {
    char* text = read_storage(kKey);
    if (!text) return false;
    const bool ok = decode_credential(text, out);
    std::free(text);
    return ok;
}

bool BrowserCredentialStore::write(const Credential& credential) {
    const std::string text = encode_credential(credential);
    return !text.empty() && write_storage(kKey, text.c_str());
}

bool BrowserCredentialStore::erase() { return erase_storage(kKey); }

}  // namespace pocket
