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
#include "engine/online/score_reporter.h"
#include "engine/physics/collision_shape_2d.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "engine/sprite_2d.h"
#include "engine/value.h"
#include "features/multiplayer.h"
#include "game/scenes.h"
#include "games/time_to_spare/rally_autopilot.h"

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
constexpr Color kMudAccent{196, 138, 86, 255};
constexpr Color kStreetTint{196, 210, 226, 255};
constexpr Color kHudMuted{170, 186, 204, 255};

constexpr int kEngineItem = 4;
constexpr int kContinueItem = RallyStage::kReadyItem;
constexpr int kShopItemCount = RallyStage::kShopItems;
static_assert(kContinueItem == kEngineItem + 1);
constexpr int64_t kShopPrices[] = {0, 40, 50, 60, 100};  // deciseconds
constexpr real_t kShopLeft = 124;
constexpr real_t kShopWidth = 472;
constexpr real_t kShopRowTop = 166;
constexpr real_t kShopRowHeight = 36;

std::string format_time(int64_t deciseconds) {
    const std::string sign = deciseconds < 0 ? "-" : "";
    return sign + std::to_string(std::abs(deciseconds / 10)) + "." +
           std::to_string(std::abs(deciseconds % 10)) + "S";
}

std::string format_bonus(int64_t deciseconds) {
    return (deciseconds < 0 ? "" : "+") + format_time(deciseconds);
}

int64_t to_bank_time(real_t seconds) { return std::lround(seconds * 10.0f); }

}  // namespace

int64_t rally_score(int stages_cleared, int64_t bank) {
    return static_cast<int64_t>(std::clamp(stages_cleared, 0, RallyCourse::kStageCount)) * kRallyStageScoreStep +
           std::clamp<int64_t>(bank, 0, kRallyMaxBank);
}
int rally_score_stages(int64_t score) { return static_cast<int>(score / kRallyStageScoreStep); }
int64_t rally_score_bank(int64_t score) { return score % kRallyStageScoreStep; }

std::string format_rally_score(int64_t score) {
    const std::string bank = format_bonus(rally_score_bank(score));
    const int stages = rally_score_stages(score);
    if (stages >= RallyCourse::kStageCount) return bank;
    return "DNF S" + std::to_string(stages + 1) + "  " + bank;
}

namespace {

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

// Stage 3 & 7 — Mud (bog woods).
constexpr Color kBog{72, 86, 52, 255};
constexpr Color kBogPatch{58, 70, 42, 255};
constexpr Color kMudVerge{82, 66, 46, 255};
constexpr Color kMudEdge{74, 52, 34, 255};
constexpr Color kMudRoad{104, 74, 48, 255};
constexpr Color kMudRut{68, 46, 28, 255};
constexpr Color kMudPuddle{84, 96, 86, 170};
constexpr Color kBogTreeDark{52, 74, 42, 255};
constexpr Color kBogTreeMid{70, 96, 54, 255};

// Stage 4 & 8 — Ice (mountain pass & frozen lake).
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

// 4 x 4 (material x tyre) handling matrix:
//   rows: 0 = Tarmac, 1 = Gravel, 2 = Mud, 3 = Ice
//   cols: 0 = Street, 1 = Gravel, 2 = Mud, 3 = Spiked
constexpr SurfaceHandling kHandlingMatrix[4][4] = {
    // Tarmac
    {
        {350.0f, 320.0f, 420.0f, 110.0f, 13.0f, 3.50f, 3.20f, 14.0f, 3.8f, 0.45f, 5},  // Street
        {320.0f, 265.0f, 330.0f, 100.0f, 8.50f, 2.60f, 2.95f, 11.0f, 2.4f, 0.55f, 3},  // Gravel
        {295.0f, 235.0f, 280.0f, 95.0f,  6.50f, 2.15f, 2.80f, 9.5f,  2.2f, 0.70f, 2},  // Mud
        {285.0f, 220.0f, 260.0f, 90.0f,  5.50f, 2.00f, 2.75f, 9.0f,  3.0f, 0.75f, 2},  // Spiked
    },
    // Gravel
    {
        {285.0f, 195.0f, 210.0f, 85.0f,  3.20f, 1.20f, 2.60f, 7.0f,  4.2f, 0.70f, 2},  // Street
        {335.0f, 300.0f, 390.0f, 105.0f, 10.5f, 2.90f, 3.20f, 12.5f, 2.2f, 0.50f, 5},  // Gravel
        {315.0f, 275.0f, 345.0f, 100.0f, 8.80f, 2.55f, 3.05f, 11.2f, 1.9f, 0.60f, 4},  // Mud
        {305.0f, 255.0f, 320.0f, 95.0f,  7.50f, 2.30f, 2.95f, 10.5f, 2.8f, 0.65f, 3},  // Spiked
    },
    // Mud
    {
        {215.0f, 115.0f, 140.0f, 65.0f,  1.30f, 0.60f, 2.25f, 5.2f,  5.5f, 1.45f, 1},  // Street
        {270.0f, 195.0f, 230.0f, 85.0f,  4.40f, 1.50f, 2.65f, 8.2f,  3.8f, 1.05f, 3},  // Gravel
        {318.0f, 285.0f, 360.0f, 100.0f, 9.60f, 2.70f, 3.15f, 12.0f, 2.0f, 0.75f, 5},  // Mud
        {245.0f, 155.0f, 185.0f, 75.0f,  2.60f, 1.05f, 2.40f, 6.2f,  4.6f, 1.25f, 2},  // Spiked
    },
    // Ice
    {
        {235.0f, 95.0f,  100.0f, 70.0f,  0.75f, 0.35f, 1.95f, 3.2f,  4.8f, 0.25f, 0},  // Street
        {265.0f, 145.0f, 155.0f, 80.0f,  1.35f, 0.55f, 2.35f, 4.5f,  4.2f, 0.35f, 1},  // Gravel
        {250.0f, 125.0f, 130.0f, 75.0f,  1.15f, 0.45f, 2.20f, 4.0f,  4.4f, 0.30f, 1},  // Mud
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

// Stage 3: Mud — bog woods S-bends and heavy rutted corners.
constexpr ControlCorner kMudCorners[] = {
    {{0, 520}, 0},
    {{760, 520}, 200},
    {{1060, 820}, 190},
    {{1620, 820}, 180},
    {{1620, 260}, 190},
    {{2260, 260}, 180},
    {{2580, 760}, 210},
    {{3440, 560}, 0},
};

// Stage 4: Ice — two tight switchbacks opening onto a frozen lake.
constexpr ControlCorner kIceCorners[] = {
    {{0, 260}, 0},
    {{980, 260}, 160},
    {{980, 740}, 160},
    {{1640, 740}, 210},
    {{1640, 280}, 170},
    {{2240, 620}, 340},
    {{3440, 620}, 0},
};

// Stage 5: Tarmac 2 — long alpine village circuit with chicane S-bends and hairpins.
constexpr ControlCorner kTarmac2Corners[] = {
    {{0, 280}, 0},
    {{960, 280}, 180},
    {{1340, 620}, 170},
    {{1860, 620}, 160},
    {{2220, 280}, 160},
    {{2960, 280}, 145},
    {{2960, 660}, 145},
    {{2320, 660}, 145},
    {{2320, 1080}, 145},
    {{3340, 1080}, 170},
    {{3680, 1420}, 170},
    {{4320, 1420}, 150},
    {{4320, 960}, 150},
    {{3820, 960}, 150},
    {{3820, 480}, 150},
    {{4540, 480}, 170},
    {{4860, 740}, 190},
    {{5600, 740}, 0},
};

// Stage 6: Gravel 2 — long timber canyon with double hairpins and S-switchbacks.
constexpr ControlCorner kGravel2Corners[] = {
    {{0, 1360}, 0},
    {{840, 1360}, 170},
    {{1200, 980}, 160},
    {{1200, 640}, 145},
    {{660, 640}, 145},
    {{660, 260}, 145},
    {{1840, 260}, 155},
    {{1840, 760}, 150},
    {{2340, 760}, 160},
    {{2680, 1140}, 160},
    {{2680, 1420}, 145},
    {{3440, 1420}, 145},
    {{3440, 980}, 145},
    {{4260, 980}, 145},
    {{4260, 620}, 145},
    {{3660, 620}, 145},
    {{3660, 260}, 145},
    {{4860, 260}, 150},
    {{4860, 760}, 165},
    {{5800, 760}, 0},
};

// Stage 7: Mud 2 — long peatland stage with deep switchbacks and S-chicanes.
constexpr ControlCorner kMud2Corners[] = {
    {{0, 460}, 0},
    {{820, 460}, 175},
    {{1160, 860}, 165},
    {{1620, 860}, 145},
    {{1620, 1380}, 145},
    {{2300, 1380}, 145},
    {{2300, 340}, 145},
    {{3040, 340}, 145},
    {{3040, 860}, 150},
    {{3440, 1240}, 150},
    {{3960, 1240}, 145},
    {{3960, 740}, 145},
    {{4540, 740}, 145},
    {{4540, 320}, 145},
    {{5080, 320}, 155},
    {{5080, 860}, 170},
    {{5800, 860}, 0},
};

// Stage 8: Ice 2 — long glacier switchbacks leading onto a vast frozen lake.
constexpr ControlCorner kIce2Corners[] = {
    {{0, 300}, 0},
    {{860, 300}, 150},
    {{860, 880}, 150},
    {{1480, 880}, 150},
    {{1480, 300}, 150},
    {{2120, 300}, 150},
    {{2120, 1360}, 150},
    {{2780, 1360}, 150},
    {{2780, 820}, 155},
    {{3240, 440}, 155},
    {{3760, 440}, 150},
    {{3760, 1340}, 150},
    {{4380, 1340}, 165},
    {{4640, 920}, 280},
    {{5800, 920}, 0},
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
        case TerrainMaterial::Mud: return kMudRoad;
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
    } else if (material == TerrainMaterial::Mud) {
        mat_idx = 2;
    } else if (material == TerrainMaterial::Ice) {
        mat_idx = 3;
    }
    const int tyre_idx = std::clamp(static_cast<int>(tyre), 0, 3);
    return kHandlingMatrix[mat_idx][tyre_idx];
}

const char* get_tyre_name(TyreKind tyre) {
    switch (tyre) {
        case TyreKind::Street: return "STREET";
        case TyreKind::Gravel: return "GRAVEL";
        case TyreKind::Mud: return "MUD";
        case TyreKind::Spiked: return "SPIKED";
    }
    return "STREET";
}

const char* get_material_name(TerrainMaterial material) {
    switch (material) {
        case TerrainMaterial::Tarmac: return "TARMAC";
        case TerrainMaterial::Gravel: return "GRAVEL";
        case TerrainMaterial::Mud: return "MUD";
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
        case TerrainMaterial::Mud: return TyreKind::Mud;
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
    const int clamped = ((stage_number - 1) % kStageCount + kStageCount) % kStageCount + 1;
    if (clamped == stage_ && !samples_.empty()) return;
    stage_ = clamped;
    surface_patches_.clear();
    rebuild_course();
}

void RallyCourse::next_stage() { set_stage(stage_ % kStageCount + 1); }

void RallyCourse::add_surface_patch(real_t start_dist, real_t end_dist, TerrainMaterial material) {
    if (end_dist <= start_dist) return;
    surface_patches_.push_back(SurfacePatch{start_dist, end_dist, material});
}

void RallyCourse::clear_surface_patches() { surface_patches_.clear(); }

TerrainMaterial RallyCourse::get_stage_material(int stage) {
    // Each lap of four stages runs tarmac, gravel, mud, then ice.
    static constexpr TerrainMaterial kMaterials[] = {TerrainMaterial::Tarmac, TerrainMaterial::Gravel,
                                                     TerrainMaterial::Mud, TerrainMaterial::Ice};
    return kMaterials[((stage - 1) % 4 + 4) % 4];
}

const char* RallyCourse::get_stage_title(int stage) {
    switch (stage) {
        case 1: return "STG 1 . TARMAC";
        case 2: return "STG 2 . GRAVEL";
        case 3: return "STG 3 . MUD";
        case 4: return "STG 4 . ICE";
        case 5: return "STG 5 . TARMAC 2";
        case 6: return "STG 6 . GRAVEL 2";
        case 7: return "STG 7 . MUD 2";
        case 8: return "STG 8 . ICE 2";
    }
    return "STG 1 . TARMAC";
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
    world_min_ = {0, 0};
    world_max_ = {3440, 1040};
    switch (stage_) {
        case 1:
            base_material_ = TerrainMaterial::Tarmac;
            par_time_ = 18.0f;
            corners = kTarmacCorners;
            corner_count = static_cast<int>(sizeof(kTarmacCorners) / sizeof(kTarmacCorners[0]));
            break;
        case 2:
            base_material_ = TerrainMaterial::Gravel;
            par_time_ = 20.0f;
            corners = kGravelCorners;
            corner_count = static_cast<int>(sizeof(kGravelCorners) / sizeof(kGravelCorners[0]));
            break;
        case 3:
            base_material_ = TerrainMaterial::Mud;
            par_time_ = 21.0f;
            corners = kMudCorners;
            corner_count = static_cast<int>(sizeof(kMudCorners) / sizeof(kMudCorners[0]));
            break;
        case 4:
            base_material_ = TerrainMaterial::Ice;
            par_time_ = 22.0f;
            has_lake_ = true;
            lake_center_ = {2720, 620};
            lake_radii_ = {490, 235};
            corners = kIceCorners;
            corner_count = static_cast<int>(sizeof(kIceCorners) / sizeof(kIceCorners[0]));
            break;
        case 5:
            base_material_ = TerrainMaterial::Tarmac;
            par_time_ = 40.0f;
            world_max_ = {5600, 1680};
            corners = kTarmac2Corners;
            corner_count = static_cast<int>(sizeof(kTarmac2Corners) / sizeof(kTarmac2Corners[0]));
            break;
        case 6:
            base_material_ = TerrainMaterial::Gravel;
            par_time_ = 44.0f;
            world_max_ = {5800, 1680};
            corners = kGravel2Corners;
            corner_count = static_cast<int>(sizeof(kGravel2Corners) / sizeof(kGravel2Corners[0]));
            break;
        case 7:
            base_material_ = TerrainMaterial::Mud;
            par_time_ = 46.0f;
            world_max_ = {5800, 1680};
            corners = kMud2Corners;
            corner_count = static_cast<int>(sizeof(kMud2Corners) / sizeof(kMud2Corners[0]));
            break;
        default:
            base_material_ = TerrainMaterial::Ice;
            par_time_ = 48.0f;
            world_max_ = {5800, 1680};
            has_lake_ = true;
            lake_center_ = {5040, 920};
            lake_radii_ = {560, 290};
            corners = kIce2Corners;
            corner_count = static_cast<int>(sizeof(kIce2Corners) / sizeof(kIce2Corners[0]));
            break;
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
    build_road_boxes();

    total_length_ = dist;
    finish_distance_ = std::max(start_distance_ + 200.0f, total_length_ - 360.0f);
    place_checkpoints();
    build_scenery();
}

void RallyCourse::place_checkpoints() {
    // Split the route into near-equal sections about checkpoint_spacing long,
    // with a checkpoint between each pair and at least one per stage.
    const real_t span = finish_distance_ - start_distance_;
    const int sections = std::max(2, static_cast<int>(std::lround(span / checkpoint_spacing_)));
    checkpoints_.clear();
    for (int i = 1; i < sections; ++i) {
        checkpoints_.push_back(start_distance_ + span * static_cast<real_t>(i) / static_cast<real_t>(sections));
    }
}

void RallyCourse::build_scenery() {
    ground_patches_.clear();
    props_.clear();
    uint32_t rng = 0x51a79e31u ^ (static_cast<uint32_t>(stage_) * 0x9e3779b9u);

    const real_t world_w = std::max(320.0f, world_max_.x - world_min_.x);
    const real_t world_h = std::max(240.0f, world_max_.y - world_min_.y);
    const real_t area_scale = (world_w * world_h) / (3440.0f * 1040.0f);

    // Terrain contour / field patches.
    const int patch_count = static_cast<int>(std::lround(60.0f * area_scale));
    for (int i = 0; i < patch_count; ++i) {
        const Vec2 pos{world_min_.x + 80.0f + rand_unit(rng) * (world_w - 160.0f),
                       world_min_.y + 60.0f + rand_unit(rng) * (world_h - 120.0f)};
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

    // Chevron turn signs on the outside of sharp bends.
    if (stage_ >= 5 || base_material_ != TerrainMaterial::Tarmac) {
        real_t last_chevron_d = -300.0f;
        for (real_t d = 460.0f; d < finish_distance_ - 180.0f; d += 30.0f) {
            if (d - last_chevron_d < 200.0f) continue;
            const RoutePose a = sample_distance(d - 30.0f);
            const RoutePose b = sample_distance(d + 30.0f);
            const real_t turn = wrap_angle(b.heading - a.heading);
            if (std::fabs(turn) < 0.22f) continue;
            const RoutePose mid = sample_distance(d);
            const real_t outside = turn >= 0 ? -1.0f : 1.0f;
            const Vec2 pos = mid.position + mid.normal * (outside * (road_half_width_ + 22.0f));
            props_.push_back(SceneryProp{pos, {}, 10.0f, 2, {}, {}});
            last_chevron_d = d;
        }
    }

    // Stage-specific scenery outside the verge clearance.
    const real_t clearance = road_half_width_ + verge_width_ + 32.0f;
    if (base_material_ == TerrainMaterial::Tarmac) {
        // Village cottages along tarmac routes.
        const int cottage_count = static_cast<int>(std::lround(22.0f * area_scale));
        for (int i = 0; i < cottage_count; ++i) {
            const Vec2 pos{world_min_.x + 140.0f + rand_unit(rng) * (world_w - 280.0f),
                           world_min_.y + 100.0f + rand_unit(rng) * (world_h - 200.0f)};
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

    const int base_props = base_material_ == TerrainMaterial::Tarmac ? 110 : 160;
    const int prop_count = static_cast<int>(std::lround(static_cast<real_t>(base_props) * area_scale));
    for (int i = 0; i < prop_count; ++i) {
        const Vec2 pos{world_min_.x + 48.0f + rand_unit(rng) * (world_w - 96.0f),
                       world_min_.y + 48.0f + rand_unit(rng) * (world_h - 96.0f)};
        if (is_point_on_lake(pos)) continue;
        const CourseSample cs = sample_point(pos);
        if (std::fabs(cs.signed_offset) < clearance) continue;
        const bool is_rock = (base_material_ != TerrainMaterial::Tarmac) && rand_unit(rng) < 0.24f;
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

void RallyCourse::build_road_boxes() {
    road_boxes_.clear();
    for (size_t first = 0; first + 1 < samples_.size(); first += kSegmentsPerBox) {
        RoadBox box{samples_[first].position, samples_[first].position};
        const size_t last = std::min(first + kSegmentsPerBox, samples_.size() - 1);
        for (size_t i = first; i <= last; ++i) {
            const Vec2 at = samples_[i].position;
            box.min = {std::min(box.min.x, at.x), std::min(box.min.y, at.y)};
            box.max = {std::max(box.max.x, at.x), std::max(box.max.y, at.y)};
        }
        road_boxes_.push_back(box);
    }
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

    // The road is no further than the furthest corner of any box, and a
    // segment no nearer than its box. The extra pixel allows for rounding.
    real_t limit = std::numeric_limits<real_t>::max();
    for (const RoadBox& box : road_boxes_) {
        const Vec2 far{std::max(p.x - box.min.x, box.max.x - p.x), std::max(p.y - box.min.y, box.max.y - p.y)};
        limit = std::min(limit, far.length() + 1);
    }
    for (size_t i = 0; i + 1 < samples_.size(); ++i) {
        if (i % kSegmentsPerBox == 0) {
            const RoadBox& box = road_boxes_[i / kSegmentsPerBox];
            const Vec2 near{std::max({box.min.x - p.x, p.x - box.max.x, 0.0f}),
                            std::max({box.min.y - p.y, p.y - box.max.y, 0.0f})};
            if (near.length() > limit) {
                i += kSegmentsPerBox - 1;
                continue;
            }
        }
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
        if (!value.get(&s) || s < 1 || s > kStageCount) return false;
        set_stage(s);
        return true;
    }
    if (key == "checkpoint_spacing") {
        if (!value.get(&checkpoint_spacing_) || !(checkpoint_spacing_ >= 200.0f)) return false;
        place_checkpoints();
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

    Color bg_col = kMeadow;
    Color patch_col = kMeadowLight;
    Color verge_col = kTarmacVerge;
    Color edge_col = kAsphaltEdge;
    if (base_material_ == TerrainMaterial::Gravel) {
        bg_col = kForest;
        patch_col = kForestDark;
        verge_col = kGravelVerge;
        edge_col = kGravelEdge;
    } else if (base_material_ == TerrainMaterial::Mud) {
        bg_col = kBog;
        patch_col = kBogPatch;
        verge_col = kMudVerge;
        edge_col = kMudEdge;
    } else if (base_material_ == TerrainMaterial::Ice) {
        bg_col = kSnow;
        patch_col = kSnowShade;
        verge_col = kSnowShadow;
        edge_col = kPackedEdge;
    }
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
        } else if (seg_mat == TerrainMaterial::Mud) {
            draw_quad_ribbon(canvas, a.position + a.normal * 16.0f, b.position + b.normal * 16.0f,
                             a.normal, b.normal, 7.0f, kMudRut);
            draw_quad_ribbon(canvas, a.position - a.normal * 16.0f, b.position - b.normal * 16.0f,
                             a.normal, b.normal, 7.0f, kMudRut);
            if ((i % 7) < 2) {
                const real_t side = ((i / 7) % 2 == 0) ? 10.0f : -10.0f;
                draw_quad_ribbon(canvas, a.position + a.normal * side, b.position + b.normal * side,
                                 a.normal, b.normal, 12.0f, kMudPuddle);
            }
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
    for (const real_t checkpoint : checkpoints_) draw_gate(checkpoint, kAmber, false);
    draw_gate(finish_distance_, kRed, true);

    // Stage scenery props.
    for (const SceneryProp& prop : props_) {
        const Vec2 pad{prop.radius + 10.0f, prop.radius + 10.0f};
        if (!rect_overlaps(prop.pos - pad, prop.pos + pad, vis_min, vis_max)) continue;
        if (prop.kind == 0) {
            canvas.fill_circle(prop.pos + Vec2{4, 5}, prop.radius, Color{20, 32, 48, 56});
            if (base_material_ == TerrainMaterial::Tarmac) {
                canvas.fill_circle(prop.pos, prop.radius, kLeafDark);
                canvas.fill_circle(prop.pos - Vec2{2, 2}, prop.radius * 0.72f, kLeafMid);
            } else if (base_material_ == TerrainMaterial::Mud) {
                canvas.fill_circle(prop.pos, prop.radius, kBogTreeDark);
                canvas.fill_circle(prop.pos - Vec2{2, 2}, prop.radius * 0.72f, kBogTreeMid);
            } else {
                canvas.fill_circle(prop.pos, prop.radius, kPineDark);
                canvas.fill_circle(prop.pos - Vec2{2, 2}, prop.radius * 0.72f, kPineMid);
                if (base_material_ == TerrainMaterial::Ice) {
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
        tyre_ = TyreKind::Mud;
    } else if (tyre_ == TyreKind::Mud) {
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
        if (start_lateral_ != 0) position += pose.normal * start_lateral_;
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
    const real_t column_turn = kTwoPi / static_cast<real_t>(cols);
    const int col = static_cast<int>(std::lround(wrapped / column_turn)) % cols;
    // The sheet has the nearest heading; turn it the rest of the way.
    sprite_->rotation = std::remainder(wrapped - static_cast<real_t>(col) * column_turn, kTwoPi);
    const int row = (sprite_->vframes > 1 && braking_) ? 1 : 0;
    sprite_->set_frame_coords(col, row);
}

static RallyInput read_rally_input(const Input& input) {
    real_t steer = input.get_axis("move_left", "move_right");
    real_t throttle = std::max(input.get_action_strength("move_up"),
                               input.get_action_strength("accelerate"));
    real_t brake = std::max(input.get_action_strength("move_down"),
                            input.get_action_strength("brake"));
    const bool handbrake = input.is_action_pressed("handbrake");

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
    return {steer, throttle, brake, handbrake};
}

void RallyCar::set_command(const RallyInput& command) {
    local_input_ = false;
    command_ = command;
}

void RallyCar::set_start(real_t distance, real_t lateral) {
    start_distance_ = distance;
    start_lateral_ = lateral;
}

void RallyCar::set_contact(bool contact) {
    contact_ = contact;
    collision_layer = contact ? kLayerPlayer : 0;
    collision_mask = contact ? (kLayerWorld | kLayerPlayer) : kLayerWorld;
}

namespace {
enum CarFlags : uint8_t {
    kBraking = 1,
    kHandbraking = 2,
    kOffRoad = 4,
    kEngine = 8,
    kContact = 16,
    kVisible = 32,
};
}  // namespace

void RallyCar::write_state(StateBuffer& out) const {
    out.put(position.x);
    out.put(position.y);
    out.put(velocity.x);
    out.put(velocity.y);
    out.put(heading_);
    out.put(angular_velocity_);
    out.put(slip_ratio_);
    out.put(course_distance_);
    out.put(max_distance_);
    out.put(shake_trauma_);
    out.put(static_cast<uint8_t>((braking_ ? kBraking : 0) | (handbraking_ ? kHandbraking : 0) |
                                 (off_road_ ? kOffRoad : 0) | (engine_upgraded_ ? kEngine : 0) |
                                 (contact_ ? kContact : 0) | (visible ? kVisible : 0)));
    out.put(static_cast<uint8_t>(tyre_));
    out.put(static_cast<uint8_t>(current_material_));
}

bool RallyCar::read_state(StateBuffer& in) {
    real_t values[10]{};
    uint8_t flags = 0;
    uint8_t tyre = 0;
    uint8_t material = 0;
    for (real_t& v : values) in.get(v);
    in.get(flags);
    in.get(tyre);
    in.get(material);
    if (!in.ok() || tyre > static_cast<uint8_t>(TyreKind::Spiked) ||
        material > static_cast<uint8_t>(TerrainMaterial::HardBank)) {
        return false;
    }
    for (real_t v : values) {
        if (!std::isfinite(v)) return false;
    }
    position = {values[0], values[1]};
    velocity = {values[2], values[3]};
    heading_ = values[4];
    angular_velocity_ = values[5];
    slip_ratio_ = values[6];
    course_distance_ = values[7];
    max_distance_ = values[8];
    shake_trauma_ = values[9];
    braking_ = (flags & kBraking) != 0;
    handbraking_ = (flags & kHandbraking) != 0;
    off_road_ = (flags & kOffRoad) != 0;
    engine_upgraded_ = (flags & kEngine) != 0;
    visible = (flags & kVisible) != 0;
    set_contact((flags & kContact) != 0);
    tyre_ = static_cast<TyreKind>(tyre);
    current_material_ = static_cast<TerrainMaterial>(material);
    sync_sprite();
    return true;
}

void RallyCar::_physics_process(double delta) {
    SceneTree* tree = get_tree();
    RallyStage* stage = find_rally_stage(tree);
    // A networked car stays put until GO, and while it is off the course.
    if (stage && stage->is_held(tree->get_physics_tick(), slot_)) return;
    const RallyInput command = !local_input_ ? command_ :
        (stage ? stage->read_local_input() : read_rally_input(tree->input()));
    const real_t dt = static_cast<real_t>(delta);
    const RallyCourse* course = find_rally_course(tree);
    if (course) {
        current_material_ = course->sample_point(position).material;
    }
    const SurfaceHandling& spec = get_surface_handling(current_material_, tyre_);

    real_t steer = command.steer;
    real_t throttle = command.throttle;
    real_t brake = command.brake;
    bool handbrake = command.handbrake;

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
        v_fwd += spec.accel * (engine_upgraded_ ? 1.15f : 1.0f) * throttle * dt;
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
    // Re-predicted ticks leave no tracks or spray.
    RallyEffects* effects = tree->allows(Feedback::Responsive) ? find_rally_effects(tree) : nullptr;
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
            } else if (current_material_ == TerrainMaterial::Mud) {
                const Color mud_rut_col{56, 38, 22, 185};
                const real_t w = (slip_ratio_ > 0.18f || handbrake) ? 3.6f : 2.6f;
                effects->add_track(prev_rear_left_, rear_left, mud_rut_col, w);
                effects->add_track(prev_rear_right_, rear_right, mud_rut_col, w);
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
            current_material_ == TerrainMaterial::Ice
                ? kSnow
                : (current_material_ == TerrainMaterial::Mud ? Color{92, 62, 38, 220}
                                                             : Color{208, 186, 144, 210});
        if (hit_bank) {
            for (int i = 0; i < 10; ++i) {
                const real_t ang = rand_unit(rng_) * kTwoPi;
                const real_t spd = 35.0f + rand_unit(rng_) * 95.0f;
                effects->spawn_spray(position, {std::cos(ang) * spd, std::sin(ang) * spd},
                                     verge_spray, 4.0f + rand_unit(rng_) * 3.0f, 0.42f);
            }
        } else if (effect_accum_ >= 0.045 &&
                   ((post_speed > 55.0f &&
                     (slip_ratio_ > 0.24f || off_road_ ||
                      current_material_ == TerrainMaterial::Gravel ||
                      (current_material_ == TerrainMaterial::Ice && tyre_ == TyreKind::Spiked))) ||
                    (current_material_ == TerrainMaterial::Mud && post_speed > 45.0f))) {
            effect_accum_ = 0;
            const bool big = off_road_ || slip_ratio_ > 0.35f;
            Color spray_col = verge_spray;
            if (!off_road_) {
                if (current_material_ == TerrainMaterial::Tarmac) {
                    spray_col = Color{205, 212, 220, 170};
                } else if (current_material_ == TerrainMaterial::Gravel) {
                    spray_col = Color{208, 186, 144, 210};
                } else if (current_material_ == TerrainMaterial::Mud) {
                    spray_col = Color{92, 62, 38, 220};
                } else {
                    spray_col = kGlaze;
                }
            }
            const real_t jitter = (rand_unit(rng_) - 0.5f) * 32.0f;
            const Vec2 spray_vel = -new_fwd * (post_speed * 0.25f) + new_right * jitter;
            effects->spawn_spray(rear_left, spray_vel, spray_col, big ? 3.5f : 2.2f,
                                 big ? 0.36f : 0.24f);
            if (big || current_material_ == TerrainMaterial::Gravel ||
                current_material_ == TerrainMaterial::Mud) {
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
        if (name == "mud") {
            tyre_ = TyreKind::Mud;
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
    if (key == "slot") return value.get(&slot_) && slot_ >= 0 && slot_ < kMaxSlots;
    if (key == "local_input") return value.get(&local_input_);
    return CharacterBody2D::_set(key, value);
}

void RallyCamera::_ready() {
    Camera2D::_ready();
    snap();
}

void RallyCamera::snap() {
    if (const RallyCourse* course = find_rally_course(get_tree())) {
        const Vec2 wmin = course->get_world_min();
        const Vec2 wmax = course->get_world_max();
        limit_left = wmin.x;
        limit_top = wmin.y;
        limit_right = wmax.x;
        limit_bottom = wmax.y;
    }
    follow(0.0, true);
}

void RallyCamera::_physics_process(double delta) {
    Camera2D::_physics_process(delta);
    follow(delta, false);
}

void RallyCamera::follow(double delta, bool snap) {
    SceneTree* tree = get_tree();
    const RallyCar* car = find_rally_car(tree, slot_);
    if (!car) return;
    Vec2 lead = car->velocity * 0.30f;
    const real_t lead_len = lead.length();
    if (lead_len > 95.0f) lead = lead * (95.0f / lead_len);
    Vec2 shake{};
    const real_t trauma = car->get_shake_trauma();
    if (trauma > 0.01f) {
        const real_t mag = trauma * trauma * 7.0f;
        const real_t t = static_cast<real_t>(tree->get_physics_tick()) * 1.7f;
        shake = {std::sin(t * 2.3f) * mag, std::cos(t * 3.1f) * mag};
    }
    const Vec2 target = car->get_draw_transform().origin + lead + shake;
    if (snap) {
        position = target;
    } else {
        const real_t alpha = 1.0f - std::exp(-6.5f * static_cast<real_t>(delta));
        position = position + (target - position) * alpha;
    }
}

bool RallyCamera::_set(std::string_view key, const Value& value) {
    if (key == "slot") return value.get(&slot_) && slot_ >= 0 && slot_ < RallyCar::kMaxSlots;
    return Camera2D::_set(key, value);
}

RallyStage::RallyStage() : HudStatus("RallyStage") { add_to_group("rally_stage"); }

void RallyStage::sync_par_time() {
    if (custom_time_limit_) return;
    if (const RallyCourse* course = find_rally_course(get_tree())) {
        time_limit_ = course->get_par_time();
    }
}

// One driver for each car slot in the scene, and at least the local one.
void RallyStage::size_drivers() {
    int count = local_slot_ + 1;
    if (SceneTree* tree = get_tree()) {
        for (Node* node : tree->get_nodes_in_group("rally_car")) {
            count = std::max(count, static_cast<RallyCar*>(node)->get_slot() + 1);
        }
    }
    drivers_.assign(static_cast<size_t>(count), RallyDriver{});
    for (RallyDriver& driver : drivers_) driver.retries_left = retries_;
}

const RallyDriver* RallyStage::get_driver(int slot) const {
    if (slot < 0 || slot >= get_driver_count()) return nullptr;
    return &drivers_[static_cast<size_t>(slot)];
}

RallyCar* RallyStage::get_local_car() const { return find_rally_car(get_tree(), local_slot_); }

RallyInput RallyStage::read_local_input() {
    const SceneTree* tree = get_tree();
    const Input& input = tree->input();
    const PointerState& pointer = input.pointer();
    const bool contact = pointer.down && !pointer.cancelled &&
        (pointer.kind == PointerKind::Touch || (pointer.kind == PointerKind::Pen && !pointer.eraser));
    if (!contact) {
        swipe_ = Swipe::Idle;
    } else if (tree->paused || phase_ != Phase::Racing) {
        swipe_ = Swipe::WaitForLift;
    } else if (swipe_ == Swipe::Idle) {
        swipe_origin_ = pointer.position;
        swipe_ = Swipe::Driving;
    }

    if (tree->paused) return {};
    RallyInput command = read_rally_input(input);
    if (swipe_ == Swipe::Driving) {
        // Measure from the first contact, so vertical and horizontal swipes
        // can be combined without separate steering and pedal controls.
        constexpr real_t dead_zone = 8;
        constexpr real_t full_travel = 56;
        auto axis = [](real_t distance) {
            const real_t strength = std::clamp((std::fabs(distance) - dead_zone) / (full_travel - dead_zone),
                                               0.0f, 1.0f);
            return std::copysign(strength, distance);
        };
        const Vec2 drag = pointer.position - swipe_origin_;
        const real_t steer = axis(drag.x);
        const real_t pedal = axis(-drag.y);
        if (steer != 0 || pedal != 0) {
            command.steer = steer;
            command.throttle = std::max(0.0f, pedal);
            command.brake = std::max(0.0f, -pedal);
        }
    }
    return command;
}

void RallyStage::_ready() {
    size_drivers();
    if (practice_) reset_stage();
    else start_run();
    // A room with other members races this stage together.
    if (!practice_) {
        if (auto* net = static_cast<MultiplayerSession*>(first_in_group(get_tree(), "rally_net_session"))) {
            net->enter_match(*get_tree());
        }
    }
    // An unattended run plays the local driver.
    if (get_tree()->autoplay) add_child<RallyAutopilot>();
}

int64_t RallyStage::get_item_price(int item) {
    return item >= 0 && item < kContinueItem ? kShopPrices[item] : 0;
}

void RallyStage::_exit_tree() {
    if (auto* net = static_cast<MultiplayerSession*>(first_in_group(get_tree(), "rally_net_session"))) {
        net->leave_match(*get_tree());
    }
}

bool RallyStage::is_held(uint64_t tick, int slot) const {
    if (net_role_ == NetRole::Solo) return false;
    if (phase_ != Phase::Racing || go_tick_ == 0 || tick < go_tick_) return true;
    const RallyDriver* driver = get_driver(slot);
    return !driver || !driver->present;
}

RallyDriver* RallyStage::edit_driver(int slot) {
    if (slot < 0 || slot >= get_driver_count()) return nullptr;
    return &drivers_[static_cast<size_t>(slot)];
}

void RallyStage::begin_host(int slot_count) {
    SceneTree* tree = get_tree();
    net_role_ = NetRole::Host;
    go_tick_ = 0;
    if (RallyCar* first = find_rally_car(tree)) grid_start_ = first->get_start_distance();
    drivers_.assign(static_cast<size_t>(std::clamp(slot_count, 1, RallyCar::kMaxSlots)), RallyDriver{});
    grid_of_slot_.assign(drivers_.size(), -1);
    for (int slot = 0; slot < get_driver_count(); ++slot) park_driver(slot);
    phase_ = Phase::Racing;
    if (Match* match = find_match(tree)) match->reset();
}

void RallyStage::begin_client(int slot_count, int local_slot) {
    SceneTree* tree = get_tree();
    net_role_ = NetRole::Client;
    go_tick_ = 0;
    countdown_cue_ = -1;
    drivers_.assign(static_cast<size_t>(std::clamp(slot_count, 1, RallyCar::kMaxSlots)), RallyDriver{});
    for (RallyDriver& driver : drivers_) driver.present = false;
    grid_of_slot_.assign(drivers_.size(), -1);
    local_slot_ = std::clamp(local_slot, 0, get_driver_count() - 1);
    if (RallyCar* car = find_rally_car(tree)) {
        grid_start_ = car->get_start_distance();
        car->set_slot(local_slot_);
        car->set_command({});
        Node* sprite = car->get_node("Sprite");
        if (Sprite2D* body = sprite ? sprite->as_sprite2d() : nullptr) body->modulate = slot_tint(local_slot_);
    }
    for (Node* node : tree->get_nodes_in_group("rally_camera")) {
        auto* cam = static_cast<RallyCamera*>(node);
        cam->set_slot(local_slot_);
        cam->snap();
    }
    phase_ = Phase::Racing;
    if (Match* match = find_match(tree)) match->reset();
}

// Each slot's car colour, the same on every device.
Color RallyStage::slot_tint(int slot) {
    static constexpr Color kTints[] = {{255, 255, 255, 255}, {255, 178, 150, 255},
                                       {160, 205, 255, 255}, {196, 255, 168, 255}};
    return kTints[(slot < 0 ? 0 : slot) % 4];
}

RallyCar* RallyStage::spawn_car(int slot) {
    SceneTree* tree = get_tree();
    if (RallyCar* car = find_rally_car(tree, slot)) return car;
    RallyCar* model = find_rally_car(tree);
    Node* parent = model ? model->get_parent() : get_parent();
    if (!parent) return nullptr;
    auto car = std::make_unique<RallyCar>();
    car->set_name("Car" + std::to_string(slot + 1));
    car->set_slot(slot);
    car->set_command({});
    car->set_start(grid_start_, 0);
    if (model) {
        Node* s = model->get_node("Sprite");
        if (const Sprite2D* sprite = s ? s->as_sprite2d() : nullptr) {
            auto* copy = car->add_child<Sprite2D>();
            copy->set_name("Sprite");
            copy->texture = sprite->texture;
            copy->hframes = sprite->hframes;
            copy->vframes = sprite->vframes;
            copy->modulate = slot_tint(slot);
        }
    }
    auto* added = static_cast<RallyCar*>(parent->add_child(std::move(car)));
    if (net_role_ == NetRole::Host) park_driver(slot);
    return added;
}

void RallyStage::remove_car(int slot) {
    RallyCar* car = find_rally_car(get_tree(), slot);
    if (car && car != find_rally_car(get_tree())) car->queue_free();
    else if (car) car->visible = false;
}

void RallyStage::park_driver(int slot) {
    RallyDriver* driver = edit_driver(slot);
    if (!driver) return;
    driver->present = false;
    driver->on_stage = false;
    if (static_cast<size_t>(slot) < grid_of_slot_.size()) grid_of_slot_[static_cast<size_t>(slot)] = -1;
    if (RallyCar* car = find_rally_car(get_tree(), slot)) {
        car->set_contact(false);
        car->visible = false;
        car->velocity = {};
    }
}

bool RallyStage::is_grid_taken(int grid) const {
    for (size_t slot = 0; slot < grid_of_slot_.size(); ++slot) {
        if (grid_of_slot_[slot] == grid && drivers_[slot].present) return true;
    }
    return false;
}

void RallyStage::place_on_grid(int slot, int grid) {
    RallyDriver* driver = edit_driver(slot);
    RallyCar* car = spawn_car(slot);
    if (!driver || !car) return;
    driver->present = true;
    driver->ranked = true;
    driver->on_stage = true;
    driver->ready = false;
    ++driver->ranked_starts;
    driver->time_remaining = time_limit_;
    driver->time_to_spare = 0;
    driver->checkpoints_crossed = 0;
    grid_of_slot_[static_cast<size_t>(slot)] = grid;
    // Two rows of two: 104 units of road, 28-unit cars 44 apart, rows 48 apart.
    const real_t row = static_cast<real_t>(grid / 2);
    car->set_start(grid_start_ - row * 48.0f, (grid % 2) == 0 ? -22.0f : 22.0f);
    car->reset_to_start();
    car->set_contact(true);
    car->visible = true;
}

void RallyStage::place_unranked(int slot) {
    RallyDriver* driver = edit_driver(slot);
    RallyCar* car = spawn_car(slot);
    if (!driver || !car) return;
    driver->present = true;
    driver->ranked = false;
    driver->on_stage = true;
    driver->time_remaining = time_limit_;
    driver->time_to_spare = 0;
    driver->checkpoints_crossed = 0;
    grid_of_slot_[static_cast<size_t>(slot)] = -1;
    car->set_start(grid_start_, 0);
    car->reset_to_start();
    car->set_contact(false);
    car->visible = true;
}

void RallyStage::step_client(uint64_t server_tick, uint64_t present_tick, double delta) {
    SceneTree* tree = get_tree();
    server_tick_seen_ = server_tick;
    Match* match = find_match(tree);
    // 3 - 2 - 1 a second apart, then GO, on the tick the local car is shown
    // at, so the car moves off on GO and controls held then count from GO.
    if (go_tick_ > 0) {
        int cue = 4;
        for (int n = 3; n >= 0; --n) {
            const uint64_t at = go_tick_ - std::min<uint64_t>(go_tick_, static_cast<uint64_t>(n) * 60);
            if (present_tick >= at) cue = n;
        }
        if (cue < 4 && cue != countdown_cue_) {
            countdown_cue_ = cue;
            // Each number stays up until the next replaces it.
            if (match) match->announce(cue == 0 ? "GO!" : std::to_string(cue), cue == 0 ? 0.9 : 1.1);
        }
    }
    if (match) match->step_client(delta);
    if (RallyEffects* effects = find_rally_effects(tree)) effects->step(delta);
    for (Node* node : tree->get_nodes_in_group("rally_camera")) static_cast<RallyCamera*>(node)->step_follow(delta);

    const Input& input = tree->input();
    const bool pointer_down = input.pointer().down;
    const bool tapped = pointer_down && !client_pointer_down_;
    client_pointer_down_ = pointer_down;
    if (phase_ == Phase::Racing) return;
    ended_time_ += delta;
    if (ended_time_ <= 0.6) return;
    if (phase_ == Phase::ServicePark) {
        if (!local().ready) process_service_park(input, tapped);
        return;
    }
    // The final standings, or the standings so far after the host left.
    if (input.is_action_just_pressed("ui_accept") || input.is_action_just_pressed("restart") || tapped) {
        if (auto* net = static_cast<MultiplayerSession*>(first_in_group(tree, "rally_net_session"))) {
            net->return_to_room(*tree);
        }
    }
}

std::vector<RallyStage::Standing> RallyStage::get_standings() const {
    std::vector<Standing> standings;
    for (int slot = 0; slot < get_driver_count(); ++slot) {
        const RallyDriver& driver = drivers_[static_cast<size_t>(slot)];
        if (driver.present && driver.ranked_starts > 0) standings.push_back({slot, 0, driver.bank});
    }
    std::stable_sort(standings.begin(), standings.end(),
                     [](const Standing& a, const Standing& b) { return a.bank > b.bank; });
    for (Standing& standing : standings) {
        standing.place = 1;
        for (const Standing& other : standings) {
            if (other.bank > standing.bank) ++standing.place;
        }
    }
    return standings;
}

void RallyStage::host_shop(int slot, int item) {
    if (net_role_ != NetRole::Host || phase_ != Phase::ServicePark) return;
    RallyDriver* driver = edit_driver(slot);
    RallyCar* car = find_rally_car(get_tree(), slot);
    if (!driver || !driver->present || driver->ready || !car) return;
    if (item == kContinueItem) driver->ready = true;
    else apply_shop(*driver, *car, item);
}

int RallyStage::take_next_stage() { return std::exchange(next_stage_, 0); }

void RallyStage::place_in_service(int slot) {
    RallyDriver* driver = edit_driver(slot);
    RallyCar* car = spawn_car(slot);
    if (!driver || !car) return;
    driver->present = true;
    driver->ranked = false;
    driver->on_stage = false;
    driver->ready = false;
    grid_of_slot_[static_cast<size_t>(slot)] = -1;
    car->set_start(grid_start_, 0);
    car->reset_to_start();
    car->set_contact(false);
    car->visible = true;
}

void RallyStage::apply_host_phase(Phase phase, int stage_number, uint64_t service_deadline) {
    SceneTree* tree = get_tree();
    service_deadline_ = service_deadline;
    if (host_left_) return;
    RallyCourse* course = find_rally_course(tree);
    if (course && stage_number != course->get_stage()) {
        course->set_stage(stage_number);
        sync_par_time();
        countdown_cue_ = -1;
        if (RallyEffects* effects = find_rally_effects(tree)) effects->clear();
        for (Node* node : tree->get_nodes_in_group("rally_camera")) static_cast<RallyCamera*>(node)->snap();
        if (Match* match = find_match(tree)) match->announce(course->get_stage_title(), 1.2);
    }
    if (phase == phase_) return;
    phase_ = phase;
    ended_time_ = 0;
    if (phase == Phase::ServicePark) shop_selection_ = kContinueItem;
}

void RallyStage::show_host_left() {
    host_left_ = true;
    phase_ = Phase::Results;
    ended_time_ = 0;
}

// Every ranked driver has finished or run out of time: service, or the end.
void RallyStage::end_networked_stage(uint64_t tick) {
    SceneTree* tree = get_tree();
    for (int slot = 0; slot < get_driver_count(); ++slot) {
        RallyDriver& driver = drivers_[static_cast<size_t>(slot)];
        driver.on_stage = false;
        driver.ready = false;
        if (RallyCar* car = find_rally_car(tree, slot)) {
            car->set_contact(false);
            car->velocity = {};
        }
    }
    const RallyCourse* course = find_rally_course(tree);
    if (!course || course->get_stage() >= RallyCourse::kStageCount) {
        phase_ = Phase::Results;
        return;
    }
    phase_ = Phase::ServicePark;
    service_deadline_ = tick + kServiceTicks;
}

// Everyone is ready or the deadline passed: the next course, waiting for a grid.
void RallyStage::start_next_networked_stage() {
    SceneTree* tree = get_tree();
    RallyCourse* course = find_rally_course(tree);
    if (!course) return;
    course->set_stage(course->get_stage() + 1);
    sync_par_time();
    for (RallyDriver& driver : drivers_) {
        driver.time_remaining = time_limit_;
        driver.time_to_spare = 0;
        driver.checkpoints_crossed = 0;
        driver.on_stage = false;
        driver.ready = false;
    }
    std::fill(grid_of_slot_.begin(), grid_of_slot_.end(), -1);
    if (RallyEffects* effects = find_rally_effects(tree)) effects->clear();
    go_tick_ = 0;
    phase_ = Phase::Racing;
    next_stage_ = course->get_stage();
}

// The host's stage: every placed driver's clock, checkpoints and finish,
// together from GO. A finish or timeout only ends that driver's stage.
void RallyStage::step_host(double delta) {
    SceneTree* tree = get_tree();
    const uint64_t tick = tree->get_physics_tick();
    if (phase_ == Phase::ServicePark) {
        bool all_ready = true;
        for (const RallyDriver& driver : drivers_) {
            if (driver.present && !driver.ready) all_ready = false;
        }
        if (all_ready || tick >= service_deadline_) start_next_networked_stage();
        return;
    }
    if (phase_ != Phase::Racing || go_tick_ == 0 || tick < go_tick_) return;
    const RallyCourse* course = find_rally_course(tree);
    for (int slot = 0; slot < get_driver_count(); ++slot) {
        RallyDriver& driver = drivers_[static_cast<size_t>(slot)];
        RallyCar* car = find_rally_car(tree, slot);
        if (!driver.present || !driver.on_stage || !car || !course) continue;
        driver.time_remaining = std::max(0.0f, driver.time_remaining - static_cast<real_t>(delta));
        if (driver.time_remaining <= 0.0f) {
            // Timed out: keep driving, unranked, and no longer in anyone's way.
            driver.on_stage = false;
            driver.ranked = false;
            car->set_contact(false);
            continue;
        }
        const real_t distance = car->get_course_distance();
        const int checkpoints = course->get_checkpoint_count();
        if (driver.checkpoints_crossed == checkpoints && distance >= course->get_finish_distance()) {
            driver.on_stage = false;
            driver.time_to_spare = driver.time_remaining;
            if (driver.ranked) {
                driver.bank = std::min(driver.bank + to_bank_time(driver.time_to_spare), kRallyMaxBank);
                ++driver.completed_stages;
            }
            car->set_contact(false);  // off the racing line
            continue;
        }
        if (driver.checkpoints_crossed < checkpoints &&
            distance >= course->get_checkpoint_distance(driver.checkpoints_crossed) &&
            distance < course->get_finish_distance()) {
            ++driver.checkpoints_crossed;
            driver.time_remaining += checkpoint_bonus_;
        }
    }
    // Unranked drivers never hold up the end of a stage.
    for (const RallyDriver& driver : drivers_) {
        if (driver.present && driver.ranked && driver.on_stage) return;
    }
    end_networked_stage(tick);
}

void RallyStage::start_run() {
    size_drivers();
    placement_ = {};
    report_ticket_ = 0;
    if (RallyCourse* course = find_rally_course(get_tree())) course->set_stage(1);
    for (Node* node : get_tree()->get_nodes_in_group("rally_car")) {
        auto* car = static_cast<RallyCar*>(node);
        car->set_tyre(TyreKind::Street);
        car->set_engine_upgraded(false);
    }
    reset_stage();
}

void RallyStage::reset_stage() {
    sync_par_time();
    for (RallyDriver& driver : drivers_) {
        driver.time_remaining = time_limit_;
        driver.time_to_spare = 0;
        driver.checkpoints_crossed = 0;
        driver.on_stage = true;
    }
    ended_time_ = 0;
    phase_ = Phase::Racing;
    SceneTree* tree = get_tree();
    // A tap that starts or retries a stage belongs to the menu, not the car.
    swipe_ = tree->input().pointer().down ? Swipe::WaitForLift : Swipe::Idle;
    if (Match* match = find_match(tree)) match->reset();
    if (RallyEffects* effects = find_rally_effects(tree)) effects->clear();
    for (Node* node : tree->get_nodes_in_group("rally_car")) static_cast<RallyCar*>(node)->reset_to_start();
    for (Node* node : tree->get_nodes_in_group("rally_camera")) static_cast<RallyCamera*>(node)->snap();
}

real_t RallyStage::get_progress() const {
    const RallyCar* car = get_local_car();
    return car ? car->get_progress() : 0.0f;
}

void RallyStage::finish_stage(RallyCourse& course, Match* match) {
    RallyDriver& driver = local_driver();
    driver.time_to_spare = driver.time_remaining;
    if (match) match->win();
    if (practice_ || course.get_stage() != driver.completed_stages + 1) {
        phase_ = Phase::PracticeClear;
        return;
    }

    driver.bank = std::min(driver.bank + to_bank_time(driver.time_to_spare), kRallyMaxBank);
    if (++driver.completed_stages == RallyCourse::kStageCount) {
        record_run();
    } else {
        phase_ = Phase::ServicePark;
        shop_selection_ = kContinueItem;
    }
}

void RallyStage::time_up(Match* match) {
    RallyDriver& driver = local_driver();
    if (match) match->lose();
    if (practice_ || driver.retries_left > 0) {
        if (!practice_) --driver.retries_left;
        phase_ = Phase::TimeUp;
        return;
    }
    driver.dnf = true;
    record_run();
}

// Records a finished or DNF run locally, and queues it for the online board.
void RallyStage::record_run() {
    phase_ = Phase::Results;
    const int64_t score = get_run_score();
    placement_ = leaderboard_.submit(score, get_tree()->saves);
    if (reports_online() && get_tree()->score_reports) {
        report_ticket_ = get_tree()->score_reports->queue_result({"time-to-spare", kRuleset, score, {}});
    }
}

void RallyStage::select_shop_item(int item) {
    if (item == kContinueItem) {
        if (RallyCourse* course = find_rally_course(get_tree())) {
            course->set_stage(local().completed_stages + 1);
            reset_stage();
            if (Match* match = find_match(get_tree())) match->announce(course->get_stage_title(), 1.2);
        }
        return;
    }
    if (RallyCar* car = get_local_car()) apply_shop(local_driver(), *car, item);
}

// Buys gear once, charged to the bank at once, and fits or refits it.
bool RallyStage::apply_shop(RallyDriver& driver, RallyCar& car, int item) {
    if (item < 0 || item >= kContinueItem) return false;
    if (item == kEngineItem) {
        if (!driver.owns_engine_upgrade) {
            if (driver.bank < kShopPrices[item]) return false;
            driver.bank -= kShopPrices[item];
            driver.owns_engine_upgrade = true;
        }
        car.set_engine_upgraded(!car.has_engine_upgrade());
        return true;
    }
    const auto tyre = static_cast<TyreKind>(item);
    if (!driver.owns_tyre(tyre)) {
        if (driver.bank < kShopPrices[item]) return false;
        driver.bank -= kShopPrices[item];
        driver.owned_tyres |= 1u << static_cast<unsigned>(item);
    }
    car.set_tyre(tyre);
    return true;
}

// A driver's view sends the choice to the host; solo applies it.
void RallyStage::choose_shop_item(int item) {
    if (net_role_ == NetRole::Client) shop_request_ = item;
    else select_shop_item(item);
}

void RallyStage::process_service_park(const Input& input, bool tapped) {
    if (input.is_action_just_pressed("move_up")) {
        shop_selection_ = (shop_selection_ + kShopItemCount - 1) % kShopItemCount;
    } else if (input.is_action_just_pressed("move_down")) {
        shop_selection_ = (shop_selection_ + 1) % kShopItemCount;
    }
    if (input.is_action_just_pressed("ui_accept")) {
        choose_shop_item(shop_selection_);
    } else if (tapped) {
        const Vec2 pos = input.pointer().position;
        if (pos.x >= kShopLeft && pos.x < kShopLeft + kShopWidth && pos.y >= kShopRowTop &&
            pos.y < kShopRowTop + kShopRowHeight * kShopItemCount) {
            shop_selection_ = static_cast<int>((pos.y - kShopRowTop) / kShopRowHeight);
            choose_shop_item(shop_selection_);
        }
    }
}

void RallyStage::_physics_process(double delta) {
    if (net_role_ == NetRole::Host) {
        step_host(delta);
        return;
    }
    if (net_role_ == NetRole::Client) return;  // the client steps the view itself
    SceneTree* tree = get_tree();
    const Input& input = tree->input();
    Match* match = find_match(tree);
    RallyCar* car = get_local_car();
    RallyCourse* course = find_rally_course(tree);

    const bool pointer_down = input.pointer().down;
    const bool tapped = pointer_down && !pointer_was_down_;
    pointer_was_down_ = pointer_down;
    const bool restart = input.is_action_just_pressed("restart");

    if (practice_ && input.is_action_just_pressed("next_stage") && course) {
        course->next_stage();
        reset_stage();
        if (match) match->announce(course->get_stage_title(), 1.2);
        return;
    }
    if (practice_ && input.is_action_just_pressed("switch_tyres") && car) {
        car->cycle_tyre();
        if (match && match->is_playing()) {
            match->announce(std::string(get_tyre_name(car->get_tyre())) + " TYRES", 1.1);
        }
    }

    if (phase_ != Phase::Racing) {
        ended_time_ += delta;
        if (ended_time_ > 0.6) {
            if (phase_ == Phase::ServicePark) process_service_park(input, tapped);
            else if (restart || tapped) {
                if (phase_ == Phase::Results) start_run();
                else reset_stage();
            }
        }
        return;
    }

    // A mid-stage restart spends a retry; with none left the clock runs on.
    RallyDriver& local = local_driver();
    if (restart && (practice_ || local.retries_left > 0)) {
        if (!practice_) --local.retries_left;
        reset_stage();
        return;
    }

    // The local driver first: their finish or time-up ends the stage here.
    for (int offset = 0; offset < get_driver_count(); ++offset) {
        const int slot = (local_slot_ + offset) % get_driver_count();
        RallyDriver& driver = drivers_[static_cast<size_t>(slot)];
        const bool is_local = slot == local_slot_;
        if (!driver.on_stage) continue;
        driver.time_remaining = std::max(0.0f, driver.time_remaining - static_cast<real_t>(delta));
        if (driver.time_remaining <= 0.0f) {
            driver.on_stage = false;
            if (!is_local) continue;
            time_up(match);
            return;
        }
        const RallyCar* driver_car = is_local ? car : find_rally_car(tree, slot);
        if (!driver_car || !course) continue;
        const real_t distance = driver_car->get_course_distance();
        const int checkpoints = course->get_checkpoint_count();
        if (driver.checkpoints_crossed == checkpoints && distance >= course->get_finish_distance()) {
            driver.on_stage = false;
            if (!is_local) {
                driver.time_to_spare = driver.time_remaining;
                continue;
            }
            finish_stage(*course, match);
            return;
        }
        if (driver.checkpoints_crossed < checkpoints &&
            distance >= course->get_checkpoint_distance(driver.checkpoints_crossed) &&
            distance < course->get_finish_distance()) {
            ++driver.checkpoints_crossed;
            driver.time_remaining += checkpoint_bonus_;
            if (match && is_local) {
                match->announce("CHECKPOINT " + std::to_string(driver.checkpoints_crossed) + "/" +
                                    std::to_string(checkpoints) + "  " +
                                    format_bonus(to_bank_time(checkpoint_bonus_)),
                                1.0);
            }
        }
    }
}

bool RallyStage::_set(std::string_view key, const Value& value) {
    if (key == "practice") return value.get(&practice_);
    if (key == "report_online") return value.get(&report_online_);
    if (key == "retries") {
        if (!value.get(&retries_) || retries_ < 0 || retries_ > 99) return false;
        for (RallyDriver& driver : drivers_) driver.retries_left = retries_;
        return true;
    }
    if (key == "checkpoint_bonus") {
        return value.get(&checkpoint_bonus_) && checkpoint_bonus_ >= 0.0f && checkpoint_bonus_ <= 30.0f;
    }
    if (key == "time_limit") {
        if (!value.get(&time_limit_) || !(time_limit_ > 1.0f && time_limit_ <= 3600.0f)) return false;
        custom_time_limit_ = true;
        for (RallyDriver& driver : drivers_) driver.time_remaining = time_limit_;
        return true;
    }
    return HudStatus::_set(key, value);
}

std::string RallyStage::hud_text() const {
    const RallyCar* car = get_local_car();
    const char* tyre = car ? get_tyre_name(car->get_tyre()) : "STREET";
    char buf[64];
    std::snprintf(buf, sizeof buf, "%s  %.1fS", tyre, static_cast<double>(get_time_remaining()));
    return buf;
}

std::string RallyStage::summary_text() const {
    const RallyCourse* course = find_rally_course(get_tree());
    const RallyCar* car = get_local_car();
    const int stage_num = course ? course->get_stage() : 1;
    const char* mat = "tarmac";
    if (course) {
        switch (course->get_base_material()) {
            case TerrainMaterial::Tarmac: mat = "tarmac"; break;
            case TerrainMaterial::Gravel: mat = "gravel"; break;
            case TerrainMaterial::Mud: mat = "mud"; break;
            case TerrainMaterial::Ice: mat = "ice"; break;
            case TerrainMaterial::Verge: mat = "verge"; break;
            case TerrainMaterial::HardBank: mat = "bank"; break;
        }
    }
    const char* tyre = "street";
    if (car) {
        if (car->get_tyre() == TyreKind::Gravel) tyre = "gravel";
        else if (car->get_tyre() == TyreKind::Mud) tyre = "mud";
        else if (car->get_tyre() == TyreKind::Spiked) tyre = "spiked";
    }
    const int pct = static_cast<int>(std::lround(get_progress() * 100.0f));
    char buf[80];
    std::snprintf(buf, sizeof buf, "stage %d %s, tyre %s, time %.1fs, %d%%", stage_num, mat, tyre,
                  static_cast<double>(get_time_remaining()), pct);
    return buf;
}

namespace {

void draw_rally_modal(Canvas& canvas, Vec2 screen, Color accent) {
    canvas.fill_rect({0, 0}, {screen.x, screen.y - 20}, Color{9, 13, 20, 210});
    canvas.fill_rect({100, 24}, {520, 420}, Color{14, 19, 27, 255});
    canvas.stroke_rect({100, 24}, {520, 420}, kHudBorder);
    canvas.fill_rect({100, 24}, {520, 3}, accent);
}

void draw_service_park(Canvas& canvas, Vec2 screen, const RallyStage& stage, const RallyCourse& course,
                       const RallyCar& car, InputDevice device) {
    draw_rally_modal(canvas, screen, kAmber);
    canvas.draw_text({124, 46}, "SERVICE PARK", kAmber, 3);
    canvas.draw_text({124, 82}, std::string("NEXT: ") + RallyCourse::get_stage_title(course.get_stage() + 1),
                     kSand, 2);
    canvas.draw_text({124, 116}, "EARNED " + format_bonus(to_bank_time(stage.get_time_to_spare())),
                     kIceCyan, 2);
    canvas.draw_text({374, 116}, "BANK " + format_time(stage.get_bank()), kIceCyan, 2);
    const bool networked = stage.get_net_role() != RallyStage::NetRole::Solo;
    const bool ready = networked && stage.local().ready;
    if (networked) {
        const uint64_t deadline = stage.get_service_deadline();
        const uint64_t now = stage.get_server_tick();
        const uint64_t left = deadline > now ? (deadline - now + 59) / 60 : 0;
        canvas.draw_text({124, 146}, "BUY ONCE, CHARGED AT ONCE.  NEXT GRID IN " + std::to_string(left) + "s",
                         kHudMuted, 1);
    } else {
        canvas.draw_text({124, 146}, "BUY ONCE. REFIT OWNED GEAR FREE.", kHudMuted, 1);
    }

    for (int i = 0; i < kShopItemCount; ++i) {
        const real_t y = kShopRowTop + kShopRowHeight * static_cast<real_t>(i);
        const bool selected = stage.get_shop_selection() == i;
        std::string label;
        std::string detail;
        bool affordable = true;
        if (i == kContinueItem) {
            label = networked ? (ready ? "READY - WAITING FOR OTHERS" : "READY") : "START NEXT STAGE";
        } else if (i == kEngineItem) {
            label = "ENGINE +15% ACCEL";
            if (car.has_engine_upgrade()) detail = "FITTED / REMOVE";
            else if (stage.owns_engine_upgrade()) detail = "OWNED / REFIT";
            else {
                detail = format_time(kShopPrices[i]);
                affordable = stage.get_bank() >= kShopPrices[i];
            }
        } else {
            const auto tyre = static_cast<TyreKind>(i);
            label = std::string(get_tyre_name(tyre)) + " TYRES";
            if (car.get_tyre() == tyre) detail = "FITTED";
            else if (stage.owns_tyre(tyre)) detail = "OWNED";
            else {
                detail = format_time(kShopPrices[i]);
                affordable = stage.get_bank() >= kShopPrices[i];
            }
        }
        const Vec2 pos{kShopLeft, y};
        const Vec2 size{kShopWidth, kShopRowHeight - 4};
        canvas.fill_rect(pos, size, selected ? Color{48, 48, 46, 255} : Color{25, 33, 45, 255});
        if (selected) canvas.stroke_rect(pos, size, kAmber);
        canvas.draw_text({pos.x + 12, y + 8}, label, affordable ? kSand : kHudMuted, 2);
        if (!affordable) detail += "  LOCKED";
        const real_t detail_width = 8.0f * static_cast<real_t>(detail.size());
        canvas.draw_text({pos.x + size.x - 12 - detail_width, y + 12}, detail,
                         affordable ? kIceCyan : kAmber, 1);
    }
    if (networked) {
        // Eleven characters and a gap a driver, so four fit beside the label.
        canvas.draw_text({124, 388}, "STANDINGS", kHudMuted, 1);
        real_t x = 208;
        for (const auto& standing : stage.get_standings()) {
            const bool mine = standing.slot == stage.get_local_slot();
            std::string entry = std::to_string(standing.place) + " " +
                                (mine ? std::string("YOU") : "#" + std::to_string(standing.slot + 1)) + " " +
                                format_time(standing.bank);
            if (entry.size() > 11) entry.resize(11);
            canvas.draw_text({x, 388}, entry, mine ? kIceCyan : kSand, 1);
            x += 96;
        }
    }
    if (device == InputDevice::Touch || device == InputDevice::Pen) {
        canvas.draw_text({124, 406}, "TAP A ROW TO SELECT", kHudMuted, 1);
    } else {
        const bool pad = device == InputDevice::Gamepad;
        draw_prompt_line(canvas, {124, 404}, pad ? "D-PAD MOVE   " : "UP/DOWN MOVE   ",
                         prompt_for_action("ui_accept", device),
                         " SELECT", 1, kHudMuted, kSand);
    }
}

std::string format_online_report(const ScoreReport& report) {
    switch (report.state) {
        case ReportState::SignedOut: return "SIGN IN FROM ONLINE TO POST FUTURE RUNS";
        case ReportState::Waiting: return "ONLINE: QUEUED FOR RETRY";
        case ReportState::NoTransport: return "ONLINE: QUEUED - THIS BUILD CANNOT POST";
        case ReportState::Posting: return "ONLINE: POSTING...";
        case ReportState::Rejected: return "ONLINE: RESULT NOT ACCEPTED";
        case ReportState::NotQueued: return "ONLINE: COULD NOT SAVE PENDING SCORE";
        case ReportState::Posted: {
            std::string text = report.best.improved ? "ONLINE: NEW BEST " : "ONLINE BEST ";
            text += format_rally_score(report.best.score);
            if (report.best.rank) return text + "  #" + std::to_string(report.best.rank);
            return text + "  OUTSIDE TOP 100";
        }
    }
    return {};
}

// The rally's standings: final, or so far once the host has left. Equal
// banks share a place. Nothing is saved or posted from a networked rally.
void draw_rally_standings(Canvas& canvas, Vec2 screen, const RallyStage& stage, InputDevice device) {
    const bool left = stage.has_host_left();
    draw_rally_modal(canvas, screen, left ? kAmber : kGreen);
    canvas.draw_text({124, 43}, left ? "HOST LEFT" : "RALLY COMPLETE", left ? kAmber : kGreen, 3);
    canvas.draw_text({124, 77}, left ? "STANDINGS SO FAR" : "FINAL STANDINGS", kSand, 2);
    canvas.draw_text({136, 121}, "POS   DRIVER", kHudMuted, 1);
    canvas.draw_text({508, 121}, "BANK", kHudMuted, 1);
    canvas.fill_rect({124, 135}, {472, 1}, kHudBorder);
    real_t y = 146;
    for (const auto& standing : stage.get_standings()) {
        const bool mine = standing.slot == stage.get_local_slot();
        const Color color = mine ? kIceCyan : kSand;
        canvas.draw_text({136, y}, std::to_string(standing.place), color, 2);
        canvas.draw_text({184, y}, mine ? std::string("YOU") : "CAR " + std::to_string(standing.slot + 1), color, 2);
        const std::string bank = format_time(standing.bank);
        canvas.draw_text({596 - 16.0f * static_cast<real_t>(bank.size()), y}, bank, color, 2);
        y += 34;
    }
    draw_prompt_line_centered(canvas, screen.x, 409, "", prompt_for_action("ui_accept", device),
                              " BACK TO ROOM", 2, kHudMuted, kSand);
}

void draw_rally_results(Canvas& canvas, Vec2 screen, const RallyStage& stage, InputDevice device,
                        const ScoreReporter* reporter) {
    if (stage.is_dnf()) {
        draw_rally_modal(canvas, screen, kRed);
        canvas.draw_text({124, 43}, "RALLY DNF", kRed, 3);
        canvas.draw_text({124, 77},
                         "OUT ON STAGE " + std::to_string(stage.get_completed_stages() + 1) +
                             "   BANK " + format_bonus(stage.get_bank()),
                         kAmber, 2);
    } else {
        draw_rally_modal(canvas, screen, kGreen);
        canvas.draw_text({124, 43}, "RALLY COMPLETE", kGreen, 3);
        canvas.draw_text({124, 77}, "TIME TO SPARE  " + format_bonus(stage.get_bank()), kIceCyan, 2);
    }
    const Placement& placement = stage.get_placement();
    if (placement.rank != 0) {
        const std::string rank = "PLACE #" + std::to_string(placement.rank);
        canvas.draw_text({124, 106}, rank + "   " + format_run_label(placement.run), kSand, 1);
    }
    canvas.draw_text({136, 131}, "POS   RUN", kHudMuted, 1);
    if (placement.save != RecordSave::Saved) {
        canvas.draw_text({300, 131}, placement.save == RecordSave::Failed ? "NOT SAVED" : "SESSION ONLY",
                         kAmber, 1);
    } else if (placement.rank > RallyStage::kLeaderboardSize) {
        canvas.draw_text({300, 131}, "OUTSIDE TOP " + std::to_string(RallyStage::kLeaderboardSize),
                         kHudMuted, 1);
    }
    canvas.draw_text({508, 131}, "TOP " + std::to_string(RallyStage::kLeaderboardSize), kHudMuted, 1);
    canvas.fill_rect({124, 145}, {472, 1}, kHudBorder);
    draw_leaderboard_rows(canvas, {124, 150}, 472, stage.get_leaderboard_rows(), placement.run,
                          format_rally_score);
    if (reporter && stage.reports_online()) {
        const auto report = reporter->get_report(stage.get_report_ticket());
        canvas.draw_text({124, 394}, format_online_report(report), kHudMuted, 1);
    }
    draw_prompt_line_centered(canvas, screen.x, 409, "", prompt_for_action("restart", device),
                              " NEW RUN", 2, kHudMuted, kSand);
}

}  // namespace

void RallyHud::_draw(Canvas& canvas) {
    SceneTree* tree = get_tree();
    const Vec2 screen = tree->viewport_size;
    const InputDevice device = tree->input().active_device();
    const Match* match = find_match(tree);
    const RallyStage* stage = find_rally_stage(tree);
    const RallyCar* car = stage ? stage->get_local_car() : find_rally_car(tree);
    const RallyCourse* course = find_rally_course(tree);

    if (stage && stage->get_phase() == RallyStage::Phase::Results) {
        if (stage->get_net_role() != RallyStage::NetRole::Solo) draw_rally_standings(canvas, screen, *stage, device);
        else draw_rally_results(canvas, screen, *stage, device, tree->score_reports);
        return;
    }
    if (stage && course && car && stage->get_phase() == RallyStage::Phase::ServicePark) {
        draw_service_park(canvas, screen, *stage, *course, *car, device);
        return;
    }

    auto draw_panel = [&](Vec2 pos, Vec2 size) {
        canvas.fill_rect(pos, size, kHudPanel);
        canvas.stroke_rect(pos, size, kHudBorder);
    };

    const TerrainMaterial base_mat =
        course ? course->get_base_material() : TerrainMaterial::Tarmac;
    Color stage_accent = kStreetTint;
    if (base_mat == TerrainMaterial::Gravel) stage_accent = kGravelTan;
    else if (base_mat == TerrainMaterial::Mud) stage_accent = kMudAccent;
    else if (base_mat == TerrainMaterial::Ice) stage_accent = kIceCyan;

    // Top-left: Stage name + progress bar (wide enough for "STG 6 . GRAVEL 2").
    draw_panel({10, 10}, {280, 44});
    canvas.draw_text({20, 16}, course ? course->get_stage_title() : "STG 1 . TARMAC", kSand, 2);
    const real_t prog = stage ? stage->get_progress() : 0.0f;
    canvas.fill_rect({20, 39}, {260, 6}, Color{36, 44, 58, 255});
    canvas.fill_rect({20, 39}, {260.0f * prog, 6}, stage_accent);
    if (course && stage) {
        const real_t start = course->get_start_distance();
        const real_t span = course->get_finish_distance() - start;
        for (int i = 0; span > 1.0f && i < course->get_checkpoint_count(); ++i) {
            const real_t x = 20.0f + 260.0f * (course->get_checkpoint_distance(i) - start) / span;
            const bool crossed = i < stage->get_checkpoints_crossed();
            canvas.fill_rect({x - 1.0f, 36}, {3, 12}, crossed ? kAmber : Color{120, 132, 150, 255});
        }
    }

    // Top-centre: Countdown clock.
    const real_t rem = stage ? stage->get_time_remaining() : 0.0f;
    char clock_buf[16];
    std::snprintf(clock_buf, sizeof clock_buf, "%04.1f", static_cast<double>(rem));
    const Color clock_col = rem <= 4.0f ? kRed : (rem <= 8.0f ? kAmber : kSand);
    draw_panel({screen.x * 0.5f - 62.0f, 10}, {124, 44});
    canvas.draw_text({screen.x * 0.5f - 48.0f, 20}, clock_buf, clock_col, 3);
    // A networked driver who arrived late or ran out of time scores nothing here.
    if (stage && stage->get_net_role() != RallyStage::NetRole::Solo && !stage->local().ranked) {
        // Below the banner pill (y 62 to 92), which can show at the same time.
        draw_panel({screen.x * 0.5f - 80.0f, 98}, {160, 36});
        canvas.draw_text({screen.x * 0.5f - 64.0f, 103}, "UNRANKED", kAmber, 2);
        canvas.draw_text({screen.x * 0.5f - 72.0f, 122}, "SCORING AT NEXT GO", kHudMuted, 1);
    }

    // Top-right: Minimap.
    const Vec2 map_pos{screen.x - 154.0f, 10};
    const Vec2 map_size{144, 56};
    draw_panel(map_pos, map_size);
    if (course && !course->get_samples().empty()) {
        const auto& samples = course->get_samples();
        const Vec2 wmin = course->get_world_min();
        const Vec2 wmax = course->get_world_max();
        const real_t world_w = std::max(1.0f, wmax.x - wmin.x);
        const real_t world_h = std::max(1.0f, wmax.y - wmin.y);
        const real_t uni = std::min(124.0f / world_w, 44.0f / world_h);
        const Vec2 off{
            map_pos.x + (map_size.x - world_w * uni) * 0.5f - wmin.x * uni,
            map_pos.y + (map_size.y - world_h * uni) * 0.5f - wmin.y * uni,
        };
        const size_t stride = std::max<size_t>(2, samples.size() / 90);
        for (size_t i = 0; i + 1 < samples.size(); i += stride) {
            const size_t next = std::min(i + stride, samples.size() - 1);
            const Vec2 p0 = off + samples[i].position * uni;
            const Vec2 p1 = off + samples[next].position * uni;
            canvas.draw_line(p0, p1, Color{150, 175, 200, 220});
        }
        const RoutePose fin = course->sample_distance(course->get_finish_distance());
        const Vec2 fin_p = off + fin.position * uni;
        canvas.fill_circle(fin_p, 2.5f, kRed);
        if (car) {
            const Vec2 car_p = off + car->position * uni;
            canvas.fill_circle(car_p, 3.0f, kAmber);
        }
    }

    // Bottom-left: tyre and grip; swap and stage shortcuts belong to practice only.
    const TyreKind tyre = car ? car->get_tyre() : TyreKind::Street;
    const TerrainMaterial mat = car ? car->get_current_material() : base_mat;
    const SurfaceHandling& handling = get_surface_handling(mat, tyre);
    const real_t slip = car ? car->get_slip_ratio() : 0.0f;
    const bool off_road = car && car->is_off_road();
    Color tyre_col = kStreetTint;
    if (tyre == TyreKind::Gravel) tyre_col = kGravelTan;
    else if (tyre == TyreKind::Mud) tyre_col = kMudAccent;
    else if (tyre == TyreKind::Spiked) tyre_col = kIceCyan;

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
        grip_status = (mat == TerrainMaterial::Ice)
                          ? "SNOWBANK"
                          : (mat == TerrainMaterial::Mud ? "BOGGED" : "OFF-ROAD");
        status_col = kRed;
    } else if (slip > 0.35f) {
        grip_status = "LOW GRIP";
        status_col = kAmber;
    } else if (handling.grip_rating >= 4) {
        grip_status = "GOOD GRIP";
        status_col = kGreen;
    }
    canvas.draw_text({142, screen.y - 69.0f}, grip_status, status_col, 1);

    const bool practice = stage && stage->is_practice();
    if (stage && !practice) {
        draw_panel({274, screen.y - 68.0f}, {220, 46});
        canvas.draw_text({286, screen.y - 59.0f}, "TIME BANK", kHudMuted, 1);
        canvas.draw_text({286, screen.y - 44.0f}, format_time(stage->get_bank()), kIceCyan, 2);
        const int left = stage->get_retries_left();
        canvas.draw_text({414, screen.y - 59.0f}, "RETRIES", kHudMuted, 1);
        canvas.draw_text({414, screen.y - 44.0f}, std::to_string(left), left == 0 ? kAmber : kSand, 2);
    }
    const PromptGlyph swap_glyph = practice ? prompt_for_action("switch_tyres", device) : PromptGlyph{};
    if (swap_glyph.kind != PromptGlyphKind::None) {
        draw_prompt_line(canvas, {18, screen.y - 52.0f}, "", swap_glyph, " SWAP TYRES", 1,
                         Color{190, 205, 222, 255}, kSand);
    }
    const PromptGlyph next_glyph = practice ? prompt_for_action("next_stage", device) : PromptGlyph{};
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

    if (stage && stage->get_phase() == RallyStage::Phase::Racing &&
        (device == InputDevice::Touch || device == InputDevice::Pen)) {
        const Vec2 pos{screen.x * 0.5f - 148.0f, screen.y - 132.0f};
        draw_panel(pos, {296, 30});
        canvas.draw_text(pos + Vec2{40, 5}, "SWIPE UP GAS  /  DOWN BRAKE", kSand, 1);
        canvas.draw_text(pos + Vec2{12, 17}, "LEFT/RIGHT STEER  /  LIFT TO COAST", kHudMuted, 1);
    }

    // In-race toast below the countdown clock, or centred end-of-stage overlay.
    if (match && !match->banner().empty()) {
        const std::string& banner = match->banner();
        if (!match->is_playing()) {
            const real_t box_h = 126.0f;
            const real_t box_y = screen.y * 0.5f - box_h * 0.5f;
            canvas.fill_rect({0, box_y}, {screen.x, box_h}, Color{10, 14, 22, 210});

            auto centred = [&](std::string_view text, real_t y, int scale, Color color) {
                const real_t w = 8.0f * static_cast<real_t>(scale) * static_cast<real_t>(text.size());
                canvas.draw_text({(screen.x - w) * 0.5f, y}, text, color, scale);
            };

            const Color title_col = (match->phase == Match::Phase::Won) ? kGreen : kRed;
            centred(banner, box_y + 10.0f, 4, title_col);

            if (stage) {
                char detail[64];
                if (match->phase == Match::Phase::Won) {
                    std::snprintf(detail, sizeof detail, "TIME TO SPARE: +%.1fS (%s)",
                                  static_cast<double>(stage->get_time_to_spare()),
                                  get_tyre_name(tyre));
                    centred(detail, box_y + 48.0f, 2, kIceCyan);
                } else {
                    const int pct = static_cast<int>(std::lround(stage->get_progress() * 100.0f));
                    const TyreKind rec = get_recommended_tyre(base_mat);
                    if (practice && tyre != rec) {
                        std::snprintf(detail, sizeof detail, "REACHED %d%% - TRY %s TYRES!", pct,
                                      get_tyre_name(rec));
                    } else {
                        std::snprintf(detail, sizeof detail, "REACHED %d%%", pct);
                    }
                    centred(detail, box_y + 48.0f, 2, kAmber);
                    if (!practice) {
                        const int left = stage->get_retries_left();
                        const std::string kept = "BANK AND GEAR KEPT - " + std::to_string(left) +
                                                 (left == 1 ? " RETRY LEFT" : " RETRIES LEFT");
                        centred(kept, box_y + 101.0f, 1, left == 0 ? kAmber : kHudMuted);
                    }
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
        } else {
            const real_t text_w = 16.0f * static_cast<real_t>(banner.size());
            const real_t pill_w = text_w + 28.0f;
            const real_t pill_x = (screen.x - pill_w) * 0.5f;
            const real_t pill_y = 62.0f;
            const bool is_cp = banner.starts_with("CHECKPOINT");
            const Color accent = is_cp ? kAmber : stage_accent;
            draw_panel({pill_x, pill_y}, {pill_w, 30.0f});
            canvas.fill_rect({pill_x, pill_y}, {pill_w, 2.0f}, accent);
            canvas.draw_text({pill_x + 14.0f, pill_y + 7.0f}, banner, is_cp ? kAmber : kSand, 2);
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
RallyCar* find_rally_car(SceneTree* tree, int slot) {
    if (!tree) return nullptr;
    for (Node* node : tree->get_nodes_in_group("rally_car")) {
        auto* car = static_cast<RallyCar*>(node);
        if (car->get_slot() == slot) return car;
    }
    return nullptr;
}
RallyStage* find_rally_stage(SceneTree* tree) {
    return static_cast<RallyStage*>(first_in_group(tree, "rally_stage"));
}

void register_time_to_spare_types(NodeRegistry& registry) {
    registry.add<RallyCourse>("RallyCourse");
    registry.add<RallyEffects>("RallyEffects");
    registry.add<RallyCar>("RallyCar");
    registry.add<RallyCamera>("RallyCamera");
    registry.add<RallyStage>("RallyStage");
    registry.add<RallyHud>("RallyHud");
}

}  // namespace pocket
