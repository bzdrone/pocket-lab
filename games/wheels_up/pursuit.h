#pragma once

#include <array>

#include "engine/node.h"

namespace pocket {

class WheelsUpPursuer;

// Knows the route and response zones, not which body the player occupies.
class WheelsUpPursuit : public Node {
public:
    enum class Alert { Ready, City, Base, Clear, Caught };

    WheelsUpPursuit();
    void set_city_route(Vec2 first_turn, Vec2 second_turn, Vec2 gate);
    void step_pursuit(Vec2 target, real_t speed, bool on_foot, bool clear_of_ground, real_t dt);

    Alert get_alert() const { return alert_; }
    Vec2 gate_position() const { return gate_; }
    real_t impact_y() const { return impact_y_; }
    bool has_base_response() const { return base_started_; }
    bool shows_base_alarm() const { return alarm_time_ > 0; }
    bool is_caught() const { return alert_ == Alert::Caught; }
    real_t get_capture_fraction() const;

protected:
    void _ready() override;

private:
    WheelsUpPursuer* cruiser_ = nullptr;
    WheelsUpPursuer* jeep_ = nullptr;
    std::array<Vec2, 4> city_route_{};
    Vec2 gate_{};
    Alert alert_ = Alert::Ready;
    real_t alarm_time_ = 0;
    real_t capture_time_ = 0;
    real_t impact_y_ = 0;
    bool base_started_ = false;
};

}  // namespace pocket
