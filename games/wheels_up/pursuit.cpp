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

// The city only has one road to the gate. Chase the target's projection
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

    void drive_toward(Vec2 target, bool siren, real_t gate_x, real_t dt) {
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
        const real_t goal_speed = std::min(distance * 5, top_speed_) * alignment;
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
        const real_t half_length = military_ ? 17.0f : 20.0f;
        canvas.fill_rect({-half_length + 2, -8}, {2 * half_length, 20}, {27, 29, 23, 125});
        canvas.fill_rect({-half_length, -10}, {2 * half_length, 20},
                         military_ ? Color{81, 96, 56} : Color{39, 57, 79});
        canvas.fill_rect({-12, -9}, {20, 18}, military_ ? Color{125, 133, 83} : Color{224, 223, 213});
        canvas.fill_rect({4, -8}, {6, 16}, {48, 66, 78});
        canvas.fill_rect({-6, -8}, {4, 8}, siren_ && red_tick ? kRed : Color{96, 55, 50});
        canvas.fill_rect({-6, 0}, {4, 8}, siren_ && !red_tick ? other : Color{63, 67, 80});
        canvas.fill_rect({half_length - 2, -8}, {2, 4}, kInk);
        canvas.fill_rect({half_length - 2, 4}, {2, 4}, kInk);
    }

private:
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

    const bool inside = target.x >= gate_.x;
    if (inside && !base_started_ && std::abs(target.y - gate_.y) <= kGateHalfGap) {
        base_started_ = true;
        alarm_time_ = 2.0f;
        get_tree()->audio().play("res://assets/sfx/warning.wav", 0.55f);
    }
    const bool base_active = inside && base_started_;
    const Alert next_alert = base_active ? Alert::Base : Alert::City;
    if (next_alert != alert_) capture_time_ = 0;
    alert_ = next_alert;
    const Vec2 cruiser_goal = inside ? city_route_.back() : target;
    cruiser_->drive_toward(road_target(city_route_, cruiser_->get_global_position(), cruiser_goal),
                           true, gate_.x, dt);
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
    registry.add<WheelsUpPursuit>("WheelsUpPursuit");
    registry.add<WheelsUpPursuer>("WheelsUpPursuer");
    registry.add<WheelsUpChaseHud>("WheelsUpChaseHud");
}

}  // namespace pocket
