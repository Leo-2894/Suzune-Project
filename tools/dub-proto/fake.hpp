#pragma once
// 이 PC(127.0.0.1)의 가짜 서버. 시험(tests/onecall_tests.cpp)과 두 커밋을 견주는 도구(probe.cpp)가 쓴다. 실제 모델을 부르지 않는다.
#include <winsock2.h>
#include <ws2tcpip.h>
#include "measure.hpp"

inline size_t charEnd(const std::string& s, size_t i) { do ++i; while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80); return i; }

// ---- 가짜 서버: 응답 요청이면 정해 둔 글을 이벤트로 나눠 흘려 보내고, 토큰 갱신이면 가짜 토큰을 준다 ----
struct Play { std::string text; size_t step = 0, bytes = 0; bool cut = false; int pauseMs = 0; int status = 200; int everyMs = 0; size_t pad = 0; int hangMs = 0; };  // step: 이벤트 하나의 글자 수(0 통째로), bytes: 한 번에 보내는 바이트(0 통째로), cut: 완료 신호 없이 끊는다, pauseMs: 일본어 앞에서 쉰다, everyMs: 일본어 이벤트마다 쉰다, pad: 이벤트마다 붙이는 쓸데없는 바이트, hangMs: 글을 다 보내고 완료 신호 없이 조용히 있는다
struct Server {
    SOCKET l = INVALID_SOCKET; unsigned short port = 0; std::atomic<bool> stop{false}; std::thread th; std::mutex m;
    std::function<Play(const std::string& body)> play; std::vector<std::string> bodies; std::chrono::steady_clock::time_point marked;  // marked: `[ja]`가 든 이벤트를 보낸 때(pauseMs 가 있을 때)
    Server() {
        WSADATA w{}; WSAStartup(MAKEWORD(2, 2), &w); l = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        bind(l, reinterpret_cast<sockaddr*>(&a), sizeof a); listen(l, 8); int n = sizeof a; getsockname(l, reinterpret_cast<sockaddr*>(&a), &n); port = ntohs(a.sin_port);
        th = std::thread([this] { while (!stop) { fd_set f; FD_ZERO(&f); FD_SET(l, &f); timeval tv{0, 50000}; if (select(0, &f, nullptr, nullptr, &tv) <= 0) continue; const SOCKET c = accept(l, nullptr, nullptr); if (c != INVALID_SOCKET) { handle(c); closesocket(c); } } });
    }
    ~Server() { stop = true; th.join(); closesocket(l); WSACleanup(); }
    std::string url(const char* path) const { return "http://127.0.0.1:" + std::to_string(port) + path; }
    static void put(SOCKET c, const std::string& s) { send(c, s.data(), static_cast<int>(s.size()), 0); }
    static void chunk(SOCKET c, const std::string& s) { char h[16]; std::snprintf(h, sizeof h, "%zx\r\n", s.size()); put(c, h + s + "\r\n"); }
    static bool gone(SOCKET c) { fd_set f; FD_ZERO(&f); FD_SET(c, &f); timeval tv{0, 0}; char b; return select(0, &f, nullptr, nullptr, &tv) > 0 && recv(c, &b, 1, MSG_PEEK) <= 0; }  // 앱이 연결을 닫았다
    void handle(SOCKET c) {
        const int yes = 1; setsockopt(c, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&yes), sizeof yes);
        std::string req; char buf[8192]; size_t head = std::string::npos, need = 0;
        while (head == std::string::npos || req.size() < head + 4 + need) {
            const int g = recv(c, buf, sizeof buf, 0); if (g <= 0) return; req.append(buf, static_cast<size_t>(g));
            if (head == std::string::npos && (head = req.find("\r\n\r\n")) != std::string::npos) if (const size_t at = onecall::lower(req).find("content-length:"); at < head) need = std::strtoul(req.c_str() + at + 15, nullptr, 10);
        }
        if (req.find("/token") < req.find("\r\n")) { const std::string b = R"({"access_token":"FAKEACCESS-1","token_type":"Bearer","expires_in":3600})"; put(c, "HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(b.size()) + "\r\nConnection: close\r\n\r\n" + b); return; }
        const std::string body = req.substr(head + 4); Play p; { std::lock_guard<std::mutex> lk(m); bodies.push_back(body); p = play(body); }
        if (p.status != 200) { put(c, "HTTP/1.1 " + std::to_string(p.status) + " No\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{}"); return; }
        put(c, "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n");
        auto flow = [&](const std::string& s) { for (size_t i = 0; i < s.size();) { const size_t n = p.bytes ? (std::min)(p.bytes, s.size() - i) : s.size(); chunk(c, s.substr(i, n)); i += n; } };
        const size_t ja = p.text.find("[ja]\n"); bool waited = false;
        flow("data: {\"type\":\"response.output_item.added\",\"output_index\":0,\"item\":{\"type\":\"reasoning\"}}\n\n" "data: {\"type\":\"response.output_item.added\",\"output_index\":1,\"item\":{\"type\":\"message\",\"phase\":\"final_answer\"}}\n\n");
        for (size_t i = 0; i < p.text.size();) {
            if (p.pauseMs && !waited && ja != std::string::npos && i >= ja + 5) { waited = true; marked = std::chrono::steady_clock::now(); Sleep(static_cast<DWORD>(p.pauseMs)); }
            size_t e = p.step ? i : p.text.size(); for (size_t k = 0; k < p.step && e < p.text.size(); ++k) e = charEnd(p.text, e);
            flow("event: x\r\ndata: {\"type\":\"response.output_text.delta\",\"output_index\":1," + (p.pad ? "\"pad\":\"" + std::string(p.pad, 'x') + "\"," : std::string()) + "\"delta\":\"" + jsonEscape(p.text.substr(i, e - i)) + "\"}\r\n\r\n"); i = e;
            if (p.everyMs && i > ja) { if (gone(c)) return; Sleep(static_cast<DWORD>(p.everyMs)); }
        }
        for (int t = 0; t < p.hangMs && !gone(c); t += 10) Sleep(10);
        if (p.cut || p.hangMs) return;
        flow("data: {\"type\":\"response.completed\",\"response\":{\"usage\":{\"input_tokens\":120,\"output_tokens\":7,\"output_tokens_details\":{\"reasoning_tokens\":3}}}}\n\n"); put(c, "0\r\n\r\n");
    }
};
