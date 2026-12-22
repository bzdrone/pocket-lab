#pragma once

#include <array>
#include <string_view>
#include <vector>

#include "engine/input.h"
#include "features/vehicle_combat.h"
#include "game/common.h"

namespace pocket::afterparty {

enum class Phase { Role, Traits, Habit, Versus, Rally, Impact, Result };
struct Profile {
    int role;
    int first;
    int second;
    int habit;
};
inline constexpr const char* names[] = {"LATCH", "ZIP", "KETTLE", "FIZZ", "PURL", "NOON"};
inline constexpr const char* roles[] = {"MAIN VOCAL", "DANCE LEAD", "PRODUCER", "RAPPER", "LEADER", "FRONTMAN"};
inline constexpr const char* traits[] = {"SPORTY", "QUIET", "WISE", "PRANKSTER", "FOODIE", "PERFECTIONIST"};
inline constexpr const char* habits[] = {"PACKS SOUP FOR EVERYONE", "KNITS DURING BREAKS",
                                        "LABELS EVERY CABLE", "REVIEWS TOUR SNACKS", "FREEZES DURING TOASTS",
                                        "ALWAYS ON CLEANUP DUTY"};

std::string_view headline(const Profile& shooter, const Profile& target);

struct TagEntry {
    UnitDestroyed hit;
    std::string_view quip;  // A line from the commentary table, shared by HUD and recap.
    int kites, comets;
};

struct Performer {
    Vec2 feet;
    Vec2 aim;
    real_t distance = 0;
    bool moving = false;
    double recoil = 0;
    WeaponMount mount;

    double reach() const {
        const Weapon& w = mount.get_active_weapon();
        return w.muzzle + w.shell_speed * w.shell_life;
    }
};

struct Foam {
    Vec2 position;
    Vec2 velocity;
    double life;
    int owner;  // one-based event ID
    int team;
    std::string weapon;
};

struct Stage {
    Vec2 road_case{360, 224};
    std::array<Vec2, 3> spawns{{{134, 280}, {95, 149}, {76, 333}}};
    real_t speed = 174;
    int goal = 3;
};

struct Contacts {
    UnitDestroyed tag;
    bool player_missed = false;
};

struct Round {
    std::array<Performer, 6> cast{};
    std::vector<Foam> foam;
    double elapsed = 0;

    void reset(const Stage& stage, int point);
    void move(const Stage& stage, Vec2 input, real_t dt);
    int target(int member, const Stage& stage) const;
    bool fire(int member, Vec2 aim, Events& events, uint64_t tick);
    // First contact ends the rally. A miss has no score or feed entry.
    Contacts advance(const Stage& stage, real_t dt);
};

class Afterparty : public Node2D {
public:
    Afterparty();
    Phase phase() const { return phase_; }
    const Profile& player() const { return profiles_[0]; }
    const Round& round() const { return round_; }
    const std::vector<TagEntry>& history() const { return history_; }
    int points(int team) const { return scores_[team]->score; }

protected:
    void _ready() override;
    void _exit_tree() override;
    bool _set(std::string_view key, const Value& value) override;
    void _physics_process(double delta) override;
    void _draw(Canvas& canvas) override;

private:
    void select(const Input& input);
    void begin_rally();
    void play(const Input& input, double delta);
    void draw_builder(Canvas& canvas) const;
    void draw_arena(Canvas& canvas) const;
    void draw_results(Canvas& canvas) const;
    void record_tag(const UnitDestroyed& hit);
    void browse_history(const Input& input);
    void draw_card(Canvas& canvas, int id, real_t x) const;
    Stage stage_;
    Phase phase_ = Phase::Role;
    std::array<Profile, 6> profiles_{{{-1,-1,-1,-1}, {1,0,3,4}, {0,4,2,0},
                                     {3,3,4,3}, {1,5,1,1}, {5,0,5,5}}};
    int cursor_ = 2;
    double clock_ = 0;
    Round round_;
    static constexpr int burst_frames = 6;
    static constexpr double burst_fps = 18;
    double impact_at_ = 0;
    static constexpr int visible_tags = 2;
    std::vector<TagEntry> history_;
    int history_offset_ = 0;  // Rows back from the winning tag.
    real_t wheel_remainder_ = 0;
    Events* events_;
    Score* scores_[2];
};

}  // namespace pocket::afterparty
