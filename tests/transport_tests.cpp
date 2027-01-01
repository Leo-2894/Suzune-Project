// WinHTTP 전송 계층 검사(PRV-03). 이 PC의 로컬 서버(127.0.0.1)만 쓴다. Ollama 나 외부 서버를 부르지 않는다.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "../src/serve.hpp"
#include "../src/winhttp.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

// 연결을 받아 요청을 읽은 뒤 mode 에 따라 응답한다: 0 응답 없이 붙잡아 둔다(수신 대기), 1 402 응답, 2 바로 끊는다.
struct LocalServer {
    SOCKET l = INVALID_SOCKET; unsigned short port = 0; std::atomic<int> mode{0}, hits{0}; std::atomic<bool> stop{false}; std::mutex lm; std::string last, location; std::thread th; std::vector<std::thread> workers;
    LocalServer() {
        WSADATA w{}; WSAStartup(MAKEWORD(2, 2), &w);
        l = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); a.sin_port = 0;
        bind(l, reinterpret_cast<sockaddr*>(&a), sizeof a); listen(l, 4);
        int n = sizeof a; getsockname(l, reinterpret_cast<sockaddr*>(&a), &n); port = ntohs(a.sin_port);
        th = std::thread([this] {
            while (!stop) {
                fd_set fds; FD_ZERO(&fds); FD_SET(l, &fds); timeval tv{0, 100000};
                if (select(0, &fds, nullptr, nullptr, &tv) <= 0) continue;
                SOCKET c = accept(l, nullptr, nullptr); if (c == INVALID_SOCKET) continue;
                const int m = mode.load(); ++hits;
                workers.emplace_back([this, c, m] { handle(c, m); });
            }
        });
    }
    // 요청을 끝까지 읽은 뒤(헤더 + Content-Length 만큼의 본문) m 에 따라 응답한다. 먼저 끊으면 클라이언트가 재전송을 시도해 시간이 달라진다.
    void handle(SOCKET c, int m) {
        char buf[4096]; DWORD to = 1000; setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char*>(&to), sizeof to);
        std::string req; for (int i = 0; i < 20; ++i) {
            int g = recv(c, buf, sizeof buf, 0); if (g <= 0) break; req.append(buf, static_cast<size_t>(g));
            size_t he = req.find("\r\n\r\n"); if (he != std::string::npos && req.size() >= he + 4 + 2) break;  // 본문 2바이트("{}")
        }
        { std::lock_guard<std::mutex> lk(lm); last = req; }
        if (m == 3) { const char r[] = "HTTP/1.1 429 Too Many Requests\r\nRetry-After: 42\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"; send(c, r, sizeof r - 1, 0); }
        else if (m == 4) { const std::string r = "HTTP/1.1 302 Found\r\nLocation: " + location + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"; send(c, r.data(), static_cast<int>(r.size()), 0); }
        else if (m == 1) {const char r[] = "HTTP/1.1 402 Payment Required\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{}"; send(c, r, sizeof r - 1, 0); }
        else if (m == 0) { while (!stop) Sleep(50); }  // 응답하지 않고 붙잡아 둔다
        closesocket(c);
    }
    ~LocalServer() { stop = true; th.join(); for (auto& w : workers) w.join(); closesocket(l); WSACleanup(); }
};

// 일부러 예외를 낸 요청 뒤에도 서버가 다음 요청에 답한다(#175). 앱의 연결 스레드와 같은 serveOne 을 진짜 소켓으로 부른다
static void brokenRequests() {
    WSADATA w{}; WSAStartup(MAKEWORD(2, 2), &w); const SOCKET l = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); bind(l, reinterpret_cast<sockaddr*>(&a), sizeof a); listen(l, 8); int n = sizeof a; getsockname(l, reinterpret_cast<sockaddr*>(&a), &n);
    std::atomic<int> after{0};
    const auto ask = [&](const std::string& kind) {
        const SOCKET c = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); connect(c, reinterpret_cast<sockaddr*>(&a), sizeof a); send(c, kind.data(), static_cast<int>(kind.size()), 0);
        const SOCKET s = accept(l, nullptr, nullptr);
        std::thread([&, s] { serveOne(s, [&] { char b[32]; const int g = recv(s, b, sizeof b, 0); const std::string k(b, g > 0 ? g : 0);
                if (k == "std") throw std::runtime_error("x"); if (k == "int") throw 7;
                sendAll(s, "답"); if (k == "late") throw std::runtime_error("x"); return k == "quit" || k == "quit-bad"; },
            [&] { sendAll(s, "오류"); }, [&] { ++after; if (kind == "quit-bad") throw std::runtime_error("x"); }); }).join();
        std::string got; char b[64]; for (int g; (g = recv(c, b, sizeof b, 0)) > 0;) got.append(b, static_cast<size_t>(g)); closesocket(c); return got;
    };
    for (const auto& [kind, want] : std::vector<std::pair<std::string, std::string>>{{"ok", "답"}, {"std", "오류"}, {"ok", "답"}, {"int", "오류"}, {"ok", "답"}, {"late", "답"}, {"quit", "답"}, {"quit-bad", "답"}, {"ok", "답"}}) {
        const std::string got = ask(kind); if (got != want) std::printf("  %s: %s\n", kind.c_str(), got.c_str()); CHECK(got == want);  // 답은 한 번만 온다
    }
    CHECK(after == 2); closesocket(l); WSACleanup();
}

int main() {
    brokenRequests();
    LocalServer srv;
    using clock = std::chrono::steady_clock;
    auto ms = [](clock::time_point a, clock::time_point b) { return std::chrono::duration_cast<std::chrono::milliseconds>(b - a).count(); };
    WinHttpTransport::Target t; t.host = L"127.0.0.1"; t.port = srv.port; t.path = L"/api/chat"; t.secure = false;

    // 응답이 없으면 설정한 전체 제한(마감)에 맞춰 시간 초과로 끝난다(PRV-03). WinHTTP 자체 시계는 4초 간격 전역 시계라 요청 시작 시점에 따라 설정값보다
    // 약 4초 짧거나 4.5초 길게 끝나지만(실측, timeouts.hpp), 제품 전송 계층은 마감에 감시 스레드가 핸들을 닫아 호출을 취소하므로 시작 시점과 무관하게 제한에 맞다.
    // 시작 시점을 0.5초 간격으로 어긋나게 8번 잰다(2초 제한 + 0.5초 쉼 = 2.5초 주기라 4초 시계의 8가지 위치를 모두 지난다).
    {
        long long lo = 1 << 30, hi = 0;
        for (int i = 0; i < 8; ++i) {
            t.timeoutMs = 2000; WinHttpTransport tr(t); srv.mode = 0; auto a = clock::now();
            auto r = tr.post("Bearer fake", "{}"); auto d = ms(a, clock::now());
            CHECK(r.err == HttpResponse::Err::Timeout);
            CHECK(d >= 1900 && d <= 2400);   // 제한(2000ms)에서 앞 0.1초·뒤 0.4초 이내
            lo = d < lo ? d : lo; hi = d > hi ? d : hi;
            Sleep(500);
        }
        std::printf("시작 시점을 바꿔 8번 잰 수신 대기: 최소 %lldms ~ 최대 %lldms (제한 2000ms)\n", lo, hi);
    }
    // 상태 코드와 본문은 그대로 올라온다(402 도 서버 오류로 뭉개지지 않는다).
    { t.timeoutMs = 5000; WinHttpTransport tr(t); srv.mode = 1; auto r = tr.post("Bearer fake", "{}");
      CHECK(r.err == HttpResponse::Err::None && r.status == 402 && r.body == "{}"); }
    // 응답 없이 연결을 끊으면 제한을 기다리지 않고 바로 연결 실패 등으로 끝난다.
    { t.timeoutMs = 5000; WinHttpTransport tr(t); srv.mode = 2; auto a = clock::now(); auto r = tr.post("Bearer fake", "{}"); auto d = ms(a, clock::now());
      CHECK(r.err != HttpResponse::Err::None && d < 3000); }
    // 아무도 듣지 않는 포트: 연결 거부로 바로 끝난다.
    { WinHttpTransport::Target dead = t; dead.port = 1; dead.timeoutMs = 5000; WinHttpTransport tr(dead); auto a = clock::now(); auto r = tr.post("Bearer fake", "{}"); auto d = ms(a, clock::now());
      CHECK(r.err != HttpResponse::Err::None && d < 4500); }

    // 연결이 막힌 주소(192.0.2.1, 문서용 비라우팅 주소. 외부 서비스가 아니다)로 보내도 마감에 맞춰 끝난다. 네트워크에 따라 즉시 거부될 수 있어 상한만 확인한다(마감 + 0.4초 이내).
    { WinHttpTransport::Target blackhole = t; blackhole.host = L"192.0.2.1"; blackhole.port = 80; blackhole.timeoutMs = 3000;
      WinHttpTransport tr(blackhole); auto a = clock::now(); auto r = tr.post("Bearer fake", "{}"); auto d = ms(a, clock::now());
      CHECK(r.err != HttpResponse::Err::None && d <= 3400);
      std::printf("막힌 주소 연결: %s, %lldms (제한 3000ms)\n", r.err == HttpResponse::Err::Timeout ? "시간 초과" : "연결 실패", static_cast<long long>(d)); }

    // 상태 오버레이의 잔액 조회(OVL-06): 보낼 곳은 ollama.com 의 /api/balance(HTTPS) 하나이고, 본문 없는 GET 이며 리디렉션을 따라가지 않는다.
    {
        const auto b = WinHttpTransport::balanceTarget();
        CHECK(b.host == L"ollama.com" && b.port == INTERNET_DEFAULT_HTTPS_PORT && b.secure && b.path == L"/api/balance" && b.timeoutMs == 15000);
        WinHttpTransport::Target l = t; l.path = L"/api/balance"; l.timeoutMs = 5000;
        WinHttpTransport tr(l); srv.mode = 3; auto r = tr.get("Bearer fake-key");
        CHECK(r.err == HttpResponse::Err::None && r.status == 429 && r.retryAfterSec == 42);
        std::string seen; { std::lock_guard<std::mutex> lk(srv.lm); seen = srv.last; }
        CHECK(seen.compare(0, 18, "GET /api/balance H") == 0 && seen.find("Authorization: Bearer fake-key\r\n") != std::string::npos);
        CHECK(seen.find("Content-Type") == std::string::npos && seen.find("\r\n\r\n") + 4 == seen.size());  // 본문이 없다
        srv.mode = 1; r = tr.get("Bearer fake-key"); CHECK(r.status == 402 && r.retryAfterSec == -1);  // 헤더가 없으면 -1
        LocalServer other; other.mode = 1;
        srv.location = "http://127.0.0.1:" + std::to_string(other.port) + "/steal"; srv.mode = 4;
        r = tr.get("Bearer fake-key"); Sleep(300);
        CHECK(r.err == HttpResponse::Err::None && r.status == 302 && other.hits == 0);  // 키가 다른 곳으로 가지 않는다
    }

    std::printf(failures ? "FAILED %d\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
