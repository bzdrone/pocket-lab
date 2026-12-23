// Online tests: SHA-256, JSON, proof of work, the credential file and the
// account and result outbox, with a fake transport. Nothing here touches the network or the
// real save directory (docs/ONLINE.md, ON9).

#include "raw_socket.h"

#include <chrono>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <thread>
#include <vector>

#include "engine/net/connection.h"
#include "engine/net/virtual_connection.h"
#include "engine/online/credential.h"
#include "engine/online/game_services.h"
#include "engine/online/json.h"
#include "engine/online/local_ip.h"
#include "engine/online/online_account.h"
#include "engine/online/score_reporter.h"
#include "engine/online/server_session.h"
#include "engine/online/sha256.h"
#include "engine/save_data.h"
#include "platform/net/tcp_connection.h"
#include "platform/net/websocket.h"
#include "room_rig.h"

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

// The result of a call made with a blocking transport.
ServiceResult run(Task<ServiceResult> call) {
    call.start();
    return call.take_result();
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

// Like a browser: a request waits until the test answers it, and nothing blocks.
class WaitingTransport : public HttpTransport {
public:
    std::vector<HttpRequest> requests;
    std::optional<HttpResponse> answer;
    HttpCall* waiting = nullptr;
    int cancelled = 0;

    bool is_blocking() const override { return false; }
    void start(HttpCall& call) override {
        CHECK(!waiting);
        requests.push_back(call.get_request());
        waiting = &call;
    }
    void cancel(HttpCall& call) override {
        CHECK(waiting == &call);
        waiting = nullptr;
        ++cancelled;
    }
    void poll() override {
        if (waiting && answer) std::exchange(waiting, nullptr)->finish(*std::exchange(answer, std::nullopt));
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

const char* kNewPlayer = R"({"player_id":"p_abc","display_name":"Pilot 4821",)"
                         R"("refresh_token":"p_abc.r_def.c2VjcmV0.dGFn","access_token":"eyJ.a.b","expires_in":900})";

void test_jobs_on_the_main_thread() {
    const std::string path = temp_dir("main_thread") + "/online-credential";
    WaitingTransport net;
    OnlineAccount account(&net, path);
    account.load();
    const auto answer = [&](int status, const char* body) {
        net.answer = reply(status, body);
        account.sync();
    };

    // Each step waits for its response, across any number of frames.
    account.sign_in_as_guest(kService);
    for (int i = 0; i < 3; ++i) account.sync();
    account.wait();  // must not hang
    CHECK(account.get_state() == OnlineAccount::State::Working && net.requests.size() == 1);
    // 16 bits is 23,297 tries, which a frame's share of time may not cover.
    answer(200, R"({"challenge":"1797000120.16.q3abc.Zktag","difficulty":16,"expires_at":"t"})");
    for (int i = 0; i < 100000 && net.requests.size() == 1; ++i) account.sync();
    CHECK(net.requests.size() == 2 && net.requests.back().body.find("\"nonce\":23296") != std::string::npos);
    CHECK(account.get_state() == OnlineAccount::State::Working);
    answer(201, kNewPlayer);
    CHECK(account.is_signed_in() && account.get_display_name() == "Pilot 4821");
    Credential saved;
    CHECK(read_credential(path, &saved) && saved.refresh_token == kRefresh);

    // An expired access token is replaced once, and the score posted again.
    const RankedRun result{"board", "1", 5, ""};
    CHECK(account.start_result_post({kService, "p_abc"}, result));
    CHECK(!account.start_result_post({kService, "p_abc"}, result));  // one job at a time
    answer(401, "");
    CHECK(net.requests.back().url == std::string(kService) + "/v1/sessions");
    answer(200, R"({"access_token":"eyJ.c.d","expires_in":900})");
    CHECK(net.requests.back().url == std::string(kService) + "/v1/results");
    answer(200, R"({"improved":true,"best_score":5,"rank":1})");
    const auto posted = account.take_result_post_reply();
    CHECK(posted && posted->result.ok && posted->best.rank == 1 && !account.is_posting_result());

    // Leaving drops the request in progress; the account still works.
    account.check_sign_in();
    account.settle();
    CHECK(net.cancelled == 1 && account.is_signed_in());
    CHECK(account.start_result_post({kService, "p_abc"}, result));
    account.settle();
    CHECK(net.cancelled == 2 && !account.is_posting_result());
    account.sign_out();
    account.sign_in_as_guest(kService);
    account.settle();
    CHECK(net.cancelled == 3 && account.get_state() == OnlineAccount::State::SignedOut);
    CHECK(!read_credential(path, &saved));

    // So does the end of the account.
    {
        OnlineAccount brief(&net, path);
        brief.load();
        brief.sign_in_as_guest(kService);
    }
    CHECK(net.cancelled == 4 && !net.waiting);
}

void test_sign_in_keeps_another_windows_guest() {
    const std::string path = temp_dir("two_windows") + "/online-credential";
    FakeTransport net;
    OnlineAccount account(&net, path);
    account.load();
    CHECK(write_credential(path, Credential{kService, "p_abc", "Pilot 4821", kRefresh}));
    account.sign_in_as_guest(kService);
    account.wait();
    CHECK(account.is_signed_in() && account.get_display_name() == "Pilot 4821" && net.requests.empty());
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

void test_handheld_reads_copied_credential() {
    const std::string dir = temp_dir("handheld");
    const std::string path = dir + "/online-credential";
    const std::string handheld = dir + "/handheld/online-credential";

    FakeTransport transport;
    CHECK(write_credential(path, Credential{kService, "p_abc", "Pilot 4821", kRefresh}));
    OnlineAccount account(&transport, path);
    account.load();

    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(handheld).parent_path(), ec);
    CHECK(std::filesystem::copy_file(path, handheld, std::filesystem::copy_options::overwrite_existing, ec));
    CHECK(transport.requests.empty());

    // The handheld reads the copied credential as signed in.
    OnlineAccount device(nullptr, handheld);
    device.load();
    CHECK(device.is_signed_in() && device.get_display_name() == "Pilot 4821");

    // Signing out on this device removes its own credential without touching the handheld copy.
    account.sign_out();
    CHECK(!std::filesystem::exists(path));
    CHECK(std::filesystem::exists(handheld));
}

void test_local_ip_target_and_server_client() {
    CHECK(target_host_for_local_ip("https://api.example.net") == "api.example.net");
    CHECK(target_host_for_local_ip("https://api.example.net:8443/v1") == "api.example.net");
    CHECK(target_host_for_local_ip("http://127.0.0.1:8080") == "192.0.2.1");
    CHECK(target_host_for_local_ip("http://localhost:8080") == "192.0.2.1");
    CHECK(target_host_for_local_ip("") == "192.0.2.1");
    CHECK(is_local_service_url("http://127.0.0.1:8080"));
    CHECK(is_local_service_url("http://localhost:8080"));
    CHECK(is_local_service_url("http://127.0.0.1"));
    CHECK(is_local_service_url("http://localhost"));
    CHECK(!is_local_service_url("https://api.example.net"));
    CHECK(!is_local_service_url(""));
    CHECK(url_encode("a b+c") == "a%20b%2Bc");

    FakeTransport net;
    GameServicesClient client(net, kService);

    // 1. Register server.
    net.replies.push_back(HttpResponse{200,
        R"({"server_id":"s_1","service":"pocketlab.1","reach":"lan","lan_address":"192.168.1.10","port":6869,"expires_at":"2026-12-15T17:01:30Z","refresh_after":30})",
        ""});
    ServerRegistration reg;
    ServerRegistrationRequest req;
    req.service = "pocketlab.1";
    req.address = "192.168.1.10";
    req.port = 6869;
    req.display_name = "Alice Room";
    req.players = 1;
    req.max_players = 4;
    req.region = "na-west";
    ServiceResult res = run(client.register_server("tok1", req, &reg));
    CHECK(res.ok && reg.server_id == "s_1" && reg.reach == "lan" && reg.port == 6869 && reg.refresh_after == 30);
    CHECK(net.requests.back().method == "POST" && net.requests.back().url == "https://service.test/v1/servers");

    // 2. Set and clear WAN port.
    net.replies.push_back(HttpResponse{200,
        R"({"server_id":"s_1","service":"pocketlab.1","reach":"lan+wan","lan_address":"192.168.1.10","port":6869,"wan_address":"203.0.113.5","wan_port":7000,"expires_at":"2026-12-15T17:01:30Z","refresh_after":30})",
        ""});
    res = run(client.set_server_wan_port("tok1", "s_1", 7000, &reg));
    CHECK(res.ok && reg.reach == "lan+wan" && reg.wan_port == 7000);
    CHECK(net.requests.back().method == "PUT" && net.requests.back().url == "https://service.test/v1/servers/s_1/wan-port");

    net.replies.push_back(HttpResponse{200,
        R"({"server_id":"s_1","service":"pocketlab.1","reach":"lan","lan_address":"192.168.1.10","port":6869,"expires_at":"2026-12-15T17:01:30Z","refresh_after":30})",
        ""});
    res = run(client.clear_server_wan_port("tok1", "s_1", &reg));
    CHECK(res.ok && reg.reach == "lan" && reg.wan_port == 0);
    CHECK(net.requests.back().method == "DELETE" && net.requests.back().url == "https://service.test/v1/servers/s_1/wan-port");

    // 3. Search servers.
    net.replies.push_back(HttpResponse{200,
        R"({"service":"pocketlab.1","servers":[{"server_id":"s_1","display_name":"Alice Room","address":"192.168.1.10","port":6869,"reach":"lan","players":1,"max_players":4,"region":"na-west"}]})",
        ""});
    std::vector<ServerListing> listings;
    res = run(client.search_servers("tok1", ServerSearchQuery{"pocketlab.1", "na-west", true, "alice room"}, &listings));
    CHECK(res.ok && listings.size() == 1 && listings[0].server_id == "s_1" && listings[0].reach == "lan");
    CHECK(net.requests.back().url ==
          "https://service.test/v1/servers?service=pocketlab.1&region=na-west&has_space=true&q=alice%20room");

    // 4. Delete server (204 No Content with empty body).
    net.replies.push_back(HttpResponse{204, "", ""});
    res = run(client.delete_server("tok1", "s_1"));
    CHECK(res.ok && res.status == 204);
    CHECK(net.requests.back().method == "DELETE" && net.requests.back().url == "https://service.test/v1/servers/s_1");
}

void test_server_session_lifecycle_and_errors() {
    const std::string dir = temp_dir("server_session");
    const std::string cred_path = dir + "/online-credential";

    // Signed out is completely silent.
    {
        FakeTransport net;
        FixedLocalIpProvider ip("192.168.1.10");
        OnlineAccount account(&net, cred_path);
        account.load();
        ServerSession session(account, &ip);
        session.refresh_servers();
        session.start_hosting(4);
        session.pump(5.0);
        CHECK(!session.can_use() && session.get_mode() == ServerSession::Mode::Idle);
        CHECK(net.requests.empty());
    }

    CHECK(write_credential(cred_path, Credential{kService, "p_abc", "Pilot 4821", kRefresh}));
    FakeTransport net;
    FixedLocalIpProvider ip("192.168.1.10");
    OnlineAccount account(&net, cred_path);
    account.load();
    ServerSession session(account, &ip);
    session.set_default_service("pocketlab.1");
    session.set_default_port(6869);

    // Host startup: session refresh + POST /v1/servers.
    net.replies.push_back(HttpResponse{200, R"({"access_token":"tok1","expires_in":900})", ""});
    net.replies.push_back(HttpResponse{200,
        R"({"server_id":"s_1","service":"pocketlab.1","reach":"lan","lan_address":"192.168.1.10","port":6869,"expires_at":"2026-12-15T17:01:30Z","refresh_after":30})",
        ""});
    session.start_hosting(4);
    session.pump(0);
    account.wait();
    session.pump(0);
    CHECK(session.get_mode() == ServerSession::Mode::Hosting && session.is_registered());
    CHECK(session.get_registration().server_id == "s_1" && session.get_registration().reach == "lan");
    CHECK(net.requests.size() == 2);

    // Toggle WAN port -> PUT /v1/servers/s_1/wan-port.
    net.replies.push_back(HttpResponse{200,
        R"({"server_id":"s_1","service":"pocketlab.1","reach":"lan+wan","lan_address":"192.168.1.10","port":6869,"wan_address":"203.0.113.5","wan_port":6869,"expires_at":"2026-12-15T17:01:30Z","refresh_after":30})",
        ""});
    session.toggle_hosted_wan_port();
    session.pump(0);
    account.wait();
    session.pump(0);
    CHECK(session.get_registration().reach == "lan+wan" && session.get_registration().wan_port == 6869);

    // Heartbeat after 30s omits wan_port and preserves lan+wan; tests 401 refresh + retry once.
    net.replies.push_back(HttpResponse{401, "", ""});
    net.replies.push_back(HttpResponse{200, R"({"access_token":"tok2","expires_in":900})", ""});
    net.replies.push_back(HttpResponse{200,
        R"({"server_id":"s_1","service":"pocketlab.1","reach":"lan+wan","lan_address":"192.168.1.10","port":6869,"wan_address":"203.0.113.5","wan_port":6869,"expires_at":"2026-12-15T17:02:00Z","refresh_after":30})",
        ""});
    session.pump(30.0);
    account.wait();
    session.pump(0);
    CHECK(net.requests.size() == 6);
    CHECK(net.requests.back().body.find("wan_port") == std::string::npos);

    // Stop hosting -> DELETE /v1/servers/s_1 and refresh browse list.
    net.replies.push_back(HttpResponse{204, "", ""});
    net.replies.push_back(HttpResponse{200,
        R"({"service":"pocketlab.1","servers":[{"server_id":"s_2","display_name":"Remote Room","address":"198.51.100.5","port":6869,"reach":"wan","players":2,"max_players":4,"region":"na-east"}]})",
        ""});
    session.stop_hosting();
    session.pump(0);
    account.wait();
    session.pump(0);  // handles delete, starts search
    account.wait();
    session.pump(0);  // handles search
    CHECK(session.get_mode() == ServerSession::Mode::Idle && !session.is_registered());
    CHECK(session.get_listings().size() == 1 && session.get_listings()[0].server_id == "s_2");

    // Join and leave server.
    CHECK(session.join_server(0));
    CHECK(session.get_mode() == ServerSession::Mode::Joined && session.get_joined().address == "198.51.100.5");
    net.replies.push_back(HttpResponse{200, R"({"service":"pocketlab.1","servers":[]})", ""});
    session.leave_server();
    session.pump(0);
    account.wait();
    session.pump(0);
    CHECK(session.get_mode() == ServerSession::Mode::Idle && session.get_listings().empty());

    // Permanent rejection (409 server_limit) stops retrying and leaves clear message.
    net.replies.push_back(HttpResponse{409, R"({"error":{"code":"server_limit","message":"limit reached"}})", ""});
    session.start_hosting(4);
    session.pump(0);
    account.wait();
    session.pump(0);
    CHECK(session.get_mode() == ServerSession::Mode::Idle && session.get_status_message() == "server_limit");

    // Sign out clears session state.
    account.sign_out();
    session.pump(0);
    CHECK(!session.can_use() && session.get_listings().empty());
}

void test_tcp_connection_loopback() {
    auto factory = create_tcp_connection_factory();
    auto listener = factory->listen(0);
    CHECK(listener && listener->is_open() && listener->get_port() != 0);

    auto client = factory->connect("127.0.0.1", listener->get_port());
    CHECK(client && client->get_state() != Connection::State::Closed);

    std::unique_ptr<Connection> server;
    std::vector<std::string> server_in;
    std::vector<std::string> client_in;
    for (int i = 0; i < 200; ++i) {
        if (!server) server = listener->accept();
        client->poll(&client_in);
        if (server) server->poll(&server_in);
        if (client->is_connected() && server && server->is_connected()) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(client->is_connected() && server && server->is_connected());

    CHECK(client->send("ping", Delivery::Reliable));
    for (int i = 0; i < 200 && server_in.empty(); ++i) {
        client->poll(&client_in);
        server->poll(&server_in);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(server_in.size() == 1 && server_in[0] == "ping");

    CHECK(server->send("pong", Delivery::Unreliable));
    for (int i = 0; i < 200 && client_in.empty(); ++i) {
        server->poll(&server_in);
        client->poll(&client_in);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(client_in.size() == 1 && client_in[0] == "pong");

    server->close();
    for (int i = 0; i < 200 && client->get_state() != Connection::State::Closed; ++i) {
        client->poll(&client_in);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(client->get_state() == Connection::State::Closed);
}

// The request from RFC 6455, section 1.3, from a page at `origin`.
std::string browser_request(const std::string& origin, const std::string& host = "192.168.1.20:6869") {
    return "GET / HTTP/1.1\r\nHost: " + host + "\r\nUpgrade: websocket\r\nConnection: keep-alive, Upgrade\r\n" +
           (origin.empty() ? "" : "Origin: " + origin + "\r\n") +
           "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n";
}

// A frame as a browser sends it, masked.
std::string browser_frame(uint8_t head, const std::string& payload) {
    std::string out(1, static_cast<char>(head));
    if (payload.size() < 126) {
        out.push_back(static_cast<char>(0x80u | payload.size()));
    } else if (payload.size() <= 0xffff) {
        out.push_back(static_cast<char>(0x80u | 126u));
        out.push_back(static_cast<char>(payload.size() >> 8));
        out.push_back(static_cast<char>(payload.size() & 0xffu));
    } else {
        out.push_back(static_cast<char>(0xff));
        for (int i = 7; i >= 0; --i) out.push_back(static_cast<char>((uint64_t{payload.size()} >> (8 * i)) & 0xffu));
    }
    const char mask[4] = {0x12, '\x9a', 0x00, 0x7f};
    out.append(mask, 4);
    for (size_t i = 0; i < payload.size(); ++i) out.push_back(static_cast<char>(payload[i] ^ mask[i % 4]));
    return out;
}

void test_websocket_request() {
    using Status = WebSocketRequest::Status;
    const std::string bytes = browser_request("https://example.com") + "next";
    const WebSocketRequest request = read_websocket_request(bytes);
    CHECK(request.status == Status::Valid && bytes.substr(request.size) == "next");
    CHECK(request.origin == "https://example.com" && request.host == "192.168.1.20:6869");
    // The answer RFC 6455 gives for this key.
    CHECK(make_websocket_accept(request).find("Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n") !=
          std::string::npos);
    for (size_t n = 0; n < request.size; ++n) {
        CHECK(read_websocket_request(std::string_view(bytes).substr(0, n)).status == Status::Incomplete);
    }
    CHECK(read_websocket_request("GET / HTTP/1.1\r\nHost: x\r\n\r\n").status == Status::NotWebSocket);
    CHECK(read_websocket_request("GET / HTTP/1.1\r\nno colon\r\n\r\n").status == Status::NotWebSocket);
    CHECK(read_websocket_request("GET / HTTP/1.1\r\n" + std::string(9000, 'a')).status == Status::NotWebSocket);
}

void test_websocket_origins() {
    const auto allowed = [](const std::string& origin, const std::string& host = "192.168.1.20:6869") {
        return is_websocket_origin_allowed(read_websocket_request(browser_request(origin, host)),
                                           {"https://play.example.com"});
    };
    CHECK(allowed("https://play.example.com"));
    CHECK(allowed("http://localhost:8090") && allowed("http://127.0.0.1:8090"));
    CHECK(allowed("http://192.168.1.20:8090"));  // the room's own computer serves the page
    CHECK(!allowed("") && !allowed("null"));
    CHECK(!allowed("https://example.com") && !allowed("http://play.example.com"));
    CHECK(!allowed("https://play.example.com.evil.test") && !allowed("http://localhost.evil.test"));
    CHECK(!allowed("http://192.168.1.21:8090"));
    // A name that its owner has pointed at the room.
    CHECK(!allowed("http://evil.test:6869", "evil.test:6869"));
    CHECK(!allowed("http://1.2.3.4.evil.test", "1.2.3.4.evil.test") && !allowed("http://1.2.3", "1.2.3"));
}

void test_websocket_frames() {
    const std::string big(300, 'b');
    const std::string biggest(65536, 'c');
    const std::string stream = browser_frame(0x82, "one") + browser_frame(0x01, "tw") + browser_frame(0x89, "hi") +
                               browser_frame(0x80, "o") + browser_frame(0x82, "") + browser_frame(0x82, big) +
                               browser_frame(0x82, biggest);
    // However the network cuts the bytes up, the messages are the same.
    for (const size_t step : {size_t{1}, size_t{2}, size_t{7}, size_t{4096}, stream.size()}) {
        WebSocketReader reader(65536);
        std::string bytes, replies;
        std::vector<std::string> messages;
        for (size_t at = 0; at < stream.size(); at += step) {
            bytes += stream.substr(at, step);
            if (!reader.read(&bytes, &messages, &replies)) break;
        }
        CHECK(bytes.empty() && messages == (std::vector<std::string>{"one", "two", "", big, biggest}));
        CHECK(replies == std::string("\x8a\x02hi"));  // the ping's answer
    }

    const auto ends_with_code = [](std::string bytes, int code) {
        WebSocketReader reader(65536);
        std::string replies;
        std::vector<std::string> messages;
        return !reader.read(&bytes, &messages, &replies) && messages.empty() && bytes.empty() && replies.size() == 4 &&
               replies[0] == '\x88' && replies[1] == 2 &&
               ((static_cast<uint8_t>(replies[2]) << 8) | static_cast<uint8_t>(replies[3])) == code;
    };
    CHECK(ends_with_code(browser_frame(0x88, ""), 1000));
    CHECK(ends_with_code(std::string("\x82\x01x", 3), 1002));                                 // not masked
    CHECK(ends_with_code(browser_frame(0xc2, "x"), 1002));                                     // an unasked extension
    CHECK(ends_with_code(browser_frame(0x80, "x"), 1002));                                     // continues nothing
    CHECK(ends_with_code(browser_frame(0x09, "x"), 1002));                                     // a ping in parts
    CHECK(ends_with_code(browser_frame(0x83, "x"), 1002));                                     // an unknown kind
    CHECK(ends_with_code(browser_frame(0x01, "x") + browser_frame(0x81, "y"), 1002));          // starts another
    CHECK(ends_with_code(std::string("\x82\xff\xff\xff\xff\xff\xff\xff\xff\xff", 10), 1009));  // a size past any limit
    CHECK(ends_with_code(browser_frame(0x02, std::string(40000, 'x')) + browser_frame(0x80, std::string(40000, 'x')),
                         1009));

    std::string out;
    append_websocket_message(&out, "abc");
    CHECK(out == "\x82\x03" "abc");
    out.clear();
    append_websocket_message(&out, big);
    CHECK(out.size() == 304 && out.substr(0, 4) == std::string("\x82\x7e\x01\x2c", 4));
    out.clear();
    append_websocket_message(&out, biggest);
    CHECK(out.size() == 65546 && out.substr(0, 10) == std::string("\x82\x7f\0\0\0\0\0\x01\0\0", 10));
}

// Waits a little for the loopback network, then says whether `done`.
template <class Done>
bool settle(Done done) {
    for (int i = 0; i < 1000; ++i) {
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

void test_browser_and_native_share_a_port() {
    auto factory = create_tcp_connection_factory(nullptr, {"https://play.example.com"});
    auto listener = factory->listen(0);
    const auto accept_one = [&] {
        std::unique_ptr<Connection> out;
        CHECK(settle([&] { return (out = listener->accept()) != nullptr; }));
        return out;
    };

    // What the host sends before the native player speaks waits for it.
    auto native = factory->connect("127.0.0.1", listener->get_port());
    auto native_end = accept_one();
    std::vector<std::string> got;
    CHECK(native_end->send("early"));
    CHECK(native->send("hello"));
    CHECK(settle([&] {
        native->poll(nullptr);
        native_end->poll(&got);
        return !got.empty();
    }));
    CHECK(got == std::vector<std::string>{"hello"});
    got.clear();
    CHECK(settle([&] {
        native->poll(&got);
        return !got.empty();
    }));
    CHECK(got == std::vector<std::string>{"early"});

    // The native transport's length prefix can't imitate a browser, so the
    // browser's bytes come from a plain socket.
    RawSocket browser(listener->get_port());
    auto browser_end = accept_one();
    CHECK(browser_end->send("early"));
    browser.send(browser_request("https://play.example.com") + browser_frame(0x82, "hello"));
    got.clear();
    CHECK(settle([&] {
        browser_end->poll(&got);
        return !got.empty();
    }));
    CHECK(got == std::vector<std::string>{"hello"} && browser_end->is_connected());
    const std::string early = "\r\n\r\n\x82\x05" "early";
    CHECK(settle([&] { return browser.receive().ends_with(early); }));
    CHECK(browser.received().starts_with("HTTP/1.1 101 "));
    browser_end->close();
    CHECK(settle([&] { return browser.receive().ends_with(early + std::string("\x88\x02\x03\xe8", 4)); }));

    RawSocket stranger(listener->get_port());
    auto stranger_end = accept_one();
    stranger.send(browser_request("https://evil.test") + browser_frame(0x82, "hello"));
    got.clear();
    CHECK(settle([&] {
        stranger_end->poll(&got);
        return !stranger_end->is_connected();
    }));
    CHECK(got.empty());
    CHECK(settle([&] { return stranger.receive().starts_with("HTTP/1.1 403 "); }));
}

void test_guest_joins_by_address() {
    const std::string path = (test_root / "guest-host-credential").string();
    CHECK(write_credential(path, Credential{"https://service.test", "p_host", "Ann", "p_host.r_x"}));
    RoomHttp http;
    OnlineAccount host_account(&http, path);
    host_account.load();
    host_account.sync();
    OnlineAccount no_account(nullptr, "");
    FixedLocalIpProvider ip("192.168.1.10");
    RoomConnections connections;
    ServerSession host(host_account, &ip, &connections);
    ServerSession guest(no_account, nullptr, &connections);

    // Nobody hosts yet.
    CHECK(!guest.join_as_guest("guest-1", "Web Player", "192.168.1.10", 6869));
    CHECK(guest.is_guest() && !guest.is_in_room() && guest.get_status_message() == "could not connect to room");

    host.start_hosting(2);
    CHECK(guest.join_as_guest("guest-1", "Web Player", "192.168.1.10", 6869));
    for (int i = 0; i < 4; ++i) {
        guest.pump(0);
        host.pump(0);
    }
    CHECK(guest.is_room_connected() && guest.get_members().size() == 2);
    CHECK(host.get_members().size() == 2 && host.get_members()[1].player_id == "guest-1" &&
          host.get_members()[1].display_name == "Web Player");
    CHECK(!guest.can_use());

    host.stop_hosting();
    guest.pump(0);
    CHECK(guest.is_guest() && !guest.is_in_room() && guest.get_status_message() == "room closed");

    // An account plays as itself.
    CHECK(!host.join_as_guest("guest-2", "Ann", "192.168.1.10", 6869) && !host.is_guest());
    host_account.wait();
}

void test_virtual_connection_pair() {
    // 1. Bidirectional send/poll for both Reliable and Unreliable delivery.
    {
        auto pair = create_virtual_connection_pair();
        CHECK(pair.a->is_connected() && pair.b->is_connected());
        CHECK(pair.a->send("one", Delivery::Reliable));
        CHECK(pair.a->send("two", Delivery::Unreliable));
        CHECK(pair.b->send("back", Delivery::Reliable));

        std::vector<std::string> in_b;
        pair.b->poll(&in_b);
        CHECK(in_b.size() == 2 && in_b[0] == "one" && in_b[1] == "two");

        std::vector<std::string> in_a;
        pair.a->poll(&in_a);
        CHECK(in_a.size() == 1 && in_a[0] == "back");

        // Drain-before-close: closing a after sending lets b read final messages first.
        CHECK(pair.a->send("final", Delivery::Reliable));
        pair.a->close();
        CHECK(pair.a->get_state() == Connection::State::Closed);
        CHECK(!pair.a->send("after", Delivery::Reliable));
        CHECK(pair.b->get_state() == Connection::State::Connected);

        in_b.clear();
        pair.b->poll(&in_b);
        CHECK(in_b.size() == 1 && in_b[0] == "final");
        CHECK(pair.b->get_state() == Connection::State::Closed);
        CHECK(!pair.b->send("late", Delivery::Reliable));
    }

    // 2. Closing with empty incoming queue immediately shows Closed on peer.
    {
        auto pair = create_virtual_connection_pair();
        pair.a->close();
        CHECK(pair.b->get_state() == Connection::State::Closed);
    }
}

struct PendingVirtualLink {
    ConnectionPair pair;
    std::shared_ptr<bool> accepted = std::make_shared<bool>(false);
};

class PendingClientConnection final : public Connection {
public:
    PendingClientConnection(std::unique_ptr<Connection> inner, std::shared_ptr<bool> accepted)
        : inner_(std::move(inner)), accepted_(std::move(accepted)) {}

    State get_state() const override {
        if (!inner_) return State::Closed;
        const State inner_state = inner_->get_state();
        if (inner_state == State::Closed) return State::Closed;
        if (!*accepted_) return State::Connecting;
        return inner_state;
    }

    bool send(std::string_view message, Delivery delivery) override {
        if (!*accepted_ || !inner_) return false;
        return inner_->send(message, delivery);
    }

    void poll(std::vector<std::string>* incoming) override {
        if (!*accepted_ || !inner_) return;
        inner_->poll(incoming);
    }

    void close() override {
        if (inner_) inner_->close();
    }

private:
    std::unique_ptr<Connection> inner_;
    std::shared_ptr<bool> accepted_;
};

struct MemoryFactoryState {
    struct Slot {
        bool open = false;
        std::deque<PendingVirtualLink> pending;
    };
    std::map<uint16_t, Slot> listeners;
};

class MemoryListener final : public ConnectionListener {
public:
    MemoryListener(std::shared_ptr<MemoryFactoryState> state, uint16_t port, bool open)
        : state_(std::move(state)), port_(port), open_(open) {}

    ~MemoryListener() override { close(); }

    bool is_open() const override { return open_; }
    uint16_t get_port() const override { return port_; }

    std::unique_ptr<Connection> accept() override {
        if (!open_ || !state_) return nullptr;
        auto it = state_->listeners.find(port_);
        if (it == state_->listeners.end() || it->second.pending.empty()) return nullptr;
        PendingVirtualLink link = std::move(it->second.pending.front());
        it->second.pending.pop_front();
        *link.accepted = true;
        return std::move(link.pair.a);
    }

    void close() override {
        if (open_ && state_) {
            state_->listeners[port_].open = false;
        }
        open_ = false;
    }

private:
    std::shared_ptr<MemoryFactoryState> state_;
    uint16_t port_ = 0;
    bool open_ = false;
};

class MemoryConnectionFactory final : public ConnectionFactory {
public:
    std::unique_ptr<ConnectionListener> listen(uint16_t port) override {
        auto& slot = state_->listeners[port];
        if (slot.open) return std::make_unique<MemoryListener>(state_, port, false);
        slot.open = true;
        slot.pending.clear();
        return std::make_unique<MemoryListener>(state_, port, true);
    }

    std::unique_ptr<Connection> connect(std::string_view, uint16_t port) override {
        auto it = state_->listeners.find(port);
        if (it == state_->listeners.end() || !it->second.open) {
            auto dead = create_virtual_connection_pair();
            dead.a->close();
            return std::move(dead.b);
        }
        PendingVirtualLink link{create_virtual_connection_pair(), std::make_shared<bool>(false)};
        auto client_conn = std::make_unique<PendingClientConnection>(std::move(link.pair.b), link.accepted);
        it->second.pending.push_back(std::move(link));
        return client_conn;
    }

private:
    std::shared_ptr<MemoryFactoryState> state_ = std::make_shared<MemoryFactoryState>();
};

void test_room_membership_and_roster() {
    const std::string dir = temp_dir("room_roster");
    const std::string host_cred = dir + "/host-cred";
    const std::string c1_cred = dir + "/c1-cred";
    const std::string c2_cred = dir + "/c2-cred";
    CHECK(write_credential(host_cred, Credential{kService, "p_host", "Pilot Host", kRefresh}));
    CHECK(write_credential(c1_cred, Credential{kService, "p_c1", "Pilot One", kRefresh}));
    CHECK(write_credential(c2_cred, Credential{kService, "p_c2", "Pilot Two", kRefresh}));

    MemoryConnectionFactory conn_factory;
    FixedLocalIpProvider ip("192.168.1.10");

    FakeTransport host_net, c1_net, c2_net;
    OnlineAccount host_acc(&host_net, host_cred);
    OnlineAccount c1_acc(&c1_net, c1_cred);
    OnlineAccount c2_acc(&c2_net, c2_cred);
    host_acc.load();
    c1_acc.load();
    c2_acc.load();

    ServerSession host(host_acc, &ip, &conn_factory);
    ServerSession c1(c1_acc, &ip, &conn_factory);
    ServerSession c2(c2_acc, &ip, &conn_factory);

    // Host starts a 2-player room -> 1 member (host).
    host_net.replies.push_back(HttpResponse{200, R"({"access_token":"th","expires_in":900})", ""});
    host_net.replies.push_back(HttpResponse{200,
        R"({"server_id":"s_1","service":"pocketlab.1","reach":"lan","lan_address":"192.168.1.10","port":6869,"expires_at":"2026-12-15T17:01:30Z","refresh_after":30})",
        ""});
    host.start_hosting(2);
    host.pump(0);
    host_acc.wait();
    host.pump(0);
    CHECK(host.is_in_room() && host.get_members().size() == 1);
    CHECK(host.get_members()[0].player_id == "p_host" && host.get_members()[0].is_host);

    // Client 1 searches and joins -> host admits, broadcasts 2-member roster, marks players=2.
    c1_net.replies.push_back(HttpResponse{200, R"({"access_token":"t1","expires_in":900})", ""});
    c1_net.replies.push_back(HttpResponse{200,
        R"({"service":"pocketlab.1","servers":[{"server_id":"s_1","display_name":"Pilot Host Room","address":"192.168.1.10","port":6869,"reach":"lan","players":1,"max_players":2}]})",
        ""});
    c1.refresh_servers();
    c1.pump(0);
    c1_acc.wait();
    c1.pump(0);
    CHECK(c1.join_server(0));
    host.pump(0);  // accepts c1
    c1.pump(0);    // sends hello
    host.pump(0);  // admits c1, broadcasts roster
    c1.pump(0);    // receives roster
    CHECK(host.get_members().size() == 2 && host.get_host_config().players == 2);
    CHECK(c1.is_room_connected() && c1.get_members().size() == 2);
    CHECK(c1.get_members()[0].is_host && c1.get_members()[1].player_id == "p_c1");

    // Host dirty cooldown elapses -> re-registers with players=2.
    host_net.replies.push_back(HttpResponse{200,
        R"({"server_id":"s_1","service":"pocketlab.1","reach":"lan","lan_address":"192.168.1.10","port":6869,"expires_at":"2026-12-15T17:02:00Z","refresh_after":30})",
        ""});
    host.pump(3.1);
    host_acc.wait();
    host.pump(0);
    CHECK(host_net.requests.back().body.find("\"players\":2") != std::string::npos);

    // Client 2 tries to join full room -> rejected cleanly back to Idle.
    c2_net.replies.push_back(HttpResponse{200, R"({"access_token":"t2","expires_in":900})", ""});
    c2_net.replies.push_back(HttpResponse{200,
        R"({"service":"pocketlab.1","servers":[{"server_id":"s_1","display_name":"Pilot Host Room","address":"192.168.1.10","port":6869,"reach":"lan","players":2,"max_players":2}]})",
        ""});
    c2.refresh_servers();
    c2.pump(0);
    c2_acc.wait();
    c2.pump(0);
    CHECK(c2.join_server(0));
    host.pump(0);  // accepts c2
    c2.pump(0);    // sends hello
    host.pump(0);  // rejects room full
    c2.pump(0);    // receives reject
    CHECK(!c2.is_in_room() && c2.get_mode() == ServerSession::Mode::Idle);
    CHECK(c2.get_status_message() == "room is full");

    // Client 1 leaves -> host drops back to 1 member.
    c1_net.replies.push_back(HttpResponse{200, R"({"service":"pocketlab.1","servers":[]})", ""});
    c1.leave_server();
    host.pump(0);
    CHECK(host.get_members().size() == 1 && host.get_host_config().players == 1);

    // Client 2 now fits and joins; host closing room returns Client 2 to Idle with "room closed".
    c2_acc.wait();
    c2.pump(0);
    c2_net.replies.push_back(HttpResponse{200,
        R"({"service":"pocketlab.1","servers":[{"server_id":"s_1","display_name":"Pilot Host Room","address":"192.168.1.10","port":6869,"reach":"lan","players":1,"max_players":2}]})",
        ""});
    c2.refresh_servers();
    c2.pump(0);
    c2_acc.wait();
    c2.pump(0);
    CHECK(c2.join_server(0));
    host.pump(0);
    c2.pump(0);
    host.pump(0);
    c2.pump(0);
    CHECK(c2.is_room_connected() && c2.get_members().size() == 2);

    host_net.replies.push_back(HttpResponse{204, "", ""});
    c2_net.replies.push_back(HttpResponse{200, R"({"service":"pocketlab.1","servers":[]})", ""});
    host.stop_hosting();
    c2.pump(0);
    CHECK(!c2.is_in_room() && c2.get_status_message() == "room closed");

    c1_acc.wait();
    c2_acc.wait();
    host_acc.wait();
}

void test_room_scene_sync() {
    const std::string dir = temp_dir("room_scene_sync");
    const std::string host_cred = dir + "/host-cred";
    const std::string c1_cred = dir + "/c1-cred";
    const std::string c2_cred = dir + "/c2-cred";
    CHECK(write_credential(host_cred, Credential{kService, "p_host", "Host Pilot", kRefresh}));
    CHECK(write_credential(c1_cred, Credential{kService, "p_c1", "Wing One", kRefresh}));
    CHECK(write_credential(c2_cred, Credential{kService, "p_c2", "Wing Two", kRefresh}));

    MemoryConnectionFactory conn_factory;
    FixedLocalIpProvider ip("192.168.1.10");

    FakeTransport host_net, c1_net, c2_net;
    OnlineAccount host_acc(&host_net, host_cred);
    OnlineAccount c1_acc(&c1_net, c1_cred);
    OnlineAccount c2_acc(&c2_net, c2_cred);
    host_acc.load();
    c1_acc.load();
    c2_acc.load();

    ServerSession host(host_acc, &ip, &conn_factory);
    ServerSession c1(c1_acc, &ip, &conn_factory);
    ServerSession c2(c2_acc, &ip, &conn_factory);

    // Host starts a 4-player room.
    host_net.replies.push_back(HttpResponse{200, R"({"access_token":"th","expires_in":900})", ""});
    host_net.replies.push_back(HttpResponse{200,
        R"({"server_id":"s_1","service":"pocketlab.1","reach":"lan","lan_address":"192.168.1.10","port":6869,"expires_at":"2026-12-15T17:01:30Z","refresh_after":30})",
        ""});
    host.start_hosting(4);
    host.pump(0);
    host_acc.wait();
    host.pump(0);

    // Solo stays solo: entering a game with 1 member does not set active_room_scene.
    host.set_host_scene("res://scenes/townsweep.scene");
    CHECK(host.get_active_room_scene().empty());
    host.set_host_scene("res://scenes/menu.scene");

    // Client 1 joins -> 2 members.
    c1_net.replies.push_back(HttpResponse{200, R"({"access_token":"t1","expires_in":900})", ""});
    c1_net.replies.push_back(HttpResponse{200,
        R"({"service":"pocketlab.1","servers":[{"server_id":"s_1","display_name":"Host Pilot Room","address":"192.168.1.10","port":6869,"reach":"lan","players":1,"max_players":4}]})",
        ""});
    c1.refresh_servers();
    c1.pump(0);
    c1_acc.wait();
    c1.pump(0);
    CHECK(c1.join_server(0));
    host.pump(0);
    c1.pump(0);
    host.pump(0);
    c1.pump(0);
    CHECK(c1.get_members().size() == 2 && c1.take_pending_scene_change().empty());

    // Host enters Town Sweep -> Client 1 is pulled in.
    host.set_host_scene("res://scenes/townsweep.scene");
    CHECK(host.get_active_room_scene() == "res://scenes/townsweep.scene");
    c1.pump(0);
    CHECK(c1.get_active_room_scene() == "res://scenes/townsweep.scene");
    CHECK(c1.take_pending_scene_change() == "res://scenes/townsweep.scene");

    // Client 2 joins mid-match -> sees active scene in roster, not pulled mid-match.
    c2_net.replies.push_back(HttpResponse{200, R"({"access_token":"t2","expires_in":900})", ""});
    c2_net.replies.push_back(HttpResponse{200,
        R"({"service":"pocketlab.1","servers":[{"server_id":"s_1","display_name":"Host Pilot Room","address":"192.168.1.10","port":6869,"reach":"lan","players":2,"max_players":4}]})",
        ""});
    c2.refresh_servers();
    c2.pump(0);
    c2_acc.wait();
    c2.pump(0);
    CHECK(c2.join_server(0));
    host.pump(0);
    c2.pump(0);
    host.pump(0);
    c2.pump(0);
    c1.pump(0);
    CHECK(c2.get_active_room_scene() == "res://scenes/townsweep.scene");
    CHECK(c2.take_pending_scene_change().empty());

    // Host returns to menu -> Client 1 (pulled) returns to room.scene; Client 2 stays put.
    host.set_host_scene("res://scenes/menu.scene");
    CHECK(host.get_active_room_scene().empty());
    c1.pump(0);
    c2.pump(0);
    CHECK(c1.get_active_room_scene().empty() && c2.get_active_room_scene().empty());
    CHECK(c1.take_pending_scene_change() == "res://scenes/room.scene");
    CHECK(c2.take_pending_scene_change().empty());

    // Reject unsafe scene paths over the wire if host sends malformed scenes.
    host.set_host_scene("../escape.scene");
    host.set_host_scene("C:/evil.scene");
    host.set_host_scene("res://scenes/foo.txt");
    CHECK(host.get_active_room_scene().empty());

    // Host launches again -> both C1 and C2 get pulled in; Host stops hosting -> both sent to servers.scene.
    host.set_host_scene("res://scenes/townsweep.scene");
    c1.pump(0);
    c2.pump(0);
    CHECK(c1.take_pending_scene_change() == "res://scenes/townsweep.scene");
    CHECK(c2.take_pending_scene_change() == "res://scenes/townsweep.scene");

    // Joining match explicitly from a connected room member notifies host.
    CHECK(c2.request_join_match());
    CHECK(c2.take_pending_scene_change() == "res://scenes/townsweep.scene");
    host.pump(0);
    const auto join_reqs = host.take_join_match_requests();
    CHECK(join_reqs.size() == 1 && join_reqs[0] == "p_c2");
    CHECK(host.take_join_match_requests().empty());

    host_net.replies.push_back(HttpResponse{204, "", ""});
    c1_net.replies.push_back(HttpResponse{200, R"({"service":"pocketlab.1","servers":[]})", ""});
    c2_net.replies.push_back(HttpResponse{200, R"({"service":"pocketlab.1","servers":[]})", ""});
    host.stop_hosting();
    c1.pump(0);
    c2.pump(0);
    CHECK(c1.take_pending_scene_change() == "res://scenes/servers.scene");
    CHECK(c2.take_pending_scene_change() == "res://scenes/servers.scene");

    c1_acc.wait();
    c2_acc.wait();
    host_acc.wait();
}

void test_room_game_channel_multiplexing() {
    const std::string dir = temp_dir("room_game_channel");
    const std::string host_cred = dir + "/host-cred";
    const std::string c1_cred = dir + "/c1-cred";
    CHECK(write_credential(host_cred, Credential{kService, "p_host", "Host Pilot", kRefresh}));
    CHECK(write_credential(c1_cred, Credential{kService, "p_c1", "Wing One", kRefresh}));

    MemoryConnectionFactory conn_factory;
    FixedLocalIpProvider ip("192.168.1.10");

    FakeTransport host_net, c1_net;
    OnlineAccount host_acc(&host_net, host_cred);
    OnlineAccount c1_acc(&c1_net, c1_cred);
    host_acc.load();
    c1_acc.load();

    ServerSession host(host_acc, &ip, &conn_factory);
    ServerSession c1(c1_acc, &ip, &conn_factory);

    host_net.replies.push_back(HttpResponse{200, R"({"access_token":"th","expires_in":900})", ""});
    host_net.replies.push_back(HttpResponse{200,
        R"({"server_id":"s_1","service":"pocketlab.1","reach":"lan","lan_address":"192.168.1.10","port":6869,"expires_at":"2026-12-16T18:00:00Z","refresh_after":30})",
        ""});
    host.start_hosting(4);
    host.pump(0);
    host_acc.wait();
    host.pump(0);

    c1_net.replies.push_back(HttpResponse{200, R"({"access_token":"t1","expires_in":900})", ""});
    c1_net.replies.push_back(HttpResponse{200,
        R"({"service":"pocketlab.1","servers":[{"server_id":"s_1","display_name":"Host Pilot Room","address":"192.168.1.10","port":6869,"reach":"lan","players":1,"max_players":4}]})",
        ""});
    c1.refresh_servers();
    c1.pump(0);
    c1_acc.wait();
    c1.pump(0);
    CHECK(c1.join_server(0));
    host.pump(0);
    c1.pump(0);
    host.pump(0);
    c1.pump(0);
    CHECK(c1.is_room_connected());

    // Host opens peer game channel and sends binary data BEFORE client opens its channel.
    auto host_game = host.open_peer_game_connection("p_c1");
    CHECK(host_game != nullptr && host_game->is_connected());
    const std::string binary_hello("\x00\x01\xFF{\"raw\":true}\x00", 16);
    CHECK(host_game->send(binary_hello, Delivery::Reliable));

    // Client pumps room first: game frame is buffered without breaking JSON parsing.
    c1.pump(0);
    CHECK(c1.is_room_connected());
    auto c1_game = c1.open_host_game_connection();
    CHECK(c1_game != nullptr && c1_game->is_connected());

    std::vector<std::string> rx;
    c1_game->poll(&rx);
    CHECK(rx.size() == 1 && rx[0] == binary_hello);

    // Bidirectional binary frame back to host.
    const std::string binary_reply("\x02\x00\xFE\x7F", 4);
    CHECK(c1_game->send(binary_reply, Delivery::Unreliable));
    host.pump(0);
    rx.clear();
    host_game->poll(&rx);
    CHECK(rx.size() == 1 && rx[0] == binary_reply);

    // Closing the game channel leaves the room connection open (Connected != Joined).
    c1_game->close();
    CHECK(c1_game->get_state() == Connection::State::Closed);
    host.pump(0);
    c1.pump(0);
    CHECK(c1.is_room_connected() && host.get_members().size() == 2);
    // The host hears that its end closed, and doesn't reopen it unasked.
    CHECK(host_game->get_state() == Connection::State::Closed);
    CHECK(host.open_peer_game_connection("p_c1") == nullptr);

    // A new match pulls the client in again and gets a new channel.
    host.set_host_scene("res://scenes/townsweep.scene");
    host_game = host.open_peer_game_connection("p_c1");
    CHECK(host_game && host_game->is_connected());
    c1.pump(0);
    auto town_game = c1.open_host_game_connection();
    host.pump(0);
    CHECK(host.take_join_match_requests().empty());  // the host invited it

    // Leaving that match late must not close the channel of the next one.
    host.set_host_scene("res://scenes/menu.scene");
    host.set_host_scene("res://scenes/townsweep.scene");
    host_game = host.open_peer_game_connection("p_c1");
    town_game->close();
    host.pump(0);
    CHECK(host_game && host_game->is_connected());
    c1.pump(0);

    // Stopping the room closes open game channels on host/client.
    auto c1_game2 = c1.open_host_game_connection();
    CHECK(c1_game2 && c1_game2->is_connected());
    host_net.replies.push_back(HttpResponse{204, "", ""});
    c1_net.replies.push_back(HttpResponse{200, R"({"service":"pocketlab.1","servers":[]})", ""});
    host.stop_hosting();
    CHECK(host_game->get_state() == Connection::State::Closed);
    c1.pump(0);
    CHECK(c1_game2->get_state() == Connection::State::Closed);

    c1_acc.wait();
    host_acc.wait();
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
    test_jobs_on_the_main_thread();
    test_sign_in_keeps_another_windows_guest();
    test_failures_are_messages();
    test_handheld_reads_copied_credential();
    test_report_and_refresh();
    test_offline_result_retries_on_its_own_account();
    test_local_ip_target_and_server_client();
    test_server_session_lifecycle_and_errors();
    test_tcp_connection_loopback();
    test_websocket_request();
    test_websocket_origins();
    test_websocket_frames();
    test_browser_and_native_share_a_port();
    test_guest_joins_by_address();
    test_virtual_connection_pair();
    test_room_membership_and_roster();
    test_room_scene_sync();
    test_room_game_channel_multiplexing();
    if (g_failures == 0) std::printf("online_tests: all passed\n");
    return g_failures == 0 ? 0 : 1;
}
