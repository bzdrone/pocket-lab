// The Online screen (scenes/online.scene): optional guest sign-in for the
// installation's one account (docs/ONLINE.md). Games only read the
// account; this screen is the one place that signs in and out.

#include <cctype>
#include <string>
#include <vector>

#include "engine/canvas.h"
#include "engine/input_prompts.h"
#include "engine/online/online_account.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "engine/value.h"
#include "game/common.h"
#include "game/scenes.h"
#include "game/session.h"

namespace pocket {

namespace {

constexpr real_t kLeft = 56.0f;
constexpr real_t kWidth = 608.0f;
constexpr real_t kRowY0 = 236.0f;
constexpr real_t kRowH = 40.0f;
constexpr real_t kRowGap = 8.0f;

constexpr Color kBg{18, 23, 32, 255};
constexpr Color kAccent{120, 235, 255, 255};
constexpr Color kWarn{255, 110, 96, 255};
constexpr Color kGood{140, 230, 140, 255};
constexpr Color kSand{241, 236, 223, 255};
constexpr Color kMuted{150, 168, 188, 255};
constexpr Color kPanel{22, 29, 41, 255};
constexpr Color kPanelSelected{30, 41, 59, 255};
constexpr Color kBorder{56, 70, 92, 255};

std::string upper(std::string text) {
    for (char& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

// Signed in or out, and the actions that make sense in that state.
// Properties: service_url (the game services backend's address), service_name (shown),
// privacy_url (that service's privacy policy, shown).
class OnlineScreen : public Node {
public:
    OnlineScreen() : Node("OnlineScreen") { add_to_group("submenu"); }

    std::string service_url;
    std::string service_name = "ONLINE SCORES";
    std::string privacy_url;

protected:
    bool _set(std::string_view key, const Value& value) override {
        if (key == "service_url") return value.get(&service_url);
        if (key == "service_name") return value.get(&service_name);
        if (key == "privacy_url") return value.get(&privacy_url);
        return Node::_set(key, value);
    }

    void _ready() override {
        if (SceneTree* tree = get_tree()) pointer_was_down_ = tree->input().pointer().down;
    }

    void _physics_process(double delta) override {
        (void)delta;
        SceneTree* tree = get_tree();
        const Input& input = tree->input();
        const bool pointer_down = input.pointer().down;
        const bool tapped = pointer_down && !pointer_was_down_;
        pointer_was_down_ = pointer_down;
        if (menu_back_requested(input, tapped)) {
            trigger_back(tree);
            return;
        }

        const std::vector<Action> actions = get_actions(tree);
        const int count = static_cast<int>(actions.size());
        if (!count) {
            selected_ = 0;
            confirm_sign_out_ = false;
            return;
        }
        selected_ %= count;

        if (input.is_action_just_pressed("move_up")) {
            selected_ = (selected_ + count - 1) % count;
            confirm_sign_out_ = false;
        }
        if (input.is_action_just_pressed("move_down")) {
            selected_ = (selected_ + 1) % count;
            confirm_sign_out_ = false;
        }

        if (tapped) {
            const Vec2 pos = input.pointer().position;
            for (int i = 0; i < count; ++i) {
                const real_t y = kRowY0 + static_cast<real_t>(i) * (kRowH + kRowGap);
                if (pos.x >= kLeft && pos.x <= kLeft + kWidth && pos.y >= y && pos.y <= y + kRowH) {
                    if (i != selected_) confirm_sign_out_ = false;
                    selected_ = i;
                    activate(tree, actions[static_cast<size_t>(i)]);
                    return;
                }
            }
        }
        if (input.is_action_just_pressed("ui_accept")) {
            activate(tree, actions[static_cast<size_t>(selected_)]);
        }
    }

    void _draw(Canvas& canvas) override {
        SceneTree* tree = get_tree();
        const OnlineAccount* account = tree->online;
        const auto* session = session_state(tree);
        const uint8_t recorded = session && session->playback ? session->online : 0;
        const Vec2 screen = tree->viewport_size;

        canvas.fill_rect({0, 0}, screen, kBg);
        canvas.fill_rect({0, 0}, {screen.x, 4}, kAccent);
        canvas.draw_text({kLeft, 14}, "ONLINE", kSand, 4);
        draw_menu_back(canvas, tree->input());
        canvas.draw_text({kLeft, 54}, "OPTIONAL. EVERY GAME PLAYS THE SAME SIGNED OUT.", kMuted, 1);

        // Account panel.
        canvas.fill_rect({kLeft, 78}, {kWidth, 136}, kPanel);
        canvas.stroke_rect({kLeft, 78}, {kWidth, 136}, kBorder);
        real_t y = 92;
        if (!account && !(recorded & SessionState::Available)) {
            canvas.draw_text({kLeft + 16, y}, "NOT AVAILABLE HERE", kWarn, 2);
            canvas.draw_text({kLeft + 16, y + 30}, "THIS RUN HAS NO ONLINE ACCOUNT.", kMuted, 1);
        } else {
            const OnlineAccount::State state = account ? account->get_state() : recorded_state(recorded);
            const std::string name = account ? account->get_display_name() : "GUEST";
            if (state == OnlineAccount::State::Working) {
                canvas.draw_text({kLeft + 16, y}, "WORKING...", kAccent, 2);
            } else if (state == OnlineAccount::State::SignedIn) {
                canvas.draw_text({kLeft + 16, y}, "SIGNED IN AS " + name, kGood, 2);
            } else {
                canvas.draw_text({kLeft + 16, y}, "SIGNED OUT", kSand, 2);
            }
            y += 30;
            if (state == OnlineAccount::State::SignedOut) {
                canvas.draw_text({kLeft + 16, y}, "SIGN IN TO POST FINISHES TO THE PUBLIC LEADERBOARD.", kMuted, 1);
                canvas.draw_text({kLeft + 16, y + 14}, "YOU GET A GUEST PLAYER WITH A GENERATED NAME.", kMuted, 1);
            } else {
                canvas.draw_text({kLeft + 16, y}, "COMPLETED RUNS CAN POST TO THE PUBLIC LEADERBOARD.", kMuted, 1);
                canvas.draw_text({kLeft + 16, y + 14}, "SIGNING OUT LOSES THIS GUEST FOR GOOD.", kMuted, 1);
            }
            y += 36;
            const std::string local_url = active_local_service_url(tree);
            if (!local_url.empty()) {
                std::string host = local_url;
                if (host.rfind("http://", 0) == 0) host.erase(0, 7);
                canvas.draw_text({kLeft + 16, y}, "SERVICE: LOCAL (" + upper(host) + ")",
                                 Color{255, 210, 110, 255}, 1);
            } else {
                canvas.draw_text({kLeft + 16, y}, "SERVICE: " + upper(service_name), kMuted, 1);
                if (!privacy_url.empty()) {
                    // As typed: capitals matter in an address.
                    const size_t host = privacy_url.starts_with("https://") ? 8 : 0;
                    canvas.draw_text({kLeft + 16, y + 34}, "PRIVACY POLICY: " + privacy_url.substr(host), kMuted, 1);
                }
            }
            if (account ? !account->has_transport() : !(recorded & SessionState::Connected)) {
                canvas.draw_text({kLeft + 16, y + 14}, "THIS BUILD CANNOT REACH THE SERVICE YET.", kWarn, 1);
            } else if (account ? account->is_posting_result() : (recorded & SessionState::Posting)) {
                canvas.draw_text({kLeft + 16, y + 14}, "POSTING SCORE...", kAccent, 1);
            } else {
                const std::string status = account ? account->get_status_message() : "OFFLINE REPLAY";
                if (!status.empty()) {
                    canvas.draw_text({kLeft + 16, y + 14}, upper(status), kAccent, 1);
                }
            }
        }

        // Actions.
        const std::vector<Action> actions = get_actions(tree);
        for (size_t i = 0; i < actions.size(); ++i) {
            const bool selected = static_cast<int>(i) == selected_;
            const real_t ry = kRowY0 + static_cast<real_t>(i) * (kRowH + kRowGap);
            const Color accent = actions[i] == Action::SignOut ? kWarn : kAccent;
            canvas.fill_rect({kLeft, ry}, {kWidth, kRowH}, selected ? kPanelSelected : kPanel);
            canvas.stroke_rect({kLeft, ry}, {kWidth, kRowH}, selected ? accent : kBorder);
            if (selected) canvas.fill_rect({kLeft, ry}, {5, kRowH}, accent);
            const std::string label = (selected ? "> " : "  ") + get_label(actions[i]);
            canvas.draw_text({kLeft + 14, ry + 12}, label, selected ? kSand : kMuted, 2);
        }

        const InputDevice device = tree->input().active_device();
        if (!actions.empty() && device != InputDevice::Touch && device != InputDevice::Pen) {
            draw_prompt_line_centered(canvas, screen.x, 440.0f, "", prompt_for_action("ui_accept", device),
                                      " SELECT", 1, kMuted, kSand);
        }
        draw_local_service_badge(canvas, tree);
    }

private:
    enum class Action { SignIn, Check, SignOut };

    static OnlineAccount::State recorded_state(uint8_t flags) {
        if (flags & SessionState::Working) return OnlineAccount::State::Working;
        return flags & SessionState::SignedIn ? OnlineAccount::State::SignedIn : OnlineAccount::State::SignedOut;
    }

    std::vector<Action> get_actions(SceneTree* tree) const {
        const auto* account = tree->online;
        const auto* session = session_state(tree);
        const uint8_t recorded = session && session->playback ? session->online : 0;
        if (account ? (!account->has_transport() || account->is_posting_result())
                    : (!(recorded & SessionState::Connected) || (recorded & SessionState::Posting)))
            return {};
        switch (account ? account->get_state() : recorded_state(recorded)) {
            case OnlineAccount::State::SignedOut: return {Action::SignIn};
            case OnlineAccount::State::SignedIn:
                return {Action::Check, Action::SignOut};
            case OnlineAccount::State::Working: return {};
        }
        return {};
    }

    std::string get_label(Action action) const {
        switch (action) {
            case Action::SignIn: return "SIGN IN AS GUEST";
            case Action::Check: return "CHECK SIGN-IN";
            case Action::SignOut: return confirm_sign_out_ ? "PRESS AGAIN TO SIGN OUT" : "SIGN OUT";
        }
        return "";
    }

    void activate(SceneTree* tree, Action action) {
        OnlineAccount* account = tree->online;
        switch (action) {
            case Action::SignIn:
                if (account) {
                    const std::string& url =
                        tree->service_url_override.empty() ? service_url : tree->service_url_override;
                    account->sign_in_as_guest(url);
                }
                selected_ = 0;
                break;
            case Action::Check:
                if (account) account->check_sign_in();
                selected_ = 0;
                break;
            case Action::SignOut:
                if (!confirm_sign_out_) {
                    confirm_sign_out_ = true;
                    return;
                }
                if (account) account->sign_out();
                selected_ = 0;
                break;
        }
        confirm_sign_out_ = false;
    }

    int selected_ = 0;
    bool confirm_sign_out_ = false;
    bool pointer_was_down_ = false;
};

}  // namespace

void register_online_types(NodeRegistry& registry) { registry.add<OnlineScreen>("OnlineScreen"); }

}  // namespace pocket
