#include "games/wheels_up/flight.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

#include "engine/camera_2d.h"
#include "engine/canvas.h"
#include "engine/input_prompts.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "game/common.h"
#include "game/scenes.h"
#include "games/wheels_up/audio.h"

namespace pocket {
namespace {

constexpr real_t kClearanceAltitude = 0.22f;
constexpr real_t kApproachAltitude = 0.65f;
constexpr real_t kRunwayMargin = 36;
constexpr real_t kAlignedDot = 0.97f;
constexpr Color kInk{237, 234, 211};
constexpr Color kAmber{255, 206, 86};

bool contains(Vec2 origin, Vec2 size, Vec2 point) {
    const Vec2 p = point - origin;
    return p.x >= 0 && p.x <= size.x && p.y >= 0 && p.y <= size.y;
}

Node* first_in_group(const SceneTree& tree, const char* group) {
    const auto nodes = tree.get_nodes_in_group(group);
    return nodes.empty() ? nullptr : nodes.front();
}

}  // namespace

real_t get_wheels_up_steering(const Input& input) {
    const real_t digital = input.get_axis("move_left", "move_right");
    if (!input.gamepad().connected) return digital;
    const real_t stick = input.gamepad().left_stick.x;
    constexpr real_t deadzone = 0.15f;
    const real_t analog = std::copysign(std::clamp((std::abs(stick) - deadzone) /
                                                 (1 - deadzone), 0.0f, 1.0f), stick);
    return std::abs(analog) > std::abs(digital) ? analog : digital;
}

void follow_wheels_up_camera(Node2D& body, Vec2 velocity, real_t delta, bool snap) {
    Camera2D* camera = body.get_tree()->get_current_camera();
    if (!camera) return;
    const Vec2 lead = velocity.normalized() * std::min(velocity.length() * 0.39f, 126.0f);
    const Vec2 target = body.get_global_position() + lead;
    const real_t weight = snap ? 1.0f : 1.0f - std::exp(-8.0f * delta);
    camera->position += (target - camera->position) * weight;
}

namespace {

class WheelsUpFlightHud : public Node {
public:
    WheelsUpFlightHud() : Node("WheelsUpFlightHud") {}

protected:
    void _ready() override {
        jet_ = static_cast<WheelsUpJet*>(first_in_group(*get_tree(), "wheels_up_jet"));
        field_ = static_cast<WheelsUpField*>(first_in_group(*get_tree(), "wheels_up_field"));
    }

    void _draw(Canvas& canvas) override {
        if (!jet_ || !field_ || !jet_->is_in_group("players")) return;
        using Phase = WheelsUpJet::Phase;
        const Phase phase = jet_->get_phase();
        const Vec2 screen = get_tree()->viewport_size;
        const InputDevice device = get_tree()->input().active_device();
        const char* objective = "FOLLOW TAXI LINE TO RUNWAY 09";
        if (phase == Phase::Taxi && field_->is_on_runway(jet_->get_global_position())) {
            objective = jet_->is_lined_up() ? "HOLD THROTTLE FOR TAKEOFF" : "LINE UP EAST ON RUNWAY 09";
        } else if (phase == Phase::Flying) {
            objective = jet_->has_ground_clearance() ? "BANK BACK OVER TOWN" : "CLIMB - CLEAR THE FIELD";
        } else if (phase == Phase::Finished) {
            objective = "ESCAPED";
        } else if (phase == Phase::Failed) {
            objective = "FLIGHT ENDED - RETRY";
        }

        canvas.fill_rect({12, 12}, {screen.x - 24, 50}, {23, 28, 32, 225});
        canvas.draw_text({22, 19}, jet_->is_practice() ? "HALBERD FIELD / FLIGHT TEST" :
                                                        "HALBERD FIELD / STRIX", kAmber);
        canvas.draw_text({22, 37}, objective, kInk, 2);
        if (phase == Phase::Flying) {
            const Vec2 towards = (field_->get_landmark_position() - jet_->get_global_position()).normalized();
            const Vec2 forward = towards.length() > 0 ? towards : Vec2{0, -1};
            const Vec2 side{-forward.y, forward.x};
            const Vec2 center{screen.x - 40, 37};
            const Vec2 arrow[] = {center + forward * 13, center - forward * 9 + side * 8,
                                  center - forward * 9 - side * 8};
            canvas.fill_polygon(arrow, 3, kAmber);
        }

        char instruments[48];
        std::snprintf(instruments, sizeof(instruments), "SPD %03d  ALT %02d%%",
                      static_cast<int>(jet_->get_speed()), static_cast<int>(jet_->get_altitude() * 100));
        const real_t y = screen.y - 75;
        canvas.fill_rect({12, y}, {screen.x - 24, 50}, {23, 28, 32, 225});
        canvas.draw_text({22, y + 8}, instruments, kInk, 2);
        if (phase == Phase::Taxi) {
            const real_t fraction = std::clamp(jet_->get_speed() / WheelsUpJet::takeoff_speed, 0.0f, 1.0f);
            canvas.fill_rect({22, y + 31}, {240, 7}, {70, 77, 79});
            canvas.fill_rect({22, y + 31}, {240 * fraction, 7}, kAmber);
        }
        draw_prompt_line(canvas, {screen.x - 156, y + 9}, "RETRY ", prompt_for_action("restart", device),
                         "", 1, kInk, kAmber);
        const bool gamepad = device == InputDevice::Gamepad;
        const std::string_view steering = gamepad ? "STICK STEER" : "LEFT/RIGHT STEER";
        const auto throttle = prompt_for_action("accelerate", device);
        const auto brake = prompt_for_action("brake", device);
        const real_t throttle_width = measure_prompt_line("THROTTLE ", throttle, "", 1);
        const real_t brake_width = measure_prompt_line("BRAKE ", brake, "", 1);
        const real_t controls_y = y + 29;
        const real_t brake_x = screen.x - 22 - brake_width;
        const real_t throttle_x = brake_x - 14 - throttle_width;
        canvas.draw_text({throttle_x - 14 - 8 * static_cast<real_t>(steering.size()), controls_y},
                         steering, kInk);
        draw_prompt_line(canvas, {throttle_x, controls_y}, "THROTTLE ", throttle, "", 1, kInk, kAmber);
        draw_prompt_line(canvas, {brake_x, controls_y}, "BRAKE ", brake, "", 1, kInk, kAmber);
    }

private:
    const WheelsUpJet* jet_ = nullptr;
    const WheelsUpField* field_ = nullptr;
};

}  // namespace

WheelsUpField::WheelsUpField() : Node2D("WheelsUpField") {
    add_to_group("wheels_up_field");
}

bool WheelsUpField::_set(std::string_view key, const Value& value) {
    if (key == "field_size") return value.get(&size_);
    if (key == "runway_origin") return value.get(&runway_origin_);
    if (key == "runway_size") return value.get(&runway_size_);
    if (key == "apron_origin") return value.get(&apron_origin_);
    if (key == "apron_size") return value.get(&apron_size_);
    if (key == "taxiway_x") return value.get(&taxiway_x_);
    if (key == "landmark_position") return value.get(&landmark_);
    if (key == "landmark_radius") return value.get(&landmark_radius_);
    return Node2D::_set(key, value);
}

void WheelsUpField::_ready() {
    jet_ = static_cast<WheelsUpJet*>(first_in_group(*get_tree(), "wheels_up_jet"));
}

bool WheelsUpField::is_on_runway(Vec2 point) const {
    return contains(runway_origin_, runway_size_, point - get_global_position());
}

bool WheelsUpField::is_in_takeoff_lane(Vec2 point) const {
    const Vec2 inset{kRunwayMargin, runway_size_.y * 0.25f};
    return contains(runway_origin_ + inset, runway_size_ - inset * 2, point - get_global_position());
}

bool WheelsUpField::is_in_field(Vec2 point) const {
    return contains({}, size_, point - get_global_position());
}

bool WheelsUpField::is_over_landmark(Vec2 point) const {
    const Vec2 offset = point - get_landmark_position();
    return offset.dot(offset) <= landmark_radius_ * landmark_radius_;
}

void WheelsUpField::_draw(Canvas& canvas) {
    constexpr Color grass{124, 139, 81};
    constexpr Color stripe{117, 132, 75};
    constexpr Color pavement{69, 73, 77};
    constexpr Color concrete{176, 173, 152};
    canvas.fill_rect({}, size_, grass);
    for (real_t x = 0; x + 48 < size_.x; x += 96) {
        canvas.fill_rect({x, 0}, {48, size_.y}, stripe);
    }

    const real_t center_y = runway_origin_.y + runway_size_.y / 2;
    canvas.fill_rect({taxiway_x_ - 44, center_y}, {88, apron_origin_.y - center_y}, concrete);
    canvas.fill_rect(apron_origin_, apron_size_, concrete);
    for (real_t x = 56; x < apron_size_.x; x += 56) {
        const Vec2 a = apron_origin_ + Vec2{x, 0};
        canvas.draw_line(a, a + Vec2{0, apron_size_.y}, {151, 149, 133});
    }
    for (real_t y = 56; y < apron_size_.y; y += 56) {
        const Vec2 a = apron_origin_ + Vec2{0, y};
        canvas.draw_line(a, a + Vec2{apron_size_.x, 0}, {151, 149, 133});
    }
    // Parking bays and a broken ring around the aircraft stand.
    if (jet_ && !jet_->is_practice()) {
        for (real_t x = apron_origin_.x + 30; x < apron_origin_.x + apron_size_.x - 95; x += 120) {
            canvas.fill_rect({x, apron_origin_.y + apron_size_.y - 74}, {2, 70}, kInk);
            canvas.fill_rect({x, apron_origin_.y + apron_size_.y - 74}, {54, 2}, kInk);
        }
        const Vec2 stand{taxiway_x_, apron_origin_.y + 180};
        for (int i = 0; i < 20; ++i) {
            const real_t angle = i * std::numbers::pi_v<real_t> / 10;
            const Vec2 a = stand + Vec2{82, 0}.rotated(angle);
            const Vec2 b = stand + Vec2{82, 0}.rotated(angle + 0.19f);
            canvas.draw_line(a, b, kAmber);
            canvas.draw_line(a + Vec2{1, 1}, b + Vec2{1, 1}, kAmber);
        }
        canvas.draw_text(stand + Vec2{101, -8}, "A-01", kInk, 2);
        for (real_t x = runway_origin_.x; x < runway_origin_.x + runway_size_.x; x += 70) {
            for (real_t y : {runway_origin_.y - 8, runway_origin_.y + runway_size_.y + 8}) {
                canvas.fill_circle({x, y}, 5, {255, 238, 155, 74});
                canvas.fill_circle({x, y}, 2, kInk);
            }
        }
    }
    canvas.fill_rect(runway_origin_, runway_size_, pavement);
    for (const real_t y : {runway_origin_.y + 6, runway_origin_.y + runway_size_.y - 8}) {
        canvas.fill_rect({runway_origin_.x, y}, {runway_size_.x, 2}, kInk);
    }
    for (real_t x = 170; x + 42 < runway_size_.x - 88; x += 82) {
        canvas.fill_rect({runway_origin_.x + x, center_y - 2}, {42, 4}, kInk);
    }
    for (real_t y = 15; y + 7 < runway_size_.y - 10; y += 15) {
        canvas.fill_rect(runway_origin_ + Vec2{18, y}, {60, 7}, kInk);
        canvas.fill_rect(runway_origin_ + Vec2{runway_size_.x - 78, y}, {60, 7}, kInk);
    }
    canvas.draw_text({runway_origin_.x + 95, center_y - 8}, "09", kInk, 2);
    canvas.fill_rect({taxiway_x_ - 2, center_y}, {4, apron_origin_.y + apron_size_.y / 2 - center_y}, kAmber);
    canvas.fill_rect({taxiway_x_, center_y - 2}, {28, 4}, kAmber);
    const Vec2 taxi_arrow[] = {{taxiway_x_ + 40, center_y}, {taxiway_x_ + 28, center_y - 7},
                               {taxiway_x_ + 28, center_y + 7}};
    canvas.fill_polygon(taxi_arrow, 3, kAmber);

    // Show the finish footprint once it is relevant, not during the drive.
    if (jet_ && jet_->has_ground_clearance()) {
        canvas.stroke_circle(landmark_, landmark_radius_, kAmber);
        canvas.stroke_circle(landmark_, landmark_radius_ - 2, kAmber);
        canvas.fill_circle(landmark_, 12, kAmber);
    }
}

WheelsUpJet::WheelsUpJet() : CharacterBody2D("WheelsUpJet") {
    motion_mode = MotionMode::Floating;
    collision_layer = kLayerPlayer;
    collision_mask = kLayerWorld;
    add_to_group("wheels_up_jet");
}

bool WheelsUpJet::_set(std::string_view key, const Value& value) {
    if (key == "heading_degrees") return value.get(&spawn_heading_degrees_);
    if (key == "jet_texture") return value.get(&jet_texture_);
    if (key == "burner_texture") return value.get(&burner_texture_);
    if (key == "practice") return value.get(&practice_);
    return CharacterBody2D::_set(key, value);
}

void WheelsUpJet::_ready() {
    field_ = static_cast<WheelsUpField*>(first_in_group(*get_tree(), "wheels_up_field"));
    spawn_ = position;
    ground_layer_ = collision_layer;
    ground_mask_ = collision_mask;
    if (practice_) add_to_group("players");
    reset_flight();
}

void WheelsUpJet::reset_flight() {
    phase_ = Phase::Taxi;
    position = spawn_;
    heading_ = spawn_heading_degrees_ * std::numbers::pi_v<real_t> / 180.0f;
    altitude_ = speed_ = bank_ = burner_ = 0;
    velocity = {};
    collision_layer = ground_layer_;
    collision_mask = ground_mask_;
    if (practice_) follow_wheels_up_camera(*this, {}, 0, true);
}

bool WheelsUpJet::has_ground_clearance() const {
    return altitude_ >= kClearanceAltitude;
}

bool WheelsUpJet::is_lined_up() const {
    return field_ && field_->is_in_takeoff_lane(get_global_position()) && std::cos(heading_) >= kAlignedDot;
}

Vec2 WheelsUpJet::get_cockpit_position() const {
    return get_global_position() + Vec2{30, 0}.rotated(heading_);
}

void WheelsUpJet::_physics_process(double delta) {
    if (!practice_) return;
    const Input& input = get_tree()->input();
    if (input.is_action_just_pressed("restart")) {
        reset_flight();
    } else {
        step_flight(input, static_cast<real_t>(delta));
    }
}

void WheelsUpJet::step_flight(const Input& input, real_t dt) {
    if (!field_ || phase_ == Phase::Finished || phase_ == Phase::Failed) return;
    const real_t steer = get_wheels_up_steering(input);
    const real_t throttle = std::max(input.get_action_strength("move_up"), input.get_action_strength("accelerate"));
    const real_t brake = std::max(input.get_action_strength("move_down"), input.get_action_strength("brake"));
    const real_t power = throttle * (1 - brake);
    const bool flying = phase_ == Phase::Flying;
    const bool on_runway = field_->is_on_runway(get_global_position());
    const real_t yaw_rate = flying ? (0.95f + altitude_ * 0.14f) :
                                     2.65f * std::clamp(speed_ / 40.0f, 0.0f, 1.0f);
    heading_ = std::remainder(heading_ + steer * yaw_rate * dt, 2 * std::numbers::pi_v<real_t>);

    if (flying) {
        altitude_ = std::min(1.0f, altitude_ + 0.46f * dt);
        const real_t target_speed = 315 + throttle * 95;
        speed_ += std::clamp(target_speed - speed_, -110 * dt, 110 * dt);
    } else {
        const real_t top_speed = on_runway ? 300 : 110;
        const real_t accel = on_runway ? 150 : 105;
        speed_ = std::clamp(speed_ + (power * accel - brake * 260 - (1 - power) * 32) * dt,
                            0.0f, top_speed);
    }
    const real_t bank_target = flying ? steer * std::min(1.0f, altitude_ / kClearanceAltitude) : 0;
    bank_ += (bank_target - bank_) * (1 - std::exp(-7.0f * dt));
    const real_t burner_target = flying ? throttle : (on_runway ? power : 0.0f);
    burner_ += (burner_target - burner_) * (1 - std::exp(-6.0f * dt));

    const bool clear_of_ground = has_ground_clearance();
    collision_layer = clear_of_ground ? 0 : ground_layer_;
    collision_mask = clear_of_ground ? 0 : ground_mask_;
    velocity = Vec2{std::cos(heading_), std::sin(heading_)} * speed_;
    const bool hit = move_and_slide();
    const Vec2 point = get_global_position();
    if (!field_->is_in_field(point) || (flying && hit)) {
        phase_ = Phase::Failed;
    } else if (!flying && hit) {
        speed_ = 0;
        velocity = {};
    } else if (!flying && speed_ >= takeoff_speed && is_lined_up()) {
        phase_ = Phase::Flying;
    } else if (altitude_ >= kApproachAltitude && field_->is_over_landmark(point)) {
        phase_ = Phase::Finished;
    }
    if (phase_ == Phase::Failed || phase_ == Phase::Finished) velocity = {};
    follow_wheels_up_camera(*this, velocity, dt);
}

void WheelsUpJet::_draw(Canvas& canvas) {
    // The right-facing cells share a pivot. Rotate all layers together,
    // keeping the shadow offset in world space and the flame off the wing axis.
    const Transform2D draw = canvas.get_transform();
    constexpr Vec2 cell{144, 144};
    constexpr real_t ground_scale = 96.0f / 125.0f;  // car48: 120 world units at 48/46 px per unit
    const real_t visual_scale = ground_scale * (1 + altitude_ * 0.53f);
    const bool banked = std::abs(bank_) > 0.5f;
    // Undo the bank pose's baked wing compression before applying the smooth roll.
    const real_t wing = (1 - 0.22f * std::abs(bank_)) / (banked ? std::cos(0.65f * 1.25f) : 1.0f);
    const Vec2 offset = Vec2{0.55f, 0.75f} * (6 + altitude_ * 112);
    canvas.set_transform(draw * Transform2D::from(offset, heading_, {ground_scale, ground_scale * wing}));
    const auto alpha = static_cast<uint8_t>(255 * (1 - altitude_ * 0.55f));
    canvas.draw_texture_region(jet_texture_, {0, cell.y * (banked ? 5 : 4)}, cell,
                               cell * -0.5f, cell, {255, 255, 255, alpha});

    if (burner_ > 0.08f) {
        constexpr Vec2 flame{240, 240};
        constexpr int flicker[] = {0, 2, 1, 3, 2, 0, 3, 1};
        const int column = flicker[(get_tree()->get_physics_tick() / 3) % 8];
        const bool half = burner_ < 0.75f;
        const auto intensity = static_cast<uint8_t>(255 * std::min(1.0f, burner_ * (half ? 2 : 1)));
        canvas.set_transform(draw * Transform2D::from({}, heading_, {visual_scale, visual_scale}));
        canvas.draw_texture_region(burner_texture_, {flame.x * column, half ? flame.y : 0}, flame,
                                   flame * -0.5f, flame, {255, 255, 255, intensity});
    }

    const int pose = !is_in_group("players") ? 0 : !banked ? 1 : bank_ < 0 ? 2 : 3;
    canvas.set_transform(draw * Transform2D::from({}, heading_, {visual_scale, visual_scale * wing}));
    canvas.draw_texture_region(jet_texture_, {0, cell.y * pose}, cell, cell * -0.5f, cell);
    canvas.set_transform(draw);
}

void register_wheels_up_types(NodeRegistry& registry) {
    registry.add<WheelsUpAudio>("WheelsUpAudio");
    registry.add<WheelsUpField>("WheelsUpField");
    registry.add<WheelsUpJet>("WheelsUpJet");
    registry.add<WheelsUpFlightHud>("WheelsUpFlightHud");
}

}  // namespace pocket
