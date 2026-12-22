#pragma once

#include "engine/state_buffer.h"
#include "features/visual_smoothing.h"

namespace pocket {

class Node;

// Something a networked client simulates and draws (features/rollback.h).
class RollbackBody {
public:
    virtual ~RollbackBody() = default;
    virtual Node& get_rollback_node() = 0;
    virtual VisualPose get_pose() const = 0;

    // Everything a step reads or changes, what guides the body included.
    // Only used when snapshots leave bodies out.
    virtual void save_state(StateBuffer& /*out*/) const {}
    virtual void load_state(StateBuffer& /*in*/) {}

    // Hides corrections. The game sets decay_rate, and draws the body at
    // its pose plus the smoother's offset.
    VisualSmoother smoother;
};

}  // namespace pocket
