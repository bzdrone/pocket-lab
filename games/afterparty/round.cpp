#include "afterparty.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace pocket::afterparty {
namespace {

// Feet and foam use the floor plane. The case lid and hair never block a shot.
constexpr Vec2 case_half{53, 14};
constexpr real_t body = 14;
constexpr real_t ball = 5;

bool overlaps(Vec2 p, Vec2 center, real_t margin) {
    return std::abs(p.x - center.x) < case_half.x + margin &&
           std::abs(p.y - center.y) < case_half.y + margin;
}

bool blocked(Vec2 a, Vec2 b, Vec2 center) {
    // Intersect the finite aim segment with the case, expanded for a ball.
    real_t lo = 0, hi = 1;
    auto slab = [&](real_t p, real_t d, real_t half) {
        if (std::abs(d) < 0.0001f) return std::abs(p) <= half;
        real_t x = (-half - p) / d, y = (half - p) / d;
        lo = std::max(lo, std::min(x, y));
        hi = std::min(hi, std::max(x, y));
        return lo <= hi;
    };
    return slab(a.x - center.x, b.x - a.x, case_half.x + ball) &&
           slab(a.y - center.y, b.y - a.y, case_half.y + ball);
}

Weapon kit(int id) {
    // id, muzzle offset, speed, lifetime, damage, bright, interval, count, spread
    if (id < 2) return {"popper", 20, 270, 1.05, 1, false, .58, 1, 0};
    if (id < 4) return {"fan", 16, 200, .71, 1, false, 1.35, 3, 25};
    return {"baton", 16, 300, .18, 1, false, .9, 1, 0};
}
}  // namespace

void Round::reset(const Stage& stage, int point) {
    // Offset each rally's sidestep rhythm without using a random seed.
    elapsed = point * .73;
    foam.clear();
    for (int i = 0; i < 6; ++i) {
        Performer& p = cast[i];
        p = {};
        p.feet = stage.spawns[i / 2];
        if (i % 2) p.feet.x = 720 - p.feet.x;
        // Rotate through four matchups by reflecting each team across the floor.
        const bool flip = i % 2 ? point % 4 < 2 : point % 2 != 0;
        if (flip) p.feet.y = 464 - p.feet.y;
        p.aim = {i % 2 ? -1.f : 1.f, 0};
        p.mount.weapon = kit(i);
        // Don't let a bot fire on the spawn tick.
        if (i) p.mount.cooldown = 1.35 + .14 * ((i + point) % 4);
    }
}

int Round::target(int member, const Stage& stage) const {
    int best = -1;
    real_t nearest = 1000;
    const Vec2 at = cast[member].feet;
    for (int j = 1 - member % 2; j < 6; j += 2) {
        const Vec2 to = cast[j].feet;
        const real_t d = (to - at).length();
        if (d < nearest && !blocked(at, to, stage.road_case)) {
            nearest = d;
            best = j;
        }
    }
    return best;
}

void Round::move(const Stage& stage, Vec2 input, real_t dt) {
    elapsed += dt;
    for (int i = 0; i < 6; ++i) {
        Performer& p = cast[i];
        p.mount.tick(dt);
        p.recoil = std::max(0., p.recoil - dt);
        Vec2 wish = input;
        real_t speed = stage.speed;
        if (i != 0) {
            speed *= i == 1 ? .68f : .36f;
            const int j = target(i, stage);
            if (j < 0) {
                // Take a side lane to see around the case.
                wish = Vec2{0, p.feet.y < stage.road_case.y ? -1.f : 1.f};
            } else {
                const Vec2 delta = cast[j].feet - p.feet;
                const Vec2 dir = delta.normalized();
                const real_t range = i == 1 ? 193.f : i < 4 ? 111.f : 42.f;
                const real_t strafe = std::sin(static_cast<real_t>(elapsed) * 2.8f + i * 1.7f);
                wish = dir * std::clamp((delta.length() - range) / 40, -.65f, 1.f) +
                       Vec2{-dir.y, dir.x} * (i >= 4 ? .24f : .75f) * strafe;
            }
            // Sidestep an incoming ball only if it will reach this lane soon.
            // Keep closing on the target once it has passed.
            for (const Foam& shot : foam) {
                if (shot.team == i % 2) continue;
                const Vec2 line = shot.velocity.normalized();
                const Vec2 side{-line.y, line.x};
                const Vec2 offset = p.feet - shot.position;
                const real_t along = offset.dot(line), across = offset.dot(side);
                if (along > 0 && along < shot.velocity.length() * std::min(.39, shot.life) &&
                    std::abs(across) < body + ball + 6) {
                    wish = across < 0 ? -side : side;
                    break;
                }
            }
        }
        if (wish.length() > 1) wish = wish.normalized();
        const Vec2 old = p.feet, step = wish * speed * dt;
        auto free = [&](Vec2 q) {
            if (overlaps(q, stage.road_case, body)) return false;
            for (const Performer& other : cast)
                if (&other != &p && (q - other.feet).length() < body * 2) return false;
            return true;
        };
        Vec2 next{std::clamp(old.x + step.x, 66.f, 654.f), old.y};
        if (free(next)) p.feet = next;
        next = {p.feet.x, std::clamp(old.y + step.y, 127.f, 337.f)};
        if (free(next)) p.feet = next;
        const real_t distance = (p.feet - old).length();
        p.moving = distance > .01f;
        p.distance += distance;
        if (p.moving && (i >= 2 || p.recoil <= 0)) p.aim = (p.feet - old).normalized();
    }
}

bool Round::fire(int member, Vec2 aim, Events& events, uint64_t tick) {
    Performer& p = cast[member];
    WeaponMount& mount = p.mount;
    if (mount.cooldown > 0 || aim.length() < .001f) return false;
    const Weapon& w = mount.get_active_weapon();
    p.aim = aim.normalized();
    mount.cooldown = mount.get_shot_interval();
    p.recoil = .2;
    for (int i = 0; i < w.projectile_count; ++i) {
        const real_t unit = w.projectile_count == 1 ? 0 : static_cast<real_t>(i) / (w.projectile_count - 1) - .5f;
        const Vec2 dir = p.aim.rotated(unit * w.spread_degrees * std::numbers::pi_v<real_t> / 180);
        // Commit attribution and ball parameters now, not when a moving target is reached.
        const Foam shot{p.feet + dir * w.muzzle, dir * w.shell_speed, w.shell_life, member + 1, member % 2, w.id};
        foam.push_back(shot);
        events.fired.emit({shot.owner, tick, shot.position, shot.velocity, shot.life, shot.team, w.bright_shells});
    }
    return true;
}

Contacts Round::advance(const Stage& stage, real_t dt) {
    Contacts result;
    for (Foam& shot : foam) {
        shot.position += shot.velocity * dt;
        shot.life -= dt;
        const Vec2 at = shot.position;
        if (shot.life <= 0 || at.x < 40 || at.x > 680 || at.y < 100 || at.y > 350 ||
            overlaps(at, stage.road_case, ball)) {
            if (shot.owner == 1) result.player_missed = true;
            shot.life = 0;
            continue;
        }
        for (int j = 1 - shot.team; j < 6; j += 2) {
            if ((at - cast[j].feet).length() > body + ball) continue;
            result.tag = {names[j], j + 1, j % 2, 1, shot.owner, shot.team, "tag", shot.weapon, cast[j].feet};
            return result;
        }
    }
    std::erase_if(foam, [](const Foam& s) { return s.life <= 0; });
    return result;
}

}  // namespace pocket::afterparty
