#pragma once

#include <deque>

#include "engine/node.h"
#include "engine/online/online_account.h"

namespace pocket {

class SaveData;

enum class ReportState { SignedOut, Waiting, NoTransport, Posting, Posted, Rejected, NotQueued };

struct ScoreReport {
    ReportState state = ReportState::SignedOut;
    OnlineBest best;
};

// Installation-wide outbox. The game owns eligibility and its local record;
// this node persists and sends the online copy on the finishing account.
class ScoreReporter : public Node {
public:
    ScoreReporter(OnlineAccount& account, SaveData& saves);

    // Returns 0 when signed out. Otherwise identifies the latest report
    // for the results screen, whether or not it could be added to the outbox.
    uint64_t queue_result(RankedRun run);
    ScoreReport get_report(uint64_t ticket) const;
    void pump(double elapsed);

protected:
    void _process(double delta) override { pump(delta); }

private:
    struct PendingRun {
        RankedRun run;
        uint64_t ticket = 0;  // only the current session's UI needs this
    };

    void sync_account();
    void handle_reply(const ResultPostReply& reply);
    bool write_outbox();

    OnlineAccount& account_;
    SaveData& saves_;
    std::optional<OnlineIdentity> owner_;
    std::string save_name_;
    std::deque<PendingRun> pending_;
    double retry_left_ = 0;
    double retry_delay_ = 0;
    bool in_flight_ = false;
    uint64_t latest_ticket_ = 0;
    ScoreReport latest_report_;
};

}  // namespace pocket
