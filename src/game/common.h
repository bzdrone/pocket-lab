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

namespace pocket {

class SceneTree;

// Collision layers (bit values; scene files write the numbers):
// 1 world, 2 player, 4 enemy, 8 pickup.
constexpr uint32_t kLayerWorld = 1u << 0;
constexpr uint32_t kLayerPlayer = 1u << 1;
constexpr uint32_t kLayerEnemy = 1u << 2;
constexpr uint32_t kLayerPickup = 1u << 3;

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
// functions below; a scene without one simply lacks that feature. Waves
// (further down) is another.

// Whether the game is still on, how it ended, and the banner across the
// screen. Once won or lost, the action stops (players, enemies and waves
// check match_playing()), and after a moment R, Enter or a tap starts the
// scene again. Properties: win_text, lose_text.
class Match : public Node {
public:
    enum class Phase { Playing, Won, Lost };

    Match() : Node("Match") { add_to_group("match"); }

    Phase phase = Phase::Playing;
    bool is_playing() const { return phase == Phase::Playing; }
    void win() { end(Phase::Won); }
    void lose() { end(Phase::Lost); }

    // A large message across the screen for `seconds` (negative: until
    // the scene restarts).
    void announce(std::string text, double seconds);
    const std::string& banner() const { return banner_; }

protected:
    void _physics_process(double delta) override;
    bool _set(std::string_view key, const Value& value) override;

private:
    void end(Phase result);

    std::string win_text_ = "YOU WIN";
    std::string lose_text_ = "GAME OVER";
    std::string banner_;
    double banner_time_ = 0;
    double ended_time_ = 0;
    bool pointer_was_down_ = true;
};

// The scene's score. No properties.
class Score : public Node {
public:
    Score() : Node("Score") { add_to_group("score"); }

    int score = 0;
    void add(int points) { score += points; }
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
};

// The player's health, kept up to date by the player for the HUD's bar.
// No properties: the player sets max_health.
class PlayerHealth : public Node {
public:
    PlayerHealth() : Node("PlayerHealth") { add_to_group("player_health"); }

    int health = 0;
    int max_health = 0;
};

class Waves;

// The scene's feature nodes, or nullptr where the scene has none.
Match* find_match(SceneTree* tree);
Score* find_score(SceneTree* tree);
Lives* find_lives(SceneTree* tree);
PlayerHealth* find_player_health(SceneTree* tree);
Waves* find_waves(SceneTree* tree);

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
    void _draw(Canvas& canvas) override;
    bool _set(std::string_view key, const Value& value) override;

private:
    CollisionShape2D* shape_;
    Vec2 size_{32, 32};
    Color color_{120, 120, 120, 255};
    bool one_way_ = false;
};

// A collectable: adds `value` to the score when a player touches it,
// then frees itself. Makes its own circle shape. Properties: value.
class Pickup : public Area2D {
public:
    Pickup();

    Signal<int> collected;

protected:
    void _ready() override;
    void _process(double delta) override;
    void _draw(Canvas& canvas) override;
    bool _set(std::string_view key, const Value& value) override;

private:
    int value_ = 10;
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
// feature nodes the scene has. Put it under a CanvasLayer. Properties: hint.
class Hud : public Node {
public:
    Hud() : Node("Hud") {}

protected:
    void _draw(Canvas& canvas) override;
    bool _set(std::string_view key, const Value& value) override;

private:
    std::string hint_;
};

// Waves of enemies, as Wave children each holding Spawn children. A wave
// starts once the one before is cleared (no node in the "enemies" group
// is left), after `gap` seconds; clearing the last wave wins the game.
// Properties: first_delay, gap (seconds).
class Waves : public Node {
public:
    Waves() : Node("Waves") { add_to_group("waves"); }

    // For the HUD: the current wave (1-based; 0 before the first) and
    // how many there are.
    int wave = 0;
    int wave_count() const { return static_cast<int>(waves_.size()); }

protected:
    void _ready() override;
    void _physics_process(double delta) override;
    bool _set(std::string_view key, const Value& value) override;

private:
    void start_wave(int index);

    std::vector<Node*> waves_;
    int current_ = -1;
    double timer_ = 0;
    double first_delay_ = 1.5;
    double gap_ = 2;
    double wave_time_ = 0;
    bool spawning_ = false;
};

// One wave: its Spawn children. Has no properties of its own.
class Wave : public Node {
public:
    Wave() : Node("Wave") { add_to_group("wave"); }
};

// Where and when a wave brings in a unit: `scene` (a unit scene file) is
// instanced at this node's position after `delay` seconds from the
// wave's start, facing `heading_degrees`. A warning marker shows there
// first. Properties: scene, delay, heading_degrees.
class Spawn : public Node2D {
public:
    Spawn() : Node2D("Spawn") { add_to_group("spawn"); }

    std::string scene;
    double delay = 0;
    real_t heading_degrees = 0;

protected:
    bool _set(std::string_view key, const Value& value) override;
};

// F1 toggles the collision-shape view in every scene.
class DebugToggles : public Node {
public:
    DebugToggles() : Node("DebugToggles") {}

protected:
    void _physics_process(double delta) override;
};

}  // namespace pocket
