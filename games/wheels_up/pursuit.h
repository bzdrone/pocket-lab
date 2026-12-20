#pragma once

#include <array>

#include "engine/node.h"
#include "features/navigation.h"

namespace pocket {

class WheelsUpPursuer;
class WheelsUpTown;
class Canvas;

enum class WheelsUpMode { Car, Foot, Jet };

// Pursuit follows the active target and owns the capture meter across handoffs.
class WheelsUpPursuit : public Node {
public:
    enum class Alert { Ready, City, Base, Clear, Caught };

    WheelsUpPursuit();
    void set_gate(Vec2 gate);
    void draw_map(Canvas& canvas) const;
    const char* warning() const { return warning_; }
    bool audible() const { return audible_; }
    void step_pursuit(Vec2 target, real_t speed, WheelsUpMode mode, bool clear_of_ground, real_t dt);

    int cruiser_count() const { return active_; }
    Alert get_alert() const { return alert_; }
    Vec2 gate_position() const { return gate_; }
    real_t impact_y() const { return impact_y_; }
    bool has_base_response() const { return base_started_; }
    bool shows_base_alarm() const { return alarm_time_ > 0; }
    bool is_caught() const { return alert_ == Alert::Caught; }
    bool is_jeep_active() const { return alert_ == Alert::Base && dispatch_left_ <= 0; }
    double get_dispatch_seconds() const { return dispatch_left_; }
    real_t get_capture_fraction() const { return static_cast<real_t>(capture_fraction_); }

protected:
    bool _set(std::string_view key, const Value& value) override;
    void _ready() override;

private:
    void stop_units();
    std::array<WheelsUpPursuer*, 3> police_{};
    WheelsUpTown* town_ = nullptr;
    RoadGraph roads_;
    Vec2 player_{};
    const char* warning_ = nullptr;
    bool audible_ = false;
    int active_ = 0;
    WheelsUpPursuer* jeep_ = nullptr;
    Vec2 gate_{};
    Alert alert_ = Alert::Ready;
    real_t alarm_time_ = 0;
    real_t mp_delay_ = 3;
    double dispatch_left_ = 0;
    real_t car_seconds_ = 1.6f;
    real_t foot_seconds_ = 4;
    real_t jet_seconds_ = 5;
    double capture_fraction_ = 0;
    WheelsUpMode previous_mode_ = WheelsUpMode::Foot;
    bool used_base_exit_ = false;
    real_t impact_y_ = 0;
    bool base_started_ = false;
};

}  // namespace pocket
