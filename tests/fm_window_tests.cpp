// /fm 투명 모드의 창 쪽 겹침 검사(Issue #48, PR #49 R1-1). 실제 창을 쓴다(검사 동안 시험 창이 잠깐 보인다). 단축키·네트워크·실제 그림을 쓰지 않는다.
// 창을 옮기는 SetWindowPos 안에서 다른 스레드가 보낸 요청이 처리되는 상황을, 같은 호출 안의 창 메시지(WM_WINDOWPOSCHANGING)에서 요청을 불러 시점 없이 만든다.
#include <windows.h>
#include <atomic>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include "../src/fm_window.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::fflush(stdout); ++failures; } } while (0)

// 2×4 불투명 PNG(가짜 그림)
static const unsigned char kPng[] = {137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,2,0,0,0,4,8,6,0,0,0,164,239,238,57,0,0,0,17,73,68,65,84,120,156,99,184,163,81,241,31,132,25,112,51,0,98,127,19,217,87,22,86,140,0,0,0,0,73,69,78,68,174,66,96,130};

static std::function<void()> inside;  // 다음 창 이동 안에서 한 번 부른다
static fmwin::FmWindow* app = nullptr;
static std::vector<fm::Outcome> asked;  // 다른 스레드의 요청에 창 스레드가 돌려준 답
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_WINDOWPOSCHANGING && inside) { auto once = std::move(inside); inside = nullptr; once(); }
    if (m == fmwin::kAskMessage && app) { asked.push_back(app->ask(static_cast<fm::Ask>(w))); return static_cast<LRESULT>(asked.back()) + 1; }  // shell.hpp 와 같은 응답
    return DefWindowProcW(h, m, w, l);
}
static void pump() { MSG msg; while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); } }
static BOOL CALLBACK countAvatars(HWND h, LPARAM p) {
    wchar_t c[64] = {}; GetClassNameW(h, c, 63);
    if (std::wstring(c) == fmwin::kAvatarClass) ++*reinterpret_cast<int*>(p);
    return TRUE;
}
static int avatars() { int n = 0; EnumThreadWindows(GetCurrentThreadId(), countAvatars, reinterpret_cast<LPARAM>(&n)); return n; }
static bool same(const RECT& a, const RECT& b) { return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom; }

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
    WNDCLASSEXW wc{}; wc.cbSize = sizeof wc; wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"SuzuneFmWindowTest"; RegisterClassExW(&wc);
    const HWND h = CreateWindowExW(0, wc.lpszClassName, L"fm window test", WS_OVERLAPPEDWINDOW, 120, 120, 700, 500, nullptr, nullptr, wc.hInstance, nullptr);
    CHECK(h != nullptr);
    ShowWindow(h, SW_SHOWNOACTIVATE);
    RECT original{}; GetWindowRect(h, &original);
    const LONG_PTR style = GetWindowLongPtrW(h, GWL_STYLE), exStyle = GetWindowLongPtrW(h, GWL_EXSTYLE);

    fmwin::Host host;
    host.link = std::make_shared<fmwin::Link>();
    host.avatarOn = [] { return true; };
    host.avatarPng = std::make_shared<const std::string>(reinterpret_cast<const char*>(kPng), sizeof kPng);
    fmwin::FmWindow window;
    window.attach(h, host, {[] { return true; }, [] {}, [] {}, [](const std::string&) {}});
    auto restored = [&] {
        RECT now{}; GetWindowRect(h, &now);
        return same(now, original) && GetWindowLongPtrW(h, GWL_STYLE) == style && GetWindowLongPtrW(h, GWL_EXSTYLE) == exStyle && avatars() == 0 && !window.on() && !window.changed();
    };

    // 정상 왕복
    CHECK(window.ask(fm::Ask::Toggle) == fm::Outcome::On && avatars() == 1);
    CHECK(window.ask(fm::Ask::Off) == fm::Outcome::Off && restored());

    // R1-1: 재배치의 창 이동 안에서 끄기 요청이 처리돼도, 원래 창이 입력창 자리에 남거나 아바타 창이 남지 않는다.
    for (int round = 0; round < 3; ++round) {
        CHECK(window.ask(fm::Ask::Toggle) == fm::Outcome::On);
        RECT dock{}; GetWindowRect(h, &dock);
        SetWindowPos(h, nullptr, 10, 10, 300, 200, SWP_NOZORDER | SWP_NOACTIVATE);  // 배치가 어긋난 상태(화면 구성 변경 대신)
        fm::Outcome nested = fm::Outcome::AlreadyOff; bool called = false;
        inside = [&] { called = true; nested = window.ask(fm::Ask::Off); CHECK(window.changed()); };  // changed(): 창 닫기가 앱을 끝내지 않는 조건
        window.place();
        CHECK(called);
        RECT now{}; GetWindowRect(h, &now);
        CHECK(nested == fm::Outcome::Busy && window.on() && same(now, dock) && avatars() == 1);  // 미루고, 투명 모드는 온전하다
        CHECK(window.ask(fm::Ask::Off) == fm::Outcome::Off);                    // 이어진 끄기는 원래 창을 되돌린다
        CHECK(restored());
    }
    // 서버 스레드의 요청(request)은 재배치 중이면 잠깐 뒤 다시 보내 결국 처리된다(실패로 보이지 않는다).
    {
        CHECK(window.ask(fm::Ask::Toggle) == fm::Outcome::On);
        SetWindowPos(h, nullptr, 10, 10, 300, 200, SWP_NOZORDER | SWP_NOACTIVATE);
        app = &window;
        std::atomic<bool> done{false}; fm::Reply reply{fm::Outcome::Failed, {}}; std::thread server;
        inside = [&] {
            server = std::thread([&] { reply = fmwin::request(*host.link, fm::Ask::Off); done = true; });
            for (int i = 0; i < 2000 && asked.empty(); ++i) { MSG msg; PeekMessageW(&msg, nullptr, 0, 0, PM_NOREMOVE); Sleep(1); }  // 이동 안에서 보낸 메시지를 받는다
        };
        window.place();
        for (int i = 0; i < 3000 && !done; ++i) { pump(); Sleep(1); }
        CHECK(done);
        if (done) server.join(); else { std::printf("FAIL request() 가 돌아오지 않아\n"); TerminateProcess(GetCurrentProcess(), 1); }
        CHECK(asked.size() >= 2 && asked.front() == fm::Outcome::Busy && asked.back() == fm::Outcome::Off);
        CHECK(reply.outcome == fm::Outcome::Off && reply.text.find("원래 창") != std::string::npos);
        CHECK(restored());
        app = nullptr;
    }
    window.detach();
    DestroyWindow(h);
    std::printf(failures ? "FAILED %d\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
