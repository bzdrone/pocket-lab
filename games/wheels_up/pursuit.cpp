#include "games/wheels_up/pursuit.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <numbers>

#include "engine/canvas.h"
#include "engine/input_prompts.h"
#include "engine/physics/character_body_2d.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "game/common.h"
#include "game/scenes.h"
#include "games/wheels_up/ground_sprite.h"
#include "games/wheels_up/town.h"

namespace pocket {
namespace {

constexpr real_t kCaptureRadius = 54;
constexpr real_t kSlowTarget = 76;
constexpr real_t kGateBuffer = 28;
constexpr real_t kGateHalfGap = 60;
constexpr Color kInk{237, 234, 211};
constexpr Color kAmber{255, 206, 86};
constexpr Color kRed{248, 94, 72};

enum class Profile { Trail, Cross, Block };
struct PoliceProfile {
    real_t reaction, commitment, signal, acceleration;
    int flash;
};

constexpr PoliceProfile kProfiles[] = {
    {0.45f, 0.80f, 0, 225, 12},
    {0.40f, 0.70f, 0.55f, 235, 8},
    {0.30f, 0.60f, 0.50f, 255, 6}
};
}  // namespace

class WheelsUpPursuer : public CharacterBody2D {
public:
    WheelsUpPursuer() : CharacterBody2D("WheelsUpPursuer") {
        motion_mode = MotionMode::Floating;
        collision_layer = kLayerEnemy;
        collision_mask = kLayerWorld | kLayerPlayer | kLayerEnemy;
    }

    bool dispatched() const { return phase_ != Phase::Waiting; }
    const char* warning() const {
        if (phase_ != Phase::Signal && phase_ != Phase::Crossing) return nullptr;
        if (profile_ == Profile::Block) return direction_ > 0 ? "BLOCK FROM NORTH" : "BLOCK FROM SOUTH";
        return direction_ > 0 ? "CROSS FROM NORTH" : "CROSS FROM SOUTH";
    }

    void pursue(const RoadGraph& roads, const WheelsUpTown& town, Vec2 target, Vec2 motion, Vec2 gate, real_t dt) {
        const auto& tuning = profile_settings();
        const Vec2 here = get_global_position();
        // Each driver gets delayed observations, including the turn that fooled it.
        reports_.push_back({target, motion});
        if (reports_.size() * dt <= tuning.reaction) {
            if (profile_ == Profile::Trail) phase_ = Phase::Follow;
            return;
        }
        const auto seen = reports_.front();
        reports_.pop_front();
        if (phase_ == Phase::Waiting) {
            choose_entry(town, here, seen);
            if (phase_ == Phase::Waiting) return;
        }
        remaining_ -= dt;
        if (phase_ == Phase::Signal) {
            siren_ = true;
            flash_ticks_ = 5;
            rotation = direction_ * std::numbers::pi_v<real_t> / 2;
            if (remaining_ > 0) return;
            phase_ = Phase::Crossing;
            remaining_ = (aim_ - here).length() / std::max(1.0f, top_speed_) + top_speed_ / (2 * tuning.acceleration)
                         + tuning.commitment;
        }
        if (phase_ == Phase::Crossing && remaining_ > 0) {
            drive_toward(aim_, gate.x, dt, top_speed_, 5);
            return;
        }
        phase_ = Phase::Follow;
        if (remaining_ <= 0) {
            remaining_ = tuning.commitment;
            // An observation is already old. Project into the next decision
            // period, leaving a little following distance at cruising speed.
            Vec2 goal = seen.pos + seen.motion * (tuning.reaction + tuning.commitment - 0.25f);
            if (seen.pos.x >= gate.x - 20) {
                const real_t lane = profile_ == Profile::Trail ? 0 : (profile_ == Profile::Cross ? -42 : 42);
                goal = gate + Vec2{-kGateBuffer - 6, lane};
            }
            route_ = find_path(roads, roads.find_nearest_node(here), roads.find_nearest_node(goal));
            next_ = 1;
            aim_ = route_.waypoints.empty() ? here : route_.waypoints.back();
            if ((aim_ - goal).length() < 90) aim_ = goal;
        }
        while (next_ < route_.waypoints.size() && (route_.waypoints[next_] - here).length() < 55) ++next_;
        Vec2 waypoint = next_ < route_.waypoints.size() ? route_.waypoints[next_] : aim_;
        // Slow before a street corner, rather than clipping the building.
        real_t limit = top_speed_;
        const real_t seen_speed = seen.motion.length();
        if (seen_speed > kSlowTarget && (seen.pos - here).dot(seen.motion) > 0) {
            const real_t estimated_gap = (seen.pos + seen.motion * tuning.reaction - here).length();
            const real_t spacing = profile_ == Profile::Trail ? 116 : 78;
            limit = std::min(limit, std::max(0.0f, seen_speed + (estimated_gap - spacing) * 1.6f));
        }
        if (next_ + 1 < route_.waypoints.size()) {
            const Vec2 after = route_.waypoints[next_ + 1] - waypoint;
            if ((waypoint - here).normalized().dot(after.normalized()) < 0.8f) limit = std::min(limit, 130.0f);
        }
        drive_toward(waypoint, gate.x, dt, limit, tuning.flash);
    }

    void idle() {
        velocity = {};
        siren_ = false;
    }

    void drive_toward(Vec2 target, real_t gate_x, real_t dt, real_t speed_limit, int flash_ticks) {
        siren_ = true;
        flash_ticks_ = flash_ticks;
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
        const real_t goal_speed = std::min({distance * 5, top_speed_, speed_limit}) * alignment;
        const real_t speed = velocity.length();
        const real_t acceleration = military_ ? 270 : profile_settings().acceleration;
        const real_t next_speed = speed + std::clamp(goal_speed - speed, -480 * dt, acceleration * dt);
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
        if (key == "profile") {
            std::string name;
            if (!value.get(&name)) return false;
            if (name == "trail") profile_ = Profile::Trail;
            else if (name == "cross") profile_ = Profile::Cross;
            else if (name == "block") profile_ = Profile::Block;
            else return false;
            return true;
        }
        if (key == "military") return value.get(&military_);
        if (key == "top_speed") return value.get(&top_speed_);
        return CharacterBody2D::_set(key, value);
    }

    void _draw(Canvas& canvas) override {
        const auto tick = get_tree()->get_physics_tick();
        const bool red_tick = (tick / flash_ticks_) % 2 == 0;
        const Color other = military_ ? Color{255, 190, 75} : Color{85, 159, 255};
        if (siren_) {
            Color glow = red_tick ? kRed : other;
            glow.a = 52;
            canvas.fill_circle({}, 30, glow);
        }
        if (warning() && siren_) {
            // The body points along the announced crossing even while stopped.
            for (unsigned i = 0; i < 3; ++i) {
                const real_t x = 28.0f + 15 * i;
                const Color color = (tick / 6) % 3 == i ? kInk : kAmber;
                const Vec2 arrow[] = {{x, -6}, {x + 8, 0}, {x, 6}};
                canvas.fill_polygon(arrow, 3, color);
            }
        }
        GroundPose pose = military_ ? GroundPose::JeepOff : GroundPose::CruiserOff;
        if (siren_) {
            if (military_) pose = red_tick ? GroundPose::JeepRed : GroundPose::JeepAmber;
            else pose = red_tick ? GroundPose::CruiserRed : GroundPose::CruiserBlue;
        }
        draw_ground_sprite(canvas, texture_, pose, rotation);
    }

private:
    enum class Phase { Waiting, Signal, Crossing, Follow };
    const PoliceProfile& profile_settings() const { return kProfiles[static_cast<int>(profile_)]; }
    struct Report { Vec2 pos, motion; };

    void choose_entry(const WheelsUpTown& town, Vec2 here, const Report& seen) {
        const auto& tuning = profile_settings();
        // Both reserves start on north-south streets. Compare arrival
        // times at the crossing on the driver's current east-west road.
        const Vec2 crossing = town.crossing({here.x, seen.pos.y});
        const real_t dy = crossing.y - here.y;
        const real_t dx = crossing.x - seen.pos.x;
        const real_t eta = std::abs(seen.motion.x) > 60 ? dx / seen.motion.x : -1;
        const real_t ramp = top_speed_ / tuning.acceleration;
        const real_t distance = std::abs(dy);
        const real_t travel = 2 * distance <= ramp * top_speed_
            ? std::sqrt(2 * distance / tuning.acceleration)
            : distance / std::max(1.0f, top_speed_) + ramp / 2;
        // Cross slightly early so a driver holding speed gets a near miss.
        const real_t launch = tuning.reaction + tuning.signal + travel +
                              (profile_ == Profile::Cross ? 0.24f : 0.0f);
        if (std::abs(crossing.x - here.x) < 5 && std::abs(crossing.y - seen.pos.y) < 60 &&
            std::abs(dy) > 60 && eta > 0 && eta <= launch && eta >= launch - 0.65f) {
            phase_ = Phase::Signal;
            remaining_ = tuning.signal;
            direction_ = dy > 0 ? 1 : -1;
            // Fix the destination now. A brake, swerve or turn can beat it.
            aim_ = crossing + Vec2{0, direction_ * (profile_ == Profile::Block ? -20.0f : 134.0f)};
        } else if ((seen.pos - here).length() < 260 || seen.pos.x > here.x + 80) {
            phase_ = Phase::Follow;
        }

    }

    std::deque<Report> reports_;
    Profile profile_ = Profile::Trail;
    Phase phase_ = Phase::Waiting;
    real_t remaining_ = 0;
    real_t direction_ = 0;
    Vec2 aim_{};
    NavPath route_;
    size_t next_ = 0;
    std::string texture_;
    real_t top_speed_ = 155;
    bool military_ = false;
    int flash_ticks_ = 9;
    bool siren_ = false;
};

WheelsUpPursuit::WheelsUpPursuit() : Node("WheelsUpPursuit") {
    add_to_group("wheels_up_pursuit");
}

bool WheelsUpPursuit::_set(std::string_view key, const Value& value) {
    if (key == "mp_delay") return value.get(&mp_delay_) && mp_delay_ >= 0;
    if (key == "car_capture_seconds") return value.get(&car_seconds_) && car_seconds_ > 0;
    if (key == "foot_capture_seconds") return value.get(&foot_seconds_) && foot_seconds_ > 0;
    if (key == "jet_capture_seconds") return value.get(&jet_seconds_) && jet_seconds_ > 0;
    return Node::_set(key, value);
}

void WheelsUpPursuit::_ready() {
    Node* scene = get_parent();
    police_ = {static_cast<WheelsUpPursuer*>(scene->get_node("Cruiser")),
               static_cast<WheelsUpPursuer*>(scene->get_node("Backup")),
               static_cast<WheelsUpPursuer*>(scene->get_node("Interceptor"))};
    jeep_ = static_cast<WheelsUpPursuer*>(scene->get_node("Jeep"));
}

void WheelsUpPursuit::stop_units() {
    for (auto* unit : police_) {
        if (unit) unit->idle();
    }
    jeep_->idle();
}

void WheelsUpPursuit::set_gate(Vec2 gate) {
    gate_ = gate;
    town_ = static_cast<WheelsUpTown*>(get_parent()->get_node("Town"));
    if (!town_) return;
    roads_.clear();
    const Vec2 start = town_->get_global_position();
    const real_t block = town_->spacing();
    // Intermediate nodes let a cruiser join a road mid-block.
    auto connect = [&](int a, int b) {
        const Vec2 from = roads_.get_node_position(a);
        const Vec2 line = roads_.get_node_position(b) - from;
        const int pieces = static_cast<int>(std::ceil(line.length() / 130));
        for (int i = 1; i < pieces; ++i) {
            const int mid = roads_.add_node(from + line * (static_cast<real_t>(i) / pieces));
            roads_.add_bidirectional_edge(a, mid);
            a = mid;
        }
        roads_.add_bidirectional_edge(a, b);
    };
    const int width = town_->columns();
    for (int y = 0; y < town_->rows(); ++y)
        for (int x = 0; x < width; ++x)
            roads_.add_node(start + Vec2{x * block, y * block});
    for (int y = 0; y < town_->rows(); ++y) {
        for (int x = 0; x < width; ++x) {
            const int id = y * width + x;
            if (x) connect(id - 1, id);
            if (y) connect(id - width, id);
        }
    }
    const int exit = roads_.find_nearest_node(gate);
    connect(exit, roads_.add_node(gate - Vec2{kGateBuffer + 6, 0}));
    roads_.rebuild_components();
}

void WheelsUpPursuit::draw_map(Canvas& canvas) const {
    if (!town_) return;
    const Vec2 origin{26, 86};
    const Vec2 start = town_->get_global_position();
    const real_t scale = 166 / (gate_.x - start.x);
    const real_t pitch = town_->spacing() * scale;
    const real_t w = (town_->columns() - 1) * pitch;
    const real_t h = (town_->rows() - 1) * pitch;
    const Color road{140, 156, 168};
    canvas.fill_rect(origin - Vec2{14, 16}, {196, h + 32}, {15, 23, 32, 220});
    for (int x = 0; x < town_->columns(); ++x)
        canvas.fill_rect(origin + Vec2{x * pitch, 0}, {2, h}, road);
    for (int y = 0; y < town_->rows(); ++y)
        canvas.fill_rect(origin + Vec2{0, y * pitch}, {w + 2, 2}, road);
    const Vec2 exit = origin + (gate_ - start) * scale;
    canvas.fill_rect({origin.x + w, exit.y}, {166 - w, 2}, road);
    canvas.fill_rect(exit - Vec2{2, 4}, {5, 10}, kAmber);
    auto mark = [&](Vec2 p, Color color, real_t radius) {
        Vec2 dot = (p - start) * scale;
        dot.x = std::clamp(dot.x, -9.0f, 166.0f);
        dot.y = std::clamp(dot.y, -10.0f, h + 10);
        canvas.fill_circle(origin + dot, radius + 1, {14, 20, 26});
        canvas.fill_circle(origin + dot, radius, color);
    };
    for (auto* unit : police_) if (unit && unit->dispatched()) mark(unit->get_global_position(), kRed, 3);
    mark(player_, kInk, 4);
}

void WheelsUpPursuit::step_pursuit(Vec2 target, real_t speed, WheelsUpMode mode,
                                 bool clear_of_ground, real_t dt) {
    if (!police_[0] || !jeep_ || is_caught() || dt <= 0) return;
    const Vec2 change = target - player_;
    const Vec2 motion = alert_ == Alert::Ready ? Vec2{} : change.normalized() * speed;
    player_ = target;
    const bool on_foot = mode == WheelsUpMode::Foot;
    if (alert_ == Alert::Ready && on_foot) return;
    const bool exited_car = previous_mode_ == WheelsUpMode::Car && on_foot;
    const bool boarded_jet = previous_mode_ != WheelsUpMode::Jet && mode == WheelsUpMode::Jet;
    previous_mode_ = mode;
    alarm_time_ = std::max(0.0f, alarm_time_ - dt);
    dispatch_left_ = std::max(0.0, dispatch_left_ - dt);
    if (clear_of_ground) {
        alert_ = Alert::Clear;
        capture_fraction_ = 0;
        alarm_time_ = 0;
        stop_units();
        return;
    }

    // Break on bumper contact, before the centre of the car reaches the boom.
    const real_t reach = on_foot ? 7.0f : 20.0f;
    const bool inside = target.x + reach >= gate_.x;
    if (inside && !base_started_ && std::abs(target.y - gate_.y) <= kGateHalfGap) {
        base_started_ = true;
        impact_y_ = target.y - gate_.y;
        // One alarm starts both clocks. The jeep still has to drive from its post.
        alarm_time_ = 2.0f;
        dispatch_left_ = mp_delay_;
        get_tree()->audio().play("res://assets/sfx/wheels-up/gate-crash.wav", 0.62f);
    }
    const bool base_active = inside && base_started_;
    const Alert next_alert = base_active ? Alert::Base : Alert::City;
    // Give each mission handoff a fresh window once. Repeated door use
    // preserves the filled fraction while a pursuer stays in reach.
    const bool first_exit = base_active && exited_car && !used_base_exit_;
    if (first_exit) used_base_exit_ = true;
    if (next_alert != alert_ || first_exit || boarded_jet) capture_fraction_ = 0;
    alert_ = next_alert;
    active_ = 0;
    warning_ = nullptr;
    bool in_reach = false;
    bool nearby = false;
    for (auto* unit : police_) {
        if (!unit || !town_) continue;
        unit->pursue(roads_, *town_, target, motion, gate_, dt);
        if (!unit->dispatched()) continue;
        ++active_;
        if (unit->warning()) warning_ = unit->warning();
        const real_t gap = (target - unit->get_global_position()).length();
        if (gap < (audible_ ? 480 : 370)) nearby = true;
        if (!inside && gap <= kCaptureRadius) in_reach = true;
    }
    audible_ = nearby;
    if (is_jeep_active()) {
        const Vec2 goal{std::max(target.x, gate_.x + kGateBuffer), target.y};
        jeep_->drive_toward(goal, gate_.x, dt, 242, 7);
        in_reach = (target - jeep_->get_global_position()).length() <= kCaptureRadius;
    } else {
        jeep_->idle();
    }

    if (in_reach && (on_foot || speed < kSlowTarget)) {
        const double seconds = on_foot ? foot_seconds_ :
                               mode == WheelsUpMode::Jet ? jet_seconds_ : car_seconds_;
        capture_fraction_ += dt / seconds;
        if (capture_fraction_ >= 1) {
            capture_fraction_ = 1;
            alert_ = Alert::Caught;
            stop_units();
        }
    } else {
        capture_fraction_ = 0;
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
        if (alert == Alert::City) pursuit_->draw_map(canvas);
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
        const bool city = alert == Alert::City;
        const bool intercept = city && pursuit_->warning();
        if (city && !pursuit_->audible()) title = "PULLING AWAY";
        if (intercept) title = pursuit_->warning();
        const bool waiting = alert == Alert::Base && !pursuit_->is_jeep_active();
        if (waiting) title = "BASE ALERT";
        if (alert == Alert::Clear) title = "CLEAR OF PURSUIT";
        canvas.fill_rect(origin, {230, capture > 0 ? 50.0f : 29.0f}, panel);
        canvas.draw_text(origin + Vec2{10, 8}, title, alarm || intercept ? kRed : kAmber, 1);
        if (waiting) {
            const int seconds = static_cast<int>(std::ceil(pursuit_->get_dispatch_seconds()));
            canvas.draw_text(origin + Vec2{146, 8}, "MP IN " + std::to_string(seconds) + "S", kInk);
        }
        if (city) {
            for (int i = 0; i < 3; ++i) {
                const bool lit = i < pursuit_->cruiser_count();
                canvas.fill_rect(origin + Vec2{164.0f + 19 * i, 9}, {15, 9},
                                 lit ? (intercept ? kRed : kAmber) : Color{74, 79, 83});
            }
        }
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
