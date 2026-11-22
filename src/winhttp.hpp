#pragma once
// WinHTTP 로 https://ollama.com/api/chat 에 POST 한다. 새 의존성 없이 Windows 기본 라이브러리만 쓴다.
#include <windows.h>
#include <winhttp.h>
#include <string>
#include "chat.hpp"
#include "timeouts.hpp"

struct WinHttpTransport : HttpTransport {
    static constexpr DWORD kTimeoutMs = 60000;         // 요청 전체 제한. 각 호출 전에 남은 시간으로 다시 건다(보내는 단계는 셋으로 나눠 합이 넘지 않게 한다)
    static constexpr size_t kMaxBodyBytes = 1 << 20;   // 응답 본문 상한

    // 보낼 곳. 기본값이 제품(Ollama Cloud)이다. 다른 값은 자동 검사가 로컬 서버로 시간 제한을 확인할 때만 쓴다.
    struct Target { std::wstring host = L"ollama.com"; INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT; std::wstring path = L"/api/chat"; bool secure = true; DWORD timeoutMs = kTimeoutMs; };
    Target target;
    WinHttpTransport() = default;
    explicit WinHttpTransport(Target t) : target(std::move(t)) {}

    HttpResponse post(const std::string& authorization, const std::string& jsonBody) override {
        using E = HttpResponse::Err;
        HttpResponse out;
        struct Handle { HINTERNET h; ~Handle() { if (h) WinHttpCloseHandle(h); } };
        const ULONGLONG deadline = GetTickCount64() + target.timeoutMs;
        auto fail = [&](DWORD e) { out.err = (e == ERROR_WINHTTP_TIMEOUT || GetTickCount64() >= deadline) ? E::Timeout : E::Connect; return out; };
        // 각 WinHTTP 호출 전에 남은 시간으로 제한을 다시 건다. 남은 시간이 없으면 false.
        auto arm = [&](HINTERNET h, bool sending = false) {
            ULONGLONG now = GetTickCount64(); if (now >= deadline) return false;
            const StageTimeouts t = stageTimeouts(static_cast<long long>(deadline - now), sending);
            return WinHttpSetTimeouts(h, t.resolve, t.connect, t.send, t.receive) != FALSE;
        };

        Handle ses{WinHttpOpen(L"suzune/0.1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
        if (!ses.h) return fail(GetLastError());
        DWORD noRedirect = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;  // 키(Authorization)를 다른 호스트로 보내지 않는다
        if (!arm(ses.h) || !WinHttpSetOption(ses.h, WINHTTP_OPTION_REDIRECT_POLICY, &noRedirect, sizeof noRedirect)) return fail(GetLastError());
        Handle con{WinHttpConnect(ses.h, target.host.c_str(), target.port, 0)};
        if (!con.h) return fail(GetLastError());
        Handle req{WinHttpOpenRequest(con.h, L"POST", target.path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, target.secure ? WINHTTP_FLAG_SECURE : 0)};
        if (!req.h) return fail(GetLastError());

        std::string hdr = "Content-Type: application/json\r\nAuthorization: " + authorization;
        std::wstring whdr(hdr.size(), L'\0');  // 헤더는 ASCII 만 온다(공급자가 키 문자를 검사한다)
        for (size_t i = 0; i < hdr.size(); ++i) whdr[i] = static_cast<wchar_t>(static_cast<unsigned char>(hdr[i]));
        // 본문을 SendRequest 에 함께 넘기면 그 호출 안에서 응답까지 기다려(실측) 단계별 시간 계산이 어긋난다. 그래서 헤더만 보내고 본문은 WriteData 로 따로 쓴다.
        // 이름 확인·연결·전송 단계는 남은 시간을 셋으로 나눠 각각 기다리게 하고(timeouts.hpp), 응답 대기는 ReceiveResponse 직전에 남은 시간으로 다시 건다.
        if (!arm(req.h, true)) { out.err = E::Timeout; return out; }
        if (!WinHttpSendRequest(req.h, whdr.c_str(), static_cast<DWORD>(whdr.size()), WINHTTP_NO_REQUEST_DATA, 0, static_cast<DWORD>(jsonBody.size()), 0))
            return fail(GetLastError());
        if (!arm(req.h, true)) { out.err = E::Timeout; return out; }
        DWORD written = 0;
        if (!WinHttpWriteData(req.h, jsonBody.data(), static_cast<DWORD>(jsonBody.size()), &written) || written != jsonBody.size()) return fail(GetLastError());
        if (!arm(req.h)) { out.err = E::Timeout; return out; }
        if (!WinHttpReceiveResponse(req.h, nullptr)) return fail(GetLastError());

        DWORD status = 0, sz = sizeof status;
        if (!WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX))
            return fail(GetLastError());
        out.status = static_cast<int>(status);
        for (;;) {
            if (!arm(req.h)) { out.err = E::Timeout; return out; }
            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(req.h, &avail)) return fail(GetLastError());
            if (avail == 0) break;
            if (out.body.size() + avail > kMaxBodyBytes) { out.body.clear(); return out; }  // 상한 초과: 빈 본문이 되어 응답 형식 오류로 처리된다
            if (!arm(req.h)) { out.err = E::Timeout; return out; }
            std::string chunk(avail, '\0'); DWORD got = 0;
            if (!WinHttpReadData(req.h, chunk.data(), avail, &got)) return fail(GetLastError());
            out.body.append(chunk, 0, got);
        }
        return out;
    }
};
