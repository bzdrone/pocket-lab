#pragma once

#include "engine/physics/character_body_2d.h"

namespace pocket {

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
    void _draw(Canvas& canvas) override;

private:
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

    Phase get_phase() const { return phase_; }
    real_t get_speed() const { return speed_; }
    real_t get_altitude() const { return altitude_; }
    real_t get_heading() const { return heading_; }
    bool has_ground_clearance() const;
    bool is_lined_up() const;
    static constexpr real_t takeoff_speed = 245;

protected:
    bool _set(std::string_view key, const Value& value) override;
    void _ready() override;
    void _physics_process(double delta) override;
    void _draw(Canvas& canvas) override;

private:
    void reset_flight();
    void update_camera(real_t delta, bool snap);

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
