#include "afterparty.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "engine/scene_tree.h"

namespace pocket::afterparty {
namespace {
constexpr Color ink{22,17,47}, light{255,246,223}, mint{74,249,213}, gold{255,191,57};
constexpr Color muted{188,176,227}, violet{56,45,91}, pink{255,69,140};
constexpr Color team(int id) { return id % 2 ? gold : mint; }
constexpr const char* notes[] = {"WARMS UP BEFORE WARM-UPS.", "LETS THE MUSIC DO THE TALKING.",
    "EVERYONE ASKS FOR ADVICE.", "NEVER LEAVE YOUR MIC UNATTENDED.", "KNOWS EVERY LATE-NIGHT DINER.",
    "ONE MORE TAKE. AGAIN."};

struct Sheet {
    const char* file;
    int columns;
    int size;
};
constexpr Sheet idle{"res://assets/sprites/afterparty/sheet-stage.png", 8, 88};
constexpr Sheet walk{"res://assets/sprites/afterparty/walk-stage.png", 16, 88};
constexpr Sheet fire{"res://assets/sprites/afterparty/fire-stage.png", 8, 88};
constexpr Sheet react{"res://assets/sprites/afterparty/react-stage.png", 16, 116};
constexpr Sheet faces{"res://assets/sprites/afterparty/portraits-double.png", 6, 72};
constexpr Sheet badges{"res://assets/sprites/afterparty/badges-double.png", 6, 48};
constexpr Sheet props{"res://assets/sprites/afterparty/props-stage.png", 6, 88};
constexpr Sheet balls{"res://assets/sprites/afterparty/balls-stage.png", 2, 80};
constexpr Sheet bursts{"res://assets/sprites/afterparty/bursts-stage.png", 6, 96};

void sprite(Canvas& c, Sheet sheet, int index, Vec2 at, real_t scale = 1, Color tint = {}) {
    const int cell = sheet.size;
    const Vec2 origin{real_t(index % sheet.columns * cell), real_t(index / sheet.columns * cell)};
    // Remove horizontal padding from the tall reaction cells, preserving the foot pivot.
    const real_t trim = cell == react.size ? 16.f : 0.f;
    const Vec2 size{cell - 2 * trim, real_t(cell)};
    c.draw_texture_region(sheet.file, origin + Vec2{trim,0}, size, at - size * (scale / 2), size * scale, tint);
}

void center(Canvas& c, real_t x, real_t y, std::string_view text, Color color, int size = 2) {
    c.draw_text({x - 4.f * size * text.size(), y}, text, color, size);
}

void banner(Canvas& c, real_t x, real_t y, real_t w, real_t h, Color color) {
    const Vec2 pts[] = {{x+10,y},{x+w,y},{x+w-10,y+h},{x,y+h}};
    c.fill_polygon(pts, 4, color);
}

void kit_label(Canvas& c, int id, real_t x, real_t y) {
    const char* kit = id < 2 ? "FOAM POPPER" : id < 4 ? "RIBBON FAN" : "PADDED BATON";
    center(c, x, y, kit, muted, 1);
}

void draw_member(Canvas& c, const Performer& p, int i, bool tagged, bool cheering, double since) {
    const auto angle = std::atan2(p.aim.y, p.aim.x);
    const int h = (8 + int(std::round(angle * 4 / std::numbers::pi_v<real_t>))) % 8;
    Vec2 at{std::round(p.feet.x), std::round(p.feet.y)};
    sprite(c, props, i < 2 ? i : 2 + i % 2, at, 1.5f);
    if (tagged || cheering) {
        const int step = std::min(4, int(since * (tagged ? 10 : 13)));
        const int pose = (tagged ? 3 : 0) + std::min(step, 4 - step);
        sprite(c, react, 48*i + 8*pose + h, at, 1.5f);
    } else if (i < 2 && p.recoil > 0) {
        sprite(c, fire, 16*i + (p.recoil > .1 ? 0 : 8) + h, at, 1.5f);
    } else if (p.moving) {
        const int step = int(p.distance * 8 / 57) % 8;
        sprite(c, walk, 64*i + 8*step + h, at, 1.5f);
    } else {
        sprite(c, idle, 8*i + h, at, 1.5f);
    }
    if (i < 2 || tagged) {
        const real_t y = std::max(51.f, at.y - (tagged ? 93.f : 76.f));
        c.fill_rect({at.x-25,y}, {50,14}, tagged ? pink : team(i));
        center(c, at.x, y+3, tagged ? "TAG!" : i == 0 ? "YOU" : "ZIP", ink, 1);
    }
}
}  // namespace

void Afterparty::draw_card(Canvas& c, int id, real_t x) const {
    const Profile& p = profiles_[id];
    const Color accent = team(id);
    c.fill_rect({x-141,78},{282,318},light);
    c.fill_rect({x-138,81},{276,312},ink);
    c.fill_rect({x-135,84},{270,137},accent);
    for (int row=0; row<7; ++row) for (int col=0; col<14; ++col)
        c.fill_circle({x-124+col*19.f,95+row*19.f},2,{25,20,60,42});
    sprite(c, props, 4+id%2, {x-96,118}, 1.25f, ink);
    sprite(c, faces, id + (std::fmod(clock_ + id*.64, 3.0) > 2.88 ? 6 : 0), {x,162}, 2.5f);
    banner(c, x-135,212,270,41,ink);
    center(c,x,222,names[id],light,3);
    center(c,x,259,p.role < 0 ? "STAGE ROLE" : roles[p.role],accent);
    for (int slot=0; slot<2; ++slot) {
        const int trait = slot ? p.second : p.first;
        const real_t cx = x + (slot ? 67.f : -67.f);
        c.fill_rect({cx-64,285},{128,36},trait < 0 ? violet : accent);
        if (trait >= 0) sprite(c, badges, trait, {cx,297}, .44f, ink);
        center(c,cx,trait < 0 ? 299 : 309,trait < 0 ? "+ TRAIT" : traits[trait],trait < 0 ? muted : ink,1);
    }
    center(c,x,342,p.habit < 0 ? "+ OFFSTAGE HABIT" : habits[p.habit],light,1);
    kit_label(c,id,x,371);
}

void Afterparty::draw_builder(Canvas& c) const {
    const bool pad = get_tree()->input().active_device() == InputDevice::Gamepad;
    const bool versus = phase_ == Phase::Versus;
    c.fill_rect({0,0},{720,480},violet);
    for (int i=0; i<10; ++i) {
        const real_t x = 100.f*i;
        const Vec2 pts[] = {{x,0},{x+35,0},{x-205,480},{x-240,480}};
        c.fill_polygon(pts,4,{47,37,80});
    }
    c.fill_rect({0,0},{720,55},ink);
    banner(c,14,10,268,35,pink);
    center(c,148,20,"BOY BAND BRAWL",light);
    center(c,502,20,versus ? "AFTERPARTY TAG" : "CREATE A MEMBER",mint);
    draw_card(c,0,versus ? 185.f : 166.f);
    if (versus) {
        draw_card(c,1,535);
        banner(c,317,203,86,46,pink);
        center(c,360,215,"VS",light,3);
    } else {
        const bool trait = phase_ == Phase::Traits;
        const bool role = phase_ == Phase::Role;
        c.fill_rect({324,78},{373,318},ink);
        center(c,510,97,role ? "01  STAGE ROLE" : trait ? "02  PICK TWO TRAITS" : "03  OFFSTAGE",light);
        for (int i=0; i<6; ++i) {
            const real_t x = 337+177.f*(i%2), y = 134+68.f*(i/2);
            const bool chosen = trait && player().first == i;
            const Color fg = chosen ? ink : cursor_ == i ? gold : light;
            c.fill_rect({x,y},{169,59},chosen ? mint : violet);
            if (cursor_ == i) {
                c.stroke_rect({x,y},{169,59},gold);
                c.fill_rect({x,y},{5,59},gold);
            }
            if (trait) sprite(c,badges,i,{x+84,y+19},.63f,fg);
            if (!trait && !role) {
                const std::string_view label = habits[i];
                const auto split = label.find(' ', 6);
                center(c,x+84,y+16,label.substr(0,split),fg,1);
                if (split != label.npos) center(c,x+84,y+33,label.substr(split+1),fg,1);
            } else {
                const std::string_view label = trait ? traits[i] : roles[i];
                center(c,x+84,y+(trait ? 39 : 23),label,fg,label.size()>9 ? 1 : 2);
            }
        }
        center(c,510,359,trait ? notes[cursor_] : role ? "WHAT DO YOU DO ON STAGE?" : "WHAT DO THE FANS KNOW?",gold,1);
    }
    banner(c,68,417,584,43,versus ? mint : pink);
    if (versus) center(c,360,431,pad ? "SOUTH: START    NORTH: EDIT" : "ENTER: START    E: EDIT",ink);
    else center(c,360,431,pad ? "D-PAD MOVE   SOUTH PICK   NORTH RESET" : "ARROWS MOVE   ENTER PICK   E RESET",ink,1);
}

std::string_view headline(const Profile& a, const Profile& b) {
    // Keep the live caption to one line beside the weapon meter.
    auto has = [](const Profile& p, int t) { return p.first == t || p.second == t; };
    if (has(a,1) && has(b,3)) return a.role == 2 ? "MUTED THE LAUGH TRACK." : "SILENCE GETS THE LAST LAUGH.";
    if (has(a,3) && has(b,2)) return "WISE GUY. WRONG GUESS.";
    if (has(a,4) && has(b,5)) return "SERVED. NO NOTES.";
    if (has(a,5) && has(b,0)) return "ONE STEP OFF BEAT.";
    if (has(a,0) && has(b,1)) return "OUTRAN THE SILENT TREATMENT.";
    if (has(b,3)) return "PRANK CALL. WRONG NUMBER.";
    if (has(b,4)) return "ORDER UP! EXTRA FOAM.";
    if (has(b,5)) return "THAT'LL NEED A RETAKE.";
    if (has(a,3)) return "SURPRISE SOUND CHECK!";
    if (has(a,1)) return "DIDN'T HEAR THAT COMING.";
    if (has(a,4)) return "CHEF'S SPECIAL: FOAM.";
    if (has(a,2)) return "CLASS DISMISSED.";
    return "THAT SOLO GOT CUT SHORT.";
}

namespace {
void draw_tag_line(Canvas& c, const UnitDestroyed& hit, real_t x, real_t y) {
    const int a = hit.attacker_id - 1, b = hit.victim_id - 1;
    center(c, x - 120, y, names[a], team(a));
    center(c, x, y, "TAGGED", light);
    center(c, x + 120, y, names[b], team(b));
}
}  // namespace

void Afterparty::draw_results(Canvas& c) const {
    const bool pad = get_tree()->input().active_device() == InputDevice::Gamepad;
    const auto& last = history_.back().hit;
    const int winner = last.attacker_team;
    const int count = static_cast<int>(history_.size());
    std::array<int, 6> tags{};
    for (const auto& entry : history_) ++tags[entry.hit.attacker_id - 1];
    int mvp = last.attacker_id - 1;
    for (int i = winner; i < 6; i += 2)
        if (tags[i] > tags[mvp]) mvp = i;

    banner(c, 18, 10, 684, 46, team(winner));
    const std::string title = winner ? "STATIC COMETS WIN" : "HOUSE KITES WIN";
    center(c, 360, 22, title + "  " + std::to_string(points(winner)) + "-" +
           std::to_string(points(1-winner)), ink, 3);
    center(c, 360, 68, std::string("MVP: ") + names[mvp] + "  /  " +
           std::to_string(tags[mvp]) + (tags[mvp] == 1 ? " TAG" : " TAGS"), light);
    center(c, 360, 94, habits[profiles_[mvp].habit], team(mvp), 1);

    c.draw_text({24,119}, "TAG HISTORY", light, 2);
    center(c, 508, 123, count > visible_tags ? "NEWEST FIRST   /   UP & DOWN TO SCROLL" : "NEWEST FIRST", muted, 1);
    for (int row = 0; row < visible_tags; ++row) {
        const int index = count - 1 - history_offset_ - row;
        if (index < 0) break;
        const TagEntry& entry = history_[index];
        const auto& hit = entry.hit;
        const int a = hit.attacker_id - 1, b = hit.victim_id - 1;
        const real_t y = 148 + row * 135.f;
        c.fill_rect({22,y}, {656,126}, violet);
        c.fill_rect({22,y}, {5,126}, team(a));
        c.draw_text({40,y+10}, "POINT " + std::to_string(index+1), muted);
        center(c, 350, y+10, "KITES " + std::to_string(entry.kites) + "  -  " +
               std::to_string(entry.comets) + " COMETS", light, 1);
        const char* weapon = hit.weapon_id == "popper" ? "FOAM POPPER" :
                             hit.weapon_id == "fan" ? "RIBBON FAN" : "PADDED BATON";
        center(c, 600, y+10, weapon, muted, 1);
        sprite(c, faces, a, {68,y+65});
        sprite(c, faces, b+12, {632,y+65});
        draw_tag_line(c, hit, 350, y+33);
        for (int id : {a,b}) {
            const auto& p = profiles_[id];
            const real_t x = id == a ? 230 : 470;
            center(c, x, y+58, roles[p.role], light, 1);
            center(c, x, y+74, std::string(traits[p.first]) + " + " + traits[p.second], team(id), 1);
        }
        center(c, 350, y+98, entry.quip, light);
    }
    if (count > visible_tags) {
        c.fill_rect({690,148}, {6,261}, violet);
        c.fill_rect({690,148 + 261.f * history_offset_ / count}, {6,261.f * visible_tags / count}, mint);
    }
    center(c, 360, 439, pad ? "SOUTH: REMATCH    NORTH: REBUILD" : "ENTER: REMATCH    E: REBUILD", mint);
}

void Afterparty::draw_arena(Canvas& c) const {
    const bool pad = get_tree()->input().active_device() == InputDevice::Gamepad;
    const auto* impact = phase_ == Phase::Impact ? &history_.back().hit : nullptr;
    const double since = clock_ - impact_at_;
    c.fill_rect({18,49},{684,315},violet);
    const int beat = int(clock_ * 2);
    for (int x=24; x<696; x+=42) for (int y=57; y<355; y+=43) {
        const int tile = x/42 + y/43;
        Color color = tile%2 ? Color{78,65,127} : Color{81,68,133};
        if ((tile + beat)%8 == 0) color = x < 360 ? Color{68,94,144} : Color{108,79,134};
        c.fill_rect({real_t(x),real_t(y)},{40,41},color);
    }
    for (int y=64; y<352; y+=18) c.fill_rect({359,real_t(y)},{2,9},muted);
    c.stroke_circle(stage_.road_case,107,{135,115,185});
    c.stroke_circle(stage_.road_case,114,{109,92,162});
    for (int side=0; side<2; ++side) {
        const real_t x = side ? 450 : 18;
        const Color tint = team(side);
        banner(c,x,7,252,35,tint);
        center(c,x+126,17,side ? "STATIC COMETS" : "HOUSE KITES",ink);
        center(c,side ? 415.f : 305.f,12,std::to_string(points(side)),tint,3);
        for (int i=0; i<19; ++i)
            c.fill_rect({side ? 706.f : 8.f,53+16.f*i},{6,12},(i+int(clock_*6))%6<3 ? tint : violet);
    }
    center(c,360,13,"FIRST",muted,1);
    center(c,360,28,"TO "+std::to_string(stage_.goal),light,1);
    std::array<int,7> order{0,1,2,3,4,5,6};
    auto depth = [&](int i) { return i == 6 ? stage_.road_case.y : round_.cast[i].feet.y; };
    std::stable_sort(order.begin(),order.end(),[&](int i,int j){return depth(i)<depth(j);});
    for (int i : order) {
        if (i == 6) sprite(c,props,11,stage_.road_case,1.5f);
        else draw_member(c,round_.cast[i],i,impact && impact->victim_id == i+1,
                         impact && impact->attacker_id == i+1,since);
    }
    if (impact) {
        const int frame = std::min(burst_frames - 1, int(since * burst_fps));
        sprite(c, bursts, impact->attacker_team * burst_frames + frame, impact->position - Vec2{0,17});
    } else {
        // Show the exact auto-aim choice, not a second HUD targeting rule.
        const int target = round_.target(0, stage_);
        if (target >= 0) {
            const Vec2 at = round_.cast[target].feet;
            const Performer& player = round_.cast[0];
            const bool in_range = (at - player.feet).length() <= player.reach();
            const Color mark = in_range ? mint : muted;
            for (int side : {-1,1}) {
                const real_t x = at.x + side * 29;
                c.fill_rect({x,at.y-7},{3,14},mark);
                c.fill_rect({x - side * 3,at.y-3},{3,6},mark);
            }
        }
        const auto saved = c.get_transform();
        for (const Foam& shot : round_.foam) {
            c.fill_circle(shot.position,4,ink);
            c.set_transform(saved * Transform2D::from(shot.position - Vec2{0,17},
                std::atan2(shot.velocity.y,shot.velocity.x),{1,1}));
            sprite(c,balls,shot.team,{},1);
        }
        c.set_transform(saved);
    }

    const auto& gun = round_.cast[0].mount;
    const real_t ready = real_t(1 - gun.cooldown / gun.get_shot_interval());
    sprite(c,faces,0,{56,418});
    c.draw_text({102,399},"LATCH",mint,2);
    c.draw_text({102,426},"FOAM POPPER",light,1);
    c.fill_rect({102,441},{116,5},violet);
    c.fill_rect({102,441},{116*ready,5},mint);

    if (history_.empty()) {
        center(c,460,400,pad ? "LEFT STICK + HOLD SOUTH" : "WASD + HOLD SPACE",light);
        center(c,460,429,"AUTO-AIM   /   MINT MARKS MEAN IN RANGE",mint,1);
        center(c,460,447,"DODGE BEHIND THE CASE",muted,1);
    } else {
        const TagEntry& latest = history_.back();
        draw_tag_line(c, latest.hit, 470, 389);
        center(c, 470, 417, latest.quip, light);
        center(c, 470, 449, pad ? "LEFT STICK MOVE   /   HOLD SOUTH TO FIRE" :
                                  "WASD MOVE   /   HOLD SPACE TO FIRE", muted, 1);
    }
}

void Afterparty::_draw(Canvas& c) {
    c.fill_rect({0,0},{720,480},ink);
    if (phase_ <= Phase::Versus) draw_builder(c);
    else if (phase_ == Phase::Result) draw_results(c);
    else draw_arena(c);
}
}  // namespace pocket::afterparty
