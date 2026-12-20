#include <algorithm>
#include <cmath>
#include <numbers>

#include "engine/input_prompts.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "game/common.h"
#include "game/scenes.h"
#include "games/wheels_up/flight.h"
#include "games/wheels_up/ground_sprite.h"
#include "games/wheels_up/pursuit.h"
#include "games/wheels_up/town.h"

namespace pocket {
namespace {

constexpr uint32_t kGroundMask = kLayerWorld | kLayerPlayer | kLayerEnemy;
constexpr real_t kExitSpeed = 32;
constexpr real_t kDoorOffset = 29;
// A driver who walks straight into the rear bumper can still reach a door.
constexpr real_t kCarBoardRange = 40;
constexpr real_t kJetBoardRange = 45;
constexpr Color kInk{237, 234, 211};
constexpr Color kAmber{255, 206, 86};

Vec2 heading_vector(real_t heading) { return Vec2{1, 0}.rotated(heading); }

bool movement_held(const Input& input) {
    return input.is_action_pressed("move_up") || input.is_action_pressed("move_down") ||
           input.is_action_pressed("move_left") || input.is_action_pressed("move_right") ||
           input.is_action_pressed("accelerate") || input.is_action_pressed("brake") ||
           input.is_action_pressed("handbrake") || get_wheels_up_steering(input) != 0;
}

class WheelsUpRoad : public Node2D {
public:
    WheelsUpRoad() : Node2D("WheelsUpRoad") {}

protected:
    bool _set(std::string_view key, const Value& value) override {
        if (key == "size") return value.get(&size_);
        if (key == "verge") return value.get(&verge_);
        return Node2D::_set(key, value);
    }

    void _draw(Canvas& canvas) override {
        const bool vertical = size_.y > size_.x;
        const real_t length = vertical ? size_.y : size_.x;
        if (verge_) {
            // Dry fields and shelter belts between the last block and the perimeter.
            canvas.fill_rect({0, -440}, {verge_, size_.y + 880}, {168, 155, 94});
            for (int side : {-1, 1}) {
                const real_t edge = side < 0 ? 0 : size_.y;
                const real_t top = side < 0 ? -390 : edge + 68;
                for (int i = 0; i < 5; ++i) {
                    const real_t x = i * verge_ / 5;
                    canvas.fill_rect({x + 10, top}, {verge_ / 5 - 20, 322},
                                     (i + side * 2) % 3 ? Color{149, 148, 79} : Color{183, 156, 86});
                    for (real_t dx = 14; dx < verge_ / 5 - 10; dx += 12)
                        canvas.fill_rect({x + dx, top}, {3, 322}, {79, 86, 46, 32});
                }
                for (int i = 0; i < 47; ++i) {
                    const Vec2 p{24 + ((i * 211 + (side > 0 ? 413 : 0)) % 1411) * (verge_ - 96) / 1411,
                                 edge + side * (45.0f + i * 73 % 190)};
                    const real_t radius = 6.0f + i * 13 % 10;
                    canvas.fill_circle(p + Vec2{8, 11}, radius, {56, 57, 32, 85});
                    canvas.fill_circle(p, radius, {68, 100, 49});
                    canvas.fill_circle(p - Vec2{2, 3}, radius * 0.7f, {101, 130, 61});
                }
                for (real_t x = 25; x < verge_ - 36; x += 95) {
                    canvas.fill_rect({x, edge + side * 12}, {6, 6}, kInk);
                    canvas.fill_rect({x, edge + side * 12}, {3, 6}, kAmber);
                }
            }
        }
        canvas.fill_rect({}, size_, {68, 72, 79});
        if (verge_) {
            for (real_t y : {5.0f, size_.y - 7}) canvas.fill_rect({0, y}, {verge_, 2}, kInk);
            canvas.draw_text({verge_ - 214, 23}, "SLOW", kInk, 2);
            canvas.draw_text({verge_ - 214, size_.y - 39}, "SLOW", kInk, 2);
            for (int i = 0; i < 5; ++i)
                canvas.fill_rect({verge_ - 110 + i * 9.0f, 8}, {4, size_.y - 16}, kAmber);
        }
        for (real_t d = 16; d + 24 <= length - 16; d += 58) {
            const Vec2 origin = vertical ? Vec2{size_.x / 2 - 1, d} : Vec2{d, size_.y / 2 - 1};
            canvas.fill_rect(origin, vertical ? Vec2{2, 24} : Vec2{24, 2}, {205, 184, 107});
        }
    }

private:
    Vec2 size_{};
    real_t verge_ = 0;
};

class WheelsUpCar : public CharacterBody2D {
public:
    WheelsUpCar() : CharacterBody2D("WheelsUpCar") {
        motion_mode = MotionMode::Floating;
        collision_layer = kLayerPlayer;
        collision_mask = kGroundMask;
        add_to_group("wheels_up_car");
    }

    Vec2 get_door_position(real_t side) const {
        return get_global_position() + Vec2{0, kDoorOffset * side}.rotated(rotation);
    }

    void park() {
        velocity = {};
        yaw_rate_ = 0;
        braking_ = false;
    }

    void drive(const Input& input, real_t dt) {
        const real_t throttle = std::max(input.get_action_strength("move_up"), input.get_action_strength("accelerate"));
        const real_t brake = std::max(input.get_action_strength("move_down"), input.get_action_strength("brake"));
        const bool handbrake = input.is_action_pressed("handbrake");
        const real_t old_forward = velocity.dot(heading_vector(rotation));
        const real_t direction = old_forward < -8 ? -1.0f : 1.0f;
        const real_t steer = get_wheels_up_steering(input) * direction;
        const real_t steer_scale = std::clamp(velocity.length() / 76, 0.0f, 1.0f);
        const real_t yaw = steer * steer_scale * (handbrake ? 3.1f : 2.35f);
        yaw_rate_ += (yaw - yaw_rate_) * (1 - std::exp(-13 * dt));
        rotation = std::remainder(rotation + yaw_rate_ * dt, 2 * std::numbers::pi_v<real_t>);

        // Preserve velocity across the turn; bleed sideways slip separately.
        const Vec2 forward = heading_vector(rotation);
        const Vec2 right{-forward.y, forward.x};
        real_t speed = velocity.dot(forward);
        if (brake > 0) {
            speed = speed > 0.5f ? std::max(0.0f, speed - 560 * brake * dt)
                                  : speed - 110 * brake * dt;
        } else if (throttle > 0) {
            speed += acceleration_ * throttle * dt;
        } else {
            speed *= std::exp(-2.8f * dt);
        }
        if (handbrake) speed *= std::exp(-3.8f * dt);
        const real_t slip = velocity.dot(right) * std::exp(-(handbrake ? 2.2f : 8.4f) * dt);
        velocity = forward * std::clamp(speed, -62.0f, top_speed_) + right * slip;
        move_and_slide();
        braking_ = brake > 0 || handbrake;
        skid_delay_ = std::max(0.0f, skid_delay_ - dt);
        if (skid_delay_ == 0 && (std::abs(slip) > 32 || (braking_ && std::abs(speed) > 110))) {
            get_tree()->audio().play("res://assets/sfx/wheels-up/skid.wav", 0.22f);
            skid_delay_ = 0.85f;
        }
    }

protected:
    bool _set(std::string_view key, const Value& value) override {
        if (key == "top_speed") return value.get(&top_speed_) && top_speed_ > 0;
        if (key == "acceleration") return value.get(&acceleration_) && acceleration_ > 0;
        if (key == "texture") return value.get(&texture_);
        return CharacterBody2D::_set(key, value);
    }

    void _draw(Canvas& canvas) override {
        draw_ground_sprite(canvas, texture_, braking_ ? GroundPose::Brake : GroundPose::Drive, rotation);
    }

private:
    std::string texture_;
    real_t skid_delay_ = 0;
    real_t top_speed_ = 320;
    real_t acceleration_ = 300;
    real_t yaw_rate_ = 0;
    bool braking_ = false;
};

class WheelsUpDriver : public CharacterBody2D {
public:
    WheelsUpDriver() : CharacterBody2D("WheelsUpDriver") {
        motion_mode = MotionMode::Floating;
        set_on_foot(false);
        add_to_group("wheels_up_driver");
    }

    void set_on_foot(bool on_foot) {
        visible = on_foot;
        collision_layer = on_foot ? kLayerPlayer : 0;
        collision_mask = on_foot ? kGroundMask : 0;
        stride_ = 0;
        velocity = {};
    }

    void walk(const Input& input, real_t dt) {
        const real_t forward = std::max(input.get_action_strength("move_up"), input.get_action_strength("accelerate"));
        const real_t reverse = std::max(input.get_action_strength("move_down"), input.get_action_strength("brake"));
        const real_t travel = forward - reverse;
        // Match the car's reverse steering, but allow a stationary pivot.
        constexpr real_t turn_rate = 5 * std::numbers::pi_v<real_t> / 3;
        const real_t steer = get_wheels_up_steering(input) * (travel < 0 ? -1.0f : 1.0f);
        rotation = std::remainder(rotation + steer * turn_rate * dt, 2 * std::numbers::pi_v<real_t>);
        velocity = heading_vector(rotation) * (travel * 120);
        const Vec2 before = position;
        move_and_slide();
        // Four eight-pixel steps per cycle at the normal walking speed.
        const real_t distance = (position - before).length();
        const real_t next = stride_ + distance;
        if (stride_ < 8 && next >= 8) get_tree()->audio().play("res://assets/sfx/wheels-up/step-a.wav", 0.35f);
        if (stride_ < 24 && next >= 24) get_tree()->audio().play("res://assets/sfx/wheels-up/step-b.wav", 0.35f);
        stride_ = distance > 0 ? std::fmod(next, 32.0f) : 0;
    }

protected:
    bool _set(std::string_view key, const Value& value) override {
        if (key == "texture") return value.get(&texture_);
        return CharacterBody2D::_set(key, value);
    }

    void _draw(Canvas& canvas) override {
        constexpr GroundPose cycle[] = {GroundPose::Stand, GroundPose::StepLeft,
                                        GroundPose::Stand, GroundPose::StepRight};
        const auto pose = velocity == Vec2{} ? GroundPose::Stand : cycle[static_cast<int>(stride_ / 8)];
        draw_ground_sprite(canvas, texture_, pose, rotation);
        constexpr Vec2 outline[] = {{12, -6}, {22, 0}, {12, 6}};
        constexpr Vec2 facing[] = {{13, -4}, {20, 0}, {13, 4}};
        canvas.fill_polygon(outline, 3, {23, 28, 32});
        canvas.fill_polygon(facing, 3, kAmber);
    }

private:
    std::string texture_;
    real_t stride_ = 0;
};

class WheelsUpEscape : public Node {
public:
    using Mode = WheelsUpMode;
    enum class Interaction { None, GetOut, SlowDown, ExitBlocked, BoardCar, BoardJet };

    WheelsUpEscape() : Node("WheelsUpEscape") { add_to_group("wheels_up_escape"); }

    bool is_before_flight() const { return car_ && driver_ && jet_ && mode_ != Mode::Jet; }
    bool is_ready_to_start() const { return pursuit_ && pursuit_->get_alert() == WheelsUpPursuit::Alert::Ready; }
    int speed() const { return static_cast<int>(body_->velocity.length() + 0.5f); }
    bool is_walking() const { return mode_ == Mode::Foot; }
    bool needs_neutral_input() const { return wait_for_neutral_; }

    bool at_base() const { return pursuit_ && pursuit_->get_alert() == WheelsUpPursuit::Alert::Base; }
    bool is_near_jet() const { return (get_cockpit_position() - body_->get_global_position()).length() < 240; }

    Vec2 get_guidance() const {
        const Vec2 player = body_->get_global_position();
        if (is_ready_to_start()) return get_car_position() - player;
        if (!at_base() && interaction_ != Interaction::BoardJet) return gate_ - player;
        if (player.x < apron_turn_.x - 48 && player.y > apron_turn_.y - 80) return apron_turn_ - player;
        return get_cockpit_position() - player;
    }

    const char* get_objective() const {
        if (is_ready_to_start()) return "STEAL THE BRUISER";
        if (interaction_ == Interaction::BoardJet) return "BOARD THE STRIX";
        const Vec2 p = body_->get_global_position();
        if (!at_base()) {
            if (p.x > gate_.x - 500 && std::abs(p.y - gate_.y) < 100 && pursuit_ && !pursuit_->has_base_response())
                return "BREAK THROUGH THE BARRIER";
            return "DRIVE TO HALBERD FIELD";
        }
        if (mode_ == Mode::Foot) return "REACH THE STRIX COCKPIT";
        if (p.y > apron_turn_.y - 80) return "TURN NORTH ONTO THE APRON";
        return is_near_jet() ? "PARK NEAR THE STRIX" : "FIND THE STRIX ON THE APRON";
    }

    Interaction get_interaction() const { return interaction_; }
    Vec2 get_car_position() const { return car_->get_global_position(); }
    Vec2 get_cockpit_position() const { return jet_->get_cockpit_position(); }
    bool is_parked_jet() const {
        return mode_ == Mode::Jet && jet_->get_phase() == WheelsUpJet::Phase::Taxi &&
               jet_->get_speed() == 0 && (!pursuit_ || !pursuit_->is_caught());
    }

private:
    Interaction select_interaction(Vec2* exit = nullptr) const {
        if (mode_ == Mode::Car) {
            if (car_->velocity.length() > kExitSpeed) return Interaction::SlowDown;
            for (const real_t side : {-1.0f, 1.0f}) {
                const Vec2 door = car_->get_door_position(side);
                if (is_clear_for_driver(door, kGroundMask)) {
                    if (exit) *exit = door;
                    return Interaction::GetOut;
                }
            }
            return Interaction::ExitBlocked;
        }
        if (mode_ == Mode::Jet) return Interaction::None;
        if (!is_ready_to_start() && can_reach(get_cockpit_position(), kJetBoardRange)) return Interaction::BoardJet;
        if (can_reach(car_->get_door_position(-1), kCarBoardRange) ||
            can_reach(car_->get_door_position(1), kCarBoardRange)) {
            return Interaction::BoardCar;
        }
        return Interaction::None;
    }

protected:
    bool _set(std::string_view key, const Value& value) override {
        if (key == "apron_turn") return value.get(&apron_turn_);
        if (key == "gate_position") return value.get(&gate_);
        return Node::_set(key, value);
    }

    void _ready() override {
        const auto find = [this](const char* group) -> Node* {
            const auto nodes = get_tree()->get_nodes_in_group(group);
            return nodes.empty() ? nullptr : nodes.front();
        };
        car_ = static_cast<WheelsUpCar*>(find("wheels_up_car"));
        driver_ = static_cast<WheelsUpDriver*>(find("wheels_up_driver"));
        jet_ = static_cast<WheelsUpJet*>(find("wheels_up_jet"));
        pursuit_ = static_cast<WheelsUpPursuit*>(find("wheels_up_pursuit"));
        if (!car_ || !driver_ || !jet_) return;
        if (pursuit_) pursuit_->set_gate(gate_);
        driver_->set_on_foot(true);
        body_ = driver_;
        body_->add_to_group("players");
        follow_wheels_up_camera(*body_, {}, 0, true);
        interaction_ = select_interaction();
    }

    void _physics_process(double delta) override {
        if (!body_ || restart_queued_) return;
        const Input& input = get_tree()->input();
        if (input.is_action_just_pressed("restart")) {
            restart_queued_ = true;
            get_tree()->reload_current_scene();
            return;
        }
        if (pursuit_ && pursuit_->is_caught()) return;
        const auto dt = static_cast<real_t>(delta);
        const bool handed_off = input.is_action_just_pressed("interact") && try_interact(input);
        if (!handed_off && wait_for_neutral_ && !movement_held(input)) wait_for_neutral_ = false;
        const bool apply_controls = !handed_off && !wait_for_neutral_;
        if (apply_controls) {
            switch (mode_) {
                case Mode::Car: car_->drive(input, dt); break;
                case Mode::Foot: driver_->walk(input, dt); break;
                case Mode::Jet: jet_->step_flight(input, dt); break;
            }
        }
        if (mode_ != Mode::Jet || !apply_controls) follow_wheels_up_camera(*body_, body_->velocity, dt);
        if (pursuit_ && jet_->get_phase() != WheelsUpJet::Phase::Failed) {
            pursuit_->step_pursuit(body_->get_global_position(), body_->velocity.length(),
                                   mode_, jet_->has_ground_clearance(), dt);
            if (pursuit_->is_caught()) {
                body_->velocity = {};
                wait_for_neutral_ = false;
                interaction_ = Interaction::None;
                return;
            }
        }
        interaction_ = select_interaction();
    }

private:
    bool is_clear_for_driver(Vec2 point, uint32_t mask) const {
        // Query the real driver shape without committing to a body change.
        const Vec2 old_position = driver_->position;
        const uint32_t old_mask = driver_->collision_mask;
        driver_->position = point;  // the run's three bodies are root children
        driver_->collision_mask = mask;
        Contact contact;
        CollisionObject2D* collider = nullptr;
        const bool clear = !get_tree()->physics_space().find_overlap(*driver_, {}, &contact, &collider);
        driver_->position = old_position;
        driver_->collision_mask = old_mask;
        return clear;
    }

    bool can_reach(Vec2 target, real_t range) const {
        const Vec2 from = driver_->get_global_position();
        if ((target - from).length() > range) return false;
        // Only walls matter along this short reach, not the vehicle itself.
        for (int i = 1; i <= 4; ++i) {
            if (!is_clear_for_driver(from + (target - from) * (static_cast<real_t>(i) / 4), kLayerWorld)) return false;
        }
        return true;
    }

    bool try_interact(const Input& input) {
        Vec2 exit;
        switch (select_interaction(&exit)) {
            case Interaction::GetOut:
                car_->park();
                driver_->position = exit;
                driver_->rotation = car_->rotation;
                select_body(Mode::Foot, *driver_, input);
                return true;
            case Interaction::BoardCar:
                select_body(Mode::Car, *car_, input);
                return true;
            case Interaction::BoardJet:
                select_body(Mode::Jet, *jet_, input);
                return true;
            default: return false;
        }
    }

    void select_body(Mode mode, CharacterBody2D& body, const Input& input) {
        if (mode == Mode::Car || mode_ == Mode::Car) get_tree()->audio().play("res://assets/sfx/wheels-up/door.wav", 0.44f);
        body_->remove_from_group("players");
        driver_->set_on_foot(mode == Mode::Foot);
        mode_ = mode;
        body_ = &body;
        body_->add_to_group("players");
        // Walking or driving input held across a handoff must not taxi the jet
        // or move the driver until the player releases the old controls.
        wait_for_neutral_ = movement_held(input);
    }

    WheelsUpCar* car_ = nullptr;
    WheelsUpDriver* driver_ = nullptr;
    WheelsUpJet* jet_ = nullptr;
    WheelsUpPursuit* pursuit_ = nullptr;
    CharacterBody2D* body_ = nullptr;
    Mode mode_ = Mode::Foot;
    Vec2 gate_{};
    Vec2 apron_turn_{};
    Interaction interaction_ = Interaction::None;
    bool wait_for_neutral_ = false;
    bool restart_queued_ = false;
};

class WheelsUpGroundHud : public Node {
public:
    WheelsUpGroundHud() : Node("WheelsUpGroundHud") {}

protected:
    void _ready() override {
        const auto runs = get_tree()->get_nodes_in_group("wheels_up_escape");
        if (!runs.empty()) run_ = static_cast<WheelsUpEscape*>(runs.front());
    }

    void _draw(Canvas& canvas) override {
        if (!run_) return;
        constexpr Color panel{23, 28, 32, 225};
        const InputDevice device = get_tree()->input().active_device();
        if (!run_->is_before_flight()) {
            // The flight HUD takes over immediately, even when walking input is still held.
            if (run_->needs_neutral_input()) {
                canvas.fill_rect({12, 70}, {420, 32}, panel);
                canvas.draw_text({22, 78}, "RELEASE MOVEMENT TO TAXI", kAmber, 2);
            } else if (run_->is_parked_jet()) {
                canvas.fill_rect({12, 70}, {300, 32}, panel);
                draw_prompt_line(canvas, {22, 78}, "HOLD ", prompt_for_action("accelerate", device),
                                 " TO TAXI", 2, kInk, kAmber);
            }
            return;
        }
        using Interaction = WheelsUpEscape::Interaction;
        const Vec2 view = get_tree()->viewport_size;
        const auto action = run_->get_interaction();
        const auto interact = prompt_for_action("interact", device);
        const Vec2 origin = get_tree()->get_canvas_transform().origin;
        const Vec2 car = run_->get_car_position() + origin;
        const Vec2 cockpit = run_->get_cockpit_position() + origin;
        if (run_->is_walking() && run_->at_base()) {
            constexpr Color outline{23, 28, 32};
            canvas.stroke_circle(cockpit, 13, outline);
            canvas.stroke_circle(cockpit, 14, kAmber);
            if (action == Interaction::BoardJet) canvas.stroke_circle(cockpit, 15, kAmber);
        }
        // Keep the target in sight on approach. Only show a live button
        // when the same reach check that handles the press has succeeded.
        const bool jet = action == Interaction::BoardJet || (run_->is_walking() && run_->at_base());
        const bool exit = action == Interaction::GetOut && run_->at_base() && run_->is_near_jet();
        if (run_->is_ready_to_start() || jet || exit) {
            const bool available = exit || action == (jet ? Interaction::BoardJet : Interaction::BoardCar);
            const Vec2 target = jet ? cockpit : car;
            const auto glyph = available ? interact : PromptGlyph{};
            const char* label = available ? (exit ? " GET OUT" : " GET IN") : (jet ? "COCKPIT" : "BRUISER");
            const real_t width = measure_prompt_line("", glyph, label, 2) + 20;
            const Vec2 pos = target - Vec2{width / 2, 76};
            if (pos.x >= 12 && pos.x + width <= view.x - 12 && pos.y >= 64 && pos.y < view.y - 110) {
                canvas.fill_rect(pos, {width, 32}, panel);
                canvas.stroke_rect(pos, {width, 32}, available ? kAmber : kInk);
                draw_prompt_line(canvas, pos + Vec2{10, 8}, "", glyph, label, 2, kInk, kAmber);
                const Vec2 pointer[] = {target + Vec2{-6, -44}, target + Vec2{6, -44}, target + Vec2{0, -36}};
                canvas.fill_polygon(pointer, 3, kAmber);
            }
        }

        canvas.fill_rect({12, 12}, {view.x - 24, 50}, panel);
        canvas.draw_text({22, 19}, run_->is_walking() ? "ON FOOT" :
                         run_->at_base() ? "HALBERD FIELD / BRUISER" : "PORT CALLOWAY / BRUISER", kAmber);
        if (!run_->is_walking()) canvas.draw_text({view.x - 152, 19}, "SPD " + std::to_string(run_->speed()), kInk);
        canvas.draw_text({22, 37}, run_->get_objective(), kInk, 2);
        const Vec2 direction = run_->get_guidance().normalized();
        const Vec2 side{-direction.y, direction.x};
        const Vec2 center{view.x - 40, 37};
        const Vec2 arrow[] = {center + direction * 13, center - direction * 9 + side * 8,
                              center - direction * 9 - side * 8};
        canvas.fill_polygon(arrow, 3, kAmber);

        const real_t y = view.y - 75;
        canvas.fill_rect({12, y}, {view.x - 24, 50}, panel);
        if (run_->is_ready_to_start() && action == Interaction::None) {
            draw_prompt_line(canvas, {22, y + 10}, "HOLD ", prompt_for_action("accelerate", device),
                             " TO WALK", 2, kInk, kAmber);
        } else if (run_->needs_neutral_input() && !run_->is_walking()) {
            canvas.draw_text({22, y + 10}, "RELEASE MOVEMENT TO DRIVE", kAmber, 2);
        } else if (!run_->at_base() && action == Interaction::GetOut && run_->speed() == 0) {
            draw_prompt_line(canvas, {22, y + 10}, "HOLD ", prompt_for_action("accelerate", device),
                             " TO DRIVE", 2, kInk, kAmber);
        } else {
            switch (action) {
                case Interaction::GetOut: draw_prompt_line(canvas, {22, y + 10}, "GET OUT ", interact, "", 2, kInk, kAmber); break;
                case Interaction::BoardCar: draw_prompt_line(canvas, {22, y + 10}, "GET IN BRUISER ", interact, "", 2, kInk, kAmber); break;
                case Interaction::BoardJet: draw_prompt_line(canvas, {22, y + 10}, "GET IN STRIX ", interact, "", 2, kInk, kAmber); break;
                case Interaction::SlowDown: canvas.draw_text({22, y + 10}, "SLOW TO GET OUT", kInk, 2); break;
                case Interaction::ExitBlocked: canvas.draw_text({22, y + 10}, "EXIT BLOCKED", kInk, 2); break;
                case Interaction::None: break;
            }
        }
        if (run_->needs_neutral_input() && run_->is_walking()) {
            canvas.draw_text({22, y + 34}, "RELEASE MOVEMENT TO TAKE CONTROL", kAmber);
        } else {
            const bool walking = run_->is_walking();
            const auto throttle = prompt_for_action("accelerate", device);
            const auto brake = prompt_for_action("brake", device);
            const bool pad = device == InputDevice::Gamepad;
            const char* steering = walking ? (pad ? "STICK TURN" : "LEFT/RIGHT TURN")
                                           : (pad ? "STICK STEER" : "LEFT/RIGHT STEER");
            canvas.draw_text({22, y + 34}, steering, kInk);
            draw_prompt_line(canvas, {164, y + 34}, walking ? "FORWARD " : "THROTTLE ", throttle, "", 1, kInk, kAmber);
            draw_prompt_line(canvas, {300, y + 34}, walking ? "BACK UP " : "BRAKE ", brake, "", 1, kInk, kAmber);
        }
        draw_prompt_line(canvas, {view.x - 156, y + 10}, "RETRY ", prompt_for_action("restart", device),
                         "", 1, kInk, kAmber);
    }

private:
    const WheelsUpEscape* run_ = nullptr;
};

}  // namespace

void register_wheels_up_escape_types(NodeRegistry& registry) {
    registry.add<WheelsUpEscape>("WheelsUpEscape");
    registry.add<WheelsUpTown>("WheelsUpTown");
    registry.add<WheelsUpHangar>("WheelsUpHangar");
    registry.add<WheelsUpRoad>("WheelsUpRoad");
    registry.add<WheelsUpCar>("WheelsUpCar");
    registry.add<WheelsUpDriver>("WheelsUpDriver");
    registry.add<WheelsUpGroundHud>("WheelsUpGroundHud");
}

}  // namespace pocket
