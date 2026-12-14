#pragma once

#include <array>
#include <deque>

#include "engine/scene_tree.h"
#include "features/vehicle_combat.h"

namespace pocket {

// Local experiment: delay agreement, not input collection. No networking,
// prediction or rollback. One element in the FIFO represents one local tick.
enum class AgreedStep { Normal, Fixed, Jitter };
using TownInputs = std::array<PlayerInput, 2>;

class TownSession : public Node, public TickDriver {
public:
    TownSession(bool wingman, AgreedStep schedule)
        : Node("TownSession"), wingman_(wingman), schedule_(schedule) { add_to_group("town_session"); }
    bool has_wingman() const { return wingman_; }
    TownInputs collect_inputs() const;
    void submit_inputs(const TownInputs& inputs);
    void advance_input_tick(SceneTree&) override { submit_inputs(collect_inputs()); }

protected:
    void _ready() override { get_tree()->tick_driver = this; }
    void _exit_tree() override { get_tree()->tick_driver = nullptr; }

private:
    bool wingman_;
    AgreedStep schedule_;
    std::deque<TownInputs> pending_;
    unsigned phase_ = 0;
};

}  // namespace pocket
