#include <cstdio>
#include <cstdlib>
#include <string>

#include "engine/node.h"
#include "engine/scene_tree.h"
#include "engine/trace.h"

using namespace pocket;

namespace {

#define CHECK(condition) do { \
    if (!(condition)) { \
        std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        std::exit(1); \
    } \
} while (false)

void test_scalar_trace(const std::string& path) {
    {
        RecordingTrace writer;
        CHECK(writer.open(path));
        writer.mark(0x1234);
        writer.value(1.0f);
        writer.value(0.0);
        CHECK(writer.finish());
    }
    {
        ValidatingTrace validator;
        CHECK(validator.open(path));
        validator.mark(0x1234);
        // The stream stores bytes rather than a type tag. Same bits match.
        validator.value(uint32_t{0x3f800000});
        validator.value(0.0);
        CHECK(validator.finish());
    }
    {
        ValidatingTrace validator;
        CHECK(validator.open(path));
        validator.mark(0x1234);
        validator.value(1.0f);
        validator.set_context(3, 7);
        validator.value(-0.0);
        const std::string error = "frame 3 tick 7 payload byte 6: expected [00 00 00 00 00 00 00 00] "
                                  "actual [00 00 00 00 00 00 00 80]";
        CHECK(validator.get_error() == error);
        validator.set_context(4, 8);
        validator.value(8.0);
        CHECK(!validator.finish() && validator.get_error() == error);
    }
    {
        ValidatingTrace validator;
        CHECK(validator.open(path));
        validator.mark(0x1234);
        CHECK(!validator.finish());
        CHECK(validator.get_error().find("unconsumed reference trace data") != std::string::npos);
    }
    {
        ValidatingTrace validator;
        CHECK(validator.open(path));
        validator.mark(0x1234);
        validator.value(1.0f);
        validator.value(0.0);
        validator.value(int32_t{1});
        CHECK(!validator.finish());
        CHECK(validator.get_error().find("reference trace ended") != std::string::npos);
    }
    CHECK(std::remove(path.c_str()) == 0);
}

class SampleSimulation final : public Node {
public:
    explicit SampleSimulation(bool different = false) : Node("Sample"), different_(different) {}

private:
    void _physics_process(double) override {
        ++state_;
        if (Trace* trace = get_tree()->sim_trace) {
            trace->value(state_ + (different_ && state_ == 2 ? 1 : 0));
        }
    }

    bool different_;
    int32_t state_ = 0;
};

void test_two_streams(const std::string& prefix) {
    const std::string sim_path = prefix + ".sim.trace";
    const std::string local_path = prefix + ".local.trace";
    {
        RecordingTrace sim;
        RecordingTrace local;
        CHECK(sim.open(sim_path) && local.open(local_path));
        SceneTree tree;
        tree.sim_trace = &sim;
        tree.local_trace = &local;
        tree.get_root()->add_child<SampleSimulation>();
        CHECK(tree.advance(0.01) == 0);
        CHECK(tree.advance(0.04) == 3);
        CHECK(sim.finish() && local.finish());
    }
    {
        ValidatingTrace sim;
        ValidatingTrace local;
        CHECK(sim.open(sim_path) && local.open(local_path));
        SceneTree tree;
        tree.sim_trace = &sim;
        tree.local_trace = &local;
        tree.get_root()->add_child<SampleSimulation>();
        CHECK(tree.advance(0.01) == 0);
        CHECK(tree.advance(0.04) == 3);
        CHECK(sim.finish() && local.finish());
    }
    {
        // Simulation can match with different frame grouping if the caller
        // isn't comparing the local stream.
        ValidatingTrace sim;
        CHECK(sim.open(sim_path));
        SceneTree tree;
        tree.sim_trace = &sim;
        tree.get_root()->add_child<SampleSimulation>();
        CHECK(tree.advance(0.05) == 3);
        CHECK(sim.finish());
    }
    {
        ValidatingTrace sim;
        ValidatingTrace local;
        CHECK(sim.open(sim_path) && local.open(local_path));
        SceneTree tree;
        tree.sim_trace = &sim;
        tree.local_trace = &local;
        tree.get_root()->add_child<SampleSimulation>();
        CHECK(tree.advance(0.02) == 0);  // Elapsed differs before the first step.
        CHECK(!sim.has_error() && local.has_error());
        CHECK(tree.get_physics_tick() == 0);
    }
    {
        ValidatingTrace sim;
        ValidatingTrace local;
        CHECK(sim.open(sim_path) && local.open(local_path));
        SceneTree tree;
        tree.sim_trace = &sim;
        tree.local_trace = &local;
        tree.get_root()->add_child<SampleSimulation>(true);
        CHECK(tree.advance(0.01) == 0);
        CHECK(tree.advance(0.04) == 2);  // Stop after the first failing tick.
        CHECK(sim.has_error() && !local.has_error());
        CHECK(sim.get_error().find("frame 1 tick 1 payload byte 4") != std::string::npos);
        CHECK(tree.get_physics_tick() == 2 && tree.get_frame() == 1);
    }
    CHECK(std::remove(sim_path.c_str()) == 0);
    CHECK(std::remove(local_path.c_str()) == 0);
}

// Turn on the first tick, then drive on the second. The first position
// sample still agrees even when the underlying heading is already wrong.
class BacktrackingSimulation final : public Node {
public:
    BacktrackingSimulation(int32_t turn_rate, bool trace_heading)
        : Node("Backtracking"), turn_rate_(turn_rate), trace_heading_(trace_heading) {}

private:
    void _physics_process(double) override {
        if (get_tree()->get_physics_tick() == 0) heading_ += turn_rate_;
        else position_ += heading_;

        if (Trace* trace = get_tree()->sim_trace) {
            if (trace_heading_) trace->value(heading_);
            trace->value(position_);
        }
    }

    int32_t turn_rate_;
    bool trace_heading_;
    int32_t heading_ = 0;
    int32_t position_ = 0;
};

void test_backtracking(const std::string& path) {
    for (bool trace_heading : {false, true}) {
        // All runs advance the same two intervals. Only the candidate's
        // rate changes; the reference is regenerated for each probe layout.
        const auto run = [trace_heading](Trace& trace, int32_t turn_rate) {
            SceneTree tree;
            tree.sim_trace = &trace;
            tree.get_root()->add_child<BacktrackingSimulation>(turn_rate, trace_heading);
            CHECK(tree.advance(tree.get_physics_delta()) == 1);
            if (!trace.has_error()) CHECK(tree.advance(tree.get_physics_delta()) == 1);
        };
        {
            RecordingTrace reference;
            CHECK(reference.open(path));
            run(reference, 3);
            CHECK(reference.finish());
        }
        {
            ValidatingTrace candidate;
            CHECK(candidate.open(path));
            run(candidate, 2);
            CHECK(!candidate.finish());
            const std::string where = trace_heading ? "frame 0 tick 0 payload byte 0"
                                                    : "frame 1 tick 1 payload byte 4";
            CHECK(candidate.get_error() == where + ": expected [03 00 00 00] actual [02 00 00 00]");
        }
        {
            ValidatingTrace restored;
            CHECK(restored.open(path));
            run(restored, 3);
            CHECK(restored.finish());
        }
        CHECK(std::remove(path.c_str()) == 0);
    }
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2 || argc == 3);
    const std::string prefix = argv[1];
    if (argc == 3) {
        CHECK(std::string{argv[2]} == "--backtracking");
        test_backtracking(prefix + ".backtracking.trace");
        return 0;
    }
    test_scalar_trace(prefix + ".scalar.trace");
    test_two_streams(prefix);
    return 0;
}
