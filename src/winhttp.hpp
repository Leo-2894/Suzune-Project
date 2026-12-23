#pragma once
// WinHTTP 로 https://ollama.com/api/chat 에 POST 하고(채팅), /api/balance 를 GET 한다(상태 오버레이). 새 의존성 없이 Windows 기본 라이브러리만 쓴다.
//
// 전체 시간 상한(기본 60초)은 마감 시각에 감시 스레드가 WinHTTP 핸들을 닫아 막혀 있는 호출을 취소하는 방식으로 지킨다.
// WinHTTP 자체의 시간 제한은 4초 간격 전역 시계로 확인되어 요청 시작 시점에 따라 설정값보다 최대 약 4초 짧거나 길게 끝나므로(실측, timeouts.hpp)
// 정확한 상한을 약속할 수 없다. 그래서 WinHTTP 의 제한은 마감 뒤로 미뤄 두는 안전망으로만 쓴다.
#include <algorithm>
#include <windows.h>
#include <winhttp.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include "chat.hpp"
#include "timeouts.hpp"

struct WinHttpTransport : HttpTransport {
    static constexpr DWORD kTimeoutMs = 60000;         // 요청 전체 제한(마감까지 걸리는 시간)
    static constexpr size_t kMaxBodyBytes = 1 << 20;   // 응답 본문 상한

    // 보낼 곳. 기본값이 제품(Ollama Cloud)이다. 다른 값은 자동 검사가 로컬 서버로 시간 제한을 확인할 때만 쓴다.
    struct Target { std::wstring host = L"ollama.com"; INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT; std::wstring path = L"/api/chat"; bool secure = true; DWORD timeoutMs = kTimeoutMs; size_t maxBody = kMaxBodyBytes; };
    Target target;
    WinHttpTransport() = default;
    explicit WinHttpTransport(Target t) : target(std::move(t)) {}

private:
    // 핸들 묶음. 감시 스레드와 요청 스레드가 같이 닫을 수 있어 한 번만 닫도록 잠금과 플래그로 관리한다.
    struct Guard {
        std::mutex m; std::condition_variable cv; bool done = false, closed = false; std::atomic<bool> fired{false};
        std::chrono::steady_clock::time_point heard = std::chrono::steady_clock::now();  // 마지막으로 받은 때(오는 대로 받는 요청만 본다)
        void hear() { std::lock_guard<std::mutex> lk(m); heard = std::chrono::steady_clock::now(); }
        HINTERNET h[3] = {nullptr, nullptr, nullptr};  // 0 세션, 1 연결, 2 요청
        void closeLocked() { if (closed) return; closed = true; for (int i = 2; i >= 0; --i) if (h[i]) WinHttpCloseHandle(h[i]); }
        // 핸들을 등록한다. 이미 마감으로 닫혔으면 바로 닫고 false.
        bool reg(int i, HINTERNET x) {
            std::lock_guard<std::mutex> lk(m);
            if (!x) return false;
            if (closed) { WinHttpCloseHandle(x); return false; }
            h[i] = x; return true;
        }
        HINTERNET get(int i) { std::lock_guard<std::mutex> lk(m); return closed ? nullptr : h[i]; }
    };

public:
    // 잔액 조회(상태 오버레이)의 보낼 곳: https://ollama.com/api/balance, 전체 제한 15초. 리디렉션은 아래 전송에서 따라가지 않는다.
    static Target balanceTarget() { Target t; t.path = L"/api/balance"; t.timeoutMs = 15000; return t; }

    HttpResponse post(const std::string& authorization, const std::string& jsonBody) override { return exchange(L"POST", authHeaders(authorization, jsonBody), jsonBody); }
    HttpResponse stream(const std::string& authorization, const std::string& jsonBody, Flow& flow) override { return exchange(L"POST", authHeaders(authorization, jsonBody), jsonBody, &flow); }
    // 본문 없는 GET. 같은 시간 상한·리디렉션 금지를 쓴다.
    HttpResponse get(const std::string& authorization) { return exchange(L"GET", authHeaders(authorization, std::string()), std::string()); }
    // 헤더를 호출한 쪽이 정하는 요청(Issue #77, ChatGPT). headers 는 "이름: 값" 줄들(\r\n 구분, ASCII). 값은 기록·출력하지 않는다.
    // flow 를 주면 본문을 오는 대로 넘기고, 전체 제한 대신 flow 의 제한과 멈춤을 지킨다(Issue #158).
    HttpResponse request(const wchar_t* method, const std::string& headers, const std::string& body, Flow* flow = nullptr) { return exchange(method, headers, body, flow); }

private:
    static std::string authHeaders(const std::string& authorization, const std::string& jsonBody) {
        return (jsonBody.empty() ? std::string() : std::string("Content-Type: application/json\r\n")) + "Authorization: " + authorization;
    }
    HttpResponse exchange(const wchar_t* method, const std::string& hdr, const std::string& jsonBody, Flow* flow = nullptr) {
        using E = HttpResponse::Err;
        HttpResponse out;
        auto g = std::make_shared<Guard>();
        // 감시 스레드: 마감까지 끝나지 않으면 핸들을 닫아 막힌 호출을 취소한다(ERROR_WINHTTP_OPERATION_CANCELLED).
        const auto start = std::chrono::steady_clock::now(), deadline = start + std::chrono::milliseconds(target.timeoutMs);
        std::thread watchdog([g, start, deadline, flow] {
            using std::chrono::milliseconds;
            std::unique_lock<std::mutex> lk(g->m);
            while (!g->done) {
                const auto now = std::chrono::steady_clock::now();
                const auto end = !flow ? deadline : !flow->begun ? start + milliseconds(flow->firstMs) : (std::min)(start + milliseconds(flow->totalMs), g->heard + milliseconds(flow->idleMs));
                if (now >= end || (flow && flow->stop)) { g->fired = true; g->closeLocked(); return; }
                g->cv.wait_until(lk, flow ? (std::min)(end, now + milliseconds(20)) : end);  // 멈춤과 첫 글자는 신호 없이 바뀌어 20ms 마다 본다
            }
        });
        struct Finish { std::shared_ptr<Guard> g; std::thread& t; ~Finish() { { std::lock_guard<std::mutex> lk(g->m); g->done = true; g->closeLocked(); } g->cv.notify_all(); if (t.joinable()) t.join(); } } finish{g, watchdog};
        auto fail = [&](DWORD e) { out.err = (g->fired || e == ERROR_WINHTTP_TIMEOUT || e == ERROR_WINHTTP_OPERATION_CANCELLED) ? E::Timeout : E::Connect; return out; };

        if (!g->reg(0, WinHttpOpen(L"suzune/0.1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0))) return fail(GetLastError());
        // WinHTTP 자체 제한은 안전망이다: 마감(timeoutMs)보다 충분히 뒤로 두어(4초 간격 시계의 오차보다 크게) 감시 스레드가 항상 먼저 마감을 지킨다.
        const int backstop = winHttpBackstopMs(flow ? flow->totalMs : target.timeoutMs);
        WinHttpSetTimeouts(g->get(0), backstop, backstop, backstop, backstop);
        DWORD noRedirect = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;  // 키(Authorization)를 다른 호스트로 보내지 않는다
        if (!WinHttpSetOption(g->get(0), WINHTTP_OPTION_REDIRECT_POLICY, &noRedirect, sizeof noRedirect)) return fail(GetLastError());
        if (!g->reg(1, WinHttpConnect(g->get(0), target.host.c_str(), target.port, 0))) return fail(GetLastError());
        if (!g->reg(2, WinHttpOpenRequest(g->get(1), method, target.path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, target.secure ? WINHTTP_FLAG_SECURE : 0))) return fail(GetLastError());

        std::wstring whdr(hdr.size(), L'\0');  // 헤더는 ASCII 만 온다(공급자가 키·토큰 문자를 검사한다)
        for (size_t i = 0; i < hdr.size(); ++i) whdr[i] = static_cast<wchar_t>(static_cast<unsigned char>(hdr[i]));
        // 본문을 SendRequest 에 함께 넘기면 그 호출 안에서 응답까지 기다리는 것이 실측되어, 헤더만 보내고 본문은 WriteData 로 따로 쓴다.
        HINTERNET req = g->get(2); if (!req) return fail(ERROR_WINHTTP_OPERATION_CANCELLED);
        if (!WinHttpSendRequest(req, whdr.c_str(), static_cast<DWORD>(whdr.size()), WINHTTP_NO_REQUEST_DATA, 0, static_cast<DWORD>(jsonBody.size()), 0)) return fail(GetLastError());
        if (!(req = g->get(2))) return fail(ERROR_WINHTTP_OPERATION_CANCELLED);
        DWORD written = 0;
        if (!jsonBody.empty() && (!WinHttpWriteData(req, jsonBody.data(), static_cast<DWORD>(jsonBody.size()), &written) || written != jsonBody.size())) return fail(GetLastError());
        if (!(req = g->get(2))) return fail(ERROR_WINHTTP_OPERATION_CANCELLED);
        if (!WinHttpReceiveResponse(req, nullptr)) return fail(GetLastError());

        DWORD status = 0, sz = sizeof status;
        if (!(req = g->get(2))) return fail(ERROR_WINHTTP_OPERATION_CANCELLED);
        if (!WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX)) return fail(GetLastError());
        out.status = static_cast<int>(status);
        // Retry-After 는 초 단위 숫자만 읽는다(날짜 형식·9자리 초과는 없는 것으로 본다). WINHTTP_QUERY_FLAG_NUMBER 는 이 헤더에 동작하지 않아(실측) 문자열로 읽는다.
        wchar_t retry[16]{}; DWORD rsz = sizeof retry;
        if (!(req = g->get(2))) return fail(ERROR_WINHTTP_OPERATION_CANCELLED);
        if (WinHttpQueryHeaders(req, WINHTTP_QUERY_RETRY_AFTER, WINHTTP_HEADER_NAME_BY_INDEX, retry, &rsz, WINHTTP_NO_HEADER_INDEX)) {
            long v = 0; size_t n = 0; while (n < 10 && retry[n] >= L'0' && retry[n] <= L'9') v = v * 10 + (retry[n++] - L'0');
            if (n > 0 && n < 10 && retry[n] == 0) out.retryAfterSec = v;
        }
        if (out.status >= 300 && out.status < 400) {  // 리디렉션은 따라가지 않고 위치만 알린다(로그인 시험의 가짜 브라우저가 쓴다)
            wchar_t loc[2048]{}; DWORD lsz = sizeof loc - sizeof(wchar_t);
            if ((req = g->get(2)) && WinHttpQueryHeaders(req, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, loc, &lsz, WINHTTP_NO_HEADER_INDEX))
                for (const wchar_t* w = loc; *w; ++w) out.location += *w < 0x80 ? static_cast<char>(*w) : '?';
        }
        for (;;) {
            if (!(req = g->get(2))) { out.err = E::Timeout; out.status = 0; out.body.clear(); return out; }  // 본문을 읽는 도중 마감: 시간 초과
            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(req, &avail)) return fail(GetLastError());
            if (avail == 0) break;
            if (out.body.size() + avail > (flow ? flow->maxBody : target.maxBody)) { out.body.clear(); return out; }  // 상한 초과: 빈 본문이 되어 응답 형식 오류로 처리된다
            std::string chunk(avail, '\0'); DWORD got = 0;
            if (!(req = g->get(2))) { out.err = E::Timeout; out.status = 0; out.body.clear(); return out; }
            if (!WinHttpReadData(req, chunk.data(), avail, &got)) return fail(GetLastError());
            out.body.append(chunk, 0, got);
            if (flow) { g->hear(); if (flow->onData) flow->onData(out.status, chunk.substr(0, got)); }
        }
        return out;
    }
};
