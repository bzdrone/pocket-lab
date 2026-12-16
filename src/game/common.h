#pragma once

// Node types shared by the scenes. Each is registered by name for scene
// files in register_game_types().

#include <string>
#include <vector>

#include "engine/canvas.h"
#include "engine/physics/area_2d.h"
#include "engine/physics/collision_object_2d.h"
#include "engine/physics/collision_shape_2d.h"
#include "engine/signal.h"
#include "engine/state_buffer.h"

namespace pocket {

class SceneTree;

// Collision layers (bit values; scene files write the numbers):
// 1 world, 2 player, 4 enemy, 8 pickup. Teams 0 and 1 use the player and
// enemy bits (see team_layer); the side scene still uses them directly.
constexpr uint32_t kLayerWorld = 1u << 0;
constexpr uint32_t kLayerPlayer = 1u << 1;
constexpr uint32_t kLayerEnemy = 1u << 2;
constexpr uint32_t kLayerPickup = 1u << 3;

// Teams: every player, and every body a player controls, has a team
// (0 to kMaxTeams - 1). A team's bodies are on its own collision layer,
// so damage, targeting and blocking follow from the team.
constexpr int kMaxTeams = 4;
// Team 0: 2, team 1: 4 (the old player and enemy bits), team 2: 16,
// team 3: 32 (8 is pickups).
uint32_t team_layer(int team);
// Every team's layer except `team`'s.
uint32_t opponent_layers(int team);

// A scene's root. Properties: gravity (applied to the physics space when
// the scene enters the tree; otherwise Godot's default stays).
class Level : public Node {
public:
    Level() : Node("Level") {}

protected:
    void _enter_tree() override;
    bool _set(std::string_view key, const Value& value) override;

private:
    bool has_gravity_ = false;
    Vec2 gravity_{};
};

// The scene's game rules are separate feature nodes, so a scene has the
// features it contains: Match (playing, won or lost), Score, Lives and
// PlayerHealth. Each joins its own group and is found with the find_
// functions below; a scene without one simply lacks that feature. A game
// adds its own status (Town Sweep's waves) through HudStatus.

// Whether the game is still on, how it ended, and the banner across the
// screen. Once won or lost, the action stops (players, enemies and waves
// check match_playing()), and after a moment R, Enter or a tap starts the
// scene again. Properties: win_text, lose_text, music, music_gain,
// win_music, win_music_gain.
class Match : public Node {
public:
    enum class Phase { Playing, Won, Lost };

    Match() : Node("Match") { add_to_group("match"); }

    Phase phase = Phase::Playing;
    bool auto_reload = true;
    bool is_playing() const { return phase == Phase::Playing; }
    void win() { end(Phase::Won); }
    void lose() { end(Phase::Lost); }
    void reset();
    void step_client(double delta) { _physics_process(delta); }

    // A large message across the screen for `seconds` (negative: until
    // the scene restarts).
    void announce(std::string text, double seconds);
    const std::string& banner() const { return banner_; }

protected:
    void _ready() override;
    void _exit_tree() override;
    void _physics_process(double delta) override;
    bool _set(std::string_view key, const Value& value) override;
    void _save_state(StateBuffer& out) const override;
    void _load_state(StateBuffer& in) override;

private:
    void end(Phase result);

    std::string win_text_ = "YOU WIN";
    std::string lose_text_ = "GAME OVER";
    std::string music_;
    real_t music_gain_ = 0.35f;
    std::string win_music_;
    real_t win_music_gain_ = 0.55f;
    std::string banner_;
    double banner_time_ = 0;
    double ended_time_ = 0;
    bool pointer_was_down_ = true;
};

// The scene's score, for one team: points for every unit that team
// destroys (from Events), plus anything added directly (pickups).
// Properties: team (default 0).
class Score : public Node {
public:
    Score() : Node("Score") { add_to_group("score"); }

    int score = 0;
    int team = 0;
    void add(int points) { score += points; }

protected:
    void _ready() override;
    void _exit_tree() override;
    bool _set(std::string_view key, const Value& value) override;
    void _save_state(StateBuffer& out) const override { out.put(score); }
    void _load_state(StateBuffer& in) override { in.get(score); }

private:
    int connection_ = 0;
};

// A destroyed unit, as reported to listeners: for scoring, kill feeds and
// statistics. Attacker id 0 means unknown.
struct UnitDestroyed {
    std::string victim;  // the victim's player name (or body name)
    int victim_id = 0;
    int victim_team = 0;
    int points = 0;      // what destroying it is worth
    int attacker_id = 0;
    int attacker_team = -1;
    std::string cause;      // "shell", "ram", ...
    std::string weapon_id;  // weapon that fired the shot, if any
    Vec2 position{};
};

struct FiredShot {
    int owner;
    uint64_t tick;
    Vec2 at, velocity;
    double life;
    int team;
    bool bright;
};

// The scene's game events. Put one in each scene that has combat;
// features emit and listen through find_events(). Listeners disconnect in
// their _exit_tree.
class Events : public Node {
public:
    Events() : Node("Events") { add_to_group("events"); }

    Signal<const FiredShot&> fired;
    Signal<const UnitDestroyed&> unit_destroyed;
};

// The player's lives. Losing the last one loses the match (if the scene
// has one). Properties: lives.
class Lives : public Node {
public:
    Lives() : Node("Lives") { add_to_group("lives"); }

    int lives = 3;

    // Takes a life, unless the match is already over.
    void lose_life();

protected:
    bool _set(std::string_view key, const Value& value) override;
    void _save_state(StateBuffer& out) const override { out.put(lives); }
    void _load_state(StateBuffer& in) override { in.get(lives); }
};

// The player's health, kept up to date by the player for the HUD's bar.
// No properties: the player sets max_health.
class PlayerHealth : public Node {
public:
    PlayerHealth() : Node("PlayerHealth") { add_to_group("player_health"); }

    int health = 0;
    int max_health = 0;

protected:
    void _save_state(StateBuffer& out) const override {
        out.put(health);
        out.put(max_health);
    }
    void _load_state(StateBuffer& in) override {
        in.get(health);
        in.get(max_health);
    }
};

// The scene's feature nodes, or nullptr where the scene has none.
Events* find_events(SceneTree* tree);
Match* find_match(SceneTree* tree);
Score* find_score(SceneTree* tree);
Lives* find_lives(SceneTree* tree);
PlayerHealth* find_player_health(SceneTree* tree);

// A line of status a game shows on the HUD and in the headless summary,
// such as Town Sweep's "WAVE 2/4". The HUD draws every HudStatus in the
// scene; the domain does not know what they count. Joins "hud_status".
class HudStatus : public Node {
public:
    explicit HudStatus(std::string name) : Node(std::move(name)) { add_to_group("hud_status"); }

    // For the HUD, e.g. "WAVE 2/4"; empty shows nothing.
    virtual std::string hud_text() const = 0;
    // For the headless summary, e.g. "wave 2/4"; empty prints nothing.
    virtual std::string summary_text() const = 0;
};

// The scene's HudStatus nodes, in tree order.
std::vector<const HudStatus*> find_hud_status(SceneTree* tree);

// True unless the scene has a Match that has ended.
bool match_playing(SceneTree* tree);

// Adds to the scene's score, if it keeps one.
void add_score(SceneTree* tree, int points);

// A solid (or one-way) rectangle that draws itself; it makes its own
// collision shape to match. Properties: size, color, one_way.
class Block : public StaticBody2D {
public:
    Block();

protected:
    void _ready() override;
    void _draw(Canvas& canvas) override;
    bool _set(std::string_view key, const Value& value) override;

private:
    CollisionShape2D* shape_;
    Node* sprite_ = nullptr;
    Vec2 size_{32, 32};
    Color color_{120, 120, 120, 255};
    bool one_way_ = false;
};

// A collectable: adds `value` to the score when a player touches it,
// then frees itself. Makes its own circle shape. Properties: value,
// wins_match (default false).
class Pickup : public Area2D {
public:
    Pickup();

    Signal<int> collected;

protected:
    void _ready() override;
    void _process(double delta) override;
    void _draw(Canvas& canvas) override;
    bool _set(std::string_view key, const Value& value) override;
    void _save_state(StateBuffer& out) const override {
        Area2D::_save_state(out);
        out.put(collected_);
    }
    void _load_state(StateBuffer& in) override {
        Area2D::_load_state(in);
        in.get(collected_);
    }

private:
    int value_ = 10;
    bool wins_match_ = false;
    bool collected_ = false;  // in a predicted tick; removal waits for agreement
    double time_ = 0;
};

// Touch the top third of the screen to jump; hold the left or right half
// below it to move. Put it before the player in the tree, so the actions
// are set before the player reads them in the same tick, and under a
// CanvasLayer so its zones draw in screen space.
class TouchControls : public Node {
public:
    TouchControls() : Node("TouchControls") {}

protected:
    void _physics_process(double delta) override;
    void _draw(Canvas& canvas) override;

private:
    bool left_ = false;
    bool right_ = false;
    bool jump_ = false;
};

// Score, lives, health, waves, the banner and a key hint, from whichever
// feature nodes the scene has. Put it under a CanvasLayer. Properties: hint, hint_action.
class Hud : public Node {
public:
    Hud() : Node("Hud") {}

protected:
    void _draw(Canvas& canvas) override;
    bool _set(std::string_view key, const Value& value) override;

private:
    std::string hint_;
    std::string hint_action_;
};

// Non-empty local service URL when signed into a local test service or
// launched with a local --service-url override; empty for real services.
std::string active_local_service_url(const SceneTree* tree);
// Draws a subtle bottom-left badge when connected to a local game service;
// draws nothing otherwise.
void draw_local_service_badge(Canvas& canvas, const SceneTree* tree);

// F1 toggles the collision-shape view in every scene.
class DebugToggles : public Node {
public:
    DebugToggles() : Node("DebugToggles") { process_mode = ProcessMode::Always; }

protected:
    void _physics_process(double delta) override;
};

}  // namespace pocket
