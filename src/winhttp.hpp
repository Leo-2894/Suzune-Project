#pragma once
// WinHTTP 로 https://ollama.com/api/chat 에 POST 한다. 새 의존성 없이 Windows 기본 라이브러리만 쓴다.
#include <windows.h>
#include <winhttp.h>
#include <string>
#include "chat.hpp"

struct WinHttpTransport : HttpTransport {
    static constexpr DWORD kTimeoutMs = 60000;         // 요청 전체 제한. 각 호출 전에 남은 시간으로 다시 건다
    static constexpr size_t kMaxBodyBytes = 1 << 20;   // 응답 본문 상한

    HttpResponse post(const std::string& authorization, const std::string& jsonBody) override {
        using E = HttpResponse::Err;
        HttpResponse out;
        struct Handle { HINTERNET h; ~Handle() { if (h) WinHttpCloseHandle(h); } };
        const ULONGLONG deadline = GetTickCount64() + kTimeoutMs;
        auto fail = [&](DWORD e) { out.err = (e == ERROR_WINHTTP_TIMEOUT || GetTickCount64() >= deadline) ? E::Timeout : E::Connect; return out; };
        // 각 WinHTTP 호출 전에 남은 시간으로 제한을 다시 건다. 남은 시간이 없으면 false.
        auto arm = [&](HINTERNET h) {
            ULONGLONG now = GetTickCount64(); if (now >= deadline) return false;
            int ms = static_cast<int>(deadline - now);
            return WinHttpSetTimeouts(h, ms, ms, ms, ms) != FALSE;
        };

        Handle ses{WinHttpOpen(L"suzune/0.1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
        if (!ses.h) return fail(GetLastError());
        DWORD noRedirect = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;  // 키(Authorization)를 다른 호스트로 보내지 않는다
        if (!arm(ses.h) || !WinHttpSetOption(ses.h, WINHTTP_OPTION_REDIRECT_POLICY, &noRedirect, sizeof noRedirect)) return fail(GetLastError());
        Handle con{WinHttpConnect(ses.h, L"ollama.com", INTERNET_DEFAULT_HTTPS_PORT, 0)};
        if (!con.h) return fail(GetLastError());
        Handle req{WinHttpOpenRequest(con.h, L"POST", L"/api/chat", nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
        if (!req.h) return fail(GetLastError());

        std::string hdr = "Content-Type: application/json\r\nAuthorization: " + authorization;
        std::wstring whdr(hdr.size(), L'\0');  // 헤더는 ASCII 만 온다(공급자가 키 문자를 검사한다)
        for (size_t i = 0; i < hdr.size(); ++i) whdr[i] = static_cast<wchar_t>(static_cast<unsigned char>(hdr[i]));
        if (!arm(req.h)) { out.err = E::Timeout; return out; }
        if (!WinHttpSendRequest(req.h, whdr.c_str(), static_cast<DWORD>(whdr.size()), const_cast<char*>(jsonBody.data()),
                                static_cast<DWORD>(jsonBody.size()), static_cast<DWORD>(jsonBody.size()), 0))
            return fail(GetLastError());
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
