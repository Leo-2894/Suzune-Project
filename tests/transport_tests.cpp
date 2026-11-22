// WinHTTP 전송 계층 검사(PRV-03). 이 PC의 로컬 서버(127.0.0.1)만 쓴다. Ollama 나 외부 서버를 부르지 않는다.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>
#include "../src/winhttp.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

// 연결을 받아 요청을 읽은 뒤 mode 에 따라 응답한다: 0 응답 없이 붙잡아 둔다(수신 대기), 1 402 응답, 2 바로 끊는다.
struct LocalServer {
    SOCKET l = INVALID_SOCKET; unsigned short port = 0; std::atomic<int> mode{0}; std::atomic<bool> stop{false}; std::thread th; std::vector<std::thread> workers;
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
                const int m = mode.load();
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
        if (m == 1) { const char r[] = "HTTP/1.1 402 Payment Required\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{}"; send(c, r, sizeof r - 1, 0); }
        else if (m == 0) { while (!stop) Sleep(50); }  // 응답하지 않고 붙잡아 둔다
        closesocket(c);
    }
    ~LocalServer() { stop = true; th.join(); for (auto& w : workers) w.join(); closesocket(l); WSACleanup(); }
};

int main() {
    LocalServer srv;
    using clock = std::chrono::steady_clock;
    auto ms = [](clock::time_point a, clock::time_point b) { return std::chrono::duration_cast<std::chrono::milliseconds>(b - a).count(); };
    WinHttpTransport::Target t; t.host = L"127.0.0.1"; t.port = srv.port; t.path = L"/api/chat"; t.secure = false;

    // 응답이 없으면 설정한 전체 제한 안에 시간 초과로 끝난다(PRV-03). WinHTTP 가 제한을 4초 칸으로만 확인하는 점을 보정하므로(timeouts.hpp)
    // 제한을 넘지 않고, 너무 일찍 끊지도 않는다(제한에서 한 칸 이내). 보정 전에는 4초 제한이 8초, 8초 제한이 12초로 끝났다.
    for (DWORD limit : {4000u, 8000u}) {
        t.timeoutMs = limit; WinHttpTransport tr(t); srv.mode = 0; auto a = clock::now();
        auto r = tr.post("Bearer fake", "{}"); auto d = ms(a, clock::now());
        CHECK(r.err == HttpResponse::Err::Timeout);
        CHECK(d >= static_cast<long long>(limit) - 1500 && d <= static_cast<long long>(limit) + 500);
        std::printf("수신 대기 시간 초과: %lldms (제한 %lums)\n", static_cast<long long>(d), static_cast<unsigned long>(limit));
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

    std::printf(failures ? "FAILED %d\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
