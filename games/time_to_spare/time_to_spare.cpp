#include "games/time_to_spare/time_to_spare.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "engine/camera_2d.h"
#include "engine/canvas.h"
#include "engine/input_prompts.h"
#include "engine/physics/collision_shape_2d.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "engine/sprite_2d.h"
#include "engine/value.h"
#include "game/scenes.h"

namespace pocket {

namespace {

constexpr real_t kPi = 3.14159265f;
constexpr real_t kTwoPi = 2.0f * kPi;

// Shared HUD & UI palette.
constexpr Color kHudPanel{14, 19, 27, 232};
constexpr Color kHudBorder{72, 92, 118, 235};
constexpr Color kSand{241, 236, 223, 255};
constexpr Color kAmber{255, 176, 32, 255};
constexpr Color kRed{255, 61, 51, 255};
constexpr Color kGreen{79, 211, 107, 255};
constexpr Color kIceCyan{120, 235, 255, 255};
constexpr Color kGravelTan{184, 156, 108, 255};
constexpr Color kStreetTint{196, 210, 226, 255};

// Stage 1 — Tarmac (village).
constexpr Color kMeadow{118, 148, 84, 255};
constexpr Color kMeadowLight{134, 164, 98, 255};
constexpr Color kTarmacVerge{184, 173, 140, 255};
constexpr Color kAsphalt{71, 75, 83, 255};
constexpr Color kAsphaltEdge{236, 236, 230, 255};
constexpr Color kCenterDash{230, 226, 213, 230};
constexpr Color kKerbRed{200, 52, 44, 255};
constexpr Color kKerbWhite{242, 244, 246, 255};
constexpr Color kLeafDark{63, 111, 60, 255};
constexpr Color kLeafMid{85, 136, 74, 255};
constexpr Color kRoofTerracotta{184, 90, 64, 255};
constexpr Color kRoofSlate{82, 96, 114, 255};

// Stage 2 — Gravel (pine woods).
constexpr Color kForest{86, 112, 58, 255};
constexpr Color kForestDark{75, 99, 50, 255};
constexpr Color kGravelVerge{143, 122, 82, 255};
constexpr Color kGravelRoad{184, 156, 108, 255};
constexpr Color kGravelEdge{154, 127, 82, 255};
constexpr Color kGravelRut{141, 113, 72, 255};

// Stage 3 — Ice (mountain pass & frozen lake).
constexpr Color kSnow{238, 243, 247, 255};
constexpr Color kSnowShade{211, 223, 233, 255};
constexpr Color kSnowShadow{185, 201, 215, 255};
constexpr Color kPacked{210, 225, 236, 255};
constexpr Color kPackedEdge{189, 210, 225, 255};
constexpr Color kGlaze{232, 243, 250, 255};
constexpr Color kLake{156, 197, 220, 255};
constexpr Color kLakeLight{197, 224, 238, 255};
constexpr Color kLakeCrack{126, 168, 194, 255};

// Props.
constexpr Color kPineDark{46, 79, 54, 255};
constexpr Color kPineMid{62, 102, 70, 255};
constexpr Color kRock{122, 134, 146, 255};
constexpr Color kRockLight{166, 178, 190, 255};

// 3 x 3 (material x tyre) handling matrix:
//   rows: 0 = Tarmac, 1 = Gravel, 2 = Ice
//   cols: 0 = Street, 1 = Gravel, 2 = Spiked
constexpr SurfaceHandling kHandlingMatrix[3][3] = {
    // Tarmac
    {
        {350.0f, 320.0f, 420.0f, 110.0f, 13.0f, 3.50f, 3.20f, 14.0f, 3.8f, 0.45f, 5},  // Street
        {320.0f, 265.0f, 330.0f, 100.0f, 8.50f, 2.60f, 2.95f, 11.0f, 2.4f, 0.55f, 3},  // Gravel
        {285.0f, 220.0f, 260.0f, 90.0f,  5.50f, 2.00f, 2.75f, 9.0f,  3.0f, 0.75f, 2},  // Spiked
    },
    // Gravel
    {
        {285.0f, 195.0f, 210.0f, 85.0f,  3.20f, 1.20f, 2.60f, 7.0f,  4.2f, 0.70f, 2},  // Street
        {335.0f, 300.0f, 390.0f, 105.0f, 10.5f, 2.90f, 3.20f, 12.5f, 2.2f, 0.50f, 5},  // Gravel
        {305.0f, 255.0f, 320.0f, 95.0f,  7.50f, 2.30f, 2.95f, 10.5f, 2.8f, 0.65f, 3},  // Spiked
    },
    // Ice
    {
        {235.0f, 95.0f,  100.0f, 70.0f,  0.75f, 0.35f, 1.95f, 3.2f,  4.8f, 0.25f, 0},  // Street
        {265.0f, 145.0f, 155.0f, 80.0f,  1.35f, 0.55f, 2.35f, 4.5f,  4.2f, 0.35f, 1},  // Gravel
        {325.0f, 290.0f, 380.0f, 105.0f, 11.5f, 3.20f, 3.10f, 13.0f, 2.4f, 0.55f, 5},  // Spiked
    },
};

struct ControlCorner {
    Vec2 p;
    real_t radius;
};

// Stage 1: Tarmac — fast village sweepers.
constexpr ControlCorner kTarmacCorners[] = {
    {{0, 320}, 0},
    {{1020, 320}, 320},
    {{1560, 740}, 300},
    {{2360, 740}, 280},
    {{2640, 340}, 280},
    {{3440, 340}, 0},
};

// Stage 2: Gravel — pine forest S-bends and tight hairpin turn.
constexpr ControlCorner kGravelCorners[] = {
    {{0, 680}, 0},
    {{840, 680}, 240},
    {{1160, 280}, 220},
    {{1860, 280}, 190},
    {{1860, 760}, 220},
    {{2620, 760}, 260},
    {{2920, 440}, 240},
    {{3440, 440}, 0},
};

// Stage 3: Ice — two tight switchbacks opening onto a frozen lake.
constexpr ControlCorner kIceCorners[] = {
    {{0, 260}, 0},
    {{980, 260}, 160},
    {{980, 740}, 160},
    {{1640, 740}, 210},
    {{1640, 280}, 170},
    {{2240, 620}, 340},
    {{3440, 620}, 0},
};

Node* first_in_group(SceneTree* tree, const char* group) {
    if (!tree) return nullptr;
    auto nodes = tree->get_nodes_in_group(group);
    return nodes.empty() ? nullptr : nodes.front();
}

real_t wrap_angle(real_t a) {
    real_t r = std::fmod(a + kPi, kTwoPi);
    if (r < 0) r += kTwoPi;
    return r - kPi;
}

uint32_t xorshift32(uint32_t& state) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

real_t rand_unit(uint32_t& state) {
    return static_cast<real_t>(xorshift32(state) & 0x00ffffffu) / static_cast<real_t>(0x01000000u);
}

void draw_ellipse_poly(Canvas& canvas, Vec2 center, Vec2 radii, real_t angle, int segments,
                       Color color) {
    std::vector<Vec2> pts;
    pts.reserve(static_cast<size_t>(segments));
    const real_t c = std::cos(angle);
    const real_t s = std::sin(angle);
    for (int i = 0; i < segments; ++i) {
        const real_t t = (kTwoPi * static_cast<real_t>(i)) / static_cast<real_t>(segments);
        const Vec2 local{std::cos(t) * radii.x, std::sin(t) * radii.y};
        pts.push_back(center + Vec2{local.x * c - local.y * s, local.x * s + local.y * c});
    }
    canvas.fill_polygon(pts.data(), segments, color);
}

void draw_quad_ribbon(Canvas& canvas, Vec2 a, Vec2 b, Vec2 na, Vec2 nb, real_t half_w,
                      Color color) {
    const Vec2 quad[4] = {
        a - na * half_w,
        b - nb * half_w,
        b + nb * half_w,
        a + na * half_w,
    };
    canvas.fill_polygon(quad, 4, color);
}

void draw_band_ribbon(Canvas& canvas, Vec2 a, Vec2 b, Vec2 na, Vec2 nb, real_t inner_off,
                      real_t outer_off, Color color) {
    const Vec2 quad[4] = {
        a + na * inner_off,
        b + nb * inner_off,
        b + nb * outer_off,
        a + na * outer_off,
    };
    canvas.fill_polygon(quad, 4, color);
}

void get_visible_bounds(SceneTree* tree, Vec2& min_pt, Vec2& max_pt) {
    Vec2 origin{0, 0};
    Vec2 viewport{720, 480};
    if (tree) {
        viewport = tree->viewport_size;
        if (const Camera2D* cam = tree->get_current_camera()) {
            origin = cam->get_screen_origin(viewport);
        }
    }
    min_pt = origin - Vec2{96, 96};
    max_pt = origin + viewport + Vec2{96, 96};
}

bool rect_overlaps(Vec2 a_min, Vec2 a_max, Vec2 b_min, Vec2 b_max) {
    return a_max.x >= b_min.x && a_min.x <= b_max.x && a_max.y >= b_min.y && a_min.y <= b_max.y;
}

Color road_color_for_material(TerrainMaterial material) {
    switch (material) {
        case TerrainMaterial::Tarmac: return kAsphalt;
        case TerrainMaterial::Gravel: return kGravelRoad;
        case TerrainMaterial::Ice: return kPacked;
        case TerrainMaterial::Verge: return kTarmacVerge;
        case TerrainMaterial::HardBank: return kSnowShadow;
    }
    return kAsphalt;
}

}  // namespace

const SurfaceHandling& get_surface_handling(TerrainMaterial material, TyreKind tyre) {
    int mat_idx = 0;
    if (material == TerrainMaterial::Gravel) {
        mat_idx = 1;
    } else if (material == TerrainMaterial::Ice) {
        mat_idx = 2;
    }
    const int tyre_idx = std::clamp(static_cast<int>(tyre), 0, 2);
    return kHandlingMatrix[mat_idx][tyre_idx];
}

const char* get_tyre_name(TyreKind tyre) {
    switch (tyre) {
        case TyreKind::Street: return "STREET";
        case TyreKind::Gravel: return "GRAVEL";
        case TyreKind::Spiked: return "SPIKED";
    }
    return "STREET";
}

const char* get_material_name(TerrainMaterial material) {
    switch (material) {
        case TerrainMaterial::Tarmac: return "TARMAC";
        case TerrainMaterial::Gravel: return "GRAVEL";
        case TerrainMaterial::Ice: return "ICE";
        case TerrainMaterial::Verge: return "VERGE";
        case TerrainMaterial::HardBank: return "BANK";
    }
    return "TARMAC";
}

TyreKind get_recommended_tyre(TerrainMaterial material) {
    switch (material) {
        case TerrainMaterial::Tarmac: return TyreKind::Street;
        case TerrainMaterial::Gravel: return TyreKind::Gravel;
        case TerrainMaterial::Ice: return TyreKind::Spiked;
        case TerrainMaterial::Verge:
        case TerrainMaterial::HardBank: return TyreKind::Gravel;
    }
    return TyreKind::Street;
}

RallyCourse::RallyCourse() : Node2D("RallyCourse") {
    add_to_group("rally_course");
    rebuild_course();
}

void RallyCourse::set_stage(int stage_number) {
    const int clamped = ((stage_number - 1) % 3 + 3) % 3 + 1;
    if (clamped == stage_ && !samples_.empty()) return;
    stage_ = clamped;
    surface_patches_.clear();
    rebuild_course();
}

void RallyCourse::next_stage() { set_stage(stage_ % 3 + 1); }

void RallyCourse::add_surface_patch(real_t start_dist, real_t end_dist, TerrainMaterial material) {
    if (end_dist <= start_dist) return;
    surface_patches_.push_back(SurfacePatch{start_dist, end_dist, material});
}

void RallyCourse::clear_surface_patches() { surface_patches_.clear(); }

const char* RallyCourse::get_stage_title() const {
    switch (stage_) {
        case 1: return "STAGE 1 . TARMAC";
        case 2: return "STAGE 2 . GRAVEL";
        case 3: return "STAGE 3 . ICE";
    }
    return "STAGE 1 . TARMAC";
}

TerrainMaterial RallyCourse::material_at_distance(real_t d) const {
    for (size_t i = surface_patches_.size(); i > 0; --i) {
        const SurfacePatch& patch = surface_patches_[i - 1];
        if (d >= patch.start_dist && d <= patch.end_dist) {
            return patch.material;
        }
    }
    return base_material_;
}

void RallyCourse::rebuild_course() {
    const ControlCorner* corners = kTarmacCorners;
    int corner_count = static_cast<int>(sizeof(kTarmacCorners) / sizeof(kTarmacCorners[0]));
    has_lake_ = false;
    if (stage_ == 1) {
        base_material_ = TerrainMaterial::Tarmac;
        par_time_ = 18.0f;
        corners = kTarmacCorners;
        corner_count = static_cast<int>(sizeof(kTarmacCorners) / sizeof(kTarmacCorners[0]));
    } else if (stage_ == 2) {
        base_material_ = TerrainMaterial::Gravel;
        par_time_ = 20.0f;
        corners = kGravelCorners;
        corner_count = static_cast<int>(sizeof(kGravelCorners) / sizeof(kGravelCorners[0]));
    } else {
        base_material_ = TerrainMaterial::Ice;
        par_time_ = 22.0f;
        has_lake_ = true;
        corners = kIceCorners;
        corner_count = static_cast<int>(sizeof(kIceCorners) / sizeof(kIceCorners[0]));
    }

    std::vector<Vec2> dense;
    dense.push_back(corners[0].p);

    constexpr real_t kArcStep = 8.0f;
    for (int i = 1; i < corner_count - 1; ++i) {
        const Vec2 p = corners[i].p;
        const Vec2 a = corners[i - 1].p;
        const Vec2 b = corners[i + 1].p;
        const real_t r = corners[i].radius;
        const Vec2 va = p - a;
        const Vec2 vb = b - p;
        const real_t d1 = va.length();
        const real_t d2 = vb.length();
        const Vec2 u1 = va / d1;
        const Vec2 u2 = vb / d2;
        const real_t turn = std::atan2(u1.x * u2.y - u1.y * u2.x, u1.x * u2.x + u1.y * u2.y);
        if (r <= 0 || std::fabs(turn) < 1e-3f) {
            dense.push_back(p);
            continue;
        }
        const real_t half_abs_turn = std::fabs(turn) * 0.5f;
        const real_t tan_half = std::tan(half_abs_turn);
        const real_t cut = std::min({r * tan_half, d1 * 0.49f, d2 * 0.49f});
        const real_t rr = cut / tan_half;
        const Vec2 arc_start = p - u1 * cut;
        const real_t side = turn >= 0 ? 1.0f : -1.0f;
        const Vec2 center{arc_start.x - u1.y * rr * side, arc_start.y + u1.x * rr * side};
        const real_t a0 = std::atan2(arc_start.y - center.y, arc_start.x - center.x);
        const int n = std::max(4, static_cast<int>(std::ceil((rr * std::fabs(turn)) / kArcStep)));
        for (int k = 0; k <= n; ++k) {
            const real_t ang = a0 + (turn * static_cast<real_t>(k)) / static_cast<real_t>(n);
            dense.push_back({center.x + std::cos(ang) * rr, center.y + std::sin(ang) * rr});
        }
    }
    dense.push_back(corners[corner_count - 1].p);

    // Resample uniformly every ~16 px for fast nearest queries and clean segments.
    constexpr real_t kSampleStep = 16.0f;
    std::vector<Vec2> pts;
    pts.push_back(dense.front());
    for (size_t i = 1; i < dense.size(); ++i) {
        const Vec2 a = dense[i - 1];
        const Vec2 b = dense[i];
        const real_t d = (b - a).length();
        if (d < 1e-4f) continue;
        const int n = std::max(1, static_cast<int>(std::ceil(d / kSampleStep)));
        for (int k = 1; k <= n; ++k) {
            const real_t t = static_cast<real_t>(k) / static_cast<real_t>(n);
            pts.push_back(a + (b - a) * t);
        }
    }

    samples_.clear();
    samples_.resize(pts.size());
    real_t dist = 0;
    for (size_t i = 0; i < pts.size(); ++i) {
        if (i > 0) dist += (pts[i] - pts[i - 1]).length();
        const Vec2 prev = pts[i > 0 ? i - 1 : i];
        const Vec2 next = pts[i + 1 < pts.size() ? i + 1 : i];
        const Vec2 tangent = (next - prev).normalized();
        const Vec2 normal{-tangent.y, tangent.x};
        samples_[i] = RoutePose{pts[i], tangent, normal, std::atan2(tangent.y, tangent.x), dist};
    }

    total_length_ = dist;
    finish_distance_ = std::max(start_distance_ + 200.0f, total_length_ - 360.0f);
    checkpoint_distance_ = start_distance_ + (finish_distance_ - start_distance_) * 0.54f;
    build_scenery();
}

void RallyCourse::build_scenery() {
    ground_patches_.clear();
    props_.clear();
    uint32_t rng = 0x51a79e31u ^ (static_cast<uint32_t>(stage_) * 0x9e3779b9u);

    // Terrain contour / field patches.
    for (int i = 0; i < 60; ++i) {
        const Vec2 pos{80.0f + rand_unit(rng) * 3280.0f, 60.0f + rand_unit(rng) * 920.0f};
        if (is_point_on_lake(pos)) continue;
        const CourseSample cs = sample_point(pos);
        if (std::fabs(cs.signed_offset) < road_half_width_ + 18.0f) continue;
        ground_patches_.push_back(GroundPatch{
            pos,
            34.0f + rand_unit(rng) * 58.0f,
            18.0f + rand_unit(rng) * 28.0f,
            rand_unit(rng) * kPi,
        });
    }

    // Chevron turn signs on the outside of sharp bends (Gravel & Ice).
    if (stage_ == 2 || stage_ == 3) {
        const real_t d_step = total_length_ / 14.0f;
        for (real_t d = 520.0f; d < finish_distance_ - 220.0f; d += d_step) {
            const RoutePose a = sample_distance(d - 30.0f);
            const RoutePose b = sample_distance(d + 30.0f);
            const real_t turn = wrap_angle(b.heading - a.heading);
            if (std::fabs(turn) < 0.24f) continue;
            const RoutePose mid = sample_distance(d);
            const real_t outside = turn >= 0 ? -1.0f : 1.0f;
            const Vec2 pos = mid.position + mid.normal * (outside * (road_half_width_ + 22.0f));
            props_.push_back(SceneryProp{pos, {}, 10.0f, 2, {}, {}});
        }
    }

    // Stage-specific scenery outside the verge clearance.
    const real_t clearance = road_half_width_ + verge_width_ + 32.0f;
    if (stage_ == 1) {
        // Village cottages along the tarmac route.
        for (int i = 0; i < 22; ++i) {
            const Vec2 pos{140.0f + rand_unit(rng) * 3160.0f, 100.0f + rand_unit(rng) * 840.0f};
            const CourseSample cs = sample_point(pos);
            if (std::fabs(cs.signed_offset) < clearance + 28.0f) continue;
            const bool slate = rand_unit(rng) < 0.4f;
            const Vec2 sz{44.0f + rand_unit(rng) * 24.0f, 34.0f + rand_unit(rng) * 18.0f};
            props_.push_back(SceneryProp{
                pos,
                sz,
                std::max(sz.x, sz.y) * 0.6f,
                3,
                slate ? kRoofSlate : kRoofTerracotta,
                slate ? Color{62, 74, 90, 255} : Color{150, 70, 48, 255},
            });
        }
    }

    const int prop_count = stage_ == 1 ? 110 : 160;
    for (int i = 0; i < prop_count; ++i) {
        const Vec2 pos{48.0f + rand_unit(rng) * 3344.0f, 48.0f + rand_unit(rng) * 944.0f};
        if (is_point_on_lake(pos)) continue;
        const CourseSample cs = sample_point(pos);
        if (std::fabs(cs.signed_offset) < clearance) continue;
        const bool is_rock = (stage_ != 1) && rand_unit(rng) < 0.24f;
        const real_t rad = is_rock ? (8.0f + rand_unit(rng) * 7.0f) : (13.0f + rand_unit(rng) * 9.0f);
        props_.push_back(SceneryProp{pos, {}, rad, static_cast<uint8_t>(is_rock ? 1 : 0), {}, {}});
    }
}

bool RallyCourse::is_point_on_lake(Vec2 p) const {
    if (!has_lake_) return false;
    const real_t dx = (p.x - lake_center_.x) / lake_radii_.x;
    const real_t dy = (p.y - lake_center_.y) / lake_radii_.y;
    return dx * dx + dy * dy <= 1.0f;
}

RoutePose RallyCourse::sample_distance(real_t d) const {
    if (samples_.empty()) return {};
    if (d <= 0) return samples_.front();
    if (d >= total_length_) return samples_.back();

    size_t lo = 0;
    size_t hi = samples_.size() - 1;
    while (hi - lo > 1) {
        const size_t mid = (lo + hi) / 2;
        if (samples_[mid].distance <= d) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    const RoutePose& a = samples_[lo];
    const RoutePose& b = samples_[hi];
    const real_t span = b.distance - a.distance;
    const real_t t = span > 1e-4f ? (d - a.distance) / span : 0.0f;
    const real_t h = a.heading + wrap_angle(b.heading - a.heading) * t;
    const Vec2 tangent{std::cos(h), std::sin(h)};
    return RoutePose{
        a.position + (b.position - a.position) * t,
        tangent,
        Vec2{-tangent.y, tangent.x},
        h,
        d,
    };
}

CourseSample RallyCourse::sample_point(Vec2 p) const {
    CourseSample out{};
    out.material = base_material_;
    if (samples_.size() < 2) return out;

    real_t best_d2 = std::numeric_limits<real_t>::max();
    real_t best_dist = 0;
    real_t best_signed = 0;
    Vec2 best_tan{1, 0};
    Vec2 best_norm{0, 1};

    for (size_t i = 0; i + 1 < samples_.size(); ++i) {
        const Vec2 a = samples_[i].position;
        const Vec2 b = samples_[i + 1].position;
        const Vec2 ab = b - a;
        const real_t ab_len2 = ab.dot(ab);
        const real_t t = ab_len2 > 1e-5f ? std::clamp((p - a).dot(ab) / ab_len2, 0.0f, 1.0f) : 0.0f;
        const Vec2 proj = a + ab * t;
        const Vec2 diff = p - proj;
        const real_t d2 = diff.dot(diff);
        if (d2 < best_d2) {
            best_d2 = d2;
            const real_t seg_len = std::sqrt(ab_len2);
            best_dist = samples_[i].distance + seg_len * t;
            best_tan = seg_len > 1e-5f ? (ab / seg_len) : samples_[i].tangent;
            best_norm = Vec2{-best_tan.y, best_tan.x};
            best_signed = diff.dot(best_norm);
        }
    }

    const real_t abs_off = std::fabs(best_signed);
    out.distance = best_dist;
    out.signed_offset = best_signed;
    out.tangent = best_tan;
    out.normal = best_norm;
    out.material = material_at_distance(best_dist);
    out.on_road = abs_off <= road_half_width_;
    out.in_verge = abs_off > road_half_width_ && abs_off <= road_half_width_ + verge_width_;
    out.past_bank = abs_off > road_half_width_ + verge_width_;
    out.on_lake = is_point_on_lake(p);
    return out;
}

bool RallyCourse::_set(std::string_view key, const Value& value) {
    if (key == "stage") {
        int s = 1;
        if (!value.get(&s) || s < 1 || s > 3) return false;
        set_stage(s);
        return true;
    }
    if (key == "road_half_width") {
        if (!value.get(&road_half_width_) || road_half_width_ < 20.0f) return false;
        build_scenery();
        return true;
    }
    if (key == "verge_width") {
        if (!value.get(&verge_width_) || verge_width_ < 8.0f) return false;
        build_scenery();
        return true;
    }
    return Node2D::_set(key, value);
}

void RallyCourse::_draw(Canvas& canvas) {
    Vec2 vis_min{}, vis_max{};
    get_visible_bounds(get_tree(), vis_min, vis_max);

    const Color bg_col = stage_ == 1 ? kMeadow : (stage_ == 2 ? kForest : kSnow);
    const Color patch_col = stage_ == 1 ? kMeadowLight : (stage_ == 2 ? kForestDark : kSnowShade);
    const Color verge_col =
        stage_ == 1 ? kTarmacVerge : (stage_ == 2 ? kGravelVerge : kSnowShadow);
    const Color edge_col =
        stage_ == 1 ? kAsphaltEdge : (stage_ == 2 ? kGravelEdge : kPackedEdge);
    const Color road_col = road_color_for_material(base_material_);

    // Terrain ground backdrop covering the visible camera area.
    canvas.fill_rect(vis_min, vis_max - vis_min, bg_col);

    // Contour / clearing / snowdrift ground patches.
    for (const GroundPatch& patch : ground_patches_) {
        const real_t r = std::max(patch.rx, patch.ry);
        if (!rect_overlaps(patch.pos - Vec2{r, r}, patch.pos + Vec2{r, r}, vis_min, vis_max)) continue;
        draw_ellipse_poly(canvas, patch.pos, {patch.rx, patch.ry}, patch.angle, 14, patch_col);
    }

    // Frozen lake around the final straight on Stage 3.
    if (has_lake_ &&
        rect_overlaps(lake_center_ - lake_radii_, lake_center_ + lake_radii_, vis_min, vis_max)) {
        draw_ellipse_poly(canvas, lake_center_, lake_radii_ + Vec2{14, 12}, 0.08f, 28, kSnowShadow);
        draw_ellipse_poly(canvas, lake_center_, lake_radii_, 0.08f, 28, kLake);
        draw_ellipse_poly(canvas, lake_center_ + Vec2{-40, -25}, lake_radii_ * 0.65f, 0.08f, 22,
                          kLakeLight);
        canvas.draw_line(lake_center_ + Vec2{-310, -85}, lake_center_ + Vec2{-130, -30}, kLakeCrack);
        canvas.draw_line(lake_center_ + Vec2{-130, -30}, lake_center_ + Vec2{-40, -65}, kLakeCrack);
        canvas.draw_line(lake_center_ + Vec2{110, 75}, lake_center_ + Vec2{290, 20}, kLakeCrack);
    }

    // Outer verge / snowbank berms.
    const real_t bank_half = road_half_width_ + verge_width_;
    const real_t edge_half = road_half_width_ + 6.0f;
    for (size_t i = 0; i + 1 < samples_.size(); ++i) {
        const RoutePose& a = samples_[i];
        const RoutePose& b = samples_[i + 1];
        const Vec2 seg_min{std::min(a.position.x, b.position.x) - bank_half,
                           std::min(a.position.y, b.position.y) - bank_half};
        const Vec2 seg_max{std::max(a.position.x, b.position.x) + bank_half,
                           std::max(a.position.y, b.position.y) + bank_half};
        if (!rect_overlaps(seg_min, seg_max, vis_min, vis_max)) continue;
        draw_quad_ribbon(canvas, a.position, b.position, a.normal, b.normal, bank_half, verge_col);
    }

    // Road surface, surface details, and optional localized material patches.
    for (size_t i = 0; i + 1 < samples_.size(); ++i) {
        const RoutePose& a = samples_[i];
        const RoutePose& b = samples_[i + 1];
        const Vec2 seg_min{std::min(a.position.x, b.position.x) - edge_half,
                           std::min(a.position.y, b.position.y) - edge_half};
        const Vec2 seg_max{std::max(a.position.x, b.position.x) + edge_half,
                           std::max(a.position.y, b.position.y) + edge_half};
        if (!rect_overlaps(seg_min, seg_max, vis_min, vis_max)) continue;

        const TerrainMaterial seg_mat = material_at_distance((a.distance + b.distance) * 0.5f);
        const Color seg_road_col =
            seg_mat == base_material_ ? road_col : road_color_for_material(seg_mat);

        draw_quad_ribbon(canvas, a.position, b.position, a.normal, b.normal, edge_half, edge_col);
        draw_quad_ribbon(canvas, a.position, b.position, a.normal, b.normal, road_half_width_,
                         seg_road_col);

        if (seg_mat == TerrainMaterial::Tarmac) {
            if ((i % 4) < 2) {
                draw_quad_ribbon(canvas, a.position, b.position, a.normal, b.normal, 2.0f,
                                 kCenterDash);
            }
            const real_t turn = wrap_angle(b.heading - a.heading);
            if (std::fabs(turn) > 0.025f) {
                const real_t outside = turn >= 0 ? -1.0f : 1.0f;
                const Color kerb_col = (i % 2 == 0) ? kKerbRed : kKerbWhite;
                draw_band_ribbon(canvas, a.position, b.position, a.normal, b.normal,
                                 outside * road_half_width_, outside * (road_half_width_ + 6.0f),
                                 kerb_col);
            }
        } else if (seg_mat == TerrainMaterial::Gravel) {
            draw_quad_ribbon(canvas, a.position + a.normal * 16.0f, b.position + b.normal * 16.0f,
                             a.normal, b.normal, 5.5f, kGravelRut);
            draw_quad_ribbon(canvas, a.position - a.normal * 16.0f, b.position - b.normal * 16.0f,
                             a.normal, b.normal, 5.5f, kGravelRut);
        } else if (seg_mat == TerrainMaterial::Ice) {
            draw_quad_ribbon(canvas, a.position + a.normal * 13.0f, b.position + b.normal * 13.0f,
                             a.normal, b.normal, 7.0f, kGlaze);
            draw_quad_ribbon(canvas, a.position - a.normal * 17.0f, b.position - b.normal * 17.0f,
                             a.normal, b.normal, 5.0f, kGlaze);
        }
    }

    // Start, checkpoint, and checkered finish line.
    auto draw_gate = [&](real_t dist, Color post_color, bool checkered) {
        const RoutePose pose = sample_distance(dist);
        if (!rect_overlaps(pose.position - Vec2{80, 80}, pose.position + Vec2{80, 80}, vis_min,
                           vis_max)) {
            return;
        }
        if (checkered) {
            constexpr int kSquares = 8;
            const real_t step = (road_half_width_ * 2.0f) / static_cast<real_t>(kSquares);
            for (int row = 0; row < 2; ++row) {
                const Vec2 row_center =
                    pose.position + pose.tangent * ((static_cast<real_t>(row) - 0.5f) * step);
                for (int col = 0; col < kSquares; ++col) {
                    const real_t off = -road_half_width_ + (static_cast<real_t>(col) + 0.5f) * step;
                    const Vec2 cell = row_center + pose.normal * off;
                    const bool dark = ((row + col) % 2) == 0;
                    draw_quad_ribbon(canvas, cell - pose.tangent * (step * 0.5f),
                                     cell + pose.tangent * (step * 0.5f), pose.normal, pose.normal,
                                     step * 0.5f,
                                     dark ? Color{22, 26, 34, 255} : Color{250, 252, 255, 255});
                }
            }
        } else {
            draw_quad_ribbon(canvas, pose.position - pose.tangent * 4.0f,
                             pose.position + pose.tangent * 4.0f, pose.normal, pose.normal,
                             road_half_width_, Color{245, 248, 252, 210});
        }
        const Vec2 left_post = pose.position - pose.normal * (road_half_width_ + 8.0f);
        const Vec2 right_post = pose.position + pose.normal * (road_half_width_ + 8.0f);
        canvas.fill_circle(left_post, 6, post_color);
        canvas.fill_circle(right_post, 6, post_color);
    };
    draw_gate(start_distance_ + 22.0f, Color{230, 236, 244, 255}, false);
    draw_gate(checkpoint_distance_, kAmber, false);
    draw_gate(finish_distance_, kRed, true);

    // Stage scenery props.
    for (const SceneryProp& prop : props_) {
        const Vec2 pad{prop.radius + 10.0f, prop.radius + 10.0f};
        if (!rect_overlaps(prop.pos - pad, prop.pos + pad, vis_min, vis_max)) continue;
        if (prop.kind == 0) {
            canvas.fill_circle(prop.pos + Vec2{4, 5}, prop.radius, Color{20, 32, 48, 56});
            if (stage_ == 1) {
                canvas.fill_circle(prop.pos, prop.radius, kLeafDark);
                canvas.fill_circle(prop.pos - Vec2{2, 2}, prop.radius * 0.72f, kLeafMid);
            } else {
                canvas.fill_circle(prop.pos, prop.radius, kPineDark);
                canvas.fill_circle(prop.pos - Vec2{2, 2}, prop.radius * 0.72f, kPineMid);
                if (stage_ == 3) {
                    canvas.fill_circle(prop.pos - Vec2{3, 3}, prop.radius * 0.36f, kSnow);
                }
            }
        } else if (prop.kind == 1) {
            canvas.fill_circle(prop.pos + Vec2{3, 4}, prop.radius, Color{20, 32, 48, 50});
            canvas.fill_circle(prop.pos, prop.radius, kRock);
            canvas.fill_circle(prop.pos - Vec2{2, 2}, prop.radius * 0.55f, kRockLight);
        } else if (prop.kind == 2) {
            canvas.fill_rect(prop.pos - Vec2{10, 6}, {20, 12}, Color{240, 244, 248, 255});
            canvas.stroke_rect(prop.pos - Vec2{10, 6}, {20, 12}, Color{36, 44, 56, 255});
            canvas.fill_rect(prop.pos - Vec2{7, 3}, {6, 6}, kRed);
            canvas.fill_rect(prop.pos + Vec2{1, -3}, {6, 6}, kRed);
        } else {
            const Vec2 half = prop.size * 0.5f;
            canvas.fill_rect(prop.pos - half + Vec2{5, 6}, prop.size, Color{16, 22, 30, 75});
            canvas.fill_rect(prop.pos - half, prop.size, prop.color);
            canvas.fill_rect(prop.pos - half, {prop.size.x, prop.size.y * 0.45f}, prop.accent);
            canvas.stroke_rect(prop.pos - half, prop.size, Color{34, 40, 48, 220});
        }
    }

    if (get_tree() && get_tree()->debug_collisions) {
        for (size_t i = 0; i + 1 < samples_.size(); ++i) {
            const RoutePose& a = samples_[i];
            const RoutePose& b = samples_[i + 1];
            canvas.draw_line(a.position, b.position, Color{90, 210, 255, 220});
            canvas.draw_line(a.position + a.normal * road_half_width_,
                             b.position + b.normal * road_half_width_, Color{120, 235, 160, 200});
            canvas.draw_line(a.position - a.normal * road_half_width_,
                             b.position - b.normal * road_half_width_, Color{120, 235, 160, 200});
            canvas.draw_line(a.position + a.normal * bank_half,
                             b.position + b.normal * bank_half, Color{255, 90, 90, 220});
            canvas.draw_line(a.position - a.normal * bank_half,
                             b.position - b.normal * bank_half, Color{255, 90, 90, 220});
        }
    }
}

RallyEffects::RallyEffects() : Node2D("RallyEffects") { add_to_group("rally_effects"); }

void RallyEffects::add_track(Vec2 from, Vec2 to, Color color, real_t width) {
    tracks_[track_head_] = TrackSegment{from, to, color, width, true};
    track_head_ = (track_head_ + 1) % kMaxTracks;
}

void RallyEffects::spawn_spray(Vec2 pos, Vec2 vel, Color color, real_t radius, real_t life) {
    particles_[particle_head_] = SprayParticle{pos, vel, color, radius, 0.0f, life, true};
    particle_head_ = (particle_head_ + 1) % kMaxParticles;
}

void RallyEffects::clear() {
    for (TrackSegment& t : tracks_) t.active = false;
    for (SprayParticle& p : particles_) p.active = false;
    track_head_ = 0;
    particle_head_ = 0;
}

void RallyEffects::_physics_process(double delta) {
    const real_t dt = static_cast<real_t>(delta);
    const real_t damp = std::exp(-3.6f * dt);
    for (SprayParticle& p : particles_) {
        if (!p.active) continue;
        p.age += dt;
        if (p.age >= p.life) {
            p.active = false;
            continue;
        }
        p.pos += p.vel * dt;
        p.vel *= damp;
    }
}

void RallyEffects::_draw(Canvas& canvas) {
    Vec2 vis_min{}, vis_max{};
    get_visible_bounds(get_tree(), vis_min, vis_max);

    for (const TrackSegment& t : tracks_) {
        if (!t.active) continue;
        const Vec2 seg_min{std::min(t.from.x, t.to.x) - t.width, std::min(t.from.y, t.to.y) - t.width};
        const Vec2 seg_max{std::max(t.from.x, t.to.x) + t.width, std::max(t.from.y, t.to.y) + t.width};
        if (!rect_overlaps(seg_min, seg_max, vis_min, vis_max)) continue;
        if (t.width <= 1.5f) {
            canvas.draw_line(t.from, t.to, t.color);
        } else {
            const Vec2 dir = (t.to - t.from).normalized();
            if (dir == Vec2{}) continue;
            const Vec2 n{-dir.y, dir.x};
            draw_quad_ribbon(canvas, t.from, t.to, n, n, t.width * 0.5f, t.color);
        }
    }

    for (const SprayParticle& p : particles_) {
        if (!p.active) continue;
        const Vec2 r{p.radius + 2.0f, p.radius + 2.0f};
        if (!rect_overlaps(p.pos - r, p.pos + r, vis_min, vis_max)) continue;
        const real_t t = 1.0f - std::clamp(p.age / p.life, 0.0f, 1.0f);
        Color c = p.color;
        c.a = static_cast<uint8_t>(static_cast<real_t>(c.a) * t);
        canvas.fill_circle(p.pos, std::max(1.0f, p.radius * (0.5f + 0.5f * t)), c);
    }
}

RallyCar::RallyCar() : CharacterBody2D("RallyCar") {
    add_to_group("players");
    add_to_group("rally_car");
    motion_mode = MotionMode::Floating;
    collision_layer = kLayerPlayer;
    collision_mask = kLayerWorld;
}

void RallyCar::set_tyre(TyreKind kind) { tyre_ = kind; }

void RallyCar::cycle_tyre() {
    if (tyre_ == TyreKind::Street) {
        tyre_ = TyreKind::Gravel;
    } else if (tyre_ == TyreKind::Gravel) {
        tyre_ = TyreKind::Spiked;
    } else {
        tyre_ = TyreKind::Street;
    }
}

real_t RallyCar::get_progress() const {
    const RallyCourse* course = find_rally_course(get_tree());
    if (!course) return 0;
    const real_t span = course->get_finish_distance() - start_distance_;
    if (span <= 1.0f) return 0;
    return std::clamp((max_distance_ - start_distance_) / span, 0.0f, 1.0f);
}

void RallyCar::reset_to_start() {
    velocity = {};
    angular_velocity_ = 0;
    slip_ratio_ = 0;
    braking_ = false;
    handbraking_ = false;
    off_road_ = false;
    shake_trauma_ = 0;
    has_prev_wheels_ = false;
    effect_accum_ = 0;

    if (const RallyCourse* course = find_rally_course(get_tree())) {
        const RoutePose pose = course->sample_distance(start_distance_);
        position = pose.position;
        heading_ = pose.heading;
        course_distance_ = start_distance_;
        max_distance_ = start_distance_;
        current_material_ = course->sample_point(position).material;
    } else {
        position = {260, 320};
        heading_ = 0;
        course_distance_ = 0;
        max_distance_ = 0;
        current_material_ = TerrainMaterial::Tarmac;
    }
    sync_sprite();
    update_camera(0.0, true);
}

void RallyCar::_ready() {
    Node* s = get_node("Sprite");
    sprite_ = (s && s->as_sprite2d()) ? s->as_sprite2d() : nullptr;

    if (get_shapes().empty()) {
        add_child<CollisionShape2D>(Shape2D::circle(14));
    }
    reset_to_start();
}

void RallyCar::sync_sprite() {
    if (!sprite_) return;
    real_t wrapped = std::fmod(heading_, kTwoPi);
    if (wrapped < 0) wrapped += kTwoPi;
    const int cols = std::max(1, sprite_->hframes);
    const int col = static_cast<int>(std::lround(wrapped / (kTwoPi / static_cast<real_t>(cols)))) % cols;
    const int row = (sprite_->vframes > 1 && braking_) ? 1 : 0;
    sprite_->set_frame_coords(col, row);
}

Vec2 RallyCar::compute_shake_offset() const {
    if (shake_trauma_ <= 0.01f) return {};
    const real_t mag = shake_trauma_ * shake_trauma_ * 7.0f;
    const real_t t = static_cast<real_t>(get_tree() ? get_tree()->get_physics_tick() : 0) * 1.7f;
    return {std::sin(t * 2.3f) * mag, std::cos(t * 3.1f) * mag};
}

void RallyCar::update_camera(double delta, bool snap) {
    SceneTree* tree = get_tree();
    if (!tree) return;
    Camera2D* cam = tree->get_current_camera();
    if (!cam) return;
    Vec2 lead = velocity * 0.30f;
    const real_t lead_len = lead.length();
    if (lead_len > 95.0f) lead = lead * (95.0f / lead_len);
    const Vec2 target = position + lead + compute_shake_offset();
    if (snap) {
        cam->position = target;
    } else {
        const real_t alpha = 1.0f - std::exp(-6.5f * static_cast<real_t>(delta));
        cam->position = cam->position + (target - cam->position) * alpha;
    }
}

void RallyCar::_physics_process(double delta) {
    SceneTree* tree = get_tree();
    const Input& input = tree->input();
    const real_t dt = static_cast<real_t>(delta);
    const RallyCourse* course = find_rally_course(tree);
    if (course) {
        current_material_ = course->sample_point(position).material;
    }
    const SurfaceHandling& spec = get_surface_handling(current_material_, tyre_);

    real_t steer = input.get_axis("move_left", "move_right");
    real_t throttle = std::max(input.get_action_strength("move_up"),
                               input.get_action_strength("accelerate"));
    real_t brake = std::max(input.get_action_strength("move_down"),
                            input.get_action_strength("brake"));
    bool handbrake = input.is_action_pressed("handbrake");

    if (input.gamepad().connected) {
        const GamepadState& pad = input.gamepad();
        constexpr real_t kAnalogDeadzone = 0.15f;
        if (std::fabs(pad.left_stick.x) > kAnalogDeadzone) {
            const real_t sign = pad.left_stick.x >= 0 ? 1.0f : -1.0f;
            const real_t mag = (std::fabs(pad.left_stick.x) - kAnalogDeadzone) / (1.0f - kAnalogDeadzone);
            const real_t analog_steer = sign * std::clamp(mag, 0.0f, 1.0f);
            if (std::fabs(analog_steer) > std::fabs(steer)) steer = analog_steer;
        }
        constexpr real_t kTriggerDeadzone = 0.05f;
        if (pad.right_trigger > kTriggerDeadzone) {
            const real_t rt = std::clamp((pad.right_trigger - kTriggerDeadzone) / (1.0f - kTriggerDeadzone),
                                         0.0f, 1.0f);
            throttle = std::max(throttle, rt);
        }
        if (pad.left_trigger > kTriggerDeadzone) {
            const real_t lt = std::clamp((pad.left_trigger - kTriggerDeadzone) / (1.0f - kTriggerDeadzone),
                                         0.0f, 1.0f);
            brake = std::max(brake, lt);
        }
    }

    if (!match_playing(tree)) {
        steer = 0;
        throttle = 0;
        brake = 1.0f;
        handbrake = false;
    }

    const real_t prev_speed = velocity.length();
    const Vec2 old_fwd{std::cos(heading_), std::sin(heading_)};
    const real_t old_v_fwd = velocity.dot(old_fwd);

    // Steering and damped angular velocity: turning authority rises with speed,
    // and handbrake pivots the tail quicker while dropping lateral grip.
    const real_t steer_scale = std::clamp(prev_speed / 90.0f, 0.25f, 1.0f);
    const real_t reverse_flip = old_v_fwd < -15.0f ? -1.0f : 1.0f;
    const real_t handbrake_yaw = handbrake ? 1.35f : 1.0f;
    const real_t target_yaw = steer * reverse_flip * spec.steer_rate * steer_scale * handbrake_yaw;
    const real_t yaw_alpha = 1.0f - std::exp(-spec.yaw_damping * dt);
    angular_velocity_ += (target_yaw - angular_velocity_) * yaw_alpha;
    heading_ = wrap_angle(heading_ + angular_velocity_ * dt);

    // Project existing world velocity onto the new car orientation so turning
    // generates real lateral slip that terrain-material + tyre grip must resist.
    const Vec2 new_fwd{std::cos(heading_), std::sin(heading_)};
    const Vec2 new_right{-new_fwd.y, new_fwd.x};
    real_t v_fwd = velocity.dot(new_fwd);
    real_t v_lat = velocity.dot(new_right);

    braking_ = (brake > 0.1f && v_fwd > 8.0f) || handbrake || !match_playing(tree);
    handbraking_ = handbrake;

    if (throttle > 0.05f) {
        v_fwd += spec.accel * throttle * dt;
    }
    if (brake > 0.05f) {
        if (v_fwd > 8.0f) {
            v_fwd = std::max(0.0f, v_fwd - spec.brake_decel * brake * dt);
        } else if (match_playing(tree)) {
            v_fwd -= spec.accel * 0.55f * brake * dt;
        }
    }
    if (handbrake && std::fabs(v_fwd) > 5.0f) {
        const real_t sign = v_fwd >= 0 ? 1.0f : -1.0f;
        v_fwd = std::max(0.0f, std::fabs(v_fwd) - spec.brake_decel * 0.45f * dt) * sign;
    }

    if (throttle <= 0.05f && brake <= 0.05f) {
        v_fwd *= std::exp(-spec.coast_drag * dt);
    }
    if (off_road_) {
        v_fwd *= std::exp(-spec.verge_drag * dt);
    }
    v_fwd = std::clamp(v_fwd, -spec.reverse_max, spec.max_speed);

    const real_t eff_grip = handbrake ? spec.handbrake_lateral_grip : spec.lateral_grip;
    v_lat *= std::exp(-eff_grip * dt);

    velocity = new_fwd * v_fwd + new_right * v_lat;

    move_and_slide();

    off_road_ = false;
    bool hit_bank = false;
    if (course) {
        const CourseSample cs = course->sample_point(position);
        current_material_ = cs.material;
        course_distance_ = cs.distance;
        max_distance_ = std::max(max_distance_, cs.distance);
        off_road_ = cs.in_verge || cs.past_bank;

        const real_t max_off = course->get_road_half_width() + course->get_verge_width();
        if (std::fabs(cs.signed_offset) > max_off) {
            const real_t sign = cs.signed_offset >= 0 ? 1.0f : -1.0f;
            const Vec2 outward = cs.normal * sign;
            const real_t excess = std::fabs(cs.signed_offset) - max_off;
            position -= outward * excess;
            const real_t out_v = velocity.dot(outward);
            if (out_v > 0) {
                if (out_v > 65.0f) {
                    hit_bank = true;
                    shake_trauma_ = std::min(1.0f, shake_trauma_ + 0.48f);
                }
                velocity -= outward * out_v;
                velocity *= 0.72f;
            }
        }

        const real_t min_d = 36.0f;
        const real_t max_d = course->get_length() - 36.0f;
        if (cs.distance < min_d) {
            const RoutePose cap = course->sample_distance(min_d);
            position = cap.position + cap.normal * std::clamp(cs.signed_offset, -max_off, max_off);
            const real_t back_v = velocity.dot(-cap.tangent);
            if (back_v > 0) velocity += cap.tangent * back_v;
        } else if (cs.distance > max_d) {
            const RoutePose cap = course->sample_distance(max_d);
            position = cap.position + cap.normal * std::clamp(cs.signed_offset, -max_off, max_off);
            const real_t fwd_v = velocity.dot(cap.tangent);
            if (fwd_v > 0) velocity -= cap.tangent * fwd_v;
        }
    }

    const real_t post_lat = std::fabs(velocity.dot(new_right));
    const real_t post_speed = velocity.length();
    slip_ratio_ = std::clamp(post_lat / std::max(post_speed, 45.0f), 0.0f, 1.0f);

    // Emit material-derived tyre tracks and spray.
    const Vec2 rear_center = position - new_fwd * 12.0f;
    const Vec2 rear_left = rear_center - new_right * 8.0f;
    const Vec2 rear_right = rear_center + new_right * 8.0f;
    RallyEffects* effects = find_rally_effects(tree);
    if (effects) {
        if (has_prev_wheels_ && post_speed > 20.0f) {
            if (current_material_ == TerrainMaterial::Tarmac) {
                if (slip_ratio_ > 0.20f || handbrake || off_road_) {
                    const Color skid_col{30, 34, 40, 155};
                    effects->add_track(prev_rear_left_, rear_left, skid_col, 2.4f);
                    effects->add_track(prev_rear_right_, rear_right, skid_col, 2.4f);
                }
            } else if (current_material_ == TerrainMaterial::Gravel) {
                const Color rut_col{126, 98, 62, 145};
                const real_t w = (slip_ratio_ > 0.22f || handbrake) ? 3.0f : 1.8f;
                effects->add_track(prev_rear_left_, rear_left, rut_col, w);
                effects->add_track(prev_rear_right_, rear_right, rut_col, w);
            } else {
                if (tyre_ == TyreKind::Spiked) {
                    const Color stud_col{94, 128, 154, 175};
                    effects->add_track(prev_rear_left_, rear_left, stud_col, 1.4f);
                    effects->add_track(prev_rear_right_, rear_right, stud_col, 1.4f);
                } else if (slip_ratio_ > 0.16f || off_road_ || handbrake) {
                    const Color slush_col{142, 168, 188, 145};
                    effects->add_track(prev_rear_left_, rear_left, slush_col, 3.0f);
                    effects->add_track(prev_rear_right_, rear_right, slush_col, 3.0f);
                }
            }
        }
        effect_accum_ += delta;
        const Color verge_spray =
            current_material_ == TerrainMaterial::Ice ? kSnow : Color{208, 186, 144, 210};
        if (hit_bank) {
            for (int i = 0; i < 10; ++i) {
                const real_t ang = rand_unit(rng_) * kTwoPi;
                const real_t spd = 35.0f + rand_unit(rng_) * 95.0f;
                effects->spawn_spray(position, {std::cos(ang) * spd, std::sin(ang) * spd},
                                     verge_spray, 4.0f + rand_unit(rng_) * 3.0f, 0.42f);
            }
        } else if (effect_accum_ >= 0.045 && post_speed > 55.0f &&
                   (slip_ratio_ > 0.24f || off_road_ ||
                    current_material_ == TerrainMaterial::Gravel ||
                    (current_material_ == TerrainMaterial::Ice && tyre_ == TyreKind::Spiked))) {
            effect_accum_ = 0;
            const bool big = off_road_ || slip_ratio_ > 0.35f;
            Color spray_col = verge_spray;
            if (!off_road_) {
                if (current_material_ == TerrainMaterial::Tarmac) {
                    spray_col = Color{205, 212, 220, 170};
                } else if (current_material_ == TerrainMaterial::Gravel) {
                    spray_col = Color{208, 186, 144, 210};
                } else {
                    spray_col = kGlaze;
                }
            }
            const real_t jitter = (rand_unit(rng_) - 0.5f) * 32.0f;
            const Vec2 spray_vel = -new_fwd * (post_speed * 0.25f) + new_right * jitter;
            effects->spawn_spray(rear_left, spray_vel, spray_col, big ? 3.5f : 2.2f,
                                 big ? 0.36f : 0.24f);
            if (big || current_material_ == TerrainMaterial::Gravel) {
                effects->spawn_spray(rear_right, spray_vel, spray_col, big ? 3.5f : 2.2f,
                                     big ? 0.36f : 0.24f);
            }
        }
    }
    prev_rear_left_ = rear_left;
    prev_rear_right_ = rear_right;
    has_prev_wheels_ = true;

    shake_trauma_ = std::max(0.0f, shake_trauma_ - dt * 1.8f);
    sync_sprite();
    update_camera(delta, false);
}

bool RallyCar::_set(std::string_view key, const Value& value) {
    if (key == "tyre") {
        std::string name;
        if (!value.get(&name)) return false;
        if (name == "street") {
            tyre_ = TyreKind::Street;
            return true;
        }
        if (name == "gravel") {
            tyre_ = TyreKind::Gravel;
            return true;
        }
        if (name == "spiked") {
            tyre_ = TyreKind::Spiked;
            return true;
        }
        return false;
    }
    if (key == "start_distance") {
        return value.get(&start_distance_) && start_distance_ >= 0;
    }
    return CharacterBody2D::_set(key, value);
}

RallyStage::RallyStage() : HudStatus("RallyStage") { add_to_group("rally_stage"); }

void RallyStage::sync_par_time() {
    if (custom_time_limit_) return;
    if (const RallyCourse* course = find_rally_course(get_tree())) {
        time_limit_ = course->get_par_time();
    }
}

void RallyStage::_ready() { reset_run(); }

void RallyStage::reset_run() {
    sync_par_time();
    time_remaining_ = time_limit_;
    time_to_spare_ = 0;
    crossed_checkpoint_ = false;
    ended_time_ = 0;
    if (Match* match = find_match(get_tree())) match->reset();
    if (RallyEffects* effects = find_rally_effects(get_tree())) effects->clear();
    if (RallyCar* car = find_rally_car(get_tree())) car->reset_to_start();
}

real_t RallyStage::get_progress() const {
    const RallyCar* car = find_rally_car(get_tree());
    return car ? car->get_progress() : 0.0f;
}

void RallyStage::_physics_process(double delta) {
    SceneTree* tree = get_tree();
    const Input& input = tree->input();
    Match* match = find_match(tree);
    RallyCar* car = find_rally_car(tree);
    RallyCourse* course = find_rally_course(tree);

    const bool pointer_down = input.pointer().down;
    const bool tapped = pointer_down && !pointer_was_down_;
    pointer_was_down_ = pointer_down;

    if (input.is_action_just_pressed("next_stage") && course) {
        course->next_stage();
        reset_run();
        if (match) match->announce(course->get_stage_title(), 1.2);
        return;
    }

    if (input.is_action_just_pressed("switch_tyres") && car) {
        car->cycle_tyre();
        if (match && match->is_playing()) {
            char msg[32];
            std::snprintf(msg, sizeof msg, "%s TYRES", get_tyre_name(car->get_tyre()));
            match->announce(msg, 1.1);
        }
    }

    const bool playing = !match || match->is_playing();
    if (playing) {
        if (input.is_action_just_pressed("restart")) {
            reset_run();
            return;
        }
        time_remaining_ = std::max(0.0f, time_remaining_ - static_cast<real_t>(delta));
        if (car && course) {
            const real_t d = car->get_course_distance();
            if (!crossed_checkpoint_ && d >= course->get_checkpoint_distance()) {
                crossed_checkpoint_ = true;
                if (match) match->announce("CHECKPOINT", 1.0);
            }
            if (d >= course->get_finish_distance()) {
                time_to_spare_ = time_remaining_;
                if (match) match->win();
                return;
            }
        }
        if (time_remaining_ <= 0.0f) {
            if (match) match->lose();
        }
    } else {
        ended_time_ += delta;
        if (ended_time_ > 0.6 && (input.is_action_just_pressed("restart") || tapped)) {
            reset_run();
        }
    }
}

bool RallyStage::_set(std::string_view key, const Value& value) {
    if (key == "time_limit") {
        if (!value.get(&time_limit_) || time_limit_ <= 1.0f) return false;
        custom_time_limit_ = true;
        time_remaining_ = time_limit_;
        return true;
    }
    return HudStatus::_set(key, value);
}

std::string RallyStage::hud_text() const {
    const RallyCar* car = find_rally_car(get_tree());
    const char* tyre = car ? get_tyre_name(car->get_tyre()) : "STREET";
    char buf[64];
    std::snprintf(buf, sizeof buf, "%s  %.1fS", tyre, static_cast<double>(time_remaining_));
    return buf;
}

std::string RallyStage::summary_text() const {
    const RallyCourse* course = find_rally_course(get_tree());
    const RallyCar* car = find_rally_car(get_tree());
    const int stage_num = course ? course->get_stage() : 1;
    const char* mat =
        course ? (course->get_base_material() == TerrainMaterial::Tarmac
                      ? "tarmac"
                      : (course->get_base_material() == TerrainMaterial::Gravel ? "gravel" : "ice"))
               : "tarmac";
    const char* tyre = "street";
    if (car) {
        if (car->get_tyre() == TyreKind::Gravel) tyre = "gravel";
        else if (car->get_tyre() == TyreKind::Spiked) tyre = "spiked";
    }
    const int pct = static_cast<int>(std::lround(get_progress() * 100.0f));
    char buf[80];
    std::snprintf(buf, sizeof buf, "stage %d %s, tyre %s, time %.1fs, %d%%", stage_num, mat, tyre,
                  static_cast<double>(time_remaining_), pct);
    return buf;
}

void RallyHud::_draw(Canvas& canvas) {
    SceneTree* tree = get_tree();
    const Vec2 screen = tree->viewport_size;
    const InputDevice device = tree->input().active_device();
    const Match* match = find_match(tree);
    const RallyStage* stage = find_rally_stage(tree);
    const RallyCar* car = find_rally_car(tree);
    const RallyCourse* course = find_rally_course(tree);

    auto draw_panel = [&](Vec2 pos, Vec2 size) {
        canvas.fill_rect(pos, size, kHudPanel);
        canvas.stroke_rect(pos, size, kHudBorder);
    };

    const TerrainMaterial base_mat =
        course ? course->get_base_material() : TerrainMaterial::Tarmac;
    const Color stage_accent =
        base_mat == TerrainMaterial::Tarmac
            ? kStreetTint
            : (base_mat == TerrainMaterial::Gravel ? kGravelTan : kIceCyan);

    // Top-left: Stage name + progress bar (wide enough for "STAGE 2 . GRAVEL").
    draw_panel({10, 10}, {276, 44});
    canvas.draw_text({20, 16}, course ? course->get_stage_title() : "STAGE 1 . TARMAC", kSand, 2);
    const real_t prog = stage ? stage->get_progress() : 0.0f;
    canvas.fill_rect({20, 39}, {256, 6}, Color{36, 44, 58, 255});
    canvas.fill_rect({20, 39}, {256.0f * prog, 6}, stage_accent);

    // Top-centre: Countdown clock.
    const real_t rem = stage ? stage->get_time_remaining() : 0.0f;
    char clock_buf[16];
    std::snprintf(clock_buf, sizeof clock_buf, "%04.1f", static_cast<double>(rem));
    const Color clock_col = rem <= 4.0f ? kRed : (rem <= 8.0f ? kAmber : kSand);
    draw_panel({screen.x * 0.5f - 62.0f, 10}, {124, 44});
    canvas.draw_text({screen.x * 0.5f - 48.0f, 20}, clock_buf, clock_col, 3);

    // Top-right: Minimap + keyboard-only F1 hint.
    const Vec2 map_pos{screen.x - 154.0f, 10};
    const Vec2 map_size{144, 56};
    draw_panel(map_pos, map_size);
    if (course && !course->get_samples().empty()) {
        const auto& samples = course->get_samples();
        const Vec2 scale{124.0f / 3440.0f, 44.0f / 1040.0f};
        const Vec2 off{map_pos.x + 10.0f, map_pos.y + 6.0f};
        for (size_t i = 0; i + 4 < samples.size(); i += 4) {
            const Vec2 p0 = off + Vec2{samples[i].position.x * scale.x, samples[i].position.y * scale.y};
            const Vec2 p1 = off + Vec2{samples[i + 4].position.x * scale.x,
                                       samples[i + 4].position.y * scale.y};
            canvas.draw_line(p0, p1, Color{150, 175, 200, 220});
        }
        const RoutePose fin = course->sample_distance(course->get_finish_distance());
        const Vec2 fin_p = off + Vec2{fin.position.x * scale.x, fin.position.y * scale.y};
        canvas.fill_circle(fin_p, 2.5f, kRed);
        if (car) {
            const Vec2 car_p = off + Vec2{car->position.x * scale.x, car->position.y * scale.y};
            canvas.fill_circle(car_p, 3.0f, kAmber);
        }
    }
    const PromptGlyph f1_glyph = prompt_for_action("debug_collisions", device);
    if (f1_glyph.kind != PromptGlyphKind::None) {
        const real_t w = measure_prompt_line("", f1_glyph, " SHAPES", 1);
        draw_panel({screen.x - 22.0f - w, 70}, {w + 12.0f, 16});
        draw_prompt_line(canvas, {screen.x - 16.0f - w, 74}, "", f1_glyph, " SHAPES", 1,
                         Color{170, 186, 204, 240}, kSand);
    }

    // Bottom-left: Tyre badge, 5-segment grip bar, swap & stage prompts (clear of bottom footer).
    const TyreKind tyre = car ? car->get_tyre() : TyreKind::Street;
    const TerrainMaterial mat = car ? car->get_current_material() : base_mat;
    const SurfaceHandling& handling = get_surface_handling(mat, tyre);
    const real_t slip = car ? car->get_slip_ratio() : 0.0f;
    const bool off_road = car && car->is_off_road();
    const Color tyre_col =
        tyre == TyreKind::Spiked ? kIceCyan : (tyre == TyreKind::Gravel ? kGravelTan : kStreetTint);

    draw_panel({10, screen.y - 98.0f}, {244, 76});
    char tyre_label[32];
    std::snprintf(tyre_label, sizeof tyre_label, "TYRE: %s", get_tyre_name(tyre));
    canvas.draw_text({18, screen.y - 91.0f}, tyre_label, tyre_col, 2);

    const int filled_bars =
        off_road ? 1 : std::max(0, handling.grip_rating - (slip > 0.40f ? 1 : 0));
    const Color bar_col =
        (off_road || handling.grip_rating <= 1) ? kRed : (handling.grip_rating >= 4 ? kGreen : kAmber);
    for (int i = 0; i < 5; ++i) {
        const real_t bx = 18.0f + static_cast<real_t>(i) * 23.0f;
        canvas.fill_rect({bx, screen.y - 68.0f}, {20, 7},
                         i < filled_bars ? bar_col : Color{36, 44, 58, 255});
    }
    const char* grip_status = "SLIPPERY";
    Color status_col{180, 196, 212, 255};
    if (off_road) {
        grip_status = (mat == TerrainMaterial::Ice) ? "SNOWBANK" : "OFF-ROAD";
        status_col = kRed;
    } else if (slip > 0.35f) {
        grip_status = "LOW GRIP";
        status_col = kAmber;
    } else if (handling.grip_rating >= 4) {
        grip_status = "GOOD GRIP";
        status_col = kGreen;
    }
    canvas.draw_text({142, screen.y - 69.0f}, grip_status, status_col, 1);

    const PromptGlyph swap_glyph = prompt_for_action("switch_tyres", device);
    if (swap_glyph.kind != PromptGlyphKind::None) {
        draw_prompt_line(canvas, {18, screen.y - 52.0f}, "", swap_glyph, " SWAP TYRES", 1,
                         Color{190, 205, 222, 255}, kSand);
    }
    const PromptGlyph next_glyph = prompt_for_action("next_stage", device);
    if (next_glyph.kind != PromptGlyphKind::None) {
        draw_prompt_line(canvas, {18, screen.y - 37.0f}, "", next_glyph, " NEXT STAGE", 1,
                         Color{190, 205, 222, 255}, kSand);
    }

    // Bottom-right: Speedometer and brake/drift indicator.
    const int kmh = car ? static_cast<int>(std::lround(car->get_speed() * 0.56f)) : 0;
    char spd_buf[24];
    std::snprintf(spd_buf, sizeof spd_buf, "%3d KM/H", kmh);
    draw_panel({screen.x - 166.0f, screen.y - 68.0f}, {156, 46});
    canvas.draw_text({screen.x - 154.0f, screen.y - 59.0f}, spd_buf, kSand, 2);
    if (car && car->is_handbraking()) {
        canvas.draw_text({screen.x - 154.0f, screen.y - 36.0f}, "HANDBRAKE", kAmber, 1);
    } else if (car && car->is_braking()) {
        canvas.draw_text({screen.x - 154.0f, screen.y - 36.0f}, "BRAKE", kRed, 1);
    } else if (slip > 0.30f) {
        canvas.draw_text({screen.x - 154.0f, screen.y - 36.0f}, "DRIFT", kIceCyan, 1);
    } else {
        const PromptGlyph hb_glyph = prompt_for_action("handbrake", device);
        if (hb_glyph.kind != PromptGlyphKind::None) {
            draw_prompt_line(canvas, {screen.x - 154.0f, screen.y - 36.0f}, "", hb_glyph,
                             " HANDBRAKE", 1, Color{150, 168, 188, 255}, kSand);
        }
    }

    // Centre banner & end-of-stage overlay.
    if (match && !match->banner().empty()) {
        const bool ended = !match->is_playing();
        const real_t box_h = ended ? 126.0f : 48.0f;
        const real_t box_y = screen.y * 0.5f - box_h * 0.5f;
        canvas.fill_rect({0, box_y}, {screen.x, box_h}, Color{10, 14, 22, 210});

        auto centred = [&](std::string_view text, real_t y, int scale, Color color) {
            const real_t w = 8.0f * static_cast<real_t>(scale) * static_cast<real_t>(text.size());
            canvas.draw_text({(screen.x - w) * 0.5f, y}, text, color, scale);
        };

        const Color title_col =
            !ended ? kSand : (match->phase == Match::Phase::Won ? kGreen : kRed);
        centred(match->banner(), box_y + 10.0f, ended ? 4 : 3, title_col);

        if (ended && stage) {
            char detail[64];
            if (match->phase == Match::Phase::Won) {
                std::snprintf(detail, sizeof detail, "TIME TO SPARE: +%.1fS (%s)",
                              static_cast<double>(stage->get_time_to_spare()), get_tyre_name(tyre));
                centred(detail, box_y + 48.0f, 2, kIceCyan);
            } else {
                const int pct = static_cast<int>(std::lround(stage->get_progress() * 100.0f));
                const TyreKind rec = get_recommended_tyre(base_mat);
                if (tyre != rec) {
                    std::snprintf(detail, sizeof detail, "REACHED %d%% - TRY %s TYRES!", pct,
                                  get_tyre_name(rec));
                } else {
                    std::snprintf(detail, sizeof detail, "REACHED %d%%", pct);
                }
                centred(detail, box_y + 48.0f, 2, kAmber);
            }

            const PromptGlyph restart = prompt_for_action("restart", device);
            const std::string_view prefix =
                (device == InputDevice::Touch || device == InputDevice::Pen) ? "" : "PRESS ";
            draw_prompt_line_centered(canvas, screen.x, box_y + 74.0f, prefix, restart,
                                      " TO RETRY", 2, Color{190, 204, 220, 255}, kSand);
            if (swap_glyph.kind != PromptGlyphKind::None) {
                draw_prompt_line_centered(canvas, screen.x, box_y + 98.0f, "", swap_glyph,
                                          " SWAP TYRES", 1, Color{150, 168, 188, 255}, kSand);
            }
            if (next_glyph.kind != PromptGlyphKind::None) {
                draw_prompt_line_centered(canvas, screen.x, box_y + 111.0f, "", next_glyph,
                                          " NEXT STAGE", 1, Color{150, 168, 188, 255}, kSand);
            }
        }
    }
}

RallyCourse* find_rally_course(SceneTree* tree) {
    return static_cast<RallyCourse*>(first_in_group(tree, "rally_course"));
}
RallyEffects* find_rally_effects(SceneTree* tree) {
    return static_cast<RallyEffects*>(first_in_group(tree, "rally_effects"));
}
RallyCar* find_rally_car(SceneTree* tree) {
    return static_cast<RallyCar*>(first_in_group(tree, "rally_car"));
}
RallyStage* find_rally_stage(SceneTree* tree) {
    return static_cast<RallyStage*>(first_in_group(tree, "rally_stage"));
}

void register_time_to_spare_types(NodeRegistry& registry) {
    registry.add<RallyCourse>("RallyCourse");
    registry.add<RallyEffects>("RallyEffects");
    registry.add<RallyCar>("RallyCar");
    registry.add<RallyStage>("RallyStage");
    registry.add<RallyHud>("RallyHud");
}

}  // namespace pocket
