#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace pocket {

// Device services for games that opt in to local saves. Names are simple
// filenames relative to the user's save directory, not resource paths.
class SaveData {
public:
    virtual ~SaveData() = default;
    virtual std::string read_text(std::string_view name, size_t max_bytes) const = 0;
    virtual bool write_text(std::string_view name, std::string_view text) = 0;
    virtual std::string get_local_date() const = 0;  // YYYY-MM-DD; empty if unavailable
    virtual std::string get_local_timestamp() const { return {}; }  // RFC 3339, local offset
};

class FileSaveData : public SaveData {
public:
    explicit FileSaveData(std::string directory) : directory_(directory) {}

    std::string read_text(std::string_view name, size_t max_bytes) const override;
    bool write_text(std::string_view name, std::string_view text) override;
    std::string get_local_date() const override;
    std::string get_local_timestamp() const override;

private:
    std::string directory_;
};

}  // namespace pocket
