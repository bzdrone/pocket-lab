#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "engine/math.h"

namespace pocket {

class Canvas;
class SaveData;

enum class ScoreOrder { HigherIsBetter, LowerIsBetter };

struct RunLabel {
    std::string date;
    uint64_t index = 0;
    bool operator==(const RunLabel&) const = default;
};

struct LeaderboardRow {
    int64_t score = 0;
    RunLabel run;
};

enum class RecordSave { InMemory, Saved, Failed };

struct Placement {
    RunLabel run;
    uint64_t rank = 0;  // 1-based among all submissions, including non-retained runs
    RecordSave save = RecordSave::InMemory;
};

// One board per game/mode. Keep display identities only for the top rows;
// score frequencies give exact ranks even after earlier rows are evicted.
class LeaderboardStore {
public:
    LeaderboardStore(std::string_view key, ScoreOrder order, size_t limit);

    Placement submit(int64_t score, SaveData* saves);
    const std::vector<LeaderboardRow>& get_rows() const { return rows_; }

private:
    bool is_better(int64_t a, int64_t b) const;
    bool load(std::string_view text);
    std::string serialize() const;

    std::string key_;
    ScoreOrder order_;
    size_t limit_;
    bool loaded_ = false;
    uint64_t submissions_ = 0;
    std::map<std::string, uint64_t> days_;
    std::map<int64_t, uint64_t> scores_;
    std::vector<LeaderboardRow> rows_;
};

std::string format_run_label(const RunLabel& run);
void draw_leaderboard_rows(Canvas& canvas, Vec2 pos, real_t width,
                           const std::vector<LeaderboardRow>& rows, const RunLabel& highlight,
                           std::string (*format_score)(int64_t));

}  // namespace pocket
