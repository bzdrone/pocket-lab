#include "features/snapshot_buffer.h"

namespace pocket {

void SnapshotBuffer::add(uint64_t tick, const VisualPose& pose, bool jumped) {
    if (!samples_.empty() && tick <= samples_.back().tick) return;
    samples_.push_back({tick, pose, jumped});
    if (samples_.size() > kMaxSamples) samples_.pop_front();
}

VisualPose SnapshotBuffer::sample(double tick) const {
    if (samples_.empty()) return {};
    for (size_t i = samples_.size(); i-- > 0;) {
        const Sample& from = samples_[i];
        if (tick < static_cast<double>(from.tick)) continue;
        if (i + 1 == samples_.size() || samples_[i + 1].jumped) return from.pose;
        const Sample& to = samples_[i + 1];
        const double t = (tick - static_cast<double>(from.tick)) / static_cast<double>(to.tick - from.tick);
        return blend(from.pose, to.pose, static_cast<real_t>(t));
    }
    return samples_.front().pose;
}

}  // namespace pocket
