#include "engine/online/score_reporter.h"

#include <algorithm>
#include <utility>

#include "engine/online/sha256.h"
#include "engine/save_data.h"

namespace pocket {
namespace {

constexpr size_t kMaxPending = 128;
constexpr size_t kMaxOutboxBytes = 64 * 1024;
constexpr double kFirstRetrySeconds = 30;
constexpr double kMaxRetrySeconds = 300;

std::string outbox_name(const OnlineIdentity& owner) {
    // Bind results to both issuer and player without storing either in the file.
    std::string name = "online-outbox-";
    constexpr char hex[] = "0123456789abcdef";
    for (const uint8_t byte : Sha256::hash(owner.service_url + '\n' + owner.player_id)) {
        name += hex[byte >> 4];
        name += hex[byte & 15];
    }
    return name;
}

bool is_permanent_rejection(const ServiceResult& result) {
    // An unrecognised 404 may mean the deployment hasn't added this route yet.
    return result.status == 413 || result.code == "unknown_board" || result.code == "invalid_score" ||
           result.code == "invalid_json" || result.code == "player_not_found";
}

}  // namespace

ScoreReporter::ScoreReporter(OnlineAccount& account, SaveData& saves)
    : Node("ScoreReporter"), account_(account), saves_(saves) {
    process_mode = ProcessMode::Always;
}

uint64_t ScoreReporter::queue_result(RankedRun run) {
    sync_account();
    if (!owner_) return 0;
    const uint64_t ticket = ++latest_ticket_;
    latest_report_ = {ReportState::NotQueued, {}};
    if (pending_.size() >= kMaxPending) return ticket;
    run.finished_at = saves_.get_local_timestamp();
    pending_.push_back({std::move(run), ticket});
    if (!write_outbox()) {
        pending_.pop_back();
        return ticket;
    }
    latest_report_.state = account_.has_transport() ? ReportState::Waiting : ReportState::NoTransport;
    return ticket;
}

ScoreReport ScoreReporter::get_report(uint64_t ticket) const {
    return ticket != 0 && ticket == latest_ticket_ ? latest_report_ : ScoreReport{};
}

void ScoreReporter::pump(double elapsed) {
    retry_left_ = std::max(0.0, retry_left_ - elapsed);
    sync_account();
    if (!owner_ || !account_.has_transport() || in_flight_ || pending_.empty() || retry_left_ > 0) return;
    if (account_.start_result_post(*owner_, pending_.front().run)) {
        in_flight_ = true;
        if (pending_.front().ticket == latest_ticket_ && latest_ticket_ != 0) {
            latest_report_.state = ReportState::Posting;
        }
    }
}

void ScoreReporter::sync_account() {
    if (in_flight_) {
        if (auto reply = account_.take_result_post_reply()) handle_reply(*reply);
        else return;
    }
    auto active = account_.get_identity();
    if (active == owner_) return;
    owner_ = std::move(active);
    pending_.clear();
    latest_report_ = {};
    retry_left_ = 0;
    retry_delay_ = kFirstRetrySeconds;
    if (!owner_) return;

    save_name_ = outbox_name(*owner_);
    JsonValue json;
    const std::string text = saves_.read_text(save_name_, kMaxOutboxBytes);
    if (!parse_json(text, &json) || json.get_number("version") != 1) return;
    const JsonValue* runs = json.get("pending");
    if (!runs || runs->kind != JsonValue::Kind::Array || runs->items.size() > kMaxPending) return;
    for (const auto& item : runs->items) {
        RankedRun run;
        if (decode_ranked_run(item, run)) pending_.push_back({std::move(run)});
    }
}

void ScoreReporter::handle_reply(const ResultPostReply& reply) {
    in_flight_ = false;
    const bool latest = pending_.front().ticket != 0 && pending_.front().ticket == latest_ticket_;
    if (reply.result.ok || is_permanent_rejection(reply.result)) {
        if (latest) {
            latest_report_ = {reply.result.ok ? ReportState::Posted : ReportState::Rejected, reply.best};
        }
        pending_.pop_front();
        // If saving the removal fails, a duplicate after restart is harmless:
        // the service only keeps a strictly better score for this player.
        write_outbox();
        retry_delay_ = kFirstRetrySeconds;
    } else {
        if (latest) latest_report_.state = ReportState::Waiting;
        retry_left_ = retry_delay_;
        retry_delay_ = std::min(retry_delay_ * 2, kMaxRetrySeconds);
    }
}

bool ScoreReporter::write_outbox() {
    std::string text = "{\"version\":1,\"pending\":[";
    for (const auto& pending : pending_) {
        text += encode_ranked_run(pending.run);
        text += ',';
    }
    if (!pending_.empty()) text.pop_back();
    text += "]}\n";
    return text.size() <= kMaxOutboxBytes && saves_.write_text(save_name_, text);
}

}  // namespace pocket
