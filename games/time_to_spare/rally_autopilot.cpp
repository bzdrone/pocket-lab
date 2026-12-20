#include "games/time_to_spare/rally_autopilot.h"

#include <algorithm>
#include <cmath>

#include "engine/scene_tree.h"
#include "features/multiplayer.h"
#include "games/time_to_spare/time_to_spare.h"

namespace pocket {
namespace {

constexpr int kTapDownFrames = 6;  // about 100 ms held, then as long released
constexpr real_t kWaypointSpacing = 30;
constexpr real_t kTurnKey = 0.25f;  // below this the keys stay up

PathFollowConfig car_follow_config() {
    PathFollowConfig config;
    config.waypoint_radius = 36;  // a car turns wide
    config.arrival_radius = 20;
    config.slow_radius = 0;       // the finish is a line, not a stop
    config.pivot_angle = 0.9f;    // lift off only in sharp bends
    config.turn_gain = 4;
    config.stuck_timeout = 2.5;
    config.progress_epsilon = 2;
    return config;
}

}  // namespace

RallyAutopilot::RallyAutopilot() : Node("RallyAutopilot"), follower_(car_follow_config()) {}

void RallyAutopilot::_process(double delta) {
    SceneTree* tree = get_tree();
    auto* stage = static_cast<RallyStage*>(get_parent());
    if (!tree || !tree->autoplay || !stage) return;
    const int phase = static_cast<int>(stage->get_phase());
    if (phase != last_phase_) {
        last_phase_ = phase;
        phase_time_ = 0;
        shopped_ = false;
        waited_ = 0;
        release_controls();
    }
    phase_time_ += delta;
    switch (stage->get_phase()) {
        case RallyStage::Phase::Racing: drive(*stage, delta); break;
        case RallyStage::Phase::ServicePark: service(*stage, delta); break;
        default: finish(*stage, delta); break;
    }
}

void RallyAutopilot::drive(RallyStage& stage, double delta) {
    const RallyCourse* course = find_rally_course(get_tree());
    const RallyCar* car = stage.get_local_car();
    if (!course || !car) return;
    // Plan along the stage from where the car is, on each new stage and
    // whenever the follower loses the line.
    const MoveStatus status = follower_.get_status();
    if (path_stage_ != course->get_stage() || status == MoveStatus::Blocked || status == MoveStatus::Idle) {
        NavPath path;
        path.reachable = true;
        for (real_t d = car->get_course_distance() + kWaypointSpacing; d < course->get_length();
             d += kWaypointSpacing) {
            path.waypoints.push_back(course->sample_distance(d).position);
        }
        path.waypoints.push_back(course->sample_distance(course->get_length()).position);
        follower_.set_path(path, car->position);
        path_stage_ = course->get_stage();
    }
    const SteeringCommand command = follower_.step(car->position, car->get_heading(), delta);
    const bool moving = follower_.get_status() == MoveStatus::Moving;
    hold("accelerate", moving && command.drive > 0);
    hold("move_left", moving && command.turn < -kTurnKey);
    hold("move_right", moving && command.turn > kTurnKey);
}

void RallyAutopilot::service(RallyStage& stage, double delta) {
    if (phase_time_ < 1.5 || stage.is_local_ready()) return;  // read the menu first
    if (tapping_ && tap(tapping_)) return;
    // Fit the next surface's tyre if it is owned or affordable, then READY.
    const RallyCourse* course = find_rally_course(get_tree());
    const RallyCar* car = stage.get_local_car();
    int target = RallyStage::kReadyItem;
    if (course && car && !shopped_) {
        const TyreKind want = get_recommended_tyre(RallyCourse::get_stage_material(course->get_stage() + 1));
        const int item = static_cast<int>(want);
        if (car->get_tyre() == want) {
            shopped_ = true;
        } else if (stage.owns_tyre(want) || stage.get_bank() >= RallyStage::get_item_price(item)) {
            target = item;
        } else {
            shopped_ = true;
        }
    }
    if (target != RallyStage::kReadyItem && stage.get_shop_selection() == target && waited_ > 0) {
        // Chosen: wait for the host's answer to show on the car.
        waited_ += delta;
        if (waited_ > 1.5) shopped_ = true;
        return;
    }
    const int selection = stage.get_shop_selection();
    if (selection != target) {
        const int down = (target - selection + RallyStage::kShopItems) % RallyStage::kShopItems;
        tapping_ = down <= RallyStage::kShopItems / 2 ? "move_down" : "move_up";
        tap(tapping_);
        return;
    }
    tapping_ = "ui_accept";
    tap(tapping_);
    if (target != RallyStage::kReadyItem) waited_ = delta;
}

void RallyAutopilot::finish(RallyStage& stage, double /*delta*/) {
    // The standings, read for a while; then back to the room, or in solo
    // play a new rally.
    if (phase_time_ < 5) return;
    const bool networked = stage.is_networked();
    if (!tapping_) tapping_ = networked ? "ui_accept" : "restart";
    if (!tap(tapping_)) phase_time_ = 0;  // tap again later if nothing happened
}

bool RallyAutopilot::tap(const char* action) {
    SceneTree* tree = get_tree();
    ++tap_frames_;
    if (tap_frames_ <= kTapDownFrames) {
        tree->input().press(action);
        return true;
    }
    tree->input().release(action);
    if (tap_frames_ < 2 * kTapDownFrames) return true;
    tap_frames_ = 0;
    tapping_ = nullptr;
    return false;
}

void RallyAutopilot::hold(const char* action, bool down) {
    Input& input = get_tree()->input();
    if (input.is_action_pressed(action) != down) input.set_action_strength(action, down ? 1.0f : 0.0f);
}

void RallyAutopilot::release_controls() {
    for (const char* action : {"accelerate", "move_left", "move_right", "move_up", "move_down", "ui_accept", "restart"}) {
        hold(action, false);
    }
    tapping_ = nullptr;
    tap_frames_ = 0;
}

}  // namespace pocket
