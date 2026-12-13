#pragma once

#include <string>

#include "engine/physics/character_body_2d.h"

namespace pocket {

class Input;
class WheelsUpJet;

real_t get_wheels_up_steering(const Input& input);
void follow_wheels_up_camera(Node2D& body, Vec2 velocity, real_t delta, bool snap = false);

class WheelsUpField : public Node2D {
public:
    WheelsUpField();

    bool is_on_runway(Vec2 point) const;
    bool is_in_takeoff_lane(Vec2 point) const;
    bool is_in_field(Vec2 point) const;
    bool is_over_landmark(Vec2 point) const;
    Vec2 get_landmark_position() const { return get_global_position() + landmark_; }

protected:
    bool _set(std::string_view key, const Value& value) override;
    void _ready() override;
    void _draw(Canvas& canvas) override;

private:
    const WheelsUpJet* jet_ = nullptr;
    Vec2 size_{};
    Vec2 runway_origin_{};
    Vec2 runway_size_{};
    Vec2 apron_origin_{};
    Vec2 apron_size_{};
    real_t taxiway_x_ = 0;
    Vec2 landmark_{};
    real_t landmark_radius_ = 0;
};

// A flight test body, not a pilot or seat assignment. Altitude changes
// ground clearance, not the planar dimensions of this body.
class WheelsUpJet : public CharacterBody2D {
public:
    enum class Phase { Taxi, Flying, Finished, Failed };

    WheelsUpJet();

    bool is_practice() const { return practice_; }
    Phase get_phase() const { return phase_; }
    real_t get_burner() const { return burner_; }
    real_t get_speed() const { return speed_; }
    real_t get_altitude() const { return altitude_; }
    real_t get_heading() const { return heading_; }
    bool has_ground_clearance() const;
    bool is_lined_up() const;
    Vec2 get_cockpit_position() const;
    // A managed jet advances only when the escape run assigns it input.
    void step_flight(const Input& input, real_t delta);
    static constexpr real_t takeoff_speed = 245;

protected:
    bool _set(std::string_view key, const Value& value) override;
    void _ready() override;
    void _physics_process(double delta) override;
    void _draw(Canvas& canvas) override;

private:
    void reset_flight();

    std::string jet_texture_;
    std::string burner_texture_;
    bool practice_ = true;

    const WheelsUpField* field_ = nullptr;
    Vec2 spawn_{};
    real_t spawn_heading_degrees_ = 0;
    uint32_t ground_layer_ = 0;
    uint32_t ground_mask_ = 0;
    Phase phase_ = Phase::Taxi;
    real_t heading_ = 0;
    real_t speed_ = 0;
    real_t altitude_ = 0;
    real_t bank_ = 0;
    real_t burner_ = 0;
};

}  // namespace pocket
