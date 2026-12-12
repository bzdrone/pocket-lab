#include "features/leaderboard.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <limits>
#include <sstream>

#include "engine/canvas.h"
#include "engine/save_data.h"

namespace pocket {
namespace {

constexpr std::string_view kHeader = "pocket-lab-leaderboard 1";
constexpr std::string_view kUnknownDate = "0000-00-00";
constexpr size_t kMaxBytes = 1024 * 1024;

template <typename Integer>
bool parse_integer(std::string_view text, Integer& value) {
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    return result.ec == std::errc{} && result.ptr == end;
}

bool is_calendar_date(std::string_view text) {
    if (text.size() != 10 || text[4] != '-' || text[7] != '-' ||
        text.find_first_not_of("0123456789-") != std::string_view::npos) return false;
    unsigned year = 0, month = 0, day = 0;
    return parse_integer(text.substr(0, 4), year) && year > 0 &&
           parse_integer(text.substr(5, 2), month) && parse_integer(text.substr(8), day) &&
           std::chrono::year_month_day(std::chrono::year(year), std::chrono::month(month),
                                       std::chrono::day(day)).ok();
}

bool add_count(uint64_t& total, uint64_t count) {
    if (count > std::numeric_limits<uint64_t>::max() - total) return false;
    total += count;
    return true;
}

uint64_t count_better(const std::map<int64_t, uint64_t>& scores, ScoreOrder order, int64_t score) {
    auto first = scores.begin();
    auto end = scores.lower_bound(score);
    if (order == ScoreOrder::HigherIsBetter) {
        first = scores.upper_bound(score);
        end = scores.end();
    }
    uint64_t count = 0;
    for (; first != end; ++first) count += first->second;
    return count;
}

}  // namespace

LeaderboardStore::LeaderboardStore(std::string_view key, ScoreOrder order, size_t limit)
    : key_(key), order_(order), limit_(limit) {}

bool LeaderboardStore::is_better(int64_t a, int64_t b) const {
    return order_ == ScoreOrder::HigherIsBetter ? a > b : a < b;
}

Placement LeaderboardStore::submit(int64_t score, SaveData* saves) {
    if (!loaded_) {
        loaded_ = true;
        if (saves) load(saves->read_text(key_, kMaxBytes));
    }
    if (submissions_ == std::numeric_limits<uint64_t>::max()) return {{}, 0, RecordSave::Failed};
    std::string date = saves ? saves->get_local_date() : std::string{};
    if (!is_calendar_date(date)) date = kUnknownDate;
    const RunLabel run{date, ++days_[date]};
    const uint64_t better = count_better(scores_, order_, score);
    const uint64_t rank = better + ++scores_[score];
    ++submissions_;
    if (rank <= limit_) {
        rows_.insert(rows_.begin() + static_cast<size_t>(rank - 1), {score, run});
        if (rows_.size() > limit_) rows_.pop_back();
    }
    if (!saves) return {run, rank, RecordSave::InMemory};
    const std::string text = serialize();
    const bool saved = text.size() <= kMaxBytes && saves->write_text(key_, text);
    return {run, rank, saved ? RecordSave::Saved : RecordSave::Failed};
}

bool LeaderboardStore::load(std::string_view text) {
    if (text.empty() || text.size() > kMaxBytes || text.back() != '\n') return false;
    std::istringstream in{std::string(text)};
    std::string line;
    if (!std::getline(in, line) || line != kHeader) return false;
    decltype(days_) days;
    decltype(scores_) scores;
    decltype(rows_) rows;
    uint64_t day_total = 0, score_total = 0;
    while (std::getline(in, line) && line != "end") {
        std::istringstream fields(line);
        std::string tag, first, second, third, extra;
        if (!(fields >> tag >> first >> second)) return false;
        uint64_t count = 0;
        int64_t score = 0;
        if (tag == "day") {
            if ((!is_calendar_date(first) && first != kUnknownDate) ||
                !parse_integer(second, count) || count == 0 || !add_count(day_total, count) ||
                !days.emplace(first, count).second) return false;
        } else if (tag == "score") {
            if (!parse_integer(first, score) || !parse_integer(second, count) || count == 0 ||
                !add_count(score_total, count) || !scores.emplace(score, count).second) return false;
        } else if (tag == "row") {
            if (rows.size() == limit_ || !(fields >> third) || !parse_integer(first, score) ||
                !parse_integer(third, count) || count == 0) return false;
            rows.push_back({score, {second, count}});
        } else {
            return false;
        }
        if (fields >> extra) return false;
    }
    if (line != "end" || std::getline(in, line) || day_total != score_total ||
        rows.size() != std::min<uint64_t>(score_total, limit_)) return false;

    uint64_t tied = 0;
    for (size_t i = 0; i < rows.size(); ++i) {
        const LeaderboardRow& row = rows[i];
        const auto day = days.find(row.run.date);
        const auto score = scores.find(row.score);
        tied = i > 0 && row.score == rows[i - 1].score ? tied + 1 : 1;
        if (day == days.end() || row.run.index > day->second || score == scores.end() ||
            tied > score->second || count_better(scores, order_, row.score) + tied != i + 1) return false;
        for (size_t j = 0; j < i; ++j) {
            if (rows[j].run == row.run) return false;
        }
    }
    submissions_ = score_total;
    days_.swap(days);
    scores_.swap(scores);
    rows_.swap(rows);
    return true;
}

std::string LeaderboardStore::serialize() const {
    std::string text(kHeader);
    text += '\n';
    for (const auto& [date, count] : days_) {
        text += "day " + date + " " + std::to_string(count) + '\n';
    }
    for (const auto& [score, count] : scores_) {
        text += "score " + std::to_string(score) + " " + std::to_string(count) + '\n';
    }
    for (const auto& row : rows_) {
        text += "row " + std::to_string(row.score) + " " + row.run.date + " " +
                std::to_string(row.run.index) + '\n';
    }
    return text + "end\n";
}

std::string format_run_label(const RunLabel& run) {
    const std::string index = " #" + std::to_string(run.index);
    if (!is_calendar_date(run.date) || run.date.substr(0, 4) < "2020") return "RUN" + index;
    constexpr const char* months[] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                      "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
    unsigned month = 0, day = 0;
    parse_integer(std::string_view(run.date).substr(5, 2), month);
    parse_integer(std::string_view(run.date).substr(8), day);
    return std::to_string(day) + " " + months[month - 1] + index;
}

void draw_leaderboard_rows(Canvas& canvas, Vec2 pos, real_t width,
                           const std::vector<LeaderboardRow>& rows, const RunLabel& highlight,
                           std::string (*format_score)(int64_t)) {
    constexpr Color normal{241, 236, 223, 255};
    constexpr Color accent{120, 235, 255, 255};
    for (size_t i = 0; i < rows.size(); ++i) {
        const real_t y = pos.y + static_cast<real_t>(i) * 24.0f;
        const bool current = rows[i].run == highlight;
        if (current) canvas.fill_rect({pos.x, y}, {width, 22}, Color{38, 67, 82, 255});
        const Color color = current ? accent : normal;
        canvas.draw_text({pos.x + 12, y + 3}, std::to_string(i + 1), color, 2);
        const std::string label = format_run_label(rows[i].run);
        canvas.draw_text({pos.x + 64, y + 3}, label, color, label.size() > 16 ? 1 : 2);
        const std::string score = format_score(rows[i].score);
        const int scale = score.size() > 10 ? 1 : 2;
        const real_t score_w = static_cast<real_t>(score.size() * 8 * scale);
        canvas.draw_text({pos.x + width - 12 - score_w, y + 3}, score, color, scale);
    }
}

}  // namespace pocket
