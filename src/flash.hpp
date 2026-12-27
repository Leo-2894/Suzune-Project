#pragma once
// 작업 표시줄에서 깜빡여 알린 앱을 안다(Issue #159). Windows 셸이 보내는 신호(RegisterShellHookWindow 의 HSHELL_FLASH)만 받는다.
// 아는 것은 "그 창이 깜빡였다"와 그 창의 실행 파일뿐이다. 창 제목, 창의 글, 알림의 내용은 읽지 않는다.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <functional>
#include <future>
#include <string>
#include <thread>

namespace flash {

inline std::wstring pathOf(DWORD pid) {
    std::wstring out; wchar_t b[MAX_PATH * 4]; DWORD n = MAX_PATH * 4;
    if (HANDLE p = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr) { if (QueryFullProcessImageNameW(p, 0, b, &n)) out.assign(b, n); CloseHandle(p); }
    return out;
}
inline std::wstring baseName(const std::wstring& path) { return path.substr(path.find_last_of(L"\\/") + 1); }
// 창의 앱인 프로세스. 스토어 앱의 창은 틀(ApplicationFrameHost)의 것이라 그 안의 앱을 본다
inline DWORD processOf(HWND h) {
    struct Look { DWORD frame = 0, app = 0; } at;
    GetWindowThreadProcessId(h, &at.frame);
    if (_wcsicmp(baseName(pathOf(at.frame)).c_str(), L"ApplicationFrameHost.exe") == 0)
        EnumChildWindows(h, [](HWND c, LPARAM l) -> BOOL { Look& o = *reinterpret_cast<Look*>(l); DWORD p = 0; GetWindowThreadProcessId(c, &p); if (p && p != o.frame) o.app = p; return !o.app; }, reinterpret_cast<LPARAM>(&at));
    return at.app ? at.app : at.frame;
}

// 신호를 받는 보이지 않는 창과 그 스레드. 켠 동안만 있다. 알림 함수는 그 스레드에서 부른다. fronted: 창이 앞에 왔다
class Signal {
public:
    Signal() = default;
    Signal(const Signal&) = delete; Signal& operator=(const Signal&) = delete;
    ~Signal() { stop(); }
    bool start(std::function<void(HWND)> flashed, std::function<void(HWND)> fronted = {}) {
        if (thread_.joinable()) return true;
        std::promise<HWND> made; auto ready = made.get_future();
        thread_ = std::thread([made = std::move(made), flashed = std::move(flashed), fronted = std::move(fronted)]() mutable {
            const UINT shell = RegisterWindowMessageW(L"SHELLHOOK");
            const HWND w = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);  // 메시지 전용 창은 이 신호를 받지 못한다
            const bool ok = w && shell && RegisterShellHookWindow(w);
            if (!ok && w) DestroyWindow(w);
            made.set_value(ok ? w : nullptr);
            if (!ok) return;
            // 신호는 보내기(Post)로 와서 여기서 바로 본다
            for (MSG m; GetMessageW(&m, nullptr, 0, 0) > 0;) {
                if (m.hwnd == w && m.message == WM_APP) break;
                if (m.hwnd == w && m.message == shell && m.wParam == HSHELL_FLASH) flashed(reinterpret_cast<HWND>(m.lParam));
                else if (fronted && m.hwnd == w && m.message == shell && (m.wParam == HSHELL_WINDOWACTIVATED || m.wParam == HSHELL_RUDEAPPACTIVATED)) fronted(reinterpret_cast<HWND>(m.lParam));
                else DispatchMessageW(&m);
            }
            DeregisterShellHookWindow(w); DestroyWindow(w);
        });
        window_ = ready.get();
        if (!window_) thread_.join();
        return window_ != nullptr;
    }
    void stop() { if (!thread_.joinable()) return; PostMessageW(window_, WM_APP, 0, 0); thread_.join(); window_ = nullptr; }
    bool on() const { return thread_.joinable(); }
private:
    std::thread thread_; HWND window_ = nullptr;
};

}  // namespace flash
