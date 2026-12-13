#include "games/wheels_up/pursuit.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

#include "engine/canvas.h"
#include "engine/input_prompts.h"
#include "engine/physics/character_body_2d.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "game/common.h"
#include "game/scenes.h"
#include "games/wheels_up/ground_sprite.h"

namespace pocket {
namespace {

constexpr real_t kCaptureSeconds = 1.6f;
constexpr real_t kCaptureRadius = 54;
constexpr real_t kSlowTarget = 76;
constexpr real_t kGateBuffer = 28;
constexpr real_t kGateHalfGap = 60;
constexpr real_t kLookAhead = 78;
constexpr Color kInk{237, 234, 211};
constexpr Color kAmber{255, 206, 86};
constexpr Color kRed{248, 94, 72};

// The signed route runs through the city grid. Chase the target projection
// onto that road instead of routing through buildings or replaying a path.
using CityRoute = std::array<Vec2, 4>;

real_t road_progress(const CityRoute& road, Vec2 point) {
    real_t best_distance = std::numeric_limits<real_t>::infinity();
    real_t progress = 0;
    real_t walked = 0;
    for (size_t i = 1; i < road.size(); ++i) {
        const Vec2 segment = road[i] - road[i - 1];
        const real_t length = segment.length();
        if (length <= 0) continue;
        const real_t u = std::clamp((point - road[i - 1]).dot(segment) / (length * length), 0.0f, 1.0f);
        const Vec2 offset = point - (road[i - 1] + segment * u);
        const real_t distance = offset.dot(offset);
        if (distance < best_distance) {
            best_distance = distance;
            progress = walked + u * length;
        }
        walked += length;
    }
    return progress;
}

Vec2 road_point(const CityRoute& road, real_t distance) {
    for (size_t i = 1; i < road.size(); ++i) {
        const Vec2 segment = road[i] - road[i - 1];
        const real_t length = segment.length();
        if (length <= 0) continue;
        if (distance <= length) return road[i - 1] + segment * (distance / length);
        distance -= length;
    }
    return road.back();
}

Vec2 road_target(const CityRoute& road, Vec2 from, Vec2 target) {
    const real_t distance = road_progress(road, from);
    const real_t goal = road_progress(road, target);
    return road_point(road, std::clamp(goal, distance - kLookAhead, distance + kLookAhead));
}

}  // namespace

class WheelsUpPursuer : public CharacterBody2D {
public:
    WheelsUpPursuer() : CharacterBody2D("WheelsUpPursuer") {
        motion_mode = MotionMode::Floating;
        collision_layer = kLayerEnemy;
        collision_mask = kLayerWorld | kLayerPlayer;
        add_to_group("wheels_up_pursuers");
    }

    bool is_mp() const { return military_; }

    void idle() {
        velocity = {};
        siren_ = false;
    }

    void drive_toward(Vec2 target, bool siren, real_t gate_x, real_t dt, real_t catch_up = 0) {
        siren_ = siren;
        const Vec2 offset = target - get_global_position();
        const real_t distance = offset.length();
        if (distance < 5) {
            velocity = {};
            return;
        }
        const real_t angle = std::atan2(offset.y, offset.x);
        const real_t turn = std::remainder(angle - rotation, 2 * std::numbers::pi_v<real_t>);
        rotation += std::clamp(turn, -3.6f * dt, 3.6f * dt);
        rotation = std::remainder(rotation, 2 * std::numbers::pi_v<real_t>);
        const real_t alignment = std::max(0.0f, std::cos(angle - rotation));
        const real_t goal_speed = std::min(distance * 5, top_speed_ + std::min(top_speed_ * 0.5f, catch_up)) * alignment;
        const real_t speed = velocity.length();
        const real_t next_speed = speed + std::clamp(goal_speed - speed, -480 * dt, 270 * dt);
        velocity = Vec2{next_speed, 0}.rotated(rotation);
        move_and_slide();

        // A collision or turn can leave the vehicle off its intended line.
        // The bodies as well as their desired targets stay on their own side.
        if (military_) {
            const real_t boundary = gate_x + kGateBuffer;
            if (position.x < boundary) {
                position.x = boundary;
                velocity.x = std::max(0.0f, velocity.x);
            }
        } else {
            const real_t boundary = gate_x - kGateBuffer;
            if (position.x > boundary) {
                position.x = boundary;
                velocity.x = std::min(0.0f, velocity.x);
            }
        }
    }

protected:
    bool _set(std::string_view key, const Value& value) override {
        if (key == "texture") return value.get(&texture_);
        if (key == "military") return value.get(&military_);
        if (key == "top_speed") return value.get(&top_speed_);
        return CharacterBody2D::_set(key, value);
    }

    void _draw(Canvas& canvas) override {
        const auto tick = get_tree()->get_physics_tick();
        const bool red_tick = (tick / 9) % 2 == 0;
        const Color other = military_ ? Color{255, 190, 75} : Color{85, 159, 255};
        if (siren_) {
            Color glow = red_tick ? kRed : other;
            glow.a = 52;
            canvas.fill_circle({}, 30, glow);
        }
        GroundPose pose = military_ ? GroundPose::JeepOff : GroundPose::CruiserOff;
        if (siren_) {
            if (military_) pose = red_tick ? GroundPose::JeepRed : GroundPose::JeepAmber;
            else pose = red_tick ? GroundPose::CruiserRed : GroundPose::CruiserBlue;
        }
        draw_ground_sprite(canvas, texture_, pose, rotation);
    }

private:
    std::string texture_;
    real_t top_speed_ = 155;
    bool military_ = false;
    bool siren_ = false;
};

WheelsUpPursuit::WheelsUpPursuit() : Node("WheelsUpPursuit") {
    add_to_group("wheels_up_pursuit");
}

void WheelsUpPursuit::_ready() {
    for (Node* node : get_tree()->get_nodes_in_group("wheels_up_pursuers")) {
        auto* unit = static_cast<WheelsUpPursuer*>(node);
        if (unit->is_mp()) jeep_ = unit;
        else cruiser_ = unit;
    }
}

void WheelsUpPursuit::set_city_route(Vec2 first_turn, Vec2 second_turn, Vec2 gate) {
    gate_ = gate;
    const Vec2 start = cruiser_ ? cruiser_->get_global_position() : first_turn;
    city_route_ = {start, first_turn, second_turn, gate - Vec2{kGateBuffer + 6, 0}};
}

real_t WheelsUpPursuit::get_capture_fraction() const {
    return std::min(1.0f, capture_time_ / kCaptureSeconds);
}

void WheelsUpPursuit::step_pursuit(Vec2 target, real_t speed, bool on_foot,
                                 bool clear_of_ground, real_t dt) {
    if (!cruiser_ || !jeep_ || is_caught()) return;
    alarm_time_ = std::max(0.0f, alarm_time_ - dt);
    if (clear_of_ground) {
        alert_ = Alert::Clear;
        capture_time_ = 0;
        alarm_time_ = 0;
        cruiser_->idle();
        jeep_->idle();
        return;
    }

    // Break on bumper contact, before the centre of the car reaches the boom.
    const real_t reach = on_foot ? 7.0f : 20.0f;
    const bool inside = target.x + reach >= gate_.x;
    // Give the player time to read the controls. Stopping later never pauses pursuit.
    if (alert_ == Alert::Ready && !inside && !on_foot && speed == 0) return;
    if (inside && !base_started_ && std::abs(target.y - gate_.y) <= kGateHalfGap) {
        base_started_ = true;
        impact_y_ = target.y - gate_.y;
        alarm_time_ = 2.0f;
        get_tree()->audio().play("res://assets/sfx/wheels-up/gate-crash.wav", 0.62f);
    }
    const bool base_active = inside && base_started_;
    const Alert next_alert = base_active ? Alert::Base : Alert::City;
    if (next_alert != alert_) capture_time_ = 0;
    alert_ = next_alert;
    const Vec2 cruiser_goal = inside ? city_route_.back() : target;
    const Vec2 cruiser_pos = cruiser_->get_global_position();
    // On the long straights let the cruiser close a large gap, easing back
    // to its normal pursuit speed before it reaches the player.
    const real_t gap = (cruiser_goal - cruiser_pos).length();
    const real_t catch_up = std::clamp((gap - 132) * 1.15f, 0.0f, 82.0f);
    cruiser_->drive_toward(road_target(city_route_, cruiser_pos, cruiser_goal), true, gate_.x, dt, catch_up);
    if (base_active) {
        const Vec2 goal{std::max(target.x, gate_.x + kGateBuffer), target.y};
        jeep_->drive_toward(goal, true, gate_.x, dt);
    } else {
        jeep_->idle();
    }

    const WheelsUpPursuer* captor = base_active ? jeep_ : (inside ? nullptr : cruiser_);
    if (captor && (on_foot || speed < kSlowTarget) &&
        (target - captor->get_global_position()).length() <= kCaptureRadius) {
        capture_time_ += dt;
        if (get_capture_fraction() >= 1) {
            alert_ = Alert::Caught;
            cruiser_->idle();
            jeep_->idle();
        }
    } else {
        capture_time_ = 0;
    }
}

namespace {

// The two halves separate at the contact point. Fragments settle off the
// travel lane and stay there until the scene is reloaded.
class WheelsUpBarrier : public Node2D {
public:
    WheelsUpBarrier() : Node2D("WheelsUpBarrier") {}

protected:
    void _ready() override {
        pursuit_ = static_cast<WheelsUpPursuit*>(get_parent()->get_node("Pursuit"));
    }
    void _physics_process(double delta) override {
        if (pursuit_ && pursuit_->has_base_response()) age_ = std::min(1.0f, age_ + static_cast<real_t>(delta));
    }
    void _draw(Canvas& canvas) override {
        if (!pursuit_) return;
        const Vec2 gate = pursuit_->gate_position();
        const Transform2D world = canvas.get_transform();
        const bool broken = pursuit_->has_base_response();
        const real_t hit = pursuit_->impact_y();
        const real_t u = std::min(1.0f, age_ / 0.75f);
        const real_t travel = u * (2 - u);
        constexpr Color red{211, 52, 39};
        for (int side : {-1, 1}) {
            const real_t dir = static_cast<real_t>(side);
            const Vec2 post = gate + Vec2{0, dir * 61};
            canvas.fill_rect(post - Vec2{11, 9}, {22, 18}, {39, 44, 50});
            canvas.fill_rect(post - Vec2{9, 7}, {18, 14}, kAmber);
            const bool flash = broken && (get_tree()->get_physics_tick() / 8) % 2 == 0;
            if (flash) canvas.fill_circle(post, 21, {255, 62, 34, 78});
            canvas.fill_circle(post, 5, flash ? kInk : red);
            const real_t length = 61 - dir * hit;
            const Vec2 pivot = post + Vec2{travel * (dir > 0 ? 51.0f : 28.0f), dir * travel * 9};
            const real_t turn = dir * travel * (dir > 0 ? 1.77f : 1.52f);
            canvas.set_transform(world * Transform2D::from(pivot, turn, {1, -dir}));
            canvas.fill_rect({-2, 3}, {10, length}, {0, 0, 0, 85});
            canvas.fill_rect({-5, 0}, {10, length}, kInk);
            for (real_t y = 0; y < length; y += 22)
                canvas.fill_rect({-5, y}, {10, std::min(11.0f, length - y)}, red);
            canvas.set_transform(world);
        }
        if (!broken) return;
        for (int i = 0; i < 26; ++i) {
            const real_t dir = i % 2 ? -1.0f : 1.0f;
            const real_t t = std::min(1.0f, age_ * (1.1f + (i % 5) * 0.16f));
            const Vec2 start = gate + Vec2{0, hit};
            const Vec2 drift{25.0f + (i * 43 % 133), dir * (24 + (i * 17 % 65)) - hit};
            const Vec2 ground = start + drift * (t * (2 - t));
            const real_t jump = 4 * t * (1 - t) * (10 + i % 21);
            const Vec2 piece{3.0f + i % 7, 3};
            canvas.fill_rect(ground + Vec2{3, 4}, piece, {23, 26, 29, 90});
            canvas.set_transform(world * Transform2D::from(ground - Vec2{0, jump}, t * (i + 5), {1, 1}));
            canvas.fill_rect({}, piece, i % 3 == 0 ? red : kInk);
            canvas.set_transform(world);
            if (age_ < 0.25f) {
                const Vec2 v{std::cos(i * 2.4f), std::sin(i * 2.4f)};
                const Vec2 tip = start + v * (age_ * (210 + i * 5));
                canvas.draw_line(tip, tip + v * (14 - age_ * 56), kAmber);
            }
        }
    }
private:
    WheelsUpPursuit* pursuit_ = nullptr;
    real_t age_ = 0;
};

class WheelsUpChaseHud : public Node {
public:
    WheelsUpChaseHud() : Node("WheelsUpChaseHud") {}

protected:
    void _ready() override {
        const auto nodes = get_tree()->get_nodes_in_group("wheels_up_pursuit");
        if (!nodes.empty()) pursuit_ = static_cast<WheelsUpPursuit*>(nodes.front());
    }

    void _draw(Canvas& canvas) override {
        if (!pursuit_) return;
        using Alert = WheelsUpPursuit::Alert;
        const Alert alert = pursuit_->get_alert();
        if (alert == Alert::Ready) return;
        const Vec2 screen = get_tree()->viewport_size;
        const Color panel{23, 28, 32, 230};
        if (alert == Alert::Caught) {
            canvas.fill_rect({screen.x / 2 - 160, screen.y / 2 - 44}, {320, 88}, panel);
            canvas.draw_text({screen.x / 2 - 48, screen.y / 2 - 25}, "CAUGHT", kRed, 2);
            const auto retry = prompt_for_action("restart", get_tree()->input().active_device());
            draw_prompt_line_centered(canvas, screen.x, screen.y / 2 + 9, "RETRY ", retry, "", 1, kInk, kAmber);
            return;
        }
        const Vec2 origin{screen.x - 242, 70};
        const bool alarm = alert == Alert::Base && pursuit_->shows_base_alarm();
        const real_t capture = pursuit_->get_capture_fraction();
        const char* title = alert == Alert::City ? "CITY PURSUIT" : "MP PURSUIT";
        if (alarm) title = "BASE ALERT";
        if (alert == Alert::Clear) title = "CLEAR OF PURSUIT";
        canvas.fill_rect(origin, {230, capture > 0 ? 50.0f : 29.0f}, panel);
        canvas.draw_text(origin + Vec2{10, 8}, title, alarm ? kRed : kAmber, 1);
        if (capture > 0) {
            canvas.draw_text(origin + Vec2{10, 24}, "BREAK CONTACT", kInk);
            canvas.fill_rect(origin + Vec2{10, 38}, {210, 5}, {78, 77, 72});
            canvas.fill_rect(origin + Vec2{10, 38}, {210 * capture, 5}, kRed);
        }
    }

private:
    const WheelsUpPursuit* pursuit_ = nullptr;
};

}  // namespace

void register_wheels_up_pursuit_types(NodeRegistry& registry) {
    registry.add<WheelsUpBarrier>("WheelsUpBarrier");
    registry.add<WheelsUpPursuit>("WheelsUpPursuit");
    registry.add<WheelsUpPursuer>("WheelsUpPursuer");
    registry.add<WheelsUpChaseHud>("WheelsUpChaseHud");
}

}  // namespace pocket
