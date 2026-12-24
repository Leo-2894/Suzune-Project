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
#include "zorder_probe.hpp"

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
static BOOL CALLBACK findAvatar(HWND h, LPARAM p) {
    wchar_t c[64] = {}; GetClassNameW(h, c, 63);
    if (std::wstring(c) != fmwin::kAvatarClass) return TRUE;
    *reinterpret_cast<HWND*>(p) = h; return FALSE;
}
static HWND avatarWindow() { HWND found = nullptr; EnumThreadWindows(GetCurrentThreadId(), findAvatar, reinterpret_cast<LPARAM>(&found)); return found; }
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
    static bool avatarOn = true;
    static std::vector<std::string> overlay;  // 오버레이에 시킨 일
    host.avatarOn = [] { return avatarOn; };
    host.showOverlay = [](bool v) { overlay.push_back(v ? "show" : "hide"); };
    host.overlayTopmost = [](bool v) { overlay.push_back(v ? "topmost" : "normal"); };
    host.raiseOverlay = [] { overlay.push_back("raise"); };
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
    // FM-13: 세 창은 항상 위가 아니다. 켜기·앞으로 가져오기·활성화에서 함께 앞에 오고, 재배치는 순서를 바꾸지 않으며, 끄면 원래 창이 앞에 온다.
    {
        const HWND other = otherAppWindow();
        zorder::bringForward(other); overlay.clear();
        window.front(); window.raiseCompanions();  // 꺼져 있으면 아무것도 하지 않는다
        CHECK(overlay.empty() && above(other, h));
        CHECK(window.ask(fm::Ask::Toggle) == fm::Outcome::On);
        HWND a = avatarWindow();
        CHECK(a && !topmost(h) && !topmost(a) && above(h, other) && above(a, other));
        CHECK(overlay == std::vector<std::string>({"normal", "show"}));  // 보이기 전에 항상 위를 푼다
        zorder::bringForward(other); CHECK(above(other, h) && above(other, a));  // 다른 창을 누르면 가려진다
        CHECK(window.on());
        SetWindowPos(h, nullptr, 10, 10, 300, 200, SWP_NOZORDER | SWP_NOACTIVATE); window.place();
        CHECK(above(other, h) && above(other, a) && !topmost(h));  // 재배치는 앞으로 나오지 않는다
        overlay.clear(); window.front();
        CHECK(above(h, other) && above(a, other) && !topmost(h) && !topmost(a) && overlay == std::vector<std::string>({"raise"}));
        zorder::bringForward(other); overlay.clear(); window.raiseCompanions();  // 입력창이 활성화됐을 때
        CHECK(above(a, other) && !topmost(a) && overlay == std::vector<std::string>({"raise"}));
        ShowWindow(h, SW_SHOWMINNOACTIVE); CHECK(IsIconic(h)); window.front(); CHECK(!IsIconic(h) && above(h, other));
        avatarOn = false; window.place(); CHECK(avatars() == 0);
        zorder::bringForward(other); avatarOn = true; window.place(); a = avatarWindow(); CHECK(a && above(a, other) && !topmost(a));  // /2dOn 으로 돌아온 아바타는 보인다
        zorder::bringForward(other); overlay.clear();
        CHECK(window.ask(fm::Ask::Off) == fm::Outcome::Off && restored() && above(h, other) && !topmost(h));
        CHECK(overlay == std::vector<std::string>({"topmost", "hide"}));  // 항상 위를 되돌린 뒤 이전 열림·닫힘으로
        CHECK(window.ask(fm::Ask::Toggle) == fm::Outcome::On); overlay.clear(); window.detach();  // 켠 채 앱 창이 사라지는 경우
        CHECK(overlay == std::vector<std::string>({"topmost"}));
        DestroyWindow(other);
    }
    // FM-14: 앞으로 가져오기 단축키는 켜져 있는 동안에만 등록한다. 시험은 다른 프로그램이 쓰지 않을 조합으로 한다.
    {
        constexpr unsigned kMods = MOD_CONTROL | MOD_ALT | MOD_SHIFT, kKey = VK_F23;
        const char* name = "Ctrl+Alt+Shift+F23";
        auto registeredBySomeone = [&] { if (!RegisterHotKey(nullptr, 99, kMods, kKey)) return true; UnregisterHotKey(nullptr, 99); return false; };
        auto link = [&](std::string fmwin::Link::*field) { std::lock_guard<std::mutex> lk((*host.link).m); return (*host.link).*field; };
        static std::vector<std::string> told; static bool ready = true;
        const fmwin::FmWindow::View view{[] { return ready; }, [] {}, [] {}, [](const std::string& m) { told.push_back(m); }};
        auto count = [&](const std::string& prefix) { int n = 0; for (const auto& m : told) n += m.rfind(prefix, 0) == 0; return n; };
        CHECK(!registeredBySomeone());
        fmwin::FmWindow w2; w2.attach(h, host, view); w2.setFocusHotkey(kMods, kKey, name);
        CHECK(!registeredBySomeone());  // 켜기 전
        for (int i = 0; i < 20; ++i) {  // 반복 전환
            told.clear();
            CHECK(w2.ask(fm::Ask::Toggle) == fm::Outcome::On && registeredBySomeone() && link(&fmwin::Link::focusName) == name && link(&fmwin::Link::focusNote).empty());
            CHECK(told == std::vector<std::string>({"fm:on", std::string("fm:key:") + name}));
            told.clear(); w2.announce(); CHECK(told == std::vector<std::string>({"fm:on", std::string("fm:key:") + name}));  // 새로 고침한 화면
            CHECK(w2.ask(fm::Ask::Off) == fm::Outcome::Off && !registeredBySomeone() && link(&fmwin::Link::focusName).empty());
        }
        told.clear(); w2.announce(); CHECK(told == std::vector<std::string>({"fm:off"}));
        ready = false; CHECK(w2.ask(fm::Ask::Toggle) == fm::Outcome::Failed && !registeredBySomeone()); ready = true;  // 켜기 실패
        CHECK(w2.ask(fm::Ask::Toggle) == fm::Outcome::On); w2.detach(); CHECK(!registeredBySomeone());                 // 켠 채 앱 창이 사라짐
        // 이미 쓰이는 조합: 투명 모드는 켜지고 이유가 보인다. 비면 다음에 켤 때 등록한다.
        fmwin::FmWindow w3; w3.attach(h, host, view); w3.setFocusHotkey(kMods, kKey, name);
        CHECK(RegisterHotKey(nullptr, 98, kMods, kKey));
        told.clear();
        CHECK(w3.ask(fm::Ask::Toggle) == fm::Outcome::On && w3.on() && link(&fmwin::Link::focusName).empty());
        CHECK(link(&fmwin::Link::focusNote).find("이미 쓰고") != std::string::npos && link(&fmwin::Link::focusNote).find(name) != std::string::npos);
        CHECK(count("fm:key-error:") == 1 && fmwin::note(*host.link).find("--fm-focus-hotkey") != std::string::npos);
        CHECK(w3.ask(fm::Ask::Off) == fm::Outcome::Off && registeredBySomeone());  // 남의 등록은 건드리지 않는다
        CHECK(link(&fmwin::Link::focusNote).empty() && fmwin::note(*host.link).empty());
        UnregisterHotKey(nullptr, 98);
        CHECK(w3.ask(fm::Ask::Toggle) == fm::Outcome::On && link(&fmwin::Link::focusName) == name);
        CHECK(w3.ask(fm::Ask::Off) == fm::Outcome::Off && !registeredBySomeone());
        // 조합을 알 수 없으면 등록하지 않고 이유를 보인다.
        w3.setFocusHotkeyProblem("조합을 알 수 없어(시험)"); told.clear();
        CHECK(w3.ask(fm::Ask::Toggle) == fm::Outcome::On && !registeredBySomeone() && count("fm:key-error:조합을 알 수 없어") == 1);
        CHECK(w3.ask(fm::Ask::Off) == fm::Outcome::Off);
        w3.detach();
    }
    // FM-12: 아바타 끌기. 커서 위치만 흉내 내고 실제 아바타 창에 마우스 메시지를 보낸다.
    {
        static POINT cursor{};
        host.cursor = [] { return cursor; };
        RECT area{}; SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
        auto rect = [] { RECT r{}; GetWindowRect(avatarWindow(), &r); return r; };
        auto send = [](UINT m, WPARAM keys) { SendMessageW(avatarWindow(), m, keys, 0); };
        auto drag = [&](int dx, int dy) {
            const RECT r = rect(); cursor = {r.left + 3, r.top + 5};
            send(WM_LBUTTONDOWN, MK_LBUTTON); cursor = {cursor.x + dx, cursor.y + dy}; send(WM_MOUSEMOVE, MK_LBUTTON); send(WM_LBUTTONUP, 0);
        };
        const fmwin::FmWindow::View view{[] { return true; }, [] {}, [] {}, [](const std::string&) {}};
        // 높이를 바꿀 수 있는 가짜 오버레이(실제 오버레이는 행 수에 따라 높이가 바뀐다)
        static HWND fakeOverlay = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"fake overlay", WS_POPUP | WS_VISIBLE, area.right - 320, area.top + 14, 300, 200, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        auto overlayHeight = [](int h2) { SetWindowPos(fakeOverlay, nullptr, 0, 0, 300, h2, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); };
        host.overlayWindow = [] { return fakeOverlay; };
        host.dockSize = "380x260";  // 끄는 거리는 이 크기의 자리에 맞춘 것이다. 기본 크기는 좁은 화면에서 아바타를 왼쪽 끝 가까이 세워 300px 을 끌 수 없다(Issue #157)
        fmwin::FmWindow w4; w4.attach(h, host, view);
        CHECK(w4.ask(fm::Ask::Toggle) == fm::Outcome::On);
        const RECT home = rect();
        drag(0, 0); w4.place(); CHECK(same(rect(), home));  // 누르기만 하면 옮긴 것이 아니다
        const HWND other = otherAppWindow(); zorder::bringForward(other);
        const HWND foreground = GetForegroundWindow();
        CHECK(SendMessageW(avatarWindow(), WM_MOUSEACTIVATE, 0, 0) == MA_NOACTIVATE);
        drag(-300, -40);
        const RECT moved{home.left - 300, home.top - 40, home.right - 300, home.bottom - 40};
        CHECK(same(rect(), moved) && GetCapture() != avatarWindow() && GetForegroundWindow() == foreground);
        CHECK(above(avatarWindow(), other) && !topmost(avatarWindow()));  // 끄는 아바타는 보인다
        DestroyWindow(other);
        w4.place(); CHECK(same(rect(), moved));                                              // 자동 재배치가 되돌리지 않는다
        overlayHeight(700); w4.place(); CHECK(same(rect(), moved));                          // 오버레이 높이가 바뀌어도
        CHECK(w4.ask(fm::Ask::Off) == fm::Outcome::Off); overlayHeight(100); CHECK(w4.ask(fm::Ask::Toggle) == fm::Outcome::On && same(rect(), moved));
        overlayHeight(200); w4.place();
        avatarOn = false; w4.place(); CHECK(avatars() == 0); avatarOn = true; w4.place(); CHECK(same(rect(), moved));  // /2dOff·/2dOn
        CHECK(w4.ask(fm::Ask::Off) == fm::Outcome::Off);
        CHECK(w4.ask(fm::Ask::Toggle) == fm::Outcome::On);
        CHECK(same(rect(), moved));  // 껐다 켜기
        // 작업 영역 밖으로 사라지지 않는다.
        const int w = home.right - home.left, hh = home.bottom - home.top;
        drag(-100000, -100000); CHECK(same(rect(), {area.left, area.top, area.left + w, area.top + hh}));
        w4.place(); CHECK(same(rect(), {area.left, area.top, area.left + w, area.top + hh}));
        drag(100000, 100000); CHECK(same(rect(), {area.right - w, area.bottom - hh, area.right, area.bottom}));
        // 단추를 놓친 채 온 이동은 끌기를 끝낸다. 그 뒤의 이동은 따라가지 않는다.
        const RECT before = rect(); cursor = {before.left + 3, before.top + 5};
        send(WM_LBUTTONDOWN, MK_LBUTTON); cursor.x -= 200; send(WM_MOUSEMOVE, 0); send(WM_MOUSEMOVE, MK_LBUTTON); CHECK(same(rect(), before) && GetCapture() != avatarWindow());
        // 끄는 중에 투명 모드가 꺼져도 남는 것이 없다.
        send(WM_LBUTTONDOWN, MK_LBUTTON); CHECK(w4.ask(fm::Ask::Off) == fm::Outcome::Off && avatars() == 0 && GetCapture() == nullptr);
        w4.detach();
        fmwin::FmWindow restarted; restarted.attach(h, host, view);  // 앱을 다시 실행하면 기본 위치
        CHECK(restarted.ask(fm::Ask::Toggle) == fm::Outcome::On && same(rect(), home));
        CHECK(restarted.ask(fm::Ask::Off) == fm::Outcome::Off);
        restarted.detach();
        host.dockSize.clear();
        DestroyWindow(fakeOverlay);
    }
    // FW-01(Issue #157): 입력창의 왼쪽·위쪽 끝을 끌어 크기를 바꾼다. 커서만 흉내 내고 앱 창의 메시지 처리(sizing)를 그대로 부른다.
    {
        static POINT cursor{}; static std::string saved; static int saves = 0;
        host.cursor = [] { return cursor; }; host.overlayWindow = nullptr;
        host.dockSize = "틀린 값"; host.saveDockSize = [](const std::string& s) { saved = s; ++saves; return true; };
        const fmwin::FmWindow::View view{[] { return true; }, [] {}, [] {}, [](const std::string&) {}};
        // 새 창으로 한다. 앞의 창은 켠 채 떼어 낸 검사(window, w2) 뒤로 투명 모드의 모양과 자리에 남아 있다.
        const HWND fresh = CreateWindowExW(0, wc.lpszClassName, L"fm window size test", WS_OVERLAPPEDWINDOW, 120, 120, 700, 500, nullptr, nullptr, wc.hInstance, nullptr);
        CHECK(fresh != nullptr);
        ShowWindow(fresh, SW_SHOWNOACTIVATE);
        const UINT dpi = GetDpiForWindow(fresh);
        RECT area{}; SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
        auto rect = [&] { RECT r{}; GetWindowRect(fresh, &r); return r; };
        const RECT before = rect();
        auto px = [&](int dip) { return MulDiv(dip, static_cast<int>(dpi), 96); };
        fmwin::FmWindow w5; w5.attach(fresh, host, view);
        CHECK(w5.grip() == 0 && !w5.sizing(WM_LBUTTONDOWN, MK_LBUTTON, 0));  // 꺼져 있으면 아무 일도 하지 않는다
        CHECK(w5.ask(fm::Ask::On) == fm::Outcome::On);
        CHECK(w5.ask(fm::Ask::On) == fm::Outcome::AlreadyOn);
        CHECK(w5.on());
        const RECT first = rect();
        const bool roomy = area.right - area.left >= px(387 + 28) && area.bottom - area.top >= px(560 + 300 + 38);  // CI 의 화면이 좁으면 줄여 보인다
        CHECK(!roomy || (first.right - first.left == px(387) && first.bottom - first.top == px(560)));
        cursor = {first.left + px(100), first.top + px(100)}; CHECK(!w5.sizing(WM_LBUTTONDOWN, MK_LBUTTON, 0));  // 띠 밖
        cursor = {first.left + 1, first.top + px(100)};
        CHECK(w5.grip() == px(6) && w5.sizing(WM_SETCURSOR, reinterpret_cast<WPARAM>(fresh), HTCLIENT));
        CHECK(w5.sizing(WM_LBUTTONDOWN, MK_LBUTTON, 0) && GetCapture() == fresh);
        cursor.x -= px(60); CHECK(w5.sizing(WM_MOUSEMOVE, MK_LBUTTON, 0));
        const RECT wider = rect();
        CHECK(wider.left == first.left - px(60) && wider.right == first.right && wider.top == first.top && wider.bottom == first.bottom);
        w5.place(); CHECK(same(rect(), wider) && saves == 0);   // 끄는 동안의 재배치가 되돌리지 않는다. 저장은 놓을 때 한 번
        CHECK(w5.sizing(WM_LBUTTONUP, 0, 0) && GetCapture() != fresh && saves == 1 && fm::readSize(saved).width == fm::toDip(wider.right - wider.left, dpi));
        w5.place(); CHECK(same(rect(), wider));
        CHECK(!w5.sizing(WM_MOUSEMOVE, MK_LBUTTON, 0));
        CHECK(w5.ask(fm::Ask::Off) == fm::Outcome::Off);
        CHECK(same(rect(), before));
        CHECK(w5.ask(fm::Ask::Toggle) == fm::Outcome::On);
        CHECK(same(rect(), wider));  // 껐다 켜도 남는다
        cursor = {wider.left + 1, wider.top + 1}; w5.sizing(WM_LBUTTONDOWN, MK_LBUTTON, 0);
        cursor = {area.left - 5000, area.top - 5000}; w5.sizing(WM_MOUSEMOVE, MK_LBUTTON, 0);
        const RECT biggest = rect();
        CHECK(biggest.left >= area.left && biggest.top >= area.top && biggest.right == first.right && biggest.bottom == first.bottom);
        cursor = {area.right + 5000, area.bottom + 5000}; w5.sizing(WM_MOUSEMOVE, MK_LBUTTON, 0);
        const RECT least = rect(); CHECK(least.right == first.right && least.bottom == first.bottom && least.right - least.left == px(380));
        CHECK(GetCapture() == fresh);
        CHECK(w5.ask(fm::Ask::Off) == fm::Outcome::Off);  // 끄는 중에 투명 모드가 꺼져도 남는다
        CHECK(saves == 2 && GetCapture() != fresh && fm::readSize(saved).width == 380);
        CHECK(same(rect(), before));
        w5.detach();
        host.dockSize = saved;
        fmwin::FmWindow again; again.attach(fresh, host, view);  // 앱을 다시 실행
        CHECK(again.ask(fm::Ask::On) == fm::Outcome::On);
        CHECK(same(rect(), least));
        CHECK(again.ask(fm::Ask::Off) == fm::Outcome::Off);
        CHECK(same(rect(), before));
        again.detach();
        DestroyWindow(fresh);
    }
    // FW-12(Issue #157): 배경만 비치는 모양은 화면의 바탕을 비울 수 있을 때만 쓴다. 못 하면 전처럼 창 전체를 반투명하게 켠다. 어느 쪽이든 끄면 원래 창이다.
    {
        host.dockSize.clear(); host.saveDockSize = nullptr; host.cursor = nullptr;
        const HWND fresh = CreateWindowExW(0, wc.lpszClassName, L"fm window clear test", WS_OVERLAPPEDWINDOW, 120, 120, 700, 500, nullptr, nullptr, wc.hInstance, nullptr);
        CHECK(fresh != nullptr);
        ShowWindow(fresh, SW_SHOWNOACTIVATE);
        RECT before{}; GetWindowRect(fresh, &before);
        const LONG_PTR style0 = GetWindowLongPtrW(fresh, GWL_STYLE), exStyle0 = GetWindowLongPtrW(fresh, GWL_EXSTYLE);
        auto region = [&] { RECT r{}; return GetWindowRgnBox(fresh, &r); };
        for (const bool possible : {true, false, true}) {
            std::vector<std::string> told; std::vector<bool> page;
            fmwin::FmWindow w6;
            w6.attach(fresh, host, {[] { return true; }, [] {}, [] {}, [&](const std::string& m) { told.push_back(m); }, [&](bool on) { page.push_back(on); return possible; }});
            for (int round = 0; round < 2; ++round) {
                told.clear(); page.clear();
                CHECK(w6.ask(fm::Ask::On) == fm::Outcome::On);
                const bool layered = (GetWindowLongPtrW(fresh, GWL_EXSTYLE) & WS_EX_LAYERED) != 0;
                CHECK(layered == !possible && (region() == COMPLEXREGION) == possible);
                CHECK(told == (possible ? std::vector<std::string>({"fm:on", "fm:clear"}) : std::vector<std::string>({"fm:on"})) && page == std::vector<bool>({true}));
                BYTE alpha = 0; DWORD flags = 0;
                CHECK(possible || (GetLayeredWindowAttributes(fresh, nullptr, &alpha, &flags) && alpha == 190 && (flags & LWA_ALPHA)));
                const HDC dc = GetDC(fresh); CHECK(w6.erase(WM_ERASEBKGND, reinterpret_cast<WPARAM>(dc)) == possible && !w6.erase(WM_PAINT, 0)); ReleaseDC(fresh, dc);
                CHECK(w6.ask(fm::Ask::Off) == fm::Outcome::Off);
                RECT now{}; GetWindowRect(fresh, &now);
                CHECK(same(now, before) && GetWindowLongPtrW(fresh, GWL_STYLE) == style0 && GetWindowLongPtrW(fresh, GWL_EXSTYLE) == exStyle0 && region() == ERROR);
                CHECK(told.back() == "fm:off" && page == (possible ? std::vector<bool>({true, false}) : std::vector<bool>({true})));
            }
            w6.detach();
        }
        DestroyWindow(fresh);
    }
    window.detach();
    DestroyWindow(h);
    std::printf(failures ? "FAILED %d\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
