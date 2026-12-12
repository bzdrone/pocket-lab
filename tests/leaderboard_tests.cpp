#include <cstdio>
#include <filesystem>
#include <limits>

#include "engine/save_data.h"
#include "features/leaderboard.h"

using namespace pocket;

namespace {
int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; \
} } while (0)

class TestSaves : public FileSaveData {
public:
    using FileSaveData::FileSaveData;
    std::string get_local_date() const override { return date; }
    std::string date = "2026-12-10";
};

void test_rank_and_reload(TestSaves& saves) {
    constexpr auto higher = ScoreOrder::HigherIsBetter;
    LeaderboardStore board("time_to_spare", higher, 10);
    for (int i = 0; i < 12; ++i) {
        const Placement placed = board.submit(200 - i, &saves);
        CHECK(placed.rank == static_cast<uint64_t>(i + 1));
        CHECK(placed.run.index == placed.rank && placed.save == RecordSave::Saved);
    }
    CHECK(board.get_rows().size() == 10);
    CHECK(board.get_rows().front().score == 200);
    CHECK(board.get_rows().back().score == 191);

    LeaderboardStore reload("time_to_spare", higher, 10);
    const Placement below = reload.submit(187, &saves);
    CHECK(below.rank == 13 && below.run.index == 13 && below.save == RecordSave::Saved);
    const Placement tied = reload.submit(191, &saves);
    CHECK(tied.rank == 11 && tied.run.index == 14);
    CHECK(reload.get_rows().back().run.index == 10);

    saves.date = "1970-01-01";
    const Placement best = reload.submit(std::numeric_limits<int64_t>::max(), &saves);
    CHECK(best.rank == 1 && format_run_label(best.run) == "RUN #1");
    CHECK(reload.get_rows().front().run == best.run);
    CHECK(format_run_label(reload.get_rows()[1].run) == "10 DEC #1");
    CHECK(reload.submit(0, &saves).run.index == 2);
    saves.date = "2026-12-10";  // clock corrects, and that day's count resumes
    CHECK(reload.submit(0, &saves).run.index == 15);

    LeaderboardStore lower("time_trial", ScoreOrder::LowerIsBetter, 2);
    CHECK(lower.submit(80, &saves).rank == 1);
    CHECK(lower.submit(-12, &saves).rank == 1);
    CHECK(lower.submit(-12, &saves).rank == 2);
    CHECK(lower.get_rows().front().run.index == 2);
    CHECK(lower.get_rows().back().run.index == 3);
    LeaderboardStore lower_reload("time_trial", ScoreOrder::LowerIsBetter, 2);
    CHECK(lower_reload.submit(-12, &saves).rank == 3);
    CHECK(lower_reload.submit(81, &saves).rank == 5);
}

void test_recovery(TestSaves& saves, const std::filesystem::path& directory) {
    const std::string_view bad[] = {
        "", "pocket-lab-leaderboard 2\nend\n", "pocket-lab-leaderboard 1\nday 2026-12-10 2\n",
        "pocket-lab-leaderboard 1\nday 2026-12-10 2\nscore 30 1\nrow 30 2026-12-10 1\nend\n",
        "pocket-lab-leaderboard 1\nday 2026-02-29 1\nscore 30 1\nrow 30 2026-02-29 1\nend\n",
        "pocket-lab-leaderboard 1\nday 2026-12-10 2\nscore 20 1\nscore 30 1\nrow 20 2026-12-10 1\nend\n",
    };
    for (const auto text : bad) {
        CHECK(saves.write_text("recover", text));
        LeaderboardStore recovery("recover", ScoreOrder::HigherIsBetter, 1);
        const Placement placed = recovery.submit(9, &saves);
        CHECK(placed.rank == 1 && placed.run.index == 1 && placed.save == RecordSave::Saved);
    }
    CHECK(saves.read_text("recover", 4).empty());
    CHECK(!saves.write_text("../other", "unsafe name"));

    const std::string previous = saves.read_text("recover", 4096);
    const auto sibling = directory / "recover.tmp";
    CHECK(std::filesystem::create_directory(sibling));
    CHECK(!saves.write_text("recover", "can't open temporary file"));
    CHECK(saves.read_text("recover", 4096) == previous);
    LeaderboardStore unavailable("recover", ScoreOrder::HigherIsBetter, 1);
    CHECK(unavailable.submit(20, &saves).save == RecordSave::Failed);
    CHECK(saves.read_text("recover", 4096) == previous);
    CHECK(std::filesystem::remove(sibling));

    LeaderboardStore memory("recover", ScoreOrder::HigherIsBetter, 1);
    const auto placed = memory.submit(99, nullptr);
    CHECK(placed.rank == 1 && placed.save == RecordSave::InMemory);
    CHECK(format_run_label(placed.run) == "RUN #1");
    CHECK(memory.submit(99, nullptr).rank == 2);
    CHECK(saves.read_text("recover", 4096) == previous);
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::filesystem::path directory(argv[1]);
    std::error_code error;
    if (!std::filesystem::create_directory(directory, error)) {
        std::printf("Test directory already exists or could not be created: %s\n", argv[1]);
        return 2;
    }
    TestSaves saves(argv[1]);
    test_rank_and_reload(saves);
    test_recovery(saves, directory);
    for (const char* name : {"time_to_spare", "time_trial", "recover", "recover.tmp"}) {
        std::filesystem::remove(directory / name, error);
        CHECK(!error);
    }
    CHECK(std::filesystem::remove(directory, error) && !error);
    return failures ? 1 : 0;
}
