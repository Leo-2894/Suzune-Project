#pragma once
// 셸(앱 창) 선택과 주소 검사. WebView2 를 직접 쓰지 않는 순수 함수라 자동 검사로 확인한다.
#include <string>

constexpr const char* kWebView2Page = "https://developer.microsoft.com/microsoft-edge/webview2/";

// 앱 주소(http://127.0.0.1:<포트>/ 이하)만 허용한다. "http://127.0.0.1:8765@evil/" 같은 사용자 정보 속임수나
// "http://127.0.0.1:87651/" 같은 접두어 일치는 뒤 문자가 '/' 가 아니므로 거절된다.
inline bool isAppUri(const std::string& uri, unsigned port) {
    const std::string base = "http://127.0.0.1:" + std::to_string(port);
    if (uri == base) return true;
    return uri.size() > base.size() && uri.compare(0, base.size(), base) == 0 && uri[base.size()] == '/';
}

enum class ShellMode { Window, Browser, None };  // 자체 창 / 기존 Edge·Chrome 앱 창 / 창 없음(--no-open)

// open=false(--no-open)이면 창을 열지 않는다. 런타임이 없거나 시험용으로 없다고 하면 브라우저 앱 창으로 대신한다.
inline ShellMode chooseShell(bool open, bool forceNoRuntime, bool runtimeFound) {
    if (!open) return ShellMode::None;
    return (!forceNoRuntime && runtimeFound) ? ShellMode::Window : ShellMode::Browser;
}

inline std::string noRuntimeMessage(bool forced) {
    return std::string(forced ? "시험용(--force-no-webview2): WebView2 런타임이 없는 것처럼 동작해." : "WebView2 런타임을 찾지 못했어.") +
           " 자체 앱 창 대신 Edge/Chrome 앱 창으로 열어. 런타임 설치 안내: " + kWebView2Page + " (이 앱은 자동으로 설치하거나 내려받지 않아.)";
}

// 토큰은 16진수 문자열만 스크립트에 넣는다(다른 문자가 있으면 넣지 않는다).
inline bool isHexToken(const std::string& t) {
    if (t.empty() || t.size() > 128) return false;
    for (char c : t) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}
