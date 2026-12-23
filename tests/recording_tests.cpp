// Session recording of outside answers: a host and a client meet in a room
// over real loopback sockets with scripted service replies, recorded; then
// the same calls play back with no sockets, no service and no credential
// files, and must see exactly what the live run saw.

#include "raw_socket.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "engine/online/credential.h"
#include "engine/online/game_services.h"
#include "engine/online/http.h"
#include "engine/online/online_account.h"
#include "engine/online/server_session.h"
#include "engine/recording.h"
#include "engine/save_data.h"
#include "platform/net/tcp_connection.h"

using namespace pocket;

namespace {

int g_failures = 0;
std::filesystem::path test_root;

#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                               \
        }                                                               \
    } while (0)

class MemoryRecording : public Recording {
public:
    explicit MemoryRecording(Mode mode, std::string bytes = {}) : mode_(mode), bytes_(std::move(bytes)) {}
    Mode get_mode() const override { return mode_; }
    bool exchange(void* data, size_t size) override {
        if (error_) return false;
        if (mode_ == Mode::Record) {
            bytes_.append(static_cast<const char*>(data), size);
            return true;
        }
        if (bytes_.size() - read_ < size) return fail("ran past the end of the recording");
        std::memcpy(data, bytes_.data() + read_, size);
        read_ += size;
        return true;
    }
    bool fail(const char* error) override {
        if (!error_) error_ = error;
        return false;
    }
    const std::string& bytes() const { return bytes_; }
    bool consumed() const { return read_ == bytes_.size(); }
    const char* error() const { return error_; }

private:
    Mode mode_;
    std::string bytes_;
    size_t read_ = 0;
    const char* error_ = nullptr;
};

class FakeTransport : public HttpTransport {
public:
    std::deque<HttpResponse> replies;
    HttpResponse send(const HttpRequest& /*request*/) override {
        if (replies.empty()) return HttpResponse{0, "", "no reply scripted"};
        HttpResponse reply = replies.front();
        replies.pop_front();
        return reply;
    }
};

const char* kService = "https://service.test";
const char* kHostRefresh = "p_host.r_secret-host-refresh";
const char* kClientRefresh = "p_c1.r_secret-client-refresh";
const char* kHostAccess = "secret-host-access-token";
const char* kClientAccess = "secret-client-access-token";

uint16_t free_port() {
    auto factory = create_tcp_connection_factory();
    auto probe = factory->listen(0);
    return probe->is_open() ? probe->get_port() : 0;
}

// One run of the scenario. Live runs talk to loopback and the fake service;
// playback runs get null transports and no credential files.
std::vector<std::string> run_room(RecordingSlot& slot, bool live, uint16_t port) {
    const std::string dir = (test_root / "room").string();
    std::vector<std::string> log;
    FakeTransport host_net, client_net;
    if (live) {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir, ec);
        CHECK(write_credential(dir + "/host", Credential{kService, "p_host", "Pilot Host", kHostRefresh}));
        CHECK(write_credential(dir + "/c1", Credential{kService, "p_c1", "Pilot One", kClientRefresh}));
        const std::string at = std::to_string(port);
        host_net.replies.push_back(HttpResponse{200, std::string("{\"access_token\":\"") + kHostAccess + "\"}", ""});
        host_net.replies.push_back(HttpResponse{200,
            R"({"server_id":"s_1","service":"pocketlab.1","reach":"lan","lan_address":"127.0.0.1","port":)" + at +
                R"(,"expires_at":"2026-12-15T17:01:30Z","refresh_after":30})",
            ""});
        client_net.replies.push_back(
            HttpResponse{200, std::string("{\"access_token\":\"") + kClientAccess + "\"}", ""});
        client_net.replies.push_back(HttpResponse{200,
            R"({"service":"pocketlab.1","servers":[{"server_id":"s_1","display_name":"Pilot Host Room","address":"127.0.0.1","port":)" +
                at + R"(,"reach":"lan","players":1,"max_players":2}]})",
            ""});
        host_net.replies.push_back(HttpResponse{204, "", ""});
    }
    FixedLocalIpProvider fixed("127.0.0.1");
    RecordedLocalIp ip(live ? &fixed : nullptr, &slot);
    auto connections = create_tcp_connection_factory(&slot);
    OnlineAccount host_acc(live ? &host_net : nullptr, live ? dir + "/host" : "", &slot);
    OnlineAccount client_acc(live ? &client_net : nullptr, live ? dir + "/c1" : "", &slot);
    host_acc.load();
    client_acc.load();
    host_acc.sync();
    client_acc.sync();
    ServerSession host(host_acc, &ip, connections.get());
    ServerSession client(client_acc, &ip, connections.get());
    host.set_default_service("pocketlab.1");
    client.set_default_service("pocketlab.1");
    host.set_default_port(port);
    auto note = [&](const char* step) {
        log.push_back(std::string(step) + " host=" + std::to_string(host.get_members().size()) +
                      " client=" + std::to_string(client.get_members().size()) + " connected=" +
                      std::to_string(client.is_room_connected()) + " status=" + client.get_status_message() +
                      " name=" + client_acc.get_display_name());
    };
    auto settle = [&](auto done) {
        for (int i = 0; i < 2000 && !done(); ++i) {
            host.pump(0);
            client.pump(0);
            if (live) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    };

    host.start_hosting(2);
    host.pump(0);
    host_acc.wait();
    host.pump(0);
    note("hosting");
    client.refresh_servers();
    client.pump(0);
    client_acc.wait();
    client.pump(0);
    log.push_back("listings=" + std::to_string(client.get_listings().size()));
    CHECK(client.join_server(0));
    settle([&] { return client.is_room_connected() && client.get_members().size() == 2; });
    note("joined");
    client.leave_server();
    settle([&] { return host.get_members().size() == 1; });
    note("left");
    host.stop_hosting();
    host.pump(0);
    host_acc.wait();
    host.pump(0);
    note("closed");
    return log;
}

void test_room_plays_back_offline() {
    const uint16_t port = free_port();
    CHECK(port != 0);

    MemoryRecording recorded(Recording::Mode::Record);
    RecordingSlot live_slot;
    live_slot.begin(&recorded);
    const auto live = run_room(live_slot, true, port);
    live_slot.end();
    CHECK(!recorded.error());
    CHECK(live.size() == 5);
    CHECK(live.size() == 5 && live[2].find("host=2 client=2 connected=1") != std::string::npos);
    CHECK(live.size() == 5 && live[3].find("host=1") != std::string::npos);

    // No refresh or access token reaches the recording.
    for (const char* secret : {kHostRefresh, kClientRefresh, kHostAccess, kClientAccess}) {
        CHECK(recorded.bytes().find(secret) == std::string::npos);
    }

    MemoryRecording replay(Recording::Mode::Replay, recorded.bytes());
    RecordingSlot replay_slot;
    replay_slot.begin(&replay);
    const auto played = run_room(replay_slot, false, port);
    replay_slot.end();
    if (replay.error()) std::printf("playback: %s\n", replay.error());
    CHECK(!replay.error() && replay.consumed());
    CHECK(played == live);
    for (size_t i = 0; i < live.size() && i < played.size(); ++i) {
        if (live[i] != played[i]) std::printf("live:   %s\nplayed: %s\n", live[i].c_str(), played[i].c_str());
    }
}

// A browser player plays back too, though playback isn't told which web
// pages the live run let in.
void test_browser_plays_back() {
    const std::string request =
        "GET / HTTP/1.1\r\nHost: 127.0.0.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
        "Origin: https://play.example.com\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
        "Sec-WebSocket-Version: 13\r\n\r\n";
    const std::string masked_hi("\x82\x82\0\0\0\0hi", 8);
    const auto run = [&](RecordingSlot& slot, uint16_t port, bool live) {
        auto connections =
            create_tcp_connection_factory(&slot, live ? std::vector<std::string>{"https://play.example.com"}
                                                      : std::vector<std::string>{});
        auto listener = connections->listen(port);
        std::unique_ptr<RawSocket> browser;
        if (live) {
            browser = std::make_unique<RawSocket>(port);
            browser->send(request + masked_hi);
        }
        std::unique_ptr<Connection> end;
        std::vector<std::string> got;
        for (int i = 0; i < 2000 && got.empty(); ++i) {
            if (!end) end = listener->accept();
            if (end) end->poll(&got);
            if (live) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        if (end) end->send("welcome");
        return got;
    };
    const uint16_t port = free_port();
    MemoryRecording recorded(Recording::Mode::Record);
    RecordingSlot slot;
    slot.begin(&recorded);
    CHECK(run(slot, port, true) == std::vector<std::string>{"hi"});
    slot.end();

    MemoryRecording replay(Recording::Mode::Replay, recorded.bytes());
    RecordingSlot replay_slot;
    replay_slot.begin(&replay);
    CHECK(run(replay_slot, port, false) == std::vector<std::string>{"hi"});
    CHECK(!replay.error() && replay.consumed());
    replay_slot.end();
}

// Playback that sends something else than the live run fails at that send.
void test_divergent_send_fails() {
    const uint16_t port = free_port();
    MemoryRecording recorded(Recording::Mode::Record);
    RecordingSlot slot;
    slot.begin(&recorded);
    auto connections = create_tcp_connection_factory(&slot);
    auto listener = connections->listen(port);
    auto out = connections->connect("127.0.0.1", port);
    std::unique_ptr<Connection> in;
    std::vector<std::string> got;
    for (int i = 0; i < 2000 && got.empty(); ++i) {
        if (!in) in = listener->accept();
        out->poll(nullptr);
        if (in) in->poll(&got);
        if (i == 0) out->send("hello", Delivery::Reliable);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    slot.end();
    CHECK(got.size() == 1 && got[0] == "hello");

    MemoryRecording replay(Recording::Mode::Replay, recorded.bytes());
    RecordingSlot replay_slot;
    replay_slot.begin(&replay);
    auto replayed = create_tcp_connection_factory(&replay_slot);
    auto listener2 = replayed->listen(port);
    auto out2 = replayed->connect("127.0.0.1", port);
    std::unique_ptr<Connection> in2;
    std::vector<std::string> got2;
    for (int i = 0; i < 2000 && got2.empty() && !replay.error(); ++i) {
        if (!in2) in2 = listener2->accept();
        out2->poll(nullptr);
        if (in2) in2->poll(&got2);
        if (i == 0) out2->send("jello", Delivery::Reliable);
    }
    replay_slot.end();
    CHECK(replay.error() && std::string(replay.error()) == "socket send differs from the recording");
}

// Saves answer from the recording in playback; the files are never read.
void test_saves_play_back() {
    const auto dir = test_root / "saves";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    FileSaveData files(dir.string());
    MemoryRecording recorded(Recording::Mode::Record);
    RecordingSlot slot;
    slot.begin(&recorded);
    RecordedSaveData saves(&files, &slot);
    CHECK(saves.write_text("best", "42"));
    const std::string read = saves.read_text("best", 100);
    const std::string date = saves.get_local_date();
    slot.end();
    CHECK(read == "42" && !date.empty());

    MemoryRecording replay(Recording::Mode::Replay, recorded.bytes());
    RecordingSlot replay_slot;
    replay_slot.begin(&replay);
    RecordedSaveData played(nullptr, &replay_slot);
    CHECK(played.write_text("best", "something else"));
    CHECK(played.read_text("best", 100) == "42");
    CHECK(played.get_local_date() == date);
    CHECK(!replay.error() && replay.consumed());
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    test_root = argv[1];
    test_room_plays_back_offline();
    test_browser_plays_back();
    test_divergent_send_fails();
    test_saves_play_back();
    if (g_failures) {
        std::printf("%d recording check(s) failed\n", g_failures);
        return 1;
    }
    std::printf("recording tests passed\n");
    return 0;
}
