// Online tests: SHA-256, JSON, proof of work, the credential file and the
// account and result outbox, with a fake transport. Nothing here touches the network or the
// real save directory (docs/ONLINE.md, ON9).

#include <cstdio>
#include <deque>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "engine/online/credential.h"
#include "engine/online/game_services.h"
#include "engine/online/json.h"
#include "engine/online/online_account.h"
#include "engine/online/score_reporter.h"
#include "engine/online/sha256.h"
#include "engine/save_data.h"

using namespace pocket;

namespace {

int g_failures = 0;
std::filesystem::path test_root;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            ++g_failures;                                                    \
        }                                                                    \
    } while (0)

std::string hex(const Sha256::Digest& digest) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    for (const uint8_t b : digest) {
        out.push_back(digits[b >> 4]);
        out.push_back(digits[b & 15]);
    }
    return out;
}

// Replies in order; records every request.
class FakeTransport : public HttpTransport {
public:
    std::deque<HttpResponse> replies;
    std::vector<HttpRequest> requests;

    HttpResponse send(const HttpRequest& request) override {
        requests.push_back(request);
        if (replies.empty()) return HttpResponse{0, "", "no reply scripted"};
        HttpResponse reply = replies.front();
        replies.pop_front();
        return reply;
    }
};

std::string temp_dir(const char* name) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path dir = test_root / name;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    return dir.string();
}

const char* kService = "https://service.test";
const char* kRefresh = "p_abc.r_def.c2VjcmV0.dGFn";

void test_sha256() {
    CHECK(hex(Sha256::hash("")) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(hex(Sha256::hash("abc")) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(hex(Sha256::hash("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")) ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    // A million 'a's, fed in uneven pieces.
    Sha256 sha;
    const std::string piece(997, 'a');
    size_t left = 1000000;
    while (left > 0) {
        const size_t n = left < piece.size() ? left : piece.size();
        sha.update(piece.data(), n);
        left -= n;
    }
    CHECK(hex(sha.finish()) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

void test_proof_of_work() {
    // Expected nonces from an independent solver (Python's hashlib), using
    // the service's rule: SHA-256(challenge || 8-byte big-endian nonce).
    uint64_t nonce = 0;
    CHECK(solve_challenge("1797000120.16.q3abc.Zktag", 16, &nonce, nullptr) && nonce == 23296);
    CHECK(solve_challenge("1797000120.12.AAAA.BBBB", 12, &nonce, nullptr) && nonce == 15658);
    CHECK(solve_challenge("x", 8, &nonce, nullptr) && nonce == 183);
    CHECK(has_enough_work("x", 183, 9));
    CHECK(!has_enough_work("x", 183, 10));
    CHECK(!has_enough_work("x", 182, 8));
    CHECK(has_enough_work("anything", 0, 0));

    std::atomic<bool> cancel{true};
    CHECK(!solve_challenge("x", 64, &nonce, &cancel));
}

void test_json() {
    JsonValue v;
    CHECK(parse_json(R"({"a": "x\"yé", "n": 16, "e": {"code": "c"}, "l": [1, true, null]})", &v));
    CHECK(v.get_string("a") == "x\"y\xc3\xa9");
    CHECK(v.get_number("n") == 16);
    CHECK(v.get("e") && v.get("e")->get_string("code") == "c");
    CHECK(v.get("l") && v.get("l")->items.size() == 3);
    CHECK(v.get_string("missing").empty());
    CHECK(!parse_json("{\"a\": 1} trailing", &v));
    CHECK(!parse_json("{\"a\": }", &v));
    CHECK(!parse_json("\"unterminated", &v));
    CHECK(!parse_json(std::string(40, '[') + std::string(40, ']'), &v));
    CHECK(quote_json("a\"b\\c\n") == "\"a\\\"b\\\\c\\n\"");
}

void test_credential_file() {
    const std::string dir = temp_dir("credential");
    const std::string path = dir + "/sub/online-credential";
    Credential c{kService, "p_abc", "Pilot 4821", kRefresh};
    CHECK(write_credential(path, c));
    Credential back;
    CHECK(read_credential(path, &back));
    CHECK(back.service_url == kService && back.player_id == "p_abc" &&
          back.display_name == "Pilot 4821" && back.refresh_token == kRefresh);

    // Replacing an existing file works (the rename overwrites).
    c.display_name = "Pilot 7";
    CHECK(write_credential(path, c));
    CHECK(read_credential(path, &back) && back.display_name == "Pilot 7");
    CHECK(!std::filesystem::exists(path + ".tmp"));

    // Values that could not have come from the service are refused.
    Credential bad = c;
    bad.service_url = "http://service.test";
    CHECK(!write_credential(dir + "/bad", bad));
    bad = c;
    bad.refresh_token = "has space";
    CHECK(!write_credential(dir + "/bad", bad));
    bad = c;
    bad.display_name = "line\nbreak";
    CHECK(!write_credential(dir + "/bad", bad));

    // Malformed or missing files read as signed out.
    std::FILE* f = std::fopen((dir + "/garbage").c_str(), "wb");
    std::fputs("not a credential\n", f);
    std::fclose(f);
    CHECK(!read_credential(dir + "/garbage", &back));
    CHECK(!read_credential(dir + "/missing", &back));

    CHECK(delete_credential(path));
    CHECK(!read_credential(path, &back));
}

HttpResponse reply(int status, const std::string& body) { return HttpResponse{status, body, ""}; }

void test_signed_out_is_silent() {
    const std::string dir = temp_dir("silent");
    FakeTransport transport;
    OnlineAccount account(&transport, dir + "/online-credential");
    account.load();
    CHECK(!account.is_signed_in());
    CHECK(account.get_display_name().empty());
    account.check_sign_in();  // ignored while signed out
    account.sign_out();
    account.wait();
    CHECK(transport.requests.empty());
    CHECK(!std::filesystem::exists(dir + "/online-credential"));
}

void test_sign_in_round_trip() {
    const std::string dir = temp_dir("round_trip");
    const std::string path = dir + "/online-credential";
    FakeTransport transport;
    transport.replies.push_back(reply(200, R"({"challenge":"x","difficulty":8,"expires_at":"t"})"));
    transport.replies.push_back(reply(201, std::string(R"({"player_id":"p_abc","display_name":"Pilot 4821",)") +
                                               "\"refresh_token\":\"" + kRefresh +
                                               R"(","access_token":"eyJ.a.b","expires_in":900})"));
    OnlineAccount account(&transport, path);
    account.load();
    account.sign_in_as_guest(kService);
    account.wait();
    CHECK(account.is_signed_in());
    CHECK(account.get_display_name() == "Pilot 4821");
    CHECK(transport.requests.size() == 2);
    if (transport.requests.size() == 2) {
        CHECK(transport.requests[0].method == "GET");
        CHECK(transport.requests[0].url == std::string(kService) + "/v1/challenges");
        CHECK(transport.requests[1].method == "POST");
        CHECK(transport.requests[1].body == R"({"challenge":"x","nonce":183})");
    }

    // A new start reads the saved sign-in with no requests.
    FakeTransport later;
    OnlineAccount restarted(&later, path);
    restarted.load();
    CHECK(restarted.is_signed_in() && restarted.get_display_name() == "Pilot 4821");
    CHECK(later.requests.empty());

    // Checking refreshes, then reads the profile with the access token.
    later.replies.push_back(reply(200, R"({"access_token":"eyJ.c.d","expires_in":900})"));
    later.replies.push_back(reply(200, R"({"player_id":"p_abc","display_name":"Renamed","created_at":"t"})"));
    restarted.check_sign_in();
    restarted.wait();
    CHECK(restarted.is_signed_in() && restarted.get_display_name() == "Renamed");
    CHECK(later.requests.size() == 2);
    if (later.requests.size() == 2) {
        CHECK(later.requests[0].body == std::string("{\"refresh_token\":\"") + kRefresh + "\"}");
        bool bearer = false;
        for (const std::string& h : later.requests[1].headers) bearer = bearer || h == "Authorization: Bearer eyJ.c.d";
        CHECK(bearer);
    }
    Credential saved;
    CHECK(read_credential(path, &saved) && saved.display_name == "Renamed");

    restarted.sign_out();
    CHECK(!restarted.is_signed_in());
    CHECK(!std::filesystem::exists(path));
}

void test_failures_are_messages() {
    const std::string dir = temp_dir("failures");
    const std::string path = dir + "/online-credential";

    // No network: still signed out, nothing saved.
    FakeTransport offline;
    OnlineAccount a(&offline, path);
    a.load();
    a.sign_in_as_guest(kService);
    a.wait();
    CHECK(!a.is_signed_in());
    CHECK(a.get_status_message() == "could not reach the service");
    CHECK(!std::filesystem::exists(path));

    // Paused service.
    FakeTransport paused;
    paused.replies.push_back(reply(429, R"({"message":"Too Many Requests"})"));
    OnlineAccount b(&paused, path);
    b.load();
    b.sign_in_as_guest(kService);
    b.wait();
    CHECK(!b.is_signed_in());
    CHECK(b.get_status_message() == "the service is busy or paused; try later");

    // A plain-HTTP service address is refused before any request.
    FakeTransport insecure;
    OnlineAccount c(&insecure, path);
    c.load();
    c.sign_in_as_guest("http://service.test");
    c.wait();
    CHECK(insecure.requests.empty() && !c.is_signed_in());

    // A rejected refresh token keeps the saved sign-in: signing out is the
    // player's choice.
    CHECK(write_credential(path, Credential{kService, "p_abc", "Pilot 4821", kRefresh}));
    FakeTransport rejected;
    rejected.replies.push_back(
        reply(401, R"({"error":{"code":"invalid_refresh_token","message":"revoked"}})"));
    OnlineAccount d(&rejected, path);
    d.load();
    d.check_sign_in();
    d.wait();
    CHECK(d.is_signed_in());
    CHECK(d.get_status_message() == "the sign-in was not accepted");
    CHECK(std::filesystem::exists(path));

    // Without a transport (the handheld), a saved sign-in still counts.
    OnlineAccount e(nullptr, path);
    e.load();
    CHECK(e.is_signed_in() && !e.has_transport());
    e.check_sign_in();
    CHECK(e.is_signed_in());
}

class MemorySaves : public SaveData {
public:
    std::string read_text(std::string_view name, size_t) const override {
        const auto it = files.find(std::string(name));
        return it == files.end() ? std::string{} : it->second;
    }
    bool write_text(std::string_view name, std::string_view text) override {
        if (fail_writes) return false;
        files[std::string(name)] = text;
        return true;
    }
    std::string get_local_date() const override { return "2026-12-11"; }
    std::string get_local_timestamp() const override { return timestamp; }

    std::map<std::string, std::string> files;
    std::string timestamp = "2026-12-11T17:02:41-05:00";
    bool fail_writes = false;
};

RankedRun rally_result(int64_t score) { return {"time-to-spare", "1", score, {}}; }

void test_report_and_refresh() {
    const std::string path = temp_dir("post") + "/online-credential";
    FakeTransport net;
    OnlineAccount account(&net, path);
    MemorySaves saves;
    ScoreReporter reporter(account, saves);
    CHECK(reporter.queue_result(rally_result(100)) == 0);
    reporter.pump(600);
    CHECK(net.requests.empty() && saves.files.empty());

    CHECK(write_credential(path, Credential{kService, "p_abc", "Pilot 4821", kRefresh}));
    account.load();
    reporter.pump(0);  // a credential alone makes no requests
    CHECK(net.requests.empty() && saves.files.empty());

    net.replies.push_back(reply(200, R"({"access_token":"eyJ.a.b","expires_in":900})"));
    net.replies.push_back(reply(200, R"({"improved":true,"best_score":426,"rank":12})"));
    const uint64_t ticket = reporter.queue_result(rally_result(426));
    CHECK(reporter.get_report(ticket).state == ReportState::Waiting);
    CHECK(saves.files.size() == 1);
    if (!saves.files.empty()) {
        CHECK(saves.files.begin()->second.find(kRefresh) == std::string::npos);
        CHECK(saves.files.begin()->second.find("p_abc") == std::string::npos);
    }
    reporter.pump(0);
    account.wait();
    reporter.pump(0);
    const auto report = reporter.get_report(ticket);
    CHECK(report.state == ReportState::Posted && report.best.improved);
    CHECK(report.best.score == 426 && report.best.rank == 12);
    CHECK(net.requests.size() == 2);
    if (net.requests.size() == 2) {
        CHECK(net.requests[0].url == std::string(kService) + "/v1/sessions");
        const auto& post = net.requests[1];
        CHECK(post.method == "POST" && post.url == std::string(kService) + "/v1/results");
        CHECK(post.headers.back() == "Authorization: Bearer eyJ.a.b");
        CHECK(post.body == R"({"board":"time-to-spare","ruleset":"1","score":426,"finished_at":"2026-12-11T17:02:41-05:00"})");
    }

    saves.timestamp.clear();  // unset handheld clock
    net.replies.push_back(reply(401, "{}"));
    net.replies.push_back(reply(200, R"({"access_token":"eyJ.c.d"})"));
    net.replies.push_back(reply(200, R"({"improved":false,"best_score":426,"rank":null})"));
    const uint64_t later = reporter.queue_result(rally_result(192));
    reporter.pump(0);
    account.wait();
    reporter.pump(0);
    CHECK(net.requests.size() == 5);
    if (net.requests.size() == 5) {
        CHECK(net.requests[2].headers.back() == "Authorization: Bearer eyJ.a.b");
        CHECK(net.requests[3].url == std::string(kService) + "/v1/sessions");
        CHECK(net.requests[4].headers.back() == "Authorization: Bearer eyJ.c.d");
        CHECK(net.requests[4].body == R"({"board":"time-to-spare","ruleset":"1","score":192})");
    }
    const auto not_best = reporter.get_report(later);
    CHECK(not_best.state == ReportState::Posted && !not_best.best.improved && not_best.best.rank == 0);
    CHECK(account.is_signed_in());

    net.replies.push_back(reply(400, R"({"error":{"code":"unknown_board","message":"closed"}})"));
    const uint64_t closed = reporter.queue_result(rally_result(551));
    reporter.pump(0);
    account.wait();
    reporter.pump(0);
    CHECK(reporter.get_report(closed).state == ReportState::Rejected);
    reporter.pump(600);
    CHECK(net.requests.size() == 6);  // a permanent rejection doesn't retry
    CHECK(!saves.files.empty() && saves.files.begin()->second.find("\"pending\":[]") != std::string::npos);

    saves.fail_writes = true;
    const uint64_t failed = reporter.queue_result(rally_result(105));
    CHECK(reporter.get_report(failed).state == ReportState::NotQueued);
    reporter.pump(600);
    CHECK(net.requests.size() == 6);
}

void test_offline_result_retries_on_its_own_account() {
    const std::string path = temp_dir("queued") + "/online-credential";
    const Credential owner{kService, "p_abc", "Pilot 4821", kRefresh};
    CHECK(write_credential(path, owner));
    MemorySaves saves;

    // A signed-in handheld queues its run even without HTTPS support.
    {
        OnlineAccount handheld(nullptr, path);
        handheld.load();
        ScoreReporter report(handheld, saves);
        const auto id = report.queue_result(rally_result(417));
        CHECK(report.get_report(id).state == ReportState::NoTransport);
    }

    // Neither another guest of this service nor the same ID elsewhere
    // can post the stored run.
    for (const Credential& other : {Credential{kService, "p_other", "Pilot 1", kRefresh},
                                   Credential{"https://another.test", "p_abc", "Pilot 2", kRefresh}}) {
        CHECK(write_credential(path, other));
        FakeTransport net;
        OnlineAccount account(&net, path);
        account.load();
        ScoreReporter reporter(account, saves);
        reporter.pump(0);
        account.wait();
        CHECK(net.requests.empty());
    }

    CHECK(write_credential(path, owner));
    FakeTransport net;
    net.replies.push_back(reply(200, R"({"access_token":"header.old.token"})"));
    net.replies.push_back(reply(404, R"({"message":"Not Found"})"));
    net.replies.push_back(reply(200, R"({"improved":true,"best_score":417,"rank":1})"));
    OnlineAccount account(&net, path);
    account.load();
    ScoreReporter reporter(account, saves);
    saves.timestamp = "2027-01-01T00:00:00+00:00";  // a retry keeps the original finish time
    reporter.pump(0);
    account.wait();
    reporter.pump(0);
    reporter.pump(29);
    account.wait();
    CHECK(net.requests.size() == 2);
    reporter.pump(1);
    account.wait();
    reporter.pump(0);
    CHECK(net.requests.size() == 3);
    if (net.requests.size() == 3) {
        CHECK(net.requests[1].body == net.requests[2].body);
        CHECK(net.requests[2].body.find("2026-12-11T17:02:41-05:00") != std::string::npos);
    }

    CHECK(!saves.files.empty() && saves.files.begin()->second.find("\"pending\":[]") != std::string::npos);
}

void test_prepare_handheld() {
    const std::string dir = temp_dir("handheld");
    const std::string path = dir + "/online-credential";
    const std::string handheld = dir + "/handheld/online-credential";

    // Signed out: nothing to prepare.
    FakeTransport transport;
    OnlineAccount out(&transport, path);
    out.load();
    CHECK(std::filesystem::path(out.get_handheld_path()) == std::filesystem::path(handheld));
    out.prepare_handheld();
    CHECK(!std::filesystem::exists(handheld));

    // Signed in: the copy is the same sign-in, written without a request.
    CHECK(write_credential(path, Credential{kService, "p_abc", "Pilot 4821", kRefresh}));
    OnlineAccount account(&transport, path);
    account.load();
    account.prepare_handheld();
    CHECK(account.get_status_message() == "handheld copy ready: run pl copy-login");
    Credential copy;
    CHECK(read_credential(handheld, &copy));
    CHECK(copy.service_url == kService && copy.player_id == "p_abc" &&
          copy.display_name == "Pilot 4821" && copy.refresh_token == kRefresh);
    CHECK(transport.requests.empty());

    // The handheld reads the moved copy as signed in.
    OnlineAccount device(nullptr, handheld);
    device.load();
    CHECK(device.is_signed_in() && device.get_display_name() == "Pilot 4821");

    // Signing out also removes a copy that was never moved.
    account.sign_out();
    CHECK(!std::filesystem::exists(path));
    CHECK(!std::filesystem::exists(handheld));
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    test_root = argv[1];
    test_sha256();
    test_proof_of_work();
    test_json();
    test_credential_file();
    test_signed_out_is_silent();
    test_sign_in_round_trip();
    test_failures_are_messages();
    test_prepare_handheld();
    test_report_and_refresh();
    test_offline_result_retries_on_its_own_account();
    if (g_failures == 0) std::printf("online_tests: all passed\n");
    return g_failures == 0 ? 0 : 1;
}
