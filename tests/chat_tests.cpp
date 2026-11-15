#include <cstdio>
#include <stdexcept>
#include "../src/chat.hpp"
#include "../src/guard.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

struct Throwing : ChatProvider { ChatResult reply(const std::string&) override { throw std::runtime_error("x"); } };

static Request req(const std::string& host, const std::string& origin, const std::string& auth) {
    Request r; r.method = "POST"; r.path = "/api/chat";
    r.headers["host"] = host;
    if (!origin.empty()) r.headers["origin"] = origin;
    if (!auth.empty()) r.headers["authorization"] = auth;
    return r;
}

int main() {
    // CHAT-04: 정상 응답(공급자 주입)
    MockProvider ok(false);
    auto r = handleChat(ok, "안녕, 오늘 뭐 해?");
    CHECK(r.ok);
    CHECK(r.text == "(모의 응답) \"안녕, 오늘 뭐 해?\"을 받았어.");
    // CHAT-04: 모의 실패
    MockProvider bad(true);
    r = handleChat(bad, "안녕");
    CHECK(!r.ok && !r.text.empty());
    // 입력 검증과 공급자 예외
    CHECK(!handleChat(ok, "").ok);
    CHECK(!handleChat(ok, std::string(kMaxInputBytes + 1, 'a')).ok);
    Throwing t;
    CHECK(!handleChat(t, "안녕").ok);

    // CHAT-05: 토큰·Origin·Host 검사
    const std::string a = "127.0.0.1:8765", o = "http://" + a, bearer = "Bearer tok123";
    CHECK(apiAllowed(req(a, o, bearer), a, "tok123"));
    CHECK(!apiAllowed(req(a, o, ""), a, "tok123"));                        // 토큰 없음
    CHECK(!apiAllowed(req(a, o, "Bearer wrong"), a, "tok123"));            // 틀린 토큰
    CHECK(!apiAllowed(req(a, "http://evil.example", bearer), a, "tok123")); // 다른 Origin
    CHECK(!apiAllowed(req(a, "", bearer), a, "tok123"));                   // Origin 없음
    CHECK(!apiAllowed(req("evil.example:8765", o, bearer), a, "tok123"));  // 다른 Host
    auto cross = req(a, o, bearer); cross.headers["sec-fetch-site"] = "cross-site";
    CHECK(!apiAllowed(cross, a, "tok123"));

    std::printf(failures ? "FAILED %d\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
